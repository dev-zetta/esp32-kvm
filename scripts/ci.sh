#!/usr/bin/env bash
# The same entry points run on developer machines and GitHub-hosted runners.
set -euo pipefail
cd "$(dirname "$0")/.."
if (( $# > 1 )); then echo 'Usage: scripts/ci.sh [all|firmware|desktop]' >&2; exit 2; fi

build_firmware() (
    scratch=$(mktemp -d)
    trap 'rm -rf -- "$scratch"' EXIT
    docker buildx build --platform linux/amd64 --file docker/firmware/Dockerfile \
        --target artifacts --no-cache-filter checks --output "type=local,dest=$scratch" .
    python3 scripts/stage.py "$scratch" dist/ci
)

build_desktop() {
    bash scripts/desktop-docker.sh dist/ci/firmware
}

case ${1:-all} in
    all) build_firmware; build_desktop ;;
    firmware) build_firmware ;;
    desktop) build_desktop ;;
    *) echo 'Usage: scripts/ci.sh [all|firmware|desktop]' >&2; exit 2 ;;
esac
