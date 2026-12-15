/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * level_meter.h — détection d'un son très faible sur la source écoutée
 *
 * « Son faible » : aucune crête au-dessus de -60 dBFS pendant 10 s. Un blanc
 * entre deux morceaux (2 à 4 s) ou un passage calme ne suffit pas.
 */
#ifndef JBI_LEVEL_METER_H
#define JBI_LEVEL_METER_H

#include <stdbool.h>
#include <stdint.h>

#define LEVEL_WINDOW_MS     100u
#define LEVEL_QUIET_MS      10000u
#define LEVEL_QUIET_PEAK    8389u       /* -60 dBFS sur 24 bits (2^23 / 1000) */

typedef struct {
    uint32_t window_peak;   /* plus forte crête de la fenêtre en cours */
    uint32_t window_start;
    uint32_t last_loud;     /* dernière fenêtre au-dessus du seuil */
} level_meter_t;

/* Fonctions pures (testables sur PC). */
void level_meter_reset(level_meter_t *m, uint32_t now_ms);
void level_meter_feed(level_meter_t *m, uint32_t peak);    /* crête d'un bloc, en valeur absolue 24 bits */
bool level_meter_tick(level_meter_t *m, uint32_t now_ms);  /* true = son faible */

/* Instance du module : la source écoutée y verse ses crêtes. */
void level_feed_lr(uint32_t peak_l, uint32_t peak_r);   /* crêtes d'un bloc, par voie */
void level_feed(uint32_t peak);                         /* même crête sur les deux voies */
/* Crêtes par voie depuis l'appel précédent (vumètre), puis remise à zéro. */
void level_take(uint32_t *peak_l, uint32_t *peak_r);
void level_reset(uint32_t now_ms);
bool level_tick(uint32_t now_ms);
bool level_quiet(void);

/* Crête (valeur absolue) d'un échantillon 24 bits signé. */
static inline uint32_t level_abs24(int32_t s) {
    return s < 0 ? (uint32_t)(-s) : (uint32_t)s;
}

#endif /* JBI_LEVEL_METER_H */
