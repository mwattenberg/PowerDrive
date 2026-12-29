# PowerDrive — Firmware: Motor Control (current loop)

Status: **implemented and compiling, not yet run on hardware.** Source: `Firmware/PowerDrive/src/drive/`.
The velocity and position loops, the encoder and the Duet motion glue are not written yet; this document covers
the baseline: PWM, current sensing, protection and the dq current controller.

## 1. Structure

| File | Role |
|---|---|
| `pwm.[ch]` | four HRPWM legs, safe/precharge/connected pin states |
| `drive.[ch]` | four fast per-winding interrupts + slow loop, protection, enable/fault state machine, parameters, telemetry |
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
- **Four ADC triggers per period, from the legs themselves.** Each leg's capture/compare 1 (CC1) raises a trigger a little before
  one carrier extreme: legs A and C on the down slope (CC1 = lead, MatchDown only, just before the valley), legs B and D on the up
  slope (CC1 = 900 - lead, MatchUp only, just before the peak). Default lead 180 clocks (1 us); `pwm_set_adc_lead()` changes it.
  Leg A's trigger comes at t = 0, B's at T/2 - lead, C's at T/4, D's at 3T/4 - lead, so a trigger arrives every ~T/4 (400 kHz).
  The compares are buffered with `SwapUnderflowOverflow`, so a new duty is taken over at both extremes.
- Each trigger starts its own SAR group (design.modus): group 0 = winding 1 valley (VBUS, A, B), group 3 = winding 1 peak (A, B),
  group 4 = winding 2 valley (C, D), group 5 = winding 2 peak (C, D). The sample-and-hold of a group's channels opens at the same
  instant; the conversions follow one after the other.
- **Fast interrupts** (one per group done, priority 1): read the winding's two leg currents, trip check, `v = v_ff + Kp*(i_ref - i)`,
  `duty = 0.5 +- v/(2 Vbus)`, write both compares. Each winding is therefore updated twice per period at the carrier extremes, which
  halves the control latency compared with one update per period (about 0.75 T instead of 1.5 T from sample to effect).
- **Slow interrupt** (software-pended from the group 0 interrupt, priority 2 on the unused group 7 line): once per period. VBUS /
  common-mode / tracking protection, Park of the measured winding currents, slewed references, `cc_step` (feed-forward, optional
  dq integral trim), hand-over to the fast loops. Known limitation: the two winding currents it uses were sampled up to ~T/4 apart,
  an angle error of omega_e * dt that is negligible at stepper speeds.
- **Telemetry stays out of the control interrupts.** The fast interrupts publish only what the slow loop needs (winding and
  common-mode current); the slow loop publishes only its control state (`id`, `iq`, the slewed references). Everything shown is
  derived on demand from the ADC result and PWM compare registers by accessors in `drive.h` (`drive_winding_current()`,
  `drive_vbus()`, `drive_winding_modulation()`, ...). PowerScope calls them from its stream interrupt at the lowest priority
  (`ps_channels.c`), the PowerBench `jl_*` mirrors from the main loop. PowerScope falling behind its rate is the sign that the
  CPU is overloaded. `drive_loop_khz()` (main-loop passes per ms) is a coarse load indicator: it falls as the interrupts take more.
- **Sensor offsets** are estimated in the main loop from the ADC results while the gates are off (time constant follows the
  main-loop rate, about 10..30 ms).
- **CPU load, measured** (Release build, bare kit, main-loop iteration rate with and without the control interrupts running):
  OFF 26.5 %, open loop 36.8 %. Earlier versions measured 55 % and 51 % before the offset estimate and per-leg conversions were
  moved out of the interrupts. Lessons from profiling: a cycle counter inside the interrupts understated the load (entry and exit
  cost 39 cycles with an empty handler and 84 when it uses the FPU while the main loop has an FPU context, against the 30 we
  assumed), and moving work from the fast interrupts into the slow loop only moves it. Work with no timing requirement belongs in
  the main loop. A fixed-point fast loop saved about 30 % of the fast interrupt but was not kept (`integer-fast-loop.patch`).
- **Open-loop mode** (`DRIVE_MODE_OPEN_LOOP`, `jl_mode = 3`): `ol_mod`, `ol_freq_hz`, `ol_offset_turns` go straight to the duties once
  per period from the slow loop; only the group 0 interrupt runs, the other three are disabled. All trips except the emergency
  stop are ignored and enabling skips the offset, parameter and Vbus checks: the operator is responsible. The `jl_*` scalar
  variables (command and status mirrors, copied by `drive_poll()`) exist because PowerBench can only access scalar globals.
  A known open item: switching to a current mode while running trips `ISR_OVERRUN` (the slow loop occasionally runs longer than a period).

### Modulation of a winding

Each winding is driven by two legs with **mirrored duty about 50 %**, `dX = 0.5 + m/2` and `dY = 0.5 - m/2` (`m = v/Vbus`), on aligned carriers. The
winding voltage is then a **3-level** waveform (+Vbus, 0, -Vbus) whose ripple has **twice the PWM frequency**, and the high-side pulses of
the two legs nest symmetrically about the same centre. That is the low-ripple (unipolar) scheme; it depends on the carrier alignment above.
The two windings are **interleaved by a quarter of a PWM period** (90 degrees of the carrier; winding 2 = legs C, D, behind winding 1).
Reason: with mirrored duty on a shared carrier, the DC-link current of one bridge flows in two pulses per period, centred a quarter
period either side of the carrier peak whatever the modulation depth. A half-period shift would put the second bridge's pulses exactly
on top of the first one's (no gain over aligned carriers); a quarter-period shift spreads the four pulses evenly, so the DC-link ripple
is at 4x the PWM frequency. The shift comes from the master sync counter: its period event reloads legs A, B and its compare-0 match
(450 clocks later) reloads legs C, D (`design.modus`), so there is no drift between the windings. `pwm_set_duty()` keeps its meaning:
the value is always the leg's high-side duty.
The ADC sample instant (leg A's valley) stays correct for both windings: the instants where a winding's ripple current equals its
average (pulse centres and gap centres of its 3-level voltage) lie every quarter period, and a quarter-period shift maps that set onto itself.
**Caveat, switching noise at the sample instant:** winding 1's switching edges cluster around T/4 and 3T/4 (at +-m1*T/4), winding 2's
around 0 and T/2 (at +-m2*T/4). The sample at leg A's valley is therefore m2*T/4 away from the nearest winding-2 edge: no margin when
winding 2 is near zero modulation (C and D then switch together there, which the differential (iC-iD) mostly rejects). A clean window
exists only while m1+m2 < 1. The trigger offset (`pwm_set_adc_trigger_offset`) is the lever; to be tuned on the real power stage.
Measured on a scope: winding 2 pulse centres 2500 ns behind winding 1 (exactly T/4 at 100 kHz), spread 3 ns, duties within 0.5 %.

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

Each leg has a TLI5572-AE04E1 TMR sensor on `+3.3VA`, ADC reference = VDDA (ratiometric). The winding current is the **average of its
two leg sensors**, `i_w = (iX − iY)/2`; all channels are captured at the **same instant** (the PSC3 sample-and-hold of every channel opens on the one trigger, only the conversions run in sequence), so the four currents have no relative skew; the **common-mode** current `(iX + iY)/2` must be zero and trips as a ground-fault check.
Sensor offsets are tracked whenever the gates are off (EMA, 10 ms time constant, valid after 20 ms) and frozen while driving; an
offset more than 400 counts from mid-scale blocks enabling (missing or failed sensor).

> **Open and critical: the current scale.** How many mT the sensor sees per ampere depends on the copper under the sensor.
> `TMR_MT_PER_AMP_ASSUMED = 0.20` in `drive_config.h` is calculated from the rev 2 copper, not measured (it gives about 12 mA per count),
> so every current and every limit is only as good as that value until the scale is calibrated (Design/04 item C2). Per-leg scale and sign are
> runtime parameters (`i_amps_per_count[]`, `i_sign[]`). Keep the first runs at low bus voltage and a low current limit.

> **With the encoder magnet fitted:** the sensors also measure its field, estimated at 0.9-1.8 A of common mode over one shaft turn.
> Until the correction (Design/04 item C11) is implemented, expect false `COMMON_MODE` trips and wrong currents once the shaft turns.

## 5. Controller

The winding is the integrator. With a model of the winding (`R`, `L`, rotor flux `psi`) the controller commands the voltage the
winding needs, and the inductance integrates the small remaining error. The work is a **cascade** so that the part that must run fast
is tiny (`current_ctrl.h`):

```
outer loop (field oriented, slow):  Park of the measured currents, slewed dq references, optional dq integral trim,
                                    inverse Park, and the model feed-forward per winding
    i_alpha_ref = id_ref*cos - iq_ref*sin           i_beta_ref = id_ref*sin + iq_ref*cos
    v_ff_alpha = R*i_alpha_ref - we*L*i_beta_ref  - we*psi*sin(theta) + trim_alpha
    v_ff_beta  = R*i_beta_ref  + we*L*i_alpha_ref + we*psi*cos(theta) + trim_beta

inner loop (per winding, fast, no transforms):
    v = v_ff + Kp*(i_ref - i)          limited to +-Vbus*(duty_max - duty_min)*0.98      Kp = L * 2*pi * bandwidth
```

The outer loop runs in the slow interrupt and the inner loop in the four fast ones (section 2). The refactor is numerically identical to the former dq form
(checked against it on random inputs, difference 3e-14 V); the one behaviour change is that saturation is now per winding, which is
what the two independent H-bridges can deliver, instead of a limit on the voltage vector.

- **One tuning constant:** the current-loop bandwidth (default 1 kHz). It is a PI controller whose zero cancels the winding pole,
  without an integrator state that can wind up.
- Feed-forward uses the references (clean signals); only the P term sees measurement noise.
- Optional integrator `ki` (default 0): clamped to a quarter of the voltage limit, frozen while saturated. It only removes the
  steady-state error from a wrong `R` (Design/04 section 12.5: R will be tracked online).
- Each winding's voltage is limited to `Vbus * (duty_max − duty_min) * 0.98`; the winding sees `(dX − dY) * Vbus`, both legs moving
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
| `ISR_OVERRUN` | the slow loop still running when the next period's request arrives, three times in a row |
| `EFUSE` | the input eFuse is not power-good (fitted eFuse only); also reported as `block_reason` when an enable is refused |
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
5. Raise the bandwidth stepwise while watching `jl_overruns`, `jl_loop_khz` and the current noise; try `mode = RAMP` at low `freq_e_hz`.

## 9. Not yet done

- Stray-field correction of the current sensors against the encoder angle (Design/04 item C11), applied before the protection checks,
  the enable-time zeroing and the offset plausibility check.
- Velocity and position loops, using the angle in the controller (the SPI driver is done, section 12), commutation offset: next.
- Dead-time voltage compensation (calibration C3) and adaptive dead time; at 44 ns and 12 V the dead-time error is about
  `Vbus * t_dead * f_pwm ≈ 53 mV` per edge pair, noticeable at low current.
- Online R tracking, motor identification (Design/04 section 12.2 S1..S3).
- Temperature and 5 V monitoring (the slow ADC group is configured but not triggered), `FAULT_HW` readback, and connecting the eFuse
  telemetry/faults (section 11) to the drive state machine (`FAULT`/`PWRGD` pins, `STATUS_FAULTS`).
- Duet glue: `setMotorCurrents`, `setDriverStates`, `m569`; `board_safe_state()` still just trips.

## 10. Verified on a scope (bench build, bare PSC3M6 kit)

`make build BENCH=3` runs a fixed pattern with a different duty on each of the eight pins, so a capture identifies its pins by duty alone.
Four scope channels (500 MS/s) against the programmed pattern. Measured with the rev 1 pin mapping (legs A and B on P8.0..P8.3);
rev 2 moves them to P8.4..P8.7 (same TCPWM outputs and trigger mux), not measured there yet:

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

## 11. Input eFuse (XDP720) over PMBus

`src/board/xdp720.c/.h`, on the internal I2C bus (SCB2, P7.0 SCL / P7.1 SDA) that the EEPROM shares through `src/board/i2c_bus.c`
(one master context; main-loop context only). **Written from the preliminary datasheet v0.98 without the part: nothing has run on
hardware.** The bring-up checklist is at the bottom of `xdp720.h`.

- **Address 0x10** (ADDR pin open = PRIMARY, PMBUS_CFG default). `xdp720_init()` probes it; if it does not answer, every call is a no-op.
- **Telemetry** `xdp720_poll()` (main loop) reads one register per call, at most every 5 ms: VIN, VOUT, IOUT, PIN, MOSFET and
  controller temperature, STATUS_WORD, STATUS_FAULTS, STATUS_WARNS. Direct-format coefficients from Table 14 are applied inside
  (V: m 4653 R -2; I: m 24668 R -4; P: m 4486 R -1; temperatures with offsets). Current and power depend on the IMON resistor
  (`rimon_kohm`, **2 k is the datasheet example, confirm against the schematic**) and gain (18.2 uA/A default).
- **Configuration** `xdp720_configure()` writes the input UV/OV fault and warning limits, the overcurrent warning, system, local
  and severe overcurrent limits, start-up current, OVIN backup limit and IMON gain. It runs at every start (volatile memory only;
  OTP is deliberately not touched). Proposed values (`xdp720_config_defaults`, review under OQ-32): UV fault 20 V / warn 22 V,
  OV fault 58 V / warn 54 V, OC warn 15 A, system OC 25 A, local OC 30 A, severe OC 44 A.
- Also: `xdp720_clear_faults()`, `xdp720_set_output()` (OPERATION), `xdp720_read_iout_peak()`, FAULT and PWRGD pin readers, raw word
  access.
- **Not implemented yet:** PEC, READ_EIN energy (block read), other peak/valley values, SMBALERT/ARA, fault enable/mask, GPO
  and timer configuration, secondary-device settings. The configuration bit positions come from the datasheet's electrical table
  (the register bit-field chapter is not in v0.98); read every register back on the first board.
- **In the state machine:** with the eFuse present (it answered at start-up), an enable is refused with `block_reason = EFUSE` unless
  PWRGD is high, and losing PWRGD in `PRECHARGE` or `RUN` trips `EFUSE` (gates off, `FAULT`). PWRGD also drops on every eFuse fault,
  so the cause is in `jl_efuse_faults` (STATUS_FAULTS). Without the part (bare kit) nothing is required. Open-loop mode ignores it
  like every other protection. Clearing the drive fault does not clear the eFuse: call `xdp720_clear_faults()` first (not yet
  wired to a command).

## 12. Position sensor (TLI49012) over SPI

`src/board/tli49012.c/.h`, from the datasheet chapter 4.5.1 (not yet run on hardware). The on-board sensor uses SCB0 as SPI master on P9.0..P9.3
(design.modus: mode 1, MSB first, 16 bit words, 5 Mbit/s). A transfer is one 32 bit frame (two words, nCS low):
`address[7:1] R/W data[15:0] CRC8` out, `status[7:0] data[15:0] CRC8` back. Both CRCs are SAE J1850 and the response CRC is
checked (the sensor inverts it to flag a read it could not serve). In-frame reads return the data in the same frame.
API: `tli49012_read_register`, `tli49012_write_register`, `tli49012_read_angle`, `tli49012_stats` (status byte, frame, CRC,
timeout and frame error counters). About 7 us per frame, blocking, one context only.

Rev 2 adds a second, independent SPI for an external sensor on J7 (for example on the output shaft of a gearbox): SCB5 on P8.0 nCS,
P8.1 MOSI, P8.2 MISO, P8.3 SCLK, alias `SPI2` in design.modus. SCB5 is clocked from peripheral group 6, not group 4 like SCB0. The driver
still handles only the on-board sensor; it needs a second instance (own context and SCB) to read both.

Registers from the user manual (`infineon-tlx49012-usermanual-en.pdf`, chapter 8): angle_pred 0x0C (16 bit, 65536 = 360 deg,
used for commutation), angle_vel 0x0E (signed, 0.112 counts per rpm), plus the LUT angle 0x0F, the IFE-latched angle and
velocity 0x0A/0x0B, field strength 0x15, temperature 0x25. All allow the in-frame read.
Not implemented: next-frame/extended access, the IFE synchronisation pin, sensor configuration, NVM programming.

## 13. First bring-up with a stepper, read-back in PowerBench

`src/board/bringup.c` mirrors both devices into scalar globals (`bringup_poll()` from the main loop: sensor about every
millisecond, eFuse registers one per 5 ms). Together with the drive's own `jl_i_w1`, `jl_i_w2`, `jl_vbus_v`, `jl_state`, `jl_faults`,
`jl_block_reason`, `jl_overruns` this is the whole commissioning set.

| group | variables |
|---|---|
| command | `jl_mode` (3 = open loop), `jl_ol_mod`, `jl_ol_freq_hz`, `jl_ol_offset_turns`, `jl_enable`, `jl_clear_fault` |
| winding current | `jl_i_w1`, `jl_i_w2` (DC at zero frequency), `jl_vbus_v` |
| encoder | `jl_enc_angle_deg`, `jl_enc_rpm`, `jl_enc_theta_e_turns` (electrical, raw) vs `jl_cmd_theta_e_turns` (commanded), `jl_enc_status`, `jl_enc_ok`, `jl_enc_mag_ok`, `jl_enc_vec_len`, counters `jl_enc_frames/crc_errors/timeouts/frame_errors`, command `jl_enc_clear_status` |
| eFuse | `jl_efuse_present`, `jl_efuse_pgood`, `jl_efuse_fault_pin`, `jl_efuse_vin_v`, `_vout_v`, `_iout_a`, `_pin_w`, `_temp_mosfet_c`, `_temp_ctrl_c`, `_status_word`, `_faults`, `_warnings`, `_bus_errors`, command `jl_efuse_clear_faults` |

Sequence (bus 12 V first):

1. Power up with the gates off: `jl_efuse_present = 1`, `jl_efuse_pgood = 1`, `jl_efuse_vin_v` equals the supply, `jl_efuse_faults = 0`; `jl_enc_ok = 1`,
   `jl_enc_mag_ok = 1`, `jl_enc_crc_errors` constant. Write `jl_enc_clear_status = 1` once to clear the power-up RST bit.
2. `jl_mode = 3`, `jl_ol_freq_hz = 0`, `jl_ol_mod` about 0.05, `jl_enable = 1`: DC winding currents show in `jl_i_w1` / `jl_i_w2`
   (check sign and `V/R`), compare `jl_efuse_iout_a` with the sum of what the supply delivers. Step `jl_ol_offset_turns`: the rotor
   moves to each field angle and `jl_enc_angle_deg` follows (direction and 4 steps per electrical cycle).
3. Raise `jl_ol_freq_hz` slowly: `jl_enc_rpm = 60 * f / pole pairs` (50 for a 1.8 deg motor), and `jl_enc_theta_e_turns` follows
   `jl_cmd_theta_e_turns` with a constant lag. Their difference at standstill with a light load is the commutation offset.

Reading the sensor from the main loop means it must not also be used from an interrupt (one SPI context).
Not covered: the encoder is not yet used by the controller; `jl_enc_temp_raw` is the unscaled register.
