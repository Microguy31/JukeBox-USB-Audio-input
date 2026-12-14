/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * config.h — paramètres du module d'entrée JukeBox
 *
 * Les broches se règlent depuis CMake (JBI_SPDIF1_PIN, JBI_I2S_BCLK_PIN...) ;
 * les valeurs ci-dessous ne servent que si elles ne sont pas fournies.
 *
 * Répartition par défaut (TENSTAR RP2350-USB) : S/PDIF sur GP15, GP14 et
 * GP26, ADC sur GP27 à 29, bouton sur GP5 ; GP0 à GP8 restent pour des
 * interrupteurs, LED ou relais.
 */
#ifndef JBI_CONFIG_H
#define JBI_CONFIG_H

/* ---- Broches ------------------------------------------------------------ */
/* Entrées S/PDIF : sorties données des récepteurs Toslink ; -1 = absente. */
#define JBI_NUM_SPDIF           3
#ifndef JBI_SPDIF1_PIN
#define JBI_SPDIF1_PIN          15
#endif
#ifndef JBI_SPDIF2_PIN
#define JBI_SPDIF2_PIN          14
#endif
#ifndef JBI_SPDIF3_PIN
#define JBI_SPDIF3_PIN          26
#endif

/* Entrée I2S de l'ADC WM8782 (carte en maître : elle fournit BCLK et LRCLK). */
#ifndef JBI_I2S_BCLK_PIN
#define JBI_I2S_BCLK_PIN        27
#endif
#ifndef JBI_I2S_LRCLK_PIN
#define JBI_I2S_LRCLK_PIN       28
#endif
#ifndef JBI_I2S_DATA_PIN
#define JBI_I2S_DATA_PIN        29
#endif

/* Bouton poussoir de choix de la source, vers la masse ; -1 = aucun. */
#ifndef JBI_SELECT_BUTTON_PIN
#define JBI_SELECT_BUTTON_PIN   5
#endif

#ifndef JBI_STATUS_LED_PIN
#define JBI_STATUS_LED_PIN      22      /* LED RGB WS2812 de la TENSTAR ; -1 = aucune */
#endif

#ifndef JBI_STATUS_LED_BRIGHTNESS
#define JBI_STATUS_LED_BRIGHTNESS  32   /* luminosité max, 1..255 (WS2812 très lumineuse) */
#endif

#ifndef JBI_STATUS_LED_RGB_ORDER
#define JBI_STATUS_LED_RGB_ORDER   0    /* 1 si la LED attend R,V,B au lieu de V,R,B */
#endif

/* ---- Entrée ADC : division par 2 de la fréquence (decim2.c) -------------- */
/* 1 : une carte ADC à 88,2 kHz est livrée à 44,1 kHz, comme un lecteur CD. */
#ifndef JBI_ADC_88K2_TO_44K1
#define JBI_ADC_88K2_TO_44K1    1
#endif
/* 1 : une carte ADC à 96 kHz est livrée à 48 kHz. */
#ifndef JBI_ADC_96K_TO_48K
#define JBI_ADC_96K_TO_48K      0
#endif

/* ---- Canaux DMA ---------------------------------------------------------- */
/* Canaux de pico_spdif_rx. Attention : la bibliothèque ne les réserve que
 * pendant qu'elle s'en sert et, sans signal S/PDIF, les arrête et les libère
 * toutes les 100 ms, même si un autre code les a réservés entre-temps.
 * Aucun autre code ne doit donc les prendre, même s'ils paraissent libres
 * (voir i2s_input.c). */
#define JBI_SPDIF_DMA_CH0       0
#define JBI_SPDIF_DMA_CH1       1

/* ---- Identité USB -------------------------------------------------------- */
/* 1209:0001 = identifiant de TEST de pid.codes : libre pour un usage privé /
 * de mise au point, à remplacer par un PID attribué avant toute diffusion. */
#define JBI_USB_VID             0x1209
#define JBI_USB_PID             0x0001
#define JBI_USB_BCD_DEVICE      0x0040  /* version 0.4 du firmware */

#define JBI_USB_MANUFACTURER    "Microguy31"
/* Un seul mot, 15 caractères max : Linux en fait l'identifiant de la carte
 * ALSA, d'où un nom stable « hw:JukeBoxInput » quel que soit l'ordre des cartes. */
#define JBI_USB_PRODUCT         "JukeBoxInput"

/* ---- Format audio -------------------------------------------------------- */
#define JBI_AUDIO_CHANNELS      2
#define JBI_AUDIO_BYTES         3       /* 24 bits par échantillon */
#define JBI_AUDIO_BITS          24

/* ---- Debug --------------------------------------------------------------- */
#ifdef JBI_DEBUG
#include <stdio.h>
#define JBI_LOG(...)            printf(__VA_ARGS__)
#else
#define JBI_LOG(...)            do { } while (0)
#endif

#endif /* JBI_CONFIG_H */
