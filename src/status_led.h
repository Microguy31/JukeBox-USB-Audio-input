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
    uint8_t  flash_count;     /* numéro de la source à afficher (0 = rien) */
    uint32_t flash_ms;        /* temps écoulé depuis le changement de source */
} status_t;

/* Après un changement de source : flash_count éclairs blancs, puis une pause. */
#define FLASH_PERIOD_MS   300u
#define FLASH_ON_MS       150u

/* Couleur à afficher pour un état donné, à l'instant ms (pour les
 * clignotements). Fonction pure : testable sur PC. */
rgb_t status_led_color(const status_t *st, uint32_t ms);

void status_led_init(void);
void status_led_task(void);

#endif /* JBI_STATUS_LED_H */
