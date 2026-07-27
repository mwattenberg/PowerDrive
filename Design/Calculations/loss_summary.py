"""
PowerDrive - consolidated component-by-component loss breakdown at the
confirmed 10 A RMS continuous operating point (A-01).

This pulls together every loss number computed so far in this Calculations/
folder into one table, organized by physical component rather than by calc
ID - and is explicit about what's still missing, rather than presenting a
partial picture as if it were complete A6.

Sources (each number re-derived here using the same formulas/constants as
the originating script, so this file is runnable standalone):
  - power_stage.py         -> A1, FET conduction loss
  - switching_loss.py      -> A2, FET switching loss
  - gate_drive.py          -> A5, gate-drive loss (driver / Rg / FET-internal)
  - phase_filter.py        -> F2, output inductor DCR loss
  - input_capacitors.py    -> D1/D3, DC-link capacitor ESR loss
  - aux_supply.py          -> C4, MCU LDO loss
  - input_stage_losses.py  -> D9 (Q7 conduction), C3 (aux buck), unlocked by
                              the 500 W power target and the 80%-incl-quiescence
                              buck efficiency assumption

Run directly: python loss_summary.py
"""

I_PHASE_RMS = 10.0   # A, confirmed continuous design point (A-01)
V_BUS_NOM = 48.0     # V (D-03)
F_SW = 100e3         # Hz (D-07)
N_LEGS = 4
N_FETS = 2 * N_LEGS
TJ = 125.0           # degC, evaluation point used throughout


def fet_conduction_total():
    """A1, from power_stage.py - IQE036N08NM6SC, Diagram 9 curve."""
    i_sw = I_PHASE_RMS / 2 ** 0.5
    rds_on_25c_typ = 3.1e-3
    mult_at_125 = 1.88  # interpolated, power_stage.py's RDS_ON_TEMP_MULT
    p_per_fet = i_sw ** 2 * rds_on_25c_typ * mult_at_125
    return p_per_fet * N_FETS


def fet_switching_total():
    """A2, from switching_loss.py - our actual Rg=8.2 ohm, flat 10A per event."""
    vdd, r_ext, r_pu, r_g_int = 12.0, 8.2, 1.0, 1.0
    qgd, v_plateau = 6.8e-9, 4.9
    r_on = r_pu + r_ext + r_g_int
    i_on = (vdd - v_plateau) / r_on
    t_on = qgd / i_on
    p_total = 0.0
    for r_pd in (0.5, 0.35):  # HS, LS
        r_off = r_pd + r_ext + r_g_int
        i_off = v_plateau / r_off
        t_off = qgd / i_off
        e_on = 0.5 * V_BUS_NOM * I_PHASE_RMS * t_on
        e_off = 0.5 * V_BUS_NOM * I_PHASE_RMS * t_off
        p_total += (e_on + e_off) * F_SW * N_LEGS
    return p_total


def gate_drive_totals():
    """A5, from gate_drive.py - returns (driver, rg, fet_internal) board totals."""
    vdd, r_ext, r_pu_hs, r_pu_ls = 12.0, 8.2, 1.0, 1.0
    r_pd_hs, r_pd_ls, r_g_int = 0.5, 0.35, 1.0
    qg_total_typ = 30e-9
    totals = {"driver": 0.0, "rg": 0.0, "fet_int": 0.0}
    for r_pu, r_pd in ((r_pu_hs, r_pd_hs), (r_pu_ls, r_pd_ls)):
        e_per_edge = 0.5 * qg_total_typ * vdd
        p_on = e_per_edge * F_SW
        p_off = e_per_edge * F_SW
        r_on_path = r_pu + r_ext + r_g_int
        r_off_path = r_pd + r_ext + r_g_int
        p_driver = p_on * r_pu / r_on_path + p_off * r_pd / r_off_path
        p_rg = p_on * r_ext / r_on_path + p_off * r_ext / r_off_path
        p_fet = p_on * r_g_int / r_on_path + p_off * r_g_int / r_off_path
        totals["driver"] += p_driver * N_LEGS
        totals["rg"] += p_rg * N_LEGS
        totals["fet_int"] += p_fet * N_LEGS
    return totals


def inductor_dcr_total():
    """F2, from phase_filter.py - Wuerth 7443340220, typ R_DC."""
    r_dc_typ = 5.3e-3
    return I_PHASE_RMS ** 2 * r_dc_typ * N_LEGS


def dc_link_cap_total():
    """D1/D3, from input_capacitors.py - Kolar eq.32, 2x OS-CON 63SXE120M, max ESR."""
    import math
    i_c_rms = I_PHASE_RMS / math.sqrt(2)
    esr_max = 25e-3
    n_caps = 2
    i_per_cap = i_c_rms / n_caps
    return i_per_cap ** 2 * esr_max * n_caps


def mcu_ldo_loss():
    """C4, from aux_supply.py - fixed, does not scale with phase current."""
    v_in, v_out, p_mcu = 12.0, 3.3, 0.100
    i_out = p_mcu / v_out
    return (v_in - v_out) * i_out


def efuse_conduction_loss():
    """D9, from input_stage_losses.py - XDP720 eFuse (D-33, supersedes discrete
    Q7), at P_MAX=500W, nominal 48V bus."""
    p_max, v_bus_nom = 500.0, 48.0
    i_bus = p_max / v_bus_nom
    rds_on_25c_typ = 3.0e-3
    mult_125 = 1.85  # approximate, borrowed shape - see input_stage_losses.py
    return i_bus ** 2 * rds_on_25c_typ * mult_125


def aux_buck_loss():
    """C3, from input_stage_losses.py - 80% efficiency (incl. quiescence),
    applied to the +12V rail load known so far (still incomplete, C1)."""
    efficiency = 0.80
    i_12v_total = (24.0 + 30.3 + 23.2) / 1e3  # A - gate charge + LDO input + driver ref
    p_out = i_12v_total * 12.0
    p_in = p_out / efficiency
    return p_in - p_out


def report():
    fet_cond = fet_conduction_total()
    fet_sw = fet_switching_total()
    gd = gate_drive_totals()
    ind = inductor_dcr_total()
    dclink = dc_link_cap_total()
    mcu_ldo = mcu_ldo_loss()
    q7 = efuse_conduction_loss()
    aux_buck = aux_buck_loss()

    fet_total = fet_cond + fet_sw + gd["fet_int"]

    print("=" * 78)
    print(f"PowerDrive loss breakdown by component - I_phase,rms = {I_PHASE_RMS:.0f} A, "
          f"Tj = {TJ:.0f} degC where applicable")
    print("=" * 78)
    print(f"{'Component':<42} {'Loss mechanism':<24} {'Board total':>10}")
    print("-" * 78)
    print(f"{'Half-bridge FETs (x' + str(N_FETS) + ')':<42} {'Conduction (A1)':<24} {fet_cond:>8.2f} W")
    print(f"{'':<42} {'Switching (A2)':<24} {fet_sw:>8.2f} W")
    print(f"{'':<42} {'Internal gate R (A5)':<24} {gd['fet_int']:>8.3f} W")
    print(f"{'  -> FET subtotal':<42} {'':<24} {fet_total:>8.2f} W")
    print(f"{'Gate driver ICs (x' + str(N_LEGS) + ')':<42} {'Gate-drive delivery (A5)':<24} {gd['driver']:>8.3f} W")
    print(f"{'External gate resistors (x' + str(N_FETS) + ')':<42} {'Rg dissipation (A5)':<24} {gd['rg']:>8.3f} W")
    print(f"{'Output filter inductors (x' + str(N_LEGS) + ')':<42} {'DCR (F2)':<24} {ind:>8.2f} W")
    print(f"{'DC-link bulk capacitors (x2)':<42} {'ESR (D1/D3)':<24} {dclink:>8.2f} W")
    print(f"{'MCU LDO (12V->3V3)':<42} {'Dissipation (C4)':<24} {mcu_ldo:>8.2f} W")
    print(f"{'Input eFuse (XDP720, D-33)':<42} {'Conduction @500W (D9)':<24} {q7:>8.2f} W")
    print(f"{'Aux 48V->12V buck':<42} {'Conversion loss (C3)':<24} {aux_buck:>8.2f} W")

    computed_total = fet_total + gd["driver"] + gd["rg"] + ind + dclink + mcu_ldo + q7 + aux_buck
    print("-" * 78)
    print(f"{'TOTAL, computed contributors only':<66} {computed_total:>8.2f} W")

    print()
    print("=" * 78)
    print("NOT YET COMPUTED - missing from the total above, not assumed zero")
    print("=" * 78)
    print("  - A3 (dead-time/body-diode loss) and A4 (reverse-recovery loss) - both need")
    print("    a dead-time value (B3, still open)")
    print("  - Output filter capacitor ESR loss - no specific part/ESR chosen yet")
    print("  - Current sensor (TLI5572) supply current - expected small (mA-level)")
    print("  - Housekeeping/comms/LED loads on +12V and +3V3 - C1 still incomplete, so")
    print("    the aux buck loss above is itself a floor (its input load will grow)")
    print("  - eFuse's own RDS(on)-vs-Tj curve was not pulled (unlike the phase FETs) - a")
    print("    borrowed multiplier shape was used, rougher than A1's number")
    print("  - Fuse, TVS, protection comparators - expected negligible, not computed")
    print()
    print(f"  Realistic board total is HIGHER than {computed_total:.1f} W once these land -")
    print("  this is a floor, not a complete A6.")


if __name__ == "__main__":
    report()
