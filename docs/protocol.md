# Firmware interfaces

The [master](../firmware/master/main/main.c) receives USB HID reports and normalized Bluetooth events. It handles shortcuts before sending input to a single receiver. Each [receiver](../firmware/receiver/main/main.c) presents three USB HID interfaces via TinyUSB. The [companion](../firmware/bluetooth/main/main.c) runs the original ESP32's dual-mode Bluetooth stack. Its Wi-Fi radio is unused.

## Management over the programming cable

UART0 uses 115200 baud, 8N1 and newline-delimited UTF-8 JSON. Send a single request at a time, shorter than 4096 bytes including the newline. Ignore boot messages. A response includes `ok`, `role`, `id` (12 hexadecimal digits from the base MAC), `version` and `configured`. Errors include `error`. After a changed configuration the board returns `restarting: true`, commits its settings and boots again. Reconnect and verify its ID, role, version and public preferences.

| Request | Valid on | Behavior |
|---|---|---|
| `{"cmd":"status"}` | All | Read status. On the master, `online` lists ready slots, `active` is 0 when the selected PC is unavailable, `usb` indicates an open HID interface and `btConnected` indicates a live companion. A receiver reports its USB ready flag and Wi-Fi RSSI. |
| `{"cmd":"select","slot":2}` | Master | Switch to a ready slot, or return an error without changing destination. |
| `{"cmd":"configure","config":{"tapMs":350}}` | Provisioned master | Update a preference. Network replacement needs the complete credential set. |
| `{"cmd":"bt","action":"scan"}` | Master or companion | Start a 60-second pairing window. Other actions are `cancel`, `pair`, `confirm` and `forget`. Use the exact `address` from the device list for the last three, plus a boolean `confirm` for numeric comparison. |

[Settings](../firmware/components/common/settings.c) and the [desktop model](../desktop/src/model.ts) define provisioning. The app generates a printable SSID, a 32-hex-character WPA2 password and four different 64-hex-character keys. The master receives all four keys. Each receiver receives its slot number and an array containing only its own key. The master also stores four display names of up to 24 UTF-8 bytes, an ordering of slots 1–4, a HID trigger usage and a double-tap window of 100–1000 ms. The trigger options are Scroll Lock, Pause, Menu and F12 through F24.

**Trust the service connection.** Serial setup carries credentials in clear text. Status replies omit the network password and keys, but can include transient pairing codes, Bluetooth addresses and device names. Keep logs private. Configuration and bonds persist in unencrypted NVS. A new role on an S3 uses a separate settings namespace. Old role data remains on the board after reflashing.

The desktop app keeps network keys in memory during the session. A backup with keys uses PBKDF2-HMAC-SHA256 with 600,000 iterations, a fresh 16-byte salt and AES-256-GCM with a fresh 12-byte nonce. A settings-only backup cannot provision a replacement receiver. If keys are lost or a receiver is untrusted, create a new group and reprovision the master and every remaining receiver. To decommission a board, remove its stored secrets with a full erase after saving any data needed elsewhere.

## Radio and handoff

1. A provisioned master creates a standalone 2.4 GHz WPA2-CCMP access point on channel 6 with mandatory protected management frames. It has no upstream connection. Each receiver joins as a station and opens a persistent TCP connection to `192.168.4.1` on port `45800 + slot`.
2. The [channel](../firmware/components/link/channel.c) uses TLS 1.2 with a per-slot PSK, identity `kvm-v1` and `TLS_PSK_WITH_AES_128_GCM_SHA256`. Knowing the Wi-Fi password alone is insufficient to receive input. This PSK suite has no forward secrecy. Sessions reject gaps in either direction and expire after 250 ms without a valid inbound frame. Each side sends a heartbeat when idle for 60 ms.
3. The receiver requests a neutral USB state before advertising readiness. Only a mounted, awake USB device is eligible. The [router](../firmware/components/common/router.c) combines per-source key and button state. Relative motion is forwarded once. Closing one source removes just its own state.
4. On a switch, the master first sends a release to the previous online slot. Its receiver queues neutral HID reports and acknowledges the release sequence number. After 270 ms without a matching acknowledgement the master stops the old session. The receiver also attempts a local release on loss. An acknowledgement confirms submission to the USB stack. It cannot prove the OS processed the event.
5. Held keys, modifiers, mouse buttons and media keys are suppressed across a switch or reconnect until physically released. A queue overflow or broken connection triggers state cleanup. Input is never broadcast or replayed to another slot. USB keyboard lock LEDs follow the active computer when the keyboard supports the output format.

### Wire record

[Frame encoding](../firmware/components/common/wire.c) uses exactly 26 bytes. All multi-byte fields are little-endian. The CRC detects damaged UART messages. Authentication on the radio link comes from TLS.

| Byte offsets | Meaning |
|---|---|
| 0–1 | Version marker `0xa1` and kind (1 input, 2 release, 3 heartbeat, 4 status, 5 local Bluetooth, 6 release acknowledgement) |
| 2–5 | Unsigned sequence, starting at 1 on each TLS connection and independent by direction |
| 6–7 | Source and field flags. Status uses these for USB readiness and lock LEDs. |
| 8–15 | Modifier mask, six keyboard usages and button mask |
| 16–17 | Consumer usage |
| 18–21 | Signed X and Y deltas. Acknowledgements use all four bytes for the release sequence. |
| 22–23 | Signed vertical and horizontal scroll |
| 24–25 | CRC-16 with polynomial `0x1021` and initial value `0xffff` over bytes 0–23 |

## Local Bluetooth link

The 3.3 V internal UART runs at 921600 baud, 8N1. USB sources occupy indices 0–7, Bluetooth 8–15. These are software limits, independent of controller and USB endpoint capacity. The companion wraps a hexadecimal frame in the `e` property of a JSON line. It sends a `beat` with its latest sequence roughly every 65 ms and a `bt` snapshot about every 500 ms or after a command. Forwarded commands use a matching `ticket` and `accepted` reply. A sequence gap or missed lease clears Bluetooth input state.

Discovery checks BLE first and then Classic. The companion stores an allowlist of approved bonds. It attempts reconnection to known addresses when pairing is closed. Test rotating private BLE addresses, authentication modes and simultaneous devices with the actual peripherals. Pairing modes requiring passkey entry on the ESP itself are rejected. Proprietary 2.4 GHz dongles must work as USB HID through the hub.
