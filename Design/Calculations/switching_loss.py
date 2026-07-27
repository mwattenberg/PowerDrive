"""
PowerDrive - half-bridge FET hard-switching (turn-on/turn-off overlap) loss
estimate, calc A2, for the locked-in IQE036N08NM6SC (D-29).

Model: E_sw,on = 0.5 * V_bus * I * t_v,on ; E_sw,off = 0.5 * V_bus * I * t_v,off
- the classic linear-ramp overlap-energy approximation (voltage falls/rises
linearly while current is already at its switched value; the current-transition
sub-interval is folded in by using the voltage transition time, the usual
first-pass simplification). Datasheet delay times (t_d(on), t_d(off)) are
excluded on purpose - during those intervals the device is not yet
transitioning, so no simultaneous V*I overlap occurs; they matter for dead
time (B3), not for switching energy.

Per the user's instruction, this looks at 10 A RMS only - the switched
current is taken as a flat 10 A for every event, not duty/instant-weighted
across the sinusoidal cycle. That's a simplification (real per-event current
varies with the instantaneous phase current) but a reasonable single-number
estimate at this design stage.

Two transition-time sources are compared:
1. This design's OWN gate resistor (8.2 Ohm, from gate_drive.py's B2 sizing)
   -> derived from the achieved dV/dt at that Rg. This is what actually
   happens on this board.
2. The datasheet's own tr/tf, measured at Rg,ext=1.6 Ohm (a fast bench/tester
   condition, NOT our driver's much higher effective gate resistance) - shown
   only to make explicit how much slower (and lossier) our deliberately-larger
   gate resistor is than the manufacturer's default fast test condition.
   Using (1) is the correct number for THIS design; (2) would understate loss.

Run directly: python switching_loss.py
"""

# ---------------------------------------------------------------------------
# Board-level parameters
# ---------------------------------------------------------------------------
V_BUS_NOM = 48.0     # V, nominal DC link (D-03)
F_SW = 100e3         # Hz (D-07)
I_SWITCHED = 10.0    # A - per user's instruction, flat 10A RMS, not duty-weighted
N_LEGS = 4
N_FETS_PER_LEG = 2
N_FETS = N_LEGS * N_FETS_PER_LEG

# ---------------------------------------------------------------------------
# This design's actual gate circuit (from gate_drive.py, D-29/B2 - locked in)
# ---------------------------------------------------------------------------
VDD = 12.0
R_EXT = 8.2          # Ohm, E24 gate resistor chosen in gate_drive.py
R_PU = 1.0           # Ohm, driver pull-up (2EDL8024G3C, typ)
R_PD_HS = 0.5        # Ohm, driver pull-down HS
R_PD_LS = 0.35       # Ohm, driver pull-down LS
R_G_INT = 1.0        # Ohm, IQE036N08NM6SC internal gate resistance, typ (Table 4)
QGD_TYP = 6.8e-9     # C, IQE036N08NM6SC Miller charge, typ (Datasheets/IQE036N08NM6SC.pdf, Table 6)
V_PLATEAU_TYP = 4.9  # V

# ---------------------------------------------------------------------------
# Datasheet's own switching times (Datasheets/IQE036N08NM6SC.pdf, Table 5)
# Test condition: VDD=40V, VGS=10V, ID=15A, Rg,ext=1.6 Ohm - a fast bench
# condition, NOT representative of our much higher effective gate resistance.
# ---------------------------------------------------------------------------
DATASHEET_TR = 2.3e-9   # s, rise time
DATASHEET_TF = 4.0e-9   # s, fall time


def our_transition_times():
    """Voltage transition time achieved with THIS design's actual gate
    resistor (8.2 Ohm), derived the same way as gate_drive.py's
    achieved_slew(): I_miller = (VDD-Vplateau)/R_on for turn-on,
    Vplateau/R_off for turn-off; dV/dt = I_miller*V_bus/Qgd;
    t = V_bus/dVdt = Qgd/I_miller."""
    r_on = R_PU + R_EXT + R_G_INT
    i_on = (VDD - V_PLATEAU_TYP) / r_on
    t_on = QGD_TYP / i_on

    results = {}
    for label, r_pd in (("HS", R_PD_HS), ("LS", R_PD_LS)):
        r_off = r_pd + R_EXT + R_G_INT
        i_off = V_PLATEAU_TYP / r_off
        t_off = QGD_TYP / i_off
        results[label] = {"t_on": t_on, "t_off": t_off}
    return results


def switching_energy(t_on, t_off, v_bus=V_BUS_NOM, i=I_SWITCHED):
    e_on = 0.5 * v_bus * i * t_on
    e_off = 0.5 * v_bus * i * t_off
    return e_on, e_off


def report():
    print("=" * 78)
    print(f"Switching transition times: this design's Rg=8.2 ohm vs. datasheet's Rg=1.6 ohm")
    print("=" * 78)
    ours = our_transition_times()
    for label, t in ours.items():
        print(f"  {label}: t_on(v) = {t['t_on']*1e9:.2f} ns   t_off(v) = {t['t_off']*1e9:.2f} ns"
              f"   (our actual gate circuit)")
    print(f"  Datasheet (Rg,ext=1.6 ohm, fast bench condition): "
          f"tr = {DATASHEET_TR*1e9:.1f} ns   tf = {DATASHEET_TF*1e9:.1f} ns")
    ratio_on = ours["HS"]["t_on"] / DATASHEET_TR
    print(f"  -> our turn-on transition is {ratio_on:.1f}x SLOWER than the datasheet's own")
    print(f"     fast-bench number - using the datasheet tr/tf directly would understate our")
    print(f"     real switching loss by roughly this factor. This is the direct cost of the")
    print(f"     larger gate resistor chosen in B2 for a controlled 5 V/ns dV/dt.")

    print()
    print("=" * 78)
    print(f"Switching energy per event, I = {I_SWITCHED:.0f} A, V_bus = {V_BUS_NOM:.0f} V")
    print("=" * 78)
    print(f"{'':>6} | {'E_on (our Rg)':>14} | {'E_off (our Rg)':>15} | {'E_total':>10} | "
          f"{'P_sw/FET':>10}")
    totals_p_sw = {}
    for label, t in ours.items():
        e_on, e_off = switching_energy(t["t_on"], t["t_off"])
        e_total = e_on + e_off
        p_sw = e_total * F_SW
        totals_p_sw[label] = p_sw
        print(f"{label:>6} | {e_on*1e6:>11.3f} uJ | {e_off*1e6:>12.3f} uJ | "
              f"{e_total*1e6:>7.3f} uJ | {p_sw*1e3:>7.1f} mW")

    print()
    print("For comparison, using the datasheet's own (much faster) tr/tf directly:")
    e_on_ds, e_off_ds = switching_energy(DATASHEET_TR, DATASHEET_TF)
    p_sw_ds = (e_on_ds + e_off_ds) * F_SW
    print(f"  E_total = {(e_on_ds+e_off_ds)*1e6:.3f} uJ  ->  P_sw/FET = {p_sw_ds*1e3:.1f} mW "
          f"({p_sw_ds/((totals_p_sw['HS']+totals_p_sw['LS'])/2):.2f}x lower than our real number - "
          f"WOULD BE WRONG for this design)")

    print()
    print("=" * 78)
    print("Board totals (A2 - switching loss only, hard-switching overlap)")
    print("=" * 78)
    p_hs_board = totals_p_sw["HS"] * N_LEGS
    p_ls_board = totals_p_sw["LS"] * N_LEGS
    board_total = p_hs_board + p_ls_board
    print(f"  HS switches (x{N_LEGS}): {p_hs_board*1e3:.0f} mW")
    print(f"  LS switches (x{N_LEGS}): {p_ls_board*1e3:.0f} mW")
    print(f"  Board total A2:          {board_total*1e3:.0f} mW ({board_total:.2f} W)")
    print()
    print("  NOTE: hard-switching overlap loss only. Does NOT include:")
    print("  - A3 (dead-time/body-diode conduction loss) - needs a dead-time value (B3, open)")
    print("  - A4 (reverse-recovery loss) - needs dead time and the actual commutation di/dt")
    print("  - Uses a flat 10A for every switching event, not duty/instant-weighted across")
    print("    the sinusoidal phase current - a reasonable single-number estimate, not a")
    print("    cycle-integrated one.")


if __name__ == "__main__":
    report()
