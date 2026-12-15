/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * RP2350 USB digital audio input — v5
 *
 * Entrée audio numérique USB à base de RP2350 : trois entrées S/PDIF
 * (GP15, GP14, GP26) et une entrée I2S venant d'un ADC WM8782 maître
 * (GP27/28/29) précédé de 4 voies analogiques à relais (GP3 à GP0),
 * présentées à l'hôte comme une carte son USB d'enregistrement (UAC1,
 * 2 voies, 24 bits, 44,1 / 48 / 88,2 / 96 kHz), sans pilote. Un ADC à
 * 88,2 kHz est livré à 44,1 kHz (division par 2 de la fréquence, decim2.c).
 *
 * Source : mode auto (la dernière source S/PDIF allumée gagne) ou manuel ;
 * boutons Haut (GP7) et Bas (GP8), les deux ensemble pour changer de mode ;
 * une LED par entrée S/PDIF (GP6, GP5, GP4). Voir source_select.c et
 * front_panel.c.
 *
 * La LED RGB (GPIO 22) indique l'état, la fréquence et un son très faible :
 * voir status_led.c.
 *
 * Un port série USB (CDC) permet à l'ordinateur de suivre l'état et de
 * choisir la source ; les messages de debug y passent aussi : voir
 * host_link.c et host_proto.h.
 */
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.h"
#include "front_panel.h"
#include "host_link.h"
#include "i2s_input.h"
#include "source_select.h"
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
    printf("[etat] mode %s, source %d%s | S/PDIF allumees %d%d%d | decodeur S/PDIF %d : %lu Hz %s | "
           "ADC %lu Hz (I2S %lu Hz, recadrages %lu) | hote %lu Hz %s | son %s | debordements %lu, vides %lu\n",
           source_mode() == MODE_AUTO ? "auto" : "manuel",
           (int)source_selected(),
           source_is_quiet() ? " (son faible)" : "",
           source_present(SRC_SPDIF1), source_present(SRC_SPDIF2), source_present(SRC_SPDIF3),
           spdif_input_selected() + 1,
           (unsigned long)spdif_input_rate(),
           spdif_input_is_pcm() ? "PCM" : "non-audio",
           (unsigned long)i2s_input_rate(),
           (unsigned long)i2s_input_raw_rate(),
           (unsigned long)i2s_input_slip_count(),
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
    JBI_LOG("RP2350 USB digital audio input " JBI_FW_VERSION);

    status_led_init();
    usb_descriptors_init_serial();

    tud_init(0);                        /* port USB 0 en mode périphérique */
    host_link_init();                   /* port série de commande */

    /* Le S/PDIF utilise les canaux DMA JBI_SPDIF_DMA_CH0/1 ; l'I2S en prend
     * un autre, jamais ceux-là (voir config.h). */
    static const int8_t spdif_pins[JBI_NUM_SPDIF] = {
        JBI_SPDIF1_PIN, JBI_SPDIF2_PIN, JBI_SPDIF3_PIN,
    };
    spdif_input_init(spdif_pins);
    i2s_input_init(JBI_I2S_BCLK_PIN, JBI_I2S_LRCLK_PIN, JBI_I2S_DATA_PIN);
    front_panel_init();
    source_select_init();

    while (true) {
        tud_task();                                 /* USB : requêtes et paquets audio */
        jbi_source_t src = source_select_task();    /* choix de la source */
        spdif_input_task(source_is_spdif(src));     /* S/PDIF : état + transfert */
        i2s_input_task(source_is_analog(src));      /* ADC : fréquence + transfert */
        status_led_task();                          /* LED : couleur selon l'état */
        host_link_task();                           /* port série : commandes, état */
        debug_task();
    }
}
