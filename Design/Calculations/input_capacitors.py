"""
PowerDrive - DC-link bulk capacitor selection check: Panasonic OS-CON
63SXE120M against the Kolar ripple-current requirement (calc D1/D3, real
part).

Candidate: Panasonic OS-CON SXE series, 63SXE120M
Design/Datasheets/Panasonic_OSCON_AAB8000C262.pdf
  - 63 V rated, 120 uF +/-20%, size F13 (10x13mm)
  - ESR: 25 mOhm max (100-300 kHz, +20 degC)
  - Ripple current, TWO tiers (this is the part of the datasheet that matters
    most here):
      "Ripple current"           1030 mA rms  @ 100 kHz, case temp 105..125 degC
      "Allowable ripple current" 3280 mA rms  @ 100 kHz, case temp <=105 degC
    i.e. 3.28 A is only valid if the case is kept at or below 105 degC -
    exceed that (e.g. from the ripple current's own I^2*ESR self-heating,
    or high ambient) and the rating drops to 1.03 A. The datasheet gives no
    case-to-ambient thermal resistance figure to close this loop from a hand
    calc - which tier actually applies needs a bench/thermal check, not
    assumed from the "cool" number alone.
  - Frequency correction factor for ripple current: 1.0 for 100 kHz <= f <
    500 kHz (our switching frequency sits right in this band) - no further
    derating needed on that count.
  - Banner on the datasheet: "This series is not a recommended product. Not
    recommended for new design." - a real sourcing/obsolescence risk,
    independent of the electrical numbers below.

Uses the Kolar eq.(32) DC-link ripple current from dc_link.py's result
(14.14 A RMS at A-01=20A) as the required total ripple current.

Run directly: python input_capacitors.py
"""

import math

I_C_RMS_REQUIRED = 10.0 / math.sqrt(2)  # A, Kolar eq.32 result (dc_link.py),
                                         # A-01=10A (revised down from 20A - D-20)

# ---------------------------------------------------------------------------
# Panasonic OS-CON 63SXE120M (Datasheets/Panasonic_OSCON_AAB8000C262.pdf)
# ---------------------------------------------------------------------------
C_PER_CAP = 120e-6        # F
V_RATED = 63.0             # V
V_BUS_MAX = 60.0           # V (D-03)
ESR_MAX = 25e-3            # Ohm, 100-300kHz, +20 degC
RIPPLE_ALLOWABLE = 3.280   # A rms, @100kHz, case Tx <= 105 degC ("the 3A figure")
RIPPLE_RATED_HOT = 1.030   # A rms, @100kHz, 105 degC < case Tx <= 125 degC


def per_cap_stats(n_caps):
    i_per_cap = I_C_RMS_REQUIRED / n_caps
    p_per_cap = i_per_cap ** 2 * ESR_MAX
    return {
        "n": n_caps,
        "c_total_uf": n_caps * C_PER_CAP * 1e6,
        "i_per_cap": i_per_cap,
        "p_per_cap": p_per_cap,
        "p_total": p_per_cap * n_caps,
        "ratio_vs_allowable": i_per_cap / RIPPLE_ALLOWABLE,
        "ratio_vs_hot": i_per_cap / RIPPLE_RATED_HOT,
    }


def report():
    print("=" * 78)
    print("Panasonic OS-CON 63SXE120M vs. required DC-link ripple current")
    print("=" * 78)
    print(f"  Required I_C,rms (Kolar eq.32, A-01=10A)  = {I_C_RMS_REQUIRED:.2f} A")
    print(f"  Per-cap rating, 'allowable' (case <=105C) = {RIPPLE_ALLOWABLE:.2f} A")
    print(f"  Per-cap rating, hot (105C < case <=125C)  = {RIPPLE_RATED_HOT:.2f} A")
    print(f"  ESR (max, 100-300kHz)                     = {ESR_MAX*1e3:.0f} mOhm")
    print(f"  Voltage: {V_RATED:.0f} V rated vs. {V_BUS_MAX:.0f} V max bus "
          f"-> {(1-V_BUS_MAX/V_RATED)*100:.1f}% margin (D-03) - tight for an "
          f"electrolytic, worth a second look against derating guidance.")

    print()
    print(f"{'N caps':>7} | {'C total':>9} | {'I/cap':>7} | {'vs 3.28A':>9} | "
          f"{'vs 1.03A':>9} | {'P/cap':>7} | {'P total':>8}")
    for n in (2, 3, 4, 5, 6):
        s = per_cap_stats(n)
        print(f"{s['n']:>7} | {s['c_total_uf']:>7.0f}uF | {s['i_per_cap']:>5.2f}A | "
              f"{s['ratio_vs_allowable']:>8.2f}x | {s['ratio_vs_hot']:>8.2f}x | "
              f"{s['p_per_cap']:>5.2f}W | {s['p_total']:>6.2f}W")

    s2 = per_cap_stats(2)
    print()
    print(f"Your proposal (N=2, {s2['c_total_uf']:.0f} uF total):")
    print(f"  {s2['i_per_cap']:.2f} A/cap required vs. {RIPPLE_ALLOWABLE:.2f} A allowable "
          f"-> {s2['ratio_vs_allowable']:.2f}x over the 'cool' rating "
          f"(down from 2.16x at the earlier 20A design point)")
    print(f"  Self-heating at max ESR: {s2['p_per_cap']:.2f} W/cap "
          f"({s2['p_total']:.2f} W bank total) - much better than a generic")
    print(f"  100 mOhm-ESR assumption would give (this part's low ESR is exactly")
    print(f"  what makes over-driving it a more defensible call than for a")
    print(f"  higher-ESR part at the same current).")
    print()
    print("  UNRESOLVED: whether the 3.28A ('cool') or 1.03A ('hot') tier actually")
    print("  applies depends on whether the case stays <=105 degC under this")
    print("  self-heating plus ambient - the datasheet gives no thermal-resistance")
    print("  figure to close this loop by hand. If the hot tier ends up applying,")
    print(f"  the over-rating is {s2['ratio_vs_hot']:.1f}x, not {s2['ratio_vs_allowable']:.1f}x. Needs a bench")
    print("  thermal check (or a manufacturer thermal-derating curve, if one exists")
    print("  beyond this datasheet) before finalizing N=2 as a lifetime trade-off")
    print("  rather than an unknown one.")
    print()
    print("  SEPARATE, STILL-OPEN CHECK: this only verifies ripple-current/ESR")
    print("  capability, not D2 (bulk capacitance needed for bus-sag / regen-energy")
    print("  absorption) - N=2 (240uF) hasn't been checked against that requirement")
    print("  yet; it's a different constraint that could independently push N up.")
    print()
    print("  FLAG: datasheet banner reads 'This series is not a recommended")
    print("  product. Not recommended for new design.' - an obsolescence/sourcing")
    print("  risk independent of the electrical numbers. Fine for a workflow/")
    print("  prototype build (OQ-09); revisit before any production BOM.")


if __name__ == "__main__":
    report()
