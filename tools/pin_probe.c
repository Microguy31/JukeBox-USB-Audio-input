/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * pin_probe.c — sonde de broches, pour vérifier le câblage de l'ADC
 *
 * Firmware de diagnostic, indépendant du firmware audio. Une fois flashé,
 * la carte apparaît comme un port série USB (/dev/ttyACM0) et y affiche
 * chaque seconde ce qu'elle voit sur ses broches :
 *
 *   GP3  LRCLK   fréquence exacte (compteur matériel PWM)
 *   GP2  BCLK    activité et fréquence approximative (scrutation)
 *   GP4  DATA    activité
 *   GP7  MCLK    fréquence exacte, si la broche M de l'ADC y est reliée
 *                (facultatif, pour vérifier les quartz)
 *   GP15 S/PDIF  activité
 *   GP5  interrupteur « ADC forcé » : ouvert / fermé
 *
 * LED RGB (GPIO 22) : verte si LRCLK est présent, rouge sinon.
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/structs/sio.h"

#include "ws2812.pio.h"

#define PIN_BCLK    2
#define PIN_LRCLK   3      /* PWM1 voie B : comptage matériel des fronts */
#define PIN_DATA    4
#define PIN_SWITCH  5
#define PIN_MCLK    7      /* PWM3 voie B */
#define PIN_SPDIF   15
#define PIN_LED     22

/* ---- Comptage exact des fronts montants par le PWM (broches impaires) -- */
static void pwm_counter_init(uint pin) {
    uint slice = pwm_gpio_to_slice_num(pin);
    pwm_config c = pwm_get_default_config();
    pwm_config_set_clkdiv_mode(&c, PWM_DIV_B_RISING);
    pwm_config_set_clkdiv(&c, 1.0f);
    pwm_init(slice, &c, false);
    gpio_set_function(pin, GPIO_FUNC_PWM);
}

/* Fréquence en Hz mesurée sur window_us (compteur 16 bits : fenêtre courte
 * pour les fréquences élevées). */
static uint32_t pwm_measure_hz(uint pin, uint32_t window_us) {
    uint slice = pwm_gpio_to_slice_num(pin);
    pwm_set_counter(slice, 0);
    uint64_t t0 = time_us_64();
    pwm_set_enabled(slice, true);
    busy_wait_us_32(window_us);
    pwm_set_enabled(slice, false);
    uint64_t dt = time_us_64() - t0;
    uint32_t n = pwm_get_counter(slice);
    return (uint32_t)(((uint64_t)n * 1000000u + dt / 2) / dt);
}

/* ---- Scrutation : fronts montants comptés pendant ~2 ms ----------------- */
static uint32_t poll_rising_hz(uint pin) {
    const uint32_t mask = 1u << pin;
    uint32_t edges = 0;
    uint32_t prev = sio_hw->gpio_in & mask;
    uint64_t t0 = time_us_64();
    for (uint32_t i = 0; i < 200000u; i++) {
        uint32_t v = sio_hw->gpio_in & mask;
        edges += (v & ~prev) ? 1u : 0u;
        prev = v;
    }
    uint64_t dt = time_us_64() - t0;
    return (uint32_t)(((uint64_t)edges * 1000000u) / (dt ? dt : 1));
}

static void print_hz(const char *name, uint32_t hz, bool exact) {
    if (hz == 0) {
        printf("  %-14s : AUCUNE activite\n", name);
    } else if (hz >= 1000000u) {
        printf("  %-14s : %s%lu.%03lu MHz\n", name, exact ? "" : "~",
               (unsigned long)(hz / 1000000u), (unsigned long)((hz / 1000u) % 1000u));
    } else {
        printf("  %-14s : %s%lu Hz\n", name, exact ? "" : "~", (unsigned long)hz);
    }
}

/* ---- LED WS2812 (PIO1) --------------------------------------------------- */
static uint led_sm;

static void led_init(void) {
    uint offset = pio_add_program(pio1, &ws2812_program);
    led_sm = pio_claim_unused_sm(pio1, true);
    pio_gpio_init(pio1, PIN_LED);
    pio_sm_set_consecutive_pindirs(pio1, led_sm, PIN_LED, 1, true);
    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, PIN_LED);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) /
                             (800000.0f * (ws2812_T1 + ws2812_T2 + ws2812_T3)));
    pio_sm_init(pio1, led_sm, offset, &c);
    pio_sm_set_enabled(pio1, led_sm, true);
}

static void led_set(uint8_t r, uint8_t g, uint8_t b) {
    pio_sm_put_blocking(pio1, led_sm,
                        ((uint32_t)g << 24) | ((uint32_t)r << 16) | ((uint32_t)b << 8));
}

int main(void) {
    stdio_init_all();

    const uint inputs[] = { PIN_BCLK, PIN_DATA, PIN_SPDIF };
    for (unsigned i = 0; i < 3; i++) {
        gpio_init(inputs[i]);
        gpio_set_dir(inputs[i], GPIO_IN);
    }
    gpio_init(PIN_SWITCH);
    gpio_set_dir(PIN_SWITCH, GPIO_IN);
    gpio_pull_up(PIN_SWITCH);
    pwm_counter_init(PIN_LRCLK);
    pwm_counter_init(PIN_MCLK);
    led_init();
    led_set(16, 16, 16);

    for (uint32_t n = 1;; n++) {
        uint32_t lrclk = pwm_measure_hz(PIN_LRCLK, 100000);   /* 100 ms */
        uint32_t mclk  = pwm_measure_hz(PIN_MCLK, 1000);      /* 1 ms */
        uint32_t bclk  = poll_rising_hz(PIN_BCLK);
        uint32_t data  = poll_rising_hz(PIN_DATA);
        uint32_t spdif = poll_rising_hz(PIN_SPDIF);
        bool closed    = !gpio_get(PIN_SWITCH);

        printf("\n--- sonde #%lu ---\n", (unsigned long)n);
        print_hz("GP3  LRCLK", lrclk, true);
        print_hz("GP2  BCLK", bclk, false);
        print_hz("GP4  DATA", data, false);
        print_hz("GP7  MCLK", mclk, true);
        print_hz("GP15 S/PDIF", spdif, false);
        printf("  %-14s : %s\n", "GP5  inter.", closed ? "ferme (ADC force)" : "ouvert (auto)");
        if (lrclk > 1000 && bclk > 0) {
            printf("  => horloges I2S presentes, BCLK/LRCLK ~ %lu\n",
                   (unsigned long)(bclk / lrclk));
        } else {
            printf("  => pas d'horloges I2S : carte ADC pas en maitre, pas alimentee, ou mal reliee\n");
        }

        if (lrclk > 1000) led_set(0, 24, 0);
        else              led_set(24, 0, 0);
        sleep_ms(800);
    }
}
