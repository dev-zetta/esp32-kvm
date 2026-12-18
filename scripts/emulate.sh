#!/usr/bin/env bash
# Single-board, disposable serial console. No USB hardware or host networking.
set -euo pipefail
case ${1:-} in
    master|receiver|bluetooth) ;;
    *) echo 'Usage: scripts/emulate.sh master|receiver|bluetooth' >&2; exit 2 ;;
esac
[[ $# == 1 ]] || { echo 'Select exactly one board role.' >&2; exit 2; }
cd "$(dirname "$0")/.."
docker buildx build --platform linux/amd64 --load --file docker/firmware/Dockerfile \
    --target simulator --tag esp32-kvm-lab:local .
terminal=(-i)
if [[ -t 0 && -t 1 ]]; then terminal+=(-t); fi
exec docker run --rm --init "${terminal[@]}" --platform linux/amd64 --network none \
    --read-only --tmpfs /tmp:size=96m --cap-drop ALL --security-opt no-new-privileges \
    esp32-kvm-lab:local "$1"
