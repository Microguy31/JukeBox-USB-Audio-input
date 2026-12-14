/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * uac1_capture.h — carte son USB « enregistrement » (UAC1, 2 voies, 24 bits)
 *
 * Dérivé de loopback.c de DSPi (WeebLabs, GPL-3.0-or-later).
 */
#ifndef JBI_UAC1_CAPTURE_H
#define JBI_UAC1_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>

/* Indique la source audio courante.
 *   source_id : identifiant de la source choisie ; en changer vide le tampon
 *               (jamais de mélange entre deux sources)
 *   rate  : fréquence de la source en Hz (0 = pas de signal)
 *   valid : true si la source délivre de l'audio PCM exploitable
 * Le son ne part vers l'hôte que si la source est valide ET que sa fréquence
 * est celle que l'hôte a choisie ; sinon le module envoie du silence au bon
 * débit (jamais de son à la mauvaise vitesse). */
void uac1_capture_set_source(uint8_t source_id, uint32_t rate, bool valid);

/* Pousse des trames stéréo brutes S/PDIF (mots de sous-trame de pico_spdif_rx :
 * échantillon 24 bits dans les bits 27..4), alternées gauche/droite. */
void uac1_capture_push_spdif(const uint32_t *subframes, uint32_t frames);

/* Pousse des trames stéréo I2S (mots de 32 bits, échantillon 24 bits cadré à
 * gauche dans les bits 31..8), alternées gauche/droite. */
void uac1_capture_push_i2s(const uint32_t *words, uint32_t frames);

/* Pousse des trames stéréo déjà converties (échantillons 24 bits signés dans
 * des int32), alternées gauche/droite : sortie de la division par 2. */
void uac1_capture_push_pcm24(const int32_t *samples, uint32_t frames);

/* État, pour la LED et le debug. */
bool     uac1_capture_is_streaming(void);   /* l'hôte enregistre (alt 1)   */
bool     uac1_capture_is_live(void);        /* ... et reçoit le vrai son    */
uint32_t uac1_capture_host_rate(void);      /* fréquence choisie par l'hôte */
uint32_t uac1_capture_overflow_count(void); /* trames perdues, tampon plein */
uint32_t uac1_capture_underrun_count(void); /* épisodes de tampon vide      */

#endif /* JBI_UAC1_CAPTURE_H */
