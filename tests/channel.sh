#!/usr/bin/env bash
# Build the SDK's own mbedTLS for POSIX and exercise the production transport.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${IDF_PATH:?Activate ESP-IDF first}"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
src="$IDF_PATH/components/mbedtls/mbedtls"
build="${NATIVE_TLS_BUILD:-$tmp/tls}"
cmake -S "$src" -B "$build" -G Ninja -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DMBEDTLS_FATAL_WARNINGS=OFF >/dev/null
cmake --build "$build" --parallel 8 >/dev/null
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -O1 -g ${CFLAGS:-} -Ifirmware/components/common/include \
  -Ifirmware/components/link/include -I"$src/include" tests/channel.c firmware/components/link/channel.c \
  firmware/components/common/wire.c -L"$build/library" -lmbedtls -lmbedx509 -lmbedcrypto -pthread -o "$tmp/session"
"$tmp/session"
