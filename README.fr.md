# Entrée audio numérique USB à base de RP2350

[English](README.md) | **Français**

Une **entrée audio numérique USB bon marché** : une carte RP2350 à quelques euros et un récepteur Toslink suffisent pour faire entrer une source S/PDIF dans un ordinateur. Branchée en USB, la carte apparaît comme une **carte son d'enregistrement**, sans pilote sous Linux.

Usage typique : une **entrée pour [CamillaDSP](https://github.com/HEnquist/camilladsp)** sur un petit ordinateur Linux (box TV sous Armbian, Raspberry Pi…), pour filtrer un lecteur CD, une TV ou un lecteur réseau. À l'origine, le projet sert d'entrée à un jukebox maison (X96 Max+ / MPD / CamillaDSP), d'où le nom du dépôt et de la carte USB.

Firmware épuré, construit à partir de briques de [DSPi](https://github.com/WeebLabs/DSPi) (pilote de capture USB) et de [pico_spdif_rx](https://github.com/elehobica/pico_spdif_rx) (récepteur S/PDIF).

## État : v1 — une entrée S/PDIF

- 1 entrée S/PDIF (Toslink) sur **GP15**.
- Carte son USB **UAC1**, 2 voies, **24 bits**, **44,1 / 48 / 88,2 / 96 kHz**, endpoint asynchrone (le module suit l'horloge de la source, sans rééchantillonnage).
- **Transparence** : les échantillons de la source sont transmis tels quels (une source 16 bits arrive complétée de zéros dans le format 24 bits).
- **Sécurité** :
  - si l'hôte enregistre à une autre fréquence que la source, le module envoie du **silence** au débit demandé (jamais de son à la mauvaise vitesse) ;
  - un flux **non-PCM** (Dolby Digital, DTS…) est **coupé**.

Prévu ensuite, petit à petit : entrée analogique (WM8782 en I2S), sélection de source par boutons et depuis l'ordinateur, LED de source et relais.

## Câblage

| Récepteur Toslink | Carte RP2350 |
|---|---|
| Sortie données | **GP15** |
| VCC | **3V3** |
| GND | GND |

Alimente le récepteur en **3,3 V** si possible (DLR1160, PLR135…). S'il ne fonctionne qu'en 5 V (TORX147…), mets un pont diviseur sur la ligne de données (par exemple 1 kΩ en série et 2,2 kΩ vers la masse) : la tolérance 5 V des GPIO n'est garantie que sur les RP2350 récents (stepping A4), et seulement carte alimentée.

## LED d'état

La LED RGB WS2812 de la TENSTAR RP2350-USB (GPIO 22) indique l'état de la réception et la fréquence de la source.

| LED | Signification |
|---|---|
| blanc, clignote lentement | l'USB n'est pas encore reconnu par l'hôte |
| éteinte | USB en veille |
| rouge faible, fixe | pas de signal S/PDIF |
| orange, clignote vite | flux non-PCM (Dolby, DTS…) : coupé |
| **couleur de la fréquence**, fixe | le son part vers l'hôte |
| couleur de la fréquence, clignote lentement | signal présent, mais l'hôte n'enregistre pas |
| couleur de la fréquence, alterne avec du rouge | l'hôte enregistre à une autre fréquence que la source : il reçoit du silence |

Couleur de la fréquence de la source :

| Fréquence | Couleur |
|---|---|
| 44,1 kHz | vert |
| 48 kHz | bleu |
| 88,2 kHz | cyan |
| 96 kHz | violet |
| autre (non prise en charge) | jaune |

Si le rouge et le vert sont inversés, ta LED attend l'ordre R,V,B : recompile avec `-DJBI_STATUS_LED_RGB_ORDER=ON`.

## Compiler

Prérequis : `cmake`, `ninja` (ou `make`), `python3`, `gcc-arm-none-eabi`, et le [pico-sdk](https://github.com/raspberrypi/pico-sdk) avec son sous-module TinyUSB. Testé avec les SDK **2.2.0** et **2.3.1**.

```bash
git clone --recurse-submodules https://github.com/Microguy31/JukeBox-USB-Audio-input.git
cd JukeBox-USB-Audio-input
export PICO_SDK_PATH=~/pico-sdk          # chemin de ton pico-sdk
cmake -B build -G Ninja -DPICO_BOARD=pico2
cmake --build build
```

Résultat : `build/jukebox_usb_audio_input.uf2`.

Avec VS Code et l'extension **Raspberry Pi Pico** : *Import Project*, puis *Compile Project*.

Options de configuration (à ajouter à la commande `cmake -B build …`) :

| Option | Défaut | Rôle |
|---|---|---|
| `-DJBI_SPDIF_RX_PIN=<gpio>` | 15 | broche de l'entrée S/PDIF |
| `-DJBI_STATUS_LED_PIN=<gpio>` | 22 | LED RGB WS2812 d'état (-1 = aucune) |
| `-DJBI_STATUS_LED_BRIGHTNESS=<1..255>` | 32 | luminosité maximale de la LED |
| `-DJBI_STATUS_LED_RGB_ORDER=ON` | OFF | LED en ordre R,V,B au lieu de V,R,B |
| `-DJBI_DEBUG_UART=ON` | OFF | messages de debug sur l'UART0 (GP0 = TX, 115200 bauds) |

## Flasher

Maintiens le bouton **BOOT** en branchant la carte : un lecteur `RP2350` apparaît. Copies-y le fichier `.uf2` ; la carte redémarre toute seule.

## Tester sous Linux

1. **La carte est-elle reconnue ?**

   ```bash
   lsusb | grep 1209:0001          # Microguy31 JukeBoxInput
   arecord -l                      # carte « JukeBoxInput »
   cat /proc/asound/JukeBoxInput/stream0
   ```

   `stream0` doit indiquer une capture `S24_3LE`, 2 voies, aux fréquences 44100, 48000, 88200 et 96000, endpoint `0x81 (1 IN) (ASYNC)`.

2. **Enregistrer 10 s** à la fréquence de la source (44100 pour un CD) :

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 -d 10 test.wav
   ```

   Puis écoute `test.wav`, ou ouvre-le dans Audacity.

3. **Écouter en direct** sur la carte son du PC :

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 | aplay
   ```

4. **Vérifier la sécurité** : enregistre à 48000 avec une source à 44,1 kHz. Tu dois obtenir du silence, et la LED alterne vert et rouge.

En cas de souci, compile avec `-DJBI_DEBUG_UART=ON` et branche un adaptateur USB-série sur GP0 (TX) et GND : le module y décrit le verrouillage S/PDIF, la fréquence demandée par l'hôte, et toutes les 5 s un résumé (débordements, tampon vide).

**Un nom plus parlant dans `lsusb`** : `lsusb` affiche le nom de sa base d'identifiants USB, ici « pid.codes Test PID ». Pour afficher ton propre nom, ajoute une entrée hwdb locale :

```bash
sudo tee /etc/udev/hwdb.d/60-jukebox.hwdb <<'EOF'
usb:v1209p0001*
 ID_VENDOR_FROM_DATABASE=Microguy31
 ID_MODEL_FROM_DATABASE=JukeBox USB Audio Input
EOF
sudo systemd-hwdb update
```

## Identité USB

`1209:0001` est l'identifiant **de test** de [pid.codes](https://pid.codes), libre pour un usage privé et la mise au point. Un PID dédié (1209:2A0D) a été demandé à pid.codes.

Le numéro de série USB est l'identifiant unique de la flash : il diffère d'une carte à l'autre (pratique pour des règles udev). Le nom de produit `JukeBoxInput` donne à Linux un nom de carte ALSA stable, `hw:JukeBoxInput`.

## Licence et crédits

- Ce projet est sous licence **GPL-3.0** (voir `LICENSE`).
- `src/uac1_capture.c` et la structure des descripteurs USB dérivent de **DSPi** de WeebLabs (GPL-3.0-or-later).
- Le décodage S/PDIF utilise **pico_spdif_rx** d'Elehobica (BSD-2-Clause), en sous-module dans `lib/pico_spdif_rx` (version v0.9.4).
- Le programme PIO de la LED (`src/ws2812.pio`) vient de **pico-examples** de Raspberry Pi (BSD-3-Clause).
