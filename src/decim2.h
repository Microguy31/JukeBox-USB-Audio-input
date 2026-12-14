/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * decim2.h — division par 2 de la fréquence d'échantillonnage (décimation)
 *
 * Filtre passe-bas demi-bande puis un échantillon sur deux :
 * 88,2 kHz -> 44,1 kHz, 96 kHz -> 48 kHz. Stéréo, 24 bits. Voir decim2.c.
 */
#ifndef JBI_DECIM2_H
#define JBI_DECIM2_H

#include <stdint.h>

#include "halfband_coefs.h"

typedef struct {
    /* Historique des trames (gauche, droite), écrit en double pour que la
     * fenêtre du filtre soit toujours d'un seul tenant. */
    int32_t  hist[2 * HALFBAND_TAPS][2];
    uint32_t idx;       /* plus ancienne trame de la fenêtre */
    uint32_t phase;     /* 1 : la prochaine trame donne un échantillon de sortie */
} decim2_t;

/* Remet le filtre à zéro (historique silencieux). */
void decim2_reset(decim2_t *d);

/* Filtre `frames` trames I2S (mots de 32 bits, échantillon 24 bits cadré à
 * gauche, gauche puis droite) et écrit dans `out` les trames de sortie
 * (échantillons 24 bits signés, gauche puis droite). Renvoie le nombre de
 * trames écrites : la moitié de l'entrée, à une près selon l'appel précédent.
 * `out` doit pouvoir recevoir (frames + 1) / 2 trames. */
uint32_t decim2_process_i2s(decim2_t *d, const uint32_t *words, uint32_t frames,
                            int32_t *out);

#endif /* JBI_DECIM2_H */
