/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * host_proto.c — protocole du port série de commande (fonctions pures)
 *
 * Voir host_proto.h pour les commandes et les événements.
 */
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "host_proto.h"

static const char *const source_ids[SRC_LAST + 1] = {
    NULL, "spdif1", "spdif2", "spdif3", "analog1", "analog2", "analog3", "analog4",
};

const char *host_source_id(jbi_source_t s) {
    return ((unsigned)s >= SRC_FIRST && (unsigned)s <= SRC_LAST) ? source_ids[s] : NULL;
}

jbi_source_t host_source_from_id(const char *id) {
    if (id[0] >= '1' && id[0] <= '0' + SRC_LAST && id[1] == '\0') {
        return (jbi_source_t)(id[0] - '0');
    }
    for (int s = SRC_FIRST; s <= SRC_LAST; s++) {
        if (strcmp(id, source_ids[s]) == 0) return (jbi_source_t)s;
    }
    return SRC_NONE;
}

/* ------------------------------------------------------------------------ */
/* Commandes                                                                */
/* ------------------------------------------------------------------------ */
static bool on_off(const char *a, bool *on) {
    if (strcmp(a, "on") == 0)  { *on = true;  return true; }
    if (strcmp(a, "off") == 0) { *on = false; return true; }
    return false;
}

host_request_t host_parse(const char *line) {
    host_request_t r = { .cmd = CMD_NONE, .source = SRC_NONE, .mode = MODE_AUTO };
    char w[2][16];
    int  nw = 0;

    /* Deux premiers mots, en minuscules (les suivants sont ignorés). */
    memset(w, 0, sizeof w);
    for (const char *p = line; *p && nw < 2;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        size_t k = 0;
        while (*p && *p != ' ' && *p != '\t') {
            if (k < sizeof w[0] - 1) w[nw][k++] = (char)tolower((unsigned char)*p);
            p++;
        }
        nw++;
    }
    if (nw == 0) return r;
    memcpy(r.word, w[0], sizeof r.word);
    const char *cmd = w[0], *arg = w[1];

    if      (strcmp(cmd, "status") == 0)  r.cmd = CMD_STATUS;
    else if (strcmp(cmd, "info") == 0)    r.cmd = CMD_INFO;
    else if (strcmp(cmd, "stats") == 0)   r.cmd = CMD_STATS;
    else if (strcmp(cmd, "help") == 0)    r.cmd = CMD_HELP;
    else if (strcmp(cmd, "next") == 0)    r.cmd = CMD_NEXT;
    else if (strcmp(cmd, "prev") == 0)    r.cmd = CMD_PREV;
    else if (strcmp(cmd, "bootsel") == 0) r.cmd = CMD_BOOTSEL;
    else if (strcmp(cmd, "select") == 0) {
        r.source = host_source_from_id(arg);
        r.cmd    = r.source != SRC_NONE ? CMD_SELECT : CMD_BAD_ARG;
    } else if (strcmp(cmd, "mode") == 0) {
        if (strcmp(arg, "auto") == 0) {
            r.mode = MODE_AUTO;
            r.cmd  = CMD_MODE;
        } else if (strcmp(arg, "manual") == 0 || strcmp(arg, "manuel") == 0) {
            r.mode = MODE_MANUAL;
            r.cmd  = CMD_MODE;
        } else {
            r.cmd = CMD_BAD_ARG;
        }
    } else if (strcmp(cmd, "levels") == 0) {
        r.cmd = on_off(arg, &r.on) ? CMD_LEVELS : CMD_BAD_ARG;
    } else if (strcmp(cmd, "log") == 0) {
        r.cmd = on_off(arg, &r.on) ? CMD_LOG : CMD_BAD_ARG;
    } else {
        r.cmd = CMD_UNKNOWN;
    }
    return r;
}

/* ------------------------------------------------------------------------ */
/* Mise en forme JSON                                                       */
/* ------------------------------------------------------------------------ */
typedef struct {
    char  *buf;
    size_t n, len;
    bool   overflow;
} out_t;

static void put(out_t *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(out_t *o, const char *fmt, ...) {
    if (o->overflow) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(o->buf + o->len, o->n - o->len, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= o->n - o->len) {
        o->overflow = true;
        return;
    }
    o->len += (size_t)k;
}

static void put_char(out_t *o, char c) {
    if (o->overflow) return;
    if (o->len + 1 >= o->n) {
        o->overflow = true;
        return;
    }
    o->buf[o->len++] = c;
    o->buf[o->len]   = '\0';
}

/* Chaîne JSON entre guillemets, avec échappements. */
static void put_str(out_t *o, const char *s) {
    put_char(o, '"');
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            put_char(o, '\\');
            put_char(o, (char)c);
        } else if (c == '\n') {
            put(o, "\\n");
        } else if (c == '\t') {
            put(o, "\\t");
        } else if (c < 0x20) {
            put(o, "\\u%04x", c);
        } else {
            put_char(o, (char)c);
        }
    }
    put_char(o, '"');
}

static const char *json_bool(bool b) { return b ? "true" : "false"; }

static out_t start(char *buf, size_t n, const char *event) {
    out_t o = { .buf = buf, .n = n, .len = 0, .overflow = (n == 0) };
    if (n) buf[0] = '\0';
    put(&o, "{\"event\":\"%s\"", event);
    return o;
}

static int finish(out_t *o) {
    put(o, "}\n");
    return o->overflow ? -1 : (int)o->len;
}

/* Liste de sources ["spdif1",...] pour lesquelles flags[s - 1] est vrai. */
static void put_sources(out_t *o, const bool flags[SRC_LAST]) {
    bool first = true;
    put_char(o, '[');
    for (int s = SRC_FIRST; s <= SRC_LAST; s++) {
        if (!flags[s - 1]) continue;
        if (!first) put_char(o, ',');
        put_str(o, source_ids[s]);
        first = false;
    }
    put_char(o, ']');
}

int host_fmt_status(char *buf, size_t n, const host_status_t *st) {
    out_t o = start(buf, n, "status");
    put(&o, ",\"mode\":\"%s\"", st->mode == MODE_MANUAL ? "manual" : "auto");
    put(&o, ",\"source\":");
    if (host_source_id(st->source)) put_str(&o, host_source_id(st->source));
    else                            put(&o, "null");
    put(&o, ",\"rate\":%lu,\"source_rate\":%lu,\"pcm\":%s,\"quiet\":%s",
        (unsigned long)st->rate, (unsigned long)st->source_rate,
        json_bool(st->pcm), json_bool(st->quiet));
    put(&o, ",\"present\":");
    put_sources(&o, st->present);
    put(&o, ",\"host\":{\"recording\":%s,\"rate\":%lu},\"live\":%s,\"presses\":%lu",
        json_bool(st->host_recording), (unsigned long)st->host_rate, json_bool(st->live),
        (unsigned long)st->presses);
    return finish(&o);
}

int host_fmt_info(char *buf, size_t n, const host_info_t *info) {
    out_t o = start(buf, n, "info");
    put(&o, ",\"firmware\":");
    put_str(&o, info->firmware);
    put(&o, ",\"usb\":\"%04x:%04x\",\"serial\":", info->vid, info->pid);
    put_str(&o, info->serial);
    put(&o, ",\"format\":\"S24_3LE\",\"channels\":2,\"rates\":[");
    for (unsigned i = 0; i < info->num_rates; i++) {
        put(&o, "%s%lu", i ? "," : "", (unsigned long)info->rates[i]);
    }
    put(&o, "],\"inputs\":");
    put_sources(&o, info->exists);
    return finish(&o);
}

int host_fmt_stats(char *buf, size_t n, const host_stats_t *s) {
    out_t o = start(buf, n, "stats");
    put(&o, ",\"uptime_s\":%lu,\"overflows\":%lu,\"underruns\":%lu,\"i2s_slips\":%lu,\"tx_dropped\":%lu",
        (unsigned long)s->uptime_s, (unsigned long)s->overflows, (unsigned long)s->underruns,
        (unsigned long)s->i2s_slips, (unsigned long)s->tx_dropped);
    return finish(&o);
}

int host_peak_to_ddb(uint32_t peak) {
    if (peak == 0) return -1200;
    float db = 20.0f * log10f((float)peak / 8388608.0f);
    if (db < -120.0f) return -1200;
    if (db > 0.0f) db = 0.0f;
    return (int)lroundf(db * 10.0f);
}

static void put_ddb(out_t *o, int ddb) {
    int a = ddb < 0 ? -ddb : ddb;
    put(o, "%s%d.%d", ddb < 0 ? "-" : "", a / 10, a % 10);
}

int host_fmt_levels(char *buf, size_t n, uint32_t peak_l, uint32_t peak_r) {
    out_t o = start(buf, n, "levels");
    put(&o, ",\"peak_db\":[");
    put_ddb(&o, host_peak_to_ddb(peak_l));
    put_char(&o, ',');
    put_ddb(&o, host_peak_to_ddb(peak_r));
    put_char(&o, ']');
    return finish(&o);
}

int host_fmt_help(char *buf, size_t n) {
    static const char *const cmds[] = {
        "status", "info", "stats", "select <spdif1..3|analog1..4|1..7>", "next", "prev",
        "mode auto|manual", "levels on|off", "log on|off", "bootsel", "help",
    };
    out_t o = start(buf, n, "help");
    put(&o, ",\"commands\":[");
    for (unsigned i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        if (i) put_char(&o, ',');
        put_str(&o, cmds[i]);
    }
    put_char(&o, ']');
    return finish(&o);
}

int host_fmt_ok(char *buf, size_t n, const char *cmd) {
    out_t o = start(buf, n, "ok");
    put(&o, ",\"cmd\":");
    put_str(&o, cmd);
    return finish(&o);
}

int host_fmt_error(char *buf, size_t n, const char *msg, const char *detail) {
    out_t o = start(buf, n, "error");
    put(&o, ",\"msg\":");
    put_str(&o, msg);
    if (detail && *detail) {
        put(&o, ",\"detail\":");
        put_str(&o, detail);
    }
    return finish(&o);
}

int host_fmt_log(char *buf, size_t n, const char *msg) {
    out_t o = start(buf, n, "log");
    put(&o, ",\"msg\":");
    put_str(&o, msg);
    return finish(&o);
}
