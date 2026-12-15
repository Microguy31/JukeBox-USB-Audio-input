/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.h — choix de la source : 3 entrées S/PDIF et 4 voies
 * analogiques (relais vers l'ADC), en mode automatique ou manuel.
 *
 * Auto (au démarrage) :
 *   - la dernière source S/PDIF allumée gagne (à égalité, la première dans
 *     l'ordre 1, 2, 3) ;
 *   - si la source choisie s'éteint : la dernière S/PDIF allumée encore
 *     présente, sinon la dernière voie analogique choisie ;
 *   - Haut / Bas parcourent les S/PDIF allumées et les voies analogiques
 *     (si l'ADC a ses horloges) ; ce choix tient jusqu'à ce qu'une source
 *     S/PDIF s'allume ou que la source choisie s'éteigne.
 * Manuel : rien ne change tout seul ; Haut / Bas parcourent toutes les
 *   entrées câblées, même sans signal.
 * Haut et Bas ensemble : bascule auto / manuel.
 *
 * Ordre de parcours : S/PDIF 1, 2, 3, voies analogiques 1, 2, 3, 4.
 *
 * Une entrée S/PDIF est « allumée » quand son signal est là sans
 * interruption depuis 300 ms, et « éteinte » après 2 s sans signal : une
 * coupure brève (changement de fréquence, de piste) ne change rien.
 */
#ifndef JBI_SOURCE_SELECT_H
#define JBI_SOURCE_SELECT_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "sources.h"

typedef enum {
    MODE_AUTO   = 0,
    MODE_MANUAL = 1,
} jbi_mode_t;

#define PRESENCE_ACQUIRE_MS  300u    /* signal continu depuis... -> source allumée */
#define PRESENCE_RELEASE_MS  2000u   /* plus de signal depuis... -> source éteinte */

/* Présence d'une entrée S/PDIF, avec hystérésis. */
typedef struct {
    bool     present;       /* source allumée (état stable) */
    bool     active;        /* signal vu à la dernière lecture */
    uint32_t active_since;  /* début du signal ininterrompu */
    uint32_t last_seen;     /* dernière lecture avec du signal */
} presence_t;

/* Met à jour une présence avec la lecture du moment ; renvoie true si la
 * source vient de s'allumer. Fonction pure (testable sur PC). */
bool presence_update(presence_t *p, bool seen, uint32_t now_ms);

/* Mémoire de la décision. */
typedef struct {
    jbi_mode_t   mode;
    jbi_source_t current;
    jbi_source_t last_analog;          /* voie analogique de repli */
    uint32_t     seq[JBI_NUM_SPDIF];   /* ordre d'allumage (plus grand = plus récent) */
    uint32_t     next_seq;
} source_state_t;

/* Ce que la décision observe à un instant donné. */
typedef struct {
    bool spdif_exists[JBI_NUM_SPDIF];   /* entrée câblée (broche configurée) */
    bool present[JBI_NUM_SPDIF];        /* entrées S/PDIF allumées */
    bool switched_on[JBI_NUM_SPDIF];    /* ... qui viennent de s'allumer */
    bool analog_exists[JBI_NUM_ANALOG]; /* voies analogiques câblées */
    bool adc_present;                   /* horloges de l'ADC présentes */
    bool up, down, toggle;              /* événements des boutons (ou de l'ordinateur) */
    jbi_source_t select;                /* choix direct (ordinateur), SRC_NONE = aucun */
    int8_t       set_mode;              /* mode imposé (ordinateur), -1 = aucun */
} source_inputs_t;

/* Décision pure (testable sur PC) : renvoie la source choisie. */
jbi_source_t source_decide(source_state_t *st, const source_inputs_t *in);

/* À appeler après spdif_input_init(), i2s_input_init() et front_panel_init(). */
void source_select_init(void);

/* À appeler en boucle : toutes les 10 ms, lit les entrées et les boutons,
 * décide de la source, place le décodeur S/PDIF et les relais, et informe
 * la carte son USB. Renvoie la source à transmettre. */
jbi_source_t source_select_task(void);

/* Demandes de l'ordinateur (port série USB), prises en compte au prochain
 * passage de source_select_task(), avec les mêmes règles que les boutons. */
void source_request_select(jbi_source_t s);
void source_request_step(int dir);              /* +1 suivante, -1 précédente */
void source_request_mode(jbi_mode_t mode);
bool source_exists(jbi_source_t s);             /* entrée câblée */
bool source_can_select(jbi_source_t s);         /* choisissable maintenant (mode, présence) */

jbi_source_t source_selected(void);
jbi_mode_t   source_mode(void);
bool         source_present(jbi_source_t s);  /* pour le debug */
uint32_t     source_rate(void);         /* fréquence de la source choisie, 0 = rien */
bool         source_is_pcm(void);       /* false = flux non-audio sur le S/PDIF */
bool         source_is_quiet(void);     /* son très faible depuis 10 s */
uint32_t     source_presses(void);      /* actions sur les boutons de façade depuis le démarrage */

#endif /* JBI_SOURCE_SELECT_H */
