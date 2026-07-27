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

**Updated for the D-20 current revision** (10 A RMS continuous, down from 20 A). With both
switches actively gated (synchronous rectification, not diode freewheeling), the RMS current
through *each* switch (high-side and low-side alike) reduces to a clean, modulation-independent
result:

$$I_{switch,rms} = \frac{I_{phase,rms}}{\sqrt{2}} = 7.07\text{ A}$$

independent of modulation index or power factor (derivation in the script — the M/PF-dependent
cross term integrates to zero over a full electrical cycle for a synchronously-rectified leg;
the classical diode-freewheeling formulas with an M/PF term do not apply here).

RDS(on) temperature scaling was read off the datasheet's own R_DS(on)-vs-Tj curve (Diagram 8,
at VGS≈12V) rather than assumed from the doc's original 1.5–1.8× rule of thumb — actual curve
gives **~1.87× at 125 °C**, slightly above that range:

| Tj | RDS(on) typ | P per FET (typ) | P per FET (max-spec) |
|---|---|---|---|
| 25 °C | 1.44 mΩ | 0.072 W | 0.082 W |
| 100 °C | 2.22 mΩ | 0.111 W | 0.126 W |
| **125 °C** | **2.70 mΩ** | **0.135 W** | **0.154 W** |
| 175 °C (max Tj) | 3.66 mΩ | 0.183 W | 0.208 W |

At 125 °C: **0.27 W/leg, 1.08 W board typ** (1.23 W max-spec) — down 4× from the 20 A figure, as
expected (P ∝ I²). **Conduction loss only** — A2 (switching), A3 (dead-time/body-diode), A4
(reverse recovery) are still open, so this is not yet A6. Assumes all 4 legs run the same
profile as legs A–C (valid for stepper mode); leg D under BLDC brake-chopper duty needs its own
pass (calc group G, now also informed by D-26 — off-board resistor, bidirectional-supply regen).

**User's own observation, worth carrying forward:** conduction loss is now small enough that the
FET choice itself may be worth revisiting toward a cheaper/higher-RDS(on) part, since switching
loss (A2, still uncomputed) is likely to dominate at 100 kHz regardless of RDS(on) — logged as
OQ-21, explicitly deferred rather than decided.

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

**DCR loss** (full phase current, no duty-cycle reduction like A1's switch RMS current) —
**updated for the D-20 current revision (10 A continuous, down from 20 A)**:

| | Per inductor | Board (×4) |
|---|---|---|
| Typ R_DC (3 mΩ) | 300 mW | 1.20 W |
| Max R_DC (5 mΩ) | 500 mW | 2.00 W |

Down 4× from the 20 A figures (P ∝ I²), though still roughly double the earlier 0.47 µH part's
DCR loss at the same current — more turns for 2× the inductance means higher DCR, as expected.

**F2 — resolved by D-20, with one deliberately accepted trade-off remaining.** At the *old* 20 A
continuous figure this part was genuinely undersized (thermal rating and saturation both at or
below the operating point). At the *revised* 10 A continuous / 20 A peak split:

| Rating | Value | vs. 10 A continuous | vs. 20 A peak |
|---|---|---|---|
| I_R, thermal (ΔT=40K, Class C) | 14 A | 29% headroom — clear | — |
| I_sat @10% ΔL/L | 15.6 A typ | 36% margin — clear | — |
| I_RP, performance rated (ΔT=40K) | 20 A | — | zero margin |
| I_sat @30% ΔL/L | 20 A typ | — | **equals exactly** |

Continuous operation is now comfortably within rating. The remaining item — **~30%
inductance droop at the 20 A peak** — is explicitly accepted as a transient effect (short
duration, heavy-acceleration events only), the same reasoning already applied to the DC-link
capacitor over-rating in D-17: reduced effective inductance and higher core loss during those
events, not a continuous thermal/lifetime problem. OQ-20 closed on this basis.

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
