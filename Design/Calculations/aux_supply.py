"""
PowerDrive - auxiliary rail loss, MCU LDO stage (calc C4, contributes to C1).

Confirmed design point: MCU (PSOC C3 M5) draws ~100 mW on +3V3, supplied by an
LDO from the +12V (VDrv) rail - not a buck, per the rail chain in D-14
(48V -> 12V -> 3V3 -> LC filter -> 3V3A, no 5V rail).

Scope: this covers the MCU's own +3V3 load only. Other +3V3 consumers
(housekeeping comparators/logic, comms_io, pull-ups) are not yet itemized -
this is a first line item toward C1 (total aux budget), not a complete one.
An LDO makes sense at this load level per the C4 open question in
02_design_calculations.md ("hinges entirely on the 3V3 load") - 100 mW is
small enough that the ~9V drop dissipates trivially even though the
percentage efficiency is poor. Revisit if the total +3V3 load grows enough
that the absolute dissipation becomes a thermal problem.

Run directly: python aux_supply.py
"""

V_IN = 12.0     # V, +12V "VDrv" rail (D-09/D-11)
V_OUT = 3.3     # V, +3V3 digital rail (D-14)
P_MCU = 0.100   # W, MCU load on +3V3 (100 mW - dictated as "100 megawatts",
                # corrected here: 100 MW is not physically sensible for an
                # MCU, 100 mW is the obviously-intended figure)


def report():
    v_drop = V_IN - V_OUT
    i_out = P_MCU / V_OUT
    p_loss = v_drop * i_out
    p_in = i_out * V_IN
    efficiency = P_MCU / p_in

    print("=" * 78)
    print(f"MCU LDO: {V_IN:.0f} V -> {V_OUT:.1f} V, {P_MCU*1e3:.0f} mW load")
    print("=" * 78)
    print(f"  I_out (MCU load current)   = {i_out*1e3:.1f} mA")
    print(f"  V_drop across LDO          = {v_drop:.1f} V")
    print(f"  P_loss (dissipated in LDO) = {p_loss*1e3:.1f} mW")
    print(f"  P_in (drawn from +12V)     = {p_in*1e3:.1f} mW")
    print(f"  Efficiency                 = {efficiency*100:.1f} %")
    print()
    print(f"  I_in contribution to +12V rail budget (C1/C2 preview): {i_out*V_OUT/V_IN*1e3:.1f} mA")
    print("  (= P_in / V_IN; small next to the gate-drive current from")
    print("  gate_drive.py, but adds up once other +3V3 consumers are itemized)")
    print()
    print(f"  {p_loss*1e3:.0f} mW is trivial to dissipate on its own (any small SOT-23")
    print("  LDO handles it with margin) despite the poor % efficiency - the LDO")
    print("  choice over a buck is justified as long as the TOTAL +3V3 load stays")
    print("  in this range. Re-run this calc once housekeeping/comms_io +3V3 loads")
    print("  are itemized (C1) - if the total load grows into the multi-hundred-mA")
    print("  range, the LDO's dissipation (not just its efficiency) becomes real")
    print("  and a buck for the 12V->3V3 stage should be reconsidered.")


if __name__ == "__main__":
    report()
