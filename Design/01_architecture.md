# PowerDrive — Architecture (Phase 1)

Inputs: [00_requirements.md](00_requirements.md). No numbers here are final — this document
fixes *structure and interfaces*, not values.

## 1. Structure decision: hierarchical

**PowerDrive is a hierarchical design.** The decisive argument is repetition: the phase leg
(gate driver + half-bridge + current sensor + output filter) appears **four times, identically**
(decision D-01). Drawing it once as a hierarchical sheet and instantiating it four times means:

- one drawing to review, one place to fix a bug — instead of four copies that silently diverge;
- reference designators scoped per instance, so no cross-instance collisions;
- the four instances can be validated once and trusted;
- the PCB layout can reuse the same placement/routing pattern per leg.

Secondary arguments: the design will exceed ~200 components and spans four distinct domains
(high-voltage power, low-voltage analog, digital/MCU, comms) that can be worked on — including
by separate agents — once the interfaces below are frozen.

A flat design was considered and rejected: at four repeated legs it would mean four hand-copied
identical circuits on one oversized sheet, which is exactly the failure mode hierarchy exists
to prevent.

## 2. Block diagram

```mermaid
flowchart LR
    subgraph IN["Power Input & Protection"]
        CONN["48 V in<br/>J101"] --> FUSE["SMD fuse"] --> TVS["TVS clamp"] --> RAW(("VBUS"))
        RAW --> Q7["Q7 low-side FET<br/>inrush ramp +<br/>emergency off"]
        Q7 --> BULK["DC-link bulk<br/>electrolytics + ceramics<br/>(behind Q7)"]
    end

    BULK -->|VBUS / PGND_SW| LEGA["Phase Leg A"]
    BULK --> LEGB["Phase Leg B"]
    BULK --> LEGC["Phase Leg C"]
    BULK --> LEGD["Phase Leg D<br/>(brake chopper /<br/>4th stepper phase)"]

    RAW -->|ahead of Q7| AUX

    subgraph AUX["Auxiliary Supply"]
        BUCK["48 V → 12 V<br/>(VDrv)"] --> REG3["12 V → 3V3"] --> LCF["LC filter"] --> A3V3["+3V3A"]
    end

    AUX -->|+12V VDrv| LEGA & LEGB & LEGC & LEGD
    AUX -->|+3V3| MCU & HK & COMM
    A3V3 -->|+3V3A| LEGA & LEGB & LEGC & LEGD

    MCU["MCU — PSOC C3 M5"] -->|PWM_xH/xL, EN| LEGA & LEGB & LEGC & LEGD
    LEGA & LEGB & LEGC & LEGD -->|ISENSE_x| MCU
    LEGA & LEGB & LEGC & LEGD -->|nFAULT wired-OR| HK

    HK["Housekeeping & Protection<br/>OVP / UVLO / OTP<br/>bus + 12 V sense<br/>fault latch, VREF"] <--> MCU
    HK -->|PWR_EN hardware latch| Q7
    COMM["Comms & I/O<br/>CAN-FD / UART / debug<br/>encoder & hall inputs"] <--> MCU

    LEGA --> MOT["Motor / brake resistor<br/>connector"]
    LEGB --> MOT
    LEGC --> MOT
    LEGD --> MOT
```

## 3. Sheet tree

```
PowerDrive.kicad_sch                     root — sheet symbols + inter-sheet nets only
├── power_input.kicad_sch          ×1    connector, protection, DC-link bulk
├── aux_supply.kicad_sch           ×1    48 V → 12 V → 5 V → 3V3 / 3V3A
├── mcu.kicad_sch                  ×1    PSOC C3 M5, decoupling, clock, boot, debug
├── comms_io.kicad_sch             ×1    CAN-FD / UART, encoder & hall inputs, user I/O
├── housekeeping.kicad_sch         ×1    bus-voltage sense, temp sense, fault latch, VREF
└── phase_leg.kicad_sch            ×4    instances A, B, C, D
```

The root sheet carries **no circuitry** — only sheet symbols and the wiring between them. This
keeps the top level readable as a system diagram and is what makes parallel per-sheet work safe.

### Reference designator scheme

Per-sheet numeric blocks, so a reference immediately identifies its sheet and, for the legs,
its instance:

| Sheet | Range | Example |
|---|---|---|
| power_input | 1xx | C101, D101, J101 |
| aux_supply | 2xx | U201, L201 |
| mcu | 3xx | U301, C301 |
| comms_io | 4xx | U401, J401 |
| housekeeping | 5xx | U501, R501 |
| phase_leg A / B / C / D | 6xx / 7xx / 8xx / 9xx | Q601, Q701, U801, R901 |

## 4. Sheet interfaces

The tables below are the **contract**. Phase 4 sheet pins must match them exactly; two agents
may build two sheets in parallel only because this boundary is frozen.

Direction is from the child sheet's point of view.

### 4.1 `phase_leg` (×4 — the reusable core)

Contains: junction-isolated half-bridge gate driver + bootstrap, high-side and low-side 100 V
N-channel FETs with gate resistors, local high-frequency DC-link decoupling, TMR current sensor,
and the output EMI filter.

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS` | in | power | DC link, 48 V nom / 60 V max |
| `PGND_SW` | in | power | **Switched** power ground — returns through Q7, not directly to input ground |
| `+12V` | in | power | Gate-drive supply, also feeds bootstrap |
| `+3V3` | in | power | Driver logic supply / sensor supply |
| `+3V3A` | in | power | Analog supply for the TMR sensor front end |
| `AGND` | in | power | Analog ground reference for `ISENSE` |
| `PWM_H` | in | digital | High-side PWM (complementary pair, dead time from MCU and/or driver) |
| `PWM_L` | in | digital | Low-side PWM |
| `EN` | in | digital | Driver enable / safe-state control |
| `nFAULT` | out | open-drain | Driver fault (UVLO, OC, thermal) — wired-OR across all four legs |
| `ISENSE` | out | analog | Phase current, ratiometric around mid-supply, to MCU ADC |
| `PHASE_OUT` | out | power | Filtered phase output to the motor/brake connector |

Design note — brake chopper: leg D is electrically identical to A–C. In BLDC mode its
`PHASE_OUT` drives the brake resistor (resistor to `VBUS`, low-side switch chopping to `PGND`);
in stepper mode it is simply the fourth phase. No hardware difference, only firmware.

Design note — leg-local decoupling: each leg carries its own ceramic DC-link capacitance so the
commutation loop closes inside the sheet and does not depend on the bulk bank. This is a layout
requirement expressed in the schematic, and it must be annotated as such.

### 4.2 `power_input`

Chain, in order (D-08): connector J101 → SMD fuse → TVS clamp → `VBUS` node → **aux-supply tap
(ahead of the disconnect)** → Q7 low-side FET → DC-link bulk electrolytics + ceramics → legs.

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS` | out | power | Fused, clamped DC link — feeds both the aux supply and the bulk bank |
| `PGND_IN` | out | power | Input-side power ground (connector return, Q7 source) |
| `PGND_SW` | out | power | Switched power ground — Q7 drain; return for bulk caps and all four legs |
| `VBUS_SENSE` | out | analog | Divided bus voltage → housekeeping (OVP, bus UVLO, ADC) |
| `PWR_EN` | in | digital | Q7 gate control: inrush ramp on, hard off on fault. Driven by the housekeeping hardware latch, *not* directly by the MCU |
| `PWR_STAT` | out | digital | Disconnect state / precharge-complete indication |
| `IDC_SENSE` | out | analog | *(optional, OQ-10)* Total DC-link current, sensed in the Q7 return path |

**Grounding consequence of the low-side disconnect (D-09/D-10).** `PGND_SW` is a switched node:
when Q7 is off, the entire power-stage return floats up toward `VBUS` through the bulk bank.
This is not a detail that can be deferred to layout — it changes the schematic:

- `PGND_SW` and `PGND_IN` are **separate nets** and must be drawn as such everywhere.
- Anything that crosses between the switched and unswitched domains — `PWM_*`, `EN`, `nFAULT`,
  `ISENSE_*` — needs its reference domain checked. Signals referenced to `PGND_SW` are not valid
  while Q7 is off.
- Q7's gate driver is referenced to `PGND_IN`, so it is a plain low-side driver — no bootstrap.
- The gate drivers' own `COM`/return in each leg must be tied to the domain the calculation in
  B-group assumes; state it explicitly on the `phase_leg` sheet.
- Q7 carries the **full DC-link current**: its RDS(on) adds directly to the loss budget, and the
  inrush ramp is an SOA event (see calc D9/D10).

### 4.3 `aux_supply`

Rail chain — **no 5 V rail**:

```
VBUS (48 V nom, 60 V max, ahead of Q7)
  → buck →  +12V   "VDrv"   gate-drive rail
            → +3V3           MCU / digital
              → LC filter → +3V3A   TMR current sensors + MCU analog domain
```

`+3V3A` is derived from `+3V3` through an LC filter rather than a separate regulator, so the two
rails share a DC level and the analog domain is quiet by filtering, not by regulation. The
filter's series element must be sized for the analog load current without an appreciable drop —
if the drop matters, the sensor's ratiometric reference must track it (see calcs C5, E2).

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS`, `PGND_IN` | in | power | Input to the 48 V → 12 V stage, tapped **ahead of Q7** (D-11) |
| `+12V` | out | power | Gate-drive rail (`VDrv`) |
| `+3V3` | out | power | Digital rail, from the 12 V rail |
| `+3V3A` | out | power | LC-filtered analog rail, from `+3V3` |
| `GND`, `AGND` | out | power | Signal and analog grounds |
| `VDRV_SENSE` | out | analog | Divided +12 V rail → housekeeping (D-13: ADC channel + comparator) |
| `AUX_PG` | out | digital | Power-good; gates MCU reset release and the `PWR_EN` latch |

### 4.4 `mcu`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `+3V3A`, `GND`, `AGND` | in | power | Supplies |
| `PWM_AH/AL … PWM_DH/DL` | out | digital | 8 PWM outputs, 4 complementary pairs |
| `EN_GD` | out | digital | Global gate-driver enable |
| `nFAULT` | in | digital | Aggregated fault input (also usable as a hardware PWM trip) |
| `ISENSE_A…D` | in | analog | 4 phase-current channels |
| `VBUS_ADC`, `VDRV_ADC`, `TEMP_ADC` | in | analog | Housekeeping analog (bus, +12 V rail, temperature) |
| `FAULT_LATCH` | in | digital | Latched trip — also wired to a hardware PWM-trip input |
| `FAULT_CLR` | out | digital | Latch clear |
| `ENC_*`, `HALL_*` | in | digital | Position feedback (count TBD — OQ-05) |
| `CAN_TX/RX`, `UART_TX/RX` | bidir | digital | Comms |
| `SWD/JTAG`, `nRST`, boot pins | bidir | digital | Debug/programming |

### 4.5 `comms_io`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `GND` | in | power | Supplies (no 5 V rail exists — see OQ-15 if the encoder needs one) |
| `CAN_TX`, `CAN_RX` | bidir | digital | To MCU |
| `UART_TX`, `UART_RX` | bidir | digital | To MCU |
| `ENC_*`, `HALL_*` | out | digital | Conditioned feedback to MCU |
| `SWD/JTAG`, `nRST` | bidir | digital | Debug header |

### 4.6 `housekeeping` — sensing and protection (D-12, D-13)

This sheet owns the protection logic. Its defining rule: **every trip has a hardware path to the
safe state that does not require firmware.** The MCU observes and clears; it does not have to
act for the board to survive.

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `+3V3A`, `GND`, `AGND` | in | power | Supplies |
| `VBUS_SENSE` | in | analog | Bus voltage, from power_input → OVP comparator + bus UVLO + ADC |
| `VDRV_SENSE` | in | analog | +12 V gate-drive rail, from aux_supply → UVLO comparator + ADC (D-13) |
| `IDC_SENSE` | in | analog | *(optional, OQ-10)* Total DC-link current → OCP comparator |
| `TEMP_SENSE[n]` | in | analog | NTC(s) at the power stage → OTP comparator + ADC (count per OQ-13) |
| `VBUS_ADC`, `VDRV_ADC`, `TEMP_ADC` | out | analog | Conditioned/scaled versions to the MCU ADC |
| `nFAULT` | bidir | open-drain | Wired-OR fault bus — single pull-up lives here |
| `FAULT_LATCH` | out | digital | Latched trip → MCU (readable, and a hardware PWM trip input) |
| `FAULT_CLR` | in | digital | MCU-initiated latch clear |
| `PWR_EN` | out | digital | Q7 gate control — asserted only when all protections are clear |
| `VREF` | out | analog | ADC / current-sensor reference (if not MCU-internal) |

Protection sources feeding the latch:

| Source | Sense input | Type |
|---|---|---|
| OCP — per phase | `nFAULT` from each leg (driver + comparator) | fast, per-cycle and latched |
| OCP — DC link | `IDC_SENSE` | latched *(optional)* |
| OVP — bus | `VBUS_SENSE` | latched; brake chopper acts first (see calc I8) |
| UVLO — bus | `VBUS_SENSE` | inhibit, with hysteresis |
| UVLO — gate drive | `VDRV_SENSE` | inhibit; **also** relies on driver-internal UVLO as a second layer |
| UVLO — logic | `+3V3` (MCU BOR/POR) | inhibit |
| OTP | `TEMP_SENSE[n]` | two-tier: warn/derate (firmware) + trip (latched) |

## 5. Global nets

| Net | Class | Notes |
|---|---|---|
| `VBUS` | power, high current | 48 V nom, 60 V max — fused and clamped; common to aux tap and bulk bank |
| `PGND_IN` | power ground | Input-side return: connector, fuse/TVS return, aux supply, Q7 source |
| `PGND_SW` | power ground | **Switched** return: bulk caps and all four legs, via Q7 drain |
| `+12V` (`VDrv`) | power | Gate drive |
| `+3V3` | power | Digital, from +12 V |
| `+3V3A` | power | Analog, LC-filtered from +3V3 |
| `GND` | ground | Digital/signal |
| `AGND` | ground | Analog; joined to `GND` at one point |
| `nFAULT` | open-drain | Wired-OR, single pull-up in housekeeping |
| `PWR_EN` | digital | Q7 gate control from the hardware fault latch |

There is **no 5 V rail.**

Grounding rule: `PGND_IN`, `PGND_SW`, `GND` and `AGND` are drawn as **separate nets** throughout.
`PGND_IN`/`GND`/`AGND` join at exactly one point in `power_input`, at the input return.
`PGND_SW` joins nothing — it is connected to `PGND_IN` *only* through Q7's channel, which is the
whole point of the disconnect. Any schematic that shorts them has defeated D-09.

## 6. Build order for Phase 4

Dependency order — each block verified before the next starts:

1. `power_input` — fuse/TVS/Q7 chain; establishes `VBUS`, `PGND_IN`, `PGND_SW` and the grounding
   scheme. Leave `PWR_EN` as a sheet pin; its driver arrives with `housekeeping`.
2. `aux_supply` — the 12 V → 3V3 → 3V3A chain everything else depends on.
3. `mcu` — the pin budget constrains everyone else; freeze the pinout here.
4. `phase_leg` — the reusable core; **build and verify once**, then instantiate ×4.
5. `housekeeping` — protection logic; needs the sense signals from steps 1, 2 and 4 to exist
   first, and closes the loop back to `power_input` via `PWR_EN`.
6. `comms_io` — independent; may run in parallel with step 5 (different file).
7. Root sheet wiring and full ERC.

Steps 1–4 are strictly sequential. Only steps 5 and 6 may overlap, and only because those two
sheets share no file.

## 7. Open architectural questions

- Dead-time source: MCU-generated only, or driver-enforced as well? Driver-enforced is safer but
  constrains the driver choice. **Decide before Phase 3.**
- Overcurrent response: cycle-by-cycle limit inside the driver, or MCU comparator trip via
  `nFAULT`, or both? Affects whether `ISENSE` also needs a fast comparator path.
- Whether `VREF` comes from the MCU's internal reference or a discrete part — depends on the
  TMR sensor's ratiometric behaviour.
- Whether the encoder interface needs isolation or just ESD protection (OQ-05, OQ-08).
- Whether Q7 must also serve as reverse-polarity protection (OQ-11) — the FET orientation that
  blocks reverse polarity is not the same one that lets the body diode carry inrush.
- Whether the DC-link current sense (`IDC_SENSE`) is populated, which depends on the OCP
  architecture chosen in OQ-10. If per-phase comparators cover it, this can be a DNP option.
- Whether `PWR_EN` is purely hardware-latched or also MCU-maskable. Purely hardware is safer;
  MCU-maskable is needed if firmware must command a controlled shutdown or a re-precharge.
- Where each leg's gate-driver return (`COM`) ties — `PGND_SW` is the natural choice, but it
  makes the driver's reference float when Q7 is off, so the enable path must be safe in that
  state.
