#!/usr/bin/env bash
# Build the same decoder as the S3 and ESP32 against the pinned IDF component.
set -euo pipefail
cd "$(dirname "$0")/.."
for role in master bluetooth; do
    candidate="firmware/$role/managed_components/badgeteam__hid-host"
    if [[ -f "$candidate/src/hid_layout.c" ]]; then
        HID_HOST_DIR=${HID_HOST_DIR:-"$candidate"}
        break
    fi
done
: "${HID_HOST_DIR:?Run idf.py reconfigure for master or bluetooth first, or set HID_HOST_DIR to badgeteam/hid-host 0.4.0}"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -O1 -g ${CFLAGS:-} \
    -I"$HID_HOST_DIR/include" -I"$HID_HOST_DIR/test_native" \
    -Ifirmware/components/inputs -Ifirmware/components/common/include \
    tests/peripherals.c firmware/components/inputs/report.c \
    "$HID_HOST_DIR/src/hid_layout.c" "$HID_HOST_DIR/src/hid_keyboard.c" -o "$build/test"
"$build/test"
