#!/usr/bin/env python3
"""Poll a wired KVM master and optionally exercise real handoffs on an idle bench."""
import argparse
import json
import math
import sys
import time


class BenchError(Exception):
    pass


def request(port, slot=None):
    command = {"cmd": "status"} if slot is None else {"cmd": "select", "slot": slot}
    port.write(json.dumps(command, separators=(",", ":")).encode() + b"\n")
    deadline = time.monotonic() + 3
    data = bytearray()
    while time.monotonic() < deadline:
        # Ignore ROM boot messages and never echo raw serial traffic or pairing codes.
        data.extend(port.read_until(b"\n", 4097 - len(data)))
        if len(data) > 4096:
            raise BenchError("Oversized serial reply")
        if not data.endswith(b"\n"):
            continue
        try:
            reply = json.loads(data)
        except (ValueError, RecursionError):
            continue
        finally:
            data.clear()
        if not isinstance(reply, dict) or type(reply.get("ok")) is not bool:
            continue
        if not reply["ok"]:
            raise BenchError("Board rejected the request")
        if reply.get("role") != "master" or reply.get("configured") is not True:
            raise BenchError("Connect a configured master through its UART port")
        return reply
    raise BenchError("Timed out waiting for the master")


def run(port, slots, cycles, hours, require_bt):
    first = request(port)
    original = first.get("active")
    master = first.get("id")
    if not master or original not in slots:
        raise BenchError("Start on one of the requested slots")

    def check(reply, expected):
        if reply.get("id") != master or reply.get("active") != expected:
            raise BenchError("Master identity or active slot changed unexpectedly")
        online = reply.get("online")
        if not isinstance(online, list) or not all(n in online for n in slots):
            raise BenchError("A requested receiver is offline")
        if require_bt and reply.get("btConnected") is not True:
            raise BenchError("Bluetooth companion went offline")

    check(first, original)
    elapsed = []
    active = original
    samples = 1
    start = time.monotonic()
    try:
        for _ in range(cycles):
            active = slots[(slots.index(active) + 1) % len(slots)]
            begin = time.monotonic()
            check(request(port, active), active)
            elapsed.append((time.monotonic() - begin) * 1000)
            check(request(port), active)
            samples += 1
        end = time.monotonic() + hours * 3600
        while time.monotonic() < end:
            time.sleep(max(0, min(5, end - time.monotonic())))
            check(request(port), active)
            samples += 1
    finally:
        if cycles:
            # Do not redirect a different board that appeared on the same port.
            if request(port).get("id") != master:
                raise BenchError("Master changed. Original slot could not be restored")
            check(request(port, original), original)
    return dict(slots=slots, selections=len(elapsed), status_samples=samples,
                seconds=round(time.monotonic() - start, 2),
                serial_select_p95_ms=round(sorted(elapsed)[math.ceil(.95 * len(elapsed)) - 1], 2)
                if elapsed else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="Master UART device, e.g. /dev/ttyUSB0 or COM4")
    parser.add_argument("--slots", type=int, nargs="+", default=[1, 2], choices=range(1, 5))
    parser.add_argument("--cycles", type=int, default=0, help="Change active computer this many times")
    parser.add_argument("--hours", type=float, default=0, help="Monitor all selected receivers after switching")
    parser.add_argument("--require-bt", action="store_true", help="Require a live companion UART heartbeat")
    args = parser.parse_args()
    if not 0 <= args.cycles <= 100000 or not 0 <= args.hours <= 168:
        parser.error("Use 0–100000 cycles and 0–168 hours")
    if len(set(args.slots)) != len(args.slots) or (args.cycles and len(args.slots) < 2):
        parser.error("Use distinct slots and at least two for switching")
    try:
        import serial
    except ImportError:
        parser.error("Activate ESP-IDF or install pyserial first")
    try:
        device = serial.Serial(port=None, baudrate=115200, timeout=.2, write_timeout=1)
        device.dtr = device.rts = False
        device.port = args.port
        with device:
            time.sleep(1)
            device.reset_input_buffer()
            result = run(device, args.slots, args.cycles, args.hours, args.require_bt)
        print(json.dumps(result))
    except (OSError, BenchError) as error:
        sys.exit(f"Bench check failed. Verify the active slot before typing. {error}")


if __name__ == "__main__":
    main()
