/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.h — choix de la source : 3 entrées S/PDIF et l'ADC (I2S)
 *
 * Automatique : la dernière source S/PDIF allumée gagne. Si la source
 * choisie s'éteint, on revient à la dernière encore allumée, sinon à l'ADC.
 *
 * Bouton poussoir : chaque pression passe à la source présente suivante,
 * dans l'ordre S/PDIF 1 -> 2 -> 3 -> ADC -> S/PDIF 1..., en sautant les
 * sources éteintes. Un choix au bouton tient jusqu'à ce qu'une source
 * s'allume (elle prend la main) ou que la source choisie s'éteigne.
 *
 * Une entrée S/PDIF est « présente » (source allumée) quand son signal est
 * là sans interruption depuis 300 ms, et « absente » après 2 s sans signal :
 * une coupure brève (changement de fréquence, de piste) ne change rien.
 */
#ifndef JBI_SOURCE_SELECT_H
#define JBI_SOURCE_SELECT_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

typedef enum {
    SRC_NONE   = 0,
    SRC_SPDIF1 = 1,
    SRC_SPDIF2 = 2,
    SRC_SPDIF3 = 3,
    SRC_ADC    = 4,
} jbi_source_t;

static inline bool source_is_spdif(jbi_source_t s) {
    return s >= SRC_SPDIF1 && s < SRC_SPDIF1 + JBI_NUM_SPDIF;
}

#define PRESENCE_ACQUIRE_MS  300u    /* signal continu depuis... -> source allumée */
#define PRESENCE_RELEASE_MS  2000u   /* plus de signal depuis... -> source éteinte */
#define BUTTON_DEBOUNCE      3u      /* lectures identiques (toutes les 10 ms) */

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
    jbi_source_t current;
    uint32_t     seq[JBI_NUM_SPDIF];   /* ordre d'allumage (plus grand = plus récent) */
    uint32_t     next_seq;
} source_state_t;

/* Ce que la décision observe à un instant donné. */
typedef struct {
    bool present[JBI_NUM_SPDIF];       /* entrées S/PDIF allumées */
    bool switched_on[JBI_NUM_SPDIF];   /* ... qui viennent de s'allumer */
    bool adc_present;                  /* horloges de l'ADC présentes */
    bool button;                       /* une pression du bouton */
} source_inputs_t;

/* Décision pure (testable sur PC) : renvoie la source choisie. */
jbi_source_t source_decide(source_state_t *st, const source_inputs_t *in);

/* button_pin : GPIO du bouton poussoir vers la masse (-1 = aucun).
 * À appeler après spdif_input_init() et i2s_input_init(). */
void source_select_init(int button_pin);

/* À appeler en boucle : toutes les 10 ms, lit les entrées et le bouton,
 * décide de la source, place le décodeur S/PDIF sur la bonne entrée et
 * informe la carte son USB. Renvoie la source à transmettre. */
jbi_source_t source_select_task(void);

jbi_source_t source_selected(void);
bool         source_present(jbi_source_t s);  /* pour le debug */
uint32_t     source_rate(void);         /* fréquence de la source choisie, 0 = rien */
bool         source_is_pcm(void);       /* false = flux non-audio sur le S/PDIF */

/* Numéro affiché par la LED : 1 à 3 pour les S/PDIF, 4 pour l'ADC. */
static inline uint8_t source_number(jbi_source_t s) {
    return s == SRC_ADC ? 4u : (uint8_t)s;
}

#endif /* JBI_SOURCE_SELECT_H */
