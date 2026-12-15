/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * status_led.h — LED d'état (RGB WS2812 ou LED simple)
 */
#ifndef JBI_STATUS_LED_H
#define JBI_STATUS_LED_H

#include <stdbool.h>
#include <stdint.h>

/* Couleur avant réglage de luminosité (0..255 par composante). */
typedef struct {
    uint8_t r, g, b;
} rgb_t;

/* État observé, pour le calcul de la couleur. */
typedef struct {
    bool     usb_mounted;     /* l'hôte a configuré le périphérique */
    bool     usb_suspended;   /* bus USB en veille */
    uint32_t src_rate;        /* fréquence de la source choisie, 0 = rien */
    bool     src_pcm;         /* false = flux non-audio (Dolby, DTS...) */
    bool     host_recording;  /* l'hôte enregistre (alt 1) */
    uint32_t host_rate;       /* fréquence demandée par l'hôte */
    bool     quiet;           /* son très faible depuis 10 s sur la source choisie */
    uint8_t  flash_count;     /* annonce en cours : nombre d'éclairs (0 = aucune) */
    bool     flash_long;      /* éclairs longs */
    uint32_t flash_ms;        /* temps écoulé depuis le début de l'annonce */
} status_t;

/* Annonce du mode : 1 éclair blanc long = auto, 3 courts = manuel, puis une
 * pause éteinte avant de reprendre l'affichage normal. */
#define FLASH_SHORT_PERIOD_MS   300u
#define FLASH_SHORT_ON_MS       150u
#define FLASH_LONG_PERIOD_MS    900u
#define FLASH_LONG_ON_MS        600u
#define FLASH_PAUSE_MS          300u

/* Son très faible : un éclair blanc bref toutes les 2 s. */
#define QUIET_PERIOD_MS         2000u
#define QUIET_ON_MS             60u

/* Couleur à afficher pour un état donné, à l'instant ms (pour les
 * clignotements). Fonction pure : testable sur PC. */
rgb_t status_led_color(const status_t *st, uint32_t ms);

void status_led_init(void);
void status_led_task(void);

#endif /* JBI_STATUS_LED_H */
