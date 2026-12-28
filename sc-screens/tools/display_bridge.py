#!/usr/bin/env python3
"""Feeds Star Citizen's local telemetry to a small Wi-Fi screen (SC Telemetry app in
t-display-progs). Stdlib only. Read-only: it never triggers anything in the game.

    python3 tools/display_bridge.py --set-passphrase   save the game's telemetry passphrase
    python3 tools/display_bridge.py                    run it (port 8771)
    python3 tools/display_bridge.py --demo             made-up flight, to test a screen
    python3 tools/display_bridge.py --check            connect once, say what happened

The game (5.0+) wants the passphrase from Options > Comms. The bridge reads it from the game's
own profile. --set-passphrase saves one in ~/.config/sc-display/passphrase (readable by you
only) for when that fails. It is never sent to the screen.
The cargo load timer comes from CSR (sc_stats.py, port 7878) on this PC: a 20-minute guess from
the purchase or sale until tools/csr_overlay.py reads the real time off an ASOP terminal.
GET /sc answers private LAN addresses only, with no wallet balance and no player name.
"""
import argparse
import getpass
import ipaddress
import json
import math
import os
import re
import sys
import threading
import time
import unicodedata
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import sc_telemetry as tlm  # noqa: E402

PORT = 8771
CONF = os.path.expanduser("~/.config/sc-display/passphrase")
CACHE = os.path.expanduser("~/.cache/sc-display")
EXE = os.path.expanduser("~/Games/star-citizen/drive_c/Program Files/Roberts Space Industries/"
                         "StarCitizen/LIVE/Bin64/StarCitizen.exe")
DECODE_S = 0.1       # decode at most 10 frames a second, the rest are dropped unread
STALE_S = 5.0        # no frame this long = not live
CSR = "http://127.0.0.1:7878/api/overlay"
LOAD_POLL_S = 2.0
LOAD_KEEP_S = 15 * 60    # a finished load stays on the screen this long


def passphrase(exe=EXE):
    """The passphrase in the game's profile or user.cfg, else the saved one, else ""."""
    found = tlm.read_passphrase(os.path.dirname(os.path.dirname(exe)))
    if found:
        return found
    try:
        with open(CONF, encoding="utf-8") as fh:
            return fh.read().strip()
    except (OSError, ValueError):
        return ""


def save_passphrase(text):
    os.makedirs(os.path.dirname(CONF), mode=0o700, exist_ok=True)
    fd = os.open(CONF, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        os.fchmod(fh.fileno(), 0o600)
        fh.write(text.strip() + "\n")


# --- frame -> the few values a small screen shows -----------------------------------

def plain(s, limit):
    """Screen fonts are ASCII: drop <EM> tags, flatten accents, shorten."""
    s = re.sub(r"<[^>]*>", "", str(s or ""))
    s = s.translate({0x2018: "'", 0x2019: "'", 0x201C: '"', 0x201D: '"', 0x2013: "-", 0x2014: "-"})
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    return re.sub(r"\s+", " ", s).strip()[:limit]


def num(v, digits=0):
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        return None
    if not math.isfinite(v) or abs(v) >= tlm.FLOAT_SENTINEL:
        return None
    return round(v, digits) if digits else int(round(v))


def ratio(v):
    """0..1 -> percent."""
    v = num(v, 4)
    return None if v is None else max(0, min(100, int(round(v * 100))))


def gauge(g):
    g = g or {}
    cur, top = num(g.get("current", 0.0), 4), num(g.get("max"), 4)
    return ratio(cur / top) if cur is not None and top else None


def ship_name(cls):
    parts = str(cls or "").split("_")
    if len(parts) > 1 and re.fullmatch(r"[A-Z]{3,4}", parts[0]):
        parts = parts[1:]
    return plain(" ".join(parts), 24)


# Warning lights: 0 off, 1 normal, 2 minor, 3 minor flashing, 4 major, 5 major flashing.
LAMP = {"NOMINAL": 1, "MINOR_ON": 2, "MINOR_FLASHING": 3, "MAJOR_ON": 4, "MAJOR_FLASHING": 5}
LAMPS = ("pwr", "wpn", "thr", "shld", "cool", "qdrv", "radr", "prox", "hit", "misl")
POWER = (("pp", "powerplants"), ("eng", "engines"), ("wpn", "weapons"), ("cool", "coolers"),
         ("life", "life_support"), ("grav", "gravity_generators"), ("sens", "sensors"),
         ("shg", "shield_generators"), ("she", "shield_emitters"))
DEPLOY = {"DEPLOYED": "DOWN", "RETRACTED": "UP", "DEPLOYING": "MOVING", "RETRACTING": "MOVING"}
MAX_WEAPONS = 8


def part_name(cls):
    """KLWE_LaserRepeater_S3_98 -> Laser Repeater S3"""
    parts = [p for p in str(cls or "").split("_") if p]
    if len(parts) > 1 and re.fullmatch(r"[A-Z]{3,4}", parts[0]):
        parts = parts[1:]
    while len(parts) > 1 and (parts[-1].isdigit() or parts[-1] == "S"):
        parts.pop()
    return plain(re.sub(r"(?<=[a-z])(?=[A-Z])", " ", " ".join(parts)), 24)


def weapons(w):
    """The weapons block: preset, guns (powered, ready), countermeasures."""
    guns = [{"n": part_name(g.get("name")), "on": bool(g.get("is_powered")),
             "r": bool(g.get("ready_to_fire"))} for g in (w.get("weapons") or [])[:MAX_WEAPONS]]
    cm = {}
    for c in w.get("countermeasures") or []:
        k = {"DECOY": "d", "NOISE": "n"}.get(c.get("type"))
        if k:
            cm[k] = cm.get(k, 0) + int(c.get("amount", 0) or 0)
    return {"p": plain(w.get("preset_name"), 24), "lock": bool((w.get("settings") or {}).get("gimbals_locked")),
            "w": guns, "cm": cm}


def compact(frame, now=None):
    """proto3 leaves zeros out of the message, so a missing number inside a block that is
    there means 0."""
    now = time.time() if now is None else now
    out = {}
    actor = frame.get("actor") or {}
    st, vit, env = (actor.get(k) or {} for k in ("state", "vitals", "environment"))
    out["seat"] = st.get("locomotion") == "SEATED"
    loc = st.get("location") or {}
    names = [plain(n.get("display_name"), 40) for n in loc.get("hierarchy") or []]
    names = [n for n in names if n]
    out["loc"] = names[-1] if names else ""
    out["sys"] = names[0] if len(names) > 1 else ""
    out["jur"] = plain((loc.get("jurisdiction") or {}).get("display_name"), 30)
    out["safe"] = bool(loc.get("armistice_zone"))
    out["crime"] = st.get("crime_stat", 0)
    out["role"] = st.get("crew_role", "") if st.get("locomotion") == "SEATED" else ""
    if vit:
        out["me"] = {"hp": gauge(vit.get("health")), "o2": gauge(vit.get("oxygen")),
                     "food": gauge(vit.get("hunger")), "water": gauge(vit.get("thirst")),
                     "hr": num(vit.get("heart_rate")), "temp": num(env.get("external_temperature", 0.0)),
                     "bt": num((vit.get("body_temperature") or {}).get("current"), 1),
                     "grav": num(vit.get("gravity", 0.0), 2), "pres": num(vit.get("pressure", 0.0), 2),
                     "rad": num(env.get("ambient_radiation_rate", 0.0), 2),
                     "air": bool(env.get("breathable_atmosphere")),
                     "tox": num(vit.get("intoxication_level", 0))}
    d = ((st.get("tracked_contract") or {}).get("details")) or {}
    if d.get("title"):
        end = d.get("ends_at_unix_ms") or 0
        out["job"] = {"t": plain(d["title"], 80), "by": plain(d.get("giver_name"), 30),
                      "o": plain((d.get("current_objective") or {}).get("text"), 150),
                      "n": d.get("objectives_completed", 0), "of": d.get("objectives_total", 0),
                      "left": max(0, int(end / 1000 - now)) if end > 0 else None}
    v = (frame.get("vehicle") or {}).get("state") or {}
    if v.get("class_name") or v.get("name"):
        fl = v.get("flight") or {}
        ins, fst = fl.get("instruments") or {}, fl.get("state") or {}
        mm = v.get("master_mode") or {}
        sh = v.get("shields")
        # The game leaves fuel out while the engines are off: that is unknown, not empty.
        no_fuel = 0.0 if (v.get("power") or {}).get("engines") else None
        out["ship"] = {
            "n": ship_name(v.get("class_name") or v.get("name")),
            "spd": num(ins.get("speed", 0.0)), "hyd": ratio(ins.get("hydrogen_fuel", no_fuel)),
            "qf": ratio(ins.get("quantum_fuel", no_fuel)),
            "bst": ratio((ins.get("boost") or {}).get("reserves")),
            "g": num((ins.get("g_meter") or {}).get("current", 0.0), 1),
            "shd": ratio(sh.get("level", 0.0)) if sh is not None else None,
            "hull": ratio(v.get("health")),
            "mode": {"NAVIGATION": "NAV", "SCM": "SCM", "STEALTH": "STL"}.get(mm.get("mode"), ""),
            "gear": DEPLOY.get(fst.get("gear"), ""),
            "land": bool(fst.get("is_landed")),
            # the 3.5" screen's extra readouts
            "alt": num(ins.get("altitude")), "ralt": num(ins.get("radar_altitude")),
            "vs": num(ins.get("vertical_speed_indicator", 0.0), 1), "hdg": num(ins.get("heading", 0.0)),
            "atm": num(ins.get("atmospheric_density", 0.0), 2),
            "gmax": num((ins.get("g_meter") or {}).get("max"), 1),
            "face": [ratio(f) for f in (sh or {}).get("faces") or []],
            "vtol": DEPLOY.get(fst.get("vtol"), ""),
            "lights": bool(v.get("lights_enabled")),
            "spool": bool(mm.get("spooled"))}
        doors = v.get("doors")
        if doors:
            out["ship"]["door"] = {"open": doors.get("open_state") == "OPENED",
                                   "lock": doors.get("lock_state") == "LOCKED"}
        ann = v.get("annunciators")
        if ann:
            out["ship"]["ann"] = {k: LAMP.get(ann.get(k), 0) for k in LAMPS}
        pw = v.get("power")
        if pw is not None:
            out["ship"]["pwr"] = {k: int(bool(pw.get(f))) for k, f in POWER}
        q = v.get("quantum_travel") or {}
        if q:
            out["qt"] = {"s": q.get("state", ""), "to": plain((q.get("destination") or {}).get("display_name"), 40),
                         "eta": num(q.get("eta_seconds")), "m": num(q.get("remaining_distance_m")),
                         "spool": ratio(q.get("spool_ratio", 0.0)), "cal": ratio(q.get("calibration_ratio", 0.0))}
    w = frame.get("weapons")
    if w and "ship" in out:
        out["wep"] = weapons(w)
    dbg = (frame.get("game") or {}).get("debug")
    if dbg:
        net, srv = dbg.get("network") or {}, dbg.get("server") or {}
        out["srv"] = {"fps": num(dbg.get("fps", 0.0)), "ping": num(net.get("ping_ms", 0.0)),
                      "loss": num(net.get("packet_loss_percent", 0.0), 1),
                      "sfps": num(srv.get("fps", 0.0)), "shard": plain(dbg.get("shard_name"), 30)}
    return out


# --- game side ----------------------------------------------------------------------

class Feed:
    """st: live, wait (connected, no frames), nogame (nothing on the port), nopass, badpass,
    noschema."""

    def __init__(self, exe=EXE, host=tlm.HOST, port=tlm.PORT, token=passphrase, cache=CACHE):
        self.exe, self.host, self.port, self.token, self.cache = exe, host, port, token, cache
        self.lock = threading.Lock()
        self.st, self.data, self.t = "nogame", {}, 0.0

    def get(self):
        with self.lock:
            st = self.st
            if st == "live" and time.monotonic() - self.t > STALE_S:
                st = "wait"
            return {"app": "sc", "st": st, **(self.data if st == "live" else {})}

    def set(self, st, data=None):
        with self.lock:
            if st != self.st:
                print(f"{time.strftime('%H:%M:%S')} {st}", flush=True)
            self.st = st
            if data is not None:
                self.data, self.t = data, time.monotonic()

    def once(self):
        """One connection, until it ends."""
        token = self.token()
        schema = tlm.load_schema(self.exe, self.cache, "LIVE")
        if schema is None:
            return self.set("noschema")
        try:
            call = tlm.GrpcStream(self.host, self.port, tlm.STREAM_PATH, timeout=2.0,
                                  read_timeout=1.0, passphrase=token)
        except OSError:
            return self.set("nogame")
        last = 0.0
        quiet = time.monotonic()
        try:
            for raw in call.messages():
                now = time.monotonic()
                if raw is None:
                    if now - quiet > 15:
                        return self.set("wait")
                    continue
                quiet = now
                if now - last >= DECODE_S:
                    last = now
                    self.set("live", compact(schema.decode(tlm.RESP_TYPE, raw)))
            self.set("wait")
        except tlm.GrpcStatusError as e:
            self.set("wait" if not e.refused else "badpass" if token else "nopass")
        except OSError:
            self.set("wait")
        finally:
            call.close()

    def run(self):
        while True:
            try:
                self.once()
            except Exception as e:
                print(f"telemetry error: {type(e).__name__}: {e}", flush=True)
                self.set("wait")
            time.sleep(3)


class Demo:
    """Alternates a cruise and a quantum jump, 20 s each."""

    def get(self):
        t = time.time()
        p = t % 40
        qt = p >= 20
        out = {"app": "sc", "st": "live", "seat": True, "loc": "Starlight Service Station", "sys": "Pyro",
               "jur": "Rough & Ready", "safe": False, "crime": 0,
               "me": {"hp": 96, "o2": 100, "food": 71, "water": 34, "hr": 82, "temp": 21},
               "job": {"t": "DEMO Senior Hauler Needed for Large Shipment", "by": "Red Wind Linehaul",
                       "o": "Deliver 0/257 SCU of Waste to Gaslight at the L2 Lagrange of Pyro V",
                       "n": 1, "of": 2, "left": 5400 - int(t % 5400)},
               "ship": {"n": "Hull C", "spd": int(480 + 60 * math.sin(t / 3)), "hyd": 87, "qf": 62, "bst": 90,
                        "g": 1.2, "shd": int(80 + 20 * math.sin(t / 5)), "hull": 100,
                        "mode": "NAV" if qt else "SCM", "gear": "UP", "land": False},
               "qt": {"s": "IDLE", "to": "", "eta": None, "m": None, "spool": 0, "cal": 0}}
        lock = 10 <= p < 14                       # a short missile lock, to show the alarm
        out["role"] = "PILOT"
        out["me"].update({"bt": 36.6, "grav": 0.0, "pres": 1.0, "rad": 0.0, "air": True, "tox": 0})
        out["ship"].update({"alt": None, "ralt": None, "vs": round(3 * math.sin(t / 4), 1), "hdg": int(t * 3) % 360,
                            "atm": 0.0, "gmax": 3.4, "vtol": "UP", "lights": True, "spool": True,
                            "face": [out["ship"]["shd"], 74, 91, 40], "door": {"open": False, "lock": True},
                            "ann": {"pwr": 1, "wpn": 1, "thr": 1, "shld": 2, "cool": 1, "qdrv": 1 if qt else 0,
                                    "radr": 1, "prox": 0, "hit": 0, "misl": 5 if lock else 1},
                            "pwr": {"pp": 1, "eng": 1, "wpn": 1, "cool": 1, "life": 1, "grav": 1, "sens": 1,
                                    "shg": 1, "she": 1}})
        out["wep"] = {"p": "Forward guns", "lock": True, "cm": {"d": 48, "n": 30},
                      "w": [{"n": "Laser Repeater S3", "on": True, "r": True},
                            {"n": "Laser Repeater S3", "on": True, "r": True},
                            {"n": "Ballistic Repeater", "on": True, "r": False}]}
        left = 534 - int(t % 560)
        out["load"] = {"left": left, "of": 1200, "real": left < 500, "out": False, "what": "Methane", "scu": 1968}
        out["srv"] = {"fps": 58, "ping": 41, "loss": 0.0, "sfps": 30, "shard": "demo"}
        if qt:
            out["qt"] = {"s": "ALIGNING" if p < 25 else "TRAVELING", "to": "Gaslight", "eta": int(40 - p),
                         "m": int((40 - p) * 1.1e9), "spool": min(100, int((p - 20) * 20)),
                         "cal": min(100, int((p - 20) * 20))}
        return out


# --- cargo load timer ---------------------------------------------------------------

def load_info(d, now):
    """CSR's overlay data -> the load timer, or None. left < 0: finished that long ago."""
    t = (d or {}).get("timer")
    if not t or now > t["end"] + LOAD_KEEP_S:
        return None
    return {"left": math.ceil(t["end"] - now), "of": max(1, int(t["end"] - t["start"])),
            "real": t.get("source") == "screen", "out": t.get("kind") == "unload",
            "what": plain(", ".join(n for n in t.get("what") or [] if n), 60),
            "scu": num(t.get("scu"))}


class Loads:
    """Adds "load" to a feed's answer. Asks CSR only while a screen is asking us."""

    def __init__(self, feed, url=CSR):
        self.feed, self.url = feed, url
        self.data, self.asked = None, 0.0
        self.wake = threading.Event()

    def get(self):
        self.asked = time.monotonic()
        self.wake.set()
        out = self.feed.get()
        load = load_info(self.data, time.time())
        return {**out, "load": load} if load else out

    def fetch(self):
        try:
            with urllib.request.urlopen(self.url, timeout=5) as r:
                self.data = json.loads(r.read())
        except (OSError, ValueError):
            pass                      # CSR is restarting: the last known end time still holds

    def run(self):
        while True:
            self.wake.wait()
            self.fetch()
            time.sleep(LOAD_POLL_S)
            if time.monotonic() - self.asked > 10:
                self.wake.clear()


# --- screen side --------------------------------------------------------------------

def lan_only(addr):
    try:
        ip = ipaddress.ip_address(addr)
    except ValueError:
        return False
    return ip.is_private or ip.is_loopback


def make_server(source, host="0.0.0.0", port=PORT):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"     # the screen keeps one connection open
        timeout = 30

        def do_GET(self):
            ok = lan_only(self.client_address[0]) and self.path.split("?")[0] == "/sc"
            body = json.dumps(source.get() if ok else {}, separators=(",", ":")).encode()
            self.send_response(200 if ok else 404)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *a):
            pass

    srv = ThreadingHTTPServer((host, port), Handler)
    srv.daemon_threads = True
    return srv


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--port", type=int, default=PORT)
    ap.add_argument("--exe", default=EXE)
    ap.add_argument("--demo", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--set-passphrase", action="store_true")
    a = ap.parse_args(argv)
    if a.set_passphrase:
        text = getpass.getpass("Telemetry passphrase from Options > Comms (not shown): ")
        if not text.strip():
            sys.exit("nothing typed, nothing saved")
        save_passphrase(text)
        print(f"saved to {CONF}")
        return
    feed = Demo() if a.demo else Feed(a.exe)
    if a.check:
        if not a.demo:
            threading.Thread(target=feed.once, daemon=True).start()
            end = time.time() + 8
            while time.time() < end and feed.get()["st"] not in ("live", "badpass", "nopass", "noschema"):
                time.sleep(0.1)
        print(json.dumps(feed.get(), indent=1))
        return
    if not a.demo:
        threading.Thread(target=feed.run, daemon=True).start()
        feed = Loads(feed)
        threading.Thread(target=feed.run, daemon=True).start()
    print(f"SC display bridge on port {a.port}" + (" (demo)" if a.demo else ""), flush=True)
    make_server(feed, port=a.port).serve_forever()


if __name__ == "__main__":
    main()
