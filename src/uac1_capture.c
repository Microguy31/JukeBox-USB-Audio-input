/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * uac1_capture.c — pilote USB Audio Class 1 de capture (enregistrement)
 *
 * Dérivé de loopback.c de DSPi (https://github.com/WeebLabs/DSPi,
 * WeebLabs, GPL-3.0-or-later) : même pilote de classe UAC1 sur TinyUSB et
 * même asservissement par taille de paquet. Changements :
 *   - la source est une entrée (S/PDIF ou I2S) et non la sortie du DSP ;
 *   - 44,1 / 48 / 88,2 / 96 kHz (paquets jusqu'à 600 octets) ;
 *   - la fréquence demandée par l'hôte est mémorisée : si elle diffère de
 *     celle de la source (ou si la source n'est pas du PCM), le module envoie
 *     du silence au débit demandé au lieu de son à la mauvaise vitesse ;
 *   - erreur de remplissage filtrée (les données S/PDIF arrivent par blocs
 *     de 192 trames).
 *
 * Chaîne :
 *   spdif_input.c / i2s_input.c -> uac1_capture_push_spdif() / _push_i2s()
 *   (ou _push_pcm24() après la division par 2 de decim2.c)
 *     -> anneau SPSC
 *     -> asservissement (fill_packet, une fois par trame USB de 1 ms)
 *       -> endpoint isochrone IN asynchrone 0x81 -> hôte
 *
 * L'endpoint est asynchrone : chaque trame USB, on envoie le nombre nominal
 * de trames audio (fréquence / 1000) plus une petite correction
 * proportionnelle qui garde l'anneau autour de son niveau cible. Faire varier
 * la taille des paquets suffit à suivre l'horloge de la source : pas de
 * rééchantillonnage, pas de réglage de PLL.
 *
 * Producteur (boucle principale) et consommateur (callbacks TinyUSB, appelés
 * depuis tud_task() dans la même boucle) tournent dans le même contexte du
 * cœur 0 : des indices volatils suffisent, sans verrou.
 */
#include <string.h>

#include "pico.h"
#include "tusb.h"
#include "device/usbd_pvt.h"      /* usbd_class_driver_t, usbd_edpt_* */

#include "uac1_capture.h"
#include "usb_descriptors.h"
#include "config.h"

/* ------------------------------------------------------------------------ */
/* Réglages                                                                 */
/* ------------------------------------------------------------------------ */
/* Anneau de 2048 trames stéréo (16 Ko) : 21 ms à 96 kHz, 46 ms à 44,1 kHz. */
#define RING_FRAMES          2048u                  /* puissance de 2 */
#define RING_MASK            (RING_FRAMES - 1u)

/* Niveau cible : 512 trames (5,3 ms à 96 kHz). Le S/PDIF arrive par blocs de
 * 192 trames, d'où une marge confortable au-dessus d'un bloc. */
#define TARGET_FILL_FRAMES   512

/* Gain proportionnel, en (échantillons/trame USB) par trame d'écart, appliqué
 * à l'écart filtré (constante de temps FILL_FILTER_FRAMES ms). */
#define SERVO_KP             0.008f
#define SERVO_MAX_CORR       2.0f
#define FILL_FILTER_FRAMES   32.0f

/* ------------------------------------------------------------------------ */
/* Anneau SPSC de trames stéréo (échantillons 24 bits signés dans des int32) */
/* ------------------------------------------------------------------------ */
static int32_t ring[RING_FRAMES * 2];
static volatile uint32_t ring_head;     /* prochaine trame à écrire */
static volatile uint32_t ring_tail;     /* prochaine trame à lire   */
static volatile uint32_t overflow_count;
static volatile uint32_t underrun_count;

static inline uint32_t ring_count(void) {
    return ring_head - ring_tail;       /* différence modulo 2^32 */
}

/* ------------------------------------------------------------------------ */
/* État du flux                                                             */
/* ------------------------------------------------------------------------ */
static struct {
    uint8_t        ac_itf;
    uint8_t        as_itf;
    uint8_t        cur_alt;     /* 0 = repos, 1 = flux */
    bool           ep_open;
    const uint8_t *ep_desc;     /* descripteur de l'endpoint iso IN */
} cap;

static uint32_t host_rate   = 48000;   /* fréquence choisie par l'hôte (SET_CUR) */
static uint8_t  src_id      = 0;       /* source choisie */
static uint32_t src_rate    = 0;       /* fréquence de la source */
static bool     src_valid   = false;   /* source PCM exploitable */
static bool     live        = false;   /* le vrai son part vers l'hôte */

/* Asservissement */
static bool  primed;                   /* anneau rempli au niveau cible */
static float acc;                      /* accumulateur de fraction d'échantillon */
static float fill_err_filt;            /* écart de remplissage filtré */

/* Paquet en cours d'émission : ne change pas tant qu'il est en vol. */
static uint8_t __attribute__((aligned(4))) pkt[CAPTURE_EP_SIZE];

/* Recalcule « live » et repart proprement à chaque changement. */
static void update_live(void) {
    bool want = (cap.cur_alt == 1) && src_valid && (src_rate == host_rate);
    if (want != live) {
        live = want;
        ring_tail = ring_head;          /* on jette l'ancien contenu */
        primed = false;
        acc = 0.0f;
        fill_err_filt = 0.0f;
        JBI_LOG("[usb] son %s (hote %lu Hz, source %lu Hz%s)\n",
                live ? "ON" : "OFF", (unsigned long)host_rate,
                (unsigned long)src_rate, src_valid ? "" : ", invalide");
    }
}

/* ------------------------------------------------------------------------ */
/* API                                                                      */
/* ------------------------------------------------------------------------ */
void uac1_capture_set_source(uint8_t source_id, uint32_t rate, bool valid) {
    if (source_id != src_id) {
        /* Changement de source : on coupe (vidage du tampon), puis on repart
         * avec la nouvelle source ci-dessous. */
        src_id = source_id;
        src_rate = 0;
        src_valid = false;
        update_live();
    }
    if (rate != src_rate || valid != src_valid) {
        src_rate = rate;
        src_valid = valid;
        update_live();
    }
}

void __not_in_flash_func(uac1_capture_push_spdif)(const uint32_t *subframes, uint32_t frames) {
    if (!live) return;                  /* rien à transmettre : on jette */

    uint32_t h = ring_head;
    uint32_t t = ring_tail;
    for (uint32_t i = 0; i < frames; i++) {
        if ((h - t) >= RING_FRAMES) {
            overflow_count += frames - i;   /* l'hôte ne vide plus : on perd */
            break;
        }
        uint32_t idx = (h & RING_MASK) * 2u;
        /* bits 27..4 = échantillon 24 bits -> int32 signé sur 24 bits */
        ring[idx]     = ((int32_t)(subframes[2u * i]      << 4)) >> 8;
        ring[idx + 1] = ((int32_t)(subframes[2u * i + 1u] << 4)) >> 8;
        h++;
    }
    ring_head = h;                      /* publié après les écritures */
}

void __not_in_flash_func(uac1_capture_push_i2s)(const uint32_t *words, uint32_t frames) {
    if (!live) return;

    uint32_t h = ring_head;
    uint32_t t = ring_tail;
    for (uint32_t i = 0; i < frames; i++) {
        if ((h - t) >= RING_FRAMES) {
            overflow_count += frames - i;
            break;
        }
        uint32_t idx = (h & RING_MASK) * 2u;
        /* bits 31..8 = échantillon 24 bits -> int32 signé sur 24 bits */
        ring[idx]     = ((int32_t)words[2u * i])      >> 8;
        ring[idx + 1] = ((int32_t)words[2u * i + 1u]) >> 8;
        h++;
    }
    ring_head = h;
}

void __not_in_flash_func(uac1_capture_push_pcm24)(const int32_t *samples, uint32_t frames) {
    if (!live) return;

    uint32_t h = ring_head;
    uint32_t t = ring_tail;
    for (uint32_t i = 0; i < frames; i++) {
        if ((h - t) >= RING_FRAMES) {
            overflow_count += frames - i;
            break;
        }
        uint32_t idx = (h & RING_MASK) * 2u;
        ring[idx]     = samples[2u * i];
        ring[idx + 1] = samples[2u * i + 1u];
        h++;
    }
    ring_head = h;
}

bool     uac1_capture_is_streaming(void)   { return cap.cur_alt == 1; }
bool     uac1_capture_is_live(void)        { return live; }
uint32_t uac1_capture_host_rate(void)      { return host_rate; }
uint32_t uac1_capture_overflow_count(void) { return overflow_count; }
uint32_t uac1_capture_underrun_count(void) { return underrun_count; }

/* ------------------------------------------------------------------------ */
/* Préparation d'un paquet (une fois par trame USB)                         */
/* ------------------------------------------------------------------------ */
/* Nombre de trames d'un paquet de silence au débit de l'hôte (44 ou 45 à
 * 44,1 kHz, etc.), pour que l'hôte reçoive toujours le bon débit. */
static uint16_t __not_in_flash_func(silence_packet)(uint8_t *buf) {
    acc += (float)host_rate / 1000.0f;
    int n = (int)acc;
    acc -= (float)n;
    if (n > CAPTURE_MAX_FRAMES_PER_PACKET) n = CAPTURE_MAX_FRAMES_PER_PACKET;
    uint16_t len = (uint16_t)(n * CAPTURE_BYTES_PER_FRAME);
    memset(buf, 0, len);
    return len;
}

static uint16_t __not_in_flash_func(fill_packet)(uint8_t *buf) {
    if (!live) {
        return silence_packet(buf);
    }

    uint32_t avail = ring_count();

    /* Amorçage : silence tant que l'anneau n'a pas atteint son niveau cible. */
    if (!primed) {
        if (avail >= (uint32_t)TARGET_FILL_FRAMES) {
            primed = true;
            acc = 0.0f;
            fill_err_filt = 0.0f;
        } else {
            return silence_packet(buf);
        }
    }

    /* Asservissement : nominal + correction proportionnelle bornée. */
    float err = (float)((int32_t)avail - TARGET_FILL_FRAMES);
    fill_err_filt += (err - fill_err_filt) * (1.0f / FILL_FILTER_FRAMES);
    float corr = SERVO_KP * fill_err_filt;
    if (corr >  SERVO_MAX_CORR) corr =  SERVO_MAX_CORR;
    if (corr < -SERVO_MAX_CORR) corr = -SERVO_MAX_CORR;

    acc += (float)host_rate / 1000.0f + corr;
    int n = (int)acc;                   /* acc reste >= 0 */
    acc -= (float)n;
    if (n < 0) n = 0;
    if (n > CAPTURE_MAX_FRAMES_PER_PACKET) n = CAPTURE_MAX_FRAMES_PER_PACKET;

    if ((uint32_t)n > avail) {
        /* Tampon vide : on garde le flux vivant et on réamorce. */
        underrun_count++;
        primed = false;
        acc = 0.0f;
        return silence_packet(buf);
    }

    /* Copie + conversion en 24 bits petit-boutiste. */
    uint32_t t = ring_tail;
    uint8_t *dst = buf;
    for (int i = 0; i < n; i++) {
        uint32_t idx = (t & RING_MASK) * 2u;
        int32_t l = ring[idx];
        int32_t r = ring[idx + 1];
        t++;
        *dst++ = (uint8_t)(l);
        *dst++ = (uint8_t)(l >> 8);
        *dst++ = (uint8_t)(l >> 16);
        *dst++ = (uint8_t)(r);
        *dst++ = (uint8_t)(r >> 8);
        *dst++ = (uint8_t)(r >> 16);
    }
    ring_tail = t;                      /* publié après les lectures */
    return (uint16_t)(n * CAPTURE_BYTES_PER_FRAME);
}

/* ------------------------------------------------------------------------ */
/* Pilote de classe UAC1 (TinyUSB)                                          */
/* ------------------------------------------------------------------------ */
static uint8_t ctrl_buf[8];             /* données de SET_CUR */

static void __not_in_flash_func(arm_in)(uint8_t rhport) {
    uint16_t len = fill_packet(pkt);
    usbd_edpt_xfer(rhport, CAPTURE_EP_IN, pkt, len);
}

/* Applique un alternate setting de l'interface de flux (0 = repos, 1 = flux). */
static bool apply_alt(uint8_t rhport, uint8_t alt) {
    if (alt > 1) return false;
    if (alt == cap.cur_alt) return true;    /* SET_INTERFACE répété */

    cap.cur_alt = alt;
    if (alt == 1) {
#ifdef TUP_DCD_EDPT_ISO_ALLOC
        TU_ASSERT(usbd_edpt_iso_activate(rhport, (tusb_desc_endpoint_t const *)cap.ep_desc));
#else
        TU_ASSERT(usbd_edpt_open(rhport, (tusb_desc_endpoint_t const *)cap.ep_desc));
#endif
        /* Purge l'état iso éventuel d'un cycle précédent (repris de DSPi). */
        usbd_edpt_stall(rhport, CAPTURE_EP_IN);
        usbd_edpt_clear_stall(rhport, CAPTURE_EP_IN);
        cap.ep_open = true;
        acc = 0.0f;
        update_live();                  /* vide l'anneau si le son démarre */
        arm_in(rhport);                 /* premier paquet */
    } else {
        if (cap.ep_open) {
            usbd_edpt_close(rhport, CAPTURE_EP_IN);
            cap.ep_open = false;
        }
        update_live();
    }
    JBI_LOG("[usb] interface de flux : alt %u\n", alt);
    return true;
}

static void drv_init(void) {
    memset(&cap, 0, sizeof(cap));
}

static bool drv_deinit(void) {
    return true;
}

static void drv_reset(uint8_t rhport) {
    (void)rhport;
    cap.cur_alt = 0;
    cap.ep_open = false;
    update_live();
}

/* Réclame les interfaces AC + AS et réserve l'endpoint iso IN. */
static uint16_t drv_open(uint8_t rhport, tusb_desc_interface_t const *itf_desc, uint16_t max_len) {
    TU_VERIFY(itf_desc->bInterfaceClass == TUSB_CLASS_AUDIO, 0);
    TU_VERIFY(itf_desc->bInterfaceSubClass == UAC1_SUBCLASS_AUDIOCONTROL, 0);
    TU_VERIFY(itf_desc->bAlternateSetting == 0, 0);
    TU_VERIFY(itf_desc->bInterfaceNumber == ITF_NUM_AC, 0);

    cap.ac_itf = itf_desc->bInterfaceNumber;

    const uint8_t *p   = (const uint8_t *)itf_desc;
    const uint8_t *end = p + max_len;
    uint16_t drv_len = 0;

    /* Interface AC + ses descripteurs de classe */
    drv_len += tu_desc_len(p);
    p       += tu_desc_len(p);
    while (p < end && tu_desc_type(p) == UAC1_CS_INTERFACE) {
        drv_len += tu_desc_len(p);
        p       += tu_desc_len(p);
    }

    /* Interfaces AS (alt 0 et 1) avec leurs descripteurs et endpoint */
    while (p < end && tu_desc_type(p) == TUSB_DESC_INTERFACE) {
        tusb_desc_interface_t const *as = (tusb_desc_interface_t const *)p;
        if (as->bInterfaceClass != TUSB_CLASS_AUDIO ||
            as->bInterfaceSubClass != UAC1_SUBCLASS_AUDIOSTREAMING) {
            break;
        }
        cap.as_itf = as->bInterfaceNumber;
        drv_len += tu_desc_len(p);
        p       += tu_desc_len(p);
        while (p < end && tu_desc_type(p) != TUSB_DESC_INTERFACE &&
               tu_desc_type(p) != TUSB_DESC_INTERFACE_ASSOCIATION) {   /* IAD du CDC */
            if (tu_desc_type(p) == TUSB_DESC_ENDPOINT) {
                tusb_desc_endpoint_t const *ep = (tusb_desc_endpoint_t const *)p;
                if (ep->bmAttributes.xfer == TUSB_XFER_ISOCHRONOUS &&
                    tu_edpt_dir(ep->bEndpointAddress) == TUSB_DIR_IN) {
                    cap.ep_desc = p;
#ifdef TUP_DCD_EDPT_ISO_ALLOC
                    usbd_edpt_iso_alloc(rhport, ep->bEndpointAddress, CAPTURE_EP_SIZE);
#endif
                }
            }
            drv_len += tu_desc_len(p);
            p       += tu_desc_len(p);
        }
    }
    return drv_len;
}

static bool is_sampling_freq_request(tusb_control_request_t const *req) {
    return req->bmRequestType_bit.type == TUSB_REQ_TYPE_CLASS &&
           req->bmRequestType_bit.recipient == TUSB_REQ_RCPT_ENDPOINT &&
           TU_U16_LOW(req->wIndex) == CAPTURE_EP_IN &&
           TU_U16_HIGH(req->wValue) == UAC1_EP_CTRL_SAMPLING_FREQ;
}

static bool drv_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *req) {
    if (stage == CONTROL_STAGE_SETUP) {
        /* ---- Requêtes standard sur nos interfaces ---- */
        if (req->bmRequestType_bit.type == TUSB_REQ_TYPE_STANDARD) {
            uint8_t itf = TU_U16_LOW(req->wIndex);
            if (req->bRequest == TUSB_REQ_SET_INTERFACE) {
                uint8_t alt = TU_U16_LOW(req->wValue);
                if (itf == cap.ac_itf) {
                    return (alt == 0) ? tud_control_status(rhport, req) : false;
                }
                if (itf == cap.as_itf) {
                    return apply_alt(rhport, alt) ? tud_control_status(rhport, req) : false;
                }
                return false;
            }
            if (req->bRequest == TUSB_REQ_GET_INTERFACE) {
                static uint8_t alt_resp;
                if (itf == cap.ac_itf)      alt_resp = 0;
                else if (itf == cap.as_itf) alt_resp = cap.cur_alt;
                else                        return false;
                return tud_control_xfer(rhport, req, &alt_resp, 1);
            }
            return false;
        }

        /* ---- Contrôle de fréquence d'échantillonnage de l'endpoint ---- */
        if (is_sampling_freq_request(req)) {
            if (req->bRequest == UAC1_REQ_GET_CUR) {
                static uint8_t freq[3];
                freq[0] = (uint8_t)(host_rate);
                freq[1] = (uint8_t)(host_rate >> 8);
                freq[2] = (uint8_t)(host_rate >> 16);
                return tud_control_xfer(rhport, req, freq, 3);
            }
            if (req->bRequest == UAC1_REQ_SET_CUR) {
                if (req->wLength == 0 || req->wLength > sizeof(ctrl_buf)) return false;
                return tud_control_xfer(rhport, req, ctrl_buf, req->wLength);
            }
        }
        return false;
    }

    if (stage == CONTROL_STAGE_DATA) {
        /* Données de SET_CUR reçues : nouvelle fréquence demandée par l'hôte. */
        if (is_sampling_freq_request(req) && req->bRequest == UAC1_REQ_SET_CUR &&
            req->wLength >= 3) {
            uint32_t f = (uint32_t)ctrl_buf[0] |
                         ((uint32_t)ctrl_buf[1] << 8) |
                         ((uint32_t)ctrl_buf[2] << 16);
            if (jbi_rate_is_supported(f)) {
                host_rate = f;
                JBI_LOG("[usb] l'hote demande %lu Hz\n", (unsigned long)f);
                update_live();
            }
        }
        return true;
    }

    return true;                        /* CONTROL_STAGE_ACK */
}

static bool __not_in_flash_func(drv_xfer_cb)(uint8_t rhport, uint8_t ep_addr,
                                             xfer_result_t result, uint32_t xferred_bytes) {
    (void)result;
    (void)xferred_bytes;
    if (ep_addr == CAPTURE_EP_IN) {
        if (cap.ep_open) arm_in(rhport); /* paquet suivant */
        return true;
    }
    return false;
}

static const usbd_class_driver_t uac1_capture_driver = {
#if CFG_TUSB_DEBUG >= 2
    .name            = "JBI_UAC1",
#endif
    .init            = drv_init,
    .deinit          = drv_deinit,
    .reset           = drv_reset,
    .open            = drv_open,
    .control_xfer_cb = drv_control_xfer_cb,
    .xfer_cb         = drv_xfer_cb,
    .sof             = NULL,
};

/* TinyUSB récupère ici les pilotes de classe de l'application. */
usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *driver_count) {
    *driver_count = 1;
    return &uac1_capture_driver;
}
