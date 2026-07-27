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
| A1 | **Conduction losses** per FET — I²·RDS(on) at hot junction (RDS(on) rises ~1.5–1.8× at 125 °C) | Sets FET choice and package | A-01, FET candidate | ☐ |
| A2 | **Switching losses** — turn-on/turn-off energy at 48 V, at f_sw = 100 kHz | Often dominant at 100 kHz | Gate drive current, Q_g, Q_gd | ☐ |
| A3 | **Body-diode / dead-time losses** — V_SD · I · t_dead · f_sw | Grows with dead time; couples to B3 | Dead time, A-01 | ☐ |
| A4 | **Reverse-recovery loss** in the complementary FET (Q_rr at the actual di/dt) | Can dominate hard-switched half-bridges | Q_rr, di/dt from B2 | ☐ |
| A5 | **Gate-drive loss** — Q_g · V_gs · f_sw, per FET; where it dissipates (driver vs. gate resistor) | Feeds the aux power budget (C) and driver thermal limit | Q_g, f_sw | ☐ |
| A6 | **Total loss per leg and per board**, and resulting efficiency | The headline number | A1–A5 | ☐ |
| A7 | **Thermal**: junction temperature at worst case, θ_JA / copper area / heatsink requirement | Decides whether the design is even feasible without cooling | A6, A-03, OQ-03 | ☐ |
| A8 | **FET voltage margin** — 60 V bus + switching-node overshoot vs. 100 V rating | Ringing can easily add 20–30 V | Loop inductance estimate | ☐ |
| A9 | **Current rating check** — package, bond wire, and PCB copper (trace/plane width, copper weight) | Board-level, not just FET-level | A-01, A-02 | ☐ |

## B. Gate drive

| # | Calculation | Why | Status |
|---|---|---|---|
| B1 | **Gate driver source/sink current** required for the target switching time | ☐ |
| B2 | **Gate resistor sizing** (separate on/off values) — sets dV/dt and di/dt, trades switching loss against EMI and overshoot | ☐ |
| B3 | **Dead time** — from worst-case turn-off delay + driver propagation mismatch; shoot-through margin | ☐ |
| B4 | **Bootstrap capacitor sizing** and the resulting **maximum on-time / minimum refresh duty** — the classic junction-isolated-driver constraint (D-05) | ☐ |
| B5 | **Bootstrap diode** — reverse recovery, voltage rating, forward drop vs. bootstrap rail droop | ☐ |
| B6 | **Miller-induced false turn-on check** — C_gd/C_gs ratio, gate pull-down impedance, whether a negative-off or active-Miller-clamp driver is needed | ☐ |
| B7 | **Driver power dissipation** — gate charge power plus quiescent, against package limit | ☐ |
| B8 | **Driver UVLO vs. +12 V rail tolerance**, including the bootstrap rail at maximum duty | ☐ |

## C. Auxiliary power

| # | Calculation | Why | Status |
|---|---|---|---|
| C1 | **Total auxiliary current budget** per rail (+12 V, +5 V, +3V3, +3V3A), itemized by consumer, with worst-case simultaneity | ☐ |
| C2 | Gate-drive current contribution to +12 V (from A5, ×8 FETs at f_sw) — usually the largest +12 V load | ☐ |
| C3 | **48 V → 12 V buck** dimensioning: inductor, output caps, input caps, feedback network, and its own losses; must survive 60 V input | ☐ |
| C4 | **12 V → 5 V → 3V3** chain: LDO vs. buck decision from the dissipation at C1's current | ☐ |
| C5 | **Analog rail filtering** (+3V3A) — filter corner vs. the noise being rejected; drop at load | ☐ |
| C6 | **Start-up sequencing / power-good** — that rails come up in an order that never enables a gate driver into an undefined MCU state | ☐ |
| C7 | **Aux supply behaviour at minimum bus (A-04) and during a bus sag** | ☐ |

## D. DC-link / input

| # | Calculation | Why | Status |
|---|---|---|---|
| D1 | **DC-link RMS ripple current** from the modulation scheme and phase current — this, not capacitance, is what selects electrolytics | ☐ |
| D2 | **Bulk capacitance** for bus sag during load steps and for regen energy absorption | ☐ |
| D3 | **Electrolytic selection**: ESR, ripple-current rating at 100 kHz and at temperature, self-heating, **lifetime at the operating temperature** | ☐ |
| D4 | **Ceramic decoupling split**: per-leg local ceramics vs. central bulk; commutation-loop inductance target | ☐ |
| D5 | **LC resonance with the supply cable inductance** and whether a damping network is required (a very common 48 V-drive oscillation) | ☐ |
| D6 | **Inrush current and precharge** — peak current at hot-plug, NTC or active precharge sizing | ☐ |
| D7 | **Reverse-polarity protection** — device drop and dissipation at full current | ☐ |
| D8 | **TVS / transient rating** — clamping level below 60 V-rated parts, energy from load dump or contactor opening | ☐ |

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
| F1 | **Filter corner frequency** — high enough above the electrical fundamental and the current-loop bandwidth, low enough to attenuate at f_sw and its harmonics | ☐ |
| F2 | **Component ratings** — inductor saturation at A-02 peak, capacitor voltage and dV/dt stress | ☐ |
| F3 | **Damping** — an undamped LC on a switched output rings; damping network sizing and its loss | ☐ |
| F4 | **Effect on the control loop** — added phase lag in the current loop, and whether the sense point is before or after the filter | ☐ |
| F5 | **Common-mode path** — whether a CM choke is needed, and Y-capacitor treatment | ☐ |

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

---

## The critical path

Nothing numeric can be finalized until **OQ-01** is answered. The dependency chain is:

```
OQ-01 (phase current)
  → A1/A2 (losses) → A6 → A7 (thermal) → FET + package choice
  → D1 (ripple current) → D3 (electrolytic choice)
  → E1 (sense range) → TMR sensor choice
  → A9/I5 (copper + connectors)
B2 (gate resistors) ↔ A2/A4 (switching loss) ↔ F1 (EMI filter) — a three-way trade, iterate
C2 (gate drive current) → C1 → C3 (buck sizing)
```

The gate-resistor / switching-loss / EMI trade (B2 ↔ A2/A4 ↔ F1) is genuinely iterative: it
cannot be solved in one pass and should be run as a small parameter sweep in Python once FET
candidates exist.
