/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tusb_config.h — configuration TinyUSB
 *
 * Le pilote audio intégré de TinyUSB (UAC2) n'est pas utilisé : le module
 * enregistre son propre pilote UAC1 de capture (uac1_capture.c) via
 * usbd_app_driver_get_cb(). La classe CDC de TinyUSB fournit le port série
 * de commande (host_link.c).
 */
#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFG_TUSB_MCU
#error "CFG_TUSB_MCU doit être défini par le système de build (pico-sdk)"
#endif

#define CFG_TUSB_OS             OPT_OS_PICO
#ifndef CFG_TUSB_DEBUG                  /* le pico-sdk le fixe en build Debug */
#define CFG_TUSB_DEBUG          0
#endif

#define CFG_TUD_ENABLED         1
#define CFG_TUH_ENABLED         0
#define CFG_TUD_ENDPOINT0_SIZE  64

#define CFG_TUD_AUDIO           0
#define CFG_TUD_CDC             1
#define CFG_TUD_CDC_RX_BUFSIZE  256
#define CFG_TUD_CDC_TX_BUFSIZE  2048    /* plusieurs événements d'avance */
#define CFG_TUD_CDC_EP_BUFSIZE  64
#define CFG_TUD_MSC             0
#define CFG_TUD_HID             0
#define CFG_TUD_MIDI            0
#define CFG_TUD_VENDOR          0
#define CFG_TUD_DFU_RUNTIME     0
#define CFG_TUD_ECM_RNDIS       0
#define CFG_TUD_NCM             0
#define CFG_TUD_BTH             0

#ifdef __cplusplus
}
#endif

#endif /* _TUSB_CONFIG_H_ */
