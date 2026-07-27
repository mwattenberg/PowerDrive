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
    print("Rated/saturation current vs. 10A continuous (A-01) / 20A peak (A-02)")
    print("=" * 78)
    print(f"  I_R (dT=40K 'rated current', Class C)      = {I_RATED:.1f} A  "
          f"vs. {I_PHASE_RMS:.0f} A continuous -> {(1-I_PHASE_RMS/I_RATED)*100:.0f}% headroom, comfortable")
    print(f"  I_sat @10% dL/L                            = {I_SAT_10PCT:.1f} A typ  "
          f"vs. {I_PHASE_RMS:.0f} A continuous -> clear, {(1-I_PHASE_RMS/I_SAT_10PCT)*100:.0f}% margin")
    print(f"  I_RP ('performance rated current', dT=40K) = {I_RATED_PERFORMANCE:.1f} A  "
          f"vs. {I_PEAK:.0f} A peak -> exactly equals it")
    print(f"  I_sat @30% dL/L                             = {I_SAT_30PCT:.1f} A typ  "
          f"vs. {I_PEAK:.0f} A peak -> exactly equals it (~30% inductance droop AT peak)")
    print()
    print("  Resolved: the earlier concern (this part undersized for CONTINUOUS 20A) is")
    print("  gone now that continuous current is 10A - clear of both the thermal rating")
    print("  and the 10%-droop saturation point with real margin.")
    print()
    print("  Remaining, EXPLICITLY ACCEPTED trade-off: at the 20A peak (short-duration,")
    print("  heavy acceleration only), the inductor sits right at its 30%-droop saturation")
    print("  point - partial core saturation during those events. Consequences, accepted")
    print("  as transient rather than continuous (same reasoning as the DC-link capacitor")
    print("  trade-off in D-17): reduced effective inductance (softer, less effective")
    print("  filtering) and increased core loss for the duration of the acceleration event")
    print("  only - not a continuous thermal/lifetime problem like the 20A-continuous case")
    print("  would have been.")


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
