# Entrée audio numérique USB à base de RP2350

[English](README.md) | **Français**

Une **entrée audio numérique USB bon marché** : une carte RP2350 à quelques euros et jusqu'à trois récepteurs Toslink font entrer des sources S/PDIF dans un ordinateur, et une carte ADC I2S (WM8782) précédée de quatre relais ajoute quatre entrées analogiques. Branchée en USB, la carte apparaît comme une **carte son d'enregistrement**, sans pilote sous Linux.

Usage typique : une **entrée pour [CamillaDSP](https://github.com/HEnquist/camilladsp)** sur un petit ordinateur Linux (box TV sous Armbian, Raspberry Pi…), pour filtrer un lecteur CD, une TV ou un lecteur réseau. À l'origine, le projet sert d'entrée à un jukebox maison (X96 Max+ / MPD / CamillaDSP), d'où le nom du dépôt et de la carte USB.

Firmware épuré, construit à partir de briques de [DSPi](https://github.com/WeebLabs/DSPi) (pilote de capture USB, récepteur I2S) et de [pico_spdif_rx](https://github.com/elehobica/pico_spdif_rx) (récepteur S/PDIF).

## État : v4 — 3 entrées S/PDIF, 4 entrées analogiques, façade

- 3 entrées S/PDIF (Toslink) sur **GP15, GP14 et GP26**. Un seul décodeur suit l'entrée choisie (une bascule prend environ une demi-seconde) ; les autres entrées sont seulement surveillées.
- 1 **entrée I2S** pour une carte ADC maître de ses horloges (réglages de la carte WM8782 ci-dessous) sur **GP27 / GP28 / GP29** ; sa fréquence est détectée automatiquement.
- **ADC à 88,2 kHz livré à 44,1 kHz** (par défaut) : le RP2350 divise la fréquence par 2 avec un filtre demi-bande à phase linéaire, plat à ±0,00003 dB jusqu'à 20 kHz, qui atténue de plus de 110 dB au-delà de 24,1 kHz (rien ne se replie dans l'audible). Un lecteur CD en S/PDIF et l'entrée analogique ont alors la même fréquence, donc les mêmes réglages CamillaDSP. En option : 96 kHz → 48 kHz.
- **4 entrées analogiques** choisies par des relais devant l'ADC (commandes sur GP3 à GP0), commutées sans clac : l'ancien relais s'ouvre avant que le nouveau se ferme, et le son est coupé 0,2 s.
- **Choix de la source** : mode automatique (la dernière source S/PDIF allumée gagne) ou manuel ; **boutons Haut / Bas** sur GP7 / GP8, les deux ensemble pour passer de l'un à l'autre (voir *Choix de la source*).
- **LED de façade** : une par entrée S/PDIF (GP6, GP5, GP4) et une par entrée analogique (sur la broche de son relais). Une seule LED est allumée : celle de la source choisie.
- **Alerte son faible** : quand la source choisie a un signal mais reste sous −60 dBFS pendant 10 s (un blanc entre deux morceaux ne suffit pas), la LED RGB fait un éclair blanc bref toutes les 2 s.
- Carte son USB **UAC1**, 2 voies, **24 bits**, **44,1 / 48 / 88,2 / 96 kHz**, endpoint asynchrone (le module suit l'horloge de la source, sans rééchantillonnage).
- **Transparence** : les échantillons de la source sont transmis tels quels (une source 16 bits arrive complétée de zéros dans le format 24 bits), sauf ceux de l'ADC quand sa fréquence est divisée par 2.
- **Sécurité** :
  - si l'hôte enregistre à une autre fréquence que la source, le module envoie du **silence** au débit demandé (jamais de son à la mauvaise vitesse) ;
  - un flux **non-PCM** (Dolby Digital, DTS…) est **coupé**.

**Essayé sur la carte** : capture S/PDIF, entrée analogique et alerte son faible. **Pas encore essayé** : LED de façade, relais, et plusieurs entrées S/PDIF en même temps.

Prévu ensuite : choix de la source et état depuis l'ordinateur (commande USB).

## Câblage

### Entrées S/PDIF

| Récepteur Toslink | Carte RP2350 |
|---|---|
| Sortie données, entrée 1 | **GP15** |
| Sortie données, entrée 2 | **GP14** |
| Sortie données, entrée 3 | **GP26** |
| VCC | **3V3** |
| GND | GND |

Un récepteur par entrée ; une entrée inutilisée peut rester en l'air (tirage interne vers la masse). Alimente les récepteurs en **3,3 V** si possible (DLR1160, PLR135…). S'il ne fonctionne qu'en 5 V (TORX147…), mets un pont diviseur sur la ligne de données (par exemple 1 kΩ en série et 2,2 kΩ vers la masse) : la tolérance 5 V des GPIO n'est garantie que sur les RP2350 récents (stepping A4), et seulement carte alimentée.

### Entrée analogique (carte ADC WM8782)

| Carte ADC (connecteur de sortie J2) | Carte RP2350 |
|---|---|
| B (BCLK) | **GP27** |
| LR (LRCLK) | **GP28** |
| D (données) | **GP29** |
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

### Façade : boutons, LED, relais

| Carte RP2350 | Brancher |
|---|---|
| **GP7** | bouton poussoir **Haut** vers la masse |
| **GP8** | bouton poussoir **Bas** vers la masse |
| **GP6, GP5, GP4** | LED de l'entrée S/PDIF 1, 2, 3 (LED + résistance de 1 kΩ vers la masse) |
| **GP3, GP2, GP1, GP0** | relais de l'entrée analogique 1, 2, 3, 4 (et sa LED) |

Les boutons utilisent les tirages internes vers le haut. Un GPIO ne peut pas alimenter une bobine de relais : passe par un transistor (avec une diode de roue libre) ou un module relais. Beaucoup de modules s'activent quand leur entrée est à l'état **bas** (« low level trigger ») : compile alors avec `-DJBI_RELAY_ACTIVE_LOW=ON` et utilise les LED du module. Prends un relais de signal double (2RT) par entrée analogique, pour commuter la gauche et la droite ; les sorties des relais vont toutes à l'entrée de la carte ADC (J4). Une entrée non câblée se désactive avec `-DJBI_ANALOGn_PIN=-1` (l'entrée analogique 1 existe toujours, avec ou sans relais). L'UART de debug utilise GP0 : avec `JBI_DEBUG_UART`, l'entrée analogique 4 est désactivée.

**Alimentation de la carte ADC** : son régulateur 78M05 demande au moins ~7 V sur V+. Pour l'alimenter avec le 5 V USB, **relie l'entrée et la sortie du 78M05** (ses deux pattes extérieures ; la languette et la patte du milieu sont la masse) et alimente V+ avec le 5 V de la carte RP2350, idéalement à travers un petit filtre RC (4,7 Ω en série + 470 µF vers la masse) pour garder le bruit de l'USB loin de l'alimentation analogique de l'ADC. Le LM1117-3.3 qui alimente la partie numérique garde assez de marge.

### Choix de la source

Sept sources, dans cet ordre : S/PDIF 1, 2, 3, puis entrées analogiques 1, 2, 3, 4. **Haut** passe à la suivante, **Bas** à la précédente (un appui compte au relâchement du bouton). **Haut et Bas ensemble** font passer du mode **auto** au mode **manuel** et inversement ; le module démarre en auto.

- Une entrée S/PDIF est **allumée** quand son signal est là sans interruption depuis 300 ms, et **éteinte** après 2 s sans signal (pas de va-et-vient aux changements de piste ou de fréquence). La plupart des appareils envoient du S/PDIF en continu dès qu'ils sont allumés, même en pause : « allumée » veut dire que la source est en marche, pas que la musique joue. Le module ne peut pas savoir si une source analogique est allumée.

**Mode auto**

- **La dernière source S/PDIF allumée gagne.** Si deux s'allument ensemble, la première dans l'ordre 1, 2, 3 gagne.
- Si la source choisie s'éteint, le module revient à la dernière source S/PDIF allumée encore en marche, sinon à la dernière entrée analogique choisie.
- Haut / Bas parcourent les sources S/PDIF allumées et les entrées analogiques (tant que les horloges de l'ADC sont là) : on peut écouter la platine pendant que la TV est allumée. Ce choix tient jusqu'à ce qu'une source S/PDIF s'allume (elle prend la main) ou que la source choisie s'éteigne.

**Mode manuel**

- Rien ne change tout seul. Haut / Bas parcourent les sept entrées, même sans signal : on peut choisir une source avant de l'allumer.

Dans les deux modes, un flux S/PDIF non-PCM reste sélectionné (coupé, LED orange) pour que le problème se voie : appuie sur Haut ou Bas pour passer à la suite.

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
| éclair blanc bref toutes les 2 s, par-dessus le reste | signal présent, mais le son est resté sous −60 dBFS pendant 10 s (source en pause ou coupée) |

Couleur de la fréquence de la source (celle qui est livrée à l'hôte : un ADC à 88,2 kHz, divisé par 2, s'affiche en vert) :

| Fréquence | Couleur |
|---|---|
| 44,1 kHz | vert |
| 48 kHz | bleu |
| 88,2 kHz | cyan |
| 96 kHz | violet |
| autre (non prise en charge) | jaune |

**Changement de mode** : 1 éclair blanc long = auto, 3 éclairs blancs courts = manuel, puis retour à l'affichage normal. La source choisie se voit sur les LED de façade.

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
| `-DJBI_SPDIF1_PIN=<gpio>` | 15 | entrée S/PDIF 1 (-1 = aucune) |
| `-DJBI_SPDIF2_PIN=<gpio>` | 14 | entrée S/PDIF 2 (-1 = aucune) |
| `-DJBI_SPDIF3_PIN=<gpio>` | 26 | entrée S/PDIF 3 (-1 = aucune) |
| `-DJBI_I2S_BCLK_PIN=<gpio>` | 27 | BCLK de l'ADC |
| `-DJBI_I2S_LRCLK_PIN=<gpio>` | 28 | LRCLK de l'ADC |
| `-DJBI_I2S_DATA_PIN=<gpio>` | 29 | données de l'ADC |
| `-DJBI_BUTTON_UP_PIN=<gpio>` | 7 | bouton poussoir Haut, vers la masse (-1 = aucun) |
| `-DJBI_BUTTON_DOWN_PIN=<gpio>` | 8 | bouton poussoir Bas, vers la masse (-1 = aucun) |
| `-DJBI_SPDIF1_LED_PIN=<gpio>` … `SPDIF3_LED_PIN` | 6, 5, 4 | LED des entrées S/PDIF 1 à 3 (-1 = aucune) |
| `-DJBI_ANALOG1_PIN=<gpio>` … `ANALOG4_PIN` | 3, 2, 1, 0 | relais (et LED) des entrées analogiques 1 à 4 (-1 = entrée absente ; l'entrée 1 est alors sans relais) |
| `-DJBI_RELAY_ACTIVE_LOW=ON` | OFF | relais activés par un niveau bas |
| `-DJBI_STATUS_LED_PIN=<gpio>` | 22 | LED RGB WS2812 d'état (-1 = aucune) |
| `-DJBI_STATUS_LED_BRIGHTNESS=<1..255>` | 32 | luminosité maximale de la LED |
| `-DJBI_STATUS_LED_RGB_ORDER=ON` | OFF | LED en ordre R,V,B au lieu de V,R,B |
| `-DJBI_DEBUG_UART=ON` | OFF | messages de debug sur l'UART0 (GP0 = TX, 115200 bauds ; l'entrée analogique 4 est alors désactivée) |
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

5. **Entrée analogique** : appuie sur Haut ou Bas jusqu'à ce que la LED de l'entrée analogique 1 s'allume (ou éteins les sources S/PDIF et attends 2 s). La LED RGB passe au vert avec J1 sur 22 (88,2 kHz livré à 44,1 kHz), au violet avec J1 sur 24 (96 kHz). Enregistre ensuite à cette fréquence :

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 -d 10 adc.wav    # J1 sur 22
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 96000 -d 10 adc.wav    # J1 sur 24
   ```

   Pour mesurer le bruit de fond, mets les entrées de l'ADC à la masse, enregistre quelques secondes et regarde le niveau RMS (`sox adc.wav -n stats`).

6. **Plusieurs entrées S/PDIF** : allume une deuxième source S/PDIF. Environ une demi-seconde plus tard, le module passe dessus et sa LED s'allume. Appuie sur Haut ou Bas pour revenir en arrière.

7. **Mode manuel et son faible** : appuie sur Haut et Bas ensemble (3 éclairs blancs courts) : plus rien ne change tout seul, et Haut / Bas parcourent les sept entrées. Mets la source en pause : au bout de 10 s, la LED RGB fait un éclair blanc bref toutes les 2 s. Appuie à nouveau sur Haut et Bas ensemble pour revenir en auto (1 éclair long).

En cas de souci, compile avec `-DJBI_DEBUG_UART=ON` et branche un adaptateur USB-série sur GP0 (TX) et GND : le module y décrit le verrouillage S/PDIF, les horloges de l'ADC, les sources qui s'allument et s'éteignent, les changements de mode et de source, la fréquence demandée par l'hôte, et toutes les 5 s un résumé (recadrages ADC, débordements, tampon vide).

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

**1. Firmware sonde de broches.** `jbi_pin_probe.uf2` (compilé avec le firmware principal) est un petit firmware de diagnostic : flashe-le, puis lance `cat /dev/ttyACM0` (ou `screen /dev/ttyACM0`). Chaque seconde, il affiche l'activité vue sur GP27 (BCLK), GP28 (LRCLK, fréquence exacte), GP29 (données), GP15 / GP14 / GP26 (entrées S/PDIF 1 à 3) et GP7 / GP8 (boutons), et il allume les sorties GP6 à GP0 une par une (LED et relais), pour vérifier leur câblage. Sa LED est verte si LRCLK est présent, rouge sinon. Reflashe ensuite le firmware audio.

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

## Historique des versions

| Version | Firmware | Nouveautés |
|---|---|---|
| v4 | 0.4.0 | 3 entrées S/PDIF, 4 entrées analogiques à relais, boutons Haut / Bas, modes auto / manuel, LED de façade, alerte son faible ; ADC déplacé sur GP27-29 |
| v3 | 0.3.0 | ADC à 88,2 kHz livré à 44,1 kHz (filtre de division par 2) |
| v2 | 0.2.0 | entrée analogique (ADC I2S WM8782), interrupteur « ADC forcé » |
| v1 | 0.1.0 | entrée S/PDIF vers carte son USB, LED RGB d'état |

## Licence et crédits

- Ce projet est sous licence **GPL-3.0** (voir `LICENSE`).
- `src/uac1_capture.c`, la structure des descripteurs USB et le programme PIO du récepteur I2S (`src/i2s_rx_slave.pio`) dérivent de **DSPi** de WeebLabs (GPL-3.0-or-later).
- Le décodage S/PDIF utilise **pico_spdif_rx** d'Elehobica (BSD-2-Clause), en sous-module dans `lib/pico_spdif_rx` (version v0.9.4).
- Le programme PIO de la LED (`src/ws2812.pio`) vient de **pico-examples** de Raspberry Pi (BSD-3-Clause).
