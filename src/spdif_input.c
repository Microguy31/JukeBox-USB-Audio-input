/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * spdif_input.c — entrée S/PDIF -> carte son USB
 *
 * Le décodage est fait par pico_spdif_rx (Elehobica, BSD-2) : PIO + DMA,
 * détection de fréquence, alignement sur les blocs S/PDIF. Le récepteur ne
 * remplit sa FIFO que lorsque le signal est stable, par blocs de 192 trames.
 *
 * Ici on se contente :
 *   - de suivre l'état (verrouillage, fréquence, flux PCM ou non-audio) ;
 *   - de vider la FIFO, vers la carte son USB si le S/PDIF est la source
 *     choisie (sinon les données sont jetées).
 *
 * Contrairement à DSPi, aucun réglage d'horloge n'est nécessaire : le module
 * n'a pas de sortie audio à caler sur la source, c'est l'asservissement de la
 * capture USB qui suit l'horloge de la source.
 */
#include "pico/stdlib.h"
#include "spdif_rx.h"

#include "spdif_input.h"
#include "uac1_capture.h"
#include "config.h"

/* Période de lecture de l'état (verrouillage, bits de statut de voie). */
#define STATE_POLL_US   10000u

static uint32_t cur_rate = 0;       /* 0 = pas de signal stable */
static bool     cur_pcm  = true;
static uint32_t last_poll_us;

void spdif_input_init(uint8_t data_pin) {
    spdif_rx_config_t cfg = {
        .data_pin     = data_pin,
        .pio_sm       = 0,
        .dma_channel0 = JBI_SPDIF_DMA_CH0,
        .dma_channel1 = JBI_SPDIF_DMA_CH1,
        .alarm_pool   = alarm_pool_get_default(),
        .flags        = SPDIF_RX_FLAGS_ALL,
    };
    /* Le RP2350 décode jusqu'à 96 kHz : on ignore les fréquences au-delà. */
    spdif_rx_set_max_samp_freq(SAMP_FREQ_96000);
    spdif_rx_start(&cfg);
    last_poll_us = time_us_32();
    JBI_LOG("[spdif] recepteur demarre sur GP%u\n", data_pin);
}

/* Lit l'état du récepteur (la sélection de source le transmet à la carte son). */
static void poll_state(void) {
    uint32_t rate = 0;
    bool pcm = true;

    if (spdif_rx_get_state() == SPDIF_RX_STATE_STABLE) {
        rate = (uint32_t)spdif_rx_get_samp_freq();
        /* Statut de voie, octet 0, bit 1 : 1 = données non-audio
         * (Dolby Digital, DTS...) -> à ne surtout pas envoyer comme du PCM. */
        uint8_t cs0 = 0;
        spdif_rx_get_c_bits(&cs0, 1, 0);
        pcm = (cs0 & 0x02u) == 0;
    }

    if (rate != cur_rate || pcm != cur_pcm) {
        if (rate == 0) {
            JBI_LOG("[spdif] pas de signal\n");
        } else {
            JBI_LOG("[spdif] verrouille : %lu Hz, %s\n", (unsigned long)rate,
                    pcm ? "PCM" : "NON-AUDIO (coupe)");
        }
        cur_rate = rate;
        cur_pcm  = pcm;
    }
}

void spdif_input_task(bool forward) {
    uint32_t now = time_us_32();
    if ((uint32_t)(now - last_poll_us) >= STATE_POLL_US) {
        last_poll_us = now;
        poll_state();
    }

    /* Vide la FIFO du récepteur (mots de sous-trame, gauche/droite alternés,
     * toujours en nombre pair car la FIFO avance par blocs de 384 mots). */
    uint32_t count;
    while ((count = spdif_rx_get_fifo_count()) >= 2u) {
        uint32_t *buf;
        uint32_t got = spdif_rx_read_fifo(&buf, count & ~1u);
        if (got < 2u) break;
        if (forward) uac1_capture_push_spdif(buf, got / 2u);
    }
}

uint32_t spdif_input_rate(void)   { return cur_rate; }
bool     spdif_input_is_pcm(void) { return cur_pcm; }
