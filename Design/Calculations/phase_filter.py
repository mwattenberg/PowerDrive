"""
PowerDrive - per-phase output EMI filter: inductor DCR loss and LC cutoff
sizing (calc F1, F2, contributes a new line item toward A6).

Candidate inductor (Design/Datasheets/WE_7443340220.pdf):
Wuerth Elektronik 7443340220, WE-HCC SMT High Current Cube Inductor, 2.2 uH,
8.4x7.2mm footprint - chosen for board area (vs. the 744771010's 12x12mm,
D-27/D-28's NEMA17 area pressure). Supersedes the 744771010 / 1 uH candidate,
which itself superseded the original 74477009 / 0.47 uH candidate - see git
history for those parts' numbers.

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
I_PHASE_RMS = 10.0   # A, confirmed continuous design point (A-01, revised down
                     # from 20A specifically to resolve this inductor's
                     # saturation/thermal problem - see D-20)
I_PEAK = 20.0        # A, confirmed peak (A-02, revised down from 40A placeholder) -
                     # short-duration only (heavy acceleration); partial core
                     # saturation here is explicitly accepted, not a placeholder gap
F_SW = 100e3          # Hz (D-07)
F_C_TARGET_ORIGINAL = 5.0e3   # Hz, original -3dB wish
C_CHOSEN = 10e-6      # F, user's realistic 1210-case value

# ---------------------------------------------------------------------------
# Wuerth 7443340220 (Datasheets/WE_7443340220.pdf), electrical properties table
# ---------------------------------------------------------------------------
FOOTPRINT_MM = (8.4, 7.2)  # body footprint (vs. 744771010's 12x12mm - the reason for this pick)
L = 2.2e-6              # H, @ 100kHz/10mA, +/-20% tolerance
L_TOL = 0.20
R_DC_TYP = 5.3e-3       # Ohm, @ 20 degC
R_DC_MAX = 5.6e-3       # Ohm, @ 20 degC
I_RATED_PERFORMANCE = 14.8  # A, dT=40K max, "performance rated current" (IEC 62024-2-2024, Class D)
I_SAT_10PCT = 11.3      # A typ, |dL/L| < 10%
I_SAT_30PCT = 12.9      # A typ, |dL/L| < 30% -- datasheet does not characterize beyond this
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
    print("  (Similar order to the 744771010's 1.2/2.0W board total - slightly higher DCR")
    print("  typ, but the max-spec figure actually comes out lower here.)")

    print()
    print("=" * 78)
    print("Rated/saturation current vs. 10A continuous (A-01) / 20A peak (A-02)")
    print("=" * 78)
    print(f"  I_RP ('performance rated current', dT=40K) = {I_RATED_PERFORMANCE:.1f} A  "
          f"vs. {I_PHASE_RMS:.0f} A continuous -> {(1-I_PHASE_RMS/I_RATED_PERFORMANCE)*100:.0f}% headroom")
    print(f"  I_sat @10% dL/L                            = {I_SAT_10PCT:.1f} A typ  "
          f"vs. {I_PHASE_RMS:.0f} A continuous -> only {(1-I_PHASE_RMS/I_SAT_10PCT)*100:.0f}% margin - TIGHT")
    print(f"  I_sat @30% dL/L                             = {I_SAT_30PCT:.1f} A typ  "
          f"vs. {I_PEAK:.0f} A peak -> peak EXCEEDS this by {I_PEAK-I_SAT_30PCT:.1f} A")
    print()
    print("  WORSE than the 744771010 (1uH, 12x12mm) on current margin, better on area.")
    print("  At the SAME 10A/20A operating point that part accepted:")
    print(f"    - continuous 10A margin to the 10%-droop point shrinks from 36% (744771010)")
    print(f"      to only {(1-I_PHASE_RMS/I_SAT_10PCT)*100:.0f}% here - this part runs close to first-noticeable")
    print("      saturation even in NORMAL continuous operation, not just at peak.")
    print(f"    - the 20A peak now EXCEEDS the datasheet's own characterized range entirely")
    print(f"      (30%-droop point is only {I_SAT_30PCT:.1f}A) - the 744771010 landed exactly on this")
    print("      boundary and was accepted as a transient trade-off (D-20); this part goes")
    print("      PAST the boundary into unquantified territory - droop, core loss, and heating")
    print("      at 20A peak are not characterized by this datasheet at all.")
    print()
    print(f"  Footprint win: {FOOTPRINT_MM[0]}x{FOOTPRINT_MM[1]}mm = "
          f"{FOOTPRINT_MM[0]*FOOTPRINT_MM[1]:.0f} mm^2 vs. 744771010's 144 mm^2 - saves "
          f"{4*(144-FOOTPRINT_MM[0]*FOOTPRINT_MM[1]):.0f} mm^2 across 4 legs (see board_area_budget.py).")
    print("  This is a real, larger area win than the FET package swap (~153 mm^2) - but the")
    print("  current-margin trade-off is a genuine step backward, not just a smaller version")
    print("  of the already-accepted D-20 compromise. Needs an explicit decision, not a quiet")
    print("  substitution.")


def fc_for_lc(l_henries, c_farads):
    return 1.0 / (2 * math.pi * math.sqrt(l_henries * c_farads))


def required_c_for_fc(l_henries, fc_hz):
    return 1.0 / ((2 * math.pi * fc_hz) ** 2 * l_henries)


def lc_filter_report():
    print()
    print("=" * 78)
    print(f"LC filter: L = {L*1e6:.1f} uH (7443340220), C = {C_CHOSEN*1e6:.0f} uF (1210 case)")
    print("=" * 78)
    fc_chosen = fc_for_lc(L, C_CHOSEN)
    print(f"  Achieved -3dB cutoff = {fc_chosen/1e3:.1f} kHz (was 50.3 kHz with the 744771010/1uH)")
    print("  Filter-wise this is a mild IMPROVEMENT - closer to the original 5 kHz wish,")
    print("  comfortably below f_sw=100kHz, comfortably above the ~400-500 Hz fundamental.")
    print("  The problem with this part is current rating (above), not filter performance.")

    print()
    print("  For reference, cutoff across nearby practical C values at this L:")
    print(f"  {'C':>8} | {'fc':>10}")
    for c_uf in (4.7, 10, 22, 47, 100):
        fc = fc_for_lc(L, c_uf * 1e-6)
        marker = "  <- chosen" if abs(c_uf * 1e-6 - C_CHOSEN) < 1e-12 else ""
        print(f"  {c_uf:>5} uF | {fc/1e3:>8.1f} kHz{marker}")

    c_for_5k = required_c_for_fc(L, F_C_TARGET_ORIGINAL)
    print()
    print(f"  (For reference: exactly hitting the original 5 kHz wish at 2.2uH would still")
    print(f"  need {c_for_5k*1e6:.0f} uF/phase - still impractical.)")


if __name__ == "__main__":
    dcr_loss_report()
    lc_filter_report()
