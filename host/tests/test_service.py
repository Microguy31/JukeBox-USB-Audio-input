# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests du service de la X96 (sans matériel) : python3 -m unittest discover -s host/tests -v"""
import json
import logging
import os
import pty
import socketserver
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import jbi_service as svc  # noqa: E402

import yaml  # noqa: E402

logging.disable(logging.CRITICAL)        # les tests provoquent des erreurs exprès


# --------------------------------------------------------------------------
# Faux composants
# --------------------------------------------------------------------------
class FakeCamilla:
    def __init__(self):
        self.loads = []
        self.fail = False

    def load_profile(self, profile, rate=None):
        if self.fail:
            raise svc.CamillaError("CamillaDSP injoignable")
        self.loads.append((profile, rate))


class FakeMpd:
    def __init__(self):
        self.pauses = 0

    def pause(self):
        self.pauses += 1


class FakeRp:
    connected = True

    def __init__(self):
        self.sent = []
        self.replies = {}

    def command(self, text, timeout=1.5):
        self.sent.append(text)
        return self.replies.get(text, {"event": "ok", "cmd": text.split()[0]})


class Clock:
    def __init__(self):
        self.t = 100.0

    def __call__(self):
        return self.t


CFG = {
    "sources": {
        "mpd": {"label": "MPD", "profile": "/p/mpd.yml"},
        "spdif1": {"label": "CD", "profile": "/p/cd.yml"},
        "spdif2": {"label": "TV"},
        "analog1": {"label": "Platine"},
    },
    "default_profile": "/p/entree.yml",
}


def status(source, rate=44100, present=(), mode="auto", **kw):
    st = {"event": "status", "mode": mode, "source": source, "rate": rate, "source_rate": rate,
          "pcm": True, "quiet": False, "present": list(present), "host": {"recording": True, "rate": rate}}
    st.update(kw)
    return st


def make(cfg=CFG, with_mpd=True):
    clock = Clock()
    cam = FakeCamilla()
    ctl = svc.Controller(cfg, cam, FakeMpd() if with_mpd else None, FakeRp(), clock=clock)
    return ctl, cam, clock


# --------------------------------------------------------------------------
class ControllerTests(unittest.TestCase):
    def test_demarrage_sur_le_module(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("stop")
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.assertEqual(ctl.active, "analog1")
        self.assertEqual(cam.loads, [("/p/entree.yml", 44100)])        # profil par défaut des entrées

    def test_demarrage_mpd_en_lecture(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.assertEqual(ctl.active, "mpd")
        self.assertEqual(cam.loads, [("/p/mpd.yml", None)])
        self.assertEqual(ctl.mpd.pauses, 0)

    def test_lecture_mpd_reprend_la_main(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "analog1"]))
        ctl.on_mpd_state("play")
        self.assertEqual(ctl.active, "mpd")
        self.assertEqual(cam.loads[-1], ("/p/mpd.yml", None))
        ctl.on_mpd_state("play")                                           # pas de doublon
        self.assertEqual(len(cam.loads), 2)

    def test_spdif_allume_prend_la_main_et_met_mpd_en_pause(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        ctl.on_rp_status(status("spdif2", 48000, ["spdif2", "analog1"]))
        self.assertEqual(ctl.active, "spdif2")
        self.assertEqual(ctl.mpd.pauses, 1)
        self.assertEqual(cam.loads[-1], ("/p/entree.yml", 48000))

    def test_repli_du_module_ne_vole_pas_mpd(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "analog1"]))
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))          # S/PDIF 1 éteint : repli
        self.assertEqual(ctl.active, "mpd")
        self.assertEqual(ctl.mpd.pauses, 0)

    def test_choix_aux_boutons_prend_la_main(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "analog1"]))
        ctl.on_rp_status(status("analog1", 44100, ["spdif1", "analog1"]))  # S/PDIF 1 toujours là
        self.assertEqual(ctl.active, "analog1")
        self.assertEqual(ctl.mpd.pauses, 1)

    def test_entree_suivie_et_changement_de_frequence(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("spdif2", 48000, ["spdif2"]))
        ctl.on_rp_status(status("spdif2", 44100, ["spdif2"]))
        ctl.on_rp_status(status("spdif2", 0, ["spdif2"]))                 # plus de signal : on garde
        ctl.on_rp_status(status("spdif2", 44100, ["spdif2"]))             # même réglage : pas de rechargement
        self.assertEqual(cam.loads, [("/p/entree.yml", 48000), ("/p/entree.yml", 44100)])
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "spdif2"]))
        self.assertEqual(cam.loads[-1], ("/p/cd.yml", 44100))             # profil propre à spdif1

    def test_choix_web_d_une_entree(self):
        ctl, cam, clock = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("analog1", 44100, ["spdif1", "analog1"]))
        ctl.select("spdif1")
        self.assertEqual(ctl.rp.sent, ["select spdif1"])
        self.assertEqual(ctl.active, "mpd")                                # en attente du module
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "analog1"]))
        self.assertEqual(ctl.active, "spdif1")
        self.assertEqual(ctl.mpd.pauses, 1)

    def test_choix_web_de_la_source_deja_choisie_sur_le_module(self):
        ctl, cam, _ = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        ctl.select("analog1")
        self.assertEqual(ctl.active, "analog1")
        self.assertEqual(cam.loads[-1], ("/p/entree.yml", 44100))

    def test_choix_web_refuse(self):
        ctl, _, _ = make()
        ctl.rp.replies["select spdif2"] = {"event": "error", "msg": "input off (auto mode)", "detail": "spdif2"}
        with self.assertRaisesRegex(svc.UserError, "pas de signal"):
            ctl.select("spdif2")
        with self.assertRaises(svc.UserError):
            ctl.select("hdmi")
        ctl.rp.connected = False
        with self.assertRaises(svc.UserError):
            ctl.select("spdif1")

    def test_choix_web_jamais_confirme_oublie(self):
        ctl, _, clock = make()
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("analog1", 44100, ["spdif1", "analog1"]))
        ctl.select("spdif1")                                               # le module ne suit pas...
        clock.t += 5
        ctl.housekeeping()
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1"]))             # ... puis simple repli, bien plus tard
        self.assertEqual(ctl.active, "mpd")
        self.assertEqual(ctl.mpd.pauses, 0)

    def test_bouton_sans_changement_de_source(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("spdif1", 48000, ["spdif1"], presses=0))
        ctl.on_mpd_state("play")
        ctl.on_rp_status(status("spdif1", 48000, ["spdif1"], presses=0))   # rien de neuf
        self.assertEqual(ctl.active, "mpd")
        ctl.on_rp_status(status("spdif1", 48000, ["spdif1"], presses=1))   # seule source : rien ne change, mais...
        self.assertEqual(ctl.active, "spdif1")                             # ... on revient au module
        self.assertEqual(ctl.mpd.pauses, 1)
        self.assertEqual(cam.loads[-1], ("/p/cd.yml", 48000))

    def test_entree_sans_signal(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        ctl.on_mpd_state("play")
        ctl.select("spdif1")                                               # manuel, S/PDIF 1 sans signal
        ctl.on_rp_status(status("spdif1", 0, ["analog1"], mode="manual"))
        self.assertEqual(ctl.active, "spdif1")
        self.assertEqual(cam.loads[-1], ("/p/cd.yml", None))               # profil tel quel en attendant
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1", "analog1"], mode="manual"))
        self.assertEqual(cam.loads[-1], ("/p/cd.yml", 44100))
        n = len(cam.loads)
        ctl.on_rp_status(status("spdif1", 0, ["analog1"], mode="manual"))  # signal perdu : on garde
        self.assertEqual(len(cam.loads), n)

    def test_module_rebranche_recharge(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        ctl.on_rp_disconnect()
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.assertEqual(cam.loads, [("/p/entree.yml", 44100)] * 2)       # CamillaDSP relancé
        ctl.on_mpd_state("play")
        ctl.on_rp_disconnect()                                             # sur MPD : rien à recharger
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.assertEqual(cam.loads[-1], ("/p/mpd.yml", None))
        self.assertEqual(len(cam.loads), 3)

    def test_choix_web_mpd(self):
        ctl, cam, _ = make()
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        ctl.select("mpd")
        self.assertEqual(ctl.active, "mpd")
        self.assertEqual(cam.loads[-1], ("/p/mpd.yml", None))

    def test_mode(self):
        ctl, _, _ = make()
        ctl.set_mode("manual")
        self.assertEqual(ctl.rp.sent[-1], "mode manual")
        with self.assertRaises(svc.UserError):
            ctl.set_mode("turbo")

    def test_sans_module_mpd_par_defaut(self):
        ctl, cam, clock = make()
        ctl.housekeeping()
        self.assertIsNone(ctl.active)
        clock.t += 6
        ctl.housekeeping()
        self.assertEqual(ctl.active, "mpd")

    def test_sans_mpd_le_module_decide(self):
        cfg = {"sources": {"spdif1": {"label": "CD"}}, "default_profile": "/p/entree.yml"}
        ctl, cam, clock = make(cfg, with_mpd=False)
        clock.t += 10
        ctl.housekeeping()
        self.assertIsNone(ctl.active)
        ctl.on_rp_status(status("spdif1", 44100, ["spdif1"]))
        self.assertEqual(ctl.active, "spdif1")

    def test_erreur_camilladsp_signalee(self):
        ctl, cam, _ = make()
        cam.fail = True
        ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.assertIn("injoignable", ctl.snapshot()["camilladsp"]["error"])
        cam.fail = False
        ctl.on_rp_status(status("analog1", 48000, ["analog1"]))
        self.assertIsNone(ctl.snapshot()["camilladsp"]["error"])

    def test_vumetre(self):
        ctl, _, clock = make()
        ctl.want_levels()
        ctl.want_levels()
        self.assertEqual(ctl.rp.sent, ["levels on"])
        ctl.on_rp_event({"event": "levels", "peak_db": [-6.0, -120.0]})
        self.assertEqual(ctl.want_levels(), {"peak_db": [-6.0, -120.0]})
        clock.t += 11
        ctl.housekeeping()
        self.assertEqual(ctl.rp.sent, ["levels on", "levels off"])

    def test_ordre_du_fichier(self):
        cfg = {"sources": {"analog1": {"label": "Platine"}, "mpd": {"label": "MPD"}, "spdif1": None}}
        ctl, _, _ = make(cfg)
        self.assertEqual([x["id"] for x in ctl.snapshot()["sources"]], ["analog1", "mpd", "spdif1"])
        self.assertEqual(ctl.snapshot()["sources"][2]["label"], "spdif1")

    def test_etat_pour_la_page(self):
        ctl, _, _ = make()
        ctl.on_rp_event({"event": "info", "firmware": "0.5.0", "inputs": ["spdif1", "spdif2", "analog1"]})
        ctl.on_rp_status(status("analog1", 44100, ["spdif1", "analog1"]))
        snap = ctl.snapshot()
        self.assertEqual([s["id"] for s in snap["sources"]], ["mpd", "spdif1", "spdif2", "analog1"])
        avail = {s["id"]: s["available"] for s in snap["sources"]}
        self.assertEqual(avail, {"mpd": True, "spdif1": True, "spdif2": False, "analog1": True})
        self.assertEqual(snap["module"]["firmware"], "0.5.0")
        self.assertEqual(snap["format"]["rate"], 44100)
        json.dumps(snap)


# --------------------------------------------------------------------------
class ConfigTests(unittest.TestCase):
    def test_chargement(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "jbi.yml")
            with open(path, "w") as f:
                f.write("mpd: null\nhttp: {port: 9000}\ndefault_profile: profils/entree.yml\n"
                        "sources:\n  spdif1: {label: CD, profile: /abs/cd.yml}\n  analog1: {label: Platine}\n")
            cfg = svc.load_config(path)
            self.assertIsNone(cfg["mpd"])
            self.assertEqual(cfg["http"], {"host": "127.0.0.1", "port": 9000})
            self.assertEqual(cfg["default_profile"], os.path.join(d, "profils/entree.yml"))
            self.assertEqual(cfg["sources"]["spdif1"]["profile"], "/abs/cd.yml")
            self.assertIsNone(cfg["sources"]["analog1"]["profile"])
            with open(path, "w") as f:
                f.write("sources:\n  hdmi: {label: TV}\n")
            with self.assertRaises(ValueError):
                svc.load_config(path)

    def test_exemple_du_depot(self):
        here = os.path.join(os.path.dirname(__file__), "..", "jbi.example.yml")
        cfg = svc.load_config(here)
        self.assertIn("mpd", cfg["sources"])
        self.assertTrue(all(sid in svc.ALL_IDS for sid in cfg["sources"]))


# --------------------------------------------------------------------------
class CamillaTests(unittest.TestCase):
    def test_profil_et_frequence(self):
        with tempfile.TemporaryDirectory() as d:
            prof = os.path.join(d, "entree.yml")
            with open(prof, "w") as f:
                f.write("devices:\n  samplerate: 48000\n  capture_samplerate: 48000\n"
                        "  capture: {type: Alsa, device: 'hw:JukeBoxInput', channels: 2, format: S24LE3}\n"
                        "filters: {}\npipeline: []\n")
            active = os.path.join(d, "state", "active.yml")
            sent = []

            class WS:
                def send(self, msg):
                    sent.append(json.loads(msg))
                    self.last = sent[-1]

                def recv(self):
                    name = self.last if isinstance(self.last, str) else next(iter(self.last))
                    return json.dumps({name: {"result": "Ok"}})

                def close(self):
                    pass

            with mock.patch.object(svc.websocket, "create_connection", return_value=WS()):
                svc.Camilla("ws://x", active).load_profile(prof, 44100)
            with open(active) as f:
                data = yaml.safe_load(f)
            self.assertEqual(data["devices"]["capture_samplerate"], 44100)
            self.assertEqual(data["devices"]["samplerate"], 48000)
            self.assertEqual(sent, [{"SetConfigFilePath": active}, "Reload"])

    def test_refus(self):
        class WS:
            def send(self, msg):
                pass

            def recv(self):
                return json.dumps({"SetConfigFilePath": {"result": "Error"}})

            def close(self):
                pass

        with tempfile.TemporaryDirectory() as d:
            prof = os.path.join(d, "p.yml")
            with open(prof, "w") as f:
                f.write("devices: {}\n")
            with mock.patch.object(svc.websocket, "create_connection", return_value=WS()):
                with self.assertRaises(svc.CamillaError):
                    svc.Camilla("ws://x", os.path.join(d, "a.yml")).load_profile(prof)


# --------------------------------------------------------------------------
class RpLinkTests(unittest.TestCase):
    """Le vrai RpLink sur un pseudo-terminal, face à un faux module."""

    def test_port_serie(self):
        master, slave = pty.openpty()
        os.set_blocking(master, False)
        events = []
        link = svc.RpLink(os.ttyname(slave), events.append)
        stop = threading.Event()
        t = threading.Thread(target=link.run, args=(stop,), daemon=True)
        t.start()

        def module():                       # faux module : répond aux commandes
            buf = b""
            while not stop.is_set():
                try:
                    buf += os.read(master, 256)
                except BlockingIOError:
                    time.sleep(0.01)
                    continue
                except OSError:
                    return
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    cmd = line.decode().strip()
                    if cmd == "status":
                        os.write(master, b'{"event":"status","source":"spdif1","rate":44100,"present":["spdif1"]}\n')
                    elif cmd == "silence":
                        pass
                    elif cmd.startswith("select 9"):
                        os.write(master, b'{"event":"error","msg":"bad argument","detail":"select"}\n')
                    else:
                        os.write(master, b'{"event":"log","msg":"commande"}\n')
                        os.write(master, json.dumps({"event": "ok", "cmd": cmd.split()[0]}).encode() + b"\n")

        threading.Thread(target=module, daemon=True).start()
        for _ in range(100):
            if link.connected:
                break
            time.sleep(0.02)
        self.assertTrue(link.connected)
        os.write(master, b"bruit qui n'est pas du JSON\n{\"event\":\"status\",\"source\":\"analog1\"}\n")
        os.write(master, b'{"event":"status","sou')                       # ligne coupée par le délai de lecture
        time.sleep(0.7)
        os.write(master, b'rce":"analog4"}\n')
        self.assertEqual(link.command("select spdif1"), {"event": "ok", "cmd": "select"})
        self.assertEqual(link.command("select 9")["event"], "error")
        self.assertEqual(link.command("status")["source"], "spdif1")
        with self.assertRaises(svc.LinkError):
            link.command("silence", timeout=0.3)
        kinds = [e["event"] for e in events]
        self.assertIn({"event": "status", "source": "analog4"}, events)
        self.assertIn("status", kinds)
        self.assertIn("log", kinds)
        self.assertNotIn("ok", kinds)
        stop.set()
        os.close(master)
        t.join(timeout=3)


# --------------------------------------------------------------------------
class FakeMpdServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self):
        super().__init__(("127.0.0.1", 0), FakeMpdHandler)
        self.state = "stop"
        self.commands = []
        self.changed = threading.Event()


class FakeMpdHandler(socketserver.StreamRequestHandler):
    def handle(self):
        srv = self.server
        self.wfile.write(b"OK MPD 0.23.5\n")
        for raw in self.rfile:
            cmd = raw.decode().strip()
            srv.commands.append(cmd)
            if cmd == "status":
                self.wfile.write(f"volume: 80\nstate: {srv.state}\nOK\n".encode())
            elif cmd == "idle player":
                srv.changed.wait()
                srv.changed.clear()
                self.wfile.write(b"changed: player\nOK\n")
            elif cmd == "pause 1":
                srv.state = "pause"
                self.wfile.write(b"OK\n")
            else:
                self.wfile.write(b"ACK [5@0] {} unknown command\n")


class MpdTests(unittest.TestCase):
    def test_suivi_et_pause(self):
        srv = FakeMpdServer()
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        states = []
        link = svc.MpdLink("127.0.0.1", srv.server_address[1], None, states.append)
        stop = threading.Event()
        threading.Thread(target=link.run, args=(stop,), daemon=True).start()
        for _ in range(100):
            if states:
                break
            time.sleep(0.02)
        self.assertEqual(states, ["stop"])
        srv.state = "play"
        srv.changed.set()
        for _ in range(100):
            if len(states) > 1:
                break
            time.sleep(0.02)
        self.assertEqual(states, ["stop", "play"])
        link.pause()
        self.assertIn("pause 1", srv.commands)
        stop.set()
        srv.changed.set()
        srv.shutdown()
        srv.server_close()


# --------------------------------------------------------------------------
class ApiTests(unittest.TestCase):
    def setUp(self):
        self.ctl, self.cam, _ = make()
        self.ctl.on_rp_status(status("analog1", 44100, ["analog1"]))
        self.srv = svc.make_server(self.ctl, "127.0.0.1", 0)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.base = f"http://127.0.0.1:{self.srv.server_address[1]}"

    def tearDown(self):
        self.srv.shutdown()
        self.srv.server_close()

    def get(self, path, data=None):
        req = urllib.request.Request(self.base + path, data=data,
                                     headers={"Content-Type": "application/json"} if data else {})
        try:
            with urllib.request.urlopen(req, timeout=3) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, json.loads(e.read())

    def test_api(self):
        code, body = self.get("/api/status")
        self.assertEqual((code, body["ok"], body["active"]), (200, True, "analog1"))
        code, body = self.get("/api/select?source=mpd")
        self.assertEqual((code, body["ok"], body["active"]), (200, True, "mpd"))
        code, body = self.get("/api/select", json.dumps({"source": "spdif1"}).encode())
        self.assertEqual((code, body["ok"]), (200, True))
        self.assertEqual(self.ctl.rp.sent[-1], "select spdif1")
        code, body = self.get("/api/select?source=hdmi")
        self.assertEqual((code, body["ok"]), (400, False))
        code, body = self.get("/api/mode?mode=manual")
        self.assertEqual((code, body["ok"]), (200, True))
        code, body = self.get("/api/levels")
        self.assertEqual(code, 200)
        code, body = self.get("/api/nimportequoi")
        self.assertEqual(code, 404)


# --------------------------------------------------------------------------
class IntegrationTests(unittest.TestCase):
    """Le service complet (start) face à un faux module, un faux MPD et un faux CamillaDSP."""

    def wait(self, cond, what, timeout=5):
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return
            time.sleep(0.02)
        self.fail(f"délai dépassé : {what}")

    def test_scenario(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        d = tmp.name
        with open(os.path.join(d, "mpd.yml"), "w") as f:
            f.write("devices:\n  samplerate: 48000\n  capture: {type: Alsa, device: 'hw:Loopback,1'}\n")
        with open(os.path.join(d, "entree.yml"), "w") as f:
            f.write("devices:\n  samplerate: 48000\n  capture_samplerate: 44100\n"
                    "  capture: {type: Alsa, device: 'hw:JukeBoxInput', channels: 2, format: S24_3_LE}\n")
        mpd = FakeMpdServer()
        threading.Thread(target=mpd.serve_forever, daemon=True).start()
        master, slave = pty.openpty()
        os.set_blocking(master, False)
        cfg_path = os.path.join(d, "jbi.yml")
        with open(cfg_path, "w") as f:
            yaml.safe_dump({
                "serial": os.ttyname(slave),
                "http": {"host": "127.0.0.1", "port": 0},
                "camilladsp": {"url": "ws://camilla", "active_config": os.path.join(d, "state", "active.yml")},
                "mpd": {"host": "127.0.0.1", "port": mpd.server_address[1]},
                "default_profile": "entree.yml",
                "sources": {"mpd": {"label": "Musique", "profile": "mpd.yml"},
                            "spdif1": {"label": "CD"}, "analog1": {"label": "Platine"}},
            }, f, sort_keys=False)
        cfg = svc.load_config(cfg_path)

        ws_sent = []

        class WS:
            def send(self, msg):
                ws_sent.append(json.loads(msg))

            def recv(self):
                last = ws_sent[-1]
                return json.dumps({last if isinstance(last, str) else next(iter(last)): {"result": "Ok"}})

            def close(self):
                pass

        def active_yml():
            with open(cfg["camilladsp"]["active_config"]) as f:
                return yaml.safe_load(f)

        stop = threading.Event()
        received = []

        def module():                                   # faux module : répond aux commandes
            buf = b""
            while not stop.is_set():
                try:
                    buf += os.read(master, 256)
                except BlockingIOError:
                    time.sleep(0.01)
                    continue
                except OSError:
                    return
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    cmd = line.decode().strip()
                    received.append(cmd)
                    os.write(master, json.dumps({"event": "ok", "cmd": cmd.split()[0]}).encode() + b"\n")
                    if cmd == "select analog1":
                        os.write(master, json.dumps(status("analog1", 44100, ["spdif1", "analog1"],
                                                           presses=0)).encode() + b"\n")

        with mock.patch.object(svc.websocket, "create_connection", return_value=WS()):
            ctl, server = svc.start(cfg, stop)
            threading.Thread(target=module, daemon=True).start()
            base = f"http://127.0.0.1:{server.server_address[1]}/api/"
            try:
                self.wait(lambda: ctl.rp.connected and ctl.mpd_state == "stop", "module et MPD vus")
                os.write(master, b'{"event":"info","firmware":"0.5.0","inputs":["spdif1","analog1"]}\n')
                os.write(master, json.dumps(status("analog1", 44100, ["analog1"], presses=0)).encode() + b"\n")
                self.wait(lambda: ctl.applied == (os.path.join(d, "entree.yml"), 44100), "profil de l'ADC")
                self.assertEqual(ws_sent[:2], [{"SetConfigFilePath": cfg["camilladsp"]["active_config"]}, "Reload"])
                self.assertEqual(active_yml()["devices"]["capture"]["device"], "hw:JukeBoxInput")

                with urllib.request.urlopen(base + "status", timeout=3) as r:
                    st = json.loads(r.read())
                self.assertEqual((st["ok"], st["active"]), (True, "analog1"))
                self.assertEqual([x["id"] for x in st["sources"]], ["mpd", "spdif1", "analog1"])

                mpd.state = "play"                      # lecture lancée dans MPD
                mpd.changed.set()
                self.wait(lambda: ctl.active == "mpd" and ctl.applied == (os.path.join(d, "mpd.yml"), None),
                          "retour sur MPD")
                self.assertEqual(active_yml()["devices"]["capture"]["device"], "hw:Loopback,1")

                os.write(master, json.dumps(status("spdif1", 48000, ["spdif1", "analog1"], presses=0)).encode()
                         + b"\n")                      # le lecteur CD s'allume
                self.wait(lambda: ctl.active == "spdif1" and ctl.applied
                          and ctl.applied[1] == 48000, "le CD prend la main")
                self.wait(lambda: "pause 1" in mpd.commands, "MPD en pause")
                self.assertEqual(active_yml()["devices"]["capture_samplerate"], 48000)

                req = urllib.request.Request(base + "select", data=b'{"source":"analog1"}',
                                             headers={"Content-Type": "application/json"})
                with urllib.request.urlopen(req, timeout=3) as r:
                    self.assertTrue(json.loads(r.read())["ok"])
                self.assertIn("select analog1", received)
                self.wait(lambda: ctl.active == "analog1" and ctl.applied
                          and ctl.applied[1] == 44100, "choix de la page")
            finally:
                stop.set()
                server.shutdown()
                server.server_close()
                mpd.changed.set()
                mpd.shutdown()
                mpd.server_close()
                os.close(master)


if __name__ == "__main__":
    unittest.main()
