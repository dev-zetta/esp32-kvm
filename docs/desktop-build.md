# Desktop setup

Use the native app to flash boards, create a private network and pair peripherals. **Explore demo** lets you try the controls without hardware. For installation, choose the [Linux Docker build](desktop-docker.md) or [build on your operating system](#build-from-source).

## Install on Linux

The Docker build produces unsigned x86_64 installers. Open a terminal in the folder containing both packages and `SHA256SUMS` (locally, `dist/ci/desktop/`). Use packages from a trusted source. Check the files with `sha256sum -c SHA256SUMS`. Both should report `OK`. Checksums detect corruption but cannot verify the publisher.

| System | Install command |
|---|---|
| Debian or Ubuntu | `sudo apt install ./esp32-kvm.deb` |
| Fedora | `sudo dnf install ./esp32-kvm.rpm` |

Open **ESP32 KVM** from your application menu. Run it as your normal user.

## Flash and verify

1. **Back up the board first.** Flashing replaces the bootloader, partition table and app. Use a single USB data cable to the S3's **UART** port or the companion's **Micro-B** port. Disconnect other power and the receiver's native USB cable. Close serial monitors.
2. Select the serial port, then **Firmware → Identify board**. This resets the board and pauses routing. Check the chip, flash size and MAC address. The two S3 roles use identical hardware, so label each board before choosing **Master** or **Receiver**.
3. Select the intended role. To load other trusted images, click **Choose folder** and select the parent of the `master`, `receiver` and `bluetooth` folders. The app checks hashes, chip, application name, version and partition layout. Images are unsigned.
4. Choose **Flash firmware → Install and verify**. Keep the cable connected. The app rechecks identity and uses [espflash](https://github.com/esp-rs/espflash) to skip unchanged segments and verify writes. Existing KVM credentials remain in flash.
5. After reset, click **Reconnect and verify**. Check the running role and version, then continue with [network setup](../README.md).

[View the Firmware screen](desktop-firmware.png)

**Port missing or busy?** Try a known data cable and refresh the port list. On Linux, check permissions on the device, for example `ls -l /dev/ttyUSB0`. Your user needs read and write access. On Windows or macOS, check the board manufacturer's USB-to-UART driver.

**Flash interrupted?** Hold **BOOT**, briefly press **RESET** or **EN**, then release **BOOT**. Identify the board again and reinstall the same image.

## Build from source

Install Node.js 24 with npm, Rust 1.95 or newer, and the [Tauri 2 prerequisites](https://v2.tauri.app/start/prerequisites/) for your OS. Linux also needs `systemd-devel` on Fedora or `libudev-dev` on Debian.

To bundle firmware, run `python scripts/firmware.py` from the repository root in an ESP-IDF 5.5.2 shell first. Native builds embed images from `dist/firmware/`. If you skip that step, use **Choose folder** after installation.

From the repository root, run

```sh
cd desktop
npm ci
npx playwright install chromium
npm test
cargo test --locked --release --features custom-protocol --manifest-path src-tauri/Cargo.toml
npm run tauri -- build --bundles rpm -- --locked
```

Choose the bundle for your build machine. Replace `rpm` with `deb` for Debian, `dmg` for macOS or `nsis` for Windows. The [Windows installer](https://v2.tauri.app/distribute/windows-installer/) includes offline WebView2, which must be available at packaging time. Packages appear in `desktop/src-tauri/target/release/bundle/` unless you set `CARGO_TARGET_DIR`.

For development, use `npm run tauri -- dev` from `desktop/`. The standalone browser preview uses simulated hardware. See [validation](validation.md) for tested platforms and remaining physical checks.
