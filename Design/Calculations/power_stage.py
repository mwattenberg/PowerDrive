"""
PowerDrive - half-bridge FET conduction loss (calc A1).

Confirmed design point: 20 A RMS phase current, typical BLDC/PMSM operation
(00_requirements.md A-01, now treated as the working design point rather than
a placeholder).

Both switches in each leg are actively-driven MOSFETs with complementary PWM
(synchronous rectification) - not a switch+diode pair. That matters: it makes
the RMS-current derivation below simpler and exact (see derivation), and
different from the classical "transistor RMS / diode RMS" textbook formulas
that apply to a diode-freewheeling leg.

FET: Infineon IQE036N08NM6SC, LOCKED IN (3x3mm PG-WHSON-8, chosen for board
area - see 03_bom_candidates.md). Supersedes the earlier ISC016N08NM8SC figures
used in prior runs of this script (see git history).

Source (Design/Datasheets/IQE036N08NM6SC.pdf):
- Table 4: R_DS(on) = 3.1 mOhm typ / 3.6 mOhm max, VGS=10V, ID=30A, Tj=25 degC
- Diagram 9 ("Normalized drain-source on-resistance" vs Tj, VGS=10V, ID=30A,
  normalized to the 25 degC point): this part's OWN curve (not borrowed from
  another part like earlier runs) - visually read at -55/25/100/175 degC:
  approx 0.65/1.00/1.65/2.35. Still a graph read, not a certified number -
  treat the temperature multiplier as +/-15% uncertain.

Run directly: python power_stage.py
"""

import math

# ---------------------------------------------------------------------------
# Board-level parameters
# ---------------------------------------------------------------------------
N_LEGS = 4
N_FETS_PER_LEG = 2   # high-side + low-side
N_FETS = N_LEGS * N_FETS_PER_LEG   # 8

I_PHASE_RMS = 10.0   # A, confirmed design point (A-01, revised down from 20A -
                     # trade-off accepted to keep the output-filter inductor
                     # (D-16) clear of continuous saturation, see D-20)

# ---------------------------------------------------------------------------
# IQE036N08NM6SC (Datasheets/IQE036N08NM6SC.pdf) - LOCKED IN
# ---------------------------------------------------------------------------
RDS_ON_25C_TYP = 3.1e-3  # Ohm, Table 4, VGS=10V, ID=30A, Tj=25 degC
RDS_ON_25C_MAX = 3.6e-3  # Ohm, Table 4, same condition

# Diagram 9 ("Normalized R_DS(on)" vs Tj, VGS=10V, ID=30A) - this part's own
# curve, normalized to its own 25 degC point. Interpolated linearly between
# anchor points.
RDS_ON_TEMP_MULT = {
    -55: 0.65,
    25: 1.00,
    100: 1.65,
    175: 2.35,   # IQE036N08NM6SC's absolute max rated Tj
}


def rds_on_temp_multiplier(tj_degc):
    pts = sorted(RDS_ON_TEMP_MULT)
    if tj_degc <= pts[0]:
        return RDS_ON_TEMP_MULT[pts[0]]
    if tj_degc >= pts[-1]:
        return RDS_ON_TEMP_MULT[pts[-1]]
    for lo, hi in zip(pts, pts[1:]):
        if lo <= tj_degc <= hi:
            m_lo, m_hi = RDS_ON_TEMP_MULT[lo], RDS_ON_TEMP_MULT[hi]
            frac = (tj_degc - lo) / (hi - lo)
            return m_lo + frac * (m_hi - m_lo)


def switch_rms_current(i_phase_rms):
    """RMS current through EACH switch (high-side and low-side alike) of a
    synchronously-rectified half-bridge leg, under any sinusoidal/SVPWM
    modulation and any power factor.

    Derivation: with duty(theta) = 0.5 + 0.5*M*sin(theta - phi) and phase
    current i(theta) = Ipk*sin(theta), the high-side switch's mean-square
    current over one full electrical cycle is

        I_HS,rms^2 = (1/2pi) * integral_0^2pi [duty(theta) * i(theta)^2] dtheta

    Expanding, the M-dependent cross term integrates to zero over a full
    cycle regardless of M or phi (sin(theta)^2 * sin(theta - phi) integrates
    to zero over 0..2pi for any phi), leaving

        I_HS,rms^2 = 0.5 * (1/2pi) * integral_0^2pi i(theta)^2 dtheta
                    = 0.5 * I_phase,rms^2

    i.e. I_switch,rms = I_phase,rms / sqrt(2), independent of modulation
    index and power factor - and by the same symmetry, identical for the
    low-side switch. This is specific to synchronous rectification (both
    switches actively gated for the full cycle); it does NOT apply to a
    diode-freewheeling leg, where the classical Mohan-style formulas with
    an M/PF-dependent term are needed instead.
    """
    return i_phase_rms / math.sqrt(2)


def conduction_loss(i_switch_rms, rds_on_25c, tj_degc):
    return i_switch_rms ** 2 * rds_on_25c * rds_on_temp_multiplier(tj_degc)


def report():
    i_sw = switch_rms_current(I_PHASE_RMS)
    print("=" * 78)
    print(f"Switch RMS current (I_phase,rms = {I_PHASE_RMS:.1f} A)")
    print("=" * 78)
    print(f"  I_switch,rms = I_phase,rms / sqrt(2) = {i_sw:.2f} A "
          f"(same for HS and LS, any modulation index / power factor)")

    print()
    print("=" * 78)
    print("Conduction loss per FET across a junction-temperature sweep")
    print("=" * 78)
    print(f"{'Tj (degC)':>10} | {'mult':>6} | {'RDS(on) typ (mOhm)':>19} | "
          f"{'P typ (W)':>10} | {'P max-spec (W)':>15}")
    for tj in (25, 100, 125, 150, 175):
        mult = rds_on_temp_multiplier(tj)
        rds_typ = RDS_ON_25C_TYP * mult
        rds_max = RDS_ON_25C_MAX * mult
        p_typ = conduction_loss(i_sw, RDS_ON_25C_TYP, tj)
        p_max = conduction_loss(i_sw, RDS_ON_25C_MAX, tj)
        print(f"{tj:>10} | {mult:>6.2f} | {rds_typ*1e3:>19.2f} | "
              f"{p_typ:>10.3f} | {p_max:>15.3f}")

    print()
    print("Board totals at Tj=125 degC (typ RDS(on)), conduction only:")
    p_125_typ = conduction_loss(i_sw, RDS_ON_25C_TYP, 125)
    p_125_max = conduction_loss(i_sw, RDS_ON_25C_MAX, 125)
    print(f"  Per leg (2 FETs)   : {2*p_125_typ:.3f} W typ  / {2*p_125_max:.3f} W max-spec")
    print(f"  Board (8 FETs)     : {N_FETS*p_125_typ:.3f} W typ  / {N_FETS*p_125_max:.3f} W max-spec")
    print("  NOTE: conduction loss only (A1). Switching loss (A2), dead-time/")
    print("  body-diode loss (A3), and reverse-recovery loss (A4) are not yet")
    print("  included - A6 (total loss) is not complete until those are added.")
    print("  Leg D (brake chopper / 4th stepper phase) may run a different duty")
    print("  profile than legs A-C - this figure assumes all 4 legs identical")
    print("  (valid for stepper mode; a BLDC-mode chopper duty cycle would need")
    print("  its own pass, see calc group G).")


if __name__ == "__main__":
    report()
