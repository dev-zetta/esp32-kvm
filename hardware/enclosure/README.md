# Master enclosure prototype

[OpenSCAD source](master.scad) · [Tray STL](tray.stl) · [Lid STL](lid.stl) · [Wiring](../BOM.md#wiring)

**Measure before printing.** The assembled case is 190 × 96 × 38.4 mm. The cutouts and board sizes are estimates. Physical fit, printing and thermal tests are still open.

Face the four cable exits toward you. The tray holds these modules from left to right.

| Module | Estimated PCB width × depth |
|---|---|
| S3 master, USB connectors facing front | 28 × 66 mm |
| USB-A breakout, socket facing front | 23 × 26 mm |
| ESP32-DevKitC-32E, Micro-B facing front | 28 × 55 mm |
| TI TPS2051CDBVEVM-636 | 57.2 × 56.6 mm |

Keep the hub, mains adapter and receivers outside. Only low-voltage wiring enters the case.

## Fit the modules

1. Measure each board, solder tails and connector overhang. Edit `s3`, `usb_a`, `classic` and `power` in `master.scad`. Each list gives center X, front edge Y, width, depth and strap positions from the board’s front edge, in millimeters. The origin is the case’s outside front-left corner.
2. Face the antennas toward the rear, clear of metal, wires and ties. Check the two rails under each board. Raise `rail_h` above 3.2 mm if pins or solder joints could touch the floor.
3. Check clearance with cables plugged in. Each `exits` entry sets center X, opening width and sill height above the outside base. Allow space for plug bodies, bends and strain relief. Keep the USB data pair short.
4. Set `button_d` for the switch barrel. The default 12.4 mm hole allows 0.4 mm clearance. Check the nut and terminals. Move `led_xy` above the LED or set `led_hole_d` to zero.
5. The lid ships without an LCD opening. To add one, enable `lcd_enabled` and adjust `lcd_window`, `lcd_pitch`, `lcd_hole_d` and `lcd_xy`. Check the vents and space for the PCB, backlight, spacers and cable.

## Print and check

In OpenSCAD, set `part` to `preview` for the footprints or `assembled` to inspect the lid. Export each piece separately. From this directory, run

```sh
openscad -D 'part="tray"' -o custom-tray.stl master.scad
openscad -D 'part="lid"' -o custom-lid.stl master.scad
```

- Print a thin floor section and a corner test first. Tune the 2.55 mm pilot holes for your filament and screws. Pilot depth is 13 mm.
- Slice both pieces flat, in their supplied orientation. Start with PETG, a 0.4 mm nozzle, 0.2 mm layers and four walls. Check that the tie slots and screw holes stay clear.
- With power disconnected, secure the boards with seven narrow nylon ties. Keep tie heads inside and clear of components. Use four adhesive feet at least 3 mm high so tie loops clear the desk. Anchor cable jackets for strain relief.
- Fit the switch with insulated leads and a removable connector. Check for pin contact or trapped wires. Test on the open bench first. Close the lid with four round-head M3 × 12 mm thread-forming screws for plastic. Avoid overtightening.
- Compare radio range, USB hot-plug behavior and temperature with the lid on and off.

## Digital verification

OpenSCAD WebAssembly 0.0.4 rendered the tray and both lid configurations as simple solids. Each exported part had one connected shell, paired edges with opposite winding, positive volume and no zero-area faces. The default tray has 1,652 triangles and the lid has 5,412. Repeat the checks after changing dimensions.
