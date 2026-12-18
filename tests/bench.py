"""Run with the ESP-IDF Python interpreter on a POSIX host."""
import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import threading
import unittest


class TestBench(unittest.TestCase):
    def exercise(self, drop=False):
        primary, secondary = pty.openpty()
        selections = []
        commands = []

        def responder():
            buf = b""
            active = 1
            while True:
                try:
                    buf += os.read(primary, 256)
                except OSError:
                    return
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    req = json.loads(line)
                    commands.append(req["cmd"])
                    if req["cmd"] == "select":
                        active = req["slot"]
                        selections.append(active)
                    online = [1] if drop and active == 2 else [1, 2]
                    reply = dict(ok=True, id="aabbccddeeff", role="master", active=active,
                                 configured=True, online=online, btConnected=True,
                                 bt={"passkey": "654321"})
                    os.write(primary, b"boot message\r\n" + json.dumps(reply).encode() + b"\n")

        thread = threading.Thread(target=responder, daemon=True)
        thread.start()
        try:
            cmd = [sys.executable, str(Path(__file__).resolve().parents[1] / "scripts/bench.py"),
                   os.ttyname(secondary), "--cycles", "3", "--require-bt"]
            result = subprocess.run(cmd, capture_output=True, timeout=10)
        finally:
            os.close(secondary)
            thread.join(1)
            os.close(primary)
        self.assertFalse(thread.is_alive())
        self.assertNotIn(b"654321", result.stdout + result.stderr)
        self.assertLessEqual(set(commands), {"status", "select"})
        return result, selections

    def test_select_and_restore(self):
        result, selections = self.exercise()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["selections"], 3)
        self.assertEqual(selections, [2, 1, 2, 1])

    def test_offline_restores_original(self):
        result, selections = self.exercise(drop=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"offline", result.stderr)
        self.assertEqual(selections, [2, 1])


if __name__ == "__main__":
    unittest.main()
