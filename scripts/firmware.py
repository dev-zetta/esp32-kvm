#!/usr/bin/env python3
"""Build a pinned ESP-IDF project and publish verified segments without rewriting identical files."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ROLES = ("master", "receiver", "bluetooth")
GENERATED = re.compile(r"(?:bootloader|partition-table|kvm_(?:master|receiver|bluetooth))\.[a-f0-9]{64}\.bin")


def update(target: Path, data: bytes):
    if target.is_file() and target.read_bytes() == data:
        return
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as f:
        temp = Path(f.name)
        try:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        except BaseException:
            temp.unlink(missing_ok=True)
            raise
    try:
        temp.chmod(0o644)
        temp.replace(target)
    finally:
        temp.unlink(missing_ok=True)


def publish(role: str, build: Path, destination: Path):
    info = json.loads((build / "project_description.json").read_text())
    args = json.loads((build / "flasher_args.json").read_text())
    chip, mb, boot = ("esp32", 4, 4096) if role == "bluetooth" else ("esp32s3", 16, 0)
    if (info["target"] != chip or info["project_name"] != f"kvm_{role}" or
            args["flash_settings"]["flash_size"] != f"{mb}MB" or args["extra_esptool_args"]["chip"] != chip):
        raise ValueError(f"{role}: wrong board or target")
    files = {int(off, 0): name for off, name in args["flash_files"].items()}
    expected = {boot: "bootloader/bootloader.bin", 32768: "partition_table/partition-table.bin",
                65536: f"kvm_{role}.bin"}
    if files != expected:
        raise ValueError(f"{role}: unexpected flash layout")
    segments = []
    writes = {}
    for offset, path in expected.items():
        data = (build / path).read_bytes()
        if offset == 65536:
            if (data[80:112].split(b"\0")[0].decode() != info["project_name"] or
                    data[48:80].split(b"\0")[0].decode() != info["project_version"]):
                raise ValueError(f"{role}: stale app descriptor")
        if offset != 32768 and (data[0] != 0xe9 or data[-32:] != hashlib.sha256(data[:-32]).digest()):
            raise ValueError(f"{role}: invalid ESP image checksum for {path}")
        digest = hashlib.sha256(data).hexdigest()
        filename = f"{Path(path).stem}.{digest}.bin"
        writes[filename] = data
        segments.append(dict(file=filename, offset=offset, sha256=digest))
    manifest = dict(role=role, chip=chip, version=info["project_version"], flash_mb=mb, segments=segments)
    folder = destination / role
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in writes.items():
        update(folder / name, data)
    update(folder / "manifest.json", (json.dumps(manifest, indent=2) + "\n").encode())
    for path in folder.glob("*.bin"):
        if GENERATED.fullmatch(path.name) and path.name not in writes:
            path.unlink()
    print(f"{role} {info['project_version']} for {chip} • {segments[-1]['sha256']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--role", choices=ROLES)
    parser.add_argument("--build-root", type=Path, default=ROOT / "build" / "firmware")
    parser.add_argument("--publish-only", action="store_true", help="use existing, successful IDF builds")
    parser.add_argument("--output", type=Path, default=ROOT / "dist" / "firmware")
    args = parser.parse_args()
    if not args.publish_only:
        version = subprocess.check_output(["idf.py", "--version"], text=True).strip()
        if not re.search(r"\bv5\.5\.2\b", version):
            parser.error("Activate ESP-IDF v5.5.2 before building this firmware")
    for role in ([args.role] if args.role else ROLES):
        build = args.build_root.resolve() / role
        if not args.publish_only:
            subprocess.run(["idf.py", "-C", str(ROOT / "firmware" / role), "-B", str(build), "build"], check=True)
        publish(role, build, args.output.resolve())


if __name__ == "__main__":
    main()
