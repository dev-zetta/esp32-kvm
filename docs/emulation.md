# Test without boards

Use Docker Buildx with Linux containers, Bash, Python 3.9+ and `sha256sum` or `shasum`. Both images target `linux/amd64`. On Windows use WSL with Docker integration. Allow 8 GB of Docker memory and about 25–30 GiB of free space for a first build. Downloads need internet access. Board tests run offline and need no physical adapters.

## Run the tests

From the repository root, choose one command.

| Command | Result |
|---|---|
| `bash scripts/ci.sh` | Build and test all firmware, run emulation, then test and package the Linux desktop app |
| `bash scripts/ci.sh firmware` | Run the firmware, native C, serial and emulator tests |
| `bash scripts/ci.sh desktop` | [Build both Linux packages](desktop-docker.md) using the last successful firmware build |

The [firmware build](../docker/firmware/Dockerfile) pins ESP-IDF 5.5.2, checks the component locks and verifies downloads of [ESP Emulator 1.6.0](https://github.com/espressif/esp-emulator/releases/tag/v1.6.0) and its USB helpers. Each [virtual board](../tests/emulation.py) starts from erased flash populated with the verified bootloader, partition table and app. The emulator also uses matching ELF files for debug symbols and the Bluetooth controller.

## Open a serial console

Run `bash scripts/emulate.sh master`, substituting `receiver` or `bluetooth` to try another role. The first run builds a reusable Docker image. Wait for boot, then enter one JSON request per line.

```json
{"cmd":"status"}
```

Check the role and version. On the Bluetooth board try `{"cmd":"bt","action":"scan"}` followed by `{"cmd":"bt","action":"cancel"}`. Each console is isolated. Settings survive a reboot within the session. **Ctrl+C** closes it and discards the flash. See the [serial commands](protocol.md#management-over-the-programming-cable).

## What the tests cover

| Scenario | Checks |
|---|---|
| Master | Reject bad settings, provision over UART, reboot, read saved preferences and reject an offline slot |
| Bluetooth companion | Boot the dual-mode firmware with virtual HCI, start discovery and cancel it |
| Two receivers | Provision different slots, reboot, join Wi-Fi, enumerate keyboard, mouse and media controls on two virtual USB hosts |
| Connected system | Establish two TLS sessions, type on PC 1, switch with Scroll Lock twice then 2, move the mouse on PC 2, switch back over serial and release a held key after abrupt master loss |

### How the boards connect

The [emulator's virtual Wi-Fi client](https://github.com/espressif/esp-emulator/blob/v1.6.0/docs/guides/NETWORKING.md#firmware-running-its-own-soft-ap) cannot join the master's access point with mandatory protected management frames (PMF). The connected test keeps that access point running and adds a [test-only Wi-Fi station](../tests/pmf_station.c) on the master. After DHCP, the test checks that **both interfaces require PMF**. The [test build](../docker/firmware/fixture.sh) initializes USB on the other CPU core to leave enough interrupts for both Wi-Fi interfaces.

The station and each receiver join emulator access points. Loopback forwards carry the two TLS connections within the container. Synthetic keyboard and mouse events enter through the companion UART. Virtual USB hosts read the receivers' actual reports. The normal master is tested separately and only production images enter the installers.

Direct radio association, physical USB hosting, hub compatibility, Bluetooth pairing and timing need [real hardware](validation.md#on-hardware).

## Find the results

A successful run writes flashable role folders to `dist/ci/firmware/`, application hashes and coverage to `dist/ci/emulation.json`, and installers with checksums to `dist/ci/desktop/`. A failed run can leave earlier files in place. Check the exit status.

[GitHub Actions](../.github/workflows/build.yml) uses the same scripts for pull requests, pushes to main, version tags and manual runs. Its **kvm-verification** artifact retains the report and package checksums for 14 days. Build locally for binaries. See [redistribution notes](../THIRD_PARTY.md#before-redistributing-binaries).
