#!/usr/bin/env bash
set -euo pipefail
# Constrain Ninja on machines where the container sees many more CPUs than its RAM permits.
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
real_ninja=$(command -v ninja)
printf '#!/bin/sh\nexec "%s" -j4 "$@"\n' "$real_ninja" > "$scratch/ninja"
chmod +x "$scratch/ninja"
export PATH="$scratch:$PATH"
mkdir -p /work/symbols
for role in bluetooth master receiver; do
    cp "firmware/$role/dependencies.lock" "$scratch/$role.lock"
    python scripts/firmware.py --role "$role" --build-root "$scratch"
    cmp "$scratch/$role.lock" "firmware/$role/dependencies.lock"
    mv "$scratch/$role/kvm_$role.elf" /work/symbols/
done
