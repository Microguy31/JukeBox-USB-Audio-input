/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * host_link.c — port série USB de commande (CDC ACM)
 *
 * Reçoit les commandes de l'ordinateur (une par ligne), y répond en JSON,
 * et envoie un événement « status » à chaque changement (au plus un toutes
 * les 100 ms), le vumètre toutes les 200 ms s'il est demandé, et les
 * messages de debug. Rien n'est envoyé tant qu'aucun programme n'a ouvert le
 * port (DTR) ; si l'ordinateur ne lit plus, les messages en trop sont
 * perdus plutôt que de bloquer le son.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.h"
#include "host_link.h"
#include "host_proto.h"
#include "i2s_input.h"
#include "level_meter.h"
#include "source_select.h"
#include "uac1_capture.h"
#include "usb_descriptors.h"

#define STATUS_MIN_GAP_MS   100u
#define LEVELS_PERIOD_MS    200u
#define BOOTSEL_DELAY_MS    100u    /* le temps d'envoyer la réponse */

static bool     started;            /* tud_init() fait */
static bool     was_connected;
static bool     levels_on;
static bool     log_on = true;
static char     line[HOST_LINE_MAX + 1];
static uint32_t line_len;
static bool     line_too_long;
static host_status_t last_status;
static bool     status_pending;
static uint32_t last_status_ms;
static uint32_t last_levels_ms;
static uint32_t bootsel_at_ms;      /* 0 = pas de redémarrage prévu */
static uint32_t tx_dropped;

static uint32_t now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

/* Envoie une ligne entière, ou rien si la place manque. */
static void send(const char *s, int len) {
    if (len <= 0 || !started || !tud_cdc_connected()) return;
    if (tud_cdc_write_available() < (uint32_t)len) {
        tx_dropped++;
        return;
    }
    tud_cdc_write(s, (uint32_t)len);
}

void jbi_log(const char *fmt, ...) {
    char msg[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    size_t n = strlen(msg);
    while (n && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) msg[--n] = '\0';
    while (msg[0] == '\n') memmove(msg, msg + 1, strlen(msg));

#ifdef JBI_DEBUG
    printf("%s\n", msg);
#endif
    if (!log_on) return;
    char out[256];
    send(out, host_fmt_log(out, sizeof out, msg));
}

/* ------------------------------------------------------------------------ */
static host_status_t snapshot(void) {
    host_status_t st;
    memset(&st, 0, sizeof st);          /* octets de bourrage compris (memcmp) */
    st.mode   = source_mode();
    st.source = source_selected();
    for (int s = SRC_FIRST; s <= SRC_LAST; s++) {
        st.present[s - 1] = source_present((jbi_source_t)s);
    }
    st.rate           = source_rate();
    st.source_rate    = source_is_analog(st.source) ? i2s_input_raw_rate() : st.rate;
    st.pcm            = source_is_pcm();
    st.quiet          = source_is_quiet();
    st.host_recording = uac1_capture_is_streaming();
    st.host_rate      = uac1_capture_host_rate();
    st.live           = uac1_capture_is_live();
    st.presses        = source_presses();
    return st;
}

static void send_status(const host_status_t *st) {
    char out[400];
    send(out, host_fmt_status(out, sizeof out, st));
    last_status    = *st;
    last_status_ms = now_ms();
    status_pending = false;
}

static void send_info(void) {
    host_info_t info = {
        .firmware  = JBI_FW_VERSION,
        .vid       = JBI_USB_VID,
        .pid       = JBI_USB_PID,
        .serial    = usb_descriptors_serial(),
        .rates     = jbi_supported_rates,
        .num_rates = JBI_NUM_RATES,
    };
    for (int s = SRC_FIRST; s <= SRC_LAST; s++) info.exists[s - 1] = source_exists((jbi_source_t)s);
    char out[400];
    send(out, host_fmt_info(out, sizeof out, &info));
}

static void send_stats(void) {
    host_stats_t s = {
        .uptime_s   = now_ms() / 1000u,
        .overflows  = uac1_capture_overflow_count(),
        .underruns  = uac1_capture_underrun_count(),
        .i2s_slips  = i2s_input_slip_count(),
        .tx_dropped = tx_dropped,
    };
    char out[200];
    send(out, host_fmt_stats(out, sizeof out, &s));
}

static void reply_ok(const char *cmd) {
    char out[96];
    send(out, host_fmt_ok(out, sizeof out, cmd));
}

static void reply_error(const char *msg, const char *detail) {
    char out[160];
    send(out, host_fmt_error(out, sizeof out, msg, detail));
}

static void handle_line(const char *text) {
    host_request_t r = host_parse(text);
    switch (r.cmd) {
    case CMD_NONE:
        break;
    case CMD_STATUS: {
        host_status_t st = snapshot();
        send_status(&st);
        break;
    }
    case CMD_INFO:  send_info();  break;
    case CMD_STATS: send_stats(); break;
    case CMD_HELP: {
        char out[400];
        send(out, host_fmt_help(out, sizeof out));
        break;
    }
    case CMD_SELECT:
        if (!source_exists(r.source)) {
            reply_error("input not wired", host_source_id(r.source));
        } else if (!source_can_select(r.source)) {
            reply_error("input off (auto mode)", host_source_id(r.source));
        } else {
            source_request_select(r.source);
            reply_ok(r.word);
        }
        break;
    case CMD_NEXT: source_request_step(+1); reply_ok(r.word); break;
    case CMD_PREV: source_request_step(-1); reply_ok(r.word); break;
    case CMD_MODE: source_request_mode(r.mode); reply_ok(r.word); break;
    case CMD_LEVELS:
        levels_on = r.on;
        if (levels_on) {
            uint32_t l, rr;
            level_take(&l, &rr);        /* on repart d'un vumètre vide */
            last_levels_ms = now_ms();
        }
        reply_ok(r.word);
        break;
    case CMD_LOG:
        log_on = r.on;
        reply_ok(r.word);
        break;
    case CMD_BOOTSEL:
        reply_ok(r.word);
        bootsel_at_ms = now_ms() + BOOTSEL_DELAY_MS;
        break;
    case CMD_BAD_ARG:
        reply_error("bad argument", r.word);
        break;
    case CMD_UNKNOWN:
    default:
        reply_error("unknown command", r.word);
        break;
    }
}

void host_link_init(void) {
    started = true;
}

void host_link_task(void) {
    if (!started) return;
    uint32_t now = now_ms();

    if (bootsel_at_ms && (int32_t)(now - bootsel_at_ms) >= 0) {
        reset_usb_boot(0, 0);           /* redémarre en mode clé USB (BOOTSEL) */
    }

    bool connected = tud_cdc_connected();
    if (connected && !was_connected) {
        /* Un programme vient d'ouvrir le port : présentation, état complet. */
        send_info();
        status_pending = true;
        last_status_ms = now - STATUS_MIN_GAP_MS;
    }
    was_connected = connected;
    if (!connected) {
        line_len = 0;
        line_too_long = false;
        return;
    }

    /* Commandes reçues */
    while (tud_cdc_available()) {
        char buf[32];
        uint32_t n = tud_cdc_read(buf, sizeof buf);
        for (uint32_t i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n' || c == '\r') {
                /* Une ligne JSON est l'un de nos messages, renvoyé par un terminal
                 * resté en mode « écho » (cat /dev/ttyACM0) : on l'ignore, sinon
                 * chaque réponse d'erreur reviendrait à son tour, sans fin. */
                if (line_len && line[0] == '{') {
                    /* ignorée */
                } else if (line_too_long) {
                    reply_error("line too long", NULL);
                } else if (line_len) {
                    line[line_len] = '\0';
                    handle_line(line);
                }
                line_len = 0;
                line_too_long = false;
            } else if (line_len < HOST_LINE_MAX) {
                line[line_len++] = c;
            } else {
                line_too_long = true;
            }
        }
    }

    /* État : envoyé à chaque changement, au plus toutes les 100 ms. */
    host_status_t st = snapshot();
    if (memcmp(&st, &last_status, sizeof st) != 0) status_pending = true;
    if (status_pending && (uint32_t)(now - last_status_ms) >= STATUS_MIN_GAP_MS) {
        send_status(&st);
    }

    /* Vumètre */
    if (levels_on && (uint32_t)(now - last_levels_ms) >= LEVELS_PERIOD_MS) {
        last_levels_ms = now;
        uint32_t l, r;
        level_take(&l, &r);
        char out[80];
        send(out, host_fmt_levels(out, sizeof out, l, r));
    }

    tud_cdc_write_flush();
}
