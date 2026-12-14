/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * i2s_input.h — entrée I2S esclave (ADC WM8782 en maître)
 */
#ifndef JBI_I2S_INPUT_H
#define JBI_I2S_INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* Démarre la réception (PIO2 + un canal DMA, jamais un de ceux du S/PDIF). */
void i2s_input_init(uint8_t bclk_pin, uint8_t lrclk_pin, uint8_t data_pin);

/* À appeler en boucle : vide le tampon de réception, mesure la fréquence,
 * et transmet l'audio à la carte son USB si forward est vrai. */
void i2s_input_task(bool forward);

/* Fréquence livrée à la carte son (Hz, 0 = pas d'horloge) : la moitié de la
 * fréquence mesurée quand la division par 2 est active (88,2 -> 44,1 kHz). */
uint32_t i2s_input_rate(void);
uint32_t i2s_input_raw_rate(void);    /* fréquence mesurée sur l'I2S (Hz) */
uint32_t i2s_input_slip_count(void);  /* recadrages depuis le démarrage */

#endif /* JBI_I2S_INPUT_H */
