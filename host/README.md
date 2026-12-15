# Host service: source selection and CamillaDSP profiles

**English** | [Français](README.fr.md)

`jbi_service.py` runs on the computer the board is plugged into (written for an X96 Max+ TV box running Armbian, with MPD and CamillaDSP). It:

- keeps the board's **control port** open, and reconnects when the board is unplugged and plugged back;
- loads the **CamillaDSP profile of the selected source**, with the capture rate the board announces: a CD player at 44.1 kHz, then a TV at 48 kHz, nothing to touch;
- treats **MPD as one more source**:
  - starting playback in MPD switches back to MPD;
  - an S/PDIF source switching on, a press on the board's buttons or a choice in the web page: the board takes over, and MPD is paused;
  - an input switching off (the board merely falling back) does not interrupt MPD;
- serves a small **local HTTP API** for a web page (a source selector is provided in `web/`).

## Files

| File | Purpose |
|---|---|
| `jbi_service.py` | the service |
| `jbi.example.yml` | commented example configuration |
| `jbi.service` | systemd unit |
| `70-jukeboxinput.rules` | udev rule: `/dev/jukeboxinput` link, and ModemManager kept away from the port |
| `web/jbi.php` | relay between the web page and the service |
| `web/jbi_sources.js` | source selector for the page |
| `web/demo.html` | selector demo without the service (open it in a browser) |
| `tests/` | tests, no hardware needed: `python3 -m unittest discover -s host/tests` |

## Installation (Armbian, Debian)

```bash
sudo apt install python3-serial python3-yaml python3-websocket
sudo useradd --system --no-create-home --shell /usr/sbin/nologin jbi
sudo install -D -m 755 host/jbi_service.py /opt/jbi/jbi_service.py
sudo install -D -m 644 host/jbi.example.yml /etc/jbi/jbi.yml       # then adapt it
sudo install -m 644 host/70-jukeboxinput.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
sudo install -m 644 host/jbi.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now jbi
journalctl -u jbi -f                                              # what the service does
```

To try it by hand: `python3 host/jbi_service.py --config my-config.yml -v` (`-v`: debug messages, the board's included), with `active_config` in a folder you can write to.

## CamillaDSP

- CamillaDSP must run with its websocket server (`-p 1234`). With a state file (`-s state.yml`) it restarts on the last profile loaded.
- The service does not modify your profiles: it copies the source's profile to `/var/lib/jbi/active.yml`, setting `devices.capture_samplerate` to the announced rate for the board's inputs, then sends `SetConfigFilePath` and `Reload`. It only reloads when the profile or the rate changes; when the source loses its signal, the current settings are kept.
- **Profile for the board's inputs**: your usual configuration, with the board as capture device and an asynchronous resampler (the board follows the source clock, which is not the output's clock):

  ```yaml
  devices:
    samplerate: 48000              # output rate (unchanged)
    capture_samplerate: 44100      # replaced by the service for each source
    enable_rate_adjust: true       # follows the source clock
    resampler:
      type: AsyncSinc
      profile: Balanced
    capture:
      type: Alsa
      channels: 2
      device: "hw:JukeBoxInput"
      format: S24_3_LE             # S24LE3 with CamillaDSP 2
    playback:
      # your usual output
  ```

- **MPD profile**: your current configuration, capturing what MPD plays.
- A source can have its own profile (an equalisation for the turntable, say): `profile:` in its section of the configuration; otherwise it uses `default_profile`.

## Configuration

Everything is in `jbi.example.yml`, with comments: serial port (`auto` finds it), CamillaDSP address, MPD (`mpd: null` to do without), profiles, and the sources offered in the page, in the order you want, with their names ("CD player", "Turntable"…). An input missing from the list is not offered.

## Web page

Put `web/jbi.php` and `web/jbi_sources.js` next to the page, on the computer running the service, then add to the page:

```html
<div id="jbi-sources"></div>
<script src="jbi_sources.js"></script>
```

The selector shows the sources (green dot: signal present; greyed: no signal, in auto mode), the selected source in green, and the board's mode ("Auto" / "Manuel": a tap switches it). Below: the sample rate and the warnings (very low sound, non-PCM stream, CamillaDSP error). Without the service (a computer without the board) it stays hidden, so the same page can be served everywhere. Its texts are in French.

`web/demo.html` shows it running against a fake service.

## Local API (127.0.0.1:8099)

| Request | Effect |
|---|---|
| `GET /api/status` | state: `{"ok":true,"active":"spdif1","mode":"auto","sources":[…],"format":{…},"module":{…},"mpd":"pause","camilladsp":{…}}` |
| `GET /api/select?source=spdif1` | selects a source: `mpd`, `spdif1` … `spdif3`, `analog1` … `analog4` |
| `GET /api/mode?mode=manual` | board mode: `auto` or `manual` |
| `GET /api/levels` | level meter: `{"ok":true,"peak_db":[-12.5,-13.0]}` (left, right); stays on for 10 s after the last request |

The same paths accept a `POST` with a JSON body (`{"source":"spdif1"}`). A refused request answers `400 {"ok":false,"error":"…"}` (messages in French).

Each entry of `sources`: `id`, `label`, `available` (selectable now), `on` (signal present).

## Troubleshooting

- `journalctl -u jbi -f`: board connection, source changes, profiles loaded, CamillaDSP errors.
- "module non connecté" (board not connected): check `ls -l /dev/jukeboxinput /dev/serial/by-id/`; the service runs in the `dialout` group.
- Without the udev rule, ModemManager (if installed) may open the port after plugging in and send AT commands to it: install the rule.
- CamillaDSP error (`camilladsp.error` in the state, in red in the page): CamillaDSP's message tells what to fix in the profile.
