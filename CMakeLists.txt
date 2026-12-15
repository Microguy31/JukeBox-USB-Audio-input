cmake_minimum_required(VERSION 3.13)

# ---------------------------------------------------------------------------
# RP2350 USB digital audio input — entrée audio numérique USB à base de RP2350
#
# 3 entrées S/PDIF et 1 entrée I2S (ADC WM8782) -> carte son USB "enregistrement"
# (UAC1, 24 bits, 44,1 / 48 / 88,2 / 96 kHz), sans pilote sous Linux.
# ---------------------------------------------------------------------------

# Carte cible : pico2 = RP2350A générique (convient à la TENSTAR RP2350-USB).
set(PICO_BOARD pico2 CACHE STRING "Carte cible (pico-sdk)")

include(pico_sdk_import.cmake)

project(jukebox_usb_audio_input C CXX ASM)
set(JBI_VERSION "0.5.0")
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# --- Options matérielles (modifiables avec -D... à la configuration) -------
set(JBI_SPDIF1_PIN 15 CACHE STRING "GPIO de l'entrée S/PDIF 1 (sortie du récepteur Toslink, -1 = aucune)")
set(JBI_SPDIF2_PIN 14 CACHE STRING "GPIO de l'entrée S/PDIF 2 (-1 = aucune)")
set(JBI_SPDIF3_PIN 26 CACHE STRING "GPIO de l'entrée S/PDIF 3 (-1 = aucune)")
set(JBI_I2S_BCLK_PIN 27 CACHE STRING "GPIO BCLK de l'ADC I2S (WM8782 maître)")
set(JBI_I2S_LRCLK_PIN 28 CACHE STRING "GPIO LRCLK de l'ADC I2S")
set(JBI_I2S_DATA_PIN 29 CACHE STRING "GPIO données de l'ADC I2S")
set(JBI_BUTTON_UP_PIN 7 CACHE STRING "GPIO du bouton Haut, vers la masse (-1 = aucun)")
set(JBI_BUTTON_DOWN_PIN 8 CACHE STRING "GPIO du bouton Bas, vers la masse (-1 = aucun)")
set(JBI_SPDIF1_LED_PIN 6 CACHE STRING "GPIO de la LED de l'entrée S/PDIF 1 (-1 = aucune)")
set(JBI_SPDIF2_LED_PIN 5 CACHE STRING "GPIO de la LED de l'entrée S/PDIF 2 (-1 = aucune)")
set(JBI_SPDIF3_LED_PIN 4 CACHE STRING "GPIO de la LED de l'entrée S/PDIF 3 (-1 = aucune)")
set(JBI_ANALOG1_PIN 3 CACHE STRING "GPIO du relais (et de la LED) de la voie analogique 1 (-1 = sans relais)")
set(JBI_ANALOG2_PIN 2 CACHE STRING "GPIO du relais de la voie analogique 2 (-1 = voie absente)")
set(JBI_ANALOG3_PIN 1 CACHE STRING "GPIO du relais de la voie analogique 3 (-1 = voie absente)")
set(JBI_ANALOG4_PIN 0 CACHE STRING "GPIO du relais de la voie analogique 4 (-1 = voie absente)")
option(JBI_RELAY_ACTIVE_LOW "Relais actifs à l'état bas (modules « low level trigger »)" OFF)
set(JBI_STATUS_LED_PIN 22 CACHE STRING "GPIO de la LED RGB WS2812 d'état (-1 = pas de LED)")
set(JBI_STATUS_LED_BRIGHTNESS 32 CACHE STRING "Luminosité max de la LED d'état (1..255)")
option(JBI_STATUS_LED_RGB_ORDER "LED en ordre R,V,B (par défaut V,R,B, l'ordre WS2812)" OFF)
option(JBI_DEBUG_UART "Messages de debug sur l'UART0 (GP0 = TX, 115200 bauds ; prend la place du relais 4)" OFF)
option(JBI_ADC_88K2_TO_44K1 "ADC à 88,2 kHz livré à 44,1 kHz (filtre de division par 2)" ON)
option(JBI_ADC_96K_TO_48K "ADC à 96 kHz livré à 48 kHz (filtre de division par 2)" OFF)

# --- Bibliothèque S/PDIF d'Elehobica (sous-module, licence BSD-2) ----------
# Son CMakeLists déclare une dépendance vers pico_audio_32b (bibliothèque I2S
# de ses exemples) dont spdif_rx.c n'a pas besoin : une cible vide suffit.
if (NOT TARGET pico_audio_32b)
    add_library(pico_audio_32b INTERFACE)
endif()
add_subdirectory(lib/pico_spdif_rx)

# --- Firmware ---------------------------------------------------------------
add_executable(jukebox_usb_audio_input
    src/decim2.c
    src/front_panel.c
    src/host_link.c
    src/host_proto.c
    src/i2s_input.c
    src/level_meter.c
    src/main.c
    src/source_select.c
    src/spdif_input.c
    src/status_led.c
    src/uac1_capture.c
    src/usb_descriptors.c
)

pico_generate_pio_header(jukebox_usb_audio_input ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)
pico_generate_pio_header(jukebox_usb_audio_input ${CMAKE_CURRENT_LIST_DIR}/src/i2s_rx_slave.pio)

target_include_directories(jukebox_usb_audio_input PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

# L'UART de debug sort sur GP0 : la voie analogique 4 ne peut pas s'y trouver.
set(JBI_ANALOG4_EFFECTIVE ${JBI_ANALOG4_PIN})
if (JBI_DEBUG_UART AND JBI_ANALOG4_PIN EQUAL 0)
    message(STATUS "JBI_DEBUG_UART : GP0 sert à l'UART, la voie analogique 4 est désactivée")
    set(JBI_ANALOG4_EFFECTIVE -1)
endif()

if (JBI_STATUS_LED_RGB_ORDER)
    set(JBI_LED_ORDER 1)
else()
    set(JBI_LED_ORDER 0)
endif()

target_compile_definitions(jukebox_usb_audio_input PRIVATE
    JBI_SPDIF1_PIN=${JBI_SPDIF1_PIN}
    JBI_SPDIF2_PIN=${JBI_SPDIF2_PIN}
    JBI_SPDIF3_PIN=${JBI_SPDIF3_PIN}
    JBI_I2S_BCLK_PIN=${JBI_I2S_BCLK_PIN}
    JBI_I2S_LRCLK_PIN=${JBI_I2S_LRCLK_PIN}
    JBI_I2S_DATA_PIN=${JBI_I2S_DATA_PIN}
    JBI_BUTTON_UP_PIN=${JBI_BUTTON_UP_PIN}
    JBI_BUTTON_DOWN_PIN=${JBI_BUTTON_DOWN_PIN}
    JBI_SPDIF1_LED_PIN=${JBI_SPDIF1_LED_PIN}
    JBI_SPDIF2_LED_PIN=${JBI_SPDIF2_LED_PIN}
    JBI_SPDIF3_LED_PIN=${JBI_SPDIF3_LED_PIN}
    JBI_ANALOG1_PIN=${JBI_ANALOG1_PIN}
    JBI_ANALOG2_PIN=${JBI_ANALOG2_PIN}
    JBI_ANALOG3_PIN=${JBI_ANALOG3_PIN}
    JBI_ANALOG4_PIN=${JBI_ANALOG4_EFFECTIVE}
    JBI_FW_VERSION="${JBI_VERSION}"
    JBI_RELAY_ACTIVE_LOW=$<BOOL:${JBI_RELAY_ACTIVE_LOW}>
    JBI_STATUS_LED_PIN=${JBI_STATUS_LED_PIN}
    JBI_STATUS_LED_BRIGHTNESS=${JBI_STATUS_LED_BRIGHTNESS}
    JBI_STATUS_LED_RGB_ORDER=${JBI_LED_ORDER}
    JBI_ADC_88K2_TO_44K1=$<BOOL:${JBI_ADC_88K2_TO_44K1}>
    JBI_ADC_96K_TO_48K=$<BOOL:${JBI_ADC_96K_TO_48K}>
)

target_compile_options(jukebox_usb_audio_input PRIVATE -Wall -Wextra)

target_link_libraries(jukebox_usb_audio_input
    pico_stdlib
    pico_unique_id
    hardware_dma
    hardware_pio
    tinyusb_device
    pico_spdif_rx
)

# Pas de stdio USB : l'USB est entièrement pris par la carte son.
pico_enable_stdio_usb(jukebox_usb_audio_input 0)
if (JBI_DEBUG_UART)
    pico_enable_stdio_uart(jukebox_usb_audio_input 1)
    target_compile_definitions(jukebox_usb_audio_input PRIVATE JBI_DEBUG=1)
else()
    pico_enable_stdio_uart(jukebox_usb_audio_input 0)
endif()

pico_set_program_name(jukebox_usb_audio_input "JukeBox USB Audio Input")
pico_set_program_version(jukebox_usb_audio_input "${JBI_VERSION}")

pico_add_extra_outputs(jukebox_usb_audio_input)

# --- Outil de diagnostic : sonde de broches (port série USB) ---------------
# Firmware séparé (jbi_pin_probe.uf2) qui affiche sur /dev/ttyACM0 ce qu'il
# voit sur les broches (ADC, S/PDIF, boutons) et allume les sorties GP6 à GP0
# à tour de rôle, pour vérifier le câblage. Voir tools/pin_probe.c.
add_executable(jbi_pin_probe tools/pin_probe.c)
pico_generate_pio_header(jbi_pin_probe ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)
target_compile_options(jbi_pin_probe PRIVATE -Wall -Wextra)
target_link_libraries(jbi_pin_probe pico_stdlib hardware_pio)
pico_enable_stdio_usb(jbi_pin_probe 1)
pico_enable_stdio_uart(jbi_pin_probe 0)
pico_set_program_name(jbi_pin_probe "JBI pin probe")
pico_add_extra_outputs(jbi_pin_probe)
