# PowerDrive — Rev 2 Notes

Changes to carry into the next board revision, and checks for bringing up rev 1 (V1.0, already
ordered) that relate to them.

## 1. Commutation loop: via placement

**Problem (rev 1):** in each leg, the signal vias below the high-side FET (gate, Kelvin source,
bootstrap) form a fence across the Vdrive plane. Their clearance holes join up and act like a slot.
Commutation current from the decoupling capacitor (C43 / C35 / C51 / C59) has to detour around the
cluster to reach the high-side drain vias at the outer edge of Q1 / Q3 / Q5 / Q7, instead of flowing
straight under the FET pair. This adds a few nH of loop inductance. The effect gets worse with GaN
edges.

**Rev 2:**
- Group the signal vias (gate, Kelvin source, bootstrap) tightly, and place them off the commutation
  current path, or parallel to it, so they don't fence it off.
- Put the Vdrive stitching vias directly on the high-side drain pad and on the decoupling capacitor's
  Vdrive pad, so current goes straight down into the plane and back up.
- Add a second decoupling capacitor on the high-side side of each pair, or one on B.Cu directly under
  the pair. Today there is one 100 nF per leg, at the low-side end; current through the high-side FET
  crosses about 7 mm of plane to reach it.
- Target: loop area ≈ (FET pair length) × (dielectric thickness to the Vdrive plane).

**Rev 1 bring-up checks:**
- Measure switch-node overshoot across the low-side FET with a spring ground tip. Start at a low bus
  voltage and ramp up.
- The IQE013N04LM6CGSC is rated 40 V, and overshoot adds directly to the bus. At 24 V there is plenty
  of margin; near 36 V or more, measure before relying on it.
- If the ringing is excessive, increase the gate resistors (R32–R39) to slow the edges.

## 2. Output snubber (inductor-only output stage)

The output stage is a series inductor only (XGL4030, 2.2 µH fitted; up to about 12 µH available), with
no filter capacitor. The inductor slows the edge at `PHASE_OUT`, which is where the TMR sensors and the
motor cable are. But the inductor rings, undamped, with the capacitance of the cable and motor: about
3–8 MHz, with overshoot at the motor terminals towards twice the bus voltage.

**Rev 1 bodge, if measurement shows it is needed:** a series RC across each winding, soldered between
the J1 pins on the bottom side (A+ to A−, B+ to B−). Starting values, assuming about 150 pF between the
conductors:
- C = 330–470 pF, C0G, 100 V or more
- R = 100–220 Ω, close to √(2·L_out / C_par) ≈ 170 Ω; pulse-rated, 1206 or leaded ½ W
- Dissipation ≈ 2·C·V²·f: about 0.15–0.22 W at 48 V and 100 kHz, 0.04–0.05 W at 24 V

Measure first: probe A+ and A− against ground at the connector, and their difference, with the real
cable and motor. Then adjust C up if the ringing is still underdamped, or down if the losses are too
high. A differential snubber does not damp common-mode ringing (both outputs against ground through
the cable-to-frame and motor-case capacitance).

**Rev 2:** add do-not-populate footprints near J1 for both:
- a differential RC per winding (A+ to A−, B+ to B−); and
- an RC from each `PHASE_OUT` to GND, for common-mode damping.

Snubber current flows through the sensed traces only during edges and averages to zero, so it does
not affect current measurement as long as the ADC samples away from the switching edges (see OQ-F8 in
[04_firmware_duet_can.md](04_firmware_duet_can.md)).

## 3. Rev 1 errors found in the AI-assisted design

Mistakes that made it into the ordered rev 1 boards. All of them were introduced by the AI agent and
missed in review. They are listed here as fixes for rev 2 and as lessons for the AI-assisted workflow.

| Item | What went wrong | Rev 2 fix |
|---|---|---|
| Gate driver footprint | The footprint was generated mirrored: the pin 1 corner and the pin order were read from the wrong side (top view vs. bottom view). The part cannot work as placed. | Check every generated footprint against the datasheet drawing, and say explicitly whether it is a top or a bottom view. |
| Encoder (TLI49012) | The footprint had no proper landing pad for the exposed pad of the package. | Take the pad geometry from the datasheet's recommended land pattern, including the exposed pad. |
| EEPROM | The write-protect pin was set to "protected", so writes failed. Rev 1 was fixed by cutting the pin, which leaves it floating. | Tie WP to GND, or put a jumper on it. |
| TVS diodes on the 3V3 lines | 5 V parts were chosen for the 3.3 V signal lines, so the clamping voltage is too high to protect the 3.3 V pins. | Use TVS diodes with a working voltage that matches the 3.3 V rail. |

**Lesson:** the AI agent is good at generating footprints and picking parts quickly, but it does not
reliably check them against the datasheet. Geometry (orientation, pad shape) and electrical limits
(pin states, voltage ratings) need an independent check before ordering, preferably a
datasheet-vs-footprint comparison on a printed 1:1 layout.
