/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * RP2350 USB digital audio input — v4
 *
 * Entrée audio numérique USB à base de RP2350 : trois entrées S/PDIF
 * (GP15, GP14, GP26) et une entrée I2S venant d'un ADC WM8782 maître
 * (GP27/28/29), présentées à l'hôte comme une carte son USB d'enregistrement
 * (UAC1, 2 voies, 24 bits, 44,1 / 48 / 88,2 / 96 kHz), sans pilote. Un ADC à
 * 88,2 kHz est livré à 44,1 kHz (division par 2 de la fréquence, decim2.c).
 *
 * Source : la dernière source S/PDIF allumée gagne, sinon l'ADC ; un bouton
 * poussoir (GP5) passe d'une source présente à la suivante. Voir
 * source_select.c.
 *
 * La LED RGB (GPIO 22) indique l'état et la fréquence, et le numéro de la
 * source à chaque changement : voir status_led.c.
 */
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.h"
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
    jbi_source_t src = source_selected();
    printf("[etat] source %u | presentes S1 %d S2 %d S3 %d ADC %d | decodeur S/PDIF %d : %lu Hz %s | "
           "ADC %lu Hz (I2S %lu Hz, recadrages %lu) | hote %lu Hz %s | son %s | debordements %lu, vides %lu\n",
           source_number(src),
           source_present(SRC_SPDIF1), source_present(SRC_SPDIF2),
           source_present(SRC_SPDIF3), source_present(SRC_ADC),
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
    JBI_LOG("\nRP2350 USB digital audio input v4\n");

    status_led_init();
    usb_descriptors_init_serial();

    tud_init(0);                        /* port USB 0 en mode périphérique */

    /* Le S/PDIF utilise les canaux DMA JBI_SPDIF_DMA_CH0/1 ; l'I2S en prend
     * un autre, jamais ceux-là (voir config.h). */
    static const int8_t spdif_pins[JBI_NUM_SPDIF] = {
        JBI_SPDIF1_PIN, JBI_SPDIF2_PIN, JBI_SPDIF3_PIN,
    };
    spdif_input_init(spdif_pins);
    i2s_input_init(JBI_I2S_BCLK_PIN, JBI_I2S_LRCLK_PIN, JBI_I2S_DATA_PIN);
    source_select_init(JBI_SELECT_BUTTON_PIN);

    while (true) {
        tud_task();                                 /* USB : requêtes et paquets audio */
        jbi_source_t src = source_select_task();    /* choix de la source */
        spdif_input_task(source_is_spdif(src));     /* S/PDIF : état + transfert */
        i2s_input_task(src == SRC_ADC);             /* ADC : fréquence + transfert */
        status_led_task();                          /* LED : couleur selon l'état */
        debug_task();
    }
}
