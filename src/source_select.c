/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.c — choix de la source : S/PDIF ou ADC (I2S)
 *
 * Mode automatique (interrupteur ouvert) : le S/PDIF a la priorité dès qu'il
 * est verrouillé depuis SPDIF_ACQUIRE_MS (même s'il transporte un flux
 * non-PCM : on reste dessus, coupé, avec la LED orange, pour que le problème
 * se voie). Sans signal S/PDIF depuis SPDIF_RELEASE_MS, retour à l'ADC.
 * Les deux délais évitent les bascules intempestives (démarrage d'un lecteur,
 * changement de piste).
 *
 * Interrupteur fermé (broche à la masse) : ADC forcé.
 */
#include "pico/stdlib.h"

#include "config.h"
#include "i2s_input.h"
#include "source_select.h"
#include "spdif_input.h"
#include "uac1_capture.h"
#include "usb_descriptors.h"

#define POLL_MS  10u

/* ------------------------------------------------------------------------ */
/* Décision (fonction pure)                                                 */
/* ------------------------------------------------------------------------ */
jbi_source_t source_decide(source_state_t *st, bool force_adc,
                           bool spdif_locked, uint32_t now_ms) {
    if (st->current == SRC_NONE) {              /* démarrage */
        st->current      = SRC_ADC;
        st->spdif_locked = spdif_locked;
        st->since_ms     = now_ms;
    }
    if (spdif_locked != st->spdif_locked) {
        st->spdif_locked = spdif_locked;
        st->since_ms     = now_ms;
    }
    uint32_t held = now_ms - st->since_ms;

    if (force_adc) {
        st->current = SRC_ADC;
    } else if (spdif_locked && held >= SPDIF_ACQUIRE_MS) {
        st->current = SRC_SPDIF;
    } else if (!spdif_locked && held >= SPDIF_RELEASE_MS) {
        st->current = SRC_ADC;
    }
    /* sinon : on garde la source actuelle */
    return st->current;
}

/* ------------------------------------------------------------------------ */
/* Interrupteur + mise à jour de la carte son                               */
/* ------------------------------------------------------------------------ */
static int            force_pin = -1;
static bool           forced;           /* état stable de l'interrupteur */
static bool           raw_last;
static uint8_t        raw_count;
static source_state_t state;
static uint32_t       last_poll_ms;
static uint32_t       cur_rate;
static bool           cur_pcm = true;

void source_select_init(int pin) {
    force_pin = pin;
    if (force_pin >= 0) {
        gpio_init((uint)force_pin);
        gpio_set_dir((uint)force_pin, GPIO_IN);
        gpio_pull_up((uint)force_pin);  /* ouvert = 1 = auto, fermé = 0 = ADC */
    }
}

static void read_switch(void) {
    if (force_pin < 0) return;
    bool closed = !gpio_get((uint)force_pin);
    if (closed == raw_last) {
        if (raw_count < SWITCH_DEBOUNCE) raw_count++;
    } else {
        raw_last  = closed;
        raw_count = 1;
    }
    if (raw_count >= SWITCH_DEBOUNCE && forced != closed) {
        forced = closed;
        JBI_LOG("[source] interrupteur : %s\n", forced ? "ADC force" : "auto");
    }
}

jbi_source_t source_select_task(void) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((uint32_t)(now - last_poll_ms) < POLL_MS && state.current != SRC_NONE) {
        return state.current;
    }
    last_poll_ms = now;

    read_switch();

    jbi_source_t before = state.current;
    jbi_source_t src = source_decide(&state, forced, spdif_input_rate() != 0, now);
    if (src != before) {
        JBI_LOG("[source] -> %s\n", src == SRC_SPDIF ? "S/PDIF" : "ADC");
    }

    if (src == SRC_SPDIF) {
        cur_rate = spdif_input_rate();
        cur_pcm  = spdif_input_is_pcm();
    } else {
        cur_rate = i2s_input_rate();
        cur_pcm  = true;
    }
    uac1_capture_set_source((uint8_t)src, cur_rate,
                            cur_rate != 0 && cur_pcm && jbi_rate_is_supported(cur_rate));
    return src;
}

jbi_source_t source_selected(void) { return state.current; }
bool         source_forced(void)   { return forced; }
uint32_t     source_rate(void)     { return cur_rate; }
bool         source_is_pcm(void)   { return cur_pcm; }
