/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * config.h — paramètres du module d'entrée JukeBox
 *
 * Les broches se règlent depuis CMake (JBI_SPDIF_RX_PIN, JBI_STATUS_LED_PIN) ;
 * les valeurs ci-dessous ne servent que si elles ne sont pas fournies.
 */
#ifndef JBI_CONFIG_H
#define JBI_CONFIG_H

/* ---- Broches ------------------------------------------------------------ */
#ifndef JBI_SPDIF_RX_PIN
#define JBI_SPDIF_RX_PIN        15      /* sortie données du récepteur Toslink */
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

/* ---- Identité USB -------------------------------------------------------- */
/* 1209:0001 = identifiant de TEST de pid.codes : libre pour un usage privé /
 * de mise au point, à remplacer par un PID attribué avant toute diffusion. */
#define JBI_USB_VID             0x1209
#define JBI_USB_PID             0x0001
#define JBI_USB_BCD_DEVICE      0x0010  /* version 0.10 du firmware */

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
