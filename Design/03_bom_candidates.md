# PowerDrive — BOM Candidates (Phase 3)

**Status: in progress.** First real parts selected against the Phase 1 architecture. None of
these are final until the Phase 2 calculations confirm the ratings hold with margin — treat
this as "what we'd place if we started laying out the schematic today," not a signed-off BOM.

Datasheets are stored alongside this file in [`Datasheets/`](Datasheets/).

---

## Q7 — input disconnect FET (D-09)

**[Infineon ISC025N08NM5LF2](https://www.infineon.com/part/ISC025N08NM5LF2)** — OptiMOS™ 5
Linear FET 2 — [datasheet](Datasheets/ISC025N08NM5LF2.pdf)

| Parameter | Value |
|---|---|
| V_DS | 80 V |
| R_DS(on), max | 2.55 mΩ |
| I_D (continuous) | 198 A |
| I(V_DS=40 V, t_p=10 ms) | 6.5 A — **this is the SOA-relevant rating for the inrush ramp, not I_D** |
| Package | PG-TDSON-8 FL |

Purpose-built for exactly this job — "hot-swap, e-fuse" is the datasheet's own headline
application. The linear-FET family is explicitly SOA-optimized (as opposed to a normal switching
FET, which is not characterized for sustained linear-region operation), which matters directly
for D10 (Q7 inrush SOA).

**Flag for Phase 2 (D9/D10/A8):** 80 V rating against a 60 V max bus is only ~20 V of margin.
Since Q7 sits ahead of the bulk bank rather than switching at 100 kHz, it doesn't see the
switching-node overshoot that A8 worries about for the half-bridge FETs — its overvoltage
exposure is closer to line transients (D8, TVS clamp level) than switching ringing. Still,
confirm the TVS clamp voltage leaves headroom under 80 V once D8 is computed.

## Half-bridge switching FETs (all 4 legs)

**[Infineon ISC016N08NM8SC](https://www.infineon.com/part/ISC016N08NM8SC)** — OptiMOS™ 8
Power-MOSFET, 80 V — [datasheet](Datasheets/ISC016N08NM8SC.pdf)

| Parameter | Value |
|---|---|
| V_DS | 80 V |
| R_DS(on), max | 1.64 mΩ |
| I_D | 269 A |
| Q_oss | 147 nC |
| Q_G (0 V..10 V) | 76 nC |
| Q_rr (100 A/µs) | 162 nC |
| Package | PG-WSON-8, dual-side cooled |

Explicitly optimized for motor drives and synchronous rectification, soft-recovery body diode
(relevant to A3/A4 — dead-time and reverse-recovery losses), 175 °C rated, dual-side cooling for
low junction-to-top thermal resistance — relevant to A7 given the no-heatsink assumption (A-03).

**Flag, same as Q7:** 80 V device against a 60 V bus leaves the switching-node overshoot budget
(A8) at roughly 20 V. This is tighter than the datasheet's own "80 V" headline suggests once
ringing is added — carry this as a hard checkpoint in Phase 2, not an afterthought. If A8 (loop
inductance / overshoot estimate) comes back over ~15 V, either the gate resistor (B2) needs to
slow down turn-off, snubbing needs adding, or a 100 V-class part is needed instead.

Q_G at 76 nC (0–10 V) feeds directly into calc A5 (gate-drive loss) and B1 (driver current
requirement) — 8 FETs (2 per leg × 4 legs) at 100 kHz.

### Footprint alternative under consideration: Infineon IQE036N08NM6SC

**[IQE036N08NM6SC](https://www.infineon.com/assets/row/public/documents/24/49/infineon-iqe036n08nm6sc-datasheet-en.pdf)**
— OptiMOS™ 6, 80 V, dual-side-cooled **PG-WHSON-8 (3×3 mm)** —
[datasheet](Datasheets/IQE036N08NM6SC.pdf)

| Parameter | ISC016N08NM8SC (current) | IQE036N08NM6SC (candidate) |
|---|---|---|
| Package footprint | 5×6 mm (PG-WSON-8) | **3.3×3.3 mm (PG-WHSON-8)** — ~30% of the area |
| R_DS(on), max | 1.64 mΩ | 3.6 mΩ (**~2.2× higher**) |
| Q_G (0–10 V) | 76 nC | 30 nC (lower — helps A5/B1) |
| Q_oss | 147 nC | 57 nC |
| Q_rr (100 A/µs) | 162 nC | 30 nC |
| I_D | 269 A | 118 A (still far above our A-01/A-02) |

**Board area (calc: [Calculations/board_area_budget.py](Calculations/board_area_budget.py)):**
switching to this part saves ~153 mm² across 8 FETs — real, but the output-filter inductors
(576 mm² across 4, ~45% of the usable NEMA17 area on their own) remain the dominant constraint
either way. Raw-footprint headroom against the strict 42.3 mm NEMA17 board: **94 mm² with the
current FET, 247 mm² with this candidate** — both "fit" on paper, but this is footprint only (no
courtyards/routing channels/creepage), so treat the 94 mm² case as effectively too tight for a
real layout.

**Conduction-loss trade-off, rough estimate** (borrowing the current part's R_DS(on)-vs-Tj
*shape* from calc A1, since this part's own curve hasn't been pulled — a real re-run is needed if
this part is chosen): at 125 °C, ~2.2× the RDS(on) gives roughly **2.4 W board conduction loss
at max-spec vs. 1.2 W today** — still small in absolute terms (confirms your own read that FETs
aren't the bottleneck), a reasonable trade for a ~3× smaller footprint. **Not yet a final
decision** — re-run A1 with this part's real datasheet curve before locking it in.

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

**[Infineon TLI5572-AE24E1-E0001](https://www.infineon.com/part/TLI5572-AE24E1-E0001)** — XENSIV™
cost-optimized miniature TMR current sensor — [datasheet](Datasheets/TLI5572-AE24E1-E0001.pdf)
(covers the whole TLx5572 family; -AE24E1 = full-scale 41 mT at 5 V / 25 mT at 3.3 V)

| Parameter | Value |
|---|---|
| Full scale (FS) | 41 mT at V_DD = 5 V, 25 mT at V_DD = 3.3 V |
| Sensitivity error over temperature | ±2.7 % typical |
| Offset error over temperature | ±150 µT typical |
| Bandwidth | 1 MHz minimum |
| Response time | 140.4 ns |
| Noise | up to 8.1 µT_RMS to 1 MHz bandwidth |
| Supply | 5 V or 3.3 V |
| Package | PG-SOT23-6-4 |

**Open per your note — this is not yet a locked decision.** The family spans FS = 4 mT
(AE04E1) to 41 mT (AE24E1); the -AE24E1 variant picked here is the **highest full-scale /
lowest-sensitivity** option in the family. **A-01/A-02 have since been revised down to 10 A
continuous / 20 A peak** (D-20, from the original 20 A/40 A) — the highest-FS variant is now
even less likely to be the right pick than before; a mid-range FS variant probably suits the
lower current better, at the cost of re-running the current-to-field geometry sizing. **This is
exactly calc E1/E2/E6** — full-scale range, sensitivity/ADC mapping, and the accuracy budget —
still none of which are done. Do not treat -AE24E1 as final; the family's 7 FS variants make the
exact part number likely to change once E1 is actually computed against the revised current.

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
- **15 A rated / 30 A momentary vs. current requirements — much more comfortable now that A-01
  is revised to 10 A continuous / 20 A peak (D-20, down from 20 A/40 A),** but note this
  connector carries the **DC-link input current**, not a single phase's current directly — those
  are different quantities (input current ≈ total output power / V_bus / efficiency, generally
  well under any one phase's RMS figure for a healthy 3-phase inverter). That total-input-current
  number hasn't actually been calculated yet — comparing this connector's rating straight against
  A-01/A-02 was always an approximation. Worth a real calc before Phase 4, though the revised
  per-phase figures make it very likely this connector is now adequate.
- Mechanical life is only 100 cycles — fine for a fixed installation, worth noting if the
  connector will see frequent bench mating during development.
- Confirm which of UART/I²C/CAN the 2 aux pins actually carry — this determines the `comms_io`
  sheet content and whether ESD/common-mode protection is needed right at the connector (an
  exposed external pin pair with no ESD rating stated in this datasheet).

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

---

## MCU

**PSOC™ Control C3 M5, 48-pin package (E-LQFP-48 or VQFN-48)** —
[datasheet](Datasheets/Infineon_PSOC_Control_C3_M5_datasheet.pdf) — exact orderable part number
(P5xD vs. M5xD variant, package suffix) not yet chosen.

| Parameter | Value (48-pin package) |
|---|---|
| Core | Arm Cortex-M33, up to 180 MHz, FPU + DSP |
| GPIO / dedicated analog | 29 / 10 (39 total usable pins) |
| PWM | 16×16-bit + 4×32-bit TCPWM, up to 80 ps HRPWM resolution |
| ADC | 12-bit, 12 Msps SAR, up to 16 channels idle-sampled |
| Comparators | 5×, <10 ns, built-in 10-bit DAC (HPPASS) — candidate for the OQ-10 fast OCP path |
| Comms | Up to 2× CAN FD, up to 6× SCB (I²C/UART/SPI) |
| USB | **None** — corrects an earlier assumption; see D-23 |

**Pin budget check (the reason for this whole exercise): fits comfortably.** 21 GPIO + 8 analog
= 29 of the 39 usable pins, 8 GPIO / 2 analog spare — see the full breakdown in
[01_architecture.md](01_architecture.md) §4.4. **48-pin is sufficient; no need for 64- or 80-pin**,
confirmed against real alternate-function data rather than a rough guess. One real routing
nuance found: CAN and UART share one MCU pin pair (P5.2/P5.3), but I²C needs a different pair
(P5.0/P5.1) — affects how flexible the Amass connector's 3-protocol option (D-22) really is in
hardware; not yet resolved.

## Not yet selected

Everything else the architecture and calc list call for is still open: TVS diode, SMD fuse,
buck converter IC (48 V → 12 V), the 12 V → 3V3 regulator, ceramic decoupling, gate resistors,
bootstrap diodes/capacitors, the output-filter capacitor, NTC(s), the PSOC™ Control C3 M5's
exact orderable part number, the Q7 gate-drive method (charge pump IC vs. hot-swap controller —
OQ-16), the USB-C connector footprint (D-23, provisioned but DNP — no USB on the M5), CAN
transceiver (populated only if that protocol is chosen for the Amass aux pins — D-22), and ESD
protection at both the Amass aux pins and the USB-C
connector.
