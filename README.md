# ESP32 KVM

Share a USB or Bluetooth keyboard and mouse between two to four computers. Tap **Scroll Lock twice**, then **2** to send input to PC 2.

One ESP32-S3 creates a private Wi-Fi network. Each computer has its own S3 receiver, so it sees a USB keyboard and mouse even when another computer is selected. Once configured, switching works without a router or desktop app. Video, audio and general USB forwarding are outside the project's scope.

**Prototype** · Tested on emulated boards. [Physical testing](docs/validation.md#on-hardware) is still needed before relying on it for login or firmware setup.

[Parts and wiring](hardware/BOM.md) · [Desktop setup](docs/desktop-build.md) · [Emulation](docs/emulation.md) · [Enclosure](hardware/enclosure/README.md)

![Desktop demo with the workstation selected and a laptop ready to switch](docs/desktop-demo.png)

## Try it without boards

With Node.js 24 and npm, start the browser demo and open the local address it prints.

```sh
cd desktop
npm ci
npm run dev
```

The demo simulates devices. Use the native app for USB flashing and configuration.

## Build with Docker

From the repository root, run the same build and tests as [GitHub Actions](.github/workflows/build.yml). You need Docker Buildx with Linux containers, Bash, Python 3.9+ and a SHA-256 utility. Allow 25–30 GiB of free space for the first build.

```sh
bash scripts/ci.sh
```

The [Linux installers](docs/desktop-build.md#install-on-linux) in `dist/ci/desktop/` include all three firmware images. For Windows and macOS, [build the native app](docs/desktop-build.md#build-from-source) and select `dist/ci/firmware/` in **Firmware → Choose folder**. To build just the firmware and run the [virtual board tests](docs/emulation.md), use `bash scripts/ci.sh firmware`.

## Set up two computers

Use three dual-port **ESP32-S3-WROOM-1-N16R8** boards, one powered USB hub and a protected USB-A port. Add one **ESP32-DevKitC-32E** for Bluetooth Classic and BLE. Check the [parts list and power checks](hardware/BOM.md) before wiring anything.

1. Label the S3s **Master**, **PC 1** and **PC 2**. [Flash each board](docs/desktop-build.md#flash-and-verify) through its UART port. Choose **Master** for the first and **Receiver** for the others.
2. Connect the master. In **Board setup**, choose **Create network**, then **Export backup**. Save the encrypted backup and passphrase. Choose **Set up master → Write configuration**.
3. Keep the same app session open or restore the backup. Connect each receiver in turn, assign its own slot and choose **Set up receiver → Write configuration**. Move each cable from UART to native USB and connect it to the matching PC.
4. With power off, [wire the master](hardware/wiring.svg). Leave its native USB-C port empty. Check the hub for backfeed, then test a wired keyboard and mouse in blank documents on both PCs.
5. For Bluetooth, flash the companion through Micro-B before wiring it. Connect to the master, then use **Bluetooth → Scan for devices → Pair**. Follow the passkey prompt. The companion needs no Wi-Fi setup.

## Switch computers

Double-tap **Scroll Lock** within 400 ms. Press the next key on the same keyboard within two seconds.

| Key | Action |
|---|---|
| **1** to **4** on the number row | Select an online computer |
| **Enter** | Cycle through online computers |
| **Esc** | Cancel |

The master button cycles with a tap and opens Bluetooth discovery with a two-second hold. Use **Configuration** to change the shortcut, timing, names or cycle order.

The master starts on PC 1. Blue, green, purple and cyan indicate PCs 1–4. Blinking amber indicates pairing. Blinking red means the selected PC is offline. Input pauses until it returns or you select another. Release and press held keys and buttons again after switching.

## Troubleshooting

- **No Scroll Lock key?** Choose another trigger such as F12 in **Configuration**, or tap the master button.
- **Receiver offline?** Check its native USB cable, wake the PC and verify each receiver has a unique slot on the same network.
- **Lost the network backup?** If the app session has closed, create a new network and configure every board except the Bluetooth companion again.
- **Can't flash?** See [serial port and recovery steps](docs/desktop-build.md#flash-and-verify).

## Project

**Creator and maintainer** · [Gabriel Max (@dev-zetta)](https://github.com/dev-zetta)

[Architecture and security](docs/protocol.md) · [Build and test guide](docs/validation.md) · [Report an issue](https://github.com/dev-zetta/esp32-kvm/issues)

Copyright © 2026 Gabriel Max. Licensed under the [GNU General Public License, version 3 only](LICENSE). See [third-party software](THIRD_PARTY.md) for dependency licenses.
