/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * usb_descriptors.h — topologie USB du module (UAC1, capture seule)
 *
 *   Interface 0 : AudioControl  (borne d'entrée S/PDIF -> borne de sortie USB)
 *   Interface 1 : AudioStreaming, alt 0 = repos, alt 1 = flux 2 voies 24 bits
 *                 endpoint isochrone IN asynchrone 0x81
 *
 * Constantes UAC1 définies ici (et non prises dans TinyUSB, dont l'en-tête
 * audio suit UAC2) pour ne pas dépendre de la version de TinyUSB.
 */
#ifndef JBI_USB_DESCRIPTORS_H
#define JBI_USB_DESCRIPTORS_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

/* ---- Interfaces et endpoint --------------------------------------------- */
#define ITF_NUM_AC              0
#define ITF_NUM_AS              1
#define ITF_NUM_CDC             2       /* port série de commande : contrôle */
#define ITF_NUM_CDC_DATA        3       /* ... et données */
#define ITF_NUM_AUDIO_COUNT     2       /* AC + AS */
#define ITF_NUM_TOTAL           4

#define CAPTURE_EP_IN           0x81
#define CDC_EP_NOTIF            0x82
#define CDC_EP_OUT              0x03
#define CDC_EP_IN               0x83
#define CDC_EP_SIZE             64

/* ---- Fréquences annoncées à l'hôte -------------------------------------- */
#define JBI_NUM_RATES           4       /* 44,1 / 48 / 88,2 / 96 kHz */
#define JBI_MAX_RATE            96000

/* Taille max d'un paquet isochrone (1 paquet par trame USB de 1 ms).
 * L'asservissement envoie au plus floor(<1 + 96 + 2) = 98 trames stéréo à
 * 96 kHz ; 100 laisse une marge. 100 x 6 octets = 600 octets, bien sous la
 * limite de 1023 octets du Full-Speed. */
#define CAPTURE_BYTES_PER_FRAME (JBI_AUDIO_CHANNELS * JBI_AUDIO_BYTES)   /* 6 */
#define CAPTURE_MAX_FRAMES_PER_PACKET  100
#define CAPTURE_EP_SIZE         (CAPTURE_MAX_FRAMES_PER_PACKET * CAPTURE_BYTES_PER_FRAME)

/* ---- Entités de la topologie audio -------------------------------------- */
#define UAC1_ID_INPUT_TERMINAL   1      /* entrée S/PDIF */
#define UAC1_ID_OUTPUT_TERMINAL  2      /* flux USB vers l'hôte */

/* ---- Constantes UAC1 (USB Audio Class 1.0) ------------------------------- */
#define UAC1_SUBCLASS_AUDIOCONTROL     0x01
#define UAC1_SUBCLASS_AUDIOSTREAMING   0x02

#define UAC1_CS_INTERFACE        0x24
#define UAC1_CS_ENDPOINT         0x25

#define UAC1_AC_HEADER           0x01
#define UAC1_AC_INPUT_TERMINAL   0x02
#define UAC1_AC_OUTPUT_TERMINAL  0x03

#define UAC1_AS_GENERAL          0x01
#define UAC1_AS_FORMAT_TYPE      0x02
#define UAC1_EP_GENERAL          0x01

#define UAC1_TERMINAL_USB_STREAMING  0x0101
#define UAC1_TERMINAL_SPDIF          0x0605  /* "External : S/PDIF interface" */

#define UAC1_FORMAT_PCM          0x0001
#define UAC1_FORMAT_TYPE_I       0x01

/* Requêtes de classe */
#define UAC1_REQ_SET_CUR         0x01
#define UAC1_REQ_GET_CUR         0x81
#define UAC1_REQ_GET_MIN         0x82
#define UAC1_REQ_GET_MAX         0x83
#define UAC1_REQ_GET_RES         0x84

/* Sélecteur de contrôle d'endpoint */
#define UAC1_EP_CTRL_SAMPLING_FREQ  0x01

/* ---- Chaînes ------------------------------------------------------------ */
#define STRID_LANGID             0
#define STRID_MANUFACTURER       1
#define STRID_PRODUCT            2
#define STRID_SERIAL             3
#define STRID_CDC                4

/* Lit l'identifiant unique de la flash pour en faire le numéro de série USB
 * (distinct d'une carte à l'autre : utile pour les règles udev). */
void usb_descriptors_init_serial(void);
const char *usb_descriptors_serial(void);   /* numéro de série (identifiant de la puce) */

/* Fréquences annoncées, dans l'ordre du descripteur. */
extern const uint32_t jbi_supported_rates[JBI_NUM_RATES];
bool jbi_rate_is_supported(uint32_t rate);

/* Ramène une fréquence mesurée à la fréquence audio standard la plus proche
 * (à 1 % près, de 32 à 192 kHz), ou 0 si aucune ne correspond. Les fréquences
 * reconnues mais non prises en charge (176,4 / 192 kHz...) sont renvoyées
 * telles quelles : à l'appelant de les refuser avec jbi_rate_is_supported(). */
uint32_t jbi_snap_rate(uint32_t measured_hz);

#endif /* JBI_USB_DESCRIPTORS_H */
