# Build the Linux desktop app in Docker

For a fresh checkout, use the [full Docker build](emulation.md). It builds and tests the firmware before packaging the desktop app. For Windows and macOS, use the [native build](desktop-build.md#build-from-source).

## Run

To package **existing firmware**, use Bash, Docker Buildx with Linux containers, and `sha256sum` or `shasum`. Allow roughly 6–10 GiB of Docker storage for the desktop toolchain and caches. From the repository root, run the command matching your input.

| Firmware location | Command |
|---|---|
| Docker build in `dist/ci/firmware/` | `bash scripts/ci.sh desktop` |
| Native ESP-IDF build in `dist/firmware/` | `bash scripts/desktop-docker.sh` |
| Another trusted folder containing all three roles | `bash scripts/desktop-docker.sh /path/to/firmware` |

[Install the resulting packages](desktop-build.md#install-on-linux) from `dist/ci/desktop/`. That directory contains `esp32-kvm.deb`, `esp32-kvm.rpm` and `SHA256SUMS`.

## What runs

1. The [Dockerfile](../docker/desktop/Dockerfile) pins Rust and Node images by digest and installs Debian Bookworm libraries, locked npm dependencies and Chromium. It accepts [selected sources](../docker/desktop/Dockerfile.dockerignore) and a separate [firmware directory](https://docs.docker.com/build/concepts/context/#named-contexts).
2. TypeScript, model and browser tests run offline with simulated boards. The [packaging script](../docker/desktop/package.sh) uses the Cargo lockfile, runs Rust tests including serial communication over a pseudoterminal, and builds both installers.
3. An [offline check](../docker/desktop/verify.mjs) extracts each executable and checks all three embedded manifests and nine binary segments. Docker [exports only the packages and checksums](https://docs.docker.com/build/exporters/local-tar/).

Expect downloads on the first run. BuildKit can reuse unchanged steps. Package updates and timestamps can change hashes across clean builds.
