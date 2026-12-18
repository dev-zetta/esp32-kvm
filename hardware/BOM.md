# Parts and wiring

For two computers, use three **ESP32-S3-WROOM-1-N16R8** boards. One hosts the keyboard and mouse. The other two plug into the computers. Add one **ESP32-DevKitC-32E** for Bluetooth. You can test wired input first.

## Choosing boards

| Board | Why it fits or stays out |
|---|---|
| [ESP32-S3-WROOM-1-N16R8](https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf) | USB OTG supports both roles. The firmware expects 16 MB quad flash and 8 MB octal PSRAM. Check the module marking and look for separate UART and native USB ports. |
| [ESP32-DevKitC-32E](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html) | The original ESP32 handles [Bluetooth Classic and BLE](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/bt-architecture/overview.html) while the S3 runs Wi-Fi. Choose WROOM-32E with 4 MB flash. WROVER reserves GPIO16 and 17 for memory. |
| [ESP32-C3 Super Mini](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-guides/usb-serial-jtag-console.html) | Its fixed USB Serial/JTAG interface cannot host a USB keyboard or emulate one. |
| [Waveshare ESP32-C6-LCD-1.47-M](https://docs.waveshare.com/ESP32-C6-LCD-1.47) | No display board is needed. The master has spare pins for a future display. |

## Shopping list

| Quantity | Item | Notes |
|---:|---|---|
| 3 | Dual-port S3 N16R8 boards | Add one board and one USB data cable per extra computer, up to four computers. |
| 1 | Self-powered USB hub with its own adapter and USB-A upstream lead | Prefer a single-tier USB 2.0 hub. Check for backfeed below. |
| 1 | ESP32-DevKitC-32E | For Bluetooth peripherals only. |
| 1 | [SparkFun BOB-12700](https://www.sparkfun.com/sparkfun-usb-type-a-female-breakout.html) | USB-A female breakout with short leads or a 4-pin header. |
| 1 | [TI TPS2051CDBVEVM-636](https://www.ti.com/tool/TPS2051CDBVEVM-636) | Preassembled 500 mA power switch with protection and screw terminals for bench use. |
| 1 | Regulated 5 V USB supply, three outputs, ≥3 A total | Separate outputs for the master, Bluetooth board and power switch. |
| 3 | USB-C data cables | Master UART and two receivers. Match the other ends to the supply and PCs. |
| 1 each | Micro-B data cable and 5 V USB-A power pigtail | Bluetooth board and switch input respectively. Insulate unused wires. |
| 1 | Normally open momentary pushbutton, nominal 12 mm | Tap to cycle. Hold for two seconds to start pairing. |
| 1 set | 2.54 mm headers and sockets, short USB data pair, 22–26 AWG insulated power wire, 3.3 V UART jumpers, heat shrink and prototyping board | Match header genders to the actual boards. Have a multimeter and USB breakout or tester ready. |

For the optional [enclosure](enclosure/README.md), allow PETG, four M3 × 12 mm thread-forming screws, seven narrow cable ties and four adhesive feet.

## Wiring

**Disconnect power before changing leads.** Use the signal labels on your boards. Third-party headers can differ from the [Espressif reference pinout](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html).

![Master signal and power connections](wiring.svg)

| S3 master | Connect to |
|---|---|
| GPIO19 / USB D− and GPIO20 / USB D+ | USB-A D− and D+ respectively. Keep the pair short, twisted together and off long breadboard traces. |
| GPIO17 / UART1 TX | Companion GPIO16 / UART2 RX |
| GPIO18 / UART1 RX | Companion GPIO17 / UART2 TX |
| GPIO6 | Button to ground. Internal pull-up enabled. |
| GND | Companion ground, button return, USB-A ground and switch ground |
| UART USB-C | Setup PC or wall supply |
| Native USB-C | **Leave empty** while the USB-A breakout uses GPIO19/20. |
| GPIO4, 5 and 9–14 | Leave free for a future I²C or SPI display. |

The companion UART uses 3.3 V logic at 921600 baud, 8N1. Keep leads short and antennas clear of metal and wires. On each receiver, use the UART port for setup and the native USB port for everyday use. Connect only one cable at a time.

The status LED defaults to GPIO48. For GPIO38, run `idf.py -C firmware/master -B build/firmware/master menuconfig` from the repository root in an ESP-IDF shell. Set **Wireless KVM → Onboard WS2812 GPIO** to 38 or −1 to disable it. Rebuild with `python scripts/firmware.py --role master`.

### Power checks before connecting peripherals

1. Measure the pigtail voltage and polarity. Unplug it before wiring 5 V and ground to **J1 IN +/−** on the TI board. Connect **J2 OUT +** to USB-A VBUS and **J2 OUT −** to USB-A ground. Tie ground to the master. Never apply 5 V to an ESP GPIO or 3V3 pin.
2. On this **TPS2051C** board, **J3 open** enables the output. A shunt disables it. Check the [TI schematic, figure 1](https://www.ti.com/lit/ug/slvu466b/slvu466b.pdf) if using another variant. With the hub disconnected, verify about 5 V at the breakout when enabled and no power when disabled.
3. Power the hub separately and check its disconnected upstream plug with a USB tester. If it supplies 5 V back toward the master, stop and replace the hub. Keep the supplies’ 5 V rails separate. The hub’s own adapter must power its downstream devices.
4. Use one supply per board. Avoid driving UART lines into an unpowered companion. For setup, replace a board’s wall cable with its PC cable.
5. Connect the hub upstream lead to the breakout. Start with a simple keyboard, then add a mouse. If neither works, test the keyboard alone on the protected breakout. The [S3 USB host](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html) supports low and full speed with limited endpoint resources. Complex receivers and gaming keyboards need individual testing.

Continue with [firmware installation](../docs/desktop-build.md#flash-and-verify) and the [bench checklist](../docs/validation.md#on-hardware).
