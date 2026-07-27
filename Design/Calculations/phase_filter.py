"""
PowerDrive - per-phase output EMI filter: inductor DCR loss and LC cutoff
sizing (calc F1, F2, contributes a new line item toward A6).

Candidate inductor (Design/Datasheets/WE_744771010.pdf):
Wuerth Elektronik 744771010, WE-PD SMT Shielded Power Inductor, 1 uH.
(Supersedes the earlier 74477009 / 0.47 uH candidate - see git history for
that part's numbers. Same reasoning applies below with updated values.)

Candidate filter capacitor: 10 uF, 1210 case (user-selected as a realistic
size/physics limit for this footprint) - not yet tied to a specific
manufacturer part number; only the value is fixed so far.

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
F_C_TARGET_ORIGINAL = 5.0e3   # Hz, original -3dB wish
C_CHOSEN = 10e-6      # F, user's realistic 1210-case value

# ---------------------------------------------------------------------------
# Wuerth 744771010 (Datasheets/WE_744771010.pdf), electrical properties table
# ---------------------------------------------------------------------------
L = 1.0e-6             # H, @ 100kHz/250mV, +/-20% tolerance
L_TOL = 0.20
R_DC_TYP = 3.0e-3       # Ohm, @ 20 degC
R_DC_MAX = 5.0e-3       # Ohm, @ 20 degC
I_RATED = 14.0          # A, dT=40K max (thermal rating, IEC 62024-2-2020, Class C copper)
I_RATED_PERFORMANCE = 20.0  # A, dT=40K max, "performance rated current" (see datasheet footnote)
I_SAT_10PCT = 15.6      # A typ, |dL/L| < 10%
I_SAT_30PCT = 20.0      # A typ, |dL/L| < 30%
T_AMBIENT = 40.0        # degC, A-03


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
    print("  (Higher than the 0.47uH part's 0.68/1.20W - more turns for 1uH in a similar")
    print("  footprint means higher DCR, as expected.)")

    print()
    print("=" * 78)
    print("FLAG: rated/saturation current vs. our CONFIRMED continuous 20A (A-01)")
    print("=" * 78)
    print(f"  I_R (dT=40K 'rated current', Class C)     = {I_RATED:.1f} A  <-- BELOW our 20A requirement")
    print(f"  I_RP ('performance rated current', dT=40K) = {I_RATED_PERFORMANCE:.1f} A  <-- exactly equals it, ZERO margin")
    print(f"  I_sat @10% dL/L                            = {I_SAT_10PCT:.1f} A typ  <-- BELOW our 20A requirement")
    print(f"  I_sat @30% dL/L                             = {I_SAT_30PCT:.1f} A typ  <-- EQUALS our 20A requirement")
    print()
    print("  This is a materially different (and more serious) problem than the previous")
    print("  0.47uH part had. That part's saturation concern only bit at the UNCONFIRMED")
    print("  40A peak placeholder (A-02). THIS part's thermal rating (14A) is already")
    print("  below our CONFIRMED continuous 20A RMS operating point (A-01), and by the")
    print("  time you reach 20A you're already at the datasheet's own 30%-inductance-")
    print("  droop saturation point, with zero headroom to the performance-rated current")
    print("  either. Continuous operation at 20A on this specific part means:")
    print("    - running past its dT=40K thermal rating (14A) - expect a bigger temp rise")
    print("      than the part's own rating implies, not just 'some derating'")
    print("    - operating with the core already ~30% softened (inductance down), which")
    print("      also pushes the achieved LC cutoff frequency lower than nominal and")
    print("      increases core loss")
    print("  This inductor is undersized for continuous 20A phase current. Needs either")
    print("  a bigger/different part in the same footprint class, or the current")
    print("  assumption revisited - not something to wave through as a minor margin issue.")


def fc_for_lc(l_henries, c_farads):
    return 1.0 / (2 * math.pi * math.sqrt(l_henries * c_farads))


def required_c_for_fc(l_henries, fc_hz):
    return 1.0 / ((2 * math.pi * fc_hz) ** 2 * l_henries)


def lc_filter_report():
    print()
    print("=" * 78)
    print(f"LC filter: L = {L*1e6:.1f} uH (744771010), C = {C_CHOSEN*1e6:.0f} uF (1210 case)")
    print("=" * 78)
    fc_chosen = fc_for_lc(L, C_CHOSEN)
    print(f"  Achieved -3dB cutoff = {fc_chosen/1e3:.1f} kHz")
    print(f"  vs. original {F_C_TARGET_ORIGINAL/1e3:.0f} kHz wish - well above it, but a defensible")
    print("  compromise: comfortably below f_sw=100kHz (attenuates switching harmonics),")
    print("  comfortably above the ~400-500 Hz motor electrical fundamental you cited,")
    print("  and both L and C are now realistic, sourceable component values.")

    print()
    print("  For reference, cutoff across nearby practical C values at this L:")
    print(f"  {'C':>8} | {'fc':>10}")
    for c_uf in (4.7, 10, 22, 47, 100):
        fc = fc_for_lc(L, c_uf * 1e-6)
        marker = "  <- chosen" if abs(c_uf * 1e-6 - C_CHOSEN) < 1e-12 else ""
        print(f"  {c_uf:>5} uF | {fc/1e3:>8.1f} kHz{marker}")

    c_for_5k = required_c_for_fc(L, F_C_TARGET_ORIGINAL)
    print()
    print(f"  (For reference: exactly hitting the original 5 kHz wish at 1 uH would still")
    print(f"  need {c_for_5k*1e6:.0f} uF/phase - still impractical; the 1 uH bump from 0.47 uH")
    print(f"  helps but doesn't get 5 kHz into realistic capacitor territory on its own.)")


if __name__ == "__main__":
    dcr_loss_report()
    lc_filter_report()
