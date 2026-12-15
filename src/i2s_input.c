/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * i2s_input.c — entrée I2S esclave : la carte ADC WM8782 est maître (ses
 * quartz fournissent BCLK et LRCLK), le RP2350 ne fait qu'écouter.
 *
 * Chaîne :
 *   broches BCLK / LRCLK / DATA -> PIO2 (programme i2s_rx_slave, mots de
 *   32 bits, gauche puis droite) -> DMA sans fin vers un anneau de 16 Ko
 *   -> i2s_input_task() : mesure de fréquence + envoi vers la carte son USB.
 *
 * La fréquence est mesurée en comptant les trames reçues sur des fenêtres de
 * 100 ms, puis ramenée à la valeur standard la plus proche. Elle n'est
 * annoncée qu'après deux fenêtres concordantes ; une fenêtre vide (horloges
 * absentes) la remet à 0 immédiatement.
 *
 * Division par 2 : une carte à 88,2 kHz est livrée à 44,1 kHz (option
 * JBI_ADC_88K2_TO_44K1, active par défaut), et à 96 kHz à 48 kHz si
 * JBI_ADC_96K_TO_48K est active. Le filtre (decim2.c) ne tourne que
 * lorsque l'hôte reçoit vraiment le son.
 *
 * Ressources : PIO2 (le PIO0 est au S/PDIF, le PIO1 à la LED) et un canal
 * DMA pris en dehors de ceux du S/PDIF (voir claim_dma_channel()).
 */
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/pio.h"

#include "i2s_rx_slave.pio.h"

#include "config.h"
#include "decim2.h"
#include "i2s_input.h"
#include "level_meter.h"
#include "uac1_capture.h"
#include "usb_descriptors.h"

#define I2S_PIO             pio2
#define SLIP_IRQ            7u

/* Anneau de 4096 mots (2048 trames stéréo = 21 ms à 96 kHz), aligné sur sa
 * taille pour le mode « ring » du DMA. */
#define RING_BITS           14u                     /* 2^14 octets */
#define RING_WORDS          ((1u << RING_BITS) / 4u)
#define RING_MASK           (RING_WORDS - 1u)

#define RATE_WINDOW_US      100000u
#define MIN_FRAMES_WINDOW   100u     /* en dessous : pas d'horloge */

static uint32_t ring[RING_WORDS] __attribute__((aligned(1u << RING_BITS)));

static uint     sm;
static int      dma_ch = -1;
static uint32_t rd;                  /* prochain mot à lire (toujours pair) */

static uint32_t window_start_us;
static uint32_t window_words;
static uint32_t candidate_rate;
static uint8_t  candidate_count;
static uint32_t cur_rate;            /* fréquence mesurée sur l'I2S */
static uint32_t slip_count;

/* Division par 2 de la fréquence (decim2.c), par blocs de DEC_BLOCK_IN
 * trames d'entrée. */
#define DEC_BLOCK_IN        256u
static decim2_t decim;
static bool     halving;             /* livrée = moitié de la mesurée */
static bool     decim_running;       /* l'historique du filtre est valide */
static int32_t  dec_out[2u * (DEC_BLOCK_IN / 2u + 1u)];

/* Copie du programme PIO dont on réécrit les « wait gpio » avec les vraies
 * broches : index 0 -> BCLK, index 1 -> LRCLK. */
static uint16_t prog_ram[32];

static uint load_program(uint8_t bclk_pin, uint8_t lrclk_pin) {
    struct pio_program prog = i2s_rx_slave_program;
    memcpy(prog_ram, i2s_rx_slave_program_instructions,
           (size_t)i2s_rx_slave_program.length * sizeof(uint16_t));
    for (uint i = 0; i < i2s_rx_slave_program.length; i++) {
        uint16_t instr = prog_ram[i];
        bool is_wait     = (instr >> 13) == 0x1u;
        bool src_is_gpio = ((instr >> 5) & 0x3u) == 0u;
        if (!is_wait || !src_is_gpio) continue;
        uint8_t pin = (instr & 0x1Fu) ? lrclk_pin : bclk_pin;
        prog_ram[i] = (uint16_t)((instr & ~0x1Fu) | (pin & 0x1Fu));
    }
    prog.instructions = prog_ram;
    return pio_add_program(I2S_PIO, &prog);
}

/* Réserve le canal DMA de l'I2S.
 *
 * Piège : pico_spdif_rx ne réserve son second canal qu'une fois un signal
 * trouvé et, tant qu'il n'y en a pas, arrête et libère ses deux canaux toutes
 * les 100 ms, même si un autre code les a réservés entre-temps. Avec
 * dma_claim_unused_channel(), l'I2S héritait du canal 1... que le S/PDIF
 * coupait 400 µs plus tard : l'ADC ne recevait plus rien (LED rouge) dès
 * qu'aucun signal S/PDIF n'était branché. On ne prend donc jamais ces deux
 * canaux, et on part du dernier. */
static int claim_dma_channel(void) {
    for (int ch = (int)NUM_DMA_CHANNELS - 1; ch >= 0; ch--) {
        if (ch == JBI_SPDIF_DMA_CH0 || ch == JBI_SPDIF_DMA_CH1) continue;
        if (!dma_channel_is_claimed((uint)ch)) {
            dma_channel_claim((uint)ch);
            return ch;
        }
    }
    panic("i2s : aucun canal DMA libre");
}

static inline uint32_t dma_write_index(void) {
    return ((dma_hw->ch[dma_ch].write_addr - (uint32_t)(uintptr_t)ring) / 4u) & RING_MASK;
}

void i2s_input_init(uint8_t bclk_pin, uint8_t lrclk_pin, uint8_t data_pin) {
    /* Entrées simples (les sorties du WM8782 sont en 3,3 V). Le tirage vers
     * le bas par défaut garde les broches à 0 si la carte ADC est éteinte. */
    const uint8_t pins[3] = { bclk_pin, lrclk_pin, data_pin };
    for (int i = 0; i < 3; i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
    }

    uint offset = load_program(bclk_pin, lrclk_pin);
    sm = pio_claim_unused_sm(I2S_PIO, true);

    pio_sm_config c = i2s_rx_slave_program_get_default_config(offset);
    sm_config_set_in_pins(&c, data_pin);
    sm_config_set_in_shift(&c, false, true, 32);    /* MSB d'abord, mots de 32 bits */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    sm_config_set_jmp_pin(&c, lrclk_pin);
    sm_config_set_clkdiv(&c, 1.0f);                 /* piloté par les « wait » */
    pio_sm_init(I2S_PIO, sm, offset + i2s_rx_slave_offset_entry_point, &c);
    pio_interrupt_clear(I2S_PIO, SLIP_IRQ);

    /* DMA sans fin : FIFO RX du PIO -> anneau. */
    dma_ch = claim_dma_channel();
    dma_channel_config dc = dma_channel_get_default_config((uint)dma_ch);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, false);
    channel_config_set_write_increment(&dc, true);
    channel_config_set_ring(&dc, true, RING_BITS);
    channel_config_set_dreq(&dc, pio_get_dreq(I2S_PIO, sm, false));
    dma_channel_configure((uint)dma_ch, &dc, ring, &I2S_PIO->rxf[sm],
                          dma_encode_endless_transfer_count(), true);

    rd = 0;
    window_start_us = time_us_32();
    pio_sm_set_enabled(I2S_PIO, sm, true);
    JBI_LOG("[i2s] reception sur BCLK GP%u, LRCLK GP%u, DATA GP%u (DMA %d)\n",
            bclk_pin, lrclk_pin, data_pin, dma_ch);
}

static bool rate_is_halved(uint32_t rate) {
    return (JBI_ADC_88K2_TO_44K1 && rate == 88200u) ||
           (JBI_ADC_96K_TO_48K   && rate == 96000u);
}

/* Nouvelle fréquence mesurée : choisit la division par 2 et repart d'un
 * filtre vide. */
static void set_rate(uint32_t rate) {
    cur_rate      = rate;
    halving       = rate_is_halved(rate);
    decim_running = false;
}

/* Fin de fenêtre de mesure : met à jour la fréquence annoncée. */
static void update_rate(uint32_t now_us) {
    uint32_t elapsed = now_us - window_start_us;
    uint32_t frames  = window_words / 2u;
    window_start_us = now_us;
    window_words    = 0;

    uint32_t measured = 0;
    if (frames >= MIN_FRAMES_WINDOW) {
        uint32_t hz = (uint32_t)(((uint64_t)frames * 1000000u + elapsed / 2u) / elapsed);
        measured = jbi_snap_rate(hz);
        if (measured == 0) measured = hz;   /* fréquence exotique : signalée telle quelle */
    }

    if (measured == 0) {                    /* plus d'horloge : on coupe tout de suite */
        candidate_rate  = 0;
        candidate_count = 0;
        if (cur_rate != 0) JBI_LOG("[i2s] pas d'horloge\n");
        set_rate(0);
        return;
    }
    if (measured != candidate_rate) {
        candidate_rate  = measured;
        candidate_count = 1;
        return;
    }
    if (candidate_count < 2) candidate_count++;
    if (candidate_count >= 2 && cur_rate != measured) {
        set_rate(measured);
        JBI_LOG("[i2s] horloges presentes : %lu Hz, livre a %lu Hz\n",
                (unsigned long)cur_rate, (unsigned long)i2s_input_rate());
    }
}

/* Envoie des trames à la carte son, en divisant la fréquence par 2 si besoin. */
static void forward_frames(const uint32_t *words, uint32_t frames) {
    if (!halving) {
        uac1_capture_push_i2s(words, frames);
        return;
    }
    if (!uac1_capture_is_live()) {      /* personne n'écoute : pas de calcul */
        decim_running = false;
        return;
    }
    if (!decim_running) {               /* reprise : on part du silence */
        decim2_reset(&decim);
        decim_running = true;
    }
    while (frames) {
        uint32_t n   = frames < DEC_BLOCK_IN ? frames : DEC_BLOCK_IN;
        uint32_t out = decim2_process_i2s(&decim, words, n, dec_out);
        uac1_capture_push_pcm24(dec_out, out);
        words  += 2u * n;
        frames -= n;
    }
}

void i2s_input_task(bool forward) {
    if (dma_ch < 0) return;

    if (pio_interrupt_get(I2S_PIO, SLIP_IRQ)) {
        pio_interrupt_clear(I2S_PIO, SLIP_IRQ);
        slip_count++;
    }

    /* Mots disponibles, toujours par paires gauche / droite. */
    uint32_t avail = ((dma_write_index() - rd) & RING_MASK) & ~1u;
    while (avail) {
        uint32_t chunk = RING_WORDS - rd;           /* jusqu'à la fin de l'anneau */
        if (chunk > avail) chunk = avail;
        if (forward) {
            /* Crêtes du bloc par voie (bits 31..8 = échantillon 24 bits ;
             * gauche puis droite), pour le son faible et le vumètre :
             * mesurées avant la division par 2. */
            uint32_t peak[2] = { 0, 0 };
            for (uint32_t i = 0; i < chunk; i++) {
                uint32_t a = level_abs24((int32_t)ring[rd + i] >> 8);
                if (a > peak[i & 1u]) peak[i & 1u] = a;
            }
            level_feed_lr(peak[0], peak[1]);
            forward_frames(&ring[rd], chunk / 2u);
        } else {
            decim_running = false;
        }
        rd = (rd + chunk) & RING_MASK;
        avail -= chunk;
        window_words += chunk;
    }

    uint32_t now = time_us_32();
    if ((uint32_t)(now - window_start_us) >= RATE_WINDOW_US) {
        update_rate(now);
    }
}

uint32_t i2s_input_rate(void)       { return halving ? cur_rate / 2u : cur_rate; }
uint32_t i2s_input_raw_rate(void)   { return cur_rate; }
uint32_t i2s_input_slip_count(void) { return slip_count; }
