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
| A2 | **Switching losses** — turn-on/turn-off energy at 48 V, at f_sw = 100 kHz | Often dominant at 100 kHz | Gate drive current, Q_g, Q_gd | ☐ |
| A3 | **Body-diode / dead-time losses** — V_SD · I · t_dead · f_sw | Grows with dead time; couples to B3 | Dead time, A-01 | ☐ |
| A4 | **Reverse-recovery loss** in the complementary FET (Q_rr at the actual di/dt) | Can dominate hard-switched half-bridges | Q_rr, di/dt from B2 | ☐ |
| A5 | **Gate-drive loss** — Q_g · V_gs · f_sw, per FET; where it dissipates (driver vs. gate resistor) | Feeds the aux power budget (C) and driver thermal limit | Q_g, f_sw | ☑ |
| A6 | **Total loss per leg and per board**, and resulting efficiency | The headline number | A1–A5 | ☐ |
| A7 | **Thermal**: junction temperature at worst case, θ_JA / copper area / heatsink requirement | Decides whether the design is even feasible without cooling | A6, A-03, OQ-03 | ☐ |
| A8 | **FET voltage margin** — 60 V bus + switching-node overshoot vs. 100 V rating | Ringing can easily add 20–30 V | Loop inductance estimate | ☐ |
| A9 | **Current rating check** — package, bond wire, and PCB copper (trace/plane width, copper weight) | Board-level, not just FET-level | A-01, A-02 | ☐ |

### A1 result — [Calculations/power_stage.py](Calculations/power_stage.py)

With **A-01 now confirmed at 20 A RMS** phase current, and both switches actively gated
(synchronous rectification, not diode freewheeling), the RMS current through *each* switch
(high-side and low-side alike) reduces to a clean, modulation-independent result:

$$I_{switch,rms} = \frac{I_{phase,rms}}{\sqrt{2}} = 14.14\text{ A}$$

independent of modulation index or power factor (derivation in the script — the M/PF-dependent
cross term integrates to zero over a full electrical cycle for a synchronously-rectified leg;
the classical diode-freewheeling formulas with an M/PF term do not apply here).

RDS(on) temperature scaling was read off the datasheet's own R_DS(on)-vs-Tj curve (Diagram 8,
at VGS≈12V) rather than assumed from the doc's original 1.5–1.8× rule of thumb — actual curve
gives **~1.87× at 125 °C**, slightly above that range:

| Tj | RDS(on) typ | P per FET (typ) | P per FET (max-spec) |
|---|---|---|---|
| 25 °C | 1.44 mΩ | 0.288 W | 0.328 W |
| 100 °C | 2.22 mΩ | 0.444 W | 0.505 W |
| **125 °C** | **2.70 mΩ** | **0.540 W** | **0.614 W** |
| 175 °C (max Tj) | 3.66 mΩ | 0.732 W | 0.833 W |

At 125 °C: **1.08 W/leg, 4.32 W board typ** (4.92 W max-spec) — **conduction loss only**. A2
(switching), A3 (dead-time/body-diode), A4 (reverse recovery) are still open, so this is not yet
A6. Assumes all 4 legs run the same profile as legs A–C (valid for stepper mode); leg D under
BLDC brake-chopper duty needs its own pass (calc group G).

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

| | HS | LS |
|---|---|---|
| Gate resistor | **2.4 Ω** (E24, from 2.34 Ω raw) | **2.4 Ω** (E24, from 2.34 Ω raw) |
| Achieved turn-on dV/dt | 4.9 V/ns (typ Qgd) / 3.9 V/ns (max Qgd) | 4.9 V/ns (typ Qgd) / 3.9 V/ns (max Qgd) |
| Achieved turn-off dV/dt | 4.4 V/ns | 4.6 V/ns |
| Required I_miller | 1.56 A — well inside the driver's 4 A source / 5–6 A sink peak rating (B1: large margin) | |

Gate-drive power loss (typ Qg = 76 nC; max Qg = 99 nC gives ~30 % more), 8 FETs total:

| | Per FET (typ) | Board total (typ) | Board total (max Qg) |
|---|---|---|---|
| Driver (4 ICs) | 15.6 mW avg | **124.8 mW** | ~163 mW |
| External Rg (8x) | 54.1 mW avg | **433.3 mW** | ~564 mW |
| FET-internal R_G (feeds A1, not a driver loss) | 21.4 mW avg | 171.5 mW | ~223 mW |
| **Driver + Rg total** | | **558.1 mW** | ~727 mW |

Per driver IC: 31.2 mW → **+1.9 °C** junction rise on VSON-10's 60 °C/W R_thJA (6 cm² copper) —
negligible on its own against the 125 °C max junction rating. This is gate-drive loss only; B7
(driver quiescent dissipation) and B8 (UVLO margin) are still open.

**+12 V (VDrv) rail, preview for C2:** 60.8 mA typ / 79.2 mA max from gate-charge current alone
across 8 FETs — small next to the driver's own quiescent+operating current (≤23.2 mA reference,
4 ICs × 2 rails at the datasheet's 500 kHz test point, likely lower at our 100 kHz). Not a
complete C1/C2 — excludes every other +12 V load.

**Flag:** the dictated inputs for this calc were "gate charge up to 99 nC" (matches the
datasheet's Qg max exactly) and "switching charge 37 nC" — the datasheet's own Qsw row reads
27 nC typ, not 37, with no max given. Used 27 nC (Qsw isn't used directly in the resistor/power
model above, which works from Qgd and Qg total, but flag this discrepancy in case 37 nC was
meant to come from a different source/revision worth re-checking.

**Open before this is final:** V_BUS_NOM=48 V is used for the dV/dt target; re-run if OQ-01 or
the bus operating point changes. R_ext values are raw E24 nearest-fit — no derating/tolerance
sweep yet. Turn-off is faster than turn-on here (asymmetric driver pull-down), which helps
shoot-through margin (B3) but hasn't been checked against EMI (F1).

## C. Auxiliary power

| # | Calculation | Why | Status |
|---|---|---|---|
| C1 | **Total auxiliary current budget** per rail (+12 V, +5 V, +3V3, +3V3A), itemized by consumer, with worst-case simultaneity | ☐ |
| C2 | Gate-drive current contribution to +12 V (from A5, ×8 FETs at f_sw) — usually the largest +12 V load | ☐ |
| C3 | **48 V → 12 V buck** dimensioning: inductor, output caps, input caps, feedback network, and its own losses; must survive 60 V input | ☐ |
| C4 | **12 V → 3V3** stage (no 5 V rail, D-14): LDO vs. buck decision from the dissipation at C1's current — an LDO drops 8.7 V, so this hinges entirely on the 3V3 load | ☑ (MCU only — see result below; other +3V3 loads not yet itemized) |
| C5 | **+3V3A LC filter** (D-14): corner frequency vs. the noise being rejected, **DC drop at the analog load**, and the filter's own resonance/damping. If the drop is non-negligible it must be reconciled with the sensor's ratiometric reference (E2) | ☐ |
| C4b | **5 V demand check** (OQ-15) — confirm nothing on the board or at the connectors needs 5 V now that the rail is gone | ☐ |
| C6 | **Start-up sequencing / power-good** — that rails come up in an order that never enables a gate driver into an undefined MCU state | ☐ |
| C7 | **Aux supply behaviour at minimum bus (A-04) and during a bus sag** | ☐ |
| C8 | **Q7 charge-pump supply** — which rail it runs from and its current draw, added to C1. Note the aux supply is fed from `VBUS_RAW` (ahead of Q7), so it is alive before Q7 turns on — confirm the start-up order actually works in that direction | ☐ |

### C4 result (MCU only) — [Calculations/aux_supply.py](Calculations/aux_supply.py)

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
| D9 | **Q7 conduction loss** — carries the full DC-link current, so RDS(on) adds straight to the loss budget and to A6/A7 | ☐ |
| D10 | **Q7 inrush SOA** — the gate-ramp turn-on is a linear-region event: peak power, duration, and the device's transient SOA curve at 48 V (and at 60 V worst case). **This is the calculation that most often kills a FET-disconnect design**, high- or low-side | ☐ |
| D11 | **Q7 gate drive and ramp rate** — charge-pump output voltage and current (must sustain V_GS above `VBUS_RAW` at 100 % duty, at 60 V input), the gate resistor/capacitor that sets the precharge ramp, and the turn-off speed for emergency off (fast off vs. inductive kick from the supply cable) — OQ-16 | ☐ |
| D12 | **Q7 off-state** — V_DS when open (up to 60 V), body-diode orientation, and what `VBUS` decays to; also the charge pump's start-up behaviour before the gate is up | ☐ |
| D13 | **SMD fuse selection** — I²t coordination so the fuse clears *after* the semiconductor protections have had their chance but *before* anything catches fire; rating vs. A-01, breaking capacity vs. source (OQ-07, OQ-14) | ☐ |
| D14 | **Protection coordination on the input** — the order in which fuse, TVS, OCP and Q7 respond, on one timeline | ☐ |

### D1/D3 result — [Calculations/dc_link.py](Calculations/dc_link.py)

Source: [Kolar & Round, "Analytical calculation of the RMS current stress on the DC-link
capacitor of voltage-PWM converter systems," IEE Proc. 2006](Datasheets/Kolar_DClink_RMS_current_2006.pdf),
eq. (32) — the paper's own recommended worst-case dimensioning basis for a 3-phase inverter
driving a PM AC machine (BLDC/PMSM) at near-unity power factor:

$$I_{C,rms,1} \simeq \frac{I_{N,rms}}{\sqrt2}$$

This is a **combined** figure for the whole 3-phase bridge (legs A–C sharing one DC-link current
waveform, per the paper's derivation) — not a per-leg number, and numerically coincidental with
(not the same quantity as) the per-switch RMS current in the A1 result. At A-01 = 20 A RMS:

$$I_{C,rms,1} = 20/\sqrt2 = 14.14\text{ A RMS}$$

**Scope, explicitly not covered by this figure:** leg D in brake-chopper mode (non-sinusoidal,
needs its own derivation under calc group G), 4-phase stepper mode (different pulse geometry
than the 3-phase case the paper analyses), and any input-rectifier-side ripple (not applicable —
PowerDrive has no AC-mains rectifier stage, `VBUS_RAW` is assumed a clean DC source).

**Sharing across 2 caps, 100 mΩ ESR each (as proposed):**

| | Value |
|---|---|
| Ripple current per cap (equal split) | 7.07 A RMS |
| **Self-heating per cap** | **5.0 W** |
| Bank total | 10.0 W |

**Flag — this likely does not clear "don't over-provision."** 5 W of self-heating in a single
electrolytic is substantial; typical small/medium 105 °C snap-in or radial parts are usually
rated for well under 7 A RMS ripple before hitting their thermal limit. 100 mΩ ESR alone doesn't
establish that 2 caps is enough — a real candidate part's datasheet ripple-current rating (at
~100 kHz, at actual case/ambient temperature) has to clear 7.07 A/cap, which is a large-format
part. Sensitivity at the same 100 mΩ/cap ESR: **≥5 caps** to hold ≤1 W/cap, **≥4** for ≤2 W/cap,
**≥3** for ≤3 W/cap. Carrying **4–5 caps** forward as the working assumption until Phase 3 picks
a real part and this is re-run against its actual rating; 2 is very likely optimistic.

### D1/D3 update — real part: Panasonic OS-CON 63SXE120M — [Calculations/input_capacitors.py](Calculations/input_capacitors.py)

Real part changes the picture from the generic 100 mΩ estimate above: this part's ESR is **25 mΩ
max**, and its datasheet gives an explicit two-tier ripple-current rating rather than a bare ESR
figure to hand-calculate against — the actual design constraint. At the frequency correction
table's own 100 kHz–500 kHz band, the coefficient is 1 (no further derating on that count).

| N caps | C total | I/cap | vs. 3.28 A "cool" tier | vs. 1.03 A "hot" tier | P/cap (max ESR) |
|---|---|---|---|---|---|
| **2 (your proposal)** | **240 µF** | **7.07 A** | **2.16×** | **6.87×** | **1.25 W** |
| 3 | 360 µF | 4.71 A | 1.44× | 4.58× | 0.56 W |
| 4 | 480 µF | 3.54 A | 1.08× | 3.43× | 0.31 W |
| 5 | 600 µF | 2.83 A | 0.86× | 2.75× | 0.20 W |

At N=2: your own "~2×" figure matches exactly (2.16× over the 3.28 A "allowable" tier). Absolute
self-heating is modest (1.25 W/cap, 2.5 W bank) — this part's low ESR is exactly what makes
over-driving it a *defensible* lifetime trade-off, unlike the earlier generic 100 mΩ estimate.

**Unresolved before treating N=2 as a deliberate, quantified trade-off rather than a guess:**
the datasheet's 3.28 A figure only holds if the case stays ≤105 °C — above that, the rating
drops to 1.03 A (6.87× over at N=2). No case-to-ambient thermal resistance is given in this
datasheet to close that loop by hand; needs a bench thermal check (or a derating curve if one
exists elsewhere) to know which tier actually applies once self-heating and ambient (A-03) are
combined.

**Also flag:**
- **63 V rated vs. 60 V max bus (D-03) is only 4.8% margin** — tight for an electrolytic,
  especially since the endurance rating is specified "at rated voltage applied." Worth a second
  look against normal derating guidance (commonly 80–90% of rated V for electrolytics).
- **This is a separate check from D2** (bulk capacitance for bus sag / regen-energy absorption).
  N=2 (240 µF) has only been verified against the ripple-current requirement here — D2 could
  independently push the count higher regardless of how the thermal-tier question resolves.
- **Datasheet banner: "This series is not a recommended product. Not recommended for new
  design."** A real sourcing/obsolescence risk, separate from the electrical numbers. Acceptable
  for a workflow/prototype build (see OQ-09 — "done" definition); revisit before any production
  BOM.

## E. Current sensing (TMR, D-04)

| # | Calculation | Why | Status |
|---|---|---|---|
| E1 | **Full-scale range** vs. A-02 peak, with headroom for fault currents | ☐ |
| E2 | **Sensitivity → ADC full scale** mapping, including ratiometric reference behaviour | ☐ |
| E3 | **Bandwidth requirement** — must resolve the current at f_sw and support the current-loop bandwidth | ☐ |
| E4 | **Anti-alias filter** corner vs. ADC sample rate and vs. E3 (these fight each other) | ☐ |
| E5 | **Sample timing relative to PWM** — where in the switching period the ADC triggers to get the average current | ☐ |
| E6 | **Accuracy budget** — offset, drift, non-linearity, and the resulting torque-ripple / current-limit error | ☐ |
| E7 | **Overcurrent trip path** — response time from real overcurrent to gates off; whether a fast comparator is needed alongside the ADC | ☐ |

## F. Output EMI filter (D-06)

| # | Calculation | Why | Status |
|---|---|---|---|
| F1 | **Filter corner frequency** — high enough above the electrical fundamental and the current-loop bandwidth, low enough to attenuate at f_sw and its harmonics | ◐ (blocked — see result below, 5 kHz target unreachable with the candidate inductor) |
| F2 | **Component ratings** — inductor saturation at A-02 peak, capacitor voltage and dV/dt stress | ◐ (inductor DCR loss + saturation margin done; capacitor voltage/dV/dt not started — no filter cap chosen yet) |
| F3 | **Damping** — an undamped LC on a switched output rings; damping network sizing and its loss | ☐ |
| F4 | **Effect on the control loop** — added phase lag in the current loop, and whether the sense point is before or after the filter | ☐ |
| F5 | **Common-mode path** — whether a CM choke is needed, and Y-capacitor treatment | ☐ |

### F1/F2 result (updated) — [Calculations/phase_filter.py](Calculations/phase_filter.py)

**Superseded:** the original 0.47 µH candidate ([74477009](Datasheets/WE_74477009.pdf)) is
replaced by **[Würth 744771010](Datasheets/WE_744771010.pdf), 1 µH**, paired with **10 µF** (the
practical limit in a 1210 case) — a deliberate compromise between the original 5 kHz wish and
realistic component sizes.

**Achieved cutoff: 50.3 kHz.** Comfortably below f_sw = 100 kHz (attenuates switching harmonics)
and comfortably above the ~400–500 Hz motor electrical fundamental cited as the reference point
— a defensible corner, just not 5 kHz. Hitting 5 kHz exactly at 1 µH would still need ~1013 µF/
phase, still impractical; the 1 µH bump over 0.47 µH narrows the gap but doesn't close it.

| C | Cutoff (at L = 1 µH) |
|---|---|
| 4.7 µF | 73.4 kHz |
| **10 µF (chosen)** | **50.3 kHz** |
| 22 µF | 33.9 kHz |
| 47 µF | 23.2 kHz |
| 100 µF | 15.9 kHz |

**DCR loss** (full phase current, no duty-cycle reduction like A1's switch RMS current):

| | Per inductor | Board (×4) |
|---|---|---|
| Typ R_DC (3 mΩ) | 1200 mW | 4.80 W |
| Max R_DC (5 mΩ) | 2000 mW | 8.00 W |

Roughly double the 0.47 µH part's figure — more turns for 2× the inductance in a similar
footprint means higher DCR, as expected. Larger A6 contributor than previously carried.

**F2 — new and more serious problem: this part is undersized for continuous 20 A.** Unlike the
previous candidate (whose saturation concern only bit at the *unconfirmed* 40 A peak
placeholder), this one's numbers sit at or below the *confirmed* 20 A continuous operating
point (A-01):

| Rating | Value | vs. 20 A continuous |
|---|---|---|
| I_R, thermal (ΔT=40K, Class C) | 14 A | **below** |
| I_RP, performance rated (ΔT=40K) | 20 A | zero margin |
| I_sat @10% ΔL/L | 15.6 A typ | **below** |
| I_sat @30% ΔL/L | 20 A typ | **equals** |

Continuous 20 A operation on this specific part means running past its own thermal rating and
with the core already ~30% softened — not a minor margin note. **This inductor needs to be
swapped for a higher-current part in the same footprint class, or the saturation/thermal
trade-off needs to be deliberately accepted (analogous to the DC-link capacitor trade-off in
D-17) with the consequences — lower achieved inductance under load (shifting the cutoff down
further) and higher core loss — explicitly acknowledged.** Logged as OQ-20, not resolved here.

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
