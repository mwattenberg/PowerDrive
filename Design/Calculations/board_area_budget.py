"""
PowerDrive - rough top-side component area budget vs. the strict NEMA17
envelope (D-18). Prompted by placing a first rough SVG layout at an
oversized (64x64mm) board and being told to hold to NEMA17's actual
42.3x42.3mm flange instead.

This is deliberately crude - component footprint areas (not real courtyards,
not routing channels, not creepage) vs. available board area after the
mounting-hole and shaft-clearance cutouts. It answers one question: is this
component set even in the right order of magnitude for a NEMA17 board, and
which component is the actual limiter (spoiler: the output-filter inductor,
not the FET package).

Run directly: python board_area_budget.py
"""

# ---------------------------------------------------------------------------
# NEMA17 envelope (D-18)
# ---------------------------------------------------------------------------
BOARD_SIDE = 42.3       # mm, NEMA17 max flange square
BOARD_AREA = BOARD_SIDE ** 2

BORE_DIAMETER_ASSUMED = 14.0  # mm - UNVERIFIED ASSUMPTION: rear-shaft-stub +
                              # sensor-magnet clearance for an End-of-Shaft
                              # mount (D-25), not the motor's FRONT pilot bore
                              # (~22mm) shown on the NEMA17 front-face drawing.
                              # Confirm against the actual target motor(s)
                              # before trusting this number.
import math
BORE_AREA = math.pi * (BORE_DIAMETER_ASSUMED / 2) ** 2

MOUNT_HOLE_DIA = 3.2     # mm, M3 clearance
N_MOUNT_HOLES = 4
MOUNT_HOLE_AREA = N_MOUNT_HOLES * math.pi * (MOUNT_HOLE_DIA / 2) ** 2

EDGE_MARGIN = 2.0        # mm inset from the board edge (fab/creepage margin, rough)
USABLE_SIDE = BOARD_SIDE - 2 * EDGE_MARGIN
USABLE_AREA = USABLE_SIDE ** 2 - BORE_AREA - MOUNT_HOLE_AREA

# ---------------------------------------------------------------------------
# Component footprints (top side, x4 for per-leg items)
# ---------------------------------------------------------------------------
N_LEGS = 4

INDUCTOR_OPTIONS = {
    "744771010 (1uH, 12x12mm) - safer current margin": (12.0, 12.0),
    "7443340220 (2.2uH, 8.4x7.2mm) - smaller, tighter current margin, OQ-28 open": (8.4, 7.2),
}

FET_OPTIONS = {
    "ISC016N08NM8SC (superseded, PG-WSON-8)": (5.0, 6.0),
    "IQE036N08NM6SC (LOCKED IN, D-29, PG-WHSON-8)": (3.3, 3.3),
}
N_FETS = 2 * N_LEGS   # HS + LS per leg

GATE_DRIVER_MM = (3.0, 3.0)          # 2EDL8024G3C, PG-VSON-10, rough
CURRENT_SENSOR_MM = (3.0, 3.0)       # TLI5572, PG-SOT23-6, rough
FILTER_CAP_MM = (3.2, 2.5)           # 10uF, 1210
Q7_MM = (5.0, 6.0)                   # ISC025N08NM5LF2, PG-TDSON-8FL

BULK_CAP_DIAMETER = 10.0             # OS-CON F13, radial can
N_BULK_CAPS = 2
BULK_CAP_AREA = N_BULK_CAPS * math.pi * (BULK_CAP_DIAMETER / 2) ** 2

AUX_SUPPLY_MM = (10.0, 8.0)          # rough placeholder, not yet selected


def area(dims):
    return dims[0] * dims[1]


def report():
    print("=" * 78)
    print(f"NEMA17 board: {BOARD_SIDE:.1f}mm square = {BOARD_AREA:.0f} mm^2 raw")
    print(f"Usable (edge margin {EDGE_MARGIN:.0f}mm, bore ~{BORE_DIAMETER_ASSUMED:.0f}mm dia "
          f"[UNVERIFIED], {N_MOUNT_HOLES}x M3 holes): {USABLE_AREA:.0f} mm^2")
    print("=" * 78)

    drv_area = N_LEGS * area(GATE_DRIVER_MM)
    sen_area = N_LEGS * area(CURRENT_SENSOR_MM)
    fcap_area = N_LEGS * area(FILTER_CAP_MM)
    q7_area = area(Q7_MM)
    aux_area = area(AUX_SUPPLY_MM)

    other_fixed = drv_area + sen_area + fcap_area + q7_area + BULK_CAP_AREA + aux_area

    print(f"{'Item':<45} {'Area (mm^2)':>12}")
    print(f"{'Gate drivers x' + str(N_LEGS):<45} {drv_area:>12.0f}")
    print(f"{'Current sensors x' + str(N_LEGS):<45} {sen_area:>12.0f}")
    print(f"{'Filter caps x' + str(N_LEGS):<45} {fcap_area:>12.0f}")
    print(f"{'Q7 disconnect FET':<45} {q7_area:>12.0f}")
    print(f"{'DC-link bulk caps x' + str(N_BULK_CAPS) + ' (10mm dia)':<45} {BULK_CAP_AREA:>12.0f}")
    print(f"{'Aux supply block (placeholder)':<45} {aux_area:>12.0f}")

    print()
    for ind_label, ind_dims in INDUCTOR_OPTIONS.items():
        ind_area = N_LEGS * area(ind_dims)
        fixed_total = other_fixed + ind_area
        print(f"--- Inductor: {ind_label} ({ind_area:.0f} mm^2 across {N_LEGS}) ---")
        for fet_label, fet_dims in FET_OPTIONS.items():
            fet_area = N_FETS * area(fet_dims)
            total = fixed_total + fet_area
            headroom = USABLE_AREA - total
            pct = 100 * total / USABLE_AREA
            print(f"  With {fet_label}:")
            print(f"    Phase FETs x{N_FETS} ({fet_dims[0]}x{fet_dims[1]}mm each): {fet_area:.0f} mm^2")
            print(f"    TOTAL raw component area: {total:.0f} mm^2 "
                  f"({pct:.0f}% of usable {USABLE_AREA:.0f} mm^2)")
            print(f"    Headroom for routing/clearance/connectors: {headroom:.0f} mm^2 "
                  f"({'FITS, tight' if headroom > 0 else 'DOES NOT FIT'})")
        print()

    print("=" * 78)
    print("Takeaway")
    print("=" * 78)
    ind_744 = N_LEGS * area(INDUCTOR_OPTIONS["744771010 (1uH, 12x12mm) - safer current margin"])
    ind_744334 = N_LEGS * area(INDUCTOR_OPTIONS["7443340220 (2.2uH, 8.4x7.2mm) - smaller, tighter current margin, OQ-28 open"])
    fet_5x6 = N_FETS * area(FET_OPTIONS["ISC016N08NM8SC (superseded, PG-WSON-8)"])
    fet_3x3 = N_FETS * area(FET_OPTIONS["IQE036N08NM6SC (LOCKED IN, D-29, PG-WHSON-8)"])
    print(f"  Inductor swap (744771010 -> 7443340220) saves {ind_744-ind_744334:.0f} mm^2 across "
          f"{N_LEGS} legs -")
    print(f"  a BIGGER area win than the FET swap ({fet_5x6-fet_3x3:.0f} mm^2). But per")
    print("  phase_filter.py, that inductor also cuts continuous-current saturation margin from")
    print("  36% to 12% and puts the 20A peak past its characterized saturation range entirely -")
    print("  a real electrical trade-off, not a free lunch. The FET swap has no such downside.")
    print(f"  This is a raw-footprint estimate only - no courtyards, no routing channels, no")
    print(f"  creepage/clearance, no via keepouts. Real usable margin will be smaller than")
    print(f"  the headroom numbers above suggest.")


if __name__ == "__main__":
    report()
