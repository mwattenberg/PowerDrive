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
lowest-sensitivity** option in the family. That's a reasonable starting point for a 20 A
continuous / 40 A peak assumption (A-01/A-02) if the external current-to-field conversion (bus
bar or PCB trace geometry) is designed to put full-scale current near the top of this range —
but if the target ends up being a lower-current stepper application, a lower-FS variant
(better sensitivity, worse headroom) may win, per your comment that shunts might suit the
stepper case better for SNR. **This is exactly calc E1/E2/E6 in
[02_design_calculations.md](02_design_calculations.md)** — full-scale range, sensitivity/ADC
mapping, and the accuracy budget — none of which are done yet. Do not treat -AE24E1 as final
until that calculation exists; the datasheet's own family table (7 FS variants) means the part
number itself is likely to change once OQ-01 (actual phase current) is answered.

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
- **15 A rated / 30 A momentary is below A-01, now confirmed at 20 A continuous** (OQ-01
  resolved). This connector under-rates the input as specified — either a higher-current
  connector is needed, or the two power pins need paralleling (check the pin's own current
  path, not just add pins in the netlist), before this is placed in Phase 4. No longer a
  conditional flag — this is a real mismatch to resolve.
- Mechanical life is only 100 cycles — fine for a fixed installation, worth noting if the
  connector will see frequent bench mating during development.
- Confirm which of UART/I²C/CAN the 2 aux pins actually carry — this determines the `comms_io`
  sheet content and whether ESD/common-mode protection is needed right at the connector (an
  exposed external pin pair with no ESD rating stated in this datasheet).

## Output filter inductor + capacitor (per phase, ×4, D-16)

**Superseded the earlier 74477009 (0.47 µH) candidate** — replaced by:

**[Würth Elektronik 744771010](https://www.we-online.com/components/products/datasheet/744771010.pdf)**
— WE-PD SMT Shielded Power Inductor — [datasheet](Datasheets/WE_744771010.pdf)

| Parameter | Value |
|---|---|
| Inductance | 1 µH ±20% (@ 100 kHz/250 mV) |
| DC resistance | 3 mΩ typ / 5 mΩ max |
| Rated current (ΔT=40K, Class C) | **14 A** |
| Performance rated current (ΔT=40K) | 20 A |
| Saturation current @10% ΔL/L | 15.6 A typ |
| Saturation current @30% ΔL/L | 20 A typ |
| Operating voltage | 120 V DC max |
| Package | 12×12×8 mm shielded |

**+ 10 µF filter capacitor** (value only — no manufacturer part chosen yet), 1210 case, per the
user's own realistic-size assessment for that footprint.

**Achieved cutoff: 50.3 kHz** — well below f_sw (100 kHz), well above the ~400–500 Hz motor
fundamental, a defensible compromise given the original 5 kHz target needed an impractical
~1013 µF/phase even at this larger inductance.

⚠️ **This inductor is undersized for continuous 20 A phase current (A-01), not just at an
unconfirmed peak.** Its 14 A thermal rating and 15.6–20 A saturation range sit at or below our
confirmed 20 A continuous operating point — a materially more serious issue than the previous
candidate's peak-current-only concern. DCR loss is also roughly double the previous part's
(1.2–2.0 W/inductor, 4.8–8.0 W board total — new, larger A6 contributor). **Do not proceed to
Phase 4 with this exact part until OQ-20 is resolved**: either a higher-current part in the same
footprint class, or an explicit, quantified acceptance of continuous saturation/thermal
derating (mirroring the DC-link capacitor trade-off in D-17) — this has not been decided, only
flagged. See [02_design_calculations.md](02_design_calculations.md) F1/F2.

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

**Deliberate over-rating (D-17):** 2 caps in parallel (240 µF total) against the Kolar-derived
14.14 A RMS ripple requirement (calc D1) puts each cap at 7.07 A — **2.16× the "cool" tier
rating**, matching your own estimate. Accepted as a lifetime trade-off on the reasoning that
actual duty won't sit at continuous full-current motoring. Self-heating itself is modest (1.25 W/
cap at max ESR) thanks to this part's low ESR — the real open question is **which rating tier
governs**, since that depends on case temperature under self-heating + ambient, which isn't
computable from this datasheet alone (OQ-19). If the hotter 1.03 A tier turns out to apply, the
over-rating is 6.87×, not 2.16× — worth a bench check before this is final.

Also flag: 63 V rated vs. 60 V max bus (D-03) is only 4.8% margin, tight for an electrolytic.
This only verifies ripple-current capability — D2 (bulk capacitance for bus sag / regen energy)
is a separate, still-open check that could independently push the cap count higher.

---

## Not yet selected

Everything else the architecture and calc list call for is still open: TVS diode, SMD fuse,
buck converter IC (48 V → 12 V), the 12 V → 3V3 regulator, ceramic decoupling, gate resistors,
bootstrap diodes/capacitors, the output-filter capacitor, NTC(s), the PSOC™ Control C3 M5's
exact orderable part number, and the Q7 gate-drive method (charge pump IC vs. hot-swap
controller — OQ-16).
