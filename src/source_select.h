/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * source_select.h — choix de la source : S/PDIF ou ADC (I2S)
 *
 * Interrupteur ouvert  : automatique. Le S/PDIF passe en priorité dès qu'il
 *                        est verrouillé depuis 300 ms ; retour à l'ADC après
 *                        2 s sans signal S/PDIF.
 * Interrupteur fermé   : ADC forcé (broche tirée à la masse).
 */
#ifndef JBI_SOURCE_SELECT_H
#define JBI_SOURCE_SELECT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SRC_NONE  = 0,
    SRC_SPDIF = 1,
    SRC_ADC   = 2,
} jbi_source_t;

#define SPDIF_ACQUIRE_MS   300u     /* S/PDIF verrouillé depuis... -> on y passe */
#define SPDIF_RELEASE_MS   2000u    /* S/PDIF perdu depuis... -> retour à l'ADC */
#define SWITCH_DEBOUNCE    3u       /* lectures identiques (toutes les 10 ms) */

/* Mémoire de la décision automatique. */
typedef struct {
    jbi_source_t current;
    bool         spdif_locked;      /* état S/PDIF à la dernière décision */
    uint32_t     since_ms;          /* depuis quand cet état dure */
} source_state_t;

/* Décision pure (testable sur PC) : nouvelle source selon le forçage,
 * l'état du S/PDIF et l'heure. */
jbi_source_t source_decide(source_state_t *st, bool force_adc,
                           bool spdif_locked, uint32_t now_ms);

/* force_pin : GPIO de l'interrupteur « ADC forcé » (-1 = aucun). */
void source_select_init(int force_pin);

/* À appeler en boucle : relit l'interrupteur et les entrées (toutes les
 * 10 ms), décide de la source, informe la carte son USB, et renvoie la
 * source à transmettre. */
jbi_source_t source_select_task(void);

jbi_source_t source_selected(void);
bool         source_forced(void);       /* interrupteur fermé */
uint32_t     source_rate(void);         /* fréquence de la source choisie, 0 = rien */
bool         source_is_pcm(void);       /* false = flux non-audio sur le S/PDIF */

#endif /* JBI_SOURCE_SELECT_H */
