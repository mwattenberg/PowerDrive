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
| D-03 | **Bus: 48 V nominal, 60 V absolute maximum** | Sets the FET and driver voltage class. Parts selected in Phase 3 are 80 V-rated ([03_bom_candidates.md](03_bom_candidates.md)) — only ~20 V margin against 60 V, tighter than a 100 V class would give; flagged for the A8 overshoot check. |
| D-04 | **Per-phase current sensing, TMR-based** | One sensor per leg. TMR (tunnel magnetoresistive) chosen over shunt for loss-free, isolated-by-construction sensing. Revisitable if bandwidth/cost/accuracy fails Phase 2. |
| D-05 | **Junction-isolated gate drivers** | Explicitly the cheaper alternative to galvanically isolated drivers. Implies bootstrap high-side supply and a minimum-duty / bootstrap-refresh constraint that must be checked in Phase 2. |
| D-06 | **Per-phase output EMI filter** | Small LC/RC filter on each phase output to attenuate high-frequency content. Must not meaningfully distort the fundamental or destabilize the current loop. |
| D-07 | **Switching frequency ≈ 100 kHz, software-adjustable** | Nominal design point 100 kHz; hardware must not hard-constrain a reasonable range around it (see OQ-05). |
| D-08 | **Input chain order: connector → SMD fuse → TVS → aux buck tap → 7th FET (high-side) → bulk caps → half-bridges** | The fuse is the last-resort element; the TVS clamps before anything downstream sees the transient. |
| D-09 | **7th FET, high-side, for inrush control and emergency off** | A single N-channel FET in the DC-link **positive** path. Chosen over a low-side disconnect specifically for **signal integrity**: a low-side FET makes the power-stage return a switched node, so every signal crossing into the power stage acquires a reference-domain problem. High-side keeps one continuous, quiet `PGND` across the whole board. Cost of the choice: the gate must be driven above `VBUS_RAW` **continuously**, so it needs a charge pump or a hot-swap/ideal-diode controller — a bootstrap cannot hold DC (see OQ-16). |
| D-10 | **Bulk electrolytics and all four half-bridges sit behind the 7th FET** | Everything with stored energy or switching current is inside the disconnect. Consequence: the *positive* rail is split — `VBUS_RAW` (unswitched, fused/clamped) ahead of Q7, `VBUS` (switched DC link) behind it. Ground is common throughout. |
| D-11 | **Aux buck is tapped ahead of the 7th FET** | 60 V-capable, 48 V nominal, → 12 V. Control electronics stay alive with the power stage disconnected — which is what makes the disconnect useful for fault handling and diagnostics. |
| D-12 | **Protection set: OCP, OVP, UVLO, OTP** | See the protection table below. All four must have a hardware path to the safe state that does not require firmware to be running. |
| D-13 | **Sense the +12 V gate-drive rail** | Both as an ADC channel (diagnostics/logging) and as a hard comparator threshold — a sagging gate supply means partially-enhanced FETs, which is a destructive failure mode. |
| D-14 | **No 5 V rail.** Chain is `48 V → 12 V (VDrv) → 3V3 → LC filter → 3V3A` | `+3V3A` supplies the TMR current sensors and the MCU analog domain. Filtering rather than a separate regulator keeps the analog rail at the same DC level as the digital rail; the LC series element must not drop appreciably at the analog load current. |
| D-15 | **Three status LEDs: POWER, RUN, FAULT** | POWER indicates the board is energized independent of firmware (hardwired to a rail, not MCU-driven — it must light even if the MCU never boots). RUN is an MCU-GPIO heartbeat, confirming firmware is alive and looping. FAULT should be driven from the hardware `FAULT_LATCH` signal (§ Protection requirements) rather than solely from firmware, so it lights even if the MCU is unresponsive — consistent with D-12's "no protection requires firmware" rule. See OQ-17. |
| D-16 | **Output filter: [Würth 744771010](Datasheets/WE_744771010.pdf), 1 µH** + **10 µF, 1210 case** (D-06) — compromise between the original 5 kHz wish and realistic component sizes | 10 µF is the practical limit in a 1210 footprint; 1 µH (up from an earlier 0.47 µH candidate) gets the achieved cutoff to **50.3 kHz** — well below f_sw, well above the motor fundamental, but nowhere near 5 kHz (still ~1013 µF/phase to hit that exactly, still impractical). **New problem: this specific inductor's 14 A thermal rating and 15.6 A/20 A saturation points are AT OR BELOW our confirmed continuous 20 A (A-01)** — undersized for continuous operation, not just a peak-current margin concern like the previous candidate. See calc F1/F2 and OQ-18/OQ-20. |
| D-17 | **DC-link bulk capacitor candidate: [Panasonic OS-CON 63SXE120M](Datasheets/Panasonic_OSCON_AAB8000C262.pdf)**, ×2 in parallel (240 µF total), 63 V, 25 mΩ max ESR — **deliberately run at ~2.16× the datasheet's "cool" (≤105 °C case) ripple-current rating**, accepted as a lifetime trade-off since the design's actual duty is not continuous full-current motoring | User-directed, explicit risk acceptance: "this rating would only be exceeded for short times... willing to over-drive them." Quantified in calc D1/D3 (real part) — matches the user's own "~2×" estimate exactly. **Unresolved before this is a fully-informed trade-off** (not just a guess): which ripple-current tier actually applies depends on case temperature under self-heating, which the datasheet doesn't give enough data to compute by hand (OQ-19). Also: 63 V rated is only 4.8% above the 60 V max bus, and the part carries a "not recommended for new design" flag — acceptable for a prototype/workflow build (OQ-09) but a real sourcing risk for production. |

## Protection requirements (D-12, D-13)

| Protection | Sensed where | Response | Notes |
|---|---|---|---|
| **OCP** — overcurrent | Per-phase TMR sensor (D-04); optionally total DC-link current at the 7th FET | Fast: gates off within the switching period. Two tiers — cycle-by-cycle limit, and a hard trip that latches and opens the 7th FET | The ADC path is too slow on its own; needs a comparator path (see OQ-10) |
| **OVP** — overvoltage | Bus voltage divider (`VBUS_SENSE`) | Threshold below the 60 V device limit, with the **brake chopper turning on first** so OVP is the backstop, not the normal regulator | Threshold ladder must be explicitly coordinated with the chopper — see calc I8 |
| **UVLO** — undervoltage lockout | Three rails: `VBUS` (min operating bus), **`+12V` gate drive** (D-13), `+3V3` (MCU BOR) | Gate drivers held disabled and the 7th FET held off below threshold; hysteresis to prevent chatter | Driver-internal UVLO is *additional* to, not a substitute for, board-level +12 V UVLO |
| **OTP** — overtemperature | NTC(s) on/near the power stage; MCU internal sensor as a secondary | Two thresholds: **warn/derate** (firmware reduces current) and **trip** (hardware-assisted shutdown) | Placement matters more than the part — location must be stated on the schematic |

Common requirement: every trip source feeds the wired-OR `nFAULT` bus and a **hardware latch**
that both disables the gate drivers and turns off the 7th FET. Firmware may read and clear the
latch; it must not be required to *cause* the shutdown.

## Derived / assumed parameters

These are **assumptions made to unblock Phase 2**, not user-supplied. Each must be confirmed.

| # | Parameter | Assumed value | Why it matters |
|---|---|---|---|
| A-01 | Continuous phase current | **20 A RMS — confirmed as the working design point** (user-directed, not a placeholder as of the Phase 2 conduction-loss calc) | Drives FET RDS(on), copper, connector, thermal design. **This is the single most load-bearing number in the whole design.** OQ-01 is resolved to this value; A-02 (peak current) is still an unconfirmed placeholder. |
| A-02 | Peak phase current | **40 A for 1 s** | Sets saturation limits, sense range, protection trip level. |
| A-03 | Ambient / cooling | 40 °C, natural convection, no heatsink | Sets the loss budget per FET. |
| A-04 | Minimum bus voltage | 24 V | Bootstrap and aux-supply input range. |
| A-05 | Modulation | Space-vector / sine PWM, centre-aligned, complementary with dead time | Determines RMS/ripple maths and ADC sample timing. |

## Open questions (blocking the phase noted)

| # | Question | Blocks |
|---|---|---|
| OQ-01 | ~~What is the actual continuous phase current?~~ **Resolved: 20 A RMS (A-01).** Peak current is still open — see A-02. | Phase 2 — power-stage losses, capacitor sizing, thermal, all of it |
| OQ-02 | Target motor: winding inductance/resistance, pole count, max electrical frequency? | Current-ripple and filter design |
| OQ-03 | Cooling concept: bare PCB, heatsink, forced air? Maximum board area? | Thermal budget, package choice |
| OQ-04 | Host interface: CAN-FD? USB? RS-485? Isolated or not? | Comms sheet, aux power budget |
| OQ-05 | Position feedback: encoder (ABI/ABZ), hall sensors, resolver, sensorless? | MCU pin budget, analog front end, connectors |
| OQ-06 | Regenerative energy: what braking energy must the chopper absorb, and is the brake resistor on- or off-board? | Brake chopper and bulk capacitor sizing |
| OQ-07 | Supply source: bench supply, battery, or AC/DC brick? Is reverse-polarity or hot-plug protection required? | Input protection sheet |
| OQ-08 | Certification/EMC target — informal, or a real conducted-emissions limit (e.g. EN 55011 class A/B)? | Input filter, layout effort |
| OQ-09 | "Done" definition: prototype, product, or workflow demonstrator? | How much rigor Phases 2–5 deserve |
| OQ-10 | OCP architecture: comparator per phase, one comparator on a summed/DC-link current, or the gate driver's own cycle-by-cycle limit? | Housekeeping sheet content, phase_leg pin count |
| OQ-11 | Does the 7th FET also need to provide **reverse-polarity** protection? A single high-side FET's body diode conducts in the forward direction, so it cannot block reverse polarity on its own — that needs **back-to-back FETs** (common-source or common-drain), which doubles the conduction loss | Input sheet topology — decide before Phase 3 |
| OQ-12 | Inrush method for the 7th FET: gate-ramp (linear region, an SOA event) or PWM/staged precharge with a resistor? | 7th FET package and SOA rating |
| OQ-16 | High-side gate drive for Q7: discrete charge pump, or an off-the-shelf hot-swap / ideal-diode controller with integrated charge pump, current limit and fault timer? The controller route absorbs OQ-12 and part of the OCP requirement, at a cost in part price and flexibility | Input sheet content, protection partitioning (OQ-10) |
| OQ-13 | How many temperature sensors, and where — one per leg, or one for the board? | Housekeeping ADC channels, OTP granularity |
| OQ-14 | Fuse rating and breaking capacity — depends on OQ-01 and on the source's short-circuit capability (OQ-07) | Fuse selection |
| OQ-15 | With the 5 V rail removed (D-14), does anything actually need 5 V — encoder, hall sensors, CAN transceiver? If so it must come from a local regulator or the connector | comms_io sheet, aux budget |
| OQ-17 | RUN LED: simple firmware heartbeat GPIO, or should it also reflect state (e.g. off/idle/running/faulted via blink pattern)? Also, should FAULT be MCU-drivable too (e.g. for a commanded/test indication), via a diode-OR onto the hardware latch signal, or hardware-only? | mcu / housekeeping pin tables, firmware scope |
| OQ-18 | ~~With the 74477009 (0.47 µH)...~~ **Superseded**: now at 1 µH + 10 µF, cutoff = 50.3 kHz, accepted as a practical compromise (D-16). Still open: is 50.3 kHz acceptable against F4 (current-loop bandwidth/phase lag)? | F1, F3, F4 |
| OQ-20 | The 744771010 (1 µH) is rated 14 A (dT=40K) / saturates ~15.6–20 A — below or at our confirmed 20 A continuous (A-01). Same footprint class, higher-current part? Or is some inductance droop under continuous load actually acceptable here (would need re-checking the achieved cutoff and core loss under droop)? | D-06, F1, F2 |
| OQ-19 | What case-to-ambient thermal resistance applies to the 63SXE120M under its self-heating (1.25 W/cap at N=2) plus ambient (A-03)? Determines whether the 3.28 A or 1.03 A ripple tier actually governs, i.e. whether N=2 is a 2.16× or 6.87× over-rating. Not answerable from this datasheet alone — needs a bench thermal check or a manufacturer application note | D3, D-17 |

None of these block Phase 1 — the architecture is stable under all plausible answers. **OQ-01
does block meaningful Phase 2 output**; everything numeric downstream scales with it.
