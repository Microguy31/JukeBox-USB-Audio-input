/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * level_meter.c — détection d'un son très faible sur la source écoutée
 *
 * Les entrées versent la crête de chaque bloc reçu (level_feed) ; toutes
 * les 100 ms, la plus forte crête de la fenêtre est comparée au seuil. Le
 * son est déclaré faible quand aucune fenêtre n'a dépassé -60 dBFS depuis
 * 10 s : un blanc de changement de piste n'y suffit pas.
 */
#include "level_meter.h"

void level_meter_reset(level_meter_t *m, uint32_t now_ms) {
    m->window_peak  = 0;
    m->window_start = now_ms;
    m->last_loud    = now_ms;
}

void level_meter_feed(level_meter_t *m, uint32_t peak) {
    if (peak > m->window_peak) m->window_peak = peak;
}

bool level_meter_tick(level_meter_t *m, uint32_t now_ms) {
    if ((uint32_t)(now_ms - m->window_start) >= LEVEL_WINDOW_MS) {
        if (m->window_peak >= LEVEL_QUIET_PEAK) m->last_loud = now_ms;
        m->window_peak  = 0;
        m->window_start = now_ms;
    }
    return (uint32_t)(now_ms - m->last_loud) >= LEVEL_QUIET_MS;
}

static level_meter_t meter;
static bool          quiet;

void level_feed(uint32_t peak)   { level_meter_feed(&meter, peak); }
void level_reset(uint32_t now_ms) { level_meter_reset(&meter, now_ms); quiet = false; }
bool level_tick(uint32_t now_ms) { quiet = level_meter_tick(&meter, now_ms); return quiet; }
bool level_quiet(void)           { return quiet; }
