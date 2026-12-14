/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * decim2.c — division par 2 de la fréquence d'échantillonnage (décimation)
 *
 * Garder un échantillon sur deux ne suffit pas : tout ce qui se trouve entre
 * la moitié de la nouvelle fréquence et l'ancienne (22,05 à 44,1 kHz pour
 * 88,2 -> 44,1 kHz : souffle ultrasonore de l'ADC, du préampli...) se
 * replierait dans l'audible. On filtre donc d'abord avec un passe-bas
 * demi-bande à phase linéaire, plat jusqu'à 20 kHz et qui atténue de plus
 * de 110 dB au-delà de 24,1 kHz (voir halfband_coefs.h), et on ne calcule
 * ce filtre que pour les échantillons gardés.
 *
 * Calcul en entiers : échantillons 24 bits, coefficients Q31, sommes sur
 * 64 bits, arrondi au plus proche puis écrêtage à 24 bits. Un filtre
 * demi-bande a une prise sur deux nulle et il est symétrique : 37
 * multiplications par voie et par échantillon de sortie pour 147 prises.
 * Retard : 73 échantillons d'entrée (0,8 ms à 88,2 kHz).
 */
#include <string.h>

#include "pico.h"           /* __not_in_flash_func */

#include "decim2.h"

#define CENTER      ((HALFBAND_TAPS - 1) / 2)   /* 2K - 1 */
#define S24_MAX     8388607
#define S24_MIN     (-8388608)

void decim2_reset(decim2_t *d) {
    memset(d, 0, sizeof(*d));
}

static inline int32_t round_clip24(int64_t acc) {
    int64_t v = (acc + (1ll << 30)) >> 31;      /* Q31 -> entier, au plus proche */
    if (v > S24_MAX) return S24_MAX;
    if (v < S24_MIN) return S24_MIN;
    return (int32_t)v;
}

uint32_t __not_in_flash_func(decim2_process_i2s)(decim2_t *d, const uint32_t *words,
                                                  uint32_t frames, int32_t *out) {
    uint32_t produced = 0;

    for (uint32_t i = 0; i < frames; i++) {
        /* Bits 31..8 = échantillon 24 bits, rangé deux fois. */
        int32_t  l   = (int32_t)words[2u * i] >> 8;
        int32_t  r   = (int32_t)words[2u * i + 1u] >> 8;
        uint32_t idx = d->idx;
        d->hist[idx][0] = d->hist[idx + HALFBAND_TAPS][0] = l;
        d->hist[idx][1] = d->hist[idx + HALFBAND_TAPS][1] = r;
        idx = (idx + 1u == HALFBAND_TAPS) ? 0u : idx + 1u;
        d->idx = idx;

        d->phase ^= 1u;
        if (d->phase) continue;                 /* une trame sur deux */

        /* Fenêtre des HALFBAND_TAPS dernières trames, de la plus ancienne
         * (w[0]) à la plus récente (w[HALFBAND_TAPS - 1]). */
        const int32_t (*w)[2] = &d->hist[idx];
        int64_t al = (int64_t)w[CENTER][0] << 30;       /* prise centrale : 1/2 */
        int64_t ar = (int64_t)w[CENTER][1] << 30;
        for (uint32_t k = 0; k < HALFBAND_K; k++) {
            const uint32_t o = 2u * k + 1u;             /* prises impaires */
            const int32_t  c = halfband_coefs[k];
            al += (int64_t)(w[CENTER - o][0] + w[CENTER + o][0]) * c;
            ar += (int64_t)(w[CENTER - o][1] + w[CENTER + o][1]) * c;
        }
        out[2u * produced]      = round_clip24(al);
        out[2u * produced + 1u] = round_clip24(ar);
        produced++;
    }
    return produced;
}
