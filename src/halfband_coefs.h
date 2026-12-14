/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * halfband_coefs.h — coefficients du filtre demi-bande de decim2.c
 *
 * Généré par tools/gen_halfband.py : ne pas modifier à la main.
 *
 * Filtre à phase linéaire de 147 prises, conçu pour une entrée à 88,2 kHz :
 *   bande passante 0 à 20 kHz, ondulation inférieure à ±0,000023 dB ;
 *   au-delà de 24,1 kHz, atténuation d'au moins 111 dB.
 * À 96 kHz : plat jusqu'à 21,8 kHz, coupé dès 26,2 kHz.
 *
 * Prise centrale = 1/2, prises paires nulles. halfband_coefs[j] est la
 * prise située à ±(2j+1) échantillons du centre (filtre symétrique),
 * en Q31 (1.0 = 2^31).
 */
#ifndef JBI_HALFBAND_COEFS_H
#define JBI_HALFBAND_COEFS_H

#include <stdint.h>

#define HALFBAND_K      37
#define HALFBAND_TAPS   (4 * HALFBAND_K - 1)

static const int32_t halfband_coefs[HALFBAND_K] = {
      682945472,  -226001807,   133644541,   -93398453,    70553936,   -55652048,
       45060111,   -37086704,    30838933,   -25801379,    21655626,   -18193955,
       15274494,   -12796342,    10685038,    -8883717,     7347546,    -6040124,
        4931125,    -3994715,     3208491,    -2552753,     2010012,    -1564658,
        1202724,     -911716,      680494,     -499180,      359071,     -252566,
         173088,     -115026,       73635,      -44971,       25808,      -13556,
           7267,
};

#endif /* JBI_HALFBAND_COEFS_H */
