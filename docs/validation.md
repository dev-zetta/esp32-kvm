# Build and test guide

This is a prototype. Automated checks cover Linux builds, virtual boards and simulated peripherals. Testing on physical boards, Windows and macOS is still open.

## Automated checks

Run `bash scripts/ci.sh` from the repository root. See the [Docker and emulator guide](emulation.md) for requirements, individual test commands and results.

| Layer | What is checked |
|---|---|
| Firmware | Three ESP-IDF builds, dependency locks, image identity, flash offsets and hashes |
| Input and routing | HID descriptors and reports, shortcuts, 1,000 handoffs, held inputs, disconnects, malformed frames and provisioning |
| Transport | Native mbedTLS session, 1,000 ordered frames, wrong key rejection and silent peer timeout |
| Virtual boards | Boot, saved settings, Bluetooth discovery, two authenticated receivers, USB reports, switching and recovery after master loss |
| Desktop | Browser and Rust tests, encrypted backups, serial handling, package checksums and embedded firmware in both Linux installers |

For native development, activate [ESP-IDF v5.5.2](https://github.com/espressif/esp-idf/releases/tag/v5.5.2) on a POSIX host with Bash, a C17 compiler, CMake and Ninja. From the repository root, run

```sh
python scripts/firmware.py
bash tests/run.sh
bash tests/channel.sh
python tests/bench.py
```

The first command downloads locked components and writes flashable folders to `dist/firmware/`. Keep each manifest with its three segments. Follow the [native app guide](desktop-build.md#build-from-source) to include them in an installer.

## On hardware

Use blank documents on test PCs and keep a separate keyboard available for recovery. Record board revisions, firmware hashes, peripheral models and OS versions. Keep keystrokes, keys and pairing codes private.

1. **Power and setup.** Complete the [meter checks](../hardware/BOM.md#power-checks-before-connecting-peripherals). Identify the UART and native ports. Verify the app detects a swapped board before flashing. Check the RGB pin, button and PSRAM startup.
2. **USB.** Verify keyboard, mouse and media controls on each receiver. Test startup, UEFI, login, suspend and wake. Start with a simple wired keyboard, then add the powered hub, mouse and dongles. Check modifiers, rollover, both scroll axes, side buttons, lock LEDs and unplugging with a held key. The prototype USB ID `cafe:4027` needs replacement with an allocated VID/PID before product distribution.
3. **Wireless.** Check direct Wi-Fi association with PMF required and rejection of an incorrectly provisioned receiver. Test Classic and BLE pairing, rejection, timeout, forgetting and reconnecting after power loss. Use USB at the same time. Unplug the companion while holding a key and check that USB still works.
4. **Switching.** Try each shortcut and the button. Confirm the shortcut stays out of both documents. Hold Shift and a mouse button while switching. The old PC should release both and the new one should see neither until pressed again. Disconnect the selected PC and check that input stops. Repeat after restarting each board.
5. **Timing and reliability.** Measure with synchronized USB captures. Targets are wired input p95 below 10 ms, a usable destination within 250 ms and release within 300 ms of losing the master. Measure Bluetooth separately. Try 1,000 switches and an eight-hour mixed workload. Watch for stuck keys, wrong destinations, resets or persistent drops.
6. **Desktop and enclosure.** Test installation, flashing, backup restore and interrupted-write recovery on a spare board. Check [fit and antenna clearance](../hardware/enclosure/README.md) before printing. Compare temperature and radio performance with the lid on and off.

### Serial bench tool

Close the app and serial monitors. Power the master through the test PC's UART cable. Use Python with pySerial and substitute the actual port. The first command checks status. **The second switches live input**. Keep the PCs idle. The third samples availability every five seconds and requires a Bluetooth companion.

```sh
python scripts/bench.py /dev/ttyUSB0 --slots 1 2
python scripts/bench.py /dev/ttyUSB0 --slots 1 2 --cycles 1000
python scripts/bench.py /dev/ttyUSB0 --slots 1 2 --hours 8 --require-bt
```

The tool attempts to restore the initial slot after cycling. Check the destination manually after an interruption. The reported p95 covers the serial command and reply. Measuring actual input latency requires physical captures.
