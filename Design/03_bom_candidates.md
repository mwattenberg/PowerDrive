# PowerDrive — BOM Candidates (Phase 3)

**Status: in progress.** First real parts selected against the Phase 1 architecture. None of
these are final until the Phase 2 calculations confirm the ratings hold with margin — treat
this as "what we'd place if we started laying out the schematic today," not a signed-off BOM.

Datasheets are stored alongside this file in [`Datasheets/`](Datasheets/).

---

## Input disconnect / eFuse (D-09, D-33) — LOCKED IN

**[Infineon XDP720](https://www.infineon.com/assets/row/public/documents/30/49/infineon-xdp720-001-datasheet-en.pdf)**
— 20 A Digital eFuse — [datasheet](Datasheets/XDP720.pdf) — **supersedes the discrete Q7
FET + charge-pump approach** (ISC025N08NM5LF2, preserved below for history)

| Parameter | Value |
|---|---|
| VIN / VDD_VIN range | 7–80 V |
| Max continuous output current | 20 A |
| R_DS(on), typ / max | 3 / 3.7 mΩ |
| Quiescent current (VDD_VIN, FET on, telemetry on) | 7.4–9.5 mA |
| Programmable protections | Input UV/OV (primary + secondary), on-chip OVIN (up to 85 V), output UV, OC + severe OC, thermal |
| Fault response | Auto-retry or latch-off (programmable) |
| Telemetry | V/I/P/E via PMBus, 12-bit ADCs, ±0.5–3% accuracy |
| Interface | PMBus v1.3, up to 1 MHz |
| Package | PG-LIQFN-23, 6×5 mm |

One IC replaces the discrete FET, its gate-drive/charge-pump circuit, the analog inrush-ramp
approach, and a meaningful chunk of the board-level OCP/OVP/UVLO/OTP logic that would otherwise
live in `housekeeping` — a genuine architecture simplification (D-33), not just a part swap.

**Current margin resolved (D-30):** power is derated to 250 W at the 24 V minimum bus, so the
DC-link current ceiling is 10.42 A across the whole bus range — **48% headroom against this
part's 20 A rating**, comfortable everywhere, not just at nominal.

**Also open:** reverse-polarity blocking behavior of the internal FET isn't confirmed from the
pages reviewed (OQ-11 revisited); which board-level protections in the requirements table are
now redundant vs. still needed as a second layer (OQ-30); PMBus needs its own MCU SCB channel
(OQ-31); and the default OC/UV/OV thresholds (44 A OC default, for instance) need reprogramming
to match our actual currents (OQ-32).

<details>
<summary>Superseded: discrete Q7 approach (ISC025N08NM5LF2 + charge pump)</summary>

**[Infineon ISC025N08NM5LF2](https://www.infineon.com/part/ISC025N08NM5LF2)** — OptiMOS™ 5
Linear FET 2 — [datasheet](Datasheets/ISC025N08NM5LF2.pdf)

| Parameter | Value |
|---|---|
| V_DS | 80 V |
| R_DS(on), max | 2.55 mΩ |
| I_D (continuous) | 198 A |
| I(V_DS=40 V, t_p=10 ms) | 6.5 A — this was the SOA-relevant rating for the inrush ramp, not I_D |
| Package | PG-TDSON-8 FL |

Was purpose-built for this job ("hot-swap, e-fuse" is the datasheet's own headline application)
and SOA-optimized for sustained linear-region operation — the XDP720 does the same job with an
integrated, digitally-controlled approach instead, per D-33.

</details>

## Half-bridge switching FETs (all 4 legs) — LOCKED IN

**[Infineon IQE036N08NM6SC](https://www.infineon.com/assets/row/public/documents/24/49/infineon-iqe036n08nm6sc-datasheet-en.pdf)**
— OptiMOS™ 6, 80 V, dual-side-cooled **PG-WHSON-8 (3.3×3.3 mm)** —
[datasheet](Datasheets/IQE036N08NM6SC.pdf) — **D-29, locked in**, chosen for board area

| Parameter | Value |
|---|---|
| V_DS | 80 V |
| R_DS(on), typ / max (VGS=10 V, ID=30 A) | 3.1 / 3.6 mΩ |
| I_D | 118 A |
| Q_oss | 57 nC |
| Q_G total (0–10 V), typ / max | 30 / 38 nC |
| Q_gd (Miller), typ / max | 6.8 / 10.2 nC |
| V_plateau | 4.9 V |
| R_G (internal), typ | 1.0 Ω |
| Q_rr (1000 A/µs) | 173 nC |
| Package | PG-WHSON-8, dual-side cooled, 3.3×3.3 mm |

Supersedes the earlier **ISC016N08NM8SC** (5×6 mm PG-WSON-8, 1.64 mΩ max) — that part's numbers
are preserved in git history. Chosen specifically for footprint under NEMA17 area pressure
(D-27): ~30% of the previous part's area, saving 153 mm² across 8 FETs
([board_area_budget.py](Calculations/board_area_budget.py)).

**Trade-off, quantified and accepted:** R_DS(on) is ~2.2× higher, but board conduction loss
(calc A1, re-run with this part's own R_DS(on)-vs-Tj curve, not a borrowed shape) is still only
**2.34 W typ / 2.71 W max at 125 °C** — up from 1.08/1.23 W, but small enough in absolute terms
to confirm the "FETs aren't the bottleneck" read that justified the swap.

**Non-obvious consequence, re-run in full rather than assumed:** this part's much smaller gate
charge (Q_G 30 nC vs. 76 nC) **changed the gate resistor from 2.4 Ω to 8.2 Ω** (calc B1/B2) and
roughly **halved gate-drive loss** (558 mW → 259 mW board total, calc A5) — a FET footprint swap
that a schematic-level "just drop in the new part" pass would have missed re-deriving.

**Still open, unchanged by the FET swap:** 80 V device against a 60 V bus leaves the
switching-node overshoot budget (A8) at roughly 20 V margin — carry as a hard Phase 2 checkpoint.
Soft-recovery body diode (A3/A4), 175 °C rated.

## Gate driver (all 4 legs)

**[Infineon 2EDL8024G3C](https://www.infineon.com/part/2EDL8024G3C)** — EiceDRIVER™ 2EDL8x2x
family, 120 V Boot, Junction-Isolated High-Side/Low-Side Gate Driver —
[datasheet](Datasheets/2EDL8024G3C_2EDL8x2x-family.pdf) (covers the whole 2EDL8x2x family;
2EDL8024G3C = independent inputs, 4 A variant, PG-VSON-10 package)

| Parameter | Value |
|---|---|
| Bootstrap voltage | 120 V on-chip bootstrap diode |
| Source current | 4 A (both high-side and low-side) |
| Peak pull-down | 5 A high-side / 6 A low-side |
| Supply range (VDD) | 8–17 V |
| Input type | Independent (G024 variant) — not differential; no inherent shoot-through protection at the driver level, so dead time (B3) is entirely the MCU's job with this variant |
| Propagation delay matching | < 6 ns |
| UVLO | VDD and VHB (bootstrap) both monitored |
| Package | PG-VSON-10-4 |

This is a **bootstrap** (junction-isolated) part — the "cheaper alternative to galvanic
isolation" per D-05 — not a charge pump. Confirms the architecture's B4 concern (bootstrap
capacitor sizing and minimum-duty/refresh constraint) is real and must be run per leg.

**Note on variant choice:** the family also offers 802x/812x with differential input and
built-in shoot-through protection. We picked the independent-input 8024 variant — worth
confirming that's deliberate (simpler, more MCU-dependent dead time) versus 8124 (differential,
driver-enforced shoot-through protection) before this is locked in Phase 4. This is exactly the
open question already logged as "dead-time source" in [01_architecture.md](01_architecture.md)
§7.

## Current sensor (per phase, ×4)

**[Infineon TLI5572-AE04E1-E0001](https://www.infineon.com/part/TLI5572-AE04E1-E0001)** — XENSIV™
cost-optimized miniature TMR current sensor — [datasheet](Datasheets/TLI5572-AE24E1-E0001.pdf)
(covers the whole TLx5572 family; -AE04E1 = full-scale 6 mT at 5 V / 4 mT at 3.3 V, 340 mV/mT at 3.3 V)

| Parameter | Value |
|---|---|
| Full scale (FS) | 6 mT at V_DD = 5 V, 4 mT at V_DD = 3.3 V |
| Sensitivity error over temperature | ±2.7 % typical |
| Offset error over temperature | ±120 µT typical (−5…85 °C: ±80 µT) |
| Bandwidth | 1 MHz minimum |
| Response time | 140.4 ns |
| Noise | up to 8.1 µT_RMS to 1 MHz bandwidth |
| Supply | 5 V or 3.3 V |
| Package | PG-SOT23-6-4 |

**Sensor choice for the stepper build: -AE04E1.** It is the most sensitive variant: at the
calculated 0.20 mT/A (rev 2 copper) it gives ~68 mV/A (~12 mA per 12-bit count) and covers about ±19 A. The
higher-current BLDC build uses -AE06E1 (see `design_variants.kicad_sch`). Pinout: exactly one
RSVD pin must be grounded (pin 2 here). The AOUT filter is 100 Ω + 220 pF, within the
datasheet's output load range. The 0.20 mT/A is calculated, not measured: the scale must be
calibrated. Range, ADC mapping and accuracy: calc E1/E2/E6 in `02_design_calculations.md`.

## Input connector

**[XT30PW(2+2)-M.G.B](https://de.aliexpress.com/item/1005008255764206.html)** (Amass /
Changzhou Amass Elec, right-angle male PCB header, gold-plated) —
[datasheet](Datasheets/XT30PW_2+2-M.G.B.pdf) (manufacturer spec sheet, Chinese; LCSC part
C19268030). Identified from the user-supplied AliExpress listing and product photo — confirmed
as the genuine Amass part, not a generic clone, via the matching LCSC/JLCPCB listing.

| Parameter | Value |
|---|---|
| Rated voltage | 500 V DC (UL1977) |
| Rated current | 15 A (UL1977) |
| Momentary current | 30 A, 1 min, ΔT < 80 °C |
| Temperature rise | < 60 °C at 15 A, 4 h |
| Contact resistance | 1.20 mΩ |
| Insulation resistance | 2000 MΩ |
| Creepage | 1.5 mm |
| Mating/unmating force | 1.2–3.5 kgf |
| Mechanical life | 100 cycles |
| Ingress protection | IP40 |
| Operating temperature | −20 °C to 120 °C |
| Solder tail height | 1.9 mm |
| Housing / contact | PA66 (UL94-V0) / QSn4-4-4, hard gold plating |
| Compliance | RoHS 2.0 |

Recommended wire-gauge current derating (manufacturer table, at the two stated temperature
rises): AWG16 → 20 A/25 A, AWG18 → 15 A/20 A, AWG20 → 10 A/15 A — applies to the mating wire,
not the PCB pin, but confirms the pin itself isn't the limiting element at 15 A.

Intended use here: the 2 power pins carry `VBUS_RAW`/`PGND` at the input, the 2 auxiliary pins
carry a 2-wire interface — UART, I²C, or CAN (all three fit in 2 signal + shared GND, per your
note) — presumably for a companion/debug link riding on the same connector as the power input.

**Flags before Phase 4:**
- **Resolved (D-30):** the real comparison is DC-link input current, not phase current. With
  power derated to 250 W at the 24 V minimum bus, there's one 10.42 A current ceiling across the
  whole bus range — **31% headroom against the 15 A rating, comfortable everywhere.**
- Mechanical life is only 100 cycles — fine for a fixed installation, worth noting if the
  connector will see frequent bench mating during development.
- Confirm which of UART/I²C/CAN the 2 aux pins actually carry — this determines the `comms_io`
  sheet content and whether ESD/common-mode protection is needed right at the connector (an
  exposed external pin pair with no ESD rating stated in this datasheet).

## Phase output connector (J1)

**[JST B4P-VH](https://www.jst-mfg.com/product/pdf/eng/eVH.pdf)** — 4-position vertical
through-hole header, 3.96 mm pitch, friction lock. Replaces the Würth WR-TBL 3137 screw terminal
691313710004 (5.00 mm pitch, 22 × 12 mm body), which overhung the board edge. Footprint
`PowerDrive:JST_VH_B4P-VH_1x04_P3.96mm_Vertical` (KiCad stock pad layout, project 3D model
`Library/JST-VH-4P.step`). Pins 1–4 = phase A–D `PHASE_OUT`.

**Flags before Phase 4:**
- Current rating: VH is about 10 A per contact (from memory, not yet checked against the JST
  datasheet), which equals the 10 A RMS continuous phase current (OQ-01) with no margin, and the
  20 A peak exceeds it. Confirm the rating at the chosen wire gauge, ambient temperature and with all
  4 contacts loaded.
- Pitch drops from 5.00 to 3.96 mm, so neighbouring phase conductors sit closer near the connector.
  Check TMR sensor crosstalk from adjacent phases as part of calc E1.

## Output filter inductor + capacitor (per phase, ×4, D-16)

**History:** 74477009 (0.47 µH) → 744771010 (1 µH, resolved F2 at the 10 A/20 A operating point,
D-20) → **current candidate, chosen specifically for board area (D-27):**

**[Würth Elektronik 7443340220](https://www.we-online.com/components/products/datasheet/7443340220.pdf)**
— WE-HCC SMT High Current Cube Inductor — [datasheet](Datasheets/WE_7443340220.pdf)

| Parameter | Value | vs. 744771010 (1 µH) |
|---|---|---|
| Inductance | 2.2 µH ±20% (@ 100 kHz/10 mA) | up from 1 µH |
| DC resistance | 5.3 mΩ typ / 5.6 mΩ max | up from 3/5 mΩ |
| Performance rated current (ΔT=40K) | 14.8 A | down from 20 A |
| Saturation current @10% ΔL/L | 11.3 A typ | down from 15.6 A |
| Saturation current @30% ΔL/L | 12.9 A typ | down from 20 A |
| Operating voltage | 120 V DC max | same |
| **Footprint** | **8.4×7.2 mm** | **down from 12×12 mm (~60 mm² vs. 144 mm²)** |

**+ 10 µF filter capacitor** (value only, 1210 case).

**Why this part:** saves **334 mm² across the 4 legs** — bigger than the FET package swap
(153 mm²) — and is the difference between the NEMA17 layout being uncomfortably tight
(67–93% of usable area with the previous inductor) and having real margin (55–67%). Achieved
cutoff also improves slightly, to 33.9 kHz.

⚠️ **Real cost, not a free upgrade — not yet decided (OQ-28).** At the same 10 A continuous /
20 A peak operating point that made the 744771010 work:
- Continuous-current saturation margin shrinks from 36% to **12%** — this part runs close to
  first-noticeable saturation in *normal* operation, not just at peak.
- The 20 A peak now **exceeds this part's entire characterized saturation range** (12.9 A is the
  30%-droop point, the datasheet's own limit) — the 744771010 landed exactly on that boundary
  and was an accepted transient trade-off (D-20); this part goes past it into territory the
  datasheet simply doesn't quantify.

Board-area pressure (D-27) is real, but this specific fix trades away most of the current margin
D-20 was built around. See [02_design_calculations.md](02_design_calculations.md) F1/F2 and
[Calculations/board_area_budget.py](Calculations/board_area_budget.py) for the full numbers —
this needs an explicit decision, not a default acceptance.

## DC-link bulk capacitor (×2, D-17)

**[Panasonic OS-CON 63SXE120M](https://mediap.industry.panasonic.eu/assets/imported/industrial.panasonic.com/cdbs/www-data/pdf/AAB8000/AAB8000C262.pdf)**
— SXE series conductive polymer aluminum solid capacitor —
[datasheet](Datasheets/Panasonic_OSCON_AAB8000C262.pdf)

| Parameter | Value |
|---|---|
| Capacitance | 120 µF ±20% |
| Rated voltage | 63 V |
| ESR | 25 mΩ max (100–300 kHz, 20 °C) |
| Ripple current, "allowable" (case ≤105 °C) | 3.28 A rms |
| Ripple current, "hot" (105 °C < case ≤125 °C) | 1.03 A rms |
| Frequency correction @ 100–500 kHz | ×1 (no derating) |
| Package | F13, ⌀10×13 mm radial |

⚠️ **Datasheet banner: "This series is not a recommended product. Not recommended for new
design."** Real obsolescence/sourcing risk — acceptable for a prototype/workflow build, not for
production (OQ-09).

**Over-rating (D-17), now much smaller after D-20:** 2 caps in parallel (240 µF total) against
the Kolar-derived ripple requirement (calc D1) — at the revised A-01 = 10 A continuous, that's
7.07 A total / **3.54 A per cap, only 1.08× the "cool" tier rating** (down from 2.16× at the
original 20 A figure). Self-heating is now just 0.31 W/cap. The open question — **which rating
tier governs** — remains (OQ-19, depends on case temperature under self-heating + ambient, not
computable from this datasheet alone), but the trade-off itself has shrunk a lot: even the
"hot" 1.03 A tier is only 3.43× over now, versus 6.87× before.

Also flag: 63 V rated vs. 60 V max bus (D-03) is only 4.8% margin, tight for an electrolytic.
This only verifies ripple-current capability — D2 (bulk capacitance for bus sag / regen energy)
is a separate, still-open check that could independently push the cap count higher.

## Position sensor (D-24)

**[Infineon TLI49012-E0001](https://www.infineon.com/part/TLI49012-E0001)** — XENSIV™ magnetic
angle sensor — [datasheet](Datasheets/TLI49012-E0001.pdf)

| Parameter | Value |
|---|---|
| Resolution | Up to 16-bit absolute angle |
| Interfaces | SPI, ABZ (encoder), UVW (hall-switch), PWM — **SPI selected** per your note |
| Accuracy | End-of-Shaft: 0.1°; Out-of-Shaft: 0.3° |
| Latency | <2 µs, supports up to 238,000 rpm/s dynamics |
| Calibration | On-device SysCal (continuous compensation for assembly tolerance) |
| Temperature range | −40 °C to +125 °C |
| Package | PG-VSON-8-2, 3×3×0.9 mm |

Datasheet explicitly lists "Drones and Gimbal," "Robotics, 3D printer & servo drives," and BLDC
motor applications among its target uses — a direct fit. Per D-25, mounted on the board's bottom
side, implying End-of-Shaft positioning (0.1° accuracy tier) — confirm this matches the actual
NEMA17 shaft/mounting geometry once drawn (OQ-23). ABZ/UVW/PWM pins are available on the part
but not planned for use here — note as DNP in the schematic rather than leaving them floating.

### Encoder magnet

**Disc, 3 mm diameter × 1.5 mm high, NdFeB, diametrically magnetised.** Most small disc magnets are
sold axially magnetised; those do not work for this sensor. Supplier and grade are still open.

Small on purpose: the TMR current sensors are 15–22 mm away and also measure this field (C11 in
`04_firmware_duet_can.md`). The price is a short working distance. Calculated for B_r = 1.2 T, distance
from the magnet face to the **sensing element** (inside the package, so the visible air gap is smaller):

| Distance | Field | TLI49012 range |
|---|---|---|
| 1.0 mm | 90 mT | normal (30–120 mT) |
| 1.5 mm | 56 mT | normal |
| 2.0 mm | 36 mT | normal, little margin for heat and tolerance |
| 2.5 mm | 24 mT | extended (20–30 mT), additional angle error up to 0.3° |
| 3.0 mm | 16 mT | too weak |

**Target 1.0–1.5 mm, maximum 2.0 mm.** This only works if the magnet faces the encoder directly, not
through the board. The rev 2 layout has the encoder on `F.Cu`, while D-25 says bottom side: confirm
that the `F.Cu` side faces the motor shaft (OQ-26).

---

## MCU

**PSOC™ Control C3 M5, 64-pin package (E-LQFP-64 or VQFN-64)** —
[datasheet](Datasheets/Infineon_PSOC_Control_C3_M5_datasheet.pdf) — exact orderable part number
(P5xD vs. M5xD variant, package suffix) not yet chosen.

**Revised from 48-pin (D-34).** The original 48-pin pick was a raw pin-*count* check (29 of 39
usable pins) that didn't verify the *specific* pins against the real alternate-function table.
Building the library symbol surfaced two real conflicts on the 48-pin package:

- **P3.0–P3.3 and P5.0–P5.3 aren't bonded out at all on 48-pin** — only on 64-/80-pin. The
  architecture doc's angle-sensor SPI (P3.x) and CAN/UART/I²C (P5.x) assignments assumed pins
  that don't physically exist on that package.
- The only 48-pin-available CAN location (P6.2/P6.3) collides with `FAULT_HW`
  (`cpuss.fault[0]`), which is *also* only routable to P6.3 — populating CAN would have silently
  disabled the hardware PWM-trip path.

**64-pin resolves both:** P5.0–P5.3 are bonded out separately (pins 27–30), so CAN/UART/I²C no
longer need P6.x at all, leaving `FAULT_HW` on P6.3 uncontested. The angle-sensor SPI moves to
`scb2` on P7.0–P7.3 (pins 36–39, all otherwise unused) instead of the nonexistent P3.x.

| Parameter | Value (64-pin package) |
|---|---|
| Core | Arm Cortex-M33, up to 180 MHz, FPU + DSP |
| GPIO / dedicated analog | up to 39 GPIO / 16 dedicated analog (per E-LQFP-64/VQFN-64 pinout) |
| PWM | 16×16-bit + 4×32-bit TCPWM, up to 80 ps HRPWM resolution |
| ADC | 12-bit, 12 Msps SAR, up to 16 channels idle-sampled |
| Comparators | 5×, <10 ns, built-in 10-bit DAC (HPPASS) — candidate for the OQ-10 fast OCP path |
| Comms | Up to 2× CAN FD, up to 6× SCB (I²C/UART/SPI) |
| USB | **None** — corrects an earlier assumption; see D-23 |

**Board-area consequence, checked and found benign:** LQFP-64/VQFN-64 is physically larger than
the 48-pin package (~10×10 mm vs. 7×7 mm), but the MCU lives on the board's bottom side (D-25)
alongside the angle sensor, not in the top-side area under D-27's pressure
([board_area_budget.py](Calculations/board_area_budget.py) doesn't include the MCU at all) — no
rework needed on the NEMA17 top-side layout numbers.

Real MCU pin assignments (64-pin), superseding the 48-pin table in
[01_architecture.md](01_architecture.md) §4.4: see that section for the full per-signal mapping.

## CAN transceiver (D-32, populated only if CAN is the chosen Amass aux-pin protocol)

**[Infineon TLE9371VLE](https://www.infineon.com/cms/en/product/transceivers/automotive-transceivers/can-transceivers/tle9371vle/)**
— CAN FD signal improvement transceiver — [datasheet](Datasheets/TLE9371VLE.pdf)

| Parameter | Value |
|---|---|
| Standards | ISO 11898-2:2024, SAE J2284-4/-5 |
| Data rate | Up to 8 Mbit/s (CAN FD) |
| Isolation | **None** — direct transceiver between MCU CAN FD peripheral and bus, per user's choice (D-32) |
| ESD | ±8 kV HBM |
| Protections | Overtemperature, bus short-circuit (to GND/battery/VCC/VIO), TxD timeout |
| Standby | Low quiescent current, wake-on-bus-activity |
| Package | PG-TSON-8 |

Straightforward, well-specified part for the job — no open flags beyond the general "no
isolation" design choice already captured in D-32 (acceptable per the user; would need revisiting
if the CAN bus in the field has a different ground reference than this board).

## Aux buck converter (D-36) — LOCKED IN

> Supersedes D-35 (TI LM5013 + Würth 7447789222). The LM5013 datasheet and calc history stay in
> `Datasheets/` and git for reference.

**[Infineon TDF10A01BG](https://www.infineon.com/assets/row/public/documents/24/49/infineon-tdf10a01-preliminary-datasheet-en.pdf)**
— 100 V, 1 A synchronous constant-frequency buck (preliminary datasheet V1.0, 2026-06-11)

| Parameter | Value |
|---|---|
| Input voltage range | 4.2–100 V |
| Output current | 1 A continuous; peak limit 1.35/1.50/1.65 A, valley limit 1.6 A typ |
| Control | Peak-current mode, constant frequency, internal compensation |
| FB reference | **0.8 V ±1 %** (0.792–0.808 V) |
| Switching frequency | 8 presets 200 kHz–2.25 MHz via RT/MODE; board uses 127 kΩ → 750 kHz, PFM |
| Min on / off time | 60 ns max / 80 ns typ |
| Package | PG-VSON-8-5 (`PowerDrive:VSON-8-5_4x4mm`) |

Board values: R6/R7 = 27k/5.1k → 5.04 V (D-37; was 33k/2.2k → 12.8 V), C7 (BST) = 100 nF, C8 (VCC) = 10 µF, output 3× 10 µF 25 V.
See C3 in [02_design_calculations.md](02_design_calculations.md) and
[Calculations/aux_buck.py](Calculations/aux_buck.py).

**Inductor: Würth 744053101** — WE-TPC 5828 shielded, 100 µH. 450 mA I_sat, 480 mΩ DCR max (from
the DigiKey listing; the Würth datasheet isn't in `Datasheets/` yet). Not stocked at JLCPCB — hand
solder or source separately.

At the provisional 150 mA design point the worst-case peak inductor current is 217 mA (52 %
headroom). Input caps: C5/C6 100 nF + C108 4.7 µF 100 V 1206. **Open (OQ-33):** C8 sizing, and L1 saturating
under an output short.

## Not yet selected

Everything else the architecture and calc list call for is still open: TVS diode, SMD fuse,
the 3V3 buck's ferrite bead and damping parts (L7 is chosen, D-38), ceramic decoupling,
gate resistors, bootstrap diodes/capacitors, the output-filter capacitor, NTC(s), the PSOC™
Control C3 M5's exact orderable part number, the USB-C connector footprint (D-23, provisioned
but DNP — no USB on the M5), and ESD protection at both the Amass aux pins and the USB-C
connector.
