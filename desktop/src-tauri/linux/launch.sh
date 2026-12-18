#!/usr/bin/env bash
# Local Fedora x86_64 build. Prefer the system-maintained WebKitGTK runtime.
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
app="$root/bin/esp32-kvm"
if [[ -x /usr/libexec/webkit2gtk-4.1/WebKitWebProcess && -r /usr/lib64/libwebkit2gtk-4.1.so.0 ]]; then
    exec "$app" "$@"
fi
if [[ ! -x /usr/bin/bwrap || ! -d "$root/runtime" ]]; then
    echo "Install the local RPM with Fedora's package manager to resolve WebKitGTK 4.1." >&2
    exit 1
fi

# Packaged WebKit looks up helpers in /usr/libexec. A read-only overlay
# provides those paths to this process tree only. Keep the WebKit sandbox on.
# Preserve the user's serial access and desktop session, including hotplug.
exec /usr/bin/bwrap --die-with-parent \
    --ro-bind / / --dev-bind /dev /dev --bind "$HOME" "$HOME" \
    --bind-try "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}" "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}" \
    --bind /tmp /tmp --overlay-src /usr --overlay-src "$root/runtime" --ro-overlay /usr \
    -- "$app" "$@"
