# Third-party software

The [project license](LICENSE) covers the original work in this repository. Dependencies keep their own licenses. The build downloads them separately. The version locks are in [master](firmware/master/dependencies.lock), [receiver](firmware/receiver/dependencies.lock), [Bluetooth](firmware/bluetooth/dependencies.lock), [npm](desktop/package-lock.json) and [Cargo](desktop/src-tauri/Cargo.lock).

| Component | Upstream terms |
|---|---|
| [ESP-IDF 5.5.2](https://github.com/espressif/esp-idf/blob/v5.5.2/LICENSE), [USB HID host](https://github.com/espressif/esp-usb/blob/e3c35b840b9fc9969b981011c9ff782c01168433/host/class/hid/usb_host_hid/LICENSE), [TinyUSB adapter](https://github.com/espressif/esp-usb/blob/7963dbeaddee8798cae953cbcd2f1dc48c7589bf/device/esp_tinyusb/LICENSE) and [LED strip driver](https://github.com/espressif/idf-extra-components/blob/a93734f00aef26d6e8a3132bc20de869c75426f5/led_strip/LICENSE) | Apache-2.0. Individual SDK components can have separate terms. |
| [Badge.team HID parser](https://github.com/badgeteam/esp32-component-hid-host/blob/b34586a7248db36e207f2af369e38d90f581cc40/LICENSE) and [TinyUSB](https://github.com/espressif/tinyusb/blob/ab2826e0a23c14545e82aba1f3d4c68828937d91/LICENSE) | MIT, © 2026 Anne Jan Brouwer and © 2012–2026 hathach, respectively |
| [Tauri](https://github.com/tauri-apps/tauri), [dialog plugin](https://github.com/tauri-apps/plugins-workspace/tree/v2/plugins/dialog) and [espflash](https://github.com/esp-rs/espflash) | MIT or Apache-2.0 |
| [serialport](https://github.com/serialport/serialport-rs) | MPL-2.0 |
| [React, React DOM and Scheduler](https://github.com/facebook/react/blob/main/LICENSE) | MIT, © Meta Platforms, Inc. and affiliates |
| [Lucide](https://github.com/lucide-icons/lucide/blob/main/LICENSE) and its Feather-derived icons | ISC, © Lucide Icons and Contributors. Feather icons are MIT, © Cole Bemis. |
| [Inter](https://github.com/rsms/inter/blob/master/LICENSE.txt) | SIL Open Font License 1.1, © The Inter Project Authors |
| [ESP Emulator and co-simulation tools](https://github.com/espressif/esp-emulator/blob/v1.6.0/LICENSE) | Apache-2.0. Used for testing. |

## Before redistributing binaries

ESP-IDF includes precompiled [Wi-Fi](https://github.com/espressif/esp32-wifi-lib/tree/01d52d9e69032c486015dc28b08c3bf6aaf348a9), [Bluetooth controller](https://github.com/espressif/esp32-bt-lib/tree/a184fa951eb366c3d99a968a4171feb33b99fb82), [PHY](https://github.com/espressif/esp-phy-lib/tree/3d57415af6e4c92eff2c4c3463e20a51d7340aba) and [coexistence](https://github.com/espressif/esp-coex-lib/tree/63e292b57b2cda9f9496a71a04bec43e1f0caeba) libraries. Those revisions carry Apache-2.0 licenses and provide compiled archives without their implementation source. Desktop packages that embed firmware include the same code.

Check GPLv3 sections 1 and 6 on Corresponding Source for the exact build, including the radio libraries. Retain the applicable licenses and notices for all bundled dependencies, including fonts, icons and transitive dependencies. This overview identifies key dependencies. A binary distribution needs its own review and full notices.
