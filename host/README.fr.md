# Service de l'ordinateur : choix de source et profils CamillaDSP

[English](README.md) | **Français**

`jbi_service.py` tourne sur l'ordinateur où le module est branché (écrit pour une box X96 Max+ sous Armbian, avec MPD et CamillaDSP). Il :

- garde ouvert le **port série de commande** du module, et s'y reconnecte s'il est débranché ;
- charge dans **CamillaDSP le profil de la source écoutée**, avec la fréquence de capture annoncée par le module : un lecteur CD à 44,1 kHz puis une TV à 48 kHz, sans rien toucher ;
- traite **MPD comme une source de plus** :
  - lancer la lecture dans MPD fait revenir sur MPD ;
  - une source S/PDIF qui s'allume, un appui sur les boutons du module ou un choix dans la page web : le module prend la main, et MPD se met en pause ;
  - une entrée qui s'éteint (simple repli du module) ne coupe pas MPD ;
- offre une petite **API HTTP locale**, pour une page web (sélecteur fourni dans `web/`).

## Fichiers

| Fichier | Rôle |
|---|---|
| `jbi_service.py` | le service |
| `jbi.example.yml` | exemple de configuration, commenté |
| `jbi.service` | unité systemd |
| `70-jukeboxinput.rules` | règle udev : lien `/dev/jukeboxinput`, et ModemManager tenu à l'écart du port |
| `web/jbi.php` | relais entre la page web et le service |
| `web/jbi_sources.js` | sélecteur de source pour la page |
| `web/demo.html` | démonstration du sélecteur sans le service (à ouvrir dans un navigateur) |
| `tests/` | tests sans matériel : `python3 -m unittest discover -s host/tests` |

## Installation (Armbian, Debian)

```bash
sudo apt install python3-serial python3-yaml python3-websocket
sudo useradd --system --no-create-home --shell /usr/sbin/nologin jbi
sudo install -D -m 755 host/jbi_service.py /opt/jbi/jbi_service.py
sudo install -D -m 644 host/jbi.example.yml /etc/jbi/jbi.yml       # puis l'adapter
sudo install -m 644 host/70-jukeboxinput.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
sudo install -m 644 host/jbi.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now jbi
journalctl -u jbi -f                                              # ce que fait le service
```

Pour l'essayer à la main : `python3 host/jbi_service.py --config ma-config.yml -v` (`-v` : messages de debug, y compris ceux du module), avec `active_config` dans un dossier où tu peux écrire.

## CamillaDSP

- CamillaDSP doit être lancé avec son serveur websocket (`-p 1234`). Avec un fichier d'état (`-s etat.yml`), il repart sur le dernier profil chargé quand il redémarre.
- Le service ne modifie pas tes profils : il recopie celui de la source dans `/var/lib/jbi/active.yml`, en y mettant pour les entrées du module `devices.capture_samplerate` = la fréquence annoncée, puis envoie `SetConfigFilePath` et `Reload`. Il ne recharge que si le profil ou la fréquence change ; si la source perd son signal, le réglage en place est gardé.
- **Profil des entrées du module** : ta configuration habituelle, avec le module en capture et un rééchantillonneur asynchrone (le module suit l'horloge de la source, qui n'est pas celle de la sortie) :

  ```yaml
  devices:
    samplerate: 48000              # fréquence de la sortie (inchangée)
    capture_samplerate: 44100      # remplacée par le service à chaque source
    enable_rate_adjust: true       # suit l'horloge de la source
    resampler:
      type: AsyncSinc
      profile: Balanced
    capture:
      type: Alsa
      channels: 2
      device: "hw:JukeBoxInput"
      format: S24_3_LE             # S24LE3 avec CamillaDSP 2
    playback:
      # ta sortie habituelle
  ```

- **Profil de MPD** : ta configuration actuelle, qui capture ce que joue MPD.
- Une source peut avoir son propre profil (une égalisation pour la platine, par exemple) : `profile:` dans sa section de la configuration ; sinon elle prend `default_profile`.

## Configuration

Tout est dans `jbi.example.yml`, commenté : port série (`auto` le trouve tout seul), adresse de CamillaDSP, MPD (`mpd: null` pour s'en passer), profils, et les sources proposées dans la page, dans l'ordre voulu, avec leur nom (« Lecteur CD », « Platine »…). Une entrée absente de la liste n'est pas proposée.

## La page web

Poser `web/jbi.php` et `web/jbi_sources.js` à côté de la page, sur la machine où tourne le service, puis ajouter dans la page :

```html
<div id="jbi-sources"></div>
<script src="jbi_sources.js"></script>
```

Le sélecteur montre les sources (point vert : signal présent ; grisée : pas de signal, en mode auto), la source écoutée en vert, et le mode du module (« Auto » / « Manuel » : un appui le bascule). Dessous : la fréquence, et les alertes (son très faible, flux non PCM, CamillaDSP en erreur). Sans le service (machine sans module), il reste caché : la même page peut servir sur toutes les machines.

`web/demo.html` le montre avec un faux service, pour voir à quoi il ressemble.

## API locale (127.0.0.1:8099)

| Requête | Effet |
|---|---|
| `GET /api/status` | état : `{"ok":true,"active":"spdif1","mode":"auto","sources":[…],"format":{…},"module":{…},"mpd":"pause","camilladsp":{…}}` |
| `GET /api/select?source=spdif1` | choisit une source : `mpd`, `spdif1` … `spdif3`, `analog1` … `analog4` |
| `GET /api/mode?mode=manual` | mode du module : `auto` ou `manual` |
| `GET /api/levels` | vumètre : `{"ok":true,"peak_db":[-12.5,-13.0]}` (gauche, droite) ; reste actif 10 s après la dernière demande |

Les mêmes adresses acceptent un `POST` avec un corps JSON (`{"source":"spdif1"}`). Une demande refusée répond `400 {"ok":false,"error":"pas de signal sur cette entrée (mode auto)"}`.

Chaque source de `sources` : `id`, `label`, `available` (choisissable maintenant), `on` (signal présent).

## Dépannage

- `journalctl -u jbi -f` : connexion du module, changements de source, profils chargés, erreurs CamillaDSP.
- « module non connecté » : vérifier `ls -l /dev/jukeboxinput /dev/serial/by-id/` ; le service tourne dans le groupe `dialout`.
- Sans la règle udev, ModemManager (s'il est installé) peut ouvrir le port après le branchement et y envoyer des commandes AT : installer la règle.
- CamillaDSP en erreur (`camilladsp.error` dans l'état, en rouge dans la page) : le message de CamillaDSP dit quoi corriger dans le profil.
