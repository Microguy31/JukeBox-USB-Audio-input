/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * usb_descriptors.c — descripteurs USB du module (UAC1, capture seule)
 *
 * Le bloc audio reprend la structure de la fonction de capture « loopback »
 * de DSPi (WeebLabs, GPL-3.0-or-later), ramenée à une seule fonction audio :
 * pas d'interface de lecture, pas d'interface vendor.
 */
#include <string.h>

#include "tusb.h"
#include "pico/unique_id.h"

#include "usb_descriptors.h"

/* ------------------------------------------------------------------------ */
/* Fréquences                                                               */
/* ------------------------------------------------------------------------ */
const uint32_t jbi_supported_rates[JBI_NUM_RATES] = { 44100, 48000, 88200, 96000 };

bool jbi_rate_is_supported(uint32_t rate) {
    for (unsigned i = 0; i < JBI_NUM_RATES; i++) {
        if (jbi_supported_rates[i] == rate) return true;
    }
    return false;
}

uint32_t jbi_snap_rate(uint32_t measured_hz) {
    static const uint32_t standard[] = {
        32000, 44100, 48000, 64000, 88200, 96000, 176400, 192000
    };
    for (unsigned i = 0; i < TU_ARRAY_SIZE(standard); i++) {
        uint32_t f = standard[i];
        uint32_t tol = f / 100u;                    /* 1 % */
        if (measured_hz + tol >= f && measured_hz <= f + tol) return f;
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Descripteur de périphérique                                              */
/* ------------------------------------------------------------------------ */
static tusb_desc_device_t const desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    /* Classe « composite avec IAD » : obligatoire dès qu'on regroupe des
     * interfaces par une Interface Association Descriptor. */
    .bDeviceClass       = TUSB_CLASS_MISC,         /* 0xEF */
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,    /* 0x02 */
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,       /* 0x01 */
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = JBI_USB_VID,
    .idProduct          = JBI_USB_PID,
    .bcdDevice          = JBI_USB_BCD_DEVICE,
    .iManufacturer      = STRID_MANUFACTURER,
    .iProduct           = STRID_PRODUCT,
    .iSerialNumber      = STRID_SERIAL,
    .bNumConfigurations = 1,
};

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&desc_device;
}

/* ------------------------------------------------------------------------ */
/* Descripteur de configuration                                             */
/* ------------------------------------------------------------------------ */
#define U16_LE(x)  (uint8_t)((x) & 0xFF), (uint8_t)(((x) >> 8) & 0xFF)
#define U24_LE(x)  (uint8_t)((x) & 0xFF), (uint8_t)(((x) >> 8) & 0xFF), \
                   (uint8_t)(((x) >> 16) & 0xFF)

#define AC_CS_LEN         (9 + 12 + 9)                   /* en-tête + 2 bornes */
#define FORMAT_DESC_LEN   (8 + 3 * JBI_NUM_RATES)
#define CONFIG_TOTAL_LEN  (9                 /* configuration          */ \
                         + 8                 /* IAD                    */ \
                         + 9 + AC_CS_LEN     /* interface AudioControl  */ \
                         + 9                 /* AS alt 0               */ \
                         + 9 + 7             /* AS alt 1 + AS_GENERAL  */ \
                         + FORMAT_DESC_LEN   /* format type I          */ \
                         + 9 + 7             /* endpoint + CS endpoint */ \
                         + TUD_CDC_DESC_LEN) /* port série de commande */

static uint8_t const desc_configuration[] = {
    /* ---- Configuration ---- */
    9, TUSB_DESC_CONFIGURATION,
    U16_LE(CONFIG_TOTAL_LEN),
    ITF_NUM_TOTAL,                      /* bNumInterfaces */
    1,                                  /* bConfigurationValue */
    0,                                  /* iConfiguration */
    0x80,                               /* alimenté par le bus */
    50,                                 /* 100 mA */

    /* ---- IAD : regroupe AC + AS en une seule fonction audio ----
     * Indispensable avec TinyUSB : sans elle, seule l'interface 0 est
     * rattachée à notre pilote, et le SET_INTERFACE de l'interface 1
     * (démarrage de l'enregistrement) est refusé. */
    8, TUSB_DESC_INTERFACE_ASSOCIATION,
    ITF_NUM_AC,                         /* bFirstInterface */
    ITF_NUM_AUDIO_COUNT,                /* bInterfaceCount : AC + AS */
    TUSB_CLASS_AUDIO,
    UAC1_SUBCLASS_AUDIOCONTROL,
    0x00,                               /* protocole UAC1 */
    0,                                  /* iFunction */

    /* ---- Interface 0 : AudioControl ---- */
    9, TUSB_DESC_INTERFACE,
    ITF_NUM_AC, 0x00,                   /* numéro, alt */
    0x00,                               /* aucun endpoint */
    TUSB_CLASS_AUDIO, UAC1_SUBCLASS_AUDIOCONTROL, 0x00,
    0,

    /* En-tête de classe AC (UAC 1.0) */
    9, UAC1_CS_INTERFACE, UAC1_AC_HEADER,
    U16_LE(0x0100),                     /* bcdADC = 1.00 */
    U16_LE(AC_CS_LEN),
    1,                                  /* bInCollection */
    ITF_NUM_AS,                         /* baInterfaceNr[0] */

    /* Borne d'entrée : S/PDIF */
    12, UAC1_CS_INTERFACE, UAC1_AC_INPUT_TERMINAL,
    UAC1_ID_INPUT_TERMINAL,
    U16_LE(UAC1_TERMINAL_SPDIF),
    0x00,                               /* bAssocTerminal */
    JBI_AUDIO_CHANNELS,
    U16_LE(0x0003),                     /* gauche + droite */
    0x00,                               /* iChannelNames */
    0x00,                               /* iTerminal */

    /* Borne de sortie : flux USB */
    9, UAC1_CS_INTERFACE, UAC1_AC_OUTPUT_TERMINAL,
    UAC1_ID_OUTPUT_TERMINAL,
    U16_LE(UAC1_TERMINAL_USB_STREAMING),
    0x00,                               /* bAssocTerminal */
    UAC1_ID_INPUT_TERMINAL,             /* bSourceID */
    0x00,                               /* iTerminal */

    /* ---- Interface 1, alt 0 : AudioStreaming au repos ---- */
    9, TUSB_DESC_INTERFACE,
    ITF_NUM_AS, 0x00,
    0x00,
    TUSB_CLASS_AUDIO, UAC1_SUBCLASS_AUDIOSTREAMING, 0x00,
    0,

    /* ---- Interface 1, alt 1 : flux actif ---- */
    9, TUSB_DESC_INTERFACE,
    ITF_NUM_AS, 0x01,
    0x01,                               /* un endpoint */
    TUSB_CLASS_AUDIO, UAC1_SUBCLASS_AUDIOSTREAMING, 0x00,
    0,

    /* AS_GENERAL */
    7, UAC1_CS_INTERFACE, UAC1_AS_GENERAL,
    UAC1_ID_OUTPUT_TERMINAL,            /* bTerminalLink */
    0x01,                               /* bDelay (trames) */
    U16_LE(UAC1_FORMAT_PCM),

    /* Format type I : 2 voies, 24 bits dans 3 octets, 4 fréquences */
    FORMAT_DESC_LEN, UAC1_CS_INTERFACE, UAC1_AS_FORMAT_TYPE,
    UAC1_FORMAT_TYPE_I,
    JBI_AUDIO_CHANNELS,
    JBI_AUDIO_BYTES,                    /* bSubframeSize */
    JBI_AUDIO_BITS,                     /* bBitResolution */
    JBI_NUM_RATES,                      /* bSamFreqType */
    U24_LE(44100),
    U24_LE(48000),
    U24_LE(88200),
    U24_LE(96000),

    /* Endpoint isochrone IN, asynchrone (descripteur audio de 9 octets) */
    9, TUSB_DESC_ENDPOINT,
    CAPTURE_EP_IN,
    0x05,                               /* isochrone, asynchrone, données */
    U16_LE(CAPTURE_EP_SIZE),
    0x01,                               /* bInterval : 1 trame */
    0x00,                               /* bRefresh */
    0x00,                               /* bSynchAddress */

    /* Endpoint de classe : contrôle de fréquence d'échantillonnage */
    7, UAC1_CS_ENDPOINT, UAC1_EP_GENERAL,
    0x01,                               /* bmAttributes : Sampling Frequency */
    0x00,                               /* bLockDelayUnits */
    U16_LE(0x0000),                     /* wLockDelay */

    /* ---- Interfaces 2 et 3 : port série de commande (CDC ACM, avec IAD) ---- */
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, STRID_CDC, CDC_EP_NOTIF, 8,
                       CDC_EP_OUT, CDC_EP_IN, CDC_EP_SIZE),
};

_Static_assert(sizeof(desc_configuration) == CONFIG_TOTAL_LEN,
               "longueur du descripteur de configuration incohérente");
_Static_assert(CAPTURE_EP_SIZE <= 1023,
               "paquet isochrone trop grand pour l'USB Full-Speed");

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

/* ------------------------------------------------------------------------ */
/* Chaînes                                                                  */
/* ------------------------------------------------------------------------ */
static char serial_str[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1] = "0000000000000000";

const char *usb_descriptors_serial(void) {
    return serial_str;
}

void usb_descriptors_init_serial(void) {
    pico_get_unique_board_id_string(serial_str, sizeof(serial_str));
}

static char const *const string_desc[] = {
    [STRID_MANUFACTURER] = JBI_USB_MANUFACTURER,
    [STRID_PRODUCT]      = JBI_USB_PRODUCT,
    [STRID_SERIAL]       = serial_str,
    [STRID_CDC]          = JBI_USB_CDC_NAME,
};

static uint16_t desc_str_buf[33];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    size_t len;

    if (index == STRID_LANGID) {
        desc_str_buf[1] = 0x0409;       /* anglais (US) */
        len = 1;
    } else {
        if (index >= TU_ARRAY_SIZE(string_desc) || string_desc[index] == NULL) {
            return NULL;
        }
        const char *s = string_desc[index];
        len = strlen(s);
        if (len > 32) len = 32;
        for (size_t i = 0; i < len; i++) {
            desc_str_buf[1 + i] = (uint8_t)s[i];   /* ASCII -> UTF-16LE */
        }
    }

    desc_str_buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return desc_str_buf;
}
