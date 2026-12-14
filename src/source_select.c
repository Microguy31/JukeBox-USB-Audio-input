/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.c — choix de la source : 3 entrées S/PDIF et l'ADC (I2S)
 *
 * Règles (voir source_select.h) :
 *   - la dernière source S/PDIF allumée gagne (à égalité, la première dans
 *     l'ordre 1, 2, 3) ;
 *   - si la source choisie s'éteint : la dernière S/PDIF allumée encore
 *     présente, sinon l'ADC ;
 *   - le bouton passe à la source présente suivante (S/PDIF 1 -> 2 -> 3 ->
 *     ADC -> 1...), en sautant les sources éteintes.
 *
 * Un seul décodeur S/PDIF : il est placé sur l'entrée choisie ; les autres
 * entrées sont seulement surveillées (y a-t-il un signal ?), voir
 * spdif_input_activity().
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
/* Fonctions pures (testables sur PC)                                       */
/* ------------------------------------------------------------------------ */
bool presence_update(presence_t *p, bool seen, uint32_t now_ms) {
    if (seen) {
        if (!p->active) {
            p->active       = true;
            p->active_since = now_ms;
        }
        p->last_seen = now_ms;
    } else {
        p->active = false;
    }

    bool was = p->present;
    if (!p->present) {
        if (p->active && (uint32_t)(now_ms - p->active_since) >= PRESENCE_ACQUIRE_MS) {
            p->present = true;
        }
    } else if (!seen && (uint32_t)(now_ms - p->last_seen) >= PRESENCE_RELEASE_MS) {
        p->present = false;
    }
    return p->present && !was;
}

static bool is_present(jbi_source_t s, const source_inputs_t *in) {
    if (s == SRC_ADC) return in->adc_present;
    if (source_is_spdif(s)) return in->present[s - SRC_SPDIF1];
    return false;
}

/* Ordre du bouton : S/PDIF 1 -> 2 -> 3 -> ADC -> S/PDIF 1... */
static jbi_source_t next_in_cycle(jbi_source_t s) {
    if (s == SRC_ADC || s == SRC_NONE) return SRC_SPDIF1;
    if (s + 1 < SRC_SPDIF1 + JBI_NUM_SPDIF) return (jbi_source_t)(s + 1);
    return SRC_ADC;
}

/* Source de repli : la dernière S/PDIF allumée encore présente, sinon l'ADC. */
static jbi_source_t fallback(const source_state_t *st, const source_inputs_t *in) {
    int best = -1;
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        if (in->present[i] && (best < 0 || st->seq[i] > st->seq[best])) best = i;
    }
    return best >= 0 ? (jbi_source_t)(SRC_SPDIF1 + best) : SRC_ADC;
}

jbi_source_t source_decide(source_state_t *st, const source_inputs_t *in) {
    if (st->current == SRC_NONE) st->current = SRC_ADC;     /* démarrage */

    /* 1. Une source vient de s'allumer : elle prend la main. Numérotées de
     *    la dernière à la première, pour qu'à égalité la première gagne. */
    int newest = -1;
    for (int i = JBI_NUM_SPDIF - 1; i >= 0; i--) {
        if (in->switched_on[i]) {
            st->seq[i] = ++st->next_seq;
            newest = i;
        }
    }
    if (newest >= 0) {
        st->current = (jbi_source_t)(SRC_SPDIF1 + newest);
        return st->current;
    }

    /* 2. Bouton : source présente suivante (on revient au point de départ
     *    si aucune autre n'est présente). */
    if (in->button) {
        jbi_source_t s = st->current;
        for (int n = 0; n <= JBI_NUM_SPDIF; n++) {
            s = next_in_cycle(s);
            if (is_present(s, in)) {
                st->current = s;
                break;
            }
        }
    }

    /* 3. La source choisie s'est éteinte : repli. */
    if (!is_present(st->current, in)) st->current = fallback(st, in);
    return st->current;
}

/* ------------------------------------------------------------------------ */
/* Lecture des entrées et du bouton                                         */
/* ------------------------------------------------------------------------ */
static int            button_pin = -1;
static bool           btn_raw_last;     /* true = appuyé */
static bool           btn_stable;
static uint8_t        btn_count;
static presence_t     presence[JBI_NUM_SPDIF];
static source_state_t state;
static source_inputs_t last_in;
static uint32_t       last_poll_ms;
static uint32_t       cur_rate;
static bool           cur_pcm = true;

void source_select_init(int pin) {
    button_pin = pin;
    if (button_pin >= 0) {
        gpio_init((uint)button_pin);
        gpio_set_dir((uint)button_pin, GPIO_IN);
        gpio_pull_up((uint)button_pin);     /* relâché = 1, appuyé = 0 */
    }
}

/* Renvoie true à chaque nouvel appui (anti-rebond : BUTTON_DEBOUNCE lectures). */
static bool read_button(void) {
    if (button_pin < 0) return false;
    bool pressed = !gpio_get((uint)button_pin);
    if (pressed == btn_raw_last) {
        if (btn_count < BUTTON_DEBOUNCE) btn_count++;
    } else {
        btn_raw_last = pressed;
        btn_count    = 1;
    }
    if (btn_count >= BUTTON_DEBOUNCE && btn_stable != pressed) {
        btn_stable = pressed;
        return pressed;
    }
    return false;
}

#ifdef JBI_DEBUG
static const char *source_name(jbi_source_t s) {
    switch (s) {
    case SRC_SPDIF1: return "S/PDIF 1";
    case SRC_SPDIF2: return "S/PDIF 2";
    case SRC_SPDIF3: return "S/PDIF 3";
    case SRC_ADC:    return "ADC";
    default:         return "aucune";
    }
}
#endif

jbi_source_t source_select_task(void) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((uint32_t)(now - last_poll_ms) < POLL_MS && state.current != SRC_NONE) {
        return state.current;
    }
    last_poll_ms = now;

    source_inputs_t in = { 0 };
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        bool seen = spdif_input_activity((uint8_t)i);
        in.switched_on[i] = presence_update(&presence[i], seen, now);
        in.present[i]     = presence[i].present;
        if (in.switched_on[i]) JBI_LOG("[source] S/PDIF %d allume\n", i + 1);
        if (!in.present[i] && last_in.present[i]) JBI_LOG("[source] S/PDIF %d eteint\n", i + 1);
    }
    in.adc_present = i2s_input_rate() != 0;
    in.button      = read_button();
    if (in.button) JBI_LOG("[source] bouton\n");
    last_in = in;

    jbi_source_t before = state.current;
    jbi_source_t src = source_decide(&state, &in);
    if (src != before) JBI_LOG("[source] -> %s\n", source_name(src));

    /* Le décodeur suit la source choisie (une seule entrée décodée). */
    if (source_is_spdif(src)) {
        spdif_input_select((uint8_t)(src - SRC_SPDIF1));
        bool on_it = spdif_input_selected() == (int)(src - SRC_SPDIF1);
        cur_rate = on_it ? spdif_input_rate() : 0;
        cur_pcm  = on_it ? spdif_input_is_pcm() : true;
    } else {
        cur_rate = i2s_input_rate();
        cur_pcm  = true;
    }
    uac1_capture_set_source((uint8_t)src, cur_rate,
                            cur_rate != 0 && cur_pcm && jbi_rate_is_supported(cur_rate));
    return src;
}

jbi_source_t source_selected(void) { return state.current; }
uint32_t     source_rate(void)     { return cur_rate; }
bool         source_is_pcm(void)   { return cur_pcm; }

bool source_present(jbi_source_t s) {
    return is_present(s, &last_in);
}
