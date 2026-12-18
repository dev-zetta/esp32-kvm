#!/usr/bin/env bash
# Only the wire protocol, session and USB host from the same upstream release.
set -euo pipefail
mkdir -p /opt/kvm/cosim_tcp/devices
cd /opt/kvm/cosim_tcp
for f in wire.py device.py devices/usb_host.py; do
    curl -fsSL --retry 3 "https://raw.githubusercontent.com/espressif/esp-emulator/v1.6.0/tools/cosim_tcp/$f" -o "$f"
done
sha256sum -c - <<'SUMS'
964a8ec72a1de97f5241af383a7dc85425f7357885f45a99692264c1b7a0f4e0  wire.py
cef67fd525752c18e46612e06c159ec5262ae22dc32d8fd150e52b0afade4c51  device.py
f7c888a22c579b4dcca497416423267e6fb1f7d454055ecd9d1e272d14aef1fe  devices/usb_host.py
SUMS
