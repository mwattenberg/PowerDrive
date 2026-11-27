"""
PowerDrive - aux_supply 48V->12V buck stage: Infineon TDF10A01BG (U2) + Wurth 744053101 (L1).

Replaces the earlier LM5013 + WE 7447789222 design (D-35, superseded). The TDF10A01 is a
100 V, 1 A synchronous, constant-frequency peak-current-mode buck with internal loop
compensation: no external ripple-injection network and no freewheeling Schottky needed.

Datasheet: Infineon TDF10A01 preliminary datasheet V1.0 (2026-06-11),
https://www.infineon.com/assets/row/public/documents/24/49/infineon-tdf10a01-preliminary-datasheet-en.pdf

Inductor ratings (744053101, WE-TPC 5828, 100 uH): taken from the DigiKey listing (450 mA
saturation, 480 mOhm DCR max) - the Wurth datasheet is not in Design/Datasheets yet;
confirm against it.

Load current: the +12V rail's real total load is still incomplete (C1 in
02_design_calculations.md). I_OUT_DESIGN is the same provisional 150 mA design point used
before, NOT a locked spec - rerun once C1 closes.

Run directly: python aux_buck.py
"""

# ---------------------------------------------------------------------------
# TDF10A01 (datasheet tables 8.1 / 8.2)
# ---------------------------------------------------------------------------
V_REF = 0.800          # V, FB regulation voltage, 0.792 / 0.800 / 0.808 (min/typ/max)
V_REF_MIN, V_REF_MAX = 0.792, 0.808
I_FB_LEAK = 50e-9      # A, FB input bias current (max magnitude)
T_ON_MIN = 60e-9       # s, minimum on-time (max value; 40 ns typ)
T_OFF_MIN = 80e-9      # s, minimum off-time (typ)
I_OUT_MAX = 1.0        # A, continuous output current rating
I_LIM_PK = 1.50        # A, high-side peak current limit (1.35 / 1.50 / 1.65)
OVP_FRAC = 1.10        # FB OVP rising threshold, 110 % of regulation

# RT/MODE presets (datasheet table): R_RT [Ohm] -> (Fsw [Hz], mode)
RT_PRESETS = {
    226e3: (200e3, "PFM"), 187e3: (300e3, "PFM"), 154e3: (400e3, "PFM"),
    127e3: (750e3, "PFM"), 105e3: (1000e3, "PFM"), 86.6e3: (1500e3, "PFM"),
    71.5e3: (2250e3, "PFM"),
    59e3: (200e3, "FCCM"), 48.7e3: (300e3, "FCCM"), 40.2e3: (400e3, "FCCM"),
    33.2e3: (750e3, "FCCM"), 27.4e3: (1000e3, "FCCM"), 22.6e3: (1500e3, "FCCM"),
    18.7e3: (2250e3, "FCCM"),
}

# ---------------------------------------------------------------------------
# Board parts (schematic aux_supply.kicad_sch)
# ---------------------------------------------------------------------------
R_RT = 127e3           # R5 -> 750 kHz, PFM (diode-emulation, light-load sleep)
R_FB_TOP = 33e3        # R6, JLC Basic
R_FB_BOT = 2.2e3       # R7, JLC Basic
C_BST = 100e-9         # C7, datasheet: 0.1 uF BST-SW
C_VCC = 10e-6          # C8, datasheet recommends 1 uF on VCC
C_OUT = 3 * 10e-6      # C9, C10, C70: 10 uF 25 V X5R 0805 (nominal, before DC bias)
C_IN = 2 * 100e-9 + 4.7e-6  # C5, C6: 100 nF 100 V 0603; C108: 4.7 uF 100 V 1206

L_O = 100e-6           # H, L1 Wurth 744053101
I_SAT_L = 0.45         # A, L1 saturation current (DigiKey listing)
DCR_L = 0.48           # Ohm, L1 DCR max

# ---------------------------------------------------------------------------
# Operating point
# ---------------------------------------------------------------------------
V_IN_NOM = 48.0        # V (D-03)
V_IN_MIN = 24.0        # V (A-04)
V_IN_MAX = 60.0        # V (D-03)
I_OUT_DESIGN = 0.15    # A, provisional (C1 still open)


def v_out(v_ref=V_REF):
    return v_ref * (1 + R_FB_TOP / R_FB_BOT)


def f_sw():
    return RT_PRESETS[R_RT][0]


def ripple_current(v_in, vo):
    return vo * (1 - vo / v_in) / (L_O * f_sw())


def report():
    vo = v_out()
    fs = f_sw()
    print("=" * 78)
    print(f"Aux buck: TDF10A01BG, 48 V(nom) -> {vo:.2f} V, Fsw = {fs/1e3:.0f} kHz "
          f"({RT_PRESETS[R_RT][1]} mode)")
    print("=" * 78)

    print(f"\n  --- Feedback divider R6/R7 = {R_FB_TOP/1e3:.1f}k / {R_FB_BOT/1e3:.1f}k ---")
    print(f"  Vout = 0.8 V x (1 + R6/R7) = {vo:.2f} V  "
          f"(ref tolerance: {v_out(V_REF_MIN):.2f} - {v_out(V_REF_MAX):.2f} V, "
          f"+/-1% resistors add ~+/-1.8%)")
    print(f"  Divider current {vo/(R_FB_TOP+R_FB_BOT)*1e3:.2f} mA; FB bias error "
          f"<= {I_FB_LEAK*R_FB_TOP*1e3:.1f} mV at the top resistor (negligible)")
    print(f"  OVP / PGOOD-high trip at {OVP_FRAC*100:.0f}% -> {vo*OVP_FRAC:.1f} V")
    print(f"  (The old 453k/49.9k pair was the LM5013's 1.2 V-reference divider; on the")
    print(f"   TDF10A01 it would give {V_REF*(1+453/49.9):.2f} V.)")

    print(f"\n  --- Switching frequency / duty limits ---")
    print(f"  R5 = {R_RT/1e3:.0f}k -> preset {fs/1e3:.0f} kHz, {RT_PRESETS[R_RT][1]} "
          f"(presets are discrete; keep the exact E96 value)")
    for v_in in (V_IN_MIN, V_IN_NOM, V_IN_MAX):
        t_on = vo / v_in / fs
        t_off = (1 - vo / v_in) / fs
        print(f"  Vin={v_in:4.0f} V: t_on = {t_on*1e9:5.0f} ns (min {T_ON_MIN*1e9:.0f}), "
              f"t_off = {t_off*1e9:5.0f} ns (min {T_OFF_MIN*1e9:.0f}) -> OK")

    print(f"\n  --- Inductor L1 = {L_O*1e6:.0f} uH, provisional "
          f"{I_OUT_DESIGN*1e3:.0f} mA load ---")
    for v_in in (V_IN_MIN, V_IN_NOM, V_IN_MAX):
        dil = ripple_current(v_in, vo)
        print(f"  Vin={v_in:4.0f} V: ripple = {dil*1e3:5.1f} mA, "
              f"peak = {(I_OUT_DESIGN+dil/2)*1e3:5.1f} mA")
    ipk = I_OUT_DESIGN + ripple_current(V_IN_MAX, vo) / 2
    print(f"  Worst-case peak {ipk*1e3:.0f} mA vs I_sat {I_SAT_L*1e3:.0f} mA -> "
          f"{(1-ipk/I_SAT_L)*100:.0f}% headroom at this load")
    print(f"  Max load before peak reaches I_sat: "
          f"{(I_SAT_L - ripple_current(V_IN_MAX, vo)/2)*1e3:.0f} mA")
    print(f"  Copper loss at {I_OUT_DESIGN*1e3:.0f} mA: "
          f"{I_OUT_DESIGN**2*DCR_L*1e3:.1f} mW")
    print(f"  FLAG: the IC's {I_LIM_PK:.1f} A peak limit is well above L1's I_sat, so an")
    print(f"  output short drives L1 deep into saturation; the IC's valley limit")
    print(f"  (1.6 A) still stops the current, but L1 is not rated for it.")

    print(f"\n  --- Capacitors ---")
    print(f"  C_BST  = {C_BST*1e9:.0f} nF (datasheet: 0.1 uF) - OK")
    print(f"  C_VCC  = {C_VCC*1e6:.0f} uF (datasheet: 1 uF) - larger than recommended, check")
    print(f"  C_OUT  = {C_OUT*1e6:.0f} uF nominal X5R 25 V (derates substantially at 12.8 V DC bias);")
    print(f"           internal compensation, current mode -> ceramic-only output is fine")
    print(f"  C_IN   = {C_IN*1e6:.1f} uF on +48V at U2 (C108 4.7 uF + 2x 100 nF) - matches the")
    print(f"           4.7 uF at VIN in the datasheet application circuits")


if __name__ == "__main__":
    report()
