/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * JukeBox USB Audio Input — v1
 *
 * Module d'entrée audio pour le jukebox (X96 Max+ / CamillaDSP), à base de
 * RP2350. Cette première version fait une seule chose : une entrée S/PDIF
 * (GP15) présentée à l'hôte comme une carte son USB d'enregistrement
 * (UAC1, 2 voies, 24 bits, 44,1 / 48 / 88,2 / 96 kHz), sans pilote.
 *
 * La LED RGB (GPIO 22) indique l'état de la réception et la fréquence :
 * voir status_led.c.
 */
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.h"
#include "spdif_input.h"
#include "status_led.h"
#include "uac1_capture.h"
#include "usb_descriptors.h"

/* ------------------------------------------------------------------------ */
/* Debug : résumé périodique sur l'UART                                     */
/* ------------------------------------------------------------------------ */
#ifdef JBI_DEBUG
static void debug_task(void) {
    static uint32_t last_ms;
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    if (ms - last_ms < 5000u) return;
    last_ms = ms;
    printf("[etat] source %lu Hz %s | hote %lu Hz %s | son %s | debordements %lu, vides %lu\n",
           (unsigned long)spdif_input_rate(),
           spdif_input_is_pcm() ? "PCM" : "non-audio",
           (unsigned long)uac1_capture_host_rate(),
           uac1_capture_is_streaming() ? "enregistre" : "au repos",
           uac1_capture_is_live() ? "ON" : "OFF",
           (unsigned long)uac1_capture_overflow_count(),
           (unsigned long)uac1_capture_underrun_count());
}
#else
static inline void debug_task(void) {}
#endif

/* ------------------------------------------------------------------------ */
int main(void) {
    stdio_init_all();                   /* UART de debug si activée */
    JBI_LOG("\nJukeBox USB Audio Input v1\n");

    status_led_init();
    usb_descriptors_init_serial();

    tud_init(0);                        /* port USB 0 en mode périphérique */
    spdif_input_init(JBI_SPDIF_RX_PIN);

    while (true) {
        tud_task();                     /* USB : requêtes et paquets audio */
        spdif_input_task();             /* S/PDIF : état + transfert vers l'USB */
        status_led_task();              /* LED : couleur selon l'état */
        debug_task();
    }
}
