"""
PowerDrive - per-phase output EMI filter: inductor DCR loss and LC cutoff
sizing (calc F1, F2, contributes a new line item toward A6).

Candidate inductor (Design/Datasheets/WE_74477009.pdf):
Wuerth Elektronik 74477009, WE-PD SMT Shielded Power Inductor, 0.47 uH.

Scope: this is the per-phase OUTPUT filter (D-06) - one inductor per phase
leg (x4), carrying the actual phase current (not the switch-duty-reduced
current from A1 - this is a passive series element, not a switched device,
so it sees the full I_phase,rms plus HF ripple).

Run directly: python phase_filter.py
"""

import math

# ---------------------------------------------------------------------------
# Board-level parameters
# ---------------------------------------------------------------------------
N_LEGS = 4
I_PHASE_RMS = 20.0   # A, confirmed design point (A-01)
I_PEAK_PLACEHOLDER = 40.0  # A, A-02 - still an UNCONFIRMED placeholder
F_SW = 100e3          # Hz (D-07)
F_C_TARGET = 5.0e3    # Hz, user's -3dB target

# ---------------------------------------------------------------------------
# Wuerth 74477009 (Datasheets/WE_74477009.pdf), electrical properties table
# ---------------------------------------------------------------------------
L = 0.47e-6           # H, @ 100kHz/250mV, +/-30% tolerance
L_TOL = 0.30
R_DC_TYP = 1.7e-3      # Ohm, @ 20 degC
R_DC_MAX = 3.0e-3      # Ohm, @ 20 degC (matches the user's stated "3 mOhm max")
I_RATED = 23.5         # A, dT=40K max (thermal rating, IEC 62024-2-2020)
I_SAT_10PCT = 34.0     # A typ, |dL/L| < 10%
I_SAT_30PCT = 44.0     # A typ, |dL/L| < 30%
T_AMBIENT = 40.0       # degC, A-03


def dcr_loss_report():
    print("=" * 78)
    print("Filter inductor DCR loss (I_phase,rms = %.1f A, full phase current -" % I_PHASE_RMS)
    print("this is a passive series element, not duty-cycle-reduced like the FETs in A1)")
    print("=" * 78)
    p_typ = I_PHASE_RMS ** 2 * R_DC_TYP
    p_max = I_PHASE_RMS ** 2 * R_DC_MAX
    print(f"  Per inductor : {p_typ*1e3:.1f} mW (typ R_DC) / {p_max*1e3:.1f} mW (max R_DC)")
    print(f"  Board ({N_LEGS}x): {N_LEGS*p_typ:.2f} W (typ) / {N_LEGS*p_max:.2f} W (max)")
    print("  New A6 contributor - not previously in the FET-only loss budget.")

    print()
    print("Thermal / current-rating headroom check:")
    print(f"  I_R (dT=40K rating)  = {I_RATED:.1f} A  vs.  I_phase,rms = {I_PHASE_RMS:.1f} A "
          f"-> {(1 - I_PHASE_RMS/I_RATED)*100:.0f}% current headroom")
    # Rough approximation: DCR-dominated heating scales ~I^2; datasheet dT is
    # measured per IEC 62024-2-2020 which may also include core loss at the
    # switching frequency - this is an order-of-magnitude estimate, not a
    # thermal-design-grade number.
    dt_est = 40.0 * (I_PHASE_RMS / I_RATED) ** 2
    print(f"  Approx. temp rise at {I_PHASE_RMS:.0f} A (scaling dT ~ I^2 from the 40K/{I_RATED:.1f}A "
          f"point): ~{dt_est:.0f} K -> ~{T_AMBIENT+dt_est:.0f} degC hotspot at "
          f"{T_AMBIENT:.0f} degC ambient (A-03). Comfortable margin under the "
          f"-40..+125 degC operating range, but this is a rough scaling estimate, "
          f"not a substitute for a real thermal measurement/simulation.")

    print()
    print("Saturation margin check (A-02 peak current is still an UNCONFIRMED placeholder):")
    print(f"  I_sat @10% dL/L = {I_SAT_10PCT:.0f} A typ,  @30% dL/L = {I_SAT_30PCT:.0f} A typ")
    print(f"  A-02 placeholder = {I_PEAK_PLACEHOLDER:.0f} A -> ALREADY PAST the 10% point, "
          f"roughly ~22% inductance droop estimated by interpolation.")
    print("  FLAG: if A-02 is confirmed anywhere near 40 A, re-check this specific part's")
    print("  saturation curve before locking it in - inductance droop at peak current")
    print("  affects both the achieved cutoff frequency and core heating.")


def required_c_for_fc(l_henries, fc_hz):
    """C such that fc = 1/(2*pi*sqrt(L*C))."""
    return 1.0 / ((2 * math.pi * fc_hz) ** 2 * l_henries)


def fc_for_c(l_henries, c_farads):
    return 1.0 / (2 * math.pi * math.sqrt(l_henries * c_farads))


def lc_filter_report():
    print()
    print("=" * 78)
    print(f"LC filter sizing: L = {L*1e6:.2f} uH (74477009), target fc = {F_C_TARGET/1e3:.0f} kHz")
    print("=" * 78)
    c_needed = required_c_for_fc(L, F_C_TARGET)
    print(f"  C required for exactly {F_C_TARGET/1e3:.0f} kHz with this L: "
          f"{c_needed*1e6:.0f} uF ({c_needed*1e3:.2f} mF)")
    print()
    print("  FLAG: this is NOT a practical output-filter capacitor value. A 0.47 uH")
    print("  inductor is sized for DC-DC/switching-frequency-range filtering, not for")
    print("  a low-kHz cutoff - reaching 5 kHz with it needs a mF-class cap on every")
    print("  phase output, which is impractical (size, cost, and it would present a")
    print("  very low impedance to the fundamental output voltage and switching ripple,")
    print("  likely causing large currents into the cap and defeating the filter's point).")

    print()
    print("  Achieved cutoff with practical capacitor values instead (this inductor fixed):")
    print(f"  {'C':>8} | {'fc':>10}")
    for c_uf in (1, 2.2, 4.7, 10, 22, 47, 100):
        c = c_uf * 1e-6
        fc = fc_for_c(L, c)
        print(f"  {c_uf:>5} uF | {fc/1e3:>8.1f} kHz")

    print()
    print("  With this inductor, a practical cap (a few uF to a few tens of uF) lands")
    print("  the cutoff in the tens-of-kHz range - comfortably below f_sw=100kHz and")
    print("  well above the ~400-500 Hz motor electrical fundamental you cited, but")
    print("  nowhere near 5 kHz. Two ways to actually hit 5 kHz:")
    print("    (a) keep this inductor, accept a higher cutoff (~20-70 kHz depending on C)")
    print("    (b) use a much larger inductor (~1 mH range) to hit 5 kHz with a normal")
    print("        uF-range cap - but an mH-class inductor rated for 20A phase current")
    print("        continuous is a large, high-DCR, expensive part; likely a poor fit")
    print("        for 'a little filter' (D-06's own framing).")
    print("  Recommend revisiting the 5 kHz target given this inductor choice, rather")
    print("  than the inductor choice - see F1/F4 (control-loop lag) for how high a")
    print("  cutoff can safely go before it interferes with current-loop bandwidth.")


if __name__ == "__main__":
    dcr_loss_report()
    lc_filter_report()
