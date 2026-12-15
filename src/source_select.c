/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.c — choix de la source : 3 entrées S/PDIF et 4 voies
 * analogiques (relais vers l'ADC), en mode automatique ou manuel.
 *
 * Règles : voir source_select.h.
 *
 * Un seul décodeur S/PDIF : il est placé sur l'entrée choisie ; les autres
 * entrées sont seulement surveillées (y a-t-il un signal ?), voir
 * spdif_input_activity(). Un seul ADC : les relais (front_panel.c) lui
 * amènent la voie analogique choisie.
 */
#include "pico/stdlib.h"

#include "config.h"
#include "front_panel.h"
#include "i2s_input.h"
#include "level_meter.h"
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

/* La source peut-elle être choisie dans ce mode ? */
static bool available(jbi_source_t s, jbi_mode_t mode, const source_inputs_t *in) {
    if (source_is_spdif(s)) {
        int i = source_spdif_index(s);
        return in->spdif_exists[i] && (mode == MODE_MANUAL || in->present[i]);
    }
    if (source_is_analog(s)) {
        int i = source_analog_index(s);
        return in->analog_exists[i] && (mode == MODE_MANUAL || in->adc_present);
    }
    return false;
}

static jbi_source_t cycle_next(jbi_source_t s) {
    return (s >= SRC_LAST || s < SRC_FIRST) ? SRC_FIRST : (jbi_source_t)(s + 1);
}
static jbi_source_t cycle_prev(jbi_source_t s) {
    return (s <= SRC_FIRST || s > SRC_LAST) ? SRC_LAST : (jbi_source_t)(s - 1);
}

/* Repli (auto) : la dernière S/PDIF allumée encore présente, sinon la
 * dernière voie analogique choisie. */
static jbi_source_t fallback(const source_state_t *st, const source_inputs_t *in) {
    int best = -1;
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        if (in->spdif_exists[i] && in->present[i] && (best < 0 || st->seq[i] > st->seq[best])) {
            best = i;
        }
    }
    return best >= 0 ? (jbi_source_t)(SRC_SPDIF1 + best) : st->last_analog;
}

jbi_source_t source_decide(source_state_t *st, const source_inputs_t *in) {
    if (st->current == SRC_NONE) {                      /* démarrage */
        st->current     = SRC_ANA1;
        st->last_analog = SRC_ANA1;
    }

    /* Ordre d'allumage, tenu à jour dans les deux modes (pour le repli).
     * Numérotées de la dernière à la première : à égalité, la première gagne. */
    int newest = -1;
    for (int i = JBI_NUM_SPDIF - 1; i >= 0; i--) {
        if (in->switched_on[i] && in->spdif_exists[i]) {
            st->seq[i] = ++st->next_seq;
            newest = i;
        }
    }

    if (in->toggle) st->mode = (st->mode == MODE_AUTO) ? MODE_MANUAL : MODE_AUTO;
    if (in->set_mode == MODE_AUTO || in->set_mode == MODE_MANUAL) st->mode = (jbi_mode_t)in->set_mode;

    if (st->mode == MODE_AUTO && newest >= 0) {
        /* Une source S/PDIF vient de s'allumer : elle prend la main. */
        st->current = (jbi_source_t)(SRC_SPDIF1 + newest);
    } else if (in->select != SRC_NONE) {
        /* Choix direct de l'ordinateur, s'il est possible dans ce mode. */
        if (available(in->select, st->mode, in)) st->current = in->select;
    } else if (in->up || in->down) {
        /* Source suivante / précédente parmi celles disponibles ; on revient
         * au point de départ si aucune autre ne l'est. */
        jbi_source_t s = st->current;
        for (int n = SRC_FIRST; n <= SRC_LAST; n++) {
            s = in->up ? cycle_next(s) : cycle_prev(s);
            if (available(s, st->mode, in)) {
                st->current = s;
                break;
            }
        }
    }

    /* Auto : la source choisie a disparu -> repli. */
    if (st->mode == MODE_AUTO && !available(st->current, MODE_AUTO, in)) {
        st->current = fallback(st, in);
    }

    if (source_is_analog(st->current)) st->last_analog = st->current;
    return st->current;
}

/* ------------------------------------------------------------------------ */
/* Lecture des entrées, sorties                                             */
/* ------------------------------------------------------------------------ */
static presence_t      presence[JBI_NUM_SPDIF];
static source_state_t  state;
static source_inputs_t last_in;
static uint32_t        last_poll_ms;
static uint32_t        cur_rate;
static bool            cur_pcm = true;
static jbi_source_t    level_src = SRC_NONE;    /* source mesurée par level_meter */
static jbi_source_t    req_select = SRC_NONE;   /* demandes de l'ordinateur */
static uint32_t        presses;                 /* actions sur les boutons de façade */
static int             req_step;
static int8_t          req_mode = -1;

void source_select_init(void) {
    state.mode = MODE_AUTO;
}

static const char *source_name(jbi_source_t s) {
    static const char *const names[] = {
        "aucune", "S/PDIF 1", "S/PDIF 2", "S/PDIF 3",
        "analogique 1", "analogique 2", "analogique 3", "analogique 4",
    };
    return ((unsigned)s <= SRC_LAST) ? names[s] : "?";
}

jbi_source_t source_select_task(void) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((uint32_t)(now - last_poll_ms) < POLL_MS && state.current != SRC_NONE) {
        return state.current;
    }
    last_poll_ms = now;

    source_inputs_t in = { 0 };
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        in.spdif_exists[i] = spdif_input_exists((uint8_t)i);
        bool seen = spdif_input_activity((uint8_t)i);
        in.switched_on[i] = presence_update(&presence[i], seen, now);
        in.present[i]     = presence[i].present;
        if (in.switched_on[i]) JBI_LOG("[source] S/PDIF %d allume\n", i + 1);
        if (!in.present[i] && last_in.present[i]) JBI_LOG("[source] S/PDIF %d eteint\n", i + 1);
    }
    for (int i = 0; i < JBI_NUM_ANALOG; i++) in.analog_exists[i] = front_panel_analog_exists(i);
    in.adc_present = i2s_input_rate() != 0;

    panel_events_t ev = front_panel_buttons();
    if (ev.up || ev.down || ev.toggle) presses++;   /* l'ordinateur le voit (status) */
    in.up       = ev.up   || req_step > 0;
    in.down     = ev.down || req_step < 0;
    in.toggle   = ev.toggle;
    in.select   = req_select;
    in.set_mode = req_mode;
    req_select  = SRC_NONE;
    req_step    = 0;
    req_mode    = -1;
    last_in = in;

    jbi_source_t before      = state.current;
    jbi_mode_t   mode_before = state.mode;
    jbi_source_t src = source_decide(&state, &in);
    if (state.mode != mode_before) {
        JBI_LOG("[source] mode %s\n", state.mode == MODE_AUTO ? "auto" : "manuel");
    }
    if (src != before) JBI_LOG("[source] -> %s\n", source_name(src));
    (void)mode_before;
    (void)before;

    /* Façade : LED et relais ; son coupé pendant la commutation des relais. */
    bool muted = front_panel_show(src, now);

    /* Le décodeur S/PDIF suit la source choisie (une seule entrée décodée). */
    if (source_is_spdif(src)) {
        int idx = source_spdif_index(src);
        spdif_input_select((uint8_t)idx);
        bool on_it = spdif_input_selected() == idx;
        cur_rate = on_it ? spdif_input_rate() : 0;
        cur_pcm  = on_it ? spdif_input_is_pcm() : true;
    } else {
        cur_rate = i2s_input_rate();
        cur_pcm  = true;
    }

    /* Niveau sonore : mesuré sur la source écoutée, repris à zéro à chaque
     * changement de source. */
    if (src != level_src) {
        level_src = src;
        level_reset(now);
    }
    level_tick(now);

    uac1_capture_set_source((uint8_t)src, cur_rate,
                            cur_rate != 0 && cur_pcm && !muted &&
                            jbi_rate_is_supported(cur_rate));
    return src;
}

void source_request_select(jbi_source_t s) { req_select = s; }
void source_request_step(int dir)           { req_step = dir; }
void source_request_mode(jbi_mode_t mode)   { req_mode = (int8_t)mode; }

bool source_exists(jbi_source_t s) {
    if (source_is_spdif(s))  return spdif_input_exists((uint8_t)source_spdif_index(s));
    if (source_is_analog(s)) return front_panel_analog_exists(source_analog_index(s));
    return false;
}

bool source_can_select(jbi_source_t s) {
    return available(s, state.mode, &last_in);
}

jbi_source_t source_selected(void) { return state.current; }
jbi_mode_t   source_mode(void)     { return state.mode; }
uint32_t     source_rate(void)     { return cur_rate; }
bool         source_is_pcm(void)   { return cur_pcm; }
bool         source_is_quiet(void) { return level_quiet(); }
uint32_t     source_presses(void)  { return presses; }

bool source_present(jbi_source_t s) {
    return available(s, MODE_AUTO, &last_in);
}
