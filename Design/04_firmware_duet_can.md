# PowerDrive — Firmware Spec: Duet 3 CAN Expansion Protocol

Spec for making PowerDrive appear to RepRapFirmware (RRF) as a native Duet 3 CAN-FD expansion board
with one driver, so that it can be addressed as `<board>.0` in `M569`, `M906`, `M584` etc., and
receive motion as time-scheduled move segments, not step pulses.

**Status:** Phase A (link) implemented in `Firmware/PowerDrive/src/` and compiling; not yet tested on a bus (see section 16).
**Target host:** Duet 3 Mini 5+ running RRF 3.7.x, CAN at 1 Mbit/s, no bit-rate switching.
**Target machine:** CoreXY with five PowerDrives on CAN: A, B, Z1, Z2, E.

## 0. Sources and version pinning

The protocol is not a frozen public standard. It is defined by Duet3D's source code and changes between
RRF releases (message IDs were renumbered in 3.5.0-rc3; several messages were added in 3.7).
This spec was written against:

| Repository | Commit | Role |
|---|---|---|
| [Duet3D/CANlib](https://github.com/Duet3D/CANlib) | `96c1333` (2026-11-25) | Message IDs (`CanId.h`), layouts (`CanMessageFormats.h`), parameter tables (`CanMessageGenericTables.h`), `doc/` |
| [Duet3D/RepRapFirmware](https://github.com/Duet3D/RepRapFirmware) | `d9ae942` (2026-11-30, 3.7.1-rc.1) | Main-board side: `src/CAN/CanMotion.cpp`, `CanInterface.cpp`, `ExpansionManager.cpp` |
| [Duet3D/Duet3Expansion](https://github.com/Duet3D/Duet3Expansion) | `8fe8918` (2026-11-26) | Reference expansion-board firmware, incl. the EXP1HCL closed-loop board: `src/CAN/`, `src/Movement/`, `src/CommandProcessing/` |

Local clones are in `firmware-ref/`. File references below are relative to that folder.

**Licensing (decision needed, see OQ-F1):** all three repositories are GPLv3. Copying their code,
or compiling against their headers, makes the PowerDrive firmware GPLv3. The alternative is a clean
implementation of the wire format from this spec.

---

## 1. Physical and link layer

| Item | Requirement |
|---|---|
| Frame format | ISO CAN-FD only (classic CAN is not used, pre-ISO FD is not supported). Payloads up to 64 bytes. |
| Identifier | 29-bit extended IDs only |
| Nominal bit rate | 1 Mbit/s default. Duet defines timing in time quanta of a **48 MHz** CAN clock: 48 tq/bit, `nTseg1` = 36 (sample point ≈ 78 %), SJW = 11 tq (maximum). PowerDrive must reproduce the same sample point and SJW on its own CAN clock. |
| Bit-rate switching | Apply the `fastDataRate` / `tseg1Minus1` fields from each time-sync message (`CheckBrs`). The Mini 5+ always sends 0 (no BRS), but a 6HC can enable it with `M952 R`. The TLE9371 supports up to 5 Mbit/s data phase. |
| Rx timestamping | Required for time sync (§5). Received time-sync frames must be timestamped in hardware, preferably on the same timer that drives the motion clock. |
| Termination | `CAN_TERM` switchable 120 Ω, fitted only on the bus end nodes |

The bit timing can be changed by `setAddressAndNormalTiming` (`M952`), stored in NVM (§3).
This is a `CanTiming` struct expressed in 48 MHz quanta; convert to the PSOC CAN clock on load.

## 2. CAN identifier layout

(`CANlib/src/CanId.h`)

| Bits | Field | Notes |
|---|---|---|
| 28–16 | `messageType` (13 bits) | Also the bus priority: lower = higher priority. `emergencyStop` = 0, `timeSync` = 30, `movementLinearShaped` = 52 |
| 15 | `response` | 1 on replies to a request |
| 14–8 | `srcAddress` (7 bits) | |
| 7 | unused | 0 |
| 6–0 | `dstAddress` (7 bits) | 127 = broadcast |

Special addresses: 0 = main board (master), 127 = broadcast. 90–99 and 118–126 are reserved for Duet
board types, ATE and firmware recovery, so don't use them as PowerDrive addresses.

**Receive filters**, as in the reference firmware:
1. `dst == own address` → general Rx FIFO
2. `messageType == timeSync && dst == broadcast` → dedicated buffer with timestamp (bypasses the FIFO)
3. `dst == broadcast` → general Rx FIFO

Act only on messages whose `src` is 0 (the master). Ignore broadcast message types you don't handle.

## 3. Addressing and persistent settings

- Five PowerDrives share one bus, so each needs a unique address. PowerDrive currently has no address
  selection hardware, so the address is stored in the 24LC64 EEPROM (U16) (or PSOC flash) and set with:
  `M952 B<old> A<new>`. That sends `setAddressAndNormalTiming`, which carries
  `oldAddress`, `newAddress` and `newAddressInverted` as an integrity check. Timing is written
  only if `doSetTiming == 0xB6`. The new address takes effect after reset.
- **Commissioning:** connect one unprogrammed board at a time and readdress it before connecting
  the next. Two boards at the same default address will collide.
- Suggested default address: **50**. Suggested final map: A = 51, B = 52, Z1 = 53, Z2 = 54, E = 55.
- NVM contents: CAN address, `CanTiming`, and the drive calibration (§12.4).
- See **OQ-F2**: a rotary/DIP address switch or solder jumpers would make commissioning foolproof.

## 4. Payload encoding

- All multi-byte fields are **little-endian**, structs are **packed**. Floats are IEEE-754 binary32;
  `float16_t` fields are IEEE binary16.
- Bitfields follow GCC little-endian allocation: the first-declared field takes the least significant bits.
- **Request IDs:** most config requests start with a 12-bit `requestId`. Echo it in the reply.
  `0xFFE` = no reply wanted; `0xFFF` = accept always (used for error replies to malformed requests).
- **Generic messages** (`CanMessageGeneric`, used by `m569`, `m569p1`, `m569p2`, `m915`, `m959`, …):
  - The header is `requestId:12 | paramMap:20`.
  - Bit *n* of `paramMap` is set if the *n*-th entry of that message's parameter table
    (`CanMessageGenericTables.h`) is present.
  - Present parameters follow in table order, **unaligned**, with no padding.
  - Scalars use their natural size.
  - Arrays have a 1-byte element count followed by the elements.
  - Strings are NUL-terminated.
  - `LOCAL_DRIVER` is 1 byte, holding the driver number on this board, which is always 0 for PowerDrive.
  - Never read past the received data length.

## 5. Lifecycle and state machine

```
            power-up
               │
               ▼
     ┌─── WAIT_BUS ───┐   no timeSync / startup message seen yet → stay silent
     │                │
     ▼                │
   SYNCING  ◄─────────┼──────────── sync lost (no good sync > 2 s, or jitter > 10 ms)
     │ 10 consecutive good syncs    │
     ▼                              │
   ANNOUNCING  — announceV1 every status tick (250 ms) until acknowledgeAnnounce
     │                              │
     ▼                              │
   OPERATIONAL ─────────────────────┘
     │
     │ sync lost for > connection timeout (default 10 s, M959) → SAFE (bridges off),
     │ then re-announce with isReconnect=1, wasShutDown=1 once synced again
     ▼
```

### 5.1 Announce (`announceV1`, type 4525)

Send to the master with no request ID:

| Field | PowerDrive value |
|---|---|
| `timeSinceStarted` | ms since boot |
| `uniqueId[16]` | PSOC die unique ID, zero-padded to 16 bytes |
| `numDrivers` | 1 |
| `usesUf2Binary` | 0 |
| `isReconnect` / `wasShutDown` | see state machine |
| `noSmartDrivers` | 1 (PowerDrive does not emulate TMC registers) |
| `boardTypeAndFirmwareVersion[43]` | `"PowerDrive|<version>|<date><time>|<bootloader ver>"`, NUL-terminated, truncated to 43 chars. Keep the short name stable: RRF uses it to name firmware files and to recognise the board type. |

The master replies with `acknowledgeAnnounce` (6038). Stop announcing when it arrives.

### 5.2 Other lifecycle messages

| Message | Type | Action |
|---|---|---|
| `startup` | 10 | Master (re)booted. If more than 5 s since our boot or we were already configured: emergency-stop and reset. Otherwise just re-announce. |
| `emergencyStop` | 0 | **Immediately** disable the power stage, then reset. No reply. |
| `reset` | 2012 | Send a standard reply ("Board N resetting"), then put the outputs in a safe state and reset. |
| `controlledStop` | 20 | Not used by the reference firmware; ignore. |

## 6. Time synchronisation

All motion is scheduled in **master step clocks: 750 kHz (48 MHz / 64), 32-bit, wrapping.** Use
wrap-safe signed differences everywhere: `(int32_t)(a - b)`.

### 6.1 `timeSync` (type 30, broadcast every 211 ms)

| Field | Meaning |
|---|---|
| `timeSent` | Master clock when this message was queued |
| `lastTimeSent` | `timeSent` of the previous sync message |
| `lastTimeAcknowledgeDelay:16` | Delay from `lastTimeSent` until the previous message was actually transmitted and ACKed |
| `isPrinting:1` | Informational |
| `fastDataRate:3`, `tseg1Minus1:8` | BRS configuration (§1) |
| `realTime` | Unix seconds (present if length ≥ 16) |
| `movementDelay` | Cumulative movement delay / hiccup time in step clocks (present if length ≥ 20) |

### 6.2 Algorithm

This follows `Duet3Expansion/src/Movement/StepTimer.cpp::ProcessTimeSyncMessage`.

1. On receipt, compute `localRxTime` = local clock at hardware Rx timestamp, converted to 750 kHz ticks.
   Store it with `timeSent`.
2. When the next message arrives and its `lastTimeSent` matches the stored `timeSent` (and the delay is non-zero):
   `correctedMasterTime = prevTimeSent + lastTimeAcknowledgeDelay`
   `newOffset = prevLocalRxTime − correctedMasterTime`
3. `diff = newOffset − offset`.
   - If |diff| > 7500 ticks (10 ms) after the first sync, resync: set `syncCount = 0`.
   - During the first 10 good syncs, set `offset = newOffset` directly.
   - After that, run the PI loop: `errAcc += diff; offset += errAcc/64 + diff/4`.
4. **Synced** = 10 consecutive good syncs and the last one less than 2 s ago.
5. `masterTime(local) = local − offset`
   `movementTime(local) = local − offset − movementDelay`
   `movementDelay = max(value from sync message, own accumulated delay)` (§7.6).

**Clock source requirement:** PowerDrive needs a free-running timer whose rate is known exactly as a
rational multiple of 750 kHz, derived from the 16 MHz crystal. For example: 48 MHz from the PLL divided
by 64, or a faster timer with a fixed-point conversion. Crystal tolerance (tens of ppm) is absorbed by
the integral term.

## 7. Motion

### 7.1 `movementLinearShaped` (type 52)

The master sends one message per move to each board that has non-zero motion in that move.
It arrives at least 25 ms, and usually 50 ms or more, before `whenToExecute`.

| Offset | Field | Type | Meaning |
|---|---|---|---|
| 0 | `whenToExecute` | u32 | Start time in **movement time** (master clock − movementDelay) |
| 4 | `accelerationClocks` | u32 | Duration of acceleration phase |
| 8 | `steadyClocks` | u32 | Duration of constant-speed phase |
| 12 | `decelClocks` | u32 | Duration of deceleration phase |
| 16 | `extruderDrives:8` | bits | Bit *n* set → driver *n* is an extruder (value is float) |
|  | `numDrivers:4` | | Number of `perDrive` entries (1 for PowerDrive) |
|  | `seq:4` | | Sequence number, for duplicate detection |
|  | `zero1:8` | | |
|  | `usePressureAdvance:1` | | Apply PA to extruders |
|  | `useLateInputShaping:1` | | Apply the input shaper (§7.4) |
| 20 | `acceleration` | f32 | Normalised acceleration (total distance = 1), per clock² |
| 24 | `deceleration` | f32 | Normalised deceleration magnitude, per clock² |
| 28 | `perDrive[0]` | i32 or f32 | Net steps (axis), or extrusion in steps including fraction (extruder) |

The frame is 32 bytes for one driver.

**Duplicates:** if `(seq + 1) & 0xF == expectedSeq`, drop the message as a duplicate.
Otherwise set `expectedSeq = (seq + 1) & 0xF`, and count out-of-sequence gaps for diagnostics.

**Not synced:** drop the move and count it. RRF expects this and will report it.

### 7.2 Trajectory reconstruction

This follows `Duet3Expansion/src/Movement/Move.cpp::AddMove`.
Let `Ta, Ts, Td` be the phase durations, `T = Ta + Ts + Td` (if T == 0, set Ts = 1), and `a`, `d` the
normalised acceleration and deceleration.

```
v_top   = (1 + ½·a·Ta² + ½·d·Td²) / T
v_start = v_top − a·Ta
v_end   = v_top − d·Td
s_a     = v_start·Ta + ½·a·Ta²                (normalised distance at end of accel)
s_d0    = 1 − (v_end·Td + ½·d·Td²)            (normalised distance at start of decel)

s(τ) =  v_start·τ + ½·a·τ²                     0 ≤ τ < Ta
        s_a + v_top·(τ − Ta)                   Ta ≤ τ < Ta+Ts
        s_d0 + v_top·u − ½·d·u²,  u = τ−Ta−Ts  Ta+Ts ≤ τ ≤ T
```

Commanded position in steps = `P_start + N·s(τ)`, where `N = perDrive.steps`. Velocity and acceleration
feedforward come from the analytic derivatives `N·ds/dτ` and `N·d²s/dτ²`, scaled to steps/s and steps/s².

Rules:
- Keep the **integer** cumulative target `P_end = P_start + N` per move. Evaluate fractional positions only
  relative to the move start, so floating-point error never accumulates across moves.
- For extruders, accumulate the fractional part of `extrusion` exactly as RRF does, so the long-run
  extruded total matches.
- PowerDrive is a servo, so "steps" are virtual position units. Set `M92` (steps/mm) to suit the encoder
  resolution, and convert steps to encoder counts with one configured ratio.
- Moves are contiguous: if a move starts while the previous one is still executing, or before it starts,
  that's an error. Count it (the reference firmware's "step error 3") and drop the overlapping segments.

### 7.3 Driver mode handling

If a move arrives while the driver is **disabled**, enable it: the reference firmware calls
`EnableDrive()` when segments are added. RRF assumes the motor is energised before motion starts,
so enabling must complete inside the lead time (< 25 ms). Otherwise keep the bridges armed in idle.

### 7.4 Input shaping (`setInputShapingV1`, type 6062)

The payload is `numImpulses` (≤ 7) followed by pairs `{ float coefficient; u32 delayClocks }`.
If `useLateInputShaping` is set, the move is **superposed** once per impulse:
- each copy is scaled by `coefficient`;
- each copy is delayed by `delayClocks`;
- the copies' contributions are summed.

The coefficients sum to 1, so the net displacement is unchanged. Unshaped moves use a single impulse
{1.0, 0}. Implement this as a list of time-ordered quadratic segments per driver; overlapping segments
add their velocities.

Reply to the request with a standard reply (`ok`, or `error` if `numImpulses` > 7).

### 7.5 Pressure advance (extruder only)

- `setPressureAdvanceV2` (6070): `CanMessageMultipleDrivesRequest<ShortPressureAdvanceParameters>`
  with `k[2]` and `dk` as float16. It's a two-slope model:
  - `k0` applies up to advance distance `dk`;
  - slope `k1` applies above that;
  - see `ExtruderShaper`.
- `setPressureAdvanceV1` (6044): a single float `k`. Accept it for older masters.
- When `usePressureAdvance` is set, add the advance according to the reference
  `GetAverageAdvanceClocks` per acceleration/deceleration phase. This must match exactly, because RRF
  tracks extruder position.

### 7.6 Late moves and hiccups

If a move becomes due before it has been prepared:
- insert a delay by increasing the board's own `movementDelay`;
- report the new total in the next `boardStatusReportV1` (`hasMovementDelay = 1`). The master adopts the
  larger value and broadcasts it in time sync, so all boards shift together.

If the total inserted delay per event would exceed the reference limit, stop all motion and log an error
(`StopDrivers` in reference `Move.cpp`). Delay is never given back.

### 7.7 `stopMovement` (45) and `revertPosition` (47)

- `stopMovement`: `u16 whichDrives` (0xFFFF = all). Stop executing the current move immediately: hold the
  current setpoint (servo hold, not coast) and discard queued segments for those drives. Record the
  steps actually taken in the interrupted move.
- `revertPosition`: carries `whichDrives`, `clocksAllowed` (40 ms) and `finalStepCounts[]` (the net steps
  the master wanted for the last move).
  - For each listed driver: if it **overshot** (taken > wanted for positive moves, or taken < wanted for
    negative moves), create a corrective move of `wanted − taken` steps.
  - The reference uses: start = now + allowed/4, accel = decel = allowed/4, steady = allowed/8,
    `a = d = 1 / (Ta·(Ta + Ts))`.
  - Never correct undershoot.

### 7.8 Endstops and homing

**Correction to an earlier assumption:** endstop stops are **always decided by the main board**, even if
the endstop is wired to the expansion board.
- A remote endstop or stall is reported with `inputStateChangedV2`.
- The master then sends `stopMovement`, followed by `revertPosition` to undo the overshoot
  (`RepRapFirmware/src/CAN/CanMotion.cpp`, `GetUrgentMessage`).

Consequences:
- **Endstop switches belong on the Mini 5+.** Its own ISR detects the trigger, so a stop costs one CAN
  hop, not two. The revert removes any overshoot either way.
- **Sensorless homing from the encoder** is supported:
  - `enableStallEndstop` (6065) with `endstopType = typeEncoder` arms it;
  - on stall, send `inputStateChangedV2` with handle type `typeStallEndstop` (5), `states` bit set and
    `when` = low 16 bits of master time.
- Homing moves are "isolated" moves, so `useLateInputShaping` is always 0 for them.

## 8. Configuration messages (request → standard reply)

Every request addressed to this board gets exactly one **standard reply** (`standardReply`, 4510,
response bit set, dst = master), unless `requestId == 0xFFE`. The reply carries:
- `requestId:12`
- `resultCode:4` (a `GCodeResult`: 1 = ok, 2 = warning, 4 = error, 5 = errorNotSupported, …)
- `fragmentNumber:5`
- `numWords:2`
- `moreFollows:1`
- `extra:8`

Then up to 60 bytes of text. Split longer text into fragments; data words go only in fragment 0.
For an unknown type addressed to us, reply `error` with "Board N received unknown msg type T",
using `requestId = 0xFFF`. The master answers each request within 1 s (`UsualResponseTimeout`).

### 8.1 Required for a working axis

| Message | Type | G-code | PowerDrive handling |
|---|---|---|---|
| `returnInfo` | 6024 | `M115 B`, `M122 B` | `type` 0 firmware version, 1 board name, 4 bootloader name, 5 unique ID, 100+ diagnostics pages (`param` = M122 P). Diagnostics should include sync state/jitter, move counts, out-of-sequence count, hiccups, max prepare time, min/max lead time, bus errors, fault flags. |
| `m569` | 6018 | `M569 P<n>.0` | Generic, `M569Params`. **S** = direction (1 forward, 0 reverse); **R** = enable polarity (ignore); **D** = mode (map closed loop vs open loop); **T** = step timings (ignore, there are no pulses); **C** = chopper (ignore). A query with no params returns a status text. |
| `setMotorCurrents` | 6043 | `M906` | `MultipleDrivesRequest<float>`, mA: peak phase current limit |
| `setStandstillCurrentFactor` | 6045 | `M917` | Percent: holding-current limit at standstill |
| `setStepsPerMmAndMicrostepping` | 6042 | `M92`, `M350` | `MultipleDrivesRequest<StepsPerUnitAndMicrostepping>`. Store steps/mm (needed for PA). Microstepping is informational for a servo; accept it and echo it in the reply. |
| `setDriverStates` | 6023 | `M17`, `M18`/`M84`, idle timeout | `DriverStateControl`: 0 disabled (bridges off, or brake engaged then off after `idlePercent`-field delay), 1 idle (hold at idle %), 2 active |
| `setInputShapingV1` | 6062 | `M593` | §7.4 |
| `setPressureAdvanceV2` / `V1` | 6070 / 6044 | `M572` | §7.5 (only needed for the E drive, but accept on all) |
| `setConnectionTimeout` | 6071 | `M959` | Generic, `M959Params`: `T` seconds. Query returns "Board N connection timeout T seconds". |
| `setAddressAndNormalTiming` | 2010 | `M952` | §3 |
| `reset` | 2012 | `M999 B` | §5.2 |
| `m111` | 6066 | `M111 B` | Debug flags; can return ok with no action |

### 8.2 Closed-loop and drive-specific (phase D)

| Message | Type | G-code | Notes |
|---|---|---|---|
| `m569p1` | 6041 | `M569.1` | Closed-loop config. Table: **T** encoder type, **E** error thresholds [warn, fail], **C** counts per full step, **R/I/D** PID, **S** steps/rev, **V/A** velocity/acceleration feedforward, **Q** torque constant (Nm/A), **Y** encoder name, **B** standstill deadband. Map onto PowerDrive's position/velocity loop; reply `error` for values that don't fit. |
| `m569p6` | 6051 | `M569.6` | Tuning moves and status (`V` = tuning level). Runs PowerDrive's calibration sequence (§12.2). |
| `m569p4` | 6056 | `M569.4` | Torque mode: **T** Nm, **V** max speed |
| `m569p2` | 6050 | `M569.2 P R V` | Read/write a driver "register". **Use this as the escape hatch for PowerDrive-specific settings** (compensation enables and calibration commands §12.6, trajectory filter §11, PWM frequency, limits) through a documented virtual register map. |
| `m569p7` | 6052 | `M569.7` | Brake port / voltage / delay. Optional. |
| `startClosedLoopDataCollection` | 4015 | `M569.5` | Stream `closedLoopData` (4523) samples. Optional, but very useful for tuning. |
| `enableStallEndstop` | 6065 | `M574 … S4` | §7.8 |
| `m915` | 6020 | `M915` | Stall detection params. Map **S/R** to following-error stall action. |

### 8.3 Not applicable — reply `errorNotSupported`

Heaters, fans, GPIO, LED strips, filament monitors, accelerometer, inductive sensor, `m970` phase stepping (PowerDrive does its own waveform correction, §12).
Configure no such devices on PowerDrive boards in `config.g`.

## 9. Status reporting (board → master)

Sent every **250 ms** (`HeatSampleIntervalMillis`), staggered across boards. Announce takes the place of the
board-status slot until it is acknowledged.

| Message | Type | Content |
|---|---|---|
| `driversStatusReport` | 4519 | `numDriversReported = 1`, `hasClosedLoopData = 1`, then `ClosedLoopStatus`: `status` (u32 `StandardDriverStatus`), `averageCurrentFraction`, `maxCurrentFraction`, `rmsPositionError`, `maxAbsPositionError` (float16). Reset the min/max/RMS values each report. |
| `boardStatusReportV1` | 4530 | `hasVin` (bus voltage min/cur/max), `hasV12` (+12 V aux), `hasMcuTemp`, `hasClosedLoop = 1`, `hasMovementDelay` + `movementDelay` when it has increased (§7.6), else `neverUsedRam` |
| `event` | 102 | Sent **immediately** on a fault: `driver_error`, `driver_warning`, `driver_stall`, `overvoltage`, `undervoltage`, `board_temperature_warning`, `board_over_temperature`. `deviceNumber` = 0, short text. After an event, the reference firmware skips the next periodic driver report. |

Map PowerDrive faults onto `StandardDriverStatus` bits (`CANlib/src/RRF3Common.h`):

| Bit | Name | PowerDrive source |
|---|---|---|
| 0 / 1 | `otpw` / `ot` | Power-stage temperature: warn / trip tiers |
| 2–5 | `s2ga/b`, `s2vsa/b` | Hardware overcurrent / short detection (`FAULT_HW`), per phase if distinguishable |
| 6–7 | `ola/b` | Open-phase detection at enable |
| 8 | `stall` | Following error > fail threshold during motion |
| 9 | `externalDriverError` | eFuse / bus OV / UV / gate-driver fault |
| 10 | `closedLoopPositionWarning` | Following error > warn threshold |
| 11 | `closedLoopPositionNotMaintained` | Following error > fail threshold |
| 12 | `closedLoopNotTuned` | No valid commutation / tuning data in NVM |
| 13 | `closedLoopTuningError` | Last tuning failed |
| 14 | `closedLoopIllegalMove` | Move received while untuned |
| 16 | `standstill` | No active segment |

## 10. Safety behaviour

| Condition | Response |
|---|---|
| `emergencyStop` received | Power stage off within one control period, then reset |
| Sync lost (no good sync for > 2 s) | Reject new moves; finish nothing new; hold position |
| Sync lost for > connection timeout (default 10 s, `M959`) | Disable power stage (the reference board switches heaters off; for PowerDrive the hazard is the motor); re-announce with `wasShutDown = 1` on reconnection |
| CAN bus-off | Automatic recovery per ISO 11898; treat as sync loss |
| Following error > fail threshold | Hold or disable per `M569.1`/`M915` config, set status bits, send `driver_error` event |
| Late move beyond hiccup limit | Stop all drives, log step error |

The hardware fault path (`FAULT_HW` → PWM kill) stays independent of all of this (D-12).

## 11. PowerDrive extension: trajectory low-pass filter (optional)

An FIR smoothing stage applied to the reconstructed setpoint after input shaping. For example, two or three
cascaded moving averages at the control rate, with a 2–10 ms window.

Rules, required to keep RRF's position bookkeeping valid:
1. Apply it **only to moves with `useLateInputShaping = 1`.** Before an unshaped move (homing, probing,
   leadscrew adjustment, retract-only moves), let the filter tail drain completely.
2. Configure it identically on **all** drives, including E. Only then is the filtered toolpath geometrically
   consistent (CoreXY is linear).
3. Use a symmetric kernel normalised to 1, so final positions are unchanged and every axis has the same
   delay.
4. On `stopMovement`, flush the filter and hold the current filtered position.
   Revert step counts refer to *commanded* steps.

Configure it through `M569.2` virtual registers (§8.2). Corner rounding ≈ 0.18·v·T for a box window T at
corner speed v.

## 12. Drive calibration and compensation

Each PowerDrive is calibrated to the motor and machine it drives. The results are stored in U16
(24LC64, 8 KB) and applied in the control loop. All of these techniques are standard in industrial
servo drives; none of them depend on RRF beyond the tuning command and the status bits.

### 12.1 What is compensated

| # | Effect | Belongs to | Model / representation | When measured |
|---|---|---|---|---|
| C1 | TMR current-sensor offset | Board | Offset per phase (int16, ADC counts), after subtracting C11 | Every enable, and whenever the bridges are off for > 100 ms (offset drifts with temperature) |
| C2 | TMR current-sensor gain and cross-talk | Board | 4×4 gain matrix (float): own-phase gain plus coupling from neighbouring phase traces and output inductors | Once, at production test: inject a reference current into each phase in turn and read all four sensors |
| C3 | Dead-time / switching voltage error | Board | Voltage error vs. phase current, 16-point table per phase, plus soft-edge delay vs. current magnitude (§12.3) | Once per board; re-check after a power-stage repair |
| C4 | Winding resistance R and inductance L | Motor | R, L per phase (float); R is also tracked online for temperature | At calibration; R and L are re-checked quickly at each enable (§12.5) |
| C5 | Commutation offset (encoder zero vs. electrical zero) | Motor + mounting | One angle (int16, encoder counts) | At calibration; verified at each enable |
| C6 | Encoder nonlinearity (INL) | Encoder + magnet mounting | Correction vs. raw mechanical angle, 256 points/rev (int16 counts) | At calibration |
| C7 | Detent (cogging) torque | Motor | Electrical-angle harmonics up to k = 16 (cos/sin pairs) plus a per-rev residual table, 2048 × int8 | At calibration, after C6 |
| C8 | Torque-constant ripple k_t(θ) | Motor | Electrical-angle harmonics up to k = 16 | At calibration, after C6 |
| C9 | Current-loop gains | Motor | PI gains derived from R, L and the target bandwidth | Computed after C4 |
| C10 | Position/velocity-loop gains, load inertia | Motor + machine | PID gains, inertia J (float) | At calibration on the machine |
| C11 | Stray field of the encoder magnet (and rotor) in the TMR current sensors | Board + magnet + motor | Per leg: harmonics k = 1..4 of the mechanical angle (cos/sin pairs, float), plus one amplitude scale tracked online | At calibration, before C6 |

**Why the encoder matters most.** A 1.8° hybrid stepper has 50 pole pairs, so 1° mechanical = 50°
electrical. A 16-bit encoder gives about 1310 counts per electrical cycle (0.27° electrical per
count), which is enough resolution. But on-axis magnetic encoders typically have ±0.1–1° mechanical
INL, which is ±5–50° electrical. Without C6, encoder error swamps C7 and C8, and the commutation angle
is wrong by a position-dependent amount.

**Why the encoder magnet matters for current sensing (C11).** The four TMR sensors sit 15–22 mm from
the encoder and measure any external field. The field of the planned 3 × 1.5 mm magnet is estimated to
look like 0.6–1.2 A of winding current and 0.9–1.8 A of common mode, once per shaft turn (calculated,
see calc E in `02_design_calculations.md`). It must be corrected as follows:
- **Before protection.** Subtract C11 before the overcurrent and common-mode checks. Uncorrected, the
  magnet alone exceeds the default 0.3 A common-mode trip.
- **Before zeroing.** C1 is measured at one arbitrary shaft angle, so subtract C11(θ) first. The
  "offset too far from mid-scale" enable check must also use the corrected offset.
- **Track the amplitude.** An NdFeB magnet weakens by about 0.11 %/K, i.e. 4 % over 40 K (about 0.05 A
  here). The two leg currents of a winding sum to zero, so their measured sum contains only offset and
  stray field. Fit it against C11 at the known angle to update the scale, also while driving.
- **Clipping cannot be corrected.** Magnet field, motor stray field and phase current share the
  sensor's ±4 mT. Re-run `Calculations/current_sense.py` before choosing a larger magnet.

**Offset drift while enabled.** C1 can drift by up to ±120 µT (±0.6 A per leg) from −5 to 85 °C. While
the motor turns, the average of the true winding current over whole electrical cycles is the average
applied voltage / R, so the difference to the measured average is the offset. The leg sum gives a
second check, also at standstill.

### 12.2 Calibration sequence

Triggered by `M569.6 P<board>.0 V<bits>` (§8.2). RRF's existing bit meanings are kept
(`Duet3Expansion/src/ClosedLoop/ClosedLoop.h`):

| `V` bit | RRF meaning | PowerDrive steps |
|---|---|---|
| 1 | Basic tuning | S1–S3 |
| 2 | Encoder calibration | S3a–S7 (full calibration; runs S1–S3 first if they are not valid) |
| 4 | Calibration check | S8 |
| 64 | Step manoeuvre (PID tuning) | S9 |

Steps:

| Step | Action | Result |
|---|---|---|
| S1 | Bridges off: zero the TMR sensors (C1, with C11 subtracted if valid). Check the bus voltage. | Offsets |
| S2 | Standstill injection on each phase: a DC step, then a small AC current at several frequencies. Fit R from the DC level and L from the current slope / impedance. Check that the phases are balanced and none is open. | R, L (C4); sets the `ola/b` bits on failure; current-loop gains (C9) |
| S3 | Open-loop alignment: lock the field at known electrical angles, read the encoder; check direction and counts per full step. | Commutation offset (C5), direction, CPR check |
| S3a | **Magnet stray field:** rotate open-loop in *voltage* mode (no current feedback), slowly, one full mechanical revolution in each direction. Record all four leg sensors vs. mechanical angle. Motor current appears at multiples of the pole-pair number (50 for a 1.8° stepper), so the harmonics k = 1..4 are stray field. Cross-check on the bench: bridges off, shaft turned by hand. | C11 |
| S4 | **Encoder INL:** rotate open-loop, slowly (≤ 0.5 rev/s), at high current, one full mechanical revolution in each direction. The commanded field angle is the reference; at high current the load angle is small. Average both directions to cancel friction lag. Fit C6. | Encoder LUT |
| S5 | **Detent:** closed loop with C6 applied, constant low speed, one revolution in each direction. Record the q-current needed vs. angle and average both directions (removes friction). The angle-periodic part is the detent torque. Fit the harmonics, then the per-rev residual. | C7 |
| S6 | **k_t ripple:** closed loop at a constant moderate speed with low current. Back-EMF e(θ) = v_cmd − R·i − L·di/dt (with C3 applied to v_cmd). The shape of e(θ)/ω is the shape of k_t(θ). | C8 |
| S7 | Repeat S4 with C7/C8 applied; iterate once if the INL fit moved by more than 1 count rms. Then save (§12.4). | Final tables |
| S8 | **Check:** one revolution each way, closed loop, all compensation on. Report residual INL and following error rms/max in the reply text. | Pass/fail; `closedLoopTuningError` on fail |
| S9 | Step response for position/velocity-loop tuning and an acceleration test for inertia J. | C10 |

Rules:
- **Motion range.** S3–S8 move the motor by up to ±1 revolution around the start position and finish at
  the start position, so RRF's position stays valid. With a 20-tooth GT2 pulley that is ±40 mm of belt
  travel. The user must position the axis so that this is safe (e.g. centre of the bed). For Z and E
  the range is trivially safe.
- **On the machine, not on the bench.** Calibrate with the belts or leadscrew attached. The tables are
  indexed by motor angle, so only effects periodic in the motor revolution are learned. Load friction
  that is not periodic in the motor angle averages out over the two directions.
- **CoreXY.** A and B can be calibrated separately; each moves the toolhead diagonally.
- **Reply timing.** `M569.6` replies at once (the master's response timeout is 1 s). Calibration runs
  in the background; progress and result are reported through the `closedLoopNotTuned` /
  `closedLoopTuningError` status bits (§9) and through `M122 B<n>`. Moves received during calibration
  are rejected with `closedLoopIllegalMove`.
- **C3 (dead time)** is calibrated per board, not per motor, with `M569.2` register commands (§12.6).
  It needs the motor connected (as a load) but does not move it: DC currents at several levels are
  injected into one winding, and the voltage error is v_cmd − R·I. It runs at production test, or by
  hand after a power-stage repair.

### 12.3 Dead-time compensation and adaptive dead time

Target dead time is 20–50 ns with the silicon FETs (IQE013N04LM6CGSC), or about 5 ns with a
footprint-compatible GaN drop-in (D-37); to be confirmed by B3 in `02_design_calculations.md`. At
100 kHz and 48 V, 20–50 ns is a 0.1–0.25 V error per phase and 5 ns about 24 mV, compared with about
0.4 mV for one HRPWM step (80 ps).
Without compensation, dead time is the dominant cause of current distortion near zero crossings, and
of torque ripple at low speed.

- **Voltage compensation:** add v_err(i) from the C3 table to the voltage command, interpolated in
  current, not a hard sign() step (the transition is gradual near zero current).
- **Adaptive dead time per edge.** For a given current direction, one switching edge of each leg is
  hard (forced by the turning-on FET) and the other is soft (the load current swings the switch node
  during the dead time).
  - The hard edge only needs the shoot-through margin, so use the minimum dead time.
  - The soft edge's transition time grows as |i| falls: the load current has to swing roughly
  2 × Q_oss (about 90 nC with IQE013N04LM6CGSC), which takes about 60 ns at 1.5 A. Set its delay from the C3 soft-edge table, so
    that the switch node has finished swinging when the FET turns on.
  - Near zero current, the direction is uncertain: fall back to the symmetric (safe) dead time in a
    band of ±i_band (e.g. a few % of rated current).
- Requires independent placement of the high-side and low-side edges at HRPWM resolution (**OQ-F7**).
- The shoot-through margin (B3, including temperature and gate-driver mismatch) is a hard floor that
  no adaptive setting may go below.

### 12.4 Storage in U16 (24LC64, 8 KB)

U16 has a 2-byte word address and 32-byte pages; its I²C address is 0x50.

| Block | Contents | Size | Copies |
|---|---|---|---|
| Header | Magic, layout version, block directory | 32 B | 1 |
| Identity | CAN address, `CanTiming` (§3), board serial | 32 B | 2 (A/B) |
| Board | C1 defaults, C2 gains, C3 tables, production-test date | 256 B | 2 (A/B) |
| Motor | Motor fingerprint (§12.5), R, L, C5, C6 (512 B), C7 harmonics (128 B) + residual (2 KB), C8 harmonics (128 B), C9/C10 gains, C11 (132 B), J, calibration date, firmware version | ≈ 3.1 KB | 2 (A/B) |
| Total | | ≈ 6.9 KB | |

- Every block carries a CRC-32 and a sequence number. Writes go to the older copy; on boot, use the
  valid copy with the higher sequence number. A power loss during a write therefore never loses the
  previous calibration.
- Write only after a successful calibration or a `M569.2` save command. RRF's `M500` does not reach
  expansion boards.
- 1 M write cycles per cell is far more than calibration needs; no wear levelling is required.
- If U16 fails or reads blank, run with no compensation, set `closedLoopNotTuned`, and allow only
  open-loop moves if `M569 D` permits it.

### 12.5 Motor fingerprint and validity at power-up

Calibration belongs to one motor on one drive. On every enable:
1. Zero the current sensors (C1, with C11 subtracted at the present angle).
2. Quick R and L measurement (< 50 ms, standstill, no motion).
3. Read the encoder; check that the commutation offset is plausible (small alignment pulse, no visible
   motion).

If R or L differ from the stored values by more than a threshold (e.g. R ± 25 % after temperature
correction, L ± 20 %), or the alignment check fails, the motor or encoder has probably changed:
- set `closedLoopNotTuned`;
- send a `driver_warning` event with text such as "motor fingerprint mismatch, re-run M569.6 V2";
- run with no motor-specific compensation (C5 from the fresh alignment; C6–C8 off). C11 stays on,
  but is suspect if the magnet was changed: check it against the leg sum.

Track R online during operation from the d-axis voltage at standstill and low speed. It changes by
about +0.39 %/K with copper temperature; use it to adapt the current-loop gains and as a winding
temperature estimate.

### 12.6 Runtime use and `M569.2` registers

Order in the control loop:
1. Raw encoder → C6 → mechanical angle → electrical angle (with C5).
2. Trajectory setpoint (§7.2, plus §11 if enabled) → position/velocity loop (C10).
3. Torque command τ = loop output + J·a_ff − detent(θ) (C7).
4. i_q = τ / k_t(θ) (C8); i_d = 0 (or field weakening at high speed).
5. dq current loop (C9), with currents from the TMR sensors (C11, C1, C2 in that order, all
   before the protection checks).
6. Voltage command + v_err(i) (C3) → HRPWM, with per-edge dead time (§12.3).

Each compensation stage can be switched on and off for A/B testing through `M569.2` virtual registers.
That is how the benefit of each stage is measured.

| Register (proposed) | Meaning |
|---|---|
| `0x100` | Compensation enable bits: C3, C6, C7, C8, C11, adaptive dead time, R tracking |
| `0x101` | Start dead-time calibration (C3) |
| `0x102` | Save the current tables to U16 |
| `0x103` | Erase the motor block (forces recalibration) |
| `0x110`–`0x11F` | Read-only results: R, L, residual INL, detent amplitude, k_t ripple %, calibration date |

### 12.7 Validation

For each stage, compare on/off at constant low speed (e.g. 1, 5 and 20 mm/s), using `M569.5` data
collection (§8.2):
- following error, rms and peak;
- q-current ripple at 4× and 8× the electrical frequency;
- sound level with a microphone at a fixed distance, against the same motor on a TMC driver.

Acceptance targets are to be set after the first measurements; none of the projects surveyed in the
Duet or Klipper communities published such numbers.

## 13. Bus budget (Duet 3 Mini 5+, 1 Mbit/s, no BRS)

| Traffic | Frames/s | Bus time |
|---|---|---|
| Motion, ~3 frames per XY move (A, B, E) at 400 moves/s | 1200 | ~48 % |
| Status: 5 boards × 2 msgs × 4 Hz | 40 | ~1.5 % |
| Time sync | ~5 | < 0.5 % |
| Config replies | bursty, only during `config.g` | — |

A 32-byte FD frame takes about 0.4 ms at 1 Mbit/s. Plan for ≤ 500 moves/s, and set a slicer minimum
segment length of about 0.3–0.5 mm. Verify on the bus with `M122` (CAN section) and `M122 B<n>` on each drive.

## 14. Implementation phases

| Phase | Scope | Done when |
|---|---|---|
| A — link | CAN-FD bring-up, filters, ID codec, standard reply, `returnInfo`, `reset`, announce, time sync | Board appears in `M122` and the DWC board list; `M122 B51` shows stable sync with < 10 µs jitter |
| B — motion | `m569`, currents, steps/mm, driver states, `movementLinearShaped` (unshaped), stop/revert, status reports, safety §10 | `G1` moves on all 5 boards; homing on Mini endstops is repeatable; `M114` matches encoder |
| C — print features | Input shaping, pressure advance, hiccup handling, events | Prints at 100 mm/s with no hiccups or OOS messages in `M122` |
| D — closed loop | `M569.1/.2/.4/.6`, data collection, encoder stall homing, `M915`; calibration S1–S3a and S9, current-sensor stray-field correction (C11), U16 storage and fingerprint (§12.4–12.5) | `M569.6 V1` tune works; sensorless homing repeatable; calibration survives power cycles |
| E — compensation | §12: dead-time compensation and adaptive dead time (C3), encoder INL (C6), detent (C7), k_t ripple (C8), A/B registers | Each stage measurably reduces following error and current ripple at low speed (§12.7) |
| F — extras | Firmware update over CAN (`updateFirmware` → `firmwareBlockRequest/Response`, needs a CAN bootloader), BRS, trajectory filter §11 | `M997 B51` updates the drive |

**Test oracle:** a real Duet expansion board (EXP3HC or EXP1HCL) on the same bus is the most useful
debugging aid. Use a CAN-FD analyser to diff PowerDrive's replies and timing against it.

## 15. Open questions

| ID | Question |
|---|---|
| OQ-F1 | Licence: reuse Duet3Expansion code (firmware becomes GPLv3) or implement clean from this spec? |
| OQ-F2 | Address selection hardware (rotary/DIP switch or jumpers) versus NVM-only `M952` commissioning |
| OQ-F3 | ~~PSOC C3 CAN-FD controller: hardware Rx timestamp source, and can it share the 750 kHz motion timer?~~ **Resolved by design (section 16):** the controller's internal 16-bit timestamp counter (1 µs units at 1 Mbit/s) is used to back-date the 750 kHz timer read in the Rx interrupt. It does not need to share the timer. Verify jitter on the bus. |
| OQ-F4 | ~~Motion timer derivation from the 16 MHz crystal: exact 750 kHz or a fractional conversion~~ **Resolved:** exactly 750 kHz = 180 MHz PLL / 240 (peri divider `CLK_MOTION`, counter `TIMER_MOTION`, TCPWM group 0 cnt 4, 32 bit). |
| OQ-F5 | `M569.1` parameter semantics for PowerDrive's loop structure (and 3-phase BLDC vs 2-phase stepper mode) |
| OQ-F6 | Which RRF version to pin for the first release; track CANlib changes after that |
| OQ-F7 | PSOC C3 HRPWM: can the high-side and low-side edges of a leg be placed independently (asymmetric dead time per edge) at full HRPWM resolution? **Partly answered:** the PWM block has separate `DeadClocks` / `DeadClocks_compl` (and buffered copies swapped on terminal count) with HRPWM tick fields, so per-edge dead time at HRPWM resolution looks possible. HRPWM requires a 160/180 MHz (or 80/100, 200/240) counter clock, hence 180 MHz. To confirm on silicon. |
| OQ-F8 | Output stage is a series 2.2 µH inductor only (no filter capacitor), so the TMR sensors see motor current. Still open: ADC sampling at the PWM centre to avoid ripple aliasing, and switch-node dV/dt coupling into the TMR sensors, worse with GaN edges |
| OQ-F9 | Magnet mounting tolerance (centring, tilt); sets how much C6 must correct. Encoder is the TLI49012 (D-24), magnet 3 × 1.5 mm, diametric (`03_bom_candidates.md`) |
| OQ-F10 | Measure C11 on the first board: is the stray field as calculated, how much of it comes from the motor itself, and is the residual after correction below about 0.1 A per winding? |

## 16. Implementation notes (firmware, Phase A)

Source layout in `Firmware/PowerDrive/`:

| Path | Role |
|---|---|
| `src/duet/duet_wire.h` | CAN ID codec, message type numbers, DLC helpers, little-endian accessors |
| `src/duet/timesync.[ch]` | time-sync estimator (section 6.2), hardware independent |
| `src/duet/duet_node.[ch]` | protocol node: dispatch, standard reply with fragmentation, `returnInfo`, announce, startup/reset/emergency stop, lock supervision |
| `src/board/can_port.[ch]` | CANFD0 channel 1: bit timing, receive filters, Tx queue, Rx ring, hardware timestamping |
| `src/board/motion_clock.[ch]` | 750 kHz free-running clock |
| `src/board/eeprom.[ch]`, `nvm.[ch]` | U16 EEPROM driver and A/B-copy persistent settings (CAN address, timing) |
| `src/board/board.[ch]`, `board_info.h` | emergency stop, reset, unique ID, identity strings, M952 glue |
| `src/util/crc32.[ch]` | CRC-32 for the NVM blocks |

Clocking (`design.modus`): DPLL 180 MHz for CPU/PWM (HRPWM needs 160/180 MHz); FLL 48 MHz for the CAN clock (so
Duet's `CanTiming` values apply unchanged), USB and SCBs. CAN timing: prescaler 1, 36 + 11 + 1 quanta = 48 per bit,
sample point 77 %, SJW 11.

Decisions taken while implementing:
- **Announce timing.** The reference boards announce as soon as the bus is active (a `timeSync` or `startup` was seen), not after
  the 10-sync lock, so the main board finds them while still running `config.g`. PowerDrive does the same, every 250 ms until
  `acknowledgeAnnounce`. This supersedes the "SYNCING then ANNOUNCING" ordering in section 5.
- **Lock supervision** follows the reference: after any loss of lock, re-announce on regain with `isReconnect` set, and
  `wasShutDown` set if the connection timeout expired meanwhile.
- **Receive timestamps.** In the Rx interrupt the 750 kHz clock and the controller's timestamp counter are read back to back;
  the frame's start time is `clock - 0.75 * (counter_now - rxts)`. The controller timestamps at start of frame, matching the
  master's transmit timestamps.
- **Receive filters** are hardware classic filters on the destination field only (own address, broadcast); the source and message
  type are checked in software.
- **Diagnostics** (`M122 B<n>`): four parts (100..103): version, time sync state, CAN counters, drive placeholder.

**Address storage and `M952`** (`src/board/eeprom.*`, `src/board/nvm.*`): the 24LC64 is driven over SCB2 (400 kHz, 32 byte pages,
ACK polling for the write cycle). Settings are stored in CRC-32 protected, sequence-numbered A/B blocks as laid out in
`nvm.h` (header 0x0000, identity A/B 0x0020/0x0040; board and motor blocks reserved at 0x0100..). A write always goes to the older
copy and is read back immediately. The identity block holds the CAN address and the bit timing. At boot a valid identity
sets the address and timing; a blank or damaged EEPROM falls back to address 50 and the Duet default timing (so commission one
board at a time). `M952 B<old> A<new>` is accepted only for the board's current address, requires `newAddressInverted == ~newAddress`,
rejects timing the controller cannot run (tseg1/tseg2 of at least 2 quanta, period 8..385), and with neither an address nor
timing it reports the current settings. Changes take effect after a reset (`M999 B<n>`).

Not yet implemented: configuration messages (`m569`, currents, ...), status reports, motion. Unsupported configuration
requests are answered with `errorNotSupported`.

### Bring-up checklist (hardware needed)
1. Power the board from USB or a low bus voltage, connect CAN H/L to the Duet 3 Mini 5+ (termination at both ends).
2. `M122 B50` / `M115 B50` should answer (page "CAN" also shows the EEPROM state); the board should appear in the DWC board list.
3. `M122 B50` page "Time sync": state `operational`, synced `yes`, jitter within a few ticks (1 tick = 1.33 µs).
4. Commissioning: `M952 B50 A51`, then `M999 B50` and check `M115 B51`; power-cycle and confirm the address persists.
5. If frames do not arrive: check `rx`/`ignored` counters (page "CAN"), the 48 MHz CAN clock and the transceiver standby/term pins.

