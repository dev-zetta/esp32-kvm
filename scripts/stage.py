"""Publish only the tested production images from the Docker artifact stage."""
from hashlib import sha256
import json
from pathlib import Path
import sys

from firmware import GENERATED, ROLES, update


def stage(source: Path, destination: Path):
    receipt = (source / "emulation.json").read_bytes()
    checks = json.loads(receipt)["production_app_sha256"]
    verified = {}
    for role in ROLES:
        folder = source / "firmware" / role
        raw = (folder / "manifest.json").read_bytes()
        manifest = json.loads(raw)
        parts = manifest["segments"]
        chip, mb, start = ("esp32", 4, 4096) if role == "bluetooth" else ("esp32s3", 16, 0)
        if ((manifest["role"], manifest["chip"], manifest["flash_mb"]) != (role, chip, mb)
                or [p["offset"] for p in parts] != [start, 32768, 65536]
                or parts[-1]["sha256"] != checks[role]):
            raise ValueError(f"{role}: wrong application, chip or flash layout")
        files = {}
        for prefix, part in zip(("bootloader", "partition-table", f"kvm_{role}"), parts):
            name = part["file"]
            if not GENERATED.fullmatch(name) or name != f"{prefix}.{part['sha256']}.bin":
                raise ValueError(f"{role}: unexpected segment name")
            data = (folder / name).read_bytes()
            if sha256(data).hexdigest() != part["sha256"]:
                raise ValueError(f"{role}: corrupt segment")
            files[name] = data
        verified[role] = files, raw

    for role, (files, raw) in verified.items():
        out = destination / "firmware" / role
        out.mkdir(parents=True, exist_ok=True)
        for name, data in files.items():
            update(out / name, data)
        update(out / "manifest.json", raw)
        for old in out.glob("*.bin"):
            if GENERATED.fullmatch(old.name) and old.name not in files:
                old.unlink()
    update(destination / "emulation.json", receipt)
    print(f"Published verified images in {destination / 'firmware'} and emulation.json")


if __name__ == "__main__":
    stage(Path(sys.argv[1]), Path(sys.argv[2]))
