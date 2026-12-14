/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sources.h — les sources du module : 3 entrées S/PDIF et 4 voies
 * analogiques, choisies par des relais avant l'ADC.
 */
#ifndef JBI_SOURCES_H
#define JBI_SOURCES_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

typedef enum {
    SRC_NONE   = 0,
    SRC_SPDIF1 = 1,
    SRC_SPDIF2 = 2,
    SRC_SPDIF3 = 3,
    SRC_ANA1   = 4,
    SRC_ANA2   = 5,
    SRC_ANA3   = 6,
    SRC_ANA4   = 7,
} jbi_source_t;

#define SRC_FIRST   SRC_SPDIF1
#define SRC_LAST    SRC_ANA4

_Static_assert(SRC_ANA1 == SRC_SPDIF1 + JBI_NUM_SPDIF, "3 entrées S/PDIF puis les voies analogiques");
_Static_assert(SRC_LAST == SRC_ANA1 + JBI_NUM_ANALOG - 1, "4 voies analogiques");

static inline bool source_is_spdif(jbi_source_t s) {
    return s >= SRC_SPDIF1 && s < SRC_SPDIF1 + JBI_NUM_SPDIF;
}
static inline bool source_is_analog(jbi_source_t s) {
    return s >= SRC_ANA1 && s < SRC_ANA1 + JBI_NUM_ANALOG;
}
static inline int source_spdif_index(jbi_source_t s)  { return (int)s - SRC_SPDIF1; }
static inline int source_analog_index(jbi_source_t s) { return (int)s - SRC_ANA1; }

#endif /* JBI_SOURCES_H */
