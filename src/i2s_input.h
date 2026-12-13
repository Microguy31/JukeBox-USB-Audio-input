/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * i2s_input.h — entrée I2S esclave (ADC WM8782 en maître)
 */
#ifndef JBI_I2S_INPUT_H
#define JBI_I2S_INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* Démarre la réception (PIO2 + un canal DMA). À appeler APRÈS
 * spdif_input_init(), qui réserve les canaux DMA 0 et 1. */
void i2s_input_init(uint8_t bclk_pin, uint8_t lrclk_pin, uint8_t data_pin);

/* À appeler en boucle : vide le tampon de réception, mesure la fréquence,
 * et transmet l'audio à la carte son USB si forward est vrai. */
void i2s_input_task(bool forward);

uint32_t i2s_input_rate(void);        /* Hz, 0 = pas d'horloge */
uint32_t i2s_input_slip_count(void);  /* recadrages depuis le démarrage */

#endif /* JBI_I2S_INPUT_H */
