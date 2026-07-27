"""
PowerDrive - aux_supply 48V->12V buck stage: LM5013 (TI) + WE 7447789222 inductor.

User-directed part picks:
  - LM5013: 100V, 3.5A non-synchronous COT buck, SO PowerPAD-8 (DDA).
  - WE 7447789222: WE-PD 7332 shielded power inductor. NOTE - the marking code
    "221" and the datasheet's own spec table give 220 uH, not the 300 uH
    figure originally requested from experience. Using the real datasheet
    value (220 uH) here; flagged, not silently substituted.

Operating point matches the LM5013 datasheet's own worked example almost
exactly (Vin_nom=48V, Vout=12V, Fsw=300kHz) - so the Type III ripple-injection
network (RA/CA/CB) and feedback divider (RFB1/RFB2) below are the SAME values
the datasheet derives for that example, not independently re-derived, since
Eq 16-18 depend only on Vin/Vout/Fsw/RFB, not on load current or inductor
value. What's NOT reusable from their example is the ripple-current /
peak-current numbers, since our inductor (220uH) and load current (~150 mA
design point, way below their 3.5A) are both very different.

Load current: the +12V rail's real total load is still incomplete (C1 in
02_design_calculations.md - housekeeping/comms_io/LED consumers not yet
itemized). I_OUT_DESIGN below is a provisional design point (~2x the current
known floor of 77.5mA from input_stage_losses.py), NOT a locked spec - rerun
this once C1 closes.

Run directly: python aux_buck.py
"""

import math

# ---------------------------------------------------------------------------
# Fixed part parameters (datasheets)
# ---------------------------------------------------------------------------
V_REF = 1.2          # V, LM5013 FB regulation voltage (typ, table 7.5)
RDS_ON_HS = 0.25     # Ohm, LM5013 integrated high-side FET (typ)
T_ON_MIN = 50e-9     # s, minimum controllable on-time
I_PEAK_TYP = 4.2      # A, LM5013 peak current limit threshold (typ)

L_O = 220e-6         # H, WE 7447789222 - REAL datasheet value (marking "221"),
                     # not the 300 uH originally requested - see module docstring
I_SAT_10PCT = 0.42   # A, |dL/L| < 10% (typ)
I_SAT_30PCT = 0.53   # A, |dL/L| < 30% (typ)
I_RATED_40K = 0.43   # A, rated current at dT=40K (max)

# ---------------------------------------------------------------------------
# Board operating point
# ---------------------------------------------------------------------------
V_IN_NOM = 48.0      # V (D-03)
V_IN_MIN = 24.0      # V (A-04, minimum bus)
V_IN_MAX = 60.0      # V (D-03, absolute max bus)
V_OUT = 12.0         # V, +12V "VDrv" rail (D-11/D-13)
F_SW = 300e3         # Hz, chosen to match the LM5013's own worked example at
                     # this exact Vout - gives a clean 100 kOhm RON (Eq 7)

I_OUT_KNOWN_FLOOR = 0.0775   # A, from input_stage_losses.py (77.5 mA) - INCOMPLETE
I_OUT_DESIGN = 0.15          # A, provisional design point (~2x known floor) -
                             # NOT locked, revisit once C1 (housekeeping/comms_io/
                             # LED +12V and +3V3-via-buck loads) is itemized

# Feedback divider - reused directly from the LM5013 datasheet's own example
# (same Vin_nom/Vout/Fsw operating point)
R_FB1 = 453e3        # Ohm
R_FB2 = 49.9e3        # Ohm

# Type III ripple-injection network - also reused from the datasheet example
R_A = 453e3           # Ohm
C_A = 3.3e-9          # F
C_B = 56e-12          # F
T_TR_SETTLING = 75e-6  # s, load-transient settling time assumption (datasheet default)


def ron_resistor():
    ron_kohm = V_OUT * 2500 / (F_SW / 1e3)
    return ron_kohm * 1e3


def ripple_current(v_in):
    return (V_OUT / (F_SW * L_O)) * (1 - V_OUT / v_in)


def peak_current(i_out, v_in):
    return i_out + ripple_current(v_in) / 2


def min_duty_check():
    d_min = T_ON_MIN * F_SW
    v_in_max_before_freq_drop = V_OUT / (T_ON_MIN * F_SW)
    return d_min, v_in_max_before_freq_drop


def output_cap_min(v_ripple_target):
    return ripple_current(V_IN_NOM) / (8 * F_SW * v_ripple_target)


def feedback_check():
    v_out_actual = V_REF * (1 + R_FB1 / R_FB2)
    return v_out_actual


def report():
    print("=" * 78)
    print("Aux buck: LM5013 (TI), 48V(nom) -> 12V, Fsw = 300 kHz")
    print("=" * 78)

    ron = ron_resistor()
    print(f"  R_RON (Eq 7, for {F_SW/1e3:.0f} kHz at Vout={V_OUT:.0f}V) = {ron/1e3:.1f} kOhm"
          f" -> use 100 kOhm 1% (matches datasheet's own example exactly)")

    d_min, vin_max_before_drop = min_duty_check()
    print(f"\n  Minimum controllable duty cycle (Eq 8): {d_min*100:.2f}%")
    print(f"  Actual duty at max bus (D-03): {V_OUT/V_IN_MAX*100:.1f}% "
          f"(60V bus) - {'OK, well above minimum' if V_OUT/V_IN_MAX > d_min else 'VIOLATION'}")
    print(f"  Vin(max) before Fsw would need to drop (Eq 9): {vin_max_before_drop:.0f} V "
          f"-> way above our {V_IN_MAX:.0f}V max bus, never an issue here")

    print(f"\n  --- Ripple / peak current, real 220uH inductor, provisional "
          f"{I_OUT_DESIGN*1e3:.0f} mA design point ---")
    for v_in, label in [(V_IN_MIN, "min bus"), (V_IN_NOM, "nom bus"), (V_IN_MAX, "max bus")]:
        dil = ripple_current(v_in)
        ipk = peak_current(I_OUT_DESIGN, v_in)
        print(f"  Vin={v_in:5.1f}V ({label:>8s}): ripple dIL = {dil*1e3:5.1f} mA, "
              f"peak IL = {ipk*1e3:5.1f} mA")

    ipk_worst = peak_current(I_OUT_DESIGN, V_IN_MAX)
    print(f"\n  Worst-case peak current (max bus): {ipk_worst*1e3:.1f} mA")
    print(f"  vs. inductor I_SAT_10% (typ)  {I_SAT_10PCT*1e3:.0f} mA -> "
          f"{(1 - ipk_worst/I_SAT_10PCT)*100:.0f}% headroom")
    print(f"  vs. inductor I_RATED (dT=40K) {I_RATED_40K*1e3:.0f} mA -> "
          f"{(1 - ipk_worst/I_RATED_40K)*100:.0f}% headroom")
    print("  Comfortable at THIS provisional design point. FLAG: if C1 pushes the real")
    print("  +12V load much past ~250-300 mA total, headroom against this inductor's")
    print(f"  {I_SAT_10PCT*1e3:.0f}/{I_RATED_40K*1e3:.0f} mA sat/rated current shrinks fast - re-run this")
    print("  calc once C1 closes, same pattern as the OQ-28 output-inductor flag.")

    v_out_check = feedback_check()
    print(f"\n  --- Feedback divider (reused from datasheet's own {V_OUT:.0f}V example) ---")
    print(f"  R_FB1={R_FB1/1e3:.0f} kOhm, R_FB2={R_FB2/1e3:.1f} kOhm -> "
          f"Vout = {v_out_check:.3f} V ({(v_out_check/V_OUT-1)*100:+.1f}% vs. {V_OUT:.0f}V target)")

    print(f"\n  --- Type III ripple-injection network (reused, same Vin/Vout/Fsw/RFB) ---")
    print(f"  R_A = {R_A/1e3:.0f} kOhm, C_A = {C_A*1e12:.0f} pF, C_B = {C_B*1e12:.0f} pF")
    print(f"  Needed because a light, ceramic-output-cap design like ours generates very")
    print(f"  little natural ripple at FB (dIL is tiny at {I_OUT_DESIGN*1e3:.0f} mA) - COT")
    print(f"  control needs the injected ramp for clean single-pulse switching.")

    c_out_min = output_cap_min(V_OUT * 0.005)
    print(f"\n  --- Output capacitor ---")
    print(f"  C_OUT >= {c_out_min*1e6:.3f} uF for 0.5% ripple (Eq 13) - trivially small at this")
    print(f"  load/inductor combo. Use 10-22uF X7R 25V ceramic anyway (matches datasheet's own")
    print(f"  22uF choice) for load-transient response, not ripple-current sizing.")

    print(f"\n  --- Input capacitor ---")
    print(f"  2x 2.2uF X7R ceramic at VIN (datasheet's own recommendation, >= 4.4uF")
    print(f"  high-frequency input cap) - our light load makes the ripple-current-derived")
    print(f"  Eq 15 minimum trivially smaller, so use the datasheet's flat recommendation.")

    print(f"\n  --- Fixed/required parts (not a design choice) ---")
    print(f"  C_BST = 2.2 nF, 50V X7R, BST-to-SW (datasheet-mandated, 1.5-2.5nF abs max range)")

    print(f"\n  --- STILL OPEN (not yet selected, D-note) ---")
    print(f"  Schottky diode D_SW: need VR >= 1.25x Vin_max = {1.25*V_IN_MAX:.0f} V min ->")
    print(f"  pick a 100V-rated part; current rating should clear the {I_PEAK_TYP:.1f} A peak")
    print(f"  current-limit threshold for reliability, not just the {I_OUT_DESIGN*1e3:.0f} mA")
    print(f"  normal load - e.g. a 100V/2A-5A SMB/SMA Schottky (part TBD, same bucket as")
    print(f"  the fuse/TVS 'not yet selected' items in 03_bom_candidates.md).")


if __name__ == "__main__":
    report()
