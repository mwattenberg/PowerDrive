"""Current sensing with the TLI5572-AE04E1 (calc E1, E2, E6): range, noise, encoder-magnet stray field.

Field per amp and magnet field are calculated, not measured. The magnet is modelled as a point dipole at
the current sensors and as a uniformly magnetised disc on its own axis.
"""
import numpy as np

SENS = 0.340          # V/mT at 3.3 V
MT_PER_A = 0.20       # calculated from the rev 2 copper
VDDA, COUNTS = 3.3, 4096
B_LIN = (VDDA / 2 - 0.3) / SENS          # mT, linear output range 0.3 V .. VDD - 0.3 V
B_NOISE = {"typ": 4.1e-3, "max": 8.1e-3}  # mT rms, 1 MHz
SINAD_DB = 65.0
UPDATE_HZ = 200e3     # inner loop, two updates per PWM period
L_SENSE_Z = 2.5       # mm, assumed height of the magnet centre above the current sensors

# Positions relative to the encoder U7 (mm), from the PCB
LEGS = {"A": (-16.3, -14.8), "B": (-6.0, -14.8), "C": (0.4, -14.8), "D": (12.0, -14.8)}
BR = 1.2              # T, NdFeB
MAGNETS = [(3, 1.5), (4, 2), (6, 2.5)]   # diameter, height (mm)
MU0 = 4e-7 * np.pi

lsb = VDDA / COUNTS
a_per_count = lsb / (SENS * MT_PER_A)
print(f"Scale: {SENS*MT_PER_A*1e3:.0f} mV/A, {a_per_count*1e3:.2f} mA/count, linear to +-{B_LIN/MT_PER_A:.1f} A")
for i in (1.0, 1.5, 2.0):
    print(f"  {i} A peak: {i*MT_PER_A:.2f} mT, {i*MT_PER_A/4*100:.1f} % of FS, {i/a_per_count:.0f} counts")

adc = COUNTS / (2 * np.sqrt(2)) / 10 ** (SINAD_DB / 20)
for name, b in B_NOISE.items():
    winding = np.hypot(b / MT_PER_A, adc * a_per_count) / np.sqrt(2)
    print(f"Noise {name}: {winding*1e3:.0f} mA rms per winding sample", end="")
    for fc in (1000, 3000):
        a = 2 * np.pi * fc / UPDATE_HZ
        print(f", {winding*np.sqrt(a/(2-a))*1e3:.1f} mA rms current ripple at {fc} Hz", end="")
    print()

ph = np.linspace(0, 2 * np.pi, 361)
for d, h in MAGNETS:
    m = BR / MU0 * np.pi * (d / 2) ** 2 * h * 1e-9
    mv = np.array([np.cos(ph), np.sin(ph), 0 * ph]) * m
    print(f"Magnet {d} x {h} mm (diametric), stray field at the current sensors:")
    for ax in (0, 1):
        b = {}
        for leg, (x, y) in LEGS.items():
            r = np.array([x, y, L_SENSE_Z]) * 1e-3
            dist = np.linalg.norm(r)
            u = r / dist
            b[leg] = 1e-7 * (3 * u[ax] * (u @ mv) - mv[ax]) / dist**3 * 1e3
        w1, w2 = (np.abs(b[p] - b[q]).max() / 2 / MT_PER_A for p, q in ("AB", "CD"))
        c1, c2 = (np.abs(b[p] + b[q]).max() / 2 / MT_PER_A for p, q in ("AB", "CD"))
        peak = np.abs(b["C"]).max()
        print(f"  sensing axis {'xy'[ax]}: leg C {peak:.2f} mT ({peak*SENS/lsb:.0f} counts), "
              f"false winding current {w1:.2f} / {w2:.2f} A, false common mode {c1:.2f} / {c2:.2f} A, "
              f"range left {(B_LIN-peak)/MT_PER_A:.0f} A")

d, h = MAGNETS[0]
g = (np.arange(40) + 0.5) / 40
x, y, z = (v.ravel() for v in np.meshgrid(g * d - d / 2, g * d - d / 2, g * h, indexing="ij"))
keep = x**2 + y**2 <= (d / 2) ** 2
x, y, z = x[keep], y[keep], z[keep]
dm = BR / MU0 * np.pi * (d / 2) ** 2 * h * 1e-9 / len(x)
print(f"Magnet {d} x {h} mm, field at the encoder vs. magnet face to sensing element:")
for gap in (0.7, 1.0, 1.5, 2.0, 2.2, 2.5, 2.8, 3.0):
    r = np.stack([-x, -y, -(z + gap)]) * 1e-3
    dist = np.linalg.norm(r, axis=0)
    print(f"  {gap:.1f} mm: {abs((1e-7*dm*(3*r[0]**2/dist**5 - 1/dist**3)).sum())*1e3:.0f} mT")
