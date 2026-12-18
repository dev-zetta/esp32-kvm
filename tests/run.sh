#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
base=firmware/components/common
flags=(-std=c17 -Wall -Wextra -Werror -O1 -g -I"$base/include")
"${CC:-cc}" "${flags[@]}" ${CFLAGS:-} tests/core.c "$base"/{router,wire}.c -o "$tmp/core"
"$tmp/core"
[[ "${1:-}" == --core-only ]] && exit 0
: "${IDF_PATH:?Activate ESP-IDF or use --core-only}"
cjson="$IDF_PATH/components/json/cJSON"
"${CC:-cc}" "${flags[@]}" ${CFLAGS:-} -I"$cjson" tests/settings.c "$base/settings.c" "$cjson/cJSON.c" -lm -o "$tmp/settings"
"$tmp/settings"
bash tests/peripherals.sh
