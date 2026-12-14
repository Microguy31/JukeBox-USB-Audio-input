# Entrée audio numérique USB à base de RP2350

[English](README.md) | **Français**

Une **entrée audio numérique USB bon marché** : une carte RP2350 à quelques euros et un récepteur Toslink suffisent pour faire entrer une source S/PDIF dans un ordinateur, et une carte ADC I2S (WM8782) ajoute une entrée analogique. Branchée en USB, la carte apparaît comme une **carte son d'enregistrement**, sans pilote sous Linux.

Usage typique : une **entrée pour [CamillaDSP](https://github.com/HEnquist/camilladsp)** sur un petit ordinateur Linux (box TV sous Armbian, Raspberry Pi…), pour filtrer un lecteur CD, une TV ou un lecteur réseau. À l'origine, le projet sert d'entrée à un jukebox maison (X96 Max+ / MPD / CamillaDSP), d'où le nom du dépôt et de la carte USB.

Firmware épuré, construit à partir de briques de [DSPi](https://github.com/WeebLabs/DSPi) (pilote de capture USB, récepteur I2S) et de [pico_spdif_rx](https://github.com/elehobica/pico_spdif_rx) (récepteur S/PDIF).

## État : v3 — entrée S/PDIF + entrée analogique (ADC I2S)

- 1 entrée S/PDIF (Toslink) sur **GP15**.
- 1 **entrée I2S** pour une carte ADC maître de ses horloges (réglages de la carte WM8782 ci-dessous) sur **GP2 / GP3 / GP4** ; sa fréquence est détectée automatiquement.
- **ADC à 88,2 kHz livré à 44,1 kHz** (par défaut) : le RP2350 divise la fréquence par 2 avec un filtre demi-bande à phase linéaire, plat à ±0,00003 dB jusqu'à 20 kHz, qui atténue de plus de 110 dB au-delà de 24,1 kHz (rien ne se replie dans l'audible). Un lecteur CD en S/PDIF et l'entrée analogique ont alors la même fréquence, donc les mêmes réglages CamillaDSP. En option : 96 kHz → 48 kHz.
- **Choix de la source** : automatique (le S/PDIF passe en priorité dès qu'il a du signal, sinon l'ADC), ou **ADC forcé** par un interrupteur sur **GP5**.
- Carte son USB **UAC1**, 2 voies, **24 bits**, **44,1 / 48 / 88,2 / 96 kHz**, endpoint asynchrone (le module suit l'horloge de la source, sans rééchantillonnage).
- **Transparence** : les échantillons de la source sont transmis tels quels (une source 16 bits arrive complétée de zéros dans le format 24 bits), sauf ceux de l'ADC quand sa fréquence est divisée par 2.
- **Sécurité** :
  - si l'hôte enregistre à une autre fréquence que la source, le module envoie du **silence** au débit demandé (jamais de son à la mauvaise vitesse) ;
  - un flux **non-PCM** (Dolby Digital, DTS…) est **coupé**.

Prévu ensuite, petit à petit : choix de la source depuis l'ordinateur (commande USB), LED de source, relais pour choisir entre plusieurs sources analogiques.

## Câblage

### Entrée S/PDIF

| Récepteur Toslink | Carte RP2350 |
|---|---|
| Sortie données | **GP15** |
| VCC | **3V3** |
| GND | GND |

Alimente le récepteur en **3,3 V** si possible (DLR1160, PLR135…). S'il ne fonctionne qu'en 5 V (TORX147…), mets un pont diviseur sur la ligne de données (par exemple 1 kΩ en série et 2,2 kΩ vers la masse) : la tolérance 5 V des GPIO n'est garantie que sur les RP2350 récents (stepping A4), et seulement carte alimentée.

### Entrée analogique (carte ADC WM8782)

| Carte ADC (connecteur de sortie J2) | Carte RP2350 |
|---|---|
| B (BCLK) | **GP2** |
| LR (LRCLK) | **GP3** |
| D (données) | **GP4** |
| M (MCLK) | non branché |
| G | GND |

La logique de la carte ADC est en 3,3 V (DVDD du WM8782) : branchement direct.

**Réglages de la carte ADC** (carte WM8782 à deux quartz, cavaliers J1 / J3 et inverseurs 3 positions S1) :

- **Mode maître** : la carte fabrique ses horloges avec ses quartz, le RP2350 ne fait qu'écouter. **J3 sur M** garde l'oscillateur de la carte comme source d'horloge.
- **J1 sur 22** (22,5792 MHz → 88,2 kHz, **livré à 44,1 kHz**) ou **sur 24** (24,576 MHz → **96 kHz**, ou 48 kHz avec l'option `JBI_ADC_96K_TO_48K`).
- **S1** : quatre inverseurs à trois positions, numérotés de 1 à 4 sur le boîtier, positions **+** / **0** (milieu) / **−**. Correspondance d'après le tableau du vendeur :

  | S1 | Broche du WM8782 | + | 0 (milieu) | − | Réglage |
  |---|---|---|---|---|---|
  | 1 | M/S (20) | maître | – | esclave | **+** |
  | 2 | FORMAT (9) | justifié à gauche | I2S | justifié à droite | **0** |
  | 3 | FSAMPEN (8) | 88,2 / 96 kHz | 176,4 / 192 kHz | mode 48 kHz | **+** |
  | 4 | IWL (7) | 20 bits | 24 bits | 16 bits | **0** |

  En maître, le WM8782 tourne toujours à MCLK / 256, ou MCLK / 128 avec l'inverseur 3 au milieu (fiche technique). Avec les quartz de cette carte, l'inverseur 3 sur **−** ne donne donc pas 44,1 / 48 kHz, contrairement au tableau du vendeur : la carte reste à 88,2 / 96 kHz, avec l'ADC réglé pour 48 kHz, hors de ses spécifications. Au milieu, elle tourne à 176,4 / 192 kHz, que ce firmware refuse (LED jaune) : le 192 kHz 24 bits stéréo ne tient pas dans un flux USB Audio Class 1 en pleine vitesse (full speed).
- Niveau d'entrée : le réseau d'entrée de la carte (10 kΩ / 4,7 kΩ autour de l'ampli op interne du WM8782) donne une **pleine échelle d'environ 2 Vrms** : les sources de niveau ligne se branchent directement.

**Alimentation de la carte ADC** : son régulateur 78M05 demande au moins ~7 V sur V+. Pour l'alimenter avec le 5 V USB, **relie l'entrée et la sortie du 78M05** (ses deux pattes extérieures ; la languette et la patte du milieu sont la masse) et alimente V+ avec le 5 V de la carte RP2350, idéalement à travers un petit filtre RC (4,7 Ω en série + 470 µF vers la masse) pour garder le bruit de l'USB loin de l'alimentation analogique de l'ADC. Le LM1117-3.3 qui alimente la partie numérique garde assez de marge.

### Interrupteur « ADC forcé »

Un interrupteur entre **GP5** et **GND** (tirage interne vers le haut) :

- **ouvert** : automatique. Le S/PDIF est choisi dès qu'il est verrouillé depuis 300 ms ; retour à l'ADC après 2 s sans signal S/PDIF (pas de va-et-vient aux changements de piste). Un flux S/PDIF non-PCM reste sélectionné (coupé, LED orange) pour que le problème se voie.
- **fermé** : l'ADC est utilisé, quoi qu'il arrive sur le S/PDIF.

Quand la source change, l'hôte doit enregistrer à la fréquence de la nouvelle source (par exemple en changeant de profil CamillaDSP) : d'ici là, il reçoit du silence. Avec l'ADC livré à 44,1 kHz et des sources S/PDIF à 44,1 kHz (lecteurs CD), la fréquence ne change jamais.

## LED d'état

La LED RGB WS2812 de la TENSTAR RP2350-USB (GPIO 22) indique l'état de la réception et la fréquence de la **source choisie** (S/PDIF ou ADC).

| LED | Signification |
|---|---|
| blanc, clignote lentement | l'USB n'est pas encore reconnu par l'hôte |
| éteinte | USB en veille |
| rouge faible, fixe | pas de signal sur la source choisie |
| orange, clignote vite | flux non-PCM (Dolby, DTS…) : coupé |
| **couleur de la fréquence**, fixe | le son part vers l'hôte |
| couleur de la fréquence, clignote lentement | signal présent, mais l'hôte n'enregistre pas |
| couleur de la fréquence, alterne avec du rouge | l'hôte enregistre à une autre fréquence que la source : il reçoit du silence |

Couleur de la fréquence de la source (celle qui est livrée à l'hôte : un ADC à 88,2 kHz, divisé par 2, s'affiche en vert) :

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
| `-DJBI_I2S_BCLK_PIN=<gpio>` | 2 | BCLK de l'ADC |
| `-DJBI_I2S_LRCLK_PIN=<gpio>` | 3 | LRCLK de l'ADC |
| `-DJBI_I2S_DATA_PIN=<gpio>` | 4 | données de l'ADC |
| `-DJBI_FORCE_ADC_PIN=<gpio>` | 5 | interrupteur « ADC forcé » vers la masse (-1 = aucun) |
| `-DJBI_STATUS_LED_PIN=<gpio>` | 22 | LED RGB WS2812 d'état (-1 = aucune) |
| `-DJBI_STATUS_LED_BRIGHTNESS=<1..255>` | 32 | luminosité maximale de la LED |
| `-DJBI_STATUS_LED_RGB_ORDER=ON` | OFF | LED en ordre R,V,B au lieu de V,R,B |
| `-DJBI_DEBUG_UART=ON` | OFF | messages de debug sur l'UART0 (GP0 = TX, 115200 bauds) |
| `-DJBI_ADC_88K2_TO_44K1=OFF` | ON | ON : un ADC à 88,2 kHz est livré à 44,1 kHz (filtre de division par 2) |
| `-DJBI_ADC_96K_TO_48K=ON` | OFF | ON : un ADC à 96 kHz est livré à 48 kHz (filtre de division par 2) |

Les coefficients du filtre de division par 2 (`src/halfband_coefs.h`) sont générés par `tools/gen_halfband.py` (numpy et scipy), qui ne sert que pour modifier le filtre.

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

5. **Entrée analogique** : ferme l'interrupteur de GP5 (ou débranche la source S/PDIF et attends 2 s). La LED passe au vert avec J1 sur 22 (88,2 kHz livré à 44,1 kHz), au violet avec J1 sur 24 (96 kHz). Enregistre ensuite à cette fréquence :

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 -d 10 adc.wav    # J1 sur 22
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 96000 -d 10 adc.wav    # J1 sur 24
   ```

   Pour mesurer le bruit de fond, mets les entrées de l'ADC à la masse, enregistre quelques secondes et regarde le niveau RMS (`sox adc.wav -n stats`).

En cas de souci, compile avec `-DJBI_DEBUG_UART=ON` et branche un adaptateur USB-série sur GP0 (TX) et GND : le module y décrit le verrouillage S/PDIF, les horloges de l'ADC, les changements de source, la fréquence demandée par l'hôte, et toutes les 5 s un résumé (recadrages ADC, débordements, tampon vide).

**Un nom plus parlant dans `lsusb`** : `lsusb` affiche le nom de sa base d'identifiants USB, ici « pid.codes Test PID ». Pour afficher ton propre nom, ajoute une entrée hwdb locale :

```bash
sudo tee /etc/udev/hwdb.d/60-jukebox.hwdb <<'EOF'
usb:v1209p0001*
 ID_VENDOR_FROM_DATABASE=Microguy31
 ID_MODEL_FROM_DATABASE=JukeBox USB Audio Input
EOF
sudo systemd-hwdb update
```

## Dépannage de l'entrée analogique

Si la LED reste **rouge faible** en mode ADC, le RP2350 ne voit aucune horloge I2S.

**1. Firmware sonde de broches.** `jbi_pin_probe.uf2` (compilé avec le firmware principal) est un petit firmware de diagnostic : flashe-le, puis lance `cat /dev/ttyACM0` (ou `screen /dev/ttyACM0`). Chaque seconde, il affiche l'activité vue sur GP2 (BCLK), GP3 (LRCLK, fréquence exacte), GP4 (données), GP15 (S/PDIF), GP5 (interrupteur), et GP7 (MCLK, si tu y relies provisoirement la broche M de l'ADC). Sa LED est verte si LRCLK est présent, rouge sinon. Reflashe ensuite le firmware audio.

**2. Mesures au multimètre sur la carte ADC** (continu, pointe noire sur G) :

| Où | Attendu | Sinon |
|---|---|---|
| Languette du LM1117 (3,3 V numérique) | 3,2 à 3,3 V | problème d'alimentation : vérifier le pont du 78M05 |
| Sortie du 78M05 (patte extérieure non reliée à V+) | environ V+ (4,4 à 5 V) | 78M05 non ponté : il lui faut ~7 V en entrée |
| Broche M de J2 (MCLK) | environ 1,6 V (une horloge vaut en moyenne la moitié de 3,3 V) | oscillateur arrêté : vérifier J1 et l'alimentation |
| Broches B et LR de J2 | environ 1,6 V | WM8782 pas en maître : inverseur 1 de S1 sur +, et la broche 20 du WM8782 doit être à 3,3 V |

**3. Vérifier S1 sur les broches du WM8782** : texte de la puce à l'endroit, la broche 1 est au point (en bas à gauche), les broches 1 à 10 vont de gauche à droite en bas, les broches 11 à 20 de droite à gauche en haut. Avec les réglages ci-dessus : broches 20 (M/S) et 8 (FSAMPEN) à 3,3 V, broches 7 (IWL) et 9 (FORMAT) ni à 0 V ni à 3,3 V (inverseur au milieu : broche en l'air). Un inverseur qui ne change pas sa broche est sans doute mal soudé : c'est arrivé sur la carte de l'auteur.

## Identité USB

`1209:0001` est l'identifiant **de test** de [pid.codes](https://pid.codes), libre pour un usage privé et la mise au point. Un PID dédié (1209:2A0D) a été demandé à pid.codes.

Le numéro de série USB est l'identifiant unique de la flash : il diffère d'une carte à l'autre (pratique pour des règles udev). Le nom de produit `JukeBoxInput` donne à Linux un nom de carte ALSA stable, `hw:JukeBoxInput`.

## Licence et crédits

- Ce projet est sous licence **GPL-3.0** (voir `LICENSE`).
- `src/uac1_capture.c`, la structure des descripteurs USB et le programme PIO du récepteur I2S (`src/i2s_rx_slave.pio`) dérivent de **DSPi** de WeebLabs (GPL-3.0-or-later).
- Le décodage S/PDIF utilise **pico_spdif_rx** d'Elehobica (BSD-2-Clause), en sous-module dans `lib/pico_spdif_rx` (version v0.9.4).
- Le programme PIO de la LED (`src/ws2812.pio`) vient de **pico-examples** de Raspberry Pi (BSD-3-Clause).
