#!/usr/bin/env bash
set -Eeuo pipefail
trap 'echo "Desktop packaging failed on line $LINENO" >&2' ERR

# Force a fresh link of this small app even when the checkout has older mtimes
# than a cached target directory. Cargo can reuse the large GTK dependency tree.
touch src-tauri/build.rs src-tauri/src/main.rs
cargo test --locked --release --features custom-protocol --manifest-path src-tauri/Cargo.toml
export CARGO_NET_OFFLINE=true
# This BuildKit cache is private to the KVM desktop build. Keep reusable
# compiler products, but never let installers for old versions accumulate.
rm -rf -- "${CARGO_TARGET_DIR:?}/release/bundle"
trap 'rm -rf -- "$CARGO_TARGET_DIR/release/bundle"' EXIT
npm run tauri -- build --ci --bundles deb,rpm -- --locked

mkdir /out
for kind in deb rpm; do
    mapfile -d '' -t files < <(find "$CARGO_TARGET_DIR/release/bundle/$kind" -maxdepth 1 -type f -name "*.$kind" -print0)
    if [[ ${#files[@]} != 1 ]]; then
        echo "Expected one $kind installer. Got ${#files[@]}." >&2
        exit 1
    fi
    cp --reflink=auto "${files[0]}" "/out/esp32-kvm.$kind"
done
