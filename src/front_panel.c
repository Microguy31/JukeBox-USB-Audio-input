/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * front_panel.c — façade : boutons Haut / Bas, LED des entrées S/PDIF,
 * relais (et LED) des voies analogiques.
 *
 * Relais : pour ne jamais relier deux sources entre elles, on ouvre d'abord
 * le relais fermé, on attend RELAY_BREAK_MS, puis on ferme le nouveau. Le
 * son reste coupé jusqu'à RELAY_SETTLE_MS après la fermeture : le claquement
 * du contact et la reprise des condensateurs de liaison ne s'entendent pas.
 */
#include "pico/stdlib.h"

#include "config.h"
#include "front_panel.h"

/* ------------------------------------------------------------------------ */
/* Fonctions pures (testables sur PC)                                       */
/* ------------------------------------------------------------------------ */
panel_events_t buttons_update(buttons_t *b, bool up_pressed, bool down_pressed) {
    panel_events_t ev = { 0 };
    const bool in[2]  = { up_pressed, down_pressed };
    const bool was[2] = { b->stable[0], b->stable[1] };

    for (int i = 0; i < 2; i++) {
        if (in[i] == b->raw[i]) {
            if (b->count[i] < BUTTON_DEBOUNCE) b->count[i]++;
        } else {
            b->raw[i]   = in[i];
            b->count[i] = 1;
        }
        if (b->count[i] >= BUTTON_DEBOUNCE) b->stable[i] = in[i];
    }

    /* Les deux appuyés en même temps : une bascule, une seule fois. */
    if (b->stable[0] && b->stable[1] && !b->chord) {
        b->chord  = true;
        ev.toggle = true;
    }
    /* Relâchement : appui simple, sauf après un appui sur les deux. */
    if (was[0] && !b->stable[0] && !b->chord) ev.up = true;
    if (was[1] && !b->stable[1] && !b->chord) ev.down = true;
    if (!b->stable[0] && !b->stable[1]) b->chord = false;   /* tout est relâché */
    return ev;
}

void relays_init(relays_t *r) {
    *r = (relays_t){ .target = -1, .closed = -1 };
}

bool relays_update(relays_t *r, int8_t target, uint32_t now_ms) {
    if (target != r->target) {
        r->target = target;
        if (r->closed >= 0) {               /* d'abord ouvrir */
            r->closed   = -1;
            r->breaking = true;
            r->t_open   = now_ms;
        } else {                            /* rien d'ouvert : on peut fermer tout de suite */
            r->breaking = target >= 0;
            r->t_open   = now_ms - RELAY_BREAK_MS;
        }
    }
    if (r->breaking && (uint32_t)(now_ms - r->t_open) >= RELAY_BREAK_MS) {
        r->breaking = false;
        if (r->target >= 0) {
            r->closed     = r->target;
            r->mute_until = now_ms + RELAY_SETTLE_MS;
        }
    }
    return r->target >= 0 && (r->breaking || (int32_t)(r->mute_until - now_ms) > 0);
}

/* ------------------------------------------------------------------------ */
/* Broches                                                                  */
/* ------------------------------------------------------------------------ */
static const int8_t spdif_led_pins[JBI_NUM_SPDIF] = {
    JBI_SPDIF1_LED_PIN, JBI_SPDIF2_LED_PIN, JBI_SPDIF3_LED_PIN,
};
static const int8_t analog_pins[JBI_NUM_ANALOG] = {
    JBI_ANALOG1_PIN, JBI_ANALOG2_PIN, JBI_ANALOG3_PIN, JBI_ANALOG4_PIN,
};
static int       up_pin   = JBI_BUTTON_UP_PIN;
static int       down_pin = JBI_BUTTON_DOWN_PIN;
static buttons_t buttons;
static relays_t  relays;

/* Niveau de la broche d'un relais (et de sa LED). */
static inline bool relay_level(bool on) {
    return JBI_RELAY_ACTIVE_LOW ? !on : on;
}

static void output_init(int pin, bool level) {
    if (pin < 0) return;
    gpio_init((uint)pin);
    gpio_put((uint)pin, level);
    gpio_set_dir((uint)pin, GPIO_OUT);
}

static void button_init(int pin) {
    if (pin < 0) return;
    gpio_init((uint)pin);
    gpio_set_dir((uint)pin, GPIO_IN);
    gpio_pull_up((uint)pin);                /* relâché = 1, appuyé = 0 */
}

void front_panel_init(void) {
    for (int i = 0; i < JBI_NUM_SPDIF; i++) output_init(spdif_led_pins[i], false);
    for (int i = 0; i < JBI_NUM_ANALOG; i++) output_init(analog_pins[i], relay_level(false));
    button_init(up_pin);
    button_init(down_pin);
    relays_init(&relays);
}

bool front_panel_analog_exists(int idx) {
    return idx == 0 || (idx > 0 && idx < JBI_NUM_ANALOG && analog_pins[idx] >= 0);
}

panel_events_t front_panel_buttons(void) {
    bool up   = up_pin   >= 0 && !gpio_get((uint)up_pin);
    bool down = down_pin >= 0 && !gpio_get((uint)down_pin);
    return buttons_update(&buttons, up, down);
}

bool front_panel_show(jbi_source_t src, uint32_t now_ms) {
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        if (spdif_led_pins[i] >= 0) gpio_put((uint)spdif_led_pins[i], (int)src == SRC_SPDIF1 + i);
    }
    int8_t target = source_is_analog(src) ? (int8_t)source_analog_index(src) : -1;
    bool   muted  = relays_update(&relays, target, now_ms);
    for (int i = 0; i < JBI_NUM_ANALOG; i++) {
        if (analog_pins[i] >= 0) gpio_put((uint)analog_pins[i], relay_level(relays.closed == i));
    }
    return muted;
}
