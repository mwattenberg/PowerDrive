"""
PowerDrive - gate resistor sizing and gate-drive power loss.

Covers calcs B1 (driver current), B2 (gate resistor), A5 (gate-drive loss) from
Design/02_design_calculations.md, for the phase_leg half-bridge (x4 legs, x2
FETs/leg = 8 FETs total).

Topology: one external gate resistor per FET (Rg_HS, Rg_LS), matching the
driver datasheet's own reference circuit (2EDL8x2x, Figure 11) - not a split
on/off-with-diode network. Sized to hit a target turn-on dV/dt; turn-off dV/dt
falls out of the driver's (faster) pull-down path and is reported, not
independently targeted. A split network is a possible later refinement, not
needed unless the resulting turn-off speed proves inadequate for shoot-through
margin (B3) or EMI (F1).

Sources (Design/Datasheets/):
- IQE036N08NM6SC.pdf                  half-bridge FET (LOCKED IN), Table 4 & 6
- 2EDL8024G3C_2EDL8x2x-family.pdf     gate driver, Section 4 (2EDL8x24 variant)

FET updated from the original ISC016N08NM8SC to the locked-in IQE036N08NM6SC
(3x3mm PG-WHSON-8, chosen for board area - see 03_bom_candidates.md). Its gate
charge is much smaller (lower RDS(on)-x-area FOM trades against higher
RDS(on)), which changes the gate resistor value materially - re-run in full
below rather than just scaling the old result.

Run directly: python gate_drive.py
"""

import math

# ---------------------------------------------------------------------------
# Board-level parameters
# ---------------------------------------------------------------------------
VDD = 12.0          # V, gate-drive rail ("+12V" / VDrv, D-09/D-11)
V_BUS_NOM = 48.0     # V, nominal DC link (D-03) - approximates the switched-node swing
F_SW = 100e3         # Hz, nominal switching frequency (D-07)
N_LEGS = 4
N_FETS_PER_LEG = 2   # high-side + low-side
N_FETS = N_LEGS * N_FETS_PER_LEG   # 8

DVDT_TARGET = 5.0e9  # V/s (5 V/ns) - user-specified moderate turn-on slew target

# ---------------------------------------------------------------------------
# IQE036N08NM6SC - half-bridge FET, LOCKED IN (Datasheets/IQE036N08NM6SC.pdf)
# Table 6 "Gate charge characteristics", test condition VDD=40 V, ID=15 A,
# VGS=0..10 V unless noted. Table 4 for R_G and R_DS(on).
# ---------------------------------------------------------------------------
QGD_TYP = 6.8e-9      # C, gate-to-drain (Miller) charge, typ
QGD_MAX = 10.2e-9     # C, max
QSW_TYP = 10.7e-9     # C, datasheet's own "switching charge" row, typ (no max given)
QG_TOTAL_TYP = 30e-9  # C, total gate charge, typ
QG_TOTAL_MAX = 38e-9  # C, total gate charge, max
V_PLATEAU_TYP = 4.9   # V, Miller plateau voltage
R_G_INT = 1.0         # Ohm, internal gate resistance, typ (Table 4; min 0.4, max 1.7)

# NOTE on the dV/dt formula: I_miller = Qgd * (dV/dt) / V_BUS_NOM treats Qgd
# as an average Miller charge applied over our actual switched voltage
# (V_BUS_NOM), not the datasheet's own 40 V characterization voltage. This is
# the standard simplified gate-resistor sizing approximation (Crss is
# strongly voltage-dependent, so neither a fully rigorous treatment nor this
# shortcut is exact) - expect ~20% order-of-magnitude uncertainty, tighten up
# in Phase 5 with bench/SPICE data if the resulting speed proves marginal.

# ---------------------------------------------------------------------------
# 2EDL8024G3C - gate driver (Datasheets/2EDL8024G3C_2EDL8x2x-family.pdf)
# Section 4, VDD = VHB = 12 V test condition (matches VDD above), 2EDL8x24 variant
# ---------------------------------------------------------------------------
R_PU_HS = 1.0    # Ohm, high-side pull-up (typ)
R_PU_LS = 1.0    # Ohm, low-side pull-up (typ)
R_PD_HS = 0.5    # Ohm, high-side pull-down (typ)
R_PD_LS = 0.35   # Ohm, low-side pull-down (typ)

I_SOURCE_PEAK = 4.0    # A, both HS/LS, 2EDL8x24
I_SINK_PEAK_HS = 5.0   # A
I_SINK_PEAK_LS = 6.0   # A

IDDO_REF_500KHZ = 2.9e-3  # A, VDD operating current, typ, AT the datasheet's own
                          # 500 kHz test point (per rail: VDD and VHB each draw
                          # roughly this). Reference only - no datasheet scaling
                          # law is given to rescale to our 100 kHz, so this is a
                          # conservative (probably high) reference, not a result.

R_THJA_VSON10 = 60.0  # degC/W, VSON-10, 6 cm^2 single-layer copper (driver Table 4.6)
T_AMBIENT = 40.0      # degC, A-03 assumption

E24 = [1.0, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2.0, 2.2, 2.4, 2.7, 3.0,
       3.3, 3.6, 3.9, 4.3, 4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1]


def nearest_e24(value):
    if value <= 0:
        return 0.0
    decade = 10 ** math.floor(math.log10(value))
    candidates = [e * d for d in (decade / 10, decade, decade * 10) for e in E24]
    return min(candidates, key=lambda c: abs(c - value))


def size_gate_resistor(qgd=QGD_TYP):
    """External Rg per FET (HS, LS), sized for DVDT_TARGET on turn-on."""
    i_miller = qgd * DVDT_TARGET / V_BUS_NOM
    r_total_on = (VDD - V_PLATEAU_TYP) / i_miller
    r_ext_hs_raw = r_total_on - R_PU_HS - R_G_INT
    r_ext_ls_raw = r_total_on - R_PU_LS - R_G_INT
    return {
        "i_miller_target": i_miller,
        "r_total_on": r_total_on,
        "r_ext_hs_raw": r_ext_hs_raw,
        "r_ext_ls_raw": r_ext_ls_raw,
        "r_ext_hs": nearest_e24(r_ext_hs_raw),
        "r_ext_ls": nearest_e24(r_ext_ls_raw),
    }


def achieved_slew(r_ext, r_pu, r_pd, qgd=QGD_TYP):
    """dV/dt actually achieved on turn-on and turn-off with a chosen Rg."""
    r_on = r_pu + r_ext + R_G_INT
    r_off = r_pd + r_ext + R_G_INT
    i_on = (VDD - V_PLATEAU_TYP) / r_on
    i_off = V_PLATEAU_TYP / r_off
    return {
        "r_on": r_on,
        "r_off": r_off,
        "i_on": i_on,
        "i_off": i_off,
        "dvdt_on": i_on * V_BUS_NOM / qgd,
        "dvdt_off": i_off * V_BUS_NOM / qgd,
    }


def gate_drive_power(r_ext, r_pu, r_pd, qg_total):
    """Split the per-FET gate-drive loss between driver, Rg, and the FET's
    own internal gate resistance, for one FET's turn-on and turn-off paths.

    Model: total energy dissipated in the series gate-charge path per full
    switching cycle is Qg_total * VDD (standard result for charging then
    discharging an equivalent gate capacitance through resistive paths),
    split evenly between the turn-on path (driver pull-up + Rg + R_G_int) and
    the turn-off path (driver pull-down + Rg + R_G_int), and within each path
    apportioned in proportion to resistance (same current flows through all
    three in series).
    """
    e_per_edge = 0.5 * qg_total * VDD  # J, per edge (on or off), per FET
    p_on_total = e_per_edge * F_SW
    p_off_total = e_per_edge * F_SW

    r_on_path = r_pu + r_ext + R_G_INT
    r_off_path = r_pd + r_ext + R_G_INT

    p_driver = p_on_total * r_pu / r_on_path + p_off_total * r_pd / r_off_path
    p_rg = p_on_total * r_ext / r_on_path + p_off_total * r_ext / r_off_path
    p_fet_int = p_on_total * R_G_INT / r_on_path + p_off_total * R_G_INT / r_off_path

    return {"p_driver": p_driver, "p_rg": p_rg, "p_fet_int": p_fet_int,
            "p_total": p_driver + p_rg + p_fet_int}


def report():
    sized = size_gate_resistor()
    print("=" * 78)
    print("Gate resistor sizing (target dV/dt = %.1f V/ns, V_bus_nom = %.0f V)"
          % (DVDT_TARGET / 1e9, V_BUS_NOM))
    print("=" * 78)
    print(f"  I_miller (target)        = {sized['i_miller_target']*1e3:.1f} mA")
    print(f"  R_total_on required      = {sized['r_total_on']:.3f} ohm"
          f"  (= (VDD - Vplateau) / I_miller = ({VDD}-{V_PLATEAU_TYP})/{sized['i_miller_target']*1e3:.1f}mA)")
    print(f"  R_ext_HS  raw / E24      = {sized['r_ext_hs_raw']:.3f} ohm -> {sized['r_ext_hs']:.1f} ohm")
    print(f"  R_ext_LS  raw / E24      = {sized['r_ext_ls_raw']:.3f} ohm -> {sized['r_ext_ls']:.1f} ohm")

    print()
    print("Achieved slew with rounded E24 resistors:")
    for label, r_ext, r_pu, r_pd in (
        ("HS", sized["r_ext_hs"], R_PU_HS, R_PD_HS),
        ("LS", sized["r_ext_ls"], R_PU_LS, R_PD_LS),
    ):
        a_typ = achieved_slew(r_ext, r_pu, r_pd, QGD_TYP)
        a_max = achieved_slew(r_ext, r_pu, r_pd, QGD_MAX)
        print(f"  {label}: Rg={r_ext:.1f} ohm  "
              f"turn-on {a_typ['dvdt_on']/1e9:.2f} V/ns (typ Qgd) / "
              f"{a_max['dvdt_on']/1e9:.2f} V/ns (max Qgd)   "
              f"turn-off {a_typ['dvdt_off']/1e9:.2f} V/ns (typ Qgd)")

    print()
    print("=" * 78)
    print("Gate-drive power loss per FET, split driver / Rg / FET-internal")
    print("=" * 78)
    totals = {"driver": 0.0, "rg": 0.0, "fet_int": 0.0}
    for label, r_ext, r_pu, r_pd, count in (
        ("HS", sized["r_ext_hs"], R_PU_HS, R_PD_HS, N_LEGS),
        ("LS", sized["r_ext_ls"], R_PU_LS, R_PD_LS, N_LEGS),
    ):
        p_typ = gate_drive_power(r_ext, r_pu, r_pd, QG_TOTAL_TYP)
        p_max = gate_drive_power(r_ext, r_pu, r_pd, QG_TOTAL_MAX)
        print(f"  {label} (x{count} legs): per FET  driver={p_typ['p_driver']*1e3:.1f} mW  "
              f"Rg={p_typ['p_rg']*1e3:.1f} mW  FET-internal={p_typ['p_fet_int']*1e3:.1f} mW  "
              f"(typ Qg)  |  total={p_typ['p_total']*1e3:.1f} mW  "
              f"[{p_max['p_total']*1e3:.1f} mW max Qg]")
        totals["driver"] += p_typ["p_driver"] * count
        totals["rg"] += p_typ["p_rg"] * count
        totals["fet_int"] += p_typ["p_fet_int"] * count

    board_total = sum(totals.values())
    print()
    print("Board totals (8 FETs, typical Qg):")
    print(f"  Gate driver ICs (4x, sum of HS+LS channels) : {totals['driver']*1e3:.1f} mW")
    print(f"  External gate resistors (8x)                : {totals['rg']*1e3:.1f} mW")
    print(f"  FET internal gate resistance (8x, feeds A1) : {totals['fet_int']*1e3:.1f} mW")
    print(f"  Board total gate-drive loss (driver + Rg)   : {(totals['driver']+totals['rg'])*1e3:.1f} mW")

    print()
    print(f"  Per driver IC (2 channels, one leg)         : {(totals['driver']/N_LEGS)*1e3:.1f} mW")
    dt_per_driver = (totals["driver"] / N_LEGS) * R_THJA_VSON10
    print(f"  -> junction rise on RthJA={R_THJA_VSON10:.0f} C/W (VSON-10, 6cm^2 Cu): "
          f"{dt_per_driver:.2f} degC above {T_AMBIENT:.0f} degC ambient "
          f"-> ~{T_AMBIENT + dt_per_driver:.1f} degC junction. Gate-drive loss alone; "
          "negligible against the 125 degC max junction rating.")

    print()
    print("=" * 78)
    print("Contribution to +12V (VDrv) rail current - preview for calc C2")
    print("=" * 78)
    i_vdd_per_fet_typ = QG_TOTAL_TYP * F_SW
    i_vdd_board_typ = i_vdd_per_fet_typ * N_FETS
    i_vdd_board_max = QG_TOTAL_MAX * F_SW * N_FETS
    print(f"  Gate-charge current draw from +12V, per FET : {i_vdd_per_fet_typ*1e3:.2f} mA (typ Qg)")
    print(f"  Board total (8 FETs)                        : {i_vdd_board_typ*1e3:.2f} mA (typ) "
          f"/ {i_vdd_board_max*1e3:.2f} mA (max Qg)")
    print(f"  Reference: driver's own operating current (VDD, VHB each), "
          f"datasheet value at its 500 kHz test point: {IDDO_REF_500KHZ*1e3:.1f} mA/rail. "
          f"4 ICs x 2 rails = {4*2*IDDO_REF_500KHZ*1e3:.1f} mA upper-bound reference "
          f"(our 100 kHz should draw less; no datasheet scaling law given to be precise).")
    print(f"  NOT yet a complete C2: excludes any other +12V loads.")


if __name__ == "__main__":
    report()
