/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * spdif_input.h — entrées S/PDIF (bibliothèque pico_spdif_rx d'Elehobica)
 *
 * Jusqu'à JBI_NUM_SPDIF entrées, mais un seul décodeur : il est placé sur
 * l'entrée choisie, les autres sont seulement surveillées.
 */
#ifndef JBI_SPDIF_INPUT_H
#define JBI_SPDIF_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* Prépare les entrées (pins[i] = -1 : entrée absente) et démarre le
 * décodeur sur la première (PIO0, canaux DMA JBI_SPDIF_DMA_CH0/1). */
void spdif_input_init(const int8_t pins[JBI_NUM_SPDIF]);

/* Place le décodeur sur l'entrée idx (0 = S/PDIF 1). Sans effet si c'est
 * déjà elle ou si elle n'existe pas. Il lui faut ensuite quelques centaines
 * de millisecondes pour se verrouiller. */
void spdif_input_select(uint8_t idx);
int  spdif_input_selected(void);    /* entrée décodée, -1 = aucune */

/* true si un signal a été vu sur l'entrée idx depuis l'appel précédent. */
bool spdif_input_activity(uint8_t idx);
bool spdif_input_exists(uint8_t idx);   /* entrée câblée (broche configurée) */

/* À appeler en boucle : suit l'état du décodeur et vide son tampon, vers la
 * carte son USB si forward est vrai (entrée décodée = source choisie) ; dans
 * ce cas, les crêtes vont aussi à la mesure de niveau (level_meter). */
void spdif_input_task(bool forward);

/* État du décodeur, pour la LED et le debug. */
uint32_t spdif_input_rate(void);    /* Hz, 0 = pas de signal verrouillé */
bool     spdif_input_is_pcm(void);  /* false si flux non-audio (Dolby, DTS...) */

#endif /* JBI_SPDIF_INPUT_H */
