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
        CONN["48 V in<br/>J101"] --> FUSE["SMD fuse"] --> TVS["TVS clamp"] --> RAW(("VBUS_RAW"))
        RAW --> Q7["Q7 high-side FET<br/>+ charge pump<br/>inrush ramp +<br/>emergency off"]
        Q7 --> BULK["VBUS — DC-link bulk<br/>electrolytics + ceramics<br/>(behind Q7)"]
    end

    BULK -->|VBUS / PGND| LEGA["Phase Leg A"]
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
| `VBUS` | in | power | Switched DC link (behind Q7), 48 V nom / 60 V max |
| `PGND` | in | power | Power ground — continuous across the board, not switched |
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

Chain, in order (D-08): connector J101 → SMD fuse → TVS clamp → `VBUS_RAW` → **aux-supply tap
(ahead of the disconnect)** → **U_EFUSE (XDP720, D-33)** → `VBUS` → DC-link bulk electrolytics +
ceramics → legs.

**Superseded (D-33):** the discrete Q7 high-side FET + charge pump described below is replaced
by a single integrated part, the Infineon XDP720 digital eFuse — resolving OQ-16 in favor of the
controller route. It integrates the disconnect FET (~3 mΩ typ RDS(on)), its own gate driver,
inrush/SOA control, and a full input/output UV/OV/OC/thermal protection stack, with PMBus
telemetry. The **high-side placement rationale below (D-09) still applies** — the eFuse's
internal FET is high-side by construction (VIN→VOUT), keeping the same continuous-`PGND`
argument.

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `VBUS_RAW` | out | power | Fused, clamped, **unswitched** rail — feeds the aux supply and U_EFUSE's `VIN`/`VDD_VIN` |
| `VBUS` | out | power | Switched DC link from U_EFUSE's `VOUT` — bulk bank and all four legs |
| `PGND` | out | power | Power ground, continuous across the whole board |
| `VBUS_SENSE` | out | analog | Divided bus voltage → housekeeping (OVP, bus UVLO, ADC) — **now likely redundant in part with U_EFUSE's own OVIN/OV** (OQ-30) |
| `EFUSE_SDA`, `EFUSE_SCL` | bidir | digital | PMBus to U_EFUSE — telemetry (V/I/P/E) and fault/threshold configuration. **Needs its own MCU SCB channel**, separate from the Amass connector's CAN/UART/I²C option (OQ-31) |
| `EFUSE_EN_UV` | in | digital/analog | Enable + primary undervoltage threshold set (resistor divider) |
| `EFUSE_OV` | in | analog | Input overvoltage threshold set (resistor divider) |
| `EFUSE_FS` | in | digital | Fail-safe pin, turn-on safety (pull-down per datasheet if unused) |
| `EFUSE_GPO0/1/2` | out | digital | FAULT/WARN/UV_THN status outputs — candidates to feed the board's `nFAULT`/`FAULT_LATCH` bus directly |
| `EFUSE_PWRGD` | out | digital | Power-good — disconnect state / precharge-complete, supersedes the earlier `PWR_STAT` concept |
| `EFUSE_IMON` | out | analog | Analog current monitor — supersedes the earlier optional `IDC_SENSE` concept for OQ-10 |
| `EFUSE_ADDR` | in | digital | Device address strap (for parallel/multi-eFuse configs — not needed at 1 device, tie per datasheet default) |

**Why high-side (D-09), unchanged by D-33.** A low-side disconnect was considered first and
rejected on **signal integrity**: putting the FET in the return path makes the power-stage
ground a switched node, so every signal crossing into the power stage — `PWM_*`, `EN`, `nFAULT`,
`ISENSE_*` — acquires a reference-domain problem, and the drivers' `COM` floats whenever the
disconnect opens. High-side keeps **one continuous `PGND`** across the board.

What that still costs with the eFuse:

- `VBUS_RAW` and `VBUS` are **separate nets** — `VBUS_RAW` feeds only the aux supply and
  U_EFUSE's own supply pins; `VBUS` feeds only the bulk bank and the legs.
- U_EFUSE carries the **full DC-link current** (up to its own 20 A rating — see D-33's margin
  flag against our worst-case 20.83 A): RDS(on) adds directly to the loss budget (D9).
- Reverse polarity: not yet confirmed whether the eFuse's internal FET orientation blocks it —
  check the datasheet's body-diode/reverse-current behavior before assuming OQ-11 is resolved.
- Inrush and emergency-off are now **digital, PMBus-configured functions** of the eFuse (start-up
  current limiting, `EN_UV` hard disable) rather than an analog gate-ramp circuit — D10/D11/D12's
  original analog-design concerns are largely superseded, replaced by OQ-32 (getting the
  programmed thresholds right).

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
| `VBUS_RAW`, `PGND` | in | power | Input to the 48 V → 12 V stage, tapped **ahead of U_EFUSE** (D-11) |
| `+12V` | out | power | Gate-drive rail (`VDrv`) |
| `+3V3` | out | power | Digital rail, from the 12 V rail |
| `+3V3A` | out | power | LC-filtered analog rail, from `+3V3` |
| `GND`, `AGND` | out | power | Signal and analog grounds |
| `VDRV_SENSE` | out | analog | Divided +12 V rail → housekeeping (D-13: ADC channel + comparator, UVLO **and OVP ≤14 V**) |
| `AUX_PG` | out | digital | Power-good; gates MCU reset release and U_EFUSE's `EN_UV` enable |

### 4.4 `mcu` — [PSOC Control C3 M5, 64-pin LQFP](Datasheets/Infineon_PSOC_Control_C3_M5_datasheet.pdf) pin budget

**Revised from 48-pin to 64-pin (D-34).** The 48-pin package was picked on a raw pin-*count*
check (29 of 39 usable pins fit) but that check never verified the *specific* pins against the
real alternate-function/HSIOM table (datasheet §5–6). Building the component library surfaced
two real conflicts once the actual 48-pin bond-out table was checked:

- **P3.0–P3.3 and P5.0–P5.3 are not bonded out on the 48-pin package at all** — the datasheet's
  own pin table (Table 5) lists them present only on E-LQFP-64/80. The angle-sensor SPI (assumed
  P3.x below) and CAN/UART/I²C (assumed P5.x below) were both planned on pins that don't
  physically exist on 48-pin.
- The only 48-pin-available CAN routing (`can1.rx`/`can1.tx` on P6.2/P6.3) collides with
  `FAULT_HW` — `cpuss.fault[0]` is *also* only routable to P6.3. Populating CAN on 48-pin would
  have silently taken over the hardware PWM-trip pin.

64-pin bonds out P5.0–P5.3 separately (pins 27–30), so CAN/UART/I²C no longer need P6.x at all
and `FAULT_HW` keeps P6.3 uncontested. The angle-sensor SPI moves off the nonexistent P3.x onto
`scb2` (P7.0–P7.3, pins 36–39), which was otherwise unused. Board-area impact is benign — the
MCU is bottom-side (D-25), outside the top-side area under D-27's real space pressure.

The 64-pin LQFP has **up to 39 GPIO + 16 dedicated analog pins**. The budget below now uses real,
individually-checked pin numbers (E-LQFP-64/VQFN-64 column of datasheet Table 5) instead of "any
GPIO" placeholders wherever a specific alternate function was required.

| Pin | Dir | Type | Purpose | Real MCU pin (64-pin) |
|---|---|---|---|---|
| `+3V3`, `+3V3A`, `GND`, `AGND` | in | power | Supplies | VDDD=5, VDDIO_0_0=16, VDDIO_0_1=32, VDDIO_1=64, VDDA=54, VCCD=6, VAREF_EXT=53, VSS=exposed pad |
| `PWM_AH/AL … PWM_DH/DL` | out | digital | 8 PWM outputs, 4 complementary pairs | P4.0–P4.7 (pins 19–26) — all PWM/TCPWM-capable, contiguous port, none otherwise used |
| `EN_GD` | out | digital | Global gate-driver enable | P2.0 (pin 14) |
| `FAULT_HW` | in | digital | **Hardware** fault trip — dedicated `cpuss.fault[0]` alternate function, disables PWM outputs without CPU involvement. No longer contested by CAN (see revision note above) | P6.3 (`cpuss.fault[0]`, pin 35) |
| `FAULT_CLR` | out | digital | Latch clear (software-readable/clearable, separate from the hardware trip path) | P2.1 (pin 15) |
| `ISENSE_A…D` | in | analog | 4 phase-current channels | `AN_A0…AN_A3` = pins 41–44 |
| `VBUS_ADC`, `VDRV_ADC` | in | analog | Bus and +12 V rail sense | `AN_A4`=45, `AN_A5`=46 |
| `TEMP_ADC` ×1–2 | in | analog | Temperature sense (count TBD, OQ-13) | `AN_B1`=50, `AN_B2`=51 |
| `PSNS_SCLK/MOSI/MISO/nCS` | bidir | digital | SPI to the [TLI49012-E0001](Datasheets/TLI49012-E0001.pdf) angle sensor (D-24) — direct to MCU, co-located on the bottom side (D-25) | **`scb2.spi`: clk=P7.0(36), mosi=P7.1(37), miso=P7.2(38), select0=P7.3(39)** — moved off P3.x, which doesn't exist on this package |
| `CAN_TX/RX` **or** `UART_TX/RX` | bidir | digital | Comms, exactly one populated (D-22) | **P5.2(29)/P5.3(30) — `can1.rx/tx` AND `scb3.uart.rx/tx` share these pins**, so CAN and UART still genuinely share one footprint, now with no P6.x side-effect |
| `I2C_SCL/SDA` | bidir | digital | Comms, if I²C is the populated option instead (D-22) | **P5.0(27)/P5.1(28) — a *different* pin pair from the CAN/UART option above.** See the flag under `comms_io`. *(M5-era; superseded on the M6 100-pin build: external I²C/PMBus = SCB4 P4.1 SDA (pin 33) / P4.2 SCL (pin 34) in rev 2 — see `comms_io`.)* |
| `SWD/JTAG`, `nRST` | bidir | digital | Debug/programming | P1.2(12) (`swj.swclk`), P1.3(13) (`swj.swdio`), `XRES`=4 (dedicated reset pin, not GPIO) |
| `LED_RUN` | out | digital | Firmware heartbeat (D-15) | P2.2 (pin 17) |
| `USB_DP`, `USB_DM` | — | — | **Not applicable to the M5** — see correction below | — |

**USB correction:** the real datasheet's block diagram lists CAN FD, SCB (I²C/UART/SPI), TCPWM,
and HPPASS as communication/control peripherals — **no USB**. D-23's USB-C connector is still
worth placing (for a drop-in upgrade once an M6 with USB ships, per the user), but has no MCU
pins to connect to on this build — leave `USB_DP`/`USB_DM` unrouted/DNP for now.

**Bonus finding, not yet used:** the HPPASS block includes **five hardware comparators with a
built-in 10-bit DAC and <10 ns response** — a strong candidate for the fast OCP comparator path
that OQ-10 flagged as needed (ADC alone is too slow for cycle-by-cycle overcurrent). Worth
revisiting when OQ-10 is picked up.

### 4.5 `comms_io`

Carries the Amass connector's 2 auxiliary pins (D-22) — populated for exactly one of CAN, UART,
or I²C per build — plus the board's separate USB-C connector (D-23, unpopulated/DNP on the M5,
see above).

⚠️ **Real pin-sharing nuance for D-22:** CAN and UART genuinely share one MCU pin pair
(P5.2/P5.3), so those two protocols are free alternatives on the same connector traces. **I²C
does not** — it needs a different pin pair (P5.0/P5.1) on this MCU. If all three protocols must
remain build-time options on the *same* 2 connector pins, the board needs either a jumper/DNP-
resistor option to route those 2 pins to whichever MCU pin pair matches the chosen protocol, or
I²C needs to be accepted as requiring different PCB traces (and thus effectively a different
board variant, not just a different BOM population) than CAN/UART. Not resolved — flagged for
Phase 4.

| Pin | Dir | Type | Purpose |
|---|---|---|---|
| `+3V3`, `GND` | in | power | Supplies |
| `CAN_H`, `CAN_L` | bidir | analog/diff | To the [TLE9371VLE](Datasheets/TLE9371VLE.pdf) CAN FD transceiver (D-32, DNP unless CAN is the populated protocol) — no galvanic isolation, per user's choice. Shares MCU pins with UART, see flag above |
| `UART_TX`, `UART_RX` | bidir | digital | Direct to MCU (DNP unless populated) — shares MCU pins with CAN |
| `I2C_SCL`, `I2C_SDA` | bidir | digital | Direct to MCU, with pull-ups (DNP unless populated) — **different MCU pins than CAN/UART**, see flag above. **M6 build, rev 2:** nets `EXT_SDA`/`EXT_SCL` → P4.1/P4.2 (SCB4, not over-voltage tolerant) via 0 Ω R45/R46, 2.2 k pull-ups R47/R48 (fit on one bus node only). Separate from the internal SCB2 bus (P7.0/P7.1) to the eFuse and EEPROM |
| `STEP`, `DIR` | in | digital | **Alternative use of the same two aux pins**, on their own MCU pins in rev 2 (P3.1 = STEP via `peri.tr_io_input[21]`, P3.0 = DIR via `peri.tr_io_input[20]`, through R49/R50) into a TCPWM counter or MOTIF quadrature decoder in direction-count (clock + direction) mode. Fit R49/R50 instead of R45/R46 |
| `USB_DP`, `USB_DM` | bidir | digital | Pass-through to the USB-C connector footprint — **not connected to the M5 MCU** (no USB peripheral); provisioned for a future MCU swap only |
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
| `LED_POWER` | — | power indicator | Hardwired to a rail (`+3V3` or `+12V`, TBD) through a series resistor — **not MCU-driven**, so it lights independent of firmware (D-15) |
| `LED_FAULT` | — | indicator | Driven directly from `FAULT_LATCH`, not solely from firmware — consistent with the hardware-safe-state rule (D-12, D-15). OQ-17: whether the MCU can also assert it via diode-OR |

Protection sources feeding the latch:

| Source | Sense input | Type |
|---|---|---|
| OCP — per phase | `nFAULT` from each leg (driver + comparator) | fast, per-cycle and latched |
| OCP — DC link | `IDC_SENSE` | latched *(optional)* |
| OVP — bus | `VBUS_SENSE` | latched; brake chopper acts first (see calc I8) |
| OVP — gate drive | `VDRV_SENSE` | latched; severe-case-only ceiling, trip ≤14 V (D-13, J3b) |
| UVLO — bus | `VBUS_SENSE` | inhibit, with hysteresis |
| UVLO — gate drive | `VDRV_SENSE` | inhibit; **also** relies on driver-internal UVLO as a second layer |
| UVLO — logic | `+3V3` (MCU BOR/POR) | inhibit |
| OTP | `TEMP_SENSE[n]` | two-tier: warn/derate (firmware) + trip (latched) |

## 5. Global nets

| Net | Class | Notes |
|---|---|---|
| `VBUS_RAW` | power, high current | Fused/clamped input rail ahead of Q7 — feeds the aux supply only |
| `VBUS` | power, high current | **Switched** DC link behind Q7, 48 V nom / 60 V max — bulk bank and all four legs |
| `PGND` | power ground | Single continuous high-current return for the whole board |
| `+12V` (`VDrv`) | power | Gate drive |
| `+3V3` | power | Digital, from +12 V |
| `+3V3A` | power | Analog, LC-filtered from +3V3 |
| `GND` | ground | Digital/signal |
| `AGND` | ground | Analog; joined to `GND` at one point |
| `nFAULT` | open-drain | Wired-OR, single pull-up in housekeeping |
| `PWR_EN` | digital | Q7 gate control from the hardware fault latch |

There is **no 5 V rail.**

Grounding rule: `PGND`, `GND` and `AGND` are drawn as **separate nets** throughout and joined at
exactly one point in `power_input`, at the bulk-capacitor return. With the high-side disconnect
there is only one power ground — that continuity is the reason for the choice (D-09) and must not
be given away.

Rail-split rule: `VBUS_RAW` and `VBUS` are connected **only** through Q7's channel. Any schematic
that bridges them elsewhere has defeated the disconnect.

## 6. Build order for Phase 4

Dependency order — each block verified before the next starts:

1. `power_input` — fuse/TVS/Q7 chain; establishes `VBUS_RAW`, `VBUS`, `PGND` and the grounding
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

## 6.1 Physical constraints (D-18, D-21, D-24, D-25)

Fixed ahead of Phase 4 layout, not just schematic structure:

- **Form factor: NEMA17** (42.3 mm max square flange, 31 mm bolt-circle diameter, 4×M3, per the
  standard drawing) as the primary target — adaptable to other frames for non-NEMA17 motors, but
  the board outline should follow this envelope where it can (OQ-23). This is a soft goal (D-27): rev 1 is 42 × 53 mm, matching the flange width but longer in one direction.
- **Top side:** DC-link bulk electrolytics, all four half-bridge FETs + gate drivers, the
  per-phase LC output filter, and the TMR current sensors — i.e. everything power/switching, and
  everything the top-side cooling (D-21) needs to reach.
- **Bottom side:** the angle sensor and the MCU. The angle sensor's SPI connection to the MCU
  (§4.4) is a same-side, short run. End-of-Shaft mounting (sensor facing the motor shaft through
  or near the board centre) is implied by this placement — confirm against the actual NEMA17
  shaft/mounting geometry once drawn.
- **Motor range drives no single optimal filter/sense point** (D-18): ~100 µH to ~2 mH phase
  inductance is a 20× spread. Calc references (F1, E3, current-loop design) should state which
  end of the range they're designed against rather than imply one universal number (OQ-22).
- **Brake resistor is off-board** (D-26) — leg D's `PHASE_OUT` drives an external resistor via a
  connector, no on-board resistor thermal design needed. The supply itself is bidirectional and
  can absorb regenerative energy, which likely reduces the chopper to a backstop role rather
  than the primary regen path (OQ-25, calc group G not yet revisited on this basis).

## 7. Open architectural questions

- Dead-time source: MCU-generated only, or driver-enforced as well? Driver-enforced is safer but
  constrains the driver choice. **Decide before Phase 3.**
- Overcurrent response: cycle-by-cycle limit inside the driver, or MCU comparator trip via
  `nFAULT`, or both? Affects whether `ISENSE` also needs a fast comparator path.
- Whether `VREF` comes from the MCU's internal reference or a discrete part — depends on the
  TMR sensor's ratiometric behaviour.
- Whether the encoder interface needs isolation or just ESD protection (OQ-05, OQ-08).
- Whether Q7 must also serve as reverse-polarity protection (OQ-11) — a single high-side FET
  cannot, since its body diode conducts forward; that requires back-to-back devices.
- How Q7's gate is driven (OQ-16): discrete charge pump vs. a hot-swap/ideal-diode controller.
  The controller route also absorbs inrush timing and DC-link current limit, which changes what
  `housekeeping` has to implement.
- Whether the DC-link current sense (`IDC_SENSE`) is populated, which depends on the OCP
  architecture chosen in OQ-10. If per-phase comparators cover it, this can be a DNP option.
- Whether `PWR_EN` is purely hardware-latched or also MCU-maskable. Purely hardware is safer;
  MCU-maskable is needed if firmware must command a controlled shutdown or a re-precharge.
- Whether the legs' local ceramic decoupling and the bulk bank are both fully behind Q7 — they
  are per D-10, but that means Q7 sees the entire bank's inrush, which is what sets D10's SOA
  requirement. If SOA proves infeasible, moving *some* capacitance ahead of Q7 is the escape
  hatch, at the cost of stored energy that the disconnect cannot isolate.
