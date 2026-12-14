/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * front_panel.h — façade : boutons Haut / Bas, LED des entrées S/PDIF,
 * relais (et LED) des voies analogiques.
 *
 * Une seule LED allumée sur les sept : celle de la source choisie. La LED
 * d'une voie analogique est sur la même broche que son relais.
 */
#ifndef JBI_FRONT_PANEL_H
#define JBI_FRONT_PANEL_H

#include <stdbool.h>
#include <stdint.h>

#include "sources.h"

#define BUTTON_DEBOUNCE     3u      /* lectures identiques (toutes les 10 ms) */
#define RELAY_BREAK_MS      20u     /* tous ouverts avant d'en fermer un autre */
#define RELAY_SETTLE_MS     200u    /* son coupé après la fermeture d'un relais */

typedef struct {
    bool up;        /* Haut relâché (appui simple) */
    bool down;      /* Bas relâché (appui simple) */
    bool toggle;    /* les deux appuyés : bascule auto / manuel */
} panel_events_t;

/* Boutons (fonction pure) : anti-rebond ; un appui simple compte au
 * relâchement ; un appui sur les deux donne une seule bascule, sans appui
 * simple. */
typedef struct {
    bool    raw[2];
    uint8_t count[2];
    bool    stable[2];
    bool    chord;      /* les deux ont été appuyés pendant cet appui */
} buttons_t;
panel_events_t buttons_update(buttons_t *b, bool up_pressed, bool down_pressed);

/* Relais (fonction pure) : coupe avant contact. */
typedef struct {
    int8_t   target;      /* voie voulue, -1 = aucune */
    int8_t   closed;      /* voie fermée, -1 = aucune */
    bool     breaking;    /* tous ouverts, on attend RELAY_BREAK_MS */
    uint32_t t_open;
    uint32_t mute_until;
} relays_t;
void relays_init(relays_t *r);
/* Fait avancer la commutation ; renvoie true tant que le son doit rester
 * coupé (de la demande jusqu'à RELAY_SETTLE_MS après la fermeture). */
bool relays_update(relays_t *r, int8_t target, uint32_t now_ms);

void           front_panel_init(void);
bool           front_panel_analog_exists(int idx);  /* voie câblée (la 1 existe toujours) */
panel_events_t front_panel_buttons(void);           /* à lire toutes les 10 ms */
/* Montre la source choisie (LED, relais) ; renvoie true tant que le son
 * doit rester coupé à cause d'une commutation de relais. */
bool           front_panel_show(jbi_source_t src, uint32_t now_ms);

#endif /* JBI_FRONT_PANEL_H */
