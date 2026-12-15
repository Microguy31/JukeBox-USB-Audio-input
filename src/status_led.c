/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * status_led.c — LED d'état RGB WS2812 (GPIO 22 sur la TENSTAR RP2350-USB)
 *
 * Code couleur (voir aussi le README) :
 *
 *   blanc, clignote lentement   USB pas encore reconnu par l'hôte
 *   éteinte                     USB en veille
 *   rouge faible, fixe          pas de signal sur la source choisie
 *   orange, clignote vite       flux non-PCM (Dolby, DTS...) : coupé
 *
 *   Signal PCM présent, couleur selon la fréquence de la source choisie
 *   (S/PDIF ou ADC) :
 *     vert = 44,1 kHz   bleu = 48 kHz   cyan = 88,2 kHz   violet = 96 kHz
 *     (jaune = autre fréquence, non prise en charge)
 *   fixe                        le son part vers l'hôte
 *   clignote lentement          l'hôte n'enregistre pas
 *   alterne avec du rouge       l'hôte enregistre à une autre fréquence
 *                               que la source : il reçoit du silence
 *   + éclair blanc bref         son très faible depuis 10 s (toutes les 2 s)
 *
 *   Bascule auto / manuel : 1 éclair blanc long = auto, 3 courts = manuel.
 *
 * La LED est pilotée par une machine à états du PIO1 (le PIO0 est réservé au
 * récepteur S/PDIF). On ne lui envoie une couleur que lorsqu'elle change.
 */
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.h"
#include "status_led.h"
#include "source_select.h"
#include "uac1_capture.h"

/* ------------------------------------------------------------------------ */
/* Choix de la couleur (fonction pure)                                      */
/* ------------------------------------------------------------------------ */
static const rgb_t COL_OFF     = {   0,   0,   0 };
static const rgb_t COL_WHITE   = { 255, 255, 255 };
static const rgb_t COL_RED     = { 255,   0,   0 };
static const rgb_t COL_RED_DIM = {  64,   0,   0 };
static const rgb_t COL_ORANGE  = { 255,  96,   0 };
static const rgb_t COL_GREEN   = {   0, 255,   0 };
static const rgb_t COL_BLUE    = {   0,   0, 255 };
static const rgb_t COL_CYAN    = {   0, 255, 255 };
static const rgb_t COL_VIOLET  = { 160,   0, 255 };
static const rgb_t COL_YELLOW  = { 255, 200,   0 };

static rgb_t rate_color(uint32_t rate) {
    switch (rate) {
    case 44100: return COL_GREEN;
    case 48000: return COL_BLUE;
    case 88200: return COL_CYAN;
    case 96000: return COL_VIOLET;
    default:    return COL_YELLOW;
    }
}

/* true pendant la première moitié de chaque période. */
static inline bool blink(uint32_t ms, uint32_t period_ms) {
    return (ms % period_ms) < (period_ms / 2u);
}

rgb_t status_led_color(const status_t *st, uint32_t ms) {
    if (st->usb_suspended) {
        return COL_OFF;
    }
    /* Annonce du mode : n éclairs, puis une pause éteinte. */
    if (st->flash_count) {
        uint32_t period = st->flash_long ? FLASH_LONG_PERIOD_MS : FLASH_SHORT_PERIOD_MS;
        uint32_t on_ms  = st->flash_long ? FLASH_LONG_ON_MS : FLASH_SHORT_ON_MS;
        uint32_t lit    = st->flash_count * period;
        if (st->flash_ms < lit + FLASH_PAUSE_MS) {
            bool on = st->flash_ms < lit && (st->flash_ms % period) < on_ms;
            return on ? COL_WHITE : COL_OFF;
        }
    }
    if (!st->usb_mounted) {
        return blink(ms, 1000) ? COL_WHITE : COL_OFF;
    }
    if (st->src_rate == 0) {
        return COL_RED_DIM;
    }
    if (!st->src_pcm) {
        return blink(ms, 200) ? COL_ORANGE : COL_OFF;
    }
    if (st->quiet && (ms % QUIET_PERIOD_MS) < QUIET_ON_MS) {
        return COL_WHITE;               /* signal là, mais son très faible */
    }

    rgb_t c = rate_color(st->src_rate);
    if (!st->host_recording) {
        return blink(ms, 1000) ? c : COL_OFF;
    }
    if (st->host_rate != st->src_rate) {
        return blink(ms, 500) ? c : COL_RED;
    }
    return c;
}

/* ------------------------------------------------------------------------ */
/* Pilote WS2812                                                            */
/* ------------------------------------------------------------------------ */
#if JBI_STATUS_LED_PIN >= 0

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"

#define LED_PIO         pio1    /* PIO0 : récepteur S/PDIF */
#define LED_BIT_RATE    800000.0f
#define LED_REFRESH_MS  10u

static uint     led_sm;
static uint32_t last_word = 0xFFFFFFFFu;    /* force le premier envoi */
static uint32_t last_refresh_ms;
static bool     mode_known;
static jbi_mode_t shown_mode;               /* mode déjà annoncé */
static uint8_t  flash_count;
static bool     flash_long;
static uint32_t flash_start_ms;

/* Applique la luminosité maximale (JBI_STATUS_LED_BRIGHTNESS sur 255). */
static inline uint8_t scale(uint8_t v) {
    return (uint8_t)(((uint32_t)v * JBI_STATUS_LED_BRIGHTNESS + 127u) / 255u);
}

static void led_show(rgb_t c) {
    uint32_t r = scale(c.r), g = scale(c.g), b = scale(c.b);
    /* 24 bits envoyés bit de poids fort d'abord, cadrés en haut du mot. */
#if JBI_STATUS_LED_RGB_ORDER
    uint32_t word = (r << 24) | (g << 16) | (b << 8);
#else
    uint32_t word = (g << 24) | (r << 16) | (b << 8);   /* ordre WS2812 : V, R, B */
#endif
    if (word == last_word) return;
    if (pio_sm_is_tx_fifo_full(LED_PIO, led_sm)) return;    /* réessai au prochain tour */
    pio_sm_put(LED_PIO, led_sm, word);
    last_word = word;
}

void status_led_init(void) {
    uint offset = pio_add_program(LED_PIO, &ws2812_program);
    led_sm = pio_claim_unused_sm(LED_PIO, true);

    pio_gpio_init(LED_PIO, JBI_STATUS_LED_PIN);
    pio_sm_set_consecutive_pindirs(LED_PIO, led_sm, JBI_STATUS_LED_PIN, 1, true);

    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, JBI_STATUS_LED_PIN);
    sm_config_set_out_shift(&c, false, true, 24);       /* MSB d'abord, 24 bits */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    const float cycles_per_bit = (float)(ws2812_T1 + ws2812_T2 + ws2812_T3);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (LED_BIT_RATE * cycles_per_bit));

    pio_sm_init(LED_PIO, led_sm, offset, &c);
    pio_sm_set_enabled(LED_PIO, led_sm, true);

    led_show(COL_OFF);
}

void status_led_task(void) {
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    if ((uint32_t)(ms - last_refresh_ms) < LED_REFRESH_MS) return;
    last_refresh_ms = ms;

    /* Bascule auto / manuel (pas au démarrage) : on l'annonce. */
    jbi_mode_t mode = source_mode();
    if (!mode_known) {
        mode_known = true;
        shown_mode = mode;
    } else if (mode != shown_mode) {
        shown_mode     = mode;
        flash_long     = (mode == MODE_AUTO);
        flash_count    = flash_long ? 1u : 3u;
        flash_start_ms = ms;
    }
    if (flash_count) {
        uint32_t period = flash_long ? FLASH_LONG_PERIOD_MS : FLASH_SHORT_PERIOD_MS;
        if ((uint32_t)(ms - flash_start_ms) >= flash_count * period + FLASH_PAUSE_MS) {
            flash_count = 0;                    /* annonce terminée */
        }
    }

    status_t st = {
        .usb_mounted    = tud_mounted(),
        .usb_suspended  = tud_suspended(),
        .src_rate       = source_rate(),
        .src_pcm        = source_is_pcm(),
        .host_recording = uac1_capture_is_streaming(),
        .host_rate      = uac1_capture_host_rate(),
        .quiet          = source_is_quiet(),
        .flash_count    = flash_count,
        .flash_long     = flash_long,
        .flash_ms       = ms - flash_start_ms,
    };
    led_show(status_led_color(&st, ms));
}

#else   /* pas de LED */

void status_led_init(void) {}
void status_led_task(void) {}

#endif
