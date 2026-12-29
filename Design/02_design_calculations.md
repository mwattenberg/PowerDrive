# PowerDrive — Design Calculations (Phase 2)

**Status: scoped, not computed.** This document is the *complete list* of numbers that must
exist before Phase 3 (part selection) and Phase 4 (schematic). None are calculated yet — every
one depends on OQ-01 (actual phase current), which is still open. See
[00_requirements.md](00_requirements.md).

Each calculation, when done, must state: inputs and their source, formula, result, and **margin
against the worst case**. A nominal number with no margin is not a finished calculation.

Non-trivial calculations get a Python script in this folder (`calc_<topic>.py`) so results are
reproducible when an input changes. Results are written back into this document.

---

## A. Power stage

| # | Calculation | Why | Depends on | Status |
|---|---|---|---|---|
| A1 | **Conduction losses** per FET — I²·RDS(on) at hot junction (RDS(on) rises ~1.5–1.8× at 125 °C) | Sets FET choice and package | A-01, FET candidate | ☑ |
| A2 | **Switching losses** — turn-on/turn-off energy at 48 V, at f_sw = 100 kHz | Often dominant at 100 kHz | Gate drive current, Q_g, Q_gd | ☑ |
| A3 | **Body-diode / dead-time losses** — V_SD · I · t_dead · f_sw | Grows with dead time; couples to B3 | Dead time, A-01 | ☐ |
| A4 | **Reverse-recovery loss** in the complementary FET (Q_rr at the actual di/dt) | Can dominate hard-switched half-bridges | Q_rr, di/dt from B2 | ☐ |
| A5 | **Gate-drive loss** — Q_g · V_gs · f_sw, per FET; where it dissipates (driver vs. gate resistor) | Feeds the aux power budget (C) and driver thermal limit | Q_g, f_sw | ☑ |
| A6 | **Total loss per leg and per board**, and resulting efficiency | The headline number | A1–A5 | ◐ (partial — [Calculations/loss_summary.py](Calculations/loss_summary.py), missing Q7/A3/A4/aux buck) |
| A7 | **Thermal**: junction temperature at worst case, θ_JA / copper area / heatsink requirement | Decides whether the design is even feasible without cooling | A6, A-03, OQ-03 | ☐ |
| A8 | **FET voltage margin** — 60 V bus + switching-node overshoot vs. 100 V rating | Ringing can easily add 20–30 V | Loop inductance estimate | ☐ |
| A9 | **Current rating check** — package, bond wire, and PCB copper (trace/plane width, copper weight) | Board-level, not just FET-level | A-01, A-02 | ☐ |

### A1 result (final FET: IQE036N08NM6SC) — [Calculations/power_stage.py](Calculations/power_stage.py)

**FET locked in (D-29):** IQE036N08NM6SC, 3.3×3.3 mm PG-WHSON-8, chosen for board area — supersedes
the earlier ISC016N08NM8SC figures. At the confirmed 10 A RMS continuous (A-01), with both
switches actively gated (synchronous rectification, not diode freewheeling):

$$I_{switch,rms} = \frac{I_{phase,rms}}{\sqrt{2}} = 7.07\text{ A}$$

independent of modulation index or power factor (derivation in the script). RDS(on) temperature
scaling now uses **this part's own** Diagram 9 curve (normalized R_DS(on) vs. Tj), not a
borrowed shape from a different FET:

| Tj | RDS(on) typ | P per FET (typ) | P per FET (max-spec) |
|---|---|---|---|
| 25 °C | 3.10 mΩ | 0.155 W | 0.180 W |
| 100 °C | 5.11 mΩ | 0.256 W | 0.297 W |
| **125 °C** | **5.84 mΩ** | **0.292 W** | **0.339 W** |
| 175 °C (max Tj) | 7.29 mΩ | 0.364 W | 0.423 W |

At 125 °C: **0.58 W/leg, 2.34 W board typ** (2.71 W max-spec) — up from 1.08 W/1.23 W with the
previous FET (RDS(on) is ~2.2× higher), but still small in absolute terms: confirms the
"conduction loss isn't the bottleneck" read that justified locking this part in for its
footprint (OQ-21, resolved). **Conduction loss only** — A2 (switching), A3 (dead-time/body-diode),
A4 (reverse recovery) are still open, so this is not yet A6. Assumes all 4 legs run the same
profile as legs A–C (valid for stepper mode); leg D under BLDC brake-chopper duty needs its own
pass (calc group G, also informed by D-26 — off-board resistor, bidirectional-supply regen).

### A2 result — [Calculations/switching_loss.py](Calculations/switching_loss.py)

Model: $E_{on} = \tfrac12 V_{bus} I \, t_{on}$, $E_{off} = \tfrac12 V_{bus} I \, t_{off}$ — the
standard linear-ramp overlap-energy approximation. Datasheet delay times ($t_{d(on)}$,
$t_{d(off)}$) are excluded on purpose: no simultaneous V×I overlap occurs during those, they
matter for dead time (B3) not switching energy. Per the user's instruction, uses a flat
**10 A** for every switching event (not duty/instant-weighted across the sinusoidal phase
current) — a reasonable single-number estimate, not a cycle-integrated one.

**Critical methodology point:** the datasheet's own $t_r$/$t_f$ (2.3 ns / 4.0 ns) were measured
at $R_{g,ext}=1.6\,\Omega$ — a fast bench condition, not this design's actual gate circuit.
Using those numbers directly would have been **wrong**: this design's B2-sized 8.2 Ω gate
resistor (chosen for a controlled 5 V/ns dV/dt, not for speed) gives transition times **derived
self-consistently from that same 8.2 Ω**, not copied from the datasheet:

| | Our actual gate circuit (Rg=8.2 Ω) | Datasheet fast-bench (Rg=1.6 Ω) |
|---|---|---|
| Turn-on transition | 9.8 ns | 2.3 ns |
| Turn-off transition | ~13.3 ns | 4.0 ns |

Using the datasheet numbers directly would have understated switching loss by **~3.7×** for
this design — a direct, quantified cost of the B2 gate-resistor choice.

| | HS | LS |
|---|---|---|
| E_on | 2.35 µJ | 2.35 µJ |
| E_off | 3.23 µJ | 3.18 µJ |
| **P_sw per FET** | **557 mW** | **552 mW** |

**Board total (A2): 4.44 W** — roughly **2× the conduction loss (A1, 2.34 W)**, confirming the
"switching loss likely dominates at 100 kHz" expectation flagged back in the critical-path notes.
Does not include A3 (dead-time/body-diode) or A4 (reverse recovery) — both still need a dead-time
value (B3, open).

### A6 result (partial) — [Calculations/loss_summary.py](Calculations/loss_summary.py)

Consolidated board-level loss breakdown at 10 A RMS, everything computed so far:

| Component | Mechanism | Board total |
|---|---|---|
| Half-bridge FETs (×8) | Conduction (A1) | 2.33 W |
| | Switching (A2) | 4.44 W |
| | Internal gate R (A5) | 0.03 W |
| Gate driver ICs (×4) | Gate-drive delivery (A5) | 0.02 W |
| External gate resistors (×8) | Rg dissipation (A5) | 0.24 W |
| Output filter inductors (×4) | DCR (F2) | 2.12 W |
| DC-link bulk capacitors (×2) | ESR (D1/D3) | 0.62 W |
| MCU LDO | Dissipation (C4) | 0.26 W |
| Input eFuse (XDP720, D-33) | Conduction @500 W (D9) | 0.60 W |
| Aux 48 V→12 V buck | Conversion loss, 80% eff. (C3) | 0.23 W |
| **Total, computed contributors** | | **10.90 W** |

At the D-30 power target, 10.90 W of *known* loss against 500 W input is a ~97.8% efficiency
floor — real efficiency will be a little lower once the remaining items below land.

**Not yet computed** — still a floor, not a complete A6: A3/A4 (need a dead-time value, B3
open), output filter capacitor ESR (no part chosen), current sensor supply current (expected
small), housekeeping/comms/LED loads on +12 V and +3V3 (C1 incomplete — the aux buck loss above
will grow once these land), Q7's own RDS(on)-vs-Tj curve (borrowed shape used, see D9 result),
fuse/TVS/protection comparators (expected negligible).

## B. Gate drive

| # | Calculation | Why | Status |
|---|---|---|---|
| B1 | **Gate driver source/sink current** required for the target switching time | ☑ |
| B2 | **Gate resistor sizing** (separate on/off values) — sets dV/dt and di/dt, trades switching loss against EMI and overshoot | ☑ |
| B3 | **Dead time** — from worst-case turn-off delay + driver propagation mismatch; shoot-through margin | ☐ |
| B4 | **Bootstrap capacitor sizing** and the resulting **maximum on-time / minimum refresh duty** — the classic junction-isolated-driver constraint (D-05) | ☐ |
| B5 | **Bootstrap diode** — reverse recovery, voltage rating, forward drop vs. bootstrap rail droop | ☐ |
| B6 | **Miller-induced false turn-on check** — C_gd/C_gs ratio, gate pull-down impedance, whether a negative-off or active-Miller-clamp driver is needed | ☐ |
| B7 | **Driver power dissipation** — gate charge power plus quiescent, against package limit | ☐ |
| B8 | **Driver UVLO vs. +12 V rail tolerance**, including the bootstrap rail at maximum duty | ☐ |

### B1/B2/A5 result — [Calculations/gate_drive.py](Calculations/gate_drive.py)

Single external gate resistor per FET (matches the 2EDL8x2x datasheet's own reference
topology — no separate on/off split network), sized on the half-bridge FET's typical Qgd for a
5 V/ns turn-on target at the 48 V nominal bus.

**Re-run in full for the locked-in IQE036N08NM6SC (D-29)** — its much smaller gate charge (vs.
the original ISC016N08NM8SC) changes the resistor value materially, not just a scaled number:

| | HS | LS |
|---|---|---|
| Gate resistor | **8.2 Ω** (E24, from 8.02 Ω raw) — up from 2.4 Ω with the original FET | **8.2 Ω** |
| Achieved turn-on dV/dt | 4.9 V/ns (typ Qgd) / 3.3 V/ns (max Qgd) | 4.9 V/ns (typ Qgd) / 3.3 V/ns (max Qgd) |
| Achieved turn-off dV/dt | 3.6 V/ns | 3.6 V/ns |
| Required I_miller | 0.71 A — well inside the driver's 4 A source / 5–6 A sink peak rating (B1: large margin) | |

Gate-drive power loss (typ Qg = 30 nC; max Qg = 38 nC), 8 FETs total:

| | Per FET (typ) | Board total (typ) | Board total (max Qg) |
|---|---|---|---|
| Driver (4 ICs) | ~2.6 mW avg | **20.5 mW** | ~26 mW |
| External Rg (8x) | ~29.8 mW avg | **238.5 mW** | ~303 mW |
| FET-internal R_G (feeds A1, not a driver loss) | ~3.6 mW avg | 29.1 mW | ~37 mW |
| **Driver + Rg total** | | **258.9 mW** | ~329 mW |

Roughly **half** the previous FET's gate-drive loss (558 mW → 259 mW) — smaller gate charge more
than offsets the higher gate resistor value. Per driver IC: 5.1 mW → +0.3 °C junction rise,
negligible. B7 (driver quiescent dissipation) and B8 (UVLO margin) are still open.

**+12 V (VDrv) rail, preview for C2:** 24.0 mA typ / 30.4 mA max from gate-charge current alone
across 8 FETs (down from 60.8/79.2 mA) — small next to the driver's own quiescent+operating
current (≤23.2 mA reference, 4 ICs × 2 rails at the datasheet's 500 kHz test point). Not a
complete C1/C2 — excludes every other +12 V load.

**Open before this is final:** V_BUS_NOM=48 V is used for the dV/dt target; re-run if OQ-01 or
the bus operating point changes. R_ext values are raw E24 nearest-fit — no derating/tolerance
sweep yet. Turn-off is faster than turn-on here (asymmetric driver pull-down), which helps
shoot-through margin (B3) but hasn't been checked against EMI (F1).

## C. Auxiliary power

| # | Calculation | Why | Status |
|---|---|---|---|
| C1 | **Total auxiliary current budget** per rail (+12 V, +5 V, +3V3, +3V3A), itemized by consumer, with worst-case simultaneity | ☐ (still incomplete — see C3 result for what's itemized so far) |
| C2 | Gate-drive current contribution to +12 V (from A5, ×8 FETs at f_sw) — usually the largest +12 V load | ☑ (24 mA typ — see gate_drive.py; smaller than expected, not actually the largest known +12 V load) |
| C3 | **48 V → 12 V buck** dimensioning: inductor, output caps, input caps, feedback network, and its own losses; must survive 60 V input | ☑ (TDF10A01BG + Würth 744053101, D-36 — see result below; VCC cap / L1 short-circuit rating open, OQ-33) |
| C4 | **12 V → 3V3** stage (no 5 V rail, D-14; **superseded by D-37/D-38: the stage is now a 5 V → 3V3 buck, U17**): LDO vs. buck decision from the dissipation at C1's current — an LDO drops 8.7 V, so this hinges entirely on the 3V3 load | ☑ (MCU only — see result below; other +3V3 loads not yet itemized) |
| C5 | **+3V3A LC filter** (D-14): corner frequency vs. the noise being rejected, **DC drop at the analog load**, and the filter's own resonance/damping. If the drop is non-negligible it must be reconciled with the sensor's ratiometric reference (E2) | ☐ |
| C4b | **5 V demand check** (OQ-15) — confirm nothing on the board or at the connectors needs 5 V now that the rail is gone | ☐ |
| C6 | **Start-up sequencing / power-good** — that rails come up in an order that never enables a gate driver into an undefined MCU state | ☐ |
| C7 | **Aux supply behaviour at minimum bus (A-04) and during a bus sag** | ☐ |
| C8 | **Q7 charge-pump supply** — which rail it runs from and its current draw, added to C1. Note the aux supply is fed from `VBUS_RAW` (ahead of Q7), so it is alive before Q7 turns on — confirm the start-up order actually works in that direction | ☐ |

### C4 result (MCU only) — [Calculations/aux_supply.py](Calculations/aux_supply.py)

*Historical (12 V design, superseded by D-37/D-38: U17 is now a 5 V → 3.3 V buck, so the LDO dissipation below no longer applies).*

MCU (PSOC C3 M5) load on `+3V3` confirmed at **100 mW**. LDO from `+12V`:

| | Value |
|---|---|
| I_out (MCU load) | 30.3 mA |
| V_drop across LDO | 8.7 V |
| **P_loss (LDO)** | **263.6 mW** |
| P_in (from +12V) | 363.6 mW |
| Efficiency | 27.5 % |
| I_in contribution to +12V (C2 preview) | 8.3 mA |

264 mW is trivial to dissipate (any small SOT-23 LDO handles it), so despite the poor
percentage efficiency the LDO choice over a buck is justified **at this load**. This is the MCU
line item only — housekeeping, comms_io, and pull-up loads on `+3V3` haven't been itemized yet
(C1). Re-run once they are; if total `+3V3` load grows into the multi-hundred-mA range, revisit
buck vs. LDO — the *absolute* dissipation, not just the efficiency percentage, is what would
force that reconsideration.

### C2/C3 result (loss only) — [Calculations/input_stage_losses.py](Calculations/input_stage_losses.py)

+12 V rail load itemized so far: gate-charge current (C2, 24 mA typ — smaller than expected,
not actually the dominant +12 V load), MCU LDO input current (8.3 mA — wait, the LDO's own input
current is 30.3 mA, see C4 above), and the gate driver's own quiescent/operating current
(reference only, 23.2 mA — 4 ICs × 2 rails at the datasheet's 500 kHz test point, likely
conservative for our 100 kHz). Total known load ≈ **77.5 mA at +12 V**.

At the user-directed **80% buck efficiency (D-31), one number inclusive of the buck's own
quiescent draw**:

| | Value |
|---|---|
| P_out (+12V, known load) | 930 mW |
| P_in (from `VBUS_RAW`) | 1162 mW |
| **P_loss (buck)** | **232 mW** |

**This is a floor, not C1.** Housekeeping comparators/logic, status LEDs, and comms transceivers
aren't itemized yet — the buck's real loss will grow once C1 closes. Component-level sizing
is in the C3 result below; this result is loss-only.

### C3 result (component sizing, TDF10A01BG + Würth 744053101) — [Calculations/aux_buck.py](Calculations/aux_buck.py)

**D-36 (supersedes D-35):** [Infineon TDF10A01BG](https://www.infineon.com/assets/row/public/documents/24/49/infineon-tdf10a01-preliminary-datasheet-en.pdf)
(100 V, 1 A, synchronous, constant-frequency peak-current-mode, internal compensation, PG-VSON-8-5)
+ Würth 744053101 (WE-TPC 5828, 100 µH; 450 mA I_sat / 480 mΩ DCR max from the DigiKey listing —
Würth datasheet not yet in `Datasheets/`). Synchronous, so no freewheeling Schottky; internally
compensated, so no ripple-injection network.

**Correction (2026-11-22):** the schematic still carried the LM5013's 453k/49.9k divider, sized for
a 1.2 V reference. The TDF10A01's reference is **0.8 V ±1 %**, so that divider gave **8.06 V**. Its
BST cap was also the LM5013's 2.2 nF instead of the datasheet's 0.1 µF. Both fixed.

| Part | Value | Basis |
|---|---|---|
| R5 (RT/MODE) | 127 kΩ | Preset: **750 kHz, PFM** (diode emulation, sleep below ~100 mA). Presets are discrete — keep the exact E96 value |
| R6 / R7 (FB) | ~~33 kΩ / 2.2 kΩ → 12.8 V~~ **27 kΩ / 5.1 kΩ** (D-37) | V_OUT = 0.8 V × (1 + R6/R7) = **5.04 V** (4.99–5.09 V over reference tolerance). Single +5 V aux rail, logic-level gate drive |
| C7 (BST–SW) | 100 nF 100 V 0603 | Datasheet: 0.1 µF |
| C8 (VCC) | 1 µF 25 V X5R 0402 | Datasheet: "Decouple with a 1 µF ceramic capacitor"; changed from 10 µF to match (also the same part as C13/C17/C54/C110) |
| C9, C11, C70 (out) | 3× 22 µF 25 V X5R 0805 | Datasheet: loop stable "even with large values of output capacitance"; same part as C38/C67, so one 0805 value on the board |
| C5, C6, C108 (in) | 2× 100 nF 100 V 0603 + 4.7 µF 100 V 1206 | C108 added to match the 4.7 µF at VIN in the datasheet application circuits |

Output OVP / PGOOD-high threshold is 110 % → 14.1 V. FB bias (±50 nA) error through 33 kΩ is
< 2 mV. Divider current 0.36 mA.

**Duty limits:** t_on = 284 ns at 60 V and t_off = 622 ns at 24 V, against 60 ns / 80 ns minimums — no
frequency fold-back anywhere in the 24–60 V range.

**Ripple/peak current at the provisional 150 mA design point** (C1 still incomplete):

| Bus | Ripple ΔI_L | Peak I_L |
|---|---|---|
| 24 V (min) | 79.6 mA | 189.8 mA |
| 48 V (nom) | 125.2 mA | 212.6 mA |
| 60 V (max) | 134.3 mA | 217.1 mA |

Worst-case peak 217 mA leaves 52 % headroom to L1's 450 mA I_sat; the load can grow to ~383 mA
before the peak reaches I_sat. **Flag (OQ-33):** the IC's 1.5 A peak / 1.6 A valley current limit is
far above L1's I_sat, so an output short saturates L1 before the IC limits.

### +3V3 low-noise post-filter (U17) — [Calculations/aux_3v3_postfilter.py](Calculations/aux_3v3_postfilter.py)

Second-stage ferrite-bead filter on the 5 V → 3.3 V buck (chain: 48 V → 5 V U2 → 3.3 V U17), after TI's low-noise buck design
(TPS543620 example, Würth 74279221100 bead + 47 µF / 50 mΩ damping leg). Added 2026-11-24.

```
SW ─ L7 4.7µH ─ 3V3_BUCK (C67, C68 2×22µF; R114/R115 FB senses here) ─ FB1 74279221100 ─ +3.3V
                                                  (R28 50 mΩ + C12 47 µF damping leg; C38, C39 2×22µF)
```

| Change | Why |
|---|---|
| **U17 RT/MODE: GND → R26 27.4k = 1 MHz FCCM** (was 550 kHz PFM) | In PFM, U17 sleeps/bursts below ~100 mA (the whole +3V3 load), putting ripple at low, load-dependent frequencies that a 13 nH bead can't reach and its ~200 kHz peak could amplify. FCCM keeps the ripple at a fixed 1 MHz. Costs some light-load efficiency (tens of mW). |
| **FB divider senses before the bead** (net `3V3_BUCK`) | TDF10A01 is internally compensated, so TI's 6 dB loop-gain cut (C_RAMP) for a sense point after the bead isn't available. DC error is 3 mΩ × 0.1 A = 0.3 mV. |
| FB1 Würth 74279221100 (1206, 10.5 A, ~13 nH, 3 mΩ) | The same part TI characterised |
| R28 50 mΩ + C12 47 µF (damping leg) | Cuts the bead/cap resonance from +11 dB to +6 dB at ~200 kHz; nothing switches there in FCCM |

**L7 resized to 4.7 µH (2026-12-14, D-38).** The old 22 µH (Sunlord SWPA4030S, 3.0 mm tall) was
oversized for the load and too tall: the bottom side sits about 3 mm from the motor housing, which is
used as a thermal mass, so parts there are limited to 2 mm (2.5 mm at most). Now Würth WE-LQS 4018
(74404042047, 4.0 × 4.0 × 1.8 mm, 4.7 µH, 1.7 A rated current, saturation current still to be confirmed
from the Würth datasheet).

Ripple, ΔI = V_OUT (1 − V_OUT/V_IN) / (L · f), at V_OUT = 3.3 V, f = 1 MHz (FCCM):

| V_IN | Duty | Volt-seconds | ΔI (4.7 µH) | ΔI (22 µH, old) |
|---|---|---|---|---|
| 4.5 V | 73 % | 0.88 V·µs | 0.19 A | 0.04 A |
| 5.0 V | 66 % | 1.12 V·µs | 0.24 A | 0.05 A |
| 5.5 V | 60 % | 1.32 V·µs | 0.28 A | 0.06 A |

At an assumed +3V3 load of 0.1 to 0.2 A the peak inductor current is about 0.35 A, far below the IC's
1.5 A limit and the inductor's rating. In FCCM the current dips to about −0.14 A at light load, inside
the −0.3 A peak / −0.6 A reverse limits. Output ripple is about 4 mV peak-to-peak on 2 × 22 µF, which
FB1 then attenuates by about 27 dB at 1 MHz. 10 µH would halve the ripple at the cost of DC resistance
(4025 version 744040431 00A: 89 mΩ, 1.04 A saturation, 2.5 mm tall). The datasheet gives no inductor
selection rule; its only 3.3 V example (12 V in) uses 22 µH. **Open:** confirm L7's saturation current,
and check load transient and output ripple on the bench. L7's footprint is `PowerDrive:L_Wurth_WE-LQS-4018`
(Würth library rev26b; pads 1.5 × 3.6 mm at ±1.525 mm, body 4.0 × 3.7 × 1.8 mm).

Attenuation `+3.3V / 3V3_BUCK` (DC-biased caps, ~3 µF downstream MCU decoupling): **−27 dB at
1 MHz, −40 dB at 2 MHz, ≈ −40 dB at 5–20 MHz**.

**`+3.3VA` branch (MCU sheet).** L2 is Sunlord GZ1608D601TF (JLC C1002: 600 Ω at 100 MHz, 200 mA,
450 mΩ DCR). Its DCR damps the L2/C21 resonance by itself: about +2 dB near 70 kHz, assuming
0.5–2 µH low-frequency bead inductance. That gives about −40 dB at 1 MHz, so about −65 to −70 dB
total from the buck's switch node to VDDA. The `+3.3VA` load is about 45 mA worst case (4× TLI5572
at 8 mA max, plus the 13 mA ADC), so L2 drops about 20 mV DC.

**Ratiometric chain (2026-11-24).** The TLI5572 sensors are ratiometric, with offset and
sensitivity specified in %VDD, and they run from `+3.3VA`. VAREF_EXT (U5 pin 81) had been left
**unconnected** with a no-connect flag. It is now tied to VDDA (`+3.3VA`), as the PSOC datasheet
allows, with C47 100 nF + C54 1 µF at the pin. The ADC reference and the sensor supply are now one
rail, so supply noise and drift, including L2's 20 mV drop, cancel to first order. Don't fit a
precision reference here: it would break that cancellation. C46 100 nF was added at VDDA pins 82/83,
because the datasheet calls for 4.7 µF + 0.1 µF and only C21 was fitted. Layout: put C46 at pins
82/83 and C47/C54 at pin 81, and route `+3.3VA` to the four phase-leg sensors over solid ground,
away from the switching loops.

**Open:** LCSC numbers for FB1, R28 (50 mΩ 1 % 0603), C12 (47 µF 10 V 1206) and R26 (27.4k 1 %);
`aux_buck.py`'s preset table lacks the GND/VCC = 550 kHz entries. Layout: keep FB1 and the
damping leg tight, and return C12/C38/C39 to the same ground as C67/C68.

## D. DC-link / input

| # | Calculation | Why | Status |
|---|---|---|---|
| D1 | **DC-link RMS ripple current** from the modulation scheme and phase current — this, not capacitance, is what selects electrolytics | ☑ |
| D2 | **Bulk capacitance** for bus sag during load steps and for regen energy absorption | ☐ |
| D3 | **Electrolytic selection**: ESR, ripple-current rating at 100 kHz and at temperature, self-heating, **lifetime at the operating temperature** | ◐ (ESR-loss check done; real part selection still open) |
| D4 | **Ceramic decoupling split**: per-leg local ceramics vs. central bulk; commutation-loop inductance target | ☐ |
| D5 | **LC resonance with the supply cable inductance** and whether a damping network is required (a very common 48 V-drive oscillation) | ☐ |
| D6 | **Inrush energy** — ½·C·V² into the bulk bank at hot-plug and at each Q7 turn-on, and the peak current if Q7 switched instantly | ☐ |
| D7 | **Reverse-polarity protection** — device drop and dissipation at full current. A single high-side Q7 cannot block reverse polarity; if required, back-to-back FETs double the conduction loss and D9 must be recomputed (OQ-11) | ☐ |
| D8 | **TVS selection** — clamping voltage below the 60 V device limit *with margin*, standoff above the 48 V bus, peak pulse energy from load dump or contactor opening; coordination with the fuse | ☐ |
| D9 | **Q7 conduction loss** — carries the full DC-link current, so RDS(on) adds straight to the loss budget and to A6/A7 | ☑ |
| D10 | **Q7 inrush SOA** — the gate-ramp turn-on is a linear-region event: peak power, duration, and the device's transient SOA curve at 48 V (and at 60 V worst case). **This is the calculation that most often kills a FET-disconnect design**, high- or low-side | ☐ |
| D11 | **Q7 gate drive and ramp rate** — charge-pump output voltage and current (must sustain V_GS above `VBUS_RAW` at 100 % duty, at 60 V input), the gate resistor/capacitor that sets the precharge ramp, and the turn-off speed for emergency off (fast off vs. inductive kick from the supply cable) — OQ-16 | ☐ |
| D12 | **Q7 off-state** — V_DS when open (up to 60 V), body-diode orientation, and what `VBUS` decays to; also the charge pump's start-up behaviour before the gate is up | ☐ |
| D13 | **SMD fuse selection** — I²t coordination so the fuse clears *after* the semiconductor protections have had their chance but *before* anything catches fire; rating vs. A-01, breaking capacity vs. source (OQ-07, OQ-14) | ☐ |
| D14 | **Protection coordination on the input** — the order in which fuse, TVS, OCP and Q7 respond, on one timeline | ☐ |

### D9 result (updated for D-30 revision + D-33) — [Calculations/input_stage_losses.py](Calculations/input_stage_losses.py)

Unlocked by **D-30 (power target)** — the DC-link input current is a different quantity from
per-phase current, and needed a power ceiling to compute. **D-30 was refined**: the power target
is derated at low bus voltage (500 W at 48 V nominal, 250 W at 24 V minimum bus, A-04), not flat
— and this **resolves OQ-29 cleanly**:

$$I_{bus} = \frac{500}{48} = \frac{250}{24} = 10.417\text{ A} \quad \text{— one ceiling across the entire bus voltage range}$$

No separate, worse min-bus stress case exists — the earlier 20.83 A figure (from an initial flat
500 W-everywhere reading) is gone.

**Superseded:** the discrete Q7 FET (ISC025N08NM5LF2) is replaced by the **XDP720 digital eFuse
(D-33)** — RDS(on) 3.0 mΩ typ / 3.7 mΩ max, using a **borrowed approximate multiplier shape**
(~1.85× at 125 °C) since this preliminary datasheet doesn't give its own RDS(on)-vs-Tj curve.

| | At 10.42 A (the one operating point that applies) |
|---|---|
| P_eFuse, typ | **0.60 W** |
| P_eFuse, max-spec | 0.74 W |

**Both margin checks are now comfortable at every bus voltage, not just nominal:** eFuse 48%
headroom against its 20 A rating; input connector 31% headroom against its 15 A rating. The
earlier flags (eFuse 4% over, connector 39% over at a min-bus stress case) are resolved, not
just deferred — that stress case doesn't exist under the revised power target.

### D1/D3 result (updated for D-20) — [Calculations/dc_link.py](Calculations/dc_link.py), [Calculations/input_capacitors.py](Calculations/input_capacitors.py)

Source: [Kolar & Round, "Analytical calculation of the RMS current stress on the DC-link
capacitor of voltage-PWM converter systems," IEE Proc. 2006](Datasheets/Kolar_DClink_RMS_current_2006.pdf),
eq. (32) — the paper's own recommended worst-case dimensioning basis for a 3-phase inverter
driving a PM AC machine (BLDC/PMSM) at near-unity power factor:

$$I_{C,rms,1} \simeq \frac{I_{N,rms}}{\sqrt2}$$

Combined figure for the whole 3-phase bridge (legs A–C sharing one DC-link current waveform) —
not a per-leg number. **At the revised A-01 = 10 A RMS** (down from 20 A, D-20):

$$I_{C,rms,1} = 10/\sqrt2 = 7.07\text{ A RMS} \quad (\text{was }14.14\text{ A at the old }20\text{ A figure})$$

**Scope, explicitly not covered by this figure:** leg D in brake-chopper mode (non-sinusoidal,
also now informed by D-26 — off-board resistor, bidirectional-supply regen), 4-phase stepper
mode (different pulse geometry), and any input-rectifier-side ripple (not applicable — no
AC-mains rectifier stage on this board).

**Real part: Panasonic OS-CON 63SXE120M** (25 mΩ max ESR, two-tier ripple-current rating —
3.28 A "cool"/≤105 °C case, 1.03 A "hot"/105–125 °C case; ×1 frequency-correction factor at our
100 kHz):

| N caps | C total | I/cap | vs. 3.28 A "cool" tier | vs. 1.03 A "hot" tier | P/cap (max ESR) |
|---|---|---|---|---|---|
| **2 (your proposal)** | **240 µF** | **3.54 A** | **1.08×** | **3.43×** | **0.31 W** |
| 3 | 360 µF | 2.36 A | 0.72× | 2.29× | 0.14 W |
| 4 | 480 µF | 1.77 A | 0.54× | 1.72× | 0.08 W |

**The current revision effectively de-risks this trade-off.** At the old 20 A figure, N=2 ran at
2.16× the "cool" tier (5 W self-heating with a generic 100 mΩ ESR assumption, 1.25 W with the
real OS-CON's 25 mΩ). At the revised 10 A, N=2 is now only **1.08×** over the "cool" tier —
essentially in-spec if the case stays ≤105 °C, with just 0.31 W/cap self-heating. The "hot" tier
margin (3.43×) is still a real number to watch, but the whole trade-off shrank considerably.

**Still open:** which ripple-current tier actually applies depends on case temperature under
self-heating + ambient — no thermal-resistance figure is given in this datasheet to close that
loop by hand (OQ-19, now a smaller-magnitude concern than before). Also still open: 63 V rated
vs. 60 V max bus is only 4.8% margin (tight for an electrolytic); this only checks ripple current,
not D2 (bulk capacitance for bus sag); and the part's "not recommended for new design" banner —
fine for a prototype, a real sourcing risk for production (OQ-09).

## E. Current sensing (TMR, D-04)

| # | Calculation | Why | Status |
|---|---|---|---|
| E1 | **Full-scale range** vs. A-02 peak, with headroom for fault currents | ◐ (calculated, see below) |
| E2 | **Sensitivity → ADC full scale** mapping, including ratiometric reference behaviour | ◐ (calculated, see below) |
| E3 | **Bandwidth requirement** — must resolve the current at f_sw and support the current-loop bandwidth | ☐ |
| E4 | **Anti-alias filter** corner vs. ADC sample rate and vs. E3 (these fight each other) | ☐ |
| E5 | **Sample timing relative to PWM** — where in the switching period the ADC triggers to get the average current | ☐ |
| E6 | **Accuracy budget** — offset, drift, non-linearity, and the resulting torque-ripple / current-limit error | ◐ (noise, offset drift and stray field done; gain error open) |
| E7 | **Overcurrent trip path** — response time from real overcurrent to gates off; whether a fast comparator is needed alongside the ADC | ☐ |

### E1/E2/E6 result — [Calculations/current_sense.py](Calculations/current_sense.py)

TLI5572-AE04E1 at 3.3 V with the calculated 0.20 mT/A: 68 mV/A, 11.8 mA per count, linear to about
±19 A. **A stepper uses only 5–10 % of the range, and this is accepted.**

| Peak current | Field | Share of ±4 mT | ADC counts |
|---|---|---|---|
| 1 A | 0.2 mT | 5 % | 84 |
| 1.5 A | 0.3 mT | 7.5 % | 127 |
| 2 A | 0.4 mT | 10 % | 169 |

- **Noise:** 16 mA rms per winding sample (29 mA with the sensor's maximum noise). The current loop
  averages it to about 2–4 mA rms of real current at 1 kHz bandwidth and 4–7 mA at 3 kHz, below 0.5 %
  of 1.5 A. The sensor contributes more than the ADC, so more ADC gain would hardly help; more field
  per amp would.
- **Offset drift:** up to ±120 µT (±0.6 A per leg) from −5 to 85 °C, relative to 25 °C. Zeroing at
  enable removes the static part; the drift while enabled needs tracking (`04_firmware_duet_can.md`
  §12.1).
- **Encoder magnet stray field** (dipole estimate, 3 × 1.5 mm, range covers both possible sensing
  axes): 0.3–0.6 mT at the closest sensor (leg C). Uncorrected, it reads as 0.6–0.9 A in winding 1 and
  0.9–1.2 A in winding 2, once per shaft turn. Corrected in software (C11). About 17 A of range is
  left. A 6 × 2.5 mm magnet would give up to 3.8 mT, nearly the full range.

Still to be measured: field per amp, stray field including the motor's own, and gain error.

## F. Output EMI filter (D-06)

| # | Calculation | Why | Status |
|---|---|---|---|
| F1 | **Filter corner frequency** — high enough above the electrical fundamental and the current-loop bandwidth, low enough to attenuate at f_sw and its harmonics | ◐ (blocked — see result below, 5 kHz target unreachable with the candidate inductor) |
| F2 | **Component ratings** — inductor saturation at A-02 peak, capacitor voltage and dV/dt stress | ◐ (inductor DCR loss + saturation margin done; capacitor voltage/dV/dt not started — no filter cap chosen yet) |
| F3 | **Damping** — an undamped LC on a switched output rings; damping network sizing and its loss | ☐ |
| F4 | **Effect on the control loop** — added phase lag in the current loop, and whether the sense point is before or after the filter | ☐ |
| F5 | **Common-mode path** — whether a CM choke is needed, and Y-capacitor treatment | ☐ |

### F1/F2 result (third iteration) — [Calculations/phase_filter.py](Calculations/phase_filter.py)

**History:** 0.47 µH ([74477009](Datasheets/WE_74477009.pdf)) → 1 µH
([744771010](Datasheets/WE_744771010.pdf), resolved F2 at the revised 10 A/20 A operating point,
D-20) → **2.2 µH ([7443340220](Datasheets/WE_7443340220.pdf), 8.4×7.2 mm), the current
candidate, chosen for board area under NEMA17 pressure (D-27).**

**Achieved cutoff: 33.9 kHz** (was 50.3 kHz at 1 µH) — a mild filter-performance improvement,
closer to the original 5 kHz wish though still not it (~461 µF/phase would be needed to hit 5 kHz
exactly at this L — still impractical). Filter performance is not the issue with this part.

| C | Cutoff (at L = 2.2 µH) |
|---|---|
| 4.7 µF | 49.5 kHz |
| **10 µF (chosen)** | **33.9 kHz** |
| 22 µF | 22.9 kHz |
| 47 µF | 15.7 kHz |
| 100 µF | 10.7 kHz |

**DCR loss:** 530/560 mW typ/max per inductor, 2.12/2.24 W board total — similar order to the
1 µH part's 1.2/2.0 W (slightly higher typ, slightly lower max-spec).

**F2 — a real trade-off re-opened, not resolved.** This part's current ratings are meaningfully
tighter than the 1 µH part's, at the *same* 10 A/20 A operating point:

| Rating | Value | vs. 10 A continuous | vs. 20 A peak |
|---|---|---|---|
| I_RP, performance rated (ΔT=40K) | 14.8 A | 32% headroom | — |
| I_sat @10% ΔL/L | 11.3 A typ | **only 12% margin** (was 36% at 1 µH) | — |
| I_sat @30% ΔL/L | 12.9 A typ | — | **peak exceeds this by 7.1 A** — past the entire characterized range |

Unlike the 1 µH part (which landed exactly on its 30%-droop boundary at 20 A peak — an accepted
transient trade-off), this part goes *past* its characterized saturation range at peak, into
territory the datasheet doesn't quantify at all. Continuous-current margin is also much thinner
(12% vs. 36%) — this part runs close to first-noticeable saturation in *normal* operation, not
just at peak.

**Why it's on the table anyway:** area. See [Calculations/board_area_budget.py](Calculations/board_area_budget.py)
— this inductor saves **334 mm² across 4 legs, more than the FET package swap (153 mm²)**, and
is the difference between a NEMA17 layout that's uncomfortably tight (67–93% of usable area) and
one with real margin (55–67%). **Not yet decided** which way to go — logged as OQ-28, not
resolved here. This is a genuine trade-off between board area and current margin, not a
strictly-better replacement like the FET swap was.

## G. Brake chopper (leg D)

| # | Calculation | Why | Status |
|---|---|---|---|
| G1 | **Regen energy** to dissipate per braking event, and repetition rate (OQ-06) | ☐ |
| G2 | **Brake resistor** value and average/peak power; on- or off-board | ☐ |
| G3 | **Chopper turn-on / turn-off thresholds** with hysteresis, relative to the 60 V limit | ☐ |
| G4 | **Duty and thermal check** on leg D's FET under chopping, which is a different loss profile from motoring | ☐ |

## H. Digital / MCU

| # | Calculation | Why | Status |
|---|---|---|---|
| H1 | **Pin budget** for PSOC C3 M5: 8 PWM + 4 ADC + housekeeping analog + encoder + comms + debug; confirm against a real package | ☐ |
| H2 | **PWM resolution at 100 kHz** from the timer clock — the resolution ceiling this imposes on the current loop | ☐ |
| H3 | **ADC throughput** — 4 phase channels plus housekeeping, sampled every PWM period, sequencer timing | ☐ |
| H4 | **Bus voltage divider** — ratio, ADC input impedance, and dissipation at 60 V | ☐ |
| H5 | **Fault-to-safe-state path** — the hardware trip route that does not require firmware to be alive | ☐ |
| H6 | **Clock**: crystal vs. internal oscillator, accuracy needed for CAN-FD | ☐ |

## I. System-level checks

| # | Check | Status |
|---|---|---|
| I1 | **Overall power budget and efficiency** — input power vs. delivered mechanical power vs. total loss (A6 + C1) | ☐ |
| I2 | **Worst-case operating corner sweep** — max bus, max current, max ambient, min duty, all simultaneously | ☐ |
| I3 | **Fault matrix** — every fault source, its detection path, its response, and the resulting safe state | ☐ |
| I4 | **Creepage/clearance** at 60 V (modest, but the motor connector and any exposed terminals still need a stated rule) | ☐ |
| I5 | **Connector ratings** — motor and supply connectors at A-01/A-02, including contact resistance heating | ☐ |
| I6 | **Conducted-emission estimate** and input filter concept (depends on OQ-08) | ☐ |
| I7 | **BOM cost and availability sanity check** before committing in Phase 3 | ☐ |
| I8 | **Protection threshold ladder** — every threshold on one voltage/current axis, proving they cannot fight each other (see J below) | ☐ |

## J. Protection thresholds and fault response (D-12, D-13)

The individual thresholds matter less than their **ordering**. Two protections that trip in the
wrong order produce either nuisance shutdowns or no protection at all. Produce one table and one
timeline, and treat that as the deliverable.

| # | Calculation | Why | Status |
|---|---|---|---|
| J1 | **OCP thresholds**, two tiers: cycle-by-cycle limit above the A-02 peak, hard trip above that, both below the FET's pulsed limit and the TMR sensor's saturation | ☐ |
| J2 | **OCP response time** — sensor bandwidth + comparator + driver propagation + FET turn-off, against the di/dt of a shorted phase. This is the number that decides whether the OCP is real | ☐ |
| J3 | **OVP threshold** — must sit above the brake-chopper turn-on (G3) and below the 60 V device limit, with room for switching overshoot (A8). Three levels to fit in a narrow window | ☐ |
| J3b | **VDrv OVP threshold** (D-13) — user-directed: trip at ≤14 V, severe cases only (not a regulation loop). Check against the 2EDL8024G3C's recommended max VDD (17 V) and absolute max (20 V) for margin, and against the buck's own normal output tolerance so it doesn't nuisance-trip | ☐ |
| J4 | **Bus UVLO** thresholds and hysteresis vs. A-04 and vs. the bus sag under a load step (D2) — must not chatter during normal acceleration | ☐ |
| J5 | **+12 V (VDrv) UVLO** (D-13) — board-level comparator threshold set *above* the gate drivers' internal UVLO so we trip first and know why; divider ratio and ADC scaling for the same node | ☐ |
| J6 | **OTP thresholds** — warn/derate and trip, referred back to the *junction* temperature from A7 given the NTC's placement and thermal lag | ☐ |
| J7 | **Fault latch behaviour** — what is latched vs. auto-recovering, clear conditions, and the power-up state (must be "off" before firmware runs) | ☐ |
| J8 | **`PWR_EN` / Q7 turn-off path timing** — from latch set to gates off to Q7 open, including what the bulk bank's stored energy does in the meantime | ☐ |
| J9 | **Sense divider dissipation and accuracy** — `VBUS_SENSE` at 60 V and `VDRV_SENSE`, plus ADC input-impedance and settling constraints (with H4) | ☐ |
| J10 | **Fault-path integrity** — what happens if a sense line opens or shorts; does the protection fail safe? | ☐ |

---

## The critical path

Nothing numeric can be finalized until **OQ-01** is answered. The dependency chain is:

```
OQ-01 (phase current)
  → A1/A2 (losses) → A6 → A7 (thermal) → FET + package choice
  → D1 (ripple current) → D3 (electrolytic choice)
  → D2 (bulk capacitance) → D6 (inrush energy) → D10 (Q7 SOA) → Q7 choice
  → D9 (Q7 conduction loss) → back into A6
  → E1 (sense range) → TMR sensor choice → J1/J2 (OCP)
  → A9/I5/D13 (copper, connectors, fuse)
B2 (gate resistors) ↔ A2/A4 (switching loss) ↔ F1 (EMI filter) — a three-way trade, iterate
C2 (gate drive current) → C1 → C3 (buck sizing)
A8 (overshoot) → J3 (OVP window) ← G3 (chopper thresholds)
```

Two loops to watch: **D9 feeds back into A6**, so the total loss budget is not closed until Q7
is chosen; and **J3 is squeezed from both sides** by the chopper threshold below and the device
limit minus overshoot above — if that window closes, either the FET voltage class or the
gate-resistor choice (B2) has to move.

The gate-resistor / switching-loss / EMI trade (B2 ↔ A2/A4 ↔ F1) is genuinely iterative: it
cannot be solved in one pass and should be run as a small parameter sweep in Python once FET
candidates exist.
