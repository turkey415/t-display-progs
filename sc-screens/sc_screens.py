#!/usr/bin/env python3
"""SC Screens: the Windows app that feeds Star Citizen's telemetry to the desk screens.

A small window around tools/display_bridge.py: it finds the game, shows the address to type
into the screens, and says what is missing. Read-only: it never sends anything to the game
except the request for the stream.

    sc_screens.py               the window
    sc_screens.py --minimized   the same, minimized (used by "Start with Windows")
    sc_screens.py --selftest    checks the build, prints nothing, exit code 0 = good
"""
import http.client
import json
import os
import re
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sc_telemetry as tlm  # noqa: E402
from tools import display_bridge as bridge  # noqa: E402

VERSION = "1.0.1"
NAME = "SC Screens"
DATA = os.path.join(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~/.local/share"), NAME)
SETTINGS = os.path.join(DATA, "settings.json")
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
CHANNELS = ("LIVE", "PTU", "EPTU", "HOTFIX", "TECH-PREVIEW")
LAUNCH_RE = re.compile(r"Launching Star Citizen .{1,40}? from \((.+?)\)")
LOG_TAIL = 2_000_000


# --- finding the game ---------------------------------------------------------------

def launcher_dirs(log=None):
    """Channel folders the RSI Launcher started the game from, latest first."""
    log = log or os.path.join(os.environ.get("APPDATA", ""), "rsilauncher", "logs", "log.log")
    try:
        with open(log, "rb") as fh:
            fh.seek(max(0, os.path.getsize(log) - LOG_TAIL))
            text = fh.read().decode("utf-8", "replace")
    except OSError:
        return []
    out = []
    for p in reversed(LAUNCH_RE.findall(text)):
        p = p.replace("\\\\", "\\").rstrip("\\/")
        if p not in out:
            out.append(p)
    return out


def usual_dirs():
    out = []
    for drive in "CDEFGHIJKLMNOPQRSTUVWXYZ":
        for base in (r"Program Files\Roberts Space Industries", "Roberts Space Industries", "Games", ""):
            root = os.path.join(drive + ":\\", base, "StarCitizen")
            out += [os.path.join(root, c) for c in CHANNELS]
    return out


def exe_in(folder):
    """StarCitizen.exe for a folder the user picked: the channel, StarCitizen, or Bin64."""
    for sub in ((), *((c,) for c in CHANNELS), *(("StarCitizen", c) for c in CHANNELS)):
        for tail in (("Bin64",), ()):
            p = os.path.join(folder, *sub, *tail, "StarCitizen.exe")
            if os.path.isfile(p):
                return p
    return None


def last_played(exe):
    try:
        return os.path.getmtime(os.path.join(os.path.dirname(os.path.dirname(exe)), "Game.log"))
    except OSError:
        return 0.0


def find_game(picked=""):
    """The exe of the channel played last. A folder the user picked wins."""
    if picked:
        found = exe_in(picked)
        if found:
            return found
    exes = [os.path.join(d, "Bin64", "StarCitizen.exe") for d in launcher_dirs() + usual_dirs()]
    exes = [e for e in exes if os.path.isfile(e)]
    return max(exes, key=last_played) if exes else None


# --- settings -----------------------------------------------------------------------

def load_settings():
    try:
        with open(SETTINGS, encoding="utf-8") as fh:
            d = json.load(fh)
            return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def save_settings(d):
    os.makedirs(DATA, exist_ok=True)
    with open(SETTINGS, "w", encoding="utf-8") as fh:
        json.dump(d, fh)


def autostart(on=None):
    """Is it set to start with Windows? With on given, sets that first."""
    if os.name != "nt":
        return False
    import winreg
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as key:
        if on:
            cmd = f'"{sys.executable}"' if getattr(sys, "frozen", False) else \
                f'"{sys.executable}" "{os.path.abspath(__file__)}"'
            winreg.SetValueEx(key, NAME, 0, winreg.REG_SZ, cmd + " --minimized")
        elif on is False:
            try:
                winreg.DeleteValue(key, NAME)
            except FileNotFoundError:
                pass
        try:
            winreg.QueryValueEx(key, NAME)
            return True
        except FileNotFoundError:
            return False


# --- the bridge ---------------------------------------------------------------------

class GameFeed(bridge.Feed):
    """The bridge's feed, but it looks for the game again before every connection."""

    def __init__(self, picked=""):
        self.picked = picked
        super().__init__(exe="", token=self.find_token, cache=os.path.join(DATA, "cache"))

    def channel_dir(self):
        return os.path.dirname(os.path.dirname(self.exe)) if self.exe else ""

    def find_token(self):
        return tlm.read_passphrase(self.channel_dir()) or ""

    def once(self):
        self.exe = find_game(self.picked) or ""
        if not self.exe:
            return self.set("noexe")
        super().once()


class Source:
    """What the screens get: the game, or the made-up test flight."""

    def __init__(self, feed):
        self.live = bridge.Loads(feed)
        self.test = bridge.Demo()
        self.testing = False

    def get(self):
        return self.test.get() if self.testing else self.live.get()


def serve(source, host="0.0.0.0", port=bridge.PORT):
    """The bridge's web server, plus srv.screens: address -> open connections."""
    srv = bridge.make_server(source, host, port)
    srv.screens, lock, handle = {}, threading.Lock(), srv.process_request_thread

    def count(ip, n):
        with lock:
            srv.screens[ip] = srv.screens.get(ip, 0) + n
            if srv.screens[ip] <= 0:
                del srv.screens[ip]

    def tracked(request, address):
        count(address[0], 1)
        try:
            handle(request, address)
        finally:
            count(address[0], -1)

    srv.process_request_thread = tracked
    return srv


def already_running(port=bridge.PORT):
    # Windows lets a second program take a port that is in use, so ask first.
    try:
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
        c.request("GET", "/sc")
        c.getresponse().read()
        c.close()
        return True
    except (OSError, http.client.HTTPException):
        return False


def lan_ip():
    """This PC's address on the network. Connecting a UDP socket sends nothing."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try:
            s.connect(("192.0.2.1", 9))
            return s.getsockname()[0]
        except OSError:
            return ""


OPTIONS = "Options > Comms, FOIP, VR & Head Tracking"
STATUS = {
    "live": ("Connected to Star Citizen", ""),
    "wait": ("Star Citizen is running, waiting for data", "This is normal in menus and loading screens."),
    "nogame": ("Waiting for Star Citizen", f"Start the game. If it is running, turn on Game Telemetry in {OPTIONS}."),
    "noexe": ("Star Citizen not found", "Pick the folder it is installed in with the button below."),
    "nopass": ("The game wants a passphrase", f"Turn Game Telemetry off and on in {OPTIONS}, then restart the game."),
    "badpass": ("The game refused the passphrase", "Restart the game so it uses the one in its options."),
    "noschema": ("This game version has no telemetry", "It needs Star Citizen 5.0 or newer."),
    "test": ("Test flight", "The screens show made-up data, not your game."),
}


# --- the window ---------------------------------------------------------------------

class Window:
    BG, PANEL, TEXT, DIM, ACC = "#0b1118", "#141d28", "#e8eef4", "#8a99a8", "#39c2e6"
    GOOD, WARN = "#4fd08a", "#f0b445"

    def __init__(self, source, feed, srv, settings):
        import tkinter as tk
        self.tk, self.source, self.feed, self.srv, self.settings = tk, source, feed, srv, settings
        r = self.root = tk.Tk()
        r.title(f"{NAME} {VERSION}")
        r.configure(bg=self.BG, padx=20, pady=16)
        r.resizable(False, False)

        self.status = self.label(size=15, bold=True)
        self.hint = self.label(color=self.DIM, wrap=430)
        box = tk.Frame(r, bg=self.PANEL, padx=14, pady=10)
        box.pack(fill="x", pady=14)
        self.label(box, "Type this into each screen as the Star Citizen PC", self.DIM)
        self.ip = self.label(box, size=24, bold=True, color=self.ACC)
        self.screens = self.label(box, color=self.DIM)
        self.label(text="If Windows Firewall asks, allow it on private networks.", color=self.DIM)

        self.test = tk.BooleanVar(value=False)
        self.boot = tk.BooleanVar(value=autostart())
        self.check("Show a test flight on the screens", self.test, self.on_test)
        if os.name == "nt":
            self.check("Start with Windows", self.boot, self.on_boot)
        tk.Button(r, text="Pick the game folder...", command=self.on_pick, bg=self.PANEL, fg=self.TEXT,
                  activebackground=self.PANEL, activeforeground=self.ACC, relief="flat", padx=12, pady=5
                  ).pack(anchor="w", pady=(10, 4))
        self.game = self.label(color=self.DIM, wrap=430, size=8)
        self.tick()

    def label(self, parent=None, text="", color=None, size=10, bold=False, wrap=0):
        w = self.tk.Label(parent or self.root, text=text, fg=color or self.TEXT, bg=(parent or self.root)["bg"],
                          font=("Segoe UI", size, "bold" if bold else "normal"), wraplength=wrap, justify="left")
        w.pack(anchor="w")
        return w

    def check(self, text, var, command):
        self.tk.Checkbutton(self.root, text=text, variable=var, command=command, bg=self.BG, fg=self.TEXT,
                            selectcolor=self.PANEL, activebackground=self.BG, activeforeground=self.TEXT,
                            font=("Segoe UI", 10), highlightthickness=0).pack(anchor="w")

    def on_test(self):
        self.source.testing = self.test.get()

    def on_boot(self):
        try:
            self.boot.set(autostart(self.boot.get()))
        except OSError as e:
            self.boot.set(False)
            self.error(f"Windows didn't allow that: {e}")

    def on_pick(self):
        from tkinter import filedialog
        folder = filedialog.askdirectory(title="The StarCitizen folder (the one with LIVE in it)")
        if not folder:
            return
        if not exe_in(folder):
            return self.error("StarCitizen.exe isn't in that folder. Pick the one with LIVE in it.")
        self.settings["game"] = self.feed.picked = folder
        try:
            save_settings(self.settings)
        except OSError as e:
            self.error(f"Couldn't save that: {e}")

    def error(self, text):
        from tkinter import messagebox
        messagebox.showerror(NAME, text)

    def tick(self):
        st = "test" if self.source.testing else self.feed.get()["st"]
        head, hint = STATUS.get(st, (st, ""))
        self.status.config(text=head, fg=self.GOOD if st == "live" else self.WARN)
        self.hint.config(text=hint)
        self.ip.config(text=lan_ip() or "No network")
        n = [ip for ip in list(self.srv.screens) if ip != "127.0.0.1"]
        self.screens.config(text="Screens connected: " + (", ".join(sorted(n)) if n else "none yet"))
        self.game.config(text=self.feed.exe)
        self.root.after(1000, self.tick)


def selftest():
    """Everything a broken build would be missing: the window toolkit, the server, the data."""
    feed = GameFeed()
    source = Source(feed)
    source.testing = True
    srv = serve(source, "127.0.0.1", 0)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    c = http.client.HTTPConnection(*srv.server_address, timeout=5)
    c.request("GET", "/sc")
    d = json.loads(c.getresponse().read())
    w = Window(source, feed, srv, {})
    w.root.update()
    w.root.destroy()
    return 0 if d["st"] == "live" and d["ship"]["n"] else 1


def main(argv):
    if "--selftest" in argv:
        sys.exit(selftest())
    problem = ""
    if already_running():
        problem = f"{NAME} is already running. Look for it on the taskbar."
    else:
        settings = load_settings()
        feed = GameFeed(settings.get("game", ""))
        source = Source(feed)
        try:
            srv = serve(source)
        except OSError as e:
            problem = f"Another program is using port {bridge.PORT}: {e}"
    if problem:
        import tkinter as tk
        from tkinter import messagebox
        root = tk.Tk()
        root.withdraw()
        messagebox.showinfo(NAME, problem)
        return
    for job in (srv.serve_forever, feed.run, source.live.run):
        threading.Thread(target=job, daemon=True).start()
    w = Window(source, feed, srv, settings)
    if "--minimized" in argv:
        w.root.iconify()
    w.root.mainloop()


if __name__ == "__main__":
    main(sys.argv[1:])
