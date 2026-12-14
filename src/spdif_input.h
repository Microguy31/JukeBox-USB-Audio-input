/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * spdif_input.h — entrée S/PDIF (bibliothèque pico_spdif_rx d'Elehobica)
 */
#ifndef JBI_SPDIF_INPUT_H
#define JBI_SPDIF_INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* Démarre le récepteur sur la broche donnée (PIO0, canaux DMA JBI_SPDIF_DMA_CH0/1). */
void spdif_input_init(uint8_t data_pin);

/* À appeler en boucle : suit l'état du signal et vide le tampon de réception,
 * vers la carte son USB si forward est vrai (S/PDIF = source choisie). */
void spdif_input_task(bool forward);

/* État courant, pour la LED et le debug. */
uint32_t spdif_input_rate(void);    /* Hz, 0 = pas de signal verrouillé */
bool     spdif_input_is_pcm(void);  /* false si flux non-audio (Dolby, DTS...) */

#endif /* JBI_SPDIF_INPUT_H */
