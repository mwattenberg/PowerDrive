# PowerDrive — Requirements (Phase 0)

## One-line description

A 4-phase, 48 V DC motor drive: three phases drive a BLDC/PMSM motor and the fourth phase acts
as a brake chopper — or, alternatively, all four phases drive a 4-phase (2-phase bipolar)
stepper motor. Control is by an on-board Infineon PSOC™ Control C3 M5 MCU.

## Fixed decisions (given by the user — treat as constraints, not suggestions)

| # | Decision | Rationale / notes |
|---|---|---|
| D-01 | **4 identical half-bridge phase legs** | 3 phases BLDC + 1 brake chopper, *or* 4-phase stepper. Identical legs make the two use cases the same hardware. |
| D-02 | **MCU: Infineon PSOC™ Control C3 M5** | Motor-control targeted Cortex-M33 family with integrated PWM/ADC. Exact orderable part number to be confirmed in Phase 3. |
| D-03 | **Bus: 48 V nominal, 60 V absolute maximum** | Sets the FET and driver voltage class (100 V devices). |
| D-04 | **Per-phase current sensing, TMR-based** | One sensor per leg. TMR (tunnel magnetoresistive) chosen over shunt for loss-free, isolated-by-construction sensing. Revisitable if bandwidth/cost/accuracy fails Phase 2. |
| D-05 | **Junction-isolated gate drivers** | Explicitly the cheaper alternative to galvanically isolated drivers. Implies bootstrap high-side supply and a minimum-duty / bootstrap-refresh constraint that must be checked in Phase 2. |
| D-06 | **Per-phase output EMI filter** | Small LC/RC filter on each phase output to attenuate high-frequency content. Must not meaningfully distort the fundamental or destabilize the current loop. |
| D-07 | **Switching frequency ≈ 100 kHz, software-adjustable** | Nominal design point 100 kHz; hardware must not hard-constrain a reasonable range around it (see OQ-05). |

## Derived / assumed parameters

These are **assumptions made to unblock Phase 2**, not user-supplied. Each must be confirmed.

| # | Parameter | Assumed value | Why it matters |
|---|---|---|---|
| A-01 | Continuous phase current | **20 A RMS** | Drives FET RDS(on), copper, connector, thermal design. **This is the single most load-bearing assumption in the whole design.** |
| A-02 | Peak phase current | **40 A for 1 s** | Sets saturation limits, sense range, protection trip level. |
| A-03 | Ambient / cooling | 40 °C, natural convection, no heatsink | Sets the loss budget per FET. |
| A-04 | Minimum bus voltage | 24 V | Bootstrap and aux-supply input range. |
| A-05 | Modulation | Space-vector / sine PWM, centre-aligned, complementary with dead time | Determines RMS/ripple maths and ADC sample timing. |

## Open questions (blocking the phase noted)

| # | Question | Blocks |
|---|---|---|
| OQ-01 | What is the actual continuous and peak phase current? (A-01/A-02 are placeholders.) | Phase 2 — power-stage losses, capacitor sizing, thermal, all of it |
| OQ-02 | Target motor: winding inductance/resistance, pole count, max electrical frequency? | Current-ripple and filter design |
| OQ-03 | Cooling concept: bare PCB, heatsink, forced air? Maximum board area? | Thermal budget, package choice |
| OQ-04 | Host interface: CAN-FD? USB? RS-485? Isolated or not? | Comms sheet, aux power budget |
| OQ-05 | Position feedback: encoder (ABI/ABZ), hall sensors, resolver, sensorless? | MCU pin budget, analog front end, connectors |
| OQ-06 | Regenerative energy: what braking energy must the chopper absorb, and is the brake resistor on- or off-board? | Brake chopper and bulk capacitor sizing |
| OQ-07 | Supply source: bench supply, battery, or AC/DC brick? Is reverse-polarity or hot-plug protection required? | Input protection sheet |
| OQ-08 | Certification/EMC target — informal, or a real conducted-emissions limit (e.g. EN 55011 class A/B)? | Input filter, layout effort |
| OQ-09 | "Done" definition: prototype, product, or workflow demonstrator? | How much rigor Phases 2–5 deserve |

None of these block Phase 1 — the architecture is stable under all plausible answers. **OQ-01
does block meaningful Phase 2 output**; everything numeric downstream scales with it.
