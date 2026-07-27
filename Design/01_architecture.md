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
        CONN["48 V in"] --> PROT["Reverse-polarity<br/>TVS / inrush<br/>precharge"] --> BULK["DC-link bulk<br/>electrolytics + ceramics"]
    end

    BULK -->|VBUS / PGND| LEGA["Phase Leg A"]
    BULK --> LEGB["Phase Leg B"]
    BULK --> LEGC["Phase Leg C"]
    BULK --> LEGD["Phase Leg D<br/>(brake chopper /<br/>4th stepper phase)"]

    BULK --> AUX

    subgraph AUX["Auxiliary Supply"]
        BUCK["48 V → 12 V buck"] --> LDO5["12 V → 5 V"] --> LDO3["5 V → 3V3 (+3V3A)"]
    end

    AUX -->|+12V gate drive| LEGA & LEGB & LEGC & LEGD
    AUX -->|+3V3 / +3V3A| MCU & HK & COMM

    MCU["MCU — PSOC C3 M5"] -->|PWM_xH/xL, EN| LEGA & LEGB & LEGC & LEGD
    LEGA & LEGB & LEGC & LEGD -->|ISENSE_x| MCU
    LEGA & LEGB & LEGC & LEGD -->|nFAULT wired-OR| HK

    HK["Housekeeping<br/>bus V sense, temp,<br/>fault latch, VREF"] <--> MCU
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
| `PGND` | in | power | Power ground (star-joined to GND at one point only) |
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

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS` | out | power | Protected, filtered DC link to legs and aux supply |
| `PGND` | out | power | Power ground return |
| `VBUS_SENSE` | out | analog | Divided bus voltage to housekeeping/MCU |
| `PRECHARGE_EN` | in | digital | Optional soft-start / inrush control (may be autonomous — see OQ-07) |

### 4.3 `aux_supply`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS`, `PGND` | in | power | Input to the 48 V → 12 V stage |
| `+12V` | out | power | Gate drive rail |
| `+5V` | out | power | Intermediate rail / comms / encoder supply |
| `+3V3` | out | power | Digital rail |
| `+3V3A` | out | power | Filtered analog rail |
| `GND`, `AGND` | out | power | Signal and analog grounds |
| `AUX_PG` | out | digital | Power-good, gates MCU release from reset |

### 4.4 `mcu`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `+3V3A`, `GND`, `AGND` | in | power | Supplies |
| `PWM_AH/AL … PWM_DH/DL` | out | digital | 8 PWM outputs, 4 complementary pairs |
| `EN_GD` | out | digital | Global gate-driver enable |
| `nFAULT` | in | digital | Aggregated fault input (also usable as a hardware PWM trip) |
| `ISENSE_A…D` | in | analog | 4 phase-current channels |
| `VBUS_SENSE`, `TEMP_SENSE` | in | analog | Housekeeping analog |
| `ENC_*`, `HALL_*` | in | digital | Position feedback (count TBD — OQ-05) |
| `CAN_TX/RX`, `UART_TX/RX` | bidir | digital | Comms |
| `SWD/JTAG`, `nRST`, boot pins | bidir | digital | Debug/programming |

### 4.5 `comms_io`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `+5V`, `GND` | in | power | Supplies |
| `CAN_TX`, `CAN_RX` | bidir | digital | To MCU |
| `UART_TX`, `UART_RX` | bidir | digital | To MCU |
| `ENC_*`, `HALL_*` | out | digital | Conditioned feedback to MCU |
| `SWD/JTAG`, `nRST` | bidir | digital | Debug header |

### 4.6 `housekeeping`

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `+3V3A`, `GND`, `AGND` | in | power | Supplies |
| `VBUS_SENSE` | in | analog | From power_input |
| `TEMP_SENSE` | out | analog | Board/heatsink temperature to MCU |
| `nFAULT` | bidir | open-drain | Wired-OR fault bus, with pull-up and optional latch |
| `VREF` | out | analog | ADC / current-sensor reference (if not MCU-internal) |

## 5. Global nets

| Net | Class | Notes |
|---|---|---|
| `VBUS` | power, high current | 48 V nom, 60 V max |
| `PGND` | power ground | High-current return; single-point join to `GND` |
| `+12V` | power | Gate drive |
| `+5V` | power | Comms/encoder |
| `+3V3` | power | Digital |
| `+3V3A` | power | Filtered analog |
| `GND` | ground | Digital/signal |
| `AGND` | ground | Analog; joined to `GND` at one point |
| `nFAULT` | open-drain | Wired-OR, single pull-up in housekeeping |

Rule: `PGND`, `GND` and `AGND` are drawn as **separate nets** throughout and joined at exactly
one place (in `power_input`, at the bulk-capacitor return). This must be visible on the
schematic, not left to layout.

## 6. Build order for Phase 4

Dependency order — each block verified before the next starts:

1. `power_input` — establishes `VBUS`/`PGND` and the grounding scheme.
2. `aux_supply` — all rails everything else depends on.
3. `mcu` — the pin budget constrains everyone else; freeze the pinout here.
4. `phase_leg` — the reusable core; **build and verify once**, then instantiate ×4.
5. `housekeeping`, `comms_io` — can proceed in parallel with each other (different files).
6. Root sheet wiring and full ERC.

Steps 1–4 are strictly sequential. Only step 5 is parallelizable, and only because those two
sheets share no file.

## 7. Open architectural questions

- Dead-time source: MCU-generated only, or driver-enforced as well? Driver-enforced is safer but
  constrains the driver choice. **Decide before Phase 3.**
- Overcurrent response: cycle-by-cycle limit inside the driver, or MCU comparator trip via
  `nFAULT`, or both? Affects whether `ISENSE` also needs a fast comparator path.
- Whether `VREF` comes from the MCU's internal reference or a discrete part — depends on the
  TMR sensor's ratiometric behaviour.
- Whether the encoder interface needs isolation or just ESD protection (OQ-05, OQ-08).
