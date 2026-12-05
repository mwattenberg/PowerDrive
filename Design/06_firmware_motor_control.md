# PowerDrive — Firmware: Motor Control (current loop)

Status: **implemented and compiling, not yet run on hardware.** Source: `Firmware/PowerDrive/src/drive/`.
The velocity and position loops, the encoder and the Duet motion glue are not written yet; this document covers
the baseline: PWM, current sensing, protection and the dq current controller.

## 1. Structure

| File | Role |
|---|---|
| `pwm.[ch]` | four HRPWM legs, safe/precharge/connected pin states |
| `drive.[ch]` | 100 kHz control interrupt, protection, enable/fault state machine, parameters, telemetry |
| `current_ctrl.[ch]` | model-based dq current controller (hardware independent) |
| `foc_math.[ch]` | sine table, Park / inverse Park, 32 bit phase arithmetic |
| `drive_config.h` | fixed hardware constants (PWM, ADC scaling, leg mapping) |

Windings (a 2-phase bipolar stepper): **winding 1 = legs A (+) / B (−)**, **winding 2 = legs C (+) / D (−)**
(connector J1 pins 1..4 = legs A..D). Swap or invert a winding by changing the sign/order in `drive.c`.

## 2. Timing

- PWM: centre aligned, 100 kHz, counter clock 180 MHz, 900 counts per half period, **HRPWM 6 bits: 86.8 ps per step**.
  Dead time 8 clocks (44 ns) on both edges, to be tuned (Design/04 section 12.3).
- **The four legs are phase-locked in hardware.** A master counter (`PWM_SYNC`, TCPWM group 0 counter 7, period 1800 clocks) reloads all four leg
  counters on its period event, with identical latency, so their carriers line up. Starting the legs with four software writes would leave a
  fixed skew of about 0.4 us per leg (measured). The compare must act in **both** count directions (`Compare0MatchDown` and `Compare0MatchUp`
  true): with only the up match the pulse is trailing-edge aligned and the duty no longer follows the compare value (found on the bench).
- Compare values are buffered and take effect at the next period boundary, so a duty written in the interrupt is applied one
  period later: the loop has one sample of computation delay.
- The ADC trigger comes from a counter that leg A reloads every period (`ADC_TRIGGER`, TCPWM group 1 counter 4), so sampling
  stays locked to the PWM; its compare (default 10 clocks after the period start, i.e. the middle of the low-side on-time) can be
  moved with `pwm_set_adc_trigger_offset()`.
- The SAR converts VBUS and the four leg currents (group 0) and raises the "group 0 done" interrupt, which runs the control loop
  (priority 1, above CAN). Measured execution time is in the telemetry (`isr_cycles`, budget 1800 cycles).

### Modulation of a winding

Each winding is driven by two legs with **mirrored duty about 50 %**, `dX = 0.5 + m/2` and `dY = 0.5 - m/2` (`m = v/Vbus`), on aligned carriers. The
winding voltage is then a **3-level** waveform (+Vbus, 0, -Vbus) whose ripple has **twice the PWM frequency**, and the high-side pulses of
the two legs nest symmetrically about the same centre. That is the low-ripple (unipolar) scheme; it depends on the carrier alignment above.
The two windings are **interleaved by half a PWM period** (winding 2 = legs C, D), which cuts the DC-link ripple current. No extra counter is
needed: a carrier shifted by T/2 equals swapping a leg's roles, so legs C and D drive their high-side pin from the counter's
*complementary* output (pin routing in `design.modus`) and use the mirrored compare (`1 - d`, see `pwm.c`). `pwm_set_duty()` keeps its meaning:
the value is always the leg's high-side duty. Both windings stay locked by the master sync counter.
Measured on a scope: duties match within 0.02 %, the pulse centres of winding 1 and 2 are 5000 ns apart (exactly T/2 at 100 kHz), spread 1 ns.

## 3. Safe state

The PWM counters run permanently at 50 % from start-up, so the ADC trigger never loses lock and loop timing never changes. What the
gate drivers see is chosen with the pin multiplexer (the technique used by Infineon's motor control library):

| State | Pins | Gates |
|---|---|---|
| disconnected | GPIO, driven low | all off (safe state, entered by any fault or `M999`/emergency stop) |
| precharge | GPIO: low-side high, high-side low | low-side on, bootstrap capacitors charge (default 2 ms) |
| connected | PWM outputs | complementary with dead time by construction, so connecting at any moment cannot shoot through |

`drive_emergency_stop()` is a few register writes and is safe from any context; `board_emergency_stop()` calls it, so a Duet
`emergencyStop` message turns all gates off immediately.

## 4. Current sensing

Each leg has a TLI5572-AE24E1 TMR sensor on `+3.3VA`, ADC reference = VDDA (ratiometric). The winding current is the **average of its
two leg sensors**, `i_w = (iX − iY)/2`; the **common-mode** current `(iX + iY)/2` must be zero and trips as a ground-fault check.
Sensor offsets are tracked whenever the gates are off (EMA, 10 ms time constant, valid after 20 ms) and frozen while driving; an
offset more than 400 counts from mid-scale blocks enabling (missing or failed sensor).

> **Open and critical: the current scale.** How many mT the sensor sees per ampere depends on the copper under the sensor, which has
> not been characterised. `TMR_MT_PER_AMP_ASSUMED = 1.0` in `drive_config.h` is a guess (it gives about 15 mA per count), so every
> current and every limit is only as good as that guess until the scale is calibrated (Design/04 item C2). Per-leg scale and sign are
> runtime parameters (`i_amps_per_count[]`, `i_sign[]`). Keep the first runs at low bus voltage and a low current limit.

## 5. Controller

The winding is the integrator. With a model of the winding (`R`, `L`, rotor flux `psi`) the controller commands the voltage the
winding needs, and the inductance integrates the small remaining error:

```
vd = R*id_ref - we*L*iq_ref                 + Kp*(id_ref - id) + integral_d
vq = R*iq_ref + we*L*id_ref + we*psi        + Kp*(iq_ref - iq) + integral_q
Kp = L * 2*pi * bandwidth
```

- **One tuning constant:** the current-loop bandwidth (default 1 kHz). It is a PI controller whose zero cancels the winding pole,
  without an integrator state that can wind up.
- Feed-forward uses the references (clean signals); only the P term sees measurement noise.
- Optional integrator `ki` (default 0): clamped to a quarter of the voltage limit, frozen while saturated. It only removes the
  steady-state error from a wrong `R` (Design/04 section 12.5: R will be tracked online).
- The voltage vector is limited to `Vbus * (duty_max − duty_min) * 0.98`; the winding sees `(dX − dY) * Vbus`, both legs moving
  symmetrically about 50 %, with the bus voltage measured every period.
- References are limited to `i_limit_a` (vector magnitude) and slewed (default 5 A/ms).

`Design/Scripts/current_loop_sim.py` simulates this loop with the real one-period delay. Results (L = 2.5 mH, R = 1.5 Ω, 24 V):
stable from 500 Hz to 5 kHz bandwidth; 20 % error in `L` has no visible effect; 20 % error in `R` leaves 1.7 % steady-state error,
removed by `ki`. The 1 kHz default is conservative: the real limits (ADC latency, noise, dead time) are not in the model.

## 6. Modes (until the encoder is in)

| Mode | What it does |
|---|---|
| `DRIVE_MODE_VOLTAGE` | open-loop winding voltages `v_alpha_ref`, `v_beta_ref`: check current polarity and measure `R = V/I` |
| `DRIVE_MODE_CURRENT_HOLD` | field oriented at a fixed electrical angle `theta_e_turns`: aligns and holds the rotor |
| `DRIVE_MODE_CURRENT_RAMP` | field oriented, angle rotating at `freq_e_hz` (slewed): open-loop rotation like a microstepping drive |

## 7. Protection

All checked every control period while the gates are driven; any trip turns the gates off at once and latches until cleared.

| Fault | Condition |
|---|---|
| `OVERCURRENT` | any leg above `i_leg_trip_a` (default 2 A) |
| `COMMON_MODE` | `|(iX+iY)/2|` above `i_cm_trip_a` (default 0.3 A) for 100 µs |
| `VBUS_LOW` / `VBUS_HIGH` | bus outside `vbus_min_v`..`vbus_max_v` (default 8..30 V; **hard cap 36 V**, the FETs are 40 V parts) for 200 µs |
| `TRACKING` | current error above half the limit for 3 ms (wrong polarity, open winding); in voltage mode, current opposing the applied voltage for 5 ms |
| `ISR_OVERRUN` | control interrupt above 80 % of the period, three times in a row |
| `OFFSET` / `PARAMS` | reported when an enable is refused (`block_reason`) |

Enable is honoured only on a **rising edge** of `g_drive_cmd.enable`, and only if there is no fault, offsets are valid, parameters are
valid and the bus voltage is in range; a refused request is not retried, so the drive never starts later by itself. Clearing a
fault needs `enable` low and a rising edge of `clear_fault`.

## 8. Bring-up procedure (bench, no motor first)

Use PowerScope or the debugger on `g_drive`, `g_drive_cmd`, `g_drive_params`. Bus voltage **12 V** for the first runs.

1. Power with the gates off. Check `g_drive.offsets_valid` and `offset_counts[]` close to 2048; `vbus_v` matches the supply.
2. With a motor winding connected: `mode = VOLTAGE`, `v_alpha_ref = 0.5`, `enable` low→high. `i_w1` must be positive and about
   `0.5 V / R` (up to the scale error). If the sign is reversed, set `i_sign[LEG_A..B]` to −1 (the tracking guard trips in 5 ms
   otherwise). Repeat for winding 2 with `v_beta_ref`.
3. **Calibrate the current scale** against a known `R` or an external meter, then set `i_amps_per_count[]`.
4. Set the motor `R`, `L`, `psi`; then `mode = HOLD`, `id_ref = 0.3`: the rotor aligns; `id` follows `id_ref`, `iq` stays near 0.
5. Raise the bandwidth stepwise while watching `isr_cycles_max` and the current noise; try `mode = RAMP` at low `freq_e_hz`.

## 9. Not yet done

- Velocity and position loops, encoder driver (TLI49012 over SCB0), commutation offset: next.
- Dead-time voltage compensation (calibration C3) and adaptive dead time; at 44 ns and 12 V the dead-time error is about
  `Vbus * t_dead * f_pwm ≈ 53 mV` per edge pair, noticeable at low current.
- Online R tracking, motor identification (Design/04 section 12.2 S1..S3).
- Temperature and 5 V monitoring (the slow ADC group is configured but not triggered), `FAULT_HW` readback, eFuse supervision.
- Duet glue: `setMotorCurrents`, `setDriverStates`, `m569`; `board_safe_state()` still just trips.

## 10. Verified on a scope (bench build, bare PSC3M6 kit)

`make build BENCH=3` runs a fixed pattern with a different duty on each of the eight pins, so a capture identifies its pins by duty alone.
Four scope channels (500 MS/s) against the programmed pattern:

| pin | programmed (minus 44 ns dead-time gap) | measured |
|---|---|---|
| P9.4 (leg C high side) | 54.56 % | 54.57 % |
| P8.3 (leg B low side) | 64.56 % | 64.54 % |
| P8.2 (leg B high side) | 34.56 % | 34.57 % |
| P8.0 (leg A high side) | 14.56 % | 14.56 % |

- period 9999 ns (100.01 kHz); duty accuracy about 2 ns;
- dead time about 44 ns on both transitions of a complementary pair;
- pulse centres of the four legs within about 4 ns (before synchronisation, up to 750 ns apart).

Other bench patterns: `BENCH=1` gives every leg its own frequency (identify pins by frequency, legs unsynchronised by design), `BENCH=2` a mirrored
70/30 and 60/40 pattern. System clocks read 180 MHz from the running firmware; the PowerScope USB stream runs at 30.00 kHz.

