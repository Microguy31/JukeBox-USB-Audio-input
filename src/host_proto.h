/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * host_proto.h — protocole du port série de commande (fonctions pures)
 *
 * L'ordinateur envoie des commandes texte, une par ligne :
 *   status | info | stats | help | next | prev | bootsel
 *   select <source>          source : spdif1..spdif3, analog1..analog4, ou 1..7
 *   mode auto|manual
 *   levels on|off            vumètre : crêtes par voie toutes les 200 ms
 *   log on|off               messages de debug (actifs par défaut)
 *
 * Le module répond par des lignes JSON, une par message, avec un champ
 * "event" : ok, error, status, info, stats, help, levels, log. Chaque
 * commande reçoit une réponse immédiate ; les événements « status » arrivent
 * en plus à chaque changement (source, mode, format, sources présentes...).
 */
#ifndef JBI_HOST_PROTO_H
#define JBI_HOST_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "source_select.h"
#include "sources.h"

#define HOST_LINE_MAX   80      /* longueur maximale d'une commande */

typedef enum {
    CMD_NONE = 0,               /* ligne vide */
    CMD_STATUS,
    CMD_INFO,
    CMD_STATS,
    CMD_HELP,
    CMD_SELECT,
    CMD_NEXT,
    CMD_PREV,
    CMD_MODE,
    CMD_LEVELS,
    CMD_LOG,
    CMD_BOOTSEL,
    CMD_UNKNOWN,                /* commande inconnue */
    CMD_BAD_ARG,                /* argument manquant ou invalide */
} host_cmd_t;

typedef struct {
    host_cmd_t   cmd;
    jbi_source_t source;        /* CMD_SELECT */
    jbi_mode_t   mode;          /* CMD_MODE */
    bool         on;            /* CMD_LEVELS, CMD_LOG */
    char         word[16];      /* premier mot, pour les messages d'erreur */
} host_request_t;

/* Analyse une ligne (sans le retour à la ligne). */
host_request_t host_parse(const char *line);

/* Identifiants des sources : "spdif1"... "analog4" ; NULL si invalide. */
const char  *host_source_id(jbi_source_t s);
jbi_source_t host_source_from_id(const char *id);      /* SRC_NONE si inconnu */

/* Instantané de l'état, pour les événements « status ». */
typedef struct {
    jbi_mode_t   mode;
    jbi_source_t source;
    bool         present[SRC_LAST];     /* indice = source - 1 */
    uint32_t     rate;                  /* fréquence livrée à l'hôte (0 = pas de signal) */
    uint32_t     source_rate;           /* fréquence de la source (88200 si l'ADC est divisé) */
    bool         pcm;
    bool         quiet;
    bool         host_recording;
    uint32_t     host_rate;
    bool         live;                  /* le son part vers l'hôte */
    uint32_t     presses;               /* actions sur les boutons de façade (compteur) */
} host_status_t;

typedef struct {
    const char     *firmware;
    uint16_t        vid, pid;
    const char     *serial;
    const uint32_t *rates;              /* fréquences annoncées à l'hôte */
    unsigned        num_rates;
    bool            exists[SRC_LAST];   /* entrées câblées */
} host_info_t;

typedef struct {
    uint32_t uptime_s;
    uint32_t overflows;
    uint32_t underruns;
    uint32_t i2s_slips;
    uint32_t tx_dropped;
} host_stats_t;

/* Mise en forme : chaque fonction écrit une ligne JSON terminée par '\n'
 * et renvoie sa longueur, ou -1 si buf est trop petit. */
int host_fmt_status(char *buf, size_t n, const host_status_t *st);
int host_fmt_info(char *buf, size_t n, const host_info_t *info);
int host_fmt_stats(char *buf, size_t n, const host_stats_t *stats);
int host_fmt_levels(char *buf, size_t n, uint32_t peak_l, uint32_t peak_r);
int host_fmt_help(char *buf, size_t n);
int host_fmt_ok(char *buf, size_t n, const char *cmd);
int host_fmt_error(char *buf, size_t n, const char *msg, const char *detail);
int host_fmt_log(char *buf, size_t n, const char *msg);

/* Crête 24 bits -> dixièmes de dBFS (-1200 pour le silence). */
int host_peak_to_ddb(uint32_t peak);

#endif /* JBI_HOST_PROTO_H */
