"""
PowerDrive - input-stage losses unlocked by the 500 W power target: input
disconnect conduction loss (D9) and the 48V->12V aux buck's own conversion
loss (C3).

Both depend on the total DC-link INPUT current, which is a different
quantity from the per-phase current (A-01/A-02) - it's what the input
disconnect, the fuse, and the input connector actually see. Previously
flagged as "not yet computed" pending this input.

D-33: the discrete Q7 FET + charge pump is superseded by the Infineon
XDP720 digital eFuse - conduction loss below uses the eFuse's own integrated
FET (RDS(on)), not the old discrete part (see git history for that part's
numbers).

Run directly: python input_stage_losses.py
"""

import math

# ---------------------------------------------------------------------------
# Board-level parameters
# ---------------------------------------------------------------------------
P_MAX = 500.0        # W, absolute max drive power target (user-directed)
V_BUS_NOM = 48.0      # V (D-03)
V_BUS_MIN = 24.0      # V (A-04) - worst-case-current stress point, not necessarily
                      # a continuous 500W operating condition
T_AMBIENT = 40.0      # degC (A-03)

AUX_BUCK_EFFICIENCY = 0.80  # user-directed, INCLUDES the buck's own quiescent
                            # current - i.e. this single number is the whole
                            # input-to-output conversion efficiency, nothing
                            # added on top of it.

# ---------------------------------------------------------------------------
# Input disconnect - Infineon XDP720 digital eFuse (Datasheets/XDP720.pdf,
# Table 23, "Power MOSFET"), D-33 - supersedes the discrete Q7 FET
# ---------------------------------------------------------------------------
Q7_RDS_ON_25C_TYP = 3.0e-3   # Ohm, integrated FET, typ (VDD_VIN=VIN=54V, Tj=25 degC test setup)
Q7_RDS_ON_25C_MAX = 3.7e-3   # Ohm, max

# NOTE: this preliminary datasheet doesn't give an RDS(on)-vs-Tj curve either
# (no "Electrical characteristics diagrams" section was found/reviewed).
# Reusing the same approximate multiplier shape seen across this session's
# other OptiMOS-family parts (~1.85x at 125 degC) as a placeholder - flag
# this as a rougher estimate than A1's FET number, which used a real,
# part-specific Diagram 9 curve.
Q7_RDS_ON_MULT_125C = 1.85


# ---------------------------------------------------------------------------
# +12V rail load itemized so far (see gate_drive.py, aux_supply.py) - C1 is
# still incomplete (missing housekeeping comparators, LEDs, other digital
# logic), so this is a floor, not the real total.
# ---------------------------------------------------------------------------
I_GATE_CHARGE_MA = 24.0    # mA, gate_drive.py board total, typ Qg, locked-in FET
I_LDO_INPUT_MA = 30.3      # mA, aux_supply.py, MCU 3V3 LDO input current (=output current)
I_DRIVER_QUIESCENT_REF_MA = 23.2  # mA, gate_drive.py reference (4 ICs x 2 rails,
                                  # datasheet's own 500kHz test point - conservative,
                                  # likely high for our 100kHz, but real hardware
                                  # current, included here rather than ignored)
VDD_RAIL = 12.0            # V


def bus_current(power, voltage):
    return power / voltage


def q7_report():
    i_nom = bus_current(P_MAX, V_BUS_NOM)
    i_minv = bus_current(P_MAX, V_BUS_MIN)

    print("=" * 78)
    print(f"DC-link input current at P_max = {P_MAX:.0f} W")
    print("=" * 78)
    print(f"  At nominal bus ({V_BUS_NOM:.0f} V): {i_nom:.2f} A")
    print(f"  At minimum bus ({V_BUS_MIN:.0f} V, A-04): {i_minv:.2f} A "
          f"- worst-case stress figure, not assumed continuous")

    print()
    print("=" * 78)
    print("Input eFuse (XDP720) conduction loss, D9 - supersedes discrete Q7 (D-33)")
    print("=" * 78)
    rds_125_typ = Q7_RDS_ON_25C_TYP * Q7_RDS_ON_MULT_125C
    rds_125_max = Q7_RDS_ON_25C_MAX * Q7_RDS_ON_MULT_125C
    p_nom_typ = i_nom ** 2 * rds_125_typ
    p_nom_max = i_nom ** 2 * rds_125_max
    p_minv_typ = i_minv ** 2 * rds_125_typ
    print(f"  RDS(on) @125 degC (approx multiplier {Q7_RDS_ON_MULT_125C}x): "
          f"{rds_125_typ*1e3:.2f} mOhm typ / {rds_125_max*1e3:.2f} mOhm max")
    print(f"  At {i_nom:.2f} A (nominal 48V bus, rated continuous operating point):")
    print(f"    P_eFuse = {p_nom_typ:.3f} W typ / {p_nom_max:.3f} W max-spec")
    print(f"  Stress check at {i_minv:.2f} A (500W delivered at min 24V bus):")
    print(f"    P_eFuse = {p_minv_typ:.3f} W typ - {p_minv_typ/p_nom_typ:.1f}x higher; confirm this")
    print(f"    combination (max power at min bus) is a real operating case, not just A-04's")
    print(f"    bootstrap/UVLO reference point, before treating it as a design corner.")

    print()
    print("XDP720's own 20A max continuous rating check (D-33 flag):")
    print(f"  {i_nom:.2f} A nominal vs. 20 A rated -> {(1-i_nom/20)*100:.0f}% headroom - comfortable.")
    print(f"  {i_minv:.2f} A worst-case (min bus) vs. 20 A rated -> "
          f"{'still clears' if i_minv < 20 else 'EXCEEDS rating'}, "
          f"{abs(1-i_minv/20)*100:.0f}% {'headroom' if i_minv < 20 else 'over'} - the eFuse's own"
          f" rating is nearly consumed by the same stress case as the connector (OQ-29).")

    print()
    print("Input connector check (XT30(2+2), rated 15A / 30A momentary, BOM):")
    print(f"  {i_nom:.2f} A nominal vs. 15 A rated -> {(1-i_nom/15)*100:.0f}% headroom - comfortable.")
    print(f"  {i_minv:.2f} A worst-case (min bus) vs. 15 A rated -> "
          f"{'still clears' if i_minv < 15 else 'EXCEEDS rating'}, "
          f"{abs(1-i_minv/15)*100:.0f}% {'headroom' if i_minv < 15 else 'over'}.")


def aux_buck_report():
    print()
    print("=" * 78)
    print(f"Aux 48V->12V buck loss (C3), efficiency = {AUX_BUCK_EFFICIENCY*100:.0f}% "
          f"(user-directed, includes the buck's own quiescent draw)")
    print("=" * 78)
    i_12v_total_ma = I_GATE_CHARGE_MA + I_LDO_INPUT_MA + I_DRIVER_QUIESCENT_REF_MA
    p_out = (i_12v_total_ma / 1e3) * VDD_RAIL
    p_in = p_out / AUX_BUCK_EFFICIENCY
    p_loss = p_in - p_out

    print(f"  +12V rail load itemized so far:")
    print(f"    Gate-charge current (gate_drive.py)     : {I_GATE_CHARGE_MA:.1f} mA")
    print(f"    MCU 3V3 LDO input current (aux_supply.py): {I_LDO_INPUT_MA:.1f} mA")
    print(f"    Driver quiescent (reference, gate_drive.py): {I_DRIVER_QUIESCENT_REF_MA:.1f} mA")
    print(f"    Total (incomplete - see below)           : {i_12v_total_ma:.1f} mA")
    print()
    print(f"  P_out (+12V rail, total known load) = {p_out*1e3:.0f} mW")
    print(f"  P_in (drawn from VBUS_RAW)           = {p_in*1e3:.0f} mW")
    print(f"  P_loss (dissipated in the buck)       = {p_loss*1e3:.0f} mW")
    print()
    print("  STILL INCOMPLETE (C1): housekeeping comparators/logic, status LEDs,")
    print("  comms transceivers, any other +12V or +3V3-via-buck-chain consumer are not")
    print("  itemized yet. This buck-loss number will grow once C1 closes - treat it as")
    print("  a floor, same caveat as loss_summary.py's board total.")


if __name__ == "__main__":
    q7_report()
    aux_buck_report()
