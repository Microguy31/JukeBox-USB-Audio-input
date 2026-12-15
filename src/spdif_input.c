/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * spdif_input.c — entrées S/PDIF -> carte son USB
 *
 * Le décodage est fait par pico_spdif_rx (Elehobica, BSD-2) : PIO + DMA,
 * détection de fréquence, alignement sur les blocs S/PDIF. Le récepteur ne
 * remplit sa FIFO que lorsque le signal est stable, par blocs de 192 trames.
 *
 * La bibliothèque ne gère qu'un décodeur, qui occupe tout le PIO0 : avec
 * plusieurs entrées, on le redémarre sur l'entrée choisie (spdif_input_select)
 * et on se contente de surveiller les autres (spdif_input_activity).
 *
 * Ici on se contente aussi :
 *   - de suivre l'état (verrouillage, fréquence, flux PCM ou non-audio) ;
 *   - de vider la FIFO, vers la carte son USB si l'entrée décodée est la
 *     source choisie (sinon les données sont jetées).
 *
 * Contrairement à DSPi, aucun réglage d'horloge n'est nécessaire : le module
 * n'a pas de sortie audio à caler sur la source, c'est l'asservissement de la
 * capture USB qui suit l'horloge de la source.
 */
#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/structs/io_bank0.h"
#include "hardware/structs/sio.h"
#include "hardware/sync.h"
#include "spdif_rx.h"

#include "config.h"
#include "level_meter.h"
#include "spdif_input.h"
#include "uac1_capture.h"

/* Période de lecture de l'état (verrouillage, bits de statut de voie). */
#define STATE_POLL_US   10000u

static int8_t            pins[JBI_NUM_SPDIF];
static int               cur_idx = -1;      /* entrée décodée */
static spdif_rx_config_t cfg;
static uint32_t cur_rate = 0;       /* 0 = pas de signal stable */
static bool     cur_pcm  = true;
static uint32_t last_poll_us;

/* ---- Surveillance des entrées non décodées ------------------------------ */

/* Fronts mémorisés par le bloc GPIO depuis la lecture précédente (registre
 * brut des interruptions : les fronts y sont notés même sans interruption
 * activée), puis effacés. */
static bool edges_latched(uint pin) {
    io_rw_32 *reg   = &io_bank0_hw->intr[pin / 8u];
    uint32_t  shift = 4u * (pin % 8u);
    uint32_t  ev    = (*reg >> shift) & (GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE);
    if (ev) *reg = ev << shift;             /* effacement : écrire 1 */
    return ev != 0;
}

/* Lecture directe de la broche pendant ~1 µs : un signal S/PDIF y change
 * d'état au moins toutes les 3 demi-périodes de bit (0,7 µs au plus, à
 * 32 kHz). Fonctionne quelle que soit la fonction de la broche. */
static bool toggles_now(uint pin) {
    const uint32_t mask = 1u << pin;
    uint32_t hi = 0, lo = 0;
    for (int i = 0; i < 64; i++) {
        uint32_t v = sio_hw->gpio_in & mask;
        hi |= v;
        lo |= v ^ mask;
        if (hi && lo) return true;
    }
    return false;
}

static void input_pin_init(uint pin) {
    gpio_init(pin);                         /* entrée simple (SIO) */
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_down(pin);                    /* pas de récepteur : 0 stable */
    gpio_set_inover(pin, GPIO_OVERRIDE_NORMAL);
    edges_latched(pin);                     /* oublie les fronts passés */
}

bool spdif_input_exists(uint8_t idx) {
    return idx < JBI_NUM_SPDIF && pins[idx] >= 0;
}

bool spdif_input_activity(uint8_t idx) {
    if (idx >= JBI_NUM_SPDIF || pins[idx] < 0) return false;
    uint pin  = (uint)pins[idx];
    bool seen = edges_latched(pin) | toggles_now(pin);     /* les deux, sans court-circuit */
    if ((int)idx == cur_idx && cur_rate != 0) seen = true;  /* décodeur verrouillé */
    return seen;
}

/* ---- Décodeur ------------------------------------------------------------- */

void spdif_input_init(const int8_t in_pins[JBI_NUM_SPDIF]) {
    for (int i = 0; i < JBI_NUM_SPDIF; i++) {
        pins[i] = in_pins[i];
        if (pins[i] >= 0) {
            input_pin_init((uint)pins[i]);
            if (cur_idx < 0) cur_idx = i;
        }
    }
    if (cur_idx < 0) return;                /* aucune entrée S/PDIF */

    cfg = (spdif_rx_config_t){
        .data_pin     = (uint8_t)pins[cur_idx],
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
    JBI_LOG("[spdif] decodeur demarre sur l'entree %d (GP%u)\n", cur_idx + 1, cfg.data_pin);
}

void spdif_input_select(uint8_t idx) {
    if (idx >= JBI_NUM_SPDIF || pins[idx] < 0 || (int)idx == cur_idx || cur_idx < 0) return;

    uint old = cfg.data_pin;
    cfg.data_pin = (uint8_t)pins[idx];

    /* Arrêt puis redémarrage sur la nouvelle broche, sans que les alarmes et
     * l'interruption DMA de la bibliothèque puissent s'intercaler.
     * Sans signal, la bibliothèque passe le plus clair de son temps à
     * attendre sa prochaine tentative de capture : canaux DMA libérés,
     * programme PIO retiré. Il n'y a alors rien à arrêter (et l'arrêter
     * retirerait une seconde fois son programme PIO) : spdif_rx_start()
     * annule elle-même la tentative prévue. Son canal DMA 0 n'est réservé
     * que lorsqu'elle tourne vraiment. */
    uint32_t irq = save_and_disable_interrupts();
    if (dma_channel_is_claimed(JBI_SPDIF_DMA_CH0)) spdif_rx_end();
    input_pin_init(old);                    /* l'ancienne broche redevient une entrée simple */
    spdif_rx_start(&cfg);
    restore_interrupts(irq);

    cur_idx  = idx;
    cur_rate = 0;
    cur_pcm  = true;
    last_poll_us = time_us_32();
    JBI_LOG("[spdif] decodeur sur l'entree %d (GP%u)\n", idx + 1, cfg.data_pin);
}

int spdif_input_selected(void) { return cur_idx; }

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
    if (cur_idx < 0) return;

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
        if (forward) {
            /* Crêtes du bloc par voie (bits 27..4 = échantillon 24 bits ;
             * gauche puis droite), pour le son faible et le vumètre. */
            uint32_t peak[2] = { 0, 0 };
            for (uint32_t i = 0; i < got; i++) {
                uint32_t a = level_abs24(((int32_t)(buf[i] << 4)) >> 8);
                if (a > peak[i & 1u]) peak[i & 1u] = a;
            }
            level_feed_lr(peak[0], peak[1]);
            uac1_capture_push_spdif(buf, got / 2u);
        }
    }
}

uint32_t spdif_input_rate(void)   { return cur_rate; }
bool     spdif_input_is_pcm(void) { return cur_pcm; }
