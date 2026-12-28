"""SC Screens: finding the game, the passphrase, and the web server."""
import http.client
import json
import os
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import sc_screens as app  # noqa: E402


def install(root, channel, played):
    d = os.path.join(root, "StarCitizen", channel)
    os.makedirs(os.path.join(d, "Bin64"))
    exe = os.path.join(d, "Bin64", "StarCitizen.exe")
    for p in (exe, os.path.join(d, "Game.log")):
        open(p, "w").close()
    os.utime(os.path.join(d, "Game.log"), (played, played))
    return d, exe


class FindGame(unittest.TestCase):
    def test_channel_played_last_wins(self):
        with tempfile.TemporaryDirectory() as t:
            live, live_exe = install(t, "LIVE", 2000)
            ptu, ptu_exe = install(t, "PTU", 1000)
            with mock.patch.object(app, "launcher_dirs", lambda: [ptu, live]), \
                    mock.patch.object(app, "usual_dirs", lambda: []):
                self.assertEqual(app.find_game(), live_exe)
                self.assertEqual(app.find_game(ptu), ptu_exe)               # a picked folder wins
                self.assertEqual(app.find_game(os.path.join(t, "gone")), live_exe)

    def test_picked_folder_can_be_any_level(self):
        with tempfile.TemporaryDirectory() as t:
            live, exe = install(t, "LIVE", 1)
            for d in (t, os.path.dirname(live), live, os.path.join(live, "Bin64")):
                self.assertEqual(app.exe_in(d), exe)
            self.assertIsNone(app.exe_in(os.path.join(t, "nothing")))

    def test_launcher_log(self):
        with tempfile.TemporaryDirectory() as t:
            log = os.path.join(t, "log.log")
            with open(log, "w", encoding="utf-8") as fh:
                for p in (r"C:\\Old\\StarCitizen\\LIVE", r"D:\\My Games\\StarCitizen\\LIVE"):
                    fh.write('{ "[main][info] ": "[Launcher::launch] Launching Star Citizen LIVE from (%s)" },\n' % p)
            self.assertEqual(app.launcher_dirs(log), [r"D:\My Games\StarCitizen\LIVE", r"C:\Old\StarCitizen\LIVE"])
            self.assertEqual(app.launcher_dirs(os.path.join(t, "none")), [])

    def test_passphrase_from_profile(self):
        with tempfile.TemporaryDirectory() as t:
            live, exe = install(t, "LIVE", 1)
            prof = os.path.join(live, "USER", "Client", "0", "Profiles", "default")
            if os.name != "nt":
                prof = prof.replace("Client", "client")
            os.makedirs(prof)
            with open(os.path.join(prof, "attributes.xml"), "w", encoding="utf-8") as fh:
                fh.write('<Attr name="GameTelemetryPassphrase" value="a&amp;b"/>')
            feed = app.GameFeed()
            feed.exe = exe
            self.assertEqual(feed.find_token(), "a&b")

    def test_no_game(self):
        with mock.patch.object(app, "find_game", lambda picked: None):
            feed = app.GameFeed()
            feed.once()
            self.assertEqual(feed.get()["st"], "noexe")


class Server(unittest.TestCase):
    def test_two_screens(self):
        source = app.Source(app.GameFeed())
        source.testing = True
        srv = app.serve(source, "127.0.0.1", 0)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        try:
            self.assertTrue(app.already_running(srv.server_address[1]))
            cs = [http.client.HTTPConnection(*srv.server_address, timeout=3) for _ in range(2)]
            for c in cs * 2:
                c.request("GET", "/sc")
                self.assertEqual(json.loads(c.getresponse().read())["st"], "live")
            self.assertGreaterEqual(srv.screens["127.0.0.1"], 2)
            source.testing = False
            cs[0].request("GET", "/sc")
            self.assertEqual(json.loads(cs[0].getresponse().read())["st"], "nogame")
            for c in cs:
                c.close()
            end = time.time() + 5
            while srv.screens and time.time() < end:
                time.sleep(0.05)
            self.assertEqual(srv.screens, {})
        finally:
            srv.shutdown()
            srv.server_close()

    def test_every_state_has_words(self):
        for st in ("live", "wait", "nogame", "noexe", "nopass", "badpass", "noschema", "test"):
            self.assertIn(st, app.STATUS)


@unittest.skipUnless(os.name == "nt", "Windows only")
class Autostart(unittest.TestCase):
    def test_on_off(self):
        self.assertTrue(app.autostart(True))
        self.assertFalse(app.autostart(False))


if __name__ == "__main__":
    unittest.main()
