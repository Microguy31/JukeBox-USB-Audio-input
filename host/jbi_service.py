#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
jbi_service.py — service de la X96 pour l'entrée audio USB RP2350 (JukeBoxInput)

- garde le port série de commande du module (et s'y reconnecte tout seul) ;
- charge dans CamillaDSP le profil de la source écoutée, avec la fréquence de
  capture annoncée par le module ;
- traite MPD comme une 8e source : lancer la lecture dans MPD fait revenir
  sur MPD ; une source S/PDIF qui s'allume, ou un choix fait sur le module
  (boutons) ou dans la page web, prend la main et met MPD en pause ;
- offre une petite API HTTP locale, pour la page PHP du jukebox.

Dépendances (Debian / Armbian) : python3-serial python3-yaml python3-websocket
Usage : jbi_service.py --config /etc/jbi/jbi.yml [-v]
"""
import argparse
import glob
import json
import logging
import os
import queue
import signal
import socket
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

import yaml

try:
    import serial                       # python3-serial (pyserial)
except ImportError:                     # pragma: no cover
    serial = None
try:
    import websocket                    # python3-websocket (websocket-client)
except ImportError:                     # pragma: no cover
    websocket = None

log = logging.getLogger("jbi")

INPUT_IDS = ["spdif1", "spdif2", "spdif3", "analog1", "analog2", "analog3", "analog4"]
ALL_IDS = ["mpd"] + INPUT_IDS
LEVELS_IDLE_S = 10          # vumètre coupé 10 s après la dernière demande
STARTUP_WAIT_S = 5          # au démarrage, temps laissé au module pour se signaler
SELECT_WAIT_S = 3           # délai de confirmation d'un choix fait dans la page web


# Refus du module, traduits pour la page web
FW_ERRORS = {
    "input off (auto mode)": "pas de signal sur cette entrée (mode auto)",
    "input not wired": "entrée non câblée sur ce module",
    "bad argument": "argument refusé par le module",
    "unknown command": "commande inconnue du module",
}


class UserError(Exception):
    """Demande impossible (renvoyée telle quelle à l'API)."""


def fw_error(reply):
    msg = reply.get("msg") or "refusé"
    return UserError(FW_ERRORS.get(msg, msg))


# --------------------------------------------------------------------------
# Configuration
# --------------------------------------------------------------------------
DEFAULTS = {
    "serial": "auto",
    "http": {"host": "127.0.0.1", "port": 8099},
    "camilladsp": {"url": "ws://127.0.0.1:1234", "active_config": "/var/lib/jbi/active.yml"},
    "mpd": {"host": "localhost", "port": 6600, "password": None},
    "default_profile": None,
    "sources": {},
}


def load_config(path):
    with open(path, encoding="utf-8") as f:
        user = yaml.safe_load(f) or {}
    cfg = json.loads(json.dumps(DEFAULTS))         # copie profonde
    for key, value in user.items():
        if isinstance(value, dict) and isinstance(cfg.get(key), dict):
            cfg[key].update(value)
        else:
            cfg[key] = value
    base = os.path.dirname(os.path.abspath(path))

    def resolve(profile):
        return os.path.join(base, profile) if profile and not os.path.isabs(profile) else profile

    for sid, conf in list(cfg["sources"].items()):
        if sid not in ALL_IDS:
            raise ValueError(f"source inconnue dans la configuration : {sid} (attendu : {', '.join(ALL_IDS)})")
        conf = dict(conf or {})
        conf["profile"] = resolve(conf.get("profile"))
        cfg["sources"][sid] = conf
    cfg["default_profile"] = resolve(cfg.get("default_profile"))
    return cfg


# --------------------------------------------------------------------------
# Port série du module
# --------------------------------------------------------------------------
class LinkError(Exception):
    pass


class RpLink:
    """Port série de commande du module : événements JSON, commandes texte."""

    PATTERNS = ["/dev/jukeboxinput", "/dev/serial/by-id/usb-Microguy31_JukeBoxInput_*-if02"]
    REPLIES = {"status": {"status"}, "info": {"info"}, "stats": {"stats"}, "help": {"help"}}

    def __init__(self, port, on_event, on_connect=None, on_disconnect=None):
        self.port_setting = port
        self.on_event = on_event
        self.on_connect = on_connect or (lambda: None)
        self.on_disconnect = on_disconnect or (lambda: None)
        self._ser = None
        self._cmd_lock = threading.Lock()
        self._pending = None

    @property
    def connected(self):
        return self._ser is not None

    def find_port(self):
        if self.port_setting and self.port_setting != "auto":
            return self.port_setting if os.path.exists(self.port_setting) else None
        for pattern in self.PATTERNS:
            found = sorted(glob.glob(pattern))
            if found:
                return found[0]
        return None

    def run(self, stop):
        """Boucle de lecture, avec reconnexion (dans son propre fil)."""
        while not stop.is_set():
            port = self.find_port()
            if not port:
                stop.wait(2)
                continue
            try:
                ser = serial.Serial(port, 115200, timeout=0.5)   # DTR levé : le module parle
            except (OSError, serial.SerialException) as e:
                log.warning("port %s : %s", port, e)
                stop.wait(2)
                continue
            log.info("module connecté sur %s", port)
            self._ser = ser
            self.on_connect()
            try:
                self._read_loop(ser, stop)
            except (OSError, serial.SerialException) as e:
                log.warning("module déconnecté : %s", e)
            finally:
                self._ser = None
                try:
                    ser.close()
                except Exception:               # pragma: no cover
                    pass
                self.on_disconnect()
            stop.wait(1)

    def _read_loop(self, ser, stop):
        buf = b""
        while not stop.is_set():
            chunk = ser.read(ser.in_waiting or 1)       # attend au plus « timeout »
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                self.handle_line(raw)
            if len(buf) > 4096:                         # pas de fin de ligne : du bruit
                buf = b""

    def handle_line(self, raw):
        text = raw.decode("utf-8", "replace").strip()
        if not text.startswith("{"):
            return
        try:
            ev = json.loads(text)
        except ValueError:
            log.debug("ligne illisible : %s", text)
            return
        if isinstance(ev, dict):
            self.dispatch(ev)

    def dispatch(self, ev):
        kind = ev.get("event")
        pending = self._pending
        if pending and kind in pending[0]:
            try:
                pending[1].put_nowait(ev)
            except queue.Full:
                pass
        if kind in ("status", "info", "levels", "log"):
            self.on_event(ev)

    def command(self, text, timeout=1.5):
        """Envoie une commande et attend sa réponse (ok, error, ou la donnée demandée)."""
        with self._cmd_lock:
            ser = self._ser
            if ser is None:
                raise LinkError("module non connecté")
            expect = self.REPLIES.get(text.split()[0], {"ok"}) | {"error"}
            replies = queue.Queue(maxsize=1)
            self._pending = (expect, replies)
            try:
                ser.write((text + "\n").encode())
                return replies.get(timeout=timeout)
            except queue.Empty:
                raise LinkError(f"pas de réponse à « {text} »") from None
            except (OSError, serial.SerialException) as e:
                raise LinkError(str(e)) from None
            finally:
                self._pending = None


# --------------------------------------------------------------------------
# MPD (protocole texte minimal)
# --------------------------------------------------------------------------
class MpdError(Exception):
    pass


class MpdConnection:
    def __init__(self, host, port, password=None, timeout=5):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.f = self.sock.makefile("rwb")
        if not self._readline().startswith("OK MPD"):
            raise MpdError("ce n'est pas un serveur MPD")
        if password:
            self.command(f'password "{password}"')

    def _readline(self):
        line = self.f.readline()
        if not line:
            raise MpdError("connexion fermée par MPD")
        return line.decode("utf-8", "replace").rstrip("\n")

    def command(self, cmd):
        self.f.write((cmd + "\n").encode())
        self.f.flush()
        result = {}
        while True:
            line = self._readline()
            if line == "OK":
                return result
            if line.startswith("ACK"):
                raise MpdError(line)
            key, _, value = line.partition(": ")
            result[key] = value

    def close(self):
        try:
            self.f.close()
            self.sock.close()
        except OSError:                         # pragma: no cover
            pass


class MpdLink:
    """Suit l'état de lecture de MPD (play / pause / stop) et sait le mettre en pause."""

    def __init__(self, host, port, password, on_state):
        self.host, self.port, self.password = host, port, password
        self.on_state = on_state

    def _connect(self, timeout=5):
        return MpdConnection(self.host, self.port, self.password, timeout)

    def run(self, stop):
        while not stop.is_set():
            conn = None
            try:
                conn = self._connect()
                self.on_state(conn.command("status").get("state"))
                conn.sock.settimeout(None)          # idle : attente sans limite
                while not stop.is_set():
                    conn.command("idle player")
                    self.on_state(conn.command("status").get("state"))
            except (OSError, MpdError) as e:
                log.warning("MPD : %s", e)
                stop.wait(3)
            finally:
                if conn:
                    conn.close()

    def pause(self):
        try:
            conn = self._connect()
            try:
                conn.command("pause 1")
            finally:
                conn.close()
            log.info("MPD mis en pause")
        except (OSError, MpdError) as e:
            log.warning("MPD : pause impossible : %s", e)


# --------------------------------------------------------------------------
# CamillaDSP (API websocket)
# --------------------------------------------------------------------------
class CamillaError(Exception):
    pass


class Camilla:
    def __init__(self, url, active_path):
        self.url = url
        self.active_path = active_path

    def _call(self, cmd):
        if websocket is None:
            raise CamillaError("module python3-websocket manquant")
        try:
            ws = websocket.create_connection(self.url, timeout=5)
        except Exception as e:
            raise CamillaError(f"CamillaDSP injoignable ({self.url}) : {e}") from None
        try:
            ws.send(json.dumps(cmd))
            reply = json.loads(ws.recv())
        finally:
            ws.close()
        name = cmd if isinstance(cmd, str) else next(iter(cmd))
        if (reply.get(name) or {}).get("result") != "Ok":
            raise CamillaError(f"{name} refusé : {reply}")
        return reply

    def load_profile(self, profile, capture_rate=None):
        """Copie le profil dans le fichier actif (fréquence de capture comprise) et le charge."""
        with open(profile, encoding="utf-8") as f:
            data = yaml.safe_load(f) or {}
        if capture_rate:
            data.setdefault("devices", {})["capture_samplerate"] = int(capture_rate)
        os.makedirs(os.path.dirname(self.active_path) or ".", exist_ok=True)
        tmp = self.active_path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            yaml.safe_dump(data, f, sort_keys=False, allow_unicode=True)
        os.replace(tmp, self.active_path)
        self._call({"SetConfigFilePath": self.active_path})
        self._call("Reload")


# --------------------------------------------------------------------------
# Logique
# --------------------------------------------------------------------------
class Controller:
    """Décide de la source écoutée par CamillaDSP : MPD ou une entrée du module."""

    def __init__(self, cfg, camilla, mpd=None, rp=None, clock=time.monotonic):
        self.cfg = cfg
        self.camilla = camilla
        self.mpd = mpd
        self.rp = rp
        self.clock = clock
        self.lock = threading.RLock()
        self.active = None              # "mpd", une entrée du module, ou None (pas encore décidé)
        self.rp_status = None
        self.rp_info = None
        self.mpd_state = None
        self.pending_select = None      # (entrée, heure) demandée par l'API, en attente de confirmation
        self.applied = None             # (profil, fréquence) chargé dans CamillaDSP
        self.camilla_error = None
        self.levels = None
        self.levels_on = False
        self.levels_asked = 0.0
        self.started = clock()

    # ---- événements ------------------------------------------------------
    def on_rp_event(self, ev):
        kind = ev.get("event")
        if kind == "status":
            self.on_rp_status(ev)
        elif kind == "info":
            with self.lock:
                self.rp_info = ev
                self.levels_on = False          # le module repart vumètre coupé
        elif kind == "levels":
            self.levels = ev.get("peak_db")
        elif kind == "log":
            log.debug("[module] %s", ev.get("msg"))

    def on_rp_disconnect(self):
        with self.lock:
            self.rp_status = None
            self.levels_on = False
            if self.active not in (None, "mpd"):
                self.applied = None         # CamillaDSP a perdu sa capture : à recharger au retour

    def on_rp_status(self, st):
        with self.lock:
            prev = self.rp_status
            self.rp_status = st
            src, rate = st.get("source"), st.get("rate") or 0
            confirmed = bool(self.pending_select) and self.pending_select[0] == src
            if confirmed:
                self.pending_select = None              # choix de la page web confirmé
            if self.active is None:
                if self.mpd_state == "play":
                    self._activate_mpd()
                elif src:
                    self._activate_input(src, rate, pause_mpd=False)
                return
            if self.active == "mpd":
                if src and (confirmed or self._takes_over(prev, st)):
                    self._activate_input(src, rate)
            elif src:
                self._activate_input(src, rate, pause_mpd=False)    # on suit le module

    def _takes_over(self, prev, st):
        """Pendant que MPD joue, le module prend-il la main ?"""
        src = st.get("source")
        if prev is None:
            return False
        if "presses" in st and st["presses"] != prev.get("presses"):
            return True                                 # quelqu'un a touché les boutons du module
        if src == prev.get("source"):
            return False
        now_on = set(st.get("present") or [])
        was_on = set(prev.get("present") or [])
        if src.startswith("spdif") and src in now_on - was_on:
            return True                                 # une source S/PDIF vient de s'allumer
        # Changement alors que l'ancienne source est toujours là : choix aux boutons.
        # (Si elle s'est éteinte, c'est un simple repli du module : MPD garde la main.)
        return prev.get("source") in now_on

    def on_mpd_state(self, state):
        with self.lock:
            prev, self.mpd_state = self.mpd_state, state
            if state == "play" and prev != "play":
                self._activate_mpd()

    # ---- actions ---------------------------------------------------------
    def _profile(self, sid):
        src = self.cfg["sources"].get(sid) or {}
        if src.get("profile"):
            return src["profile"]
        return self.cfg.get("default_profile") if sid != "mpd" else None

    def _apply(self, sid, rate):
        profile = self._profile(sid)
        if not profile:
            log.warning("pas de profil CamillaDSP pour %s", sid)
            return
        if sid == "mpd":
            rate = None
        elif not rate:
            # Pas de signal : on garde le réglage en place s'il est déjà pour ce profil,
            # sinon on charge le profil tel quel (sa propre fréquence de capture).
            if self.applied and self.applied[0] == profile:
                return
            rate = None
        key = (profile, rate)
        if key == self.applied:
            return
        try:
            self.camilla.load_profile(profile, key[1])
            self.applied = key
            self.camilla_error = None
            log.info("CamillaDSP : %s%s", profile, f" à {rate} Hz" if key[1] else "")
        except (CamillaError, OSError, yaml.YAMLError) as e:
            self.camilla_error = str(e)
            log.error("CamillaDSP : %s", e)

    def _activate_mpd(self):
        if self.active != "mpd":
            log.info("source : MPD")
        self.active = "mpd"
        self.pending_select = None
        self._apply("mpd", None)

    def _activate_input(self, sid, rate, pause_mpd=True):
        if self.active != sid:
            log.info("source : %s", sid)
        self.active = sid
        if pause_mpd and self.mpd and self.mpd_state == "play":
            self.mpd.pause()
            self.mpd_state = "pause"
        self._apply(sid, rate)

    # ---- API -------------------------------------------------------------
    def select(self, sid):
        if sid not in ALL_IDS:
            raise UserError(f"source inconnue : {sid}")
        if sid == "mpd":
            with self.lock:
                self._activate_mpd()
            return
        if not self.rp or not self.rp.connected:
            raise UserError("module non connecté")
        try:
            reply = self.rp.command(f"select {sid}")
        except LinkError as e:
            raise UserError(str(e)) from None
        if reply.get("event") == "error":
            raise fw_error(reply)
        with self.lock:
            st = self.rp_status or {}
            if st.get("source") == sid:                 # déjà la source du module
                self._activate_input(sid, st.get("rate") or 0)
            else:
                self.pending_select = (sid, self.clock())   # le status du module confirmera

    def set_mode(self, mode):
        if mode not in ("auto", "manual"):
            raise UserError(f"mode inconnu : {mode}")
        if not self.rp or not self.rp.connected:
            raise UserError("module non connecté")
        try:
            reply = self.rp.command(f"mode {mode}")
        except LinkError as e:
            raise UserError(str(e)) from None
        if reply.get("event") == "error":
            raise fw_error(reply)

    def want_levels(self):
        self.levels_asked = self.clock()
        if not self.levels_on and self.rp and self.rp.connected:
            try:
                self.rp.command("levels on")
                self.levels_on = True
            except LinkError as e:
                log.warning("vumètre : %s", e)
        return {"peak_db": self.levels}

    def housekeeping(self):
        """À appeler chaque seconde."""
        if self.levels_on and self.clock() - self.levels_asked > LEVELS_IDLE_S and self.rp:
            try:
                self.rp.command("levels off")
            except LinkError:
                pass
            self.levels_on = False
            self.levels = None
        with self.lock:
            if self.pending_select and self.clock() - self.pending_select[1] > SELECT_WAIT_S:
                self.pending_select = None              # jamais confirmé : oublié
            has_mpd = self.mpd is not None or "mpd" in self.cfg["sources"]
            if self.active is None and has_mpd and self.clock() - self.started > STARTUP_WAIT_S:
                self._activate_mpd()                    # pas de module : MPD par défaut

    def snapshot(self):
        with self.lock:
            st = self.rp_status or {}
            present = set(st.get("present") or [])
            wired = set((self.rp_info or {}).get("inputs") or INPUT_IDS)
            sources = []
            for sid, conf in self.cfg["sources"].items():   # dans l'ordre du fichier de configuration
                conf = conf or {}
                if sid != "mpd" and sid not in wired:
                    continue                           # entrée non câblée sur ce module
                sources.append({
                    "id": sid,
                    "label": conf.get("label") or sid,
                    "available": True if sid == "mpd" else (sid in present or st.get("mode") == "manual"),
                    "on": sid in present,
                })
            return {
                "active": self.active,
                "mode": st.get("mode"),
                "sources": sources,
                "format": {k: st.get(k) for k in ("rate", "source_rate", "pcm", "quiet", "live")} if st else None,
                "module": {
                    "connected": bool(self.rp and self.rp.connected),
                    "source": st.get("source"),
                    "firmware": (self.rp_info or {}).get("firmware"),
                },
                "mpd": self.mpd_state,
                "camilladsp": {
                    "profile": self.applied[0] if self.applied else None,
                    "capture_rate": self.applied[1] if self.applied else None,
                    "error": self.camilla_error,
                },
            }


# --------------------------------------------------------------------------
# API HTTP locale
# --------------------------------------------------------------------------
class ApiHandler(BaseHTTPRequestHandler):
    controller = None

    def do_GET(self):
        self._handle()

    def do_POST(self):
        self._handle()

    def _handle(self):
        url = urlparse(self.path)
        args = {k: v[-1] for k, v in parse_qs(url.query).items()}
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            length = 0
        if 0 < length <= 4096:
            try:
                body = json.loads(self.rfile.read(length) or b"{}")
                if isinstance(body, dict):
                    args.update({k: str(v) for k, v in body.items()})
            except ValueError:
                return self._send(400, {"ok": False, "error": "JSON invalide"})
        ctl = self.controller
        try:
            if url.path == "/api/status":
                return self._send(200, {"ok": True, **ctl.snapshot()})
            if url.path == "/api/select":
                ctl.select(args.get("source", ""))
                return self._send(200, {"ok": True, **ctl.snapshot()})
            if url.path == "/api/mode":
                ctl.set_mode(args.get("mode", ""))
                return self._send(200, {"ok": True})
            if url.path == "/api/levels":
                return self._send(200, {"ok": True, **ctl.want_levels()})
        except UserError as e:
            return self._send(400, {"ok": False, "error": str(e)})
        return self._send(404, {"ok": False, "error": "inconnu"})

    def _send(self, code, body):
        data = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):
        log.debug("http : " + fmt, *args)


def make_server(controller, host, port):
    handler = type("Handler", (ApiHandler,), {"controller": controller})
    return ThreadingHTTPServer((host, port), handler)


# --------------------------------------------------------------------------
def start(cfg, stop):
    """Crée et lance tous les éléments du service ; renvoie (controller, serveur HTTP)."""
    camilla = Camilla(cfg["camilladsp"]["url"], cfg["camilladsp"]["active_config"])
    controller = Controller(cfg, camilla)
    threads = []
    if cfg.get("mpd"):
        m = cfg["mpd"]
        controller.mpd = MpdLink(m.get("host", "localhost"), int(m.get("port", 6600)), m.get("password"),
                                 controller.on_mpd_state)
        threads.append(threading.Thread(target=controller.mpd.run, args=(stop,), daemon=True, name="mpd"))
    controller.rp = RpLink(cfg["serial"], controller.on_rp_event, on_disconnect=controller.on_rp_disconnect)
    threads.append(threading.Thread(target=controller.rp.run, args=(stop,), daemon=True, name="module"))
    server = make_server(controller, cfg["http"]["host"], int(cfg["http"]["port"]))
    threads.append(threading.Thread(target=server.serve_forever, daemon=True, name="http"))

    def tick():
        while not stop.wait(1):
            controller.housekeeping()
    threads.append(threading.Thread(target=tick, daemon=True, name="tick"))
    for t in threads:
        t.start()
    return controller, server


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--config", default="/etc/jbi/jbi.yml")
    parser.add_argument("-v", "--verbose", action="store_true", help="messages de debug (y compris ceux du module)")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO,
                        format="%(levelname)s %(message)s")
    if serial is None:
        raise SystemExit("module python3-serial manquant")
    if websocket is None:
        raise SystemExit("module python3-websocket manquant")
    cfg = load_config(args.config)
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    _, server = start(cfg, stop)
    log.info("API sur http://%s:%s/api/status", cfg["http"]["host"], cfg["http"]["port"])
    try:
        stop.wait()
    except KeyboardInterrupt:
        stop.set()
    server.shutdown()


if __name__ == "__main__":
    main()
