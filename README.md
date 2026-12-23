# PowerDrive

A compact four-leg half-bridge motor drive on a **42 × 53 mm** board (42 mm width matches the NEMA 17 flange), about 15 mm tall including components.
Three legs drive a BLDC/PMSM motor and the fourth acts as a brake chopper. Alternatively, all
four legs drive a 4-phase (2-phase bipolar) stepper. Control runs on an on-board Infineon
PSOC™ Control C3 MCU, and the board appears to a Duet 3 / RepRapFirmware main board as a CAN-FD
expansion driver.

The project was built to evaluate AI-driven PCB design: requirements and calculations,
schematic, layout and simulation were all developed with AI assistance.

![Isometric, top side](docs/images/board_iso.png)

## Key facts

| | |
|---|---|
| Bus | 48 V nominal, 24 V minimum, 60 V absolute maximum |
| Power | 250 W continuous (5 A RMS per phase at 48 V). Design target up to 500 W at 48 V, which needs adequate cooling and is not yet validated |
| Phase current | 5 A RMS continuous rating. Designed for up to 10 A RMS and 20 A peak (short), pending thermal testing |
| Power stage | 4 identical half-bridges, Infineon OptiMOS FETs (40 V fitted for the 24 V target; other voltages are BOM variants, see the `design_variants` schematic sheet), junction-isolated gate drivers, switching around 100 kHz (adjustable) |
| Current sensing | One TMR sensor per leg |
| Input protection | Infineon XDP720 digital eFuse (inrush, OC, UV/OV) as the high-side disconnect, plus TVS |
| Output filter | Per-phase LC (2.2 µH + 10 µF) |
| Aux supply | 48 V → 5 V buck, then 3V3 buck; logic-level design, no 12 V rail |
| Interfaces | CAN FD (TLE9371 transceiver), UART/I²C option, USB-C, SPI magnetic angle sensor (TLI49012) |
| Protection | OCP, OVP, UVLO, OTP with a hardware fault latch that does not depend on firmware |
| Size | 42 × 53 mm board, 1.6 mm thick; about 15 mm overall height (11.7 mm above the bottom layer, 1.8 mm below the top layer) |
| PCB | 4 layers (In1 = Vdrive under the switches, In2 = GND return); power parts on top, MCU and sensors on the bottom |

Full requirements and the reasoning behind each decision are in [`Design/`](Design/README.md).

## Schematic

[**PowerDrive_schematic.pdf**](docs/PowerDrive_schematic.pdf) is the full hierarchical schematic
(top sheet, power input, phase legs, MCU, aux supply, encoder, USB).

## Board renderings

| Top (F.Cu: FETs, drivers, sensors) | Bottom (B.Cu: MCU, connectors, bulk caps) |
|---|---|
| ![Top](docs/images/board_top.png) | ![Bottom](docs/images/board_bottom.png) |

| Side (bottom layer facing up) | Isometric, bottom |
|---|---|
| ![Side](docs/images/board_side.png) | ![Isometric bottom](docs/images/board_iso_bottom.png) |

Dimensions are annotated on the renders; heights are measured from the 3D models. Renders are made with `kicad-cli pcb render` from `PowerDrive.kicad_pcb`.

## Repository layout

| Path | Contents |
|---|---|
| `PowerDrive.kicad_pro`, `*.kicad_sch`, `PowerDrive.kicad_pcb` | KiCad project (root sheet plus `power_input`, `phase_leg`, `mcu`, `aux_supply`, `encoder`, `usb`) |
| `Library/` | Project symbols, footprints and 3D models |
| `Output/` | Gerbers, drill files, BOM and JLCPCB assembly files |
| `Design/` | Requirements, architecture, calculations, part selection, firmware notes |
| `Firmware/PowerDrive/` | ModusToolbox firmware for the PSOC Control C3; see [`BRINGUP_STATUS.md`](Firmware/PowerDrive/BRINGUP_STATUS.md) for the current bench status |
| `docs/` | Schematic PDF and board renderings used in this README |

## Status

Rev 1 boards are built and in bench bring-up. LEDs, EEPROM, the crystal, the current sensors and
the eFuse work; several items are still open (Vdrive sense, FET temperature sensor, USB,
encoder). Details and next-revision notes are in
[`Firmware/PowerDrive/BRINGUP_STATUS.md`](Firmware/PowerDrive/BRINGUP_STATUS.md) and
[`Design/05_rev2_notes.md`](Design/05_rev2_notes.md).
