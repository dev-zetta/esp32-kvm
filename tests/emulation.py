"""Boot the KVM firmware on Espressif ESP Emulator within the offline Docker lab."""
from __future__ import annotations

import argparse
import binascii
from collections import deque
from contextlib import ExitStack
from hashlib import sha256
import json
import os
from pathlib import Path
import queue
import secrets
import socket
import struct
import subprocess
import tempfile
import threading
import time
from types import SimpleNamespace

from cosim_tcp.device import Session
from cosim_tcp.devices.usb_host import UsbHost

ROOT = Path(__file__).resolve().parents[1]
IMAGES = ROOT / "dist/firmware"
FIXTURE = ROOT / "fixture"
SSID = "KVM-emulator"
PASSWORD = secrets.token_hex(16)
KEYS = [secrets.token_hex(32) for _ in range(4)]
STATUS = {"cmd": "status"}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def merge(directory, role, target):
    """Populate only bootloader, partition table and app in a fresh erased flash."""
    folder = directory / role
    info = json.loads((folder / "manifest.json").read_bytes())
    chip, size, offset = ("esp32", 4, 4096) if role == "bluetooth" else ("esp32s3", 16, 0)
    require((info["role"], info["chip"], info["flash_mb"]) == (role, chip, size), "Wrong chip or flash size")
    segments = info["segments"]
    require([s["offset"] for s in segments] == [offset, 0x8000, 0x10000], "Invalid flash layout")
    image = bytearray(b"\xff") * (size << 20)
    for segment, end in zip(segments, [0x8000, 0x9000, len(image)]):
        path = folder / segment["file"]
        require(path.resolve().parent == folder.resolve(), "Unexpected image path")
        data = path.read_bytes()
        start = segment["offset"]
        require(data and sha256(data).hexdigest() == segment["sha256"] and start + len(data) <= end,
                f"Bad segment {path.name}")
        image[start:start + len(data)] = data
    target.write_bytes(image)
    return info


class Board:
    """One emulator process. UART0 is the public JSON management interface."""
    def __init__(self, stack, scratch, name, role, slot=0, fixture=False):
        self.name = name
        self.slot = slot
        self.role = role
        self.replies = queue.Queue(maxsize=32)
        self.boots = 0
        self.pmf_ready = False
        self.fault = None
        self.tail = deque(maxlen=6)
        image = scratch / f"{name}.bin"
        self.info = merge(FIXTURE if fixture else IMAGES, role, image)
        symbols = (FIXTURE if fixture else ROOT / "symbols") / f"kvm_{role}.elf"
        cmd = ["esp-emu", "--chip", self.info["chip"], "--firmware", str(image), "--elf", str(symbols),
               "--console", "uart0", "--timeout", "180s"]
        net = "user,net=10.0.2.0/24"
        if role != "bluetooth":
            ssid = "KVM-lab-uplink" if fixture else SSID
            cmd += ["--psram-size", "8M", "--wifi-ssid", ssid, "--wifi-password", PASSWORD]
        if fixture:
            net += ",hostfwd=tcp:127.0.0.1:45801-:45801,hostfwd=tcp:127.0.0.1:45802-:45802"
            cmd += ["--uart1-tcp", "127.0.0.1:45450"]
        if role == "receiver":
            net = "user,net=192.168.4.0/24"
            cmd += ["--usb-host", "cosim", "--cosim-tcp", f"127.0.0.1:{46500 + slot}"]
        self.process = subprocess.Popen(cmd + ["--net", net], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                        stdin=subprocess.PIPE, cwd=scratch,
                                        env={**os.environ, "ESP_EMU_DISABLE_AUTOUPDATES": "1", "NO_COLOR": "1"})
        stack.callback(self.close)
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()
        self.log_reader = threading.Thread(target=self.log, daemon=True)
        self.log_reader.start()

    def log(self):
        # Emulator logs can be written in the middle of a UART byte sequence.
        for raw in self.process.stderr:
            line = raw.decode("utf-8", "replace").strip()
            if line:
                self.tail.append(line.replace(PASSWORD, "<redacted>")[:180])

    def read(self):
        for raw in self.process.stdout:
            line = raw.decode("utf-8", "replace").strip()
            if "Loaded app from partition at offset 0x10000" in line:
                self.boots += 1
                self.pmf_ready = False
            if "KVM_LAB_AP_STA_PMF_REQUIRED" in line:
                self.pmf_ready = True
            if any(s in line for s in ("Guru Meditation", "abort() was called", "assert failed:",
                                       "panicked at", "Firmware panic", "ESP_ERROR_CHECK failed")):
                self.fault = line[:180]
            if line.startswith("{"):
                try:
                    value = json.loads(line)
                except ValueError:
                    continue
                if isinstance(value, dict) and "ok" in value:
                    self.replies.put_nowait(value)
            elif line:
                self.tail.append(line[:180])

    def check(self):
        if self.fault or self.process.poll() is not None:
            hint = self.fault or " / ".join(self.tail)
            raise RuntimeError(f"{self.name} stopped or faulted: {hint}")

    def close(self):
        self.process.terminate()
        try:
            self.process.wait(3)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        self.reader.join(1)
        self.log_reader.join(1)
        self.process.stdin.close()
        self.process.stdout.close()
        self.process.stderr.close()

    def command(self, data, timeout=4):
        self.check()
        self.process.stdin.write(json.dumps(data, separators=(",", ":")).encode() + b"\n")
        self.process.stdin.flush()
        try:
            reply = self.replies.get(timeout=timeout)
        except queue.Empty:
            self.check()
            raise TimeoutError(f"{self.name} UART0 timeout on {data['cmd']}") from None
        require(reply.get("role") == self.role and reply.get("version") == self.info["version"],
                f"{self.name} wrong role or version")
        require(not any(s in json.dumps(reply) for s in [PASSWORD, *KEYS]), "Secret exposed on UART0")
        return reply

    def wait(self, predicate, why, timeout=25):
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline:
            self.check()
            if self.boots:
                try:
                    last = self.command(STATUS, timeout=0.8)
                except TimeoutError:
                    continue
                if last["ok"] and predicate(last):
                    return last
            time.sleep(.10)
        state = {k: (last or {}).get(k) for k in ("active", "online", "usb", "configured", "rssi")}
        raise TimeoutError(f"{self.name} never reached {why}, last state {state}, boots {self.boots}, "
                           f"log {list(self.tail)}")

    def provision(self):
        self.wait(lambda s: s["configured"] is False, "fresh boot")
        require(self.boots == 1, f"{self.name} unexpected boot count")
        bad = self.command({"cmd": "configure", "config": {"slot": 5}})
        require(not bad["ok"], "Invalid settings accepted")
        cfg = {"ssid": SSID, "password": PASSWORD, "keys": KEYS}
        if self.slot:
            cfg.update(slot=self.slot, keys=[KEYS[self.slot - 1]])
        else:
            cfg.update(tapMs=500, order=[1, 2, 4, 3])
        reply = self.command({"cmd": "configure", "config": cfg})
        require(reply["ok"] and reply.get("restarting"), "Provisioning did not reboot")
        state = self.wait(lambda s: self.boots == 2 and s.get("configured") and "config" in s, "NVS restart")
        public = {k: v for k, v in cfg.items() if k not in ("password", "keys")}
        require(all(state["config"].get(k) == v for k, v in public.items()), f"{self.name} NVS mismatch")
        print(f"PASS {self.name} ROM boot, role, rejected invalid setup, configured, rebooted from NVS")


class PC(UsbHost):
    """Use Espressif's virtual PC for USB enumeration and read all interrupt IN endpoints."""
    def __init__(self, stack, slot):
        super().__init__(SimpleNamespace(port=0, reports=0))
        self.interfaces = {}
        self.reports = []
        self.session = Session(46500 + slot, [self], name=f"pc{slot}")
        self.thread = threading.Thread(target=self.session.run, daemon=True)
        self.thread.start()
        stack.callback(self.close)

    def hid(self, interface, endpoint):
        number = interface["number"]
        self.interfaces[number] = (interface["sub"], interface["proto"], endpoint["addr"])
        while True:
            _, report, _ = yield dict(endpoint=endpoint["addr"], length=endpoint["mps"])
            self.reports.append((number, bytes(report)))

    def expect(self, index, report, timeout=5):
        until = time.monotonic() + timeout
        while len(self.reports) <= index and time.monotonic() < until:
            time.sleep(.02)
        require(len(self.reports) > index and self.reports[index] == report,
                f"Unexpected USB report at {index}, wanted {report}, received {self.reports[index:index+2]}")

    def close(self):
        try:
            self.session.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.thread.join(1)
        self.session.sock.close()


def production(scratch):
    with ExitStack() as stack:
        master = Board(stack, scratch, "master", "master")
        companion = Board(stack, scratch, "bluetooth", "bluetooth")
        master.provision()
        result = master.command({"cmd": "select", "slot": 2})
        require(not result["ok"] and result.get("error") == "Computer offline", "Routing to unavailable PC")
        companion.wait(lambda s: s.get("bt", {}).get("pairing") is False, "Bluetooth ready")
        for action, pairing in [("scan", True), ("cancel", False)]:
            reply = companion.command({"cmd": "bt", "action": action})
            require(reply["ok"] and reply["bt"]["pairing"] is pairing, f"Bluetooth {action} failed")
        companion.check()
        master.check()
        require(master.boots == 2 and companion.boots == 1, "Unexpected reset")
        print("PASS original ESP32 dual-mode app with virtual HCI, scan and cancel. No radio peer.")


class Input:
    """Companion UART boundary. Inject framed events, including idle heartbeats."""
    def __init__(self, stack):
        self.socket = stack.enter_context(socket.create_connection(("127.0.0.1", 45450), timeout=3))
        self.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.lock = threading.Lock()
        self.seq = 0
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.heartbeat, daemon=True)
        self.thread.start()
        stack.callback(self.close)

    def send(self, data):
        self.socket.sendall(json.dumps(data, separators=(",", ":")).encode() + b"\n")

    def heartbeat(self):
        while not self.stop.is_set():
            with self.lock:
                self.send({"beat": self.seq})
            self.stop.wait(.025)

    def event(self, key=0, motion=None):
        with self.lock:
            self.seq += 1
            header = struct.pack("<BBIBBB6sBHhhbb", 0xa1, 5, self.seq, 8, 2 if motion else 1, 0,
                                 bytes([key]), 0, 0, *(motion or (0, 0)), 0, 0)
            frame = header + struct.pack("<H", binascii.crc_hqx(header, 0xffff))
            self.send({"e": frame.hex()})

    def close(self):
        self.stop.set()
        self.thread.join(1)


def network(scratch):
    with ExitStack() as stack:
        master = Board(stack, scratch, "master-apsta", "master", fixture=True)
        master.provision()
        master.wait(lambda s: master.pmf_ready, "mandatory PMF on AP and station after DHCP")
        print("PASS master SoftAP and test station both require PMF")
        pcs = []
        receivers = []
        for n in (1, 2):
            board = Board(stack, scratch, f"receiver{n}", "receiver", slot=n)
            board.provision()
            receivers.append(board)
            pc = PC(stack, n)
            pcs.append(pc)
            board.wait(lambda s: s.get("usb") and s["rssi"] < 0, "USB enumeration and Wi-Fi")
            require(pc.interfaces == {0: (1, 1, 129), 1: (1, 2, 130), 2: (0, 0, 131)}, "Wrong USB descriptors")
        master.wait(lambda s: s.get("online") == [1, 2] and s["active"] == 1, "two TLS peers")
        print("PASS both production receivers online over TLS, three HID interfaces per PC")
        inputs = Input(stack)
        master.wait(lambda s: s.get("btConnected"), "companion heartbeat")
        for pc in pcs:
            for interface, size in enumerate((8, 5, 2)):
                pc.expect(interface, (interface, bytes(size)))
        before = [len(pc.reports) for pc in pcs]
        inputs.event(4)
        pcs[0].expect(before[0], (0, bytes([0, 0, 4, 0, 0, 0, 0, 0])))
        inputs.event()
        pcs[0].expect(before[0] + 1, (0, bytes(8)))
        for key in (71, 0, 71, 0, 31, 0):
            inputs.event(key)
        master.wait(lambda s: s["active"] == 2, "Scroll Lock twice then 2", timeout=5)
        inputs.event(motion=(11, -9))
        pcs[1].expect(before[1], (1, bytes([0, 11, 247, 0, 0])))
        require(master.command({"cmd": "select", "slot": 1})["ok"], "Return to PC 1 failed")
        master.wait(lambda s: s["active"] == 1 and s["online"] == [1, 2], "return to PC 1", timeout=5)
        require([len(pc.reports) for pc in pcs] == [before[0] + 2, before[1] + 1], "Unexpected HID traffic")
        for board in [master, *receivers]:
            board.check()
            require(board.boots == 2, f"{board.name} unexpectedly restarted")
        print("PASS PC 1 key press/release, shortcut switched to PC 2, mouse report on PC 2, serial switch back")
        inputs.event(5)
        pcs[0].expect(before[0] + 2, (0, bytes([0, 0, 5, 0, 0, 0, 0, 0])))
        inputs.close()
        master.process.kill()  # No orderly release packet.
        pcs[0].expect(before[0] + 3, (0, bytes(8)))
        for board in receivers:
            board.wait(lambda s: s.get("usb") and not s["online"], "expired link", timeout=6)
            require(board.boots == 2, "Receiver reset after master loss")
        require(len(pcs[1].reports) == before[1] + 1, "Input leaked to PC 2 after disconnect")
        print("PASS held key released on USB after abrupt master loss, both receivers remained mounted")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--console", choices=("master", "receiver", "bluetooth"),
                        help="Boot one production role with an interactive UART0 console")
    role = parser.parse_args().console
    if role:
        # Container /tmp is a private tmpfs. The emulator never modifies published images.
        with tempfile.TemporaryDirectory() as scratch:
            image = Path(scratch) / "flash.bin"
            meta = merge(IMAGES, role, image)
            cmd = ["esp-emu", "--chip", meta["chip"], "--firmware", str(image),
                   "--elf", str(ROOT / "symbols" / f"kvm_{role}.elf"), "--console", "uart0",
                   "--net", "user,restrict=yes,net=10.0.2.0/24"]
            if role != "bluetooth":
                cmd.extend(["--psram-size", "8M"])
            print(f'Booting {role}. After boot enter {{"cmd":"status"}} on UART0. Ctrl+C exits.')
            try:
                subprocess.run(cmd, check=True)
            except KeyboardInterrupt:
                pass
        return
    with tempfile.TemporaryDirectory() as scratch:
        production(Path(scratch))
        network(Path(scratch))
    hashes = {}
    for role in ("master", "receiver", "bluetooth"):
        info = json.loads((IMAGES / role / "manifest.json").read_bytes())
        hashes[role] = info["segments"][-1]["sha256"]
    result = {"esp_emu": "1.6.0", "production_app_sha256": hashes,
              "production": ["master provisioning + offline selection", "Bluetooth scan and cancel with virtual HCI",
                             "two S3 receiver instances with Wi-Fi and USB HID"],
              "integration": "PMF-required AP and lab station, synthetic UART1, two TLS slots, shortcut, USB reports and release on master loss",
              "unverified": ["real USB host and hub", "radio pairing", "direct association to the master over RF", "latency"]}
    (ROOT / "dist/emulation.json").write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
