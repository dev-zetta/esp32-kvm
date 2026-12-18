#!/usr/bin/env bash
# Shared local and CI desktop builder. Only Linux packages leave the container.
set -euo pipefail
if [[ $# -gt 1 ]]; then echo "Usage: $0 [firmware-folder]" >&2; exit 2; fi
firmware=dist/firmware
if [[ $# == 1 ]]; then firmware=$(cd "$1" && pwd -P); fi
cd "$(dirname "$0")/.."
for role in master receiver bluetooth; do
    if [[ ! -s "$firmware/$role/manifest.json" ]]; then
        echo "Missing $firmware/$role/manifest.json. Build the three firmware images first." >&2
        exit 1
    fi
done

out=dist/ci/desktop
tmp=$(mktemp -d)
pending=
cleanup() {
    if [[ -n "$pending" ]]; then rm -f -- "$pending"; fi
    rm -rf -- "$tmp"
}
trap cleanup EXIT
docker buildx build --platform linux/amd64 --file docker/desktop/Dockerfile \
    --build-context "firmware=$firmware" --output "type=local,dest=$tmp" .
(
    cd "$tmp"
    if command -v sha256sum >/dev/null; then
        sha256sum -c SHA256SUMS
    else
        shasum -a 256 -c SHA256SUMS
    fi
)
mkdir -p "$out"
for file in esp32-kvm.deb esp32-kvm.rpm SHA256SUMS; do
    if cmp -s "$tmp/$file" "$out/$file"; then continue; fi
    pending=$(mktemp "$out/.publish.XXXXXXXX")
    cat "$tmp/$file" > "$pending"
    chmod 644 "$pending"
    mv -f "$pending" "$out/$file"
    pending=
done
echo "Linux x86_64 installers are in $out"
