"""PowerDrive board routing generator.

Run with KiCad's Python while the PCB editor is CLOSED:
    python route_board.py <board.kicad_pcb> [--no-signals]

It strips every track, via and zone from the board and regenerates them:
  * In1.Cu  solid GND plane
  * In2.Cu  bus (Vdrive) plane under the FET row, +3.3V plane under the logic, +48V plane under the input stage
  * F/B     per-leg switch-node / bus / ground islands with via groups, phase-output polygons,
            bus corridor from the bulk capacitors, +48V input polygon
  * plane fan-out vias for GND / +3.3V / +48V pads
  * all remaining nets with a simple two-layer grid (A*) router
  * GND pours on F and B
Footprint placement is left as it is (except R1, moved clear of the eFuse output pins).
"""
import sys, math, heapq, time
import numpy as np
import pcbnew

MM = pcbnew.FromMM
TOMM = pcbnew.ToMM
F, B = pcbnew.F_Cu, pcbnew.B_Cu
IN1, IN2 = pcbnew.In1_Cu, pcbnew.In2_Cu
LNAME = {F: 'F', B: 'B'}

board = pcbnew.LoadBoard(sys.argv[1])
DO_SIGNALS = '--no-signals' not in sys.argv

# ------------------------------------------------------------------ helpers
def V(x, y):
    return pcbnew.VECTOR2I(MM(x), MM(y))

def net(name):
    return NETS[name]

FP = {f.GetReference(): f for f in board.GetFootprints()}
# placement tweaks (before the pad snapshot): R1 sat on the eFuse output pins' escape; D1 clears U1/Q9/J5 peg
FP['R1'].SetPosition(V(133.2, 95.8)); FP['R1'].SetOrientationDegrees(0)
FP['D1'].SetPosition(V(140.75, 107.4))
# crystal: turn it so its two signal pads face the matching MCU pins, and open the escape channel beside the MCU
FP['Y1'].SetPosition(V(139.2, 82.6)); FP['Y1'].SetOrientationDegrees(0)
FP['C25'].SetPosition(V(136.6, 80.6)); FP['C26'].SetPosition(V(136.4, 84.2))
FP['J5'].SetOrientationDegrees(270)   # round locating peg towards D1 (clears its courtyard)
FPX = {r: (TOMM(f.GetX()), TOMM(f.GetY())) for r, f in FP.items()}

class PadInfo(object):
    __slots__ = ('ref', 'num', 'net', 'x', 'y', 'sx', 'sy', 'ang', 'onF', 'onB', 'attr', 'hole')
    def GetNetname(self): return self.net
    def GetNumber(self): return self.num
    def IsOnLayer(self, l): return self.onF if l == F else self.onB

# Snapshot every pad as plain data BEFORE any board item is created: the SWIG proxies stop
# resolving (VECTOR2I / pad lists come back untyped) once zones and vias have been added.
PADS = []
for _f in board.GetFootprints():
    for _p in _f.Pads():
        pi = PadInfo()
        pi.ref = _f.GetReference(); pi.num = _p.GetNumber(); pi.net = _p.GetNetname()
        pi.x = TOMM(_p.GetX()); pi.y = TOMM(_p.GetY())
        pi.sx = TOMM(_p.GetSizeX()); pi.sy = TOMM(_p.GetSizeY()); pi.ang = _p.GetOrientationDegrees()
        pi.onF = bool(_p.IsOnLayer(F)); pi.onB = bool(_p.IsOnLayer(B))
        a = _p.GetAttribute()
        pi.attr = 'npth' if a == pcbnew.PAD_ATTRIB_NPTH else ('pth' if a == pcbnew.PAD_ATTRIB_PTH else 'smd')
        bb = _p.GetBoundingBox(); pi.hole = TOMM(max(bb.GetWidth(), bb.GetHeight()))
        PADS.append(pi)
NETS = {}
for _pi in PADS:
    if _pi.net and _pi.net not in NETS:
        NETS[_pi.net] = board.FindNet(_pi.net)

def pad(ref, num, idx=0):
    ps = [p for p in PADS if p.ref == ref and p.num == num]
    return ps[idx]

def pxy(ref, num, idx=0):
    p = pad(ref, num, idx)
    return p.x, p.y

def clear_board():
    for t in list(board.GetTracks()):
        board.Remove(t)
    for z in list(board.Zones()):
        board.Remove(z)

SOFT_ZONES = ('48V_in', 'VBUS_corridor')
TRACKS = []  # (net, layer, x1, y1, x2, y2, w) for the router's obstacle map
VIAS = []    # (net, x, y, d)
ZONES = []   # (net, layer, pts)

def track(netname, layer, pts, w):
    n = net(netname)
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        if abs(x1 - x2) < 1e-6 and abs(y1 - y2) < 1e-6:
            continue
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(V(x1, y1)); t.SetEnd(V(x2, y2)); t.SetWidth(MM(w)); t.SetLayer(layer); t.SetNet(n)
        board.Add(t)
        TRACKS.append((netname, layer, x1, y1, x2, y2, w))

def via(netname, x, y, d=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(V(x, y)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
    try:
        v.SetWidth(F, MM(d))
    except TypeError:
        v.SetWidth(MM(d))
    v.SetDrill(MM(drill)); v.SetLayerPair(F, B); v.SetNet(net(netname))
    board.Add(v)
    VIAS.append((netname, x, y, d))

def zone(netname, layer, pts, prio=1, clearance=0.25, name='', solid=True, min_w=0.2):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer); z.SetNet(net(netname))
    lc = pcbnew.SHAPE_LINE_CHAIN()
    for x, y in pts:
        lc.Append(MM(x), MM(y))
    lc.SetClosed(True)
    z.AddPolygon(lc)
    z.SetAssignedPriority(prio)
    z.SetLocalClearance(MM(clearance))
    z.SetMinThickness(MM(min_w))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL if solid else pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(MM(0.3)); z.SetThermalReliefSpokeWidth(MM(0.4))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    if name:
        z.SetZoneName(name)
    board.Add(z)
    if layer in (F, B):
        ZONES.append((netname, layer, pts, name in SOFT_ZONES))
    return z

def rect(x1, y1, x2, y2):
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]

# ------------------------------------------------------------------ start
clear_board()

# R1 sat on top of the eFuse output pins' escape; move it left (bottom side)
pass

# ---------------- inner planes
zone('GND', IN1, rect(120, 54, 162, 120), prio=0, name='GND_plane')
zone('Vdrive', IN2, rect(120, 59.6, 162, 69.95), prio=1, clearance=0.3, name='VBUS_plane')
zone('+3.3V', IN2, [(120, 70.35), (162, 70.35), (162, 105.5), (144, 105.5), (144, 97), (120, 97)], prio=1, name='3V3_plane')
zone('+48V', IN2, [(121, 97.6), (143.6, 97.6), (143.6, 105.9), (150.5, 105.9), (150.5, 112.5), (121, 112.5)], prio=1, clearance=0.3, name='48V_plane')
PLANE_POLY = {
    '+3.3V': [(120.6, 70.9), (161.4, 70.9), (161.4, 104.9), (144.6, 104.9), (144.6, 96.4), (120.6, 96.4)],
    '+48V': [(121.6, 98.2), (143.0, 98.2), (143.0, 106.5), (149.9, 106.5), (149.9, 111.9), (121.6, 111.9)],
}

# ---------------- phase legs
LEGS = [
    dict(n='A', hs='Q1', ls='Q2', rh='R32', rl='R33', u='U8', L='L3', cf='C43', cb='C36'),
    dict(n='B', hs='Q3', ls='Q4', rh='R34', rl='R35', u='U10', L='L4', cf='C35', cb='C60'),
    dict(n='C', hs='Q5', ls='Q6', rh='R36', rl='R37', u='U12', L='L5', cf='C51', cb='C44'),
    dict(n='D', hs='Q7', ls='Q8', rh='R38', rl='R39', u='U14', L='L6', cf='C59', cb='C52'),
]
PV = dict(d=0.7, drill=0.4)  # power via
for i, lg in enumerate(LEGS):
    sw = '/phase_leg_%s/SW' % lg['n']
    xh = FPX[lg['hs']][0]; xl = FPX[lg['ls']][0]
    lx, ly = pxy(lg['L'], '1')
    # top-side islands
    zone(sw, F, rect(xh - 0.8, 65.6, xl - 0.85, 69.05), prio=3, name='SW_%s_F' % lg['n'])
    zone('GND', F, [(xl - 0.6, 65.55), (xl + 3.64, 65.55), (xl + 3.64, 67.0), (xl + 2.2, 67.0), (xl + 2.2, 69.9),
                    (xl + 0.3, 69.9), (xl + 0.3, 69.0), (xl - 0.6, 69.0)], prio=3, name='GND_%s_F' % lg['n'])
    if i == 0:
        zone('Vdrive', F, rect(120.3, 59.8, xh - 0.96, 69.05), prio=3, clearance=0.3, name='VBUS_A_F')
        for y in (60.3, 61.2, 62.1, 63.0, 63.9, 64.8):
            via('Vdrive', 120.9, y, **PV)
    else:
        zone('Vdrive', F, [(xh - 2.1, 65.55), (xh - 1.0, 65.55), (xh - 1.0, 69.05), (xh - 1.4, 69.05), (xh - 1.4, 69.9),
                           (xh - 3.65, 69.9), (xh - 3.65, 67.45), (xh - 2.1, 67.45)], prio=3, clearance=0.3, name='VBUS_%s_F' % lg['n'])
        for x, y in ((xh - 2.28, 67.65), (xh - 2.28, 68.45), (xh - 3.4, 69.45), (xh - 2.6, 69.45)):
            via('Vdrive', x, y, **PV)
    # switch node: top -> bottom (inductor pad 1)
    vx = (xh + 1.9 + xl - 1.9) / 2
    for y in (65.75, 66.5, 67.25, 68.0, 68.75):
        via(sw, vx, y, **PV)
    zone(sw, B, [(lx - 1.85, ly - 0.8), (lx + 1.85, ly - 0.8), (lx + 1.85, ly + 0.8), (vx + 0.55, ly + 0.8), (vx + 0.55, 69.2),
                 (vx - 0.55, 69.2), (vx - 0.55, ly + 0.8), (lx - 1.85, ly + 0.8)], prio=3, name='SW_%s_B' % lg['n'])
    # low-side source -> GND plane
    cbx = pxy(lg['cb'], '1')[0]
    gnd_vias = [(xl + 2.31, 65.9), (xl + 2.31, 66.7)]
    xa, xb = xl + 1.0, min(xl + 1.75, cbx - 1.5)      # row under the source pads, clear of the diode and the 1206 bus pad
    if xb >= xa:
        gnd_vias.append((xa, 69.45))
        if xb - xa >= 0.7:
            gnd_vias.append((xb, 69.45))
    for x, y in gnd_vias:
        if x < 161.3:
            via('GND', x, y, **PV)
    # gate: straight from the gate pad to its resistor
    for q, r in ((lg['hs'], lg['rh']), (lg['ls'], lg['rl'])):
        gx, gy = pxy(q, 'G'); rx, ry = pxy(r, '2')
        track('Net-(%s-PadG)' % q, F, [(gx, gy), (rx, ry)], 0.3)
    # driver thermal pad -> GND plane
    ex, ey = pxy(lg['u'], '12')
    via('GND', ex, ey, 0.6, 0.3)

# +12V gate-supply bus on top, under the FET row, one via per driver
track('+12V', F, [(124.0, 72.5), (157.6, 72.5)], 0.5)
for lg in LEGS:
    ux = FPX[lg['u']][0]
    via('+12V', ux + 1.15, 72.5, 0.6, 0.3)

# ---------------- phase outputs (bottom): inductor pad 2 + output caps -> terminal block
zone('/phase_leg_A/PHASE_OUT', B, [(123.65, 62.75), (127.9, 62.75), (127.9, 58.2), (128.6, 55.2), (131.4, 55.2), (131.4, 58.2),
                                   (129.35, 61.5), (129.35, 64.55), (123.65, 64.55)], prio=3, name='PH_A')
zone('/phase_leg_B/PHASE_OUT', B, [(133.7, 55.2), (136.3, 55.2), (136.3, 61.6), (140.05, 61.6), (140.05, 64.6), (134.4, 64.6),
                                   (134.4, 62.0), (133.7, 61.4)], prio=3, name='PH_B')
zone('/phase_leg_C/PHASE_OUT', B, [(138.7, 55.2), (141.3, 55.2), (141.3, 59.9), (146.6, 59.9), (146.6, 62.0), (150.55, 62.0),
                                   (150.55, 64.6), (144.9, 64.6), (144.9, 61.2), (138.7, 61.2)], prio=3, name='PH_C')
zone('/phase_leg_D/PHASE_OUT', B, [(143.7, 55.2), (146.3, 55.2), (146.3, 57.8), (153.2, 57.8), (153.2, 60.5), (154.3, 62.2),
                                   (154.5, 62.75), (160.0, 62.75), (160.0, 64.6), (152.35, 64.6), (152.35, 59.4), (143.7, 59.4)], prio=3, name='PH_D')
# (top side above the sensors is kept free: it is the only channel for the current-sense lines and +3.3VA)


# ---------------- DC link: eFuse output -> bulk caps -> FET row (bottom corridor)
zone('Vdrive', B, [(126.7, 69.3), (131.2, 69.3), (131.2, 92.6), (136.75, 92.6), (136.75, 97.75), (135.87, 97.75), (135.87, 94.6),
                   (131.2, 94.6), (131.2, 100.7), (126.7, 100.7), (126.7, 94.2), (128.9, 93.5), (128.9, 87.5), (126.7, 86.8)],
     prio=3, clearance=0.3, name='VBUS_corridor')
# stitch the corridor into the In2 bus plane at the FET row
for x, y in ((127.6, 70.3), (128.6, 70.3), (129.6, 70.3), (130.6, 70.3)):
    pass  # corridor already joins the leg A/B bus island through C36 and the bus vias above

# ---------------- +48V input (bottom) + vias from the eFuse input pad into the +48V plane
zone('+48V', B, [(122.2, 105.6), (127.0, 105.6), (127.0, 104.3), (142.9, 104.3), (142.9, 104.9), (150.2, 104.9), (150.2, 111.6),
                 (122.2, 111.6)], prio=3, clearance=0.3, name='48V_in')
zone('+48V', B, rect(138.5, 100.9, 142.0, 104.4), prio=4, clearance=0.3, name='48V_tab23')
zone('+48V', B, rect(138.02, 102.75, 138.6, 104.4), prio=5, clearance=0.3, name='48V_tab22')
for x, y in ((136.2, 99.6), (136.2, 100.9), (138.35, 100.75)):
    via('+48V', x, y, **PV)

# MCU thermal pad -> GND plane
for x, y in ((148.4, 84.4), (151.0, 84.4), (148.4, 87.6), (151.0, 87.6), (149.7, 86.0)):
    via('GND', x, y, 0.6, 0.3)

# ================================================================== grid router
G = 0.1
OX, OY = 119.0, 53.0
NX, NY = int(round((163.0 - OX) / G)) + 1, int(round((121.0 - OY) / G)) + 1
NETID = {}
def nid(name):
    if name not in NETID:
        NETID[name] = len(NETID) + 1
    return NETID[name]

RADII = {'t20': 0.30, 't25': 0.35, 't30': 0.36, 't40': 0.41, 't50': 0.46, 'via': 0.52}
# occupancy: 0 free, >0 reserved for that net id, -1 blocked
OCC = {k: np.zeros((2, NY, NX), dtype=np.int32) for k in RADII}
PADCU = np.zeros((2, NY, NX), dtype=bool)   # any pad copper (no auto vias here)
XS = OX + np.arange(NX) * G
YS = OY + np.arange(NY) * G
LI = {F: 0, B: 1}

def _apply(arr, mask_sub, sl, n):
    sub = arr[sl]
    free = mask_sub & (sub == 0)
    other = mask_sub & (sub != 0) & (sub != n)
    sub[free] = n
    sub[other] = -1

def stamp_rect(li, cx, cy, hx, hy, ang, n, extra=0.0, padcu=False):
    """rotated rectangle centre (cx,cy), half sizes hx,hy, angle deg; inflated per map"""
    a = math.radians(ang); ca, sa = math.cos(a), math.sin(a)
    for k, r in RADII.items():
        ex, ey = hx + r + extra, hy + r + extra
        bx = abs(ex * ca) + abs(ey * sa); by = abs(ex * sa) + abs(ey * ca)
        ix1 = max(0, int(math.ceil((cx - bx - OX) / G + 1e-4))); ix2 = min(NX - 1, int(math.floor((cx + bx - OX) / G - 1e-4)))
        iy1 = max(0, int(math.ceil((cy - by - OY) / G + 1e-4))); iy2 = min(NY - 1, int(math.floor((cy + by - OY) / G - 1e-4)))
        if ix2 < ix1 or iy2 < iy1:
            continue
        sl = (slice(iy1, iy2 + 1), slice(ix1, ix2 + 1))
        if abs(sa) < 1e-6 or abs(ca) < 1e-6:
            m = np.ones((iy2 - iy1 + 1, ix2 - ix1 + 1), dtype=bool)
        else:
            dx = XS[ix1:ix2 + 1][None, :] - cx; dy = YS[iy1:iy2 + 1][:, None] - cy
            u = dx * ca - dy * sa; v = dx * sa + dy * ca   # KiCad angle is CCW with y down
            m = (np.abs(u) < ex - 1e-4) & (np.abs(v) < ey - 1e-4)
        _apply(OCC[k][li], m, sl, n)
    if padcu:
        bx = abs(hx * ca) + abs(hy * sa) + 0.05; by = abs(hx * sa) + abs(hy * ca) + 0.05
        ix1 = max(0, int(math.floor((cx - bx - OX) / G))); ix2 = min(NX - 1, int(math.ceil((cx + bx - OX) / G)))
        iy1 = max(0, int(math.floor((cy - by - OY) / G))); iy2 = min(NY - 1, int(math.ceil((cy + by - OY) / G)))
        PADCU[li, iy1:iy2 + 1, ix1:ix2 + 1] = True

def stamp_seg(li, x1, y1, x2, y2, w, n):
    L = math.hypot(x2 - x1, y2 - y1)
    steps = max(1, int(L / 0.05))
    for s in range(steps + 1):
        t = s / steps
        stamp_rect(li, x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, w / 2, w / 2, 0, n)

def stamp_via(x, y, d, n):
    for li in (0, 1):
        stamp_rect(li, x, y, d / 2, d / 2, 0, n)
        ix = int(round((x - OX) / G)); iy = int(round((y - OY) / G)); k = int(d / 2 / G) + 1
        PADCU[li, max(0, iy - k):iy + k + 1, max(0, ix - k):ix + k + 1] = True

def stamp_poly(li, pts, n, clr=0.25, soft=False):
    xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
    for k, r in RADII.items():
        if soft and k == 'via':
            continue
        e = r + clr - 0.2
        ix1 = max(0, int((min(xs) - e - OX) / G)); ix2 = min(NX - 1, int((max(xs) + e - OX) / G) + 1)
        iy1 = max(0, int((min(ys) - e - OY) / G)); iy2 = min(NY - 1, int((max(ys) + e - OY) / G) + 1)
        gx, gy = np.meshgrid(XS[ix1:ix2 + 1], YS[iy1:iy2 + 1])
        inside = np.zeros(gx.shape, dtype=bool)
        # point in polygon (even-odd), evaluated on the polygon inflated by sampling offsets
        offs = [(0, 0)] + [(e * math.cos(t), e * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 16, endpoint=False)]
        for ox, oy in offs:
            px, py = gx - ox, gy - oy
            c = np.zeros(gx.shape, dtype=bool)
            j = len(pts) - 1
            for i2 in range(len(pts)):
                xi, yi = pts[i2]; xj, yj = pts[j]
                cond = ((yi > py) != (yj > py)) & (px < (xj - xi) * (py - yi) / (yj - yi + 1e-12) + xi)
                c ^= cond
                j = i2
            inside |= c
        _apply(OCC[k][li], inside, (slice(iy1, iy2 + 1), slice(ix1, ix2 + 1)), n)

def build_obstacles():
    # board edge (0.45 mm) incl. rounded corners, mounting holes
    gx, gy = np.meshgrid(XS, YS)
    edge = (gx < 120.0 + 0.45) | (gx > 162.0 - 0.45) | (gy < 54.0 + 0.45) | (gy > 120.0 - 0.45)
    for cx, cy in ((123, 57), (159, 57), (123, 117), (159, 117)):
        inq = ((gx < cx) if cx < 141 else (gx > cx)) & ((gy < cy) if cy < 87 else (gy > cy))
        edge |= inq & (np.hypot(gx - cx, gy - cy) > 3.0 - 0.45)
    for hx, hy in ((156.5, 59.5), (125.5, 90.5)):
        edge |= np.hypot(gx - hx, gy - hy) < 3.3
    for k in RADII:
        e2 = edge.copy()
        OCC[k][0][e2] = -1; OCC[k][1][e2] = -1
    for p in PADS:
        x, y = p.x, p.y
        n = nid(p.net) if p.net else -1
        if p.attr == 'npth':
            for li in (0, 1):
                stamp_rect(li, x, y, p.hole / 2, p.hole / 2, 0, -1, extra=0.1, padcu=True)
            continue
        layers = [l for l in (F, B) if p.IsOnLayer(l)]
        if not layers:
            continue
        for l in layers:
            stamp_rect(LI[l], x, y, p.sx / 2, p.sy / 2, p.ang, n, padcu=True)
    for (nn, layer, x1, y1, x2, y2, w) in TRACKS:
        if layer in LI:
            stamp_seg(LI[layer], x1, y1, x2, y2, w, nid(nn))
    for (nn, x, y, d) in VIAS:
        stamp_via(x, y, d, nid(nn))
    for (nn, layer, pts, soft) in ZONES:
        stamp_poly(LI[layer], pts, nid(nn), soft=soft)

def cell(x, y):
    return int(round((x - OX) / G)), int(round((y - OY) / G))

def reserve_lanes(length=0.9):
    """Fine-pitch lead pads: reserve the centre-line cells beyond both pad ends for the pad's own net,
    so earlier routes cannot run along a pad row and box the pads in."""
    cnt = 0
    for p in PADS:
        if p.attr != 'smd' or not p.net or p.net.startswith('unconnected') or not (p.onF or p.onB):
            continue
        lo, hi = min(p.sx, p.sy), max(p.sx, p.sy)
        if lo > 0.45 or hi < 1.6 * lo:
            continue
        if p.net in ('GND', '+3.3V', '+48V', 'Vdrive'):
            continue
        n = nid(p.net)
        a = math.radians(p.ang); ca, sa = math.cos(a), math.sin(a)
        # long axis in board coordinates (KiCad: CCW angle, y down)
        ax, ay = (ca, -sa) if p.sx >= p.sy else (sa, ca)
        li = 0 if p.onF else 1
        for sgn in (1, -1):
            s = hi / 2
            while s <= hi / 2 + length:
                ix, iy = cell(p.x + sgn * ax * s, p.y + sgn * ay * s)
                if 0 <= ix < NX and 0 <= iy < NY:
                    for k in RADII:
                        if k != 'via' and OCC[k][li][iy, ix] == 0:
                            OCC[k][li][iy, ix] = n; cnt += 1
                s += G / 2
    return cnt

VIA_COST = 35.0
def astar(n, wkey, sources, targets, allow_via=True, window=None, max_exp=400000, via_ok=None):
    """sources: list of (li,ix,iy); targets: set of (li,ix,iy). returns list of cells or None"""
    occ = OCC[wkey]; occv = OCC['via']
    tl = list(targets)
    tx = np.array([t[1] for t in tl]); ty = np.array([t[2] for t in tl])
    txc, tyc = float(tx.mean()), float(ty.mean())
    def h(ix, iy):
        dx = abs(ix - txc); dy = abs(iy - tyc)
        return max(dx, dy) + 0.414 * min(dx, dy)
    if window:
        wx1, wy1, wx2, wy2 = window
    else:
        wx1, wy1, wx2, wy2 = 0, 0, NX - 1, NY - 1
    best = {}
    heap = []
    for s in sources:
        best[s] = 0.0
        heapq.heappush(heap, (h(s[1], s[2]), 0.0, s, None))
    came = {}
    exp = 0
    while heap:
        f_, g_, cur, prev = heapq.heappop(heap)
        if cur in came:
            continue
        came[cur] = prev
        if cur in targets:
            path = [cur]
            while came[path[-1]] is not None:
                path.append(came[path[-1]])
            return path[::-1]
        exp += 1
        if exp > max_exp:
            return None
        li, ix, iy = cur
        o = occ[li]
        for dx, dy, c in ((1, 0, 1.0), (-1, 0, 1.0), (0, 1, 1.0), (0, -1, 1.0), (1, 1, 1.4142), (1, -1, 1.4142), (-1, 1, 1.4142), (-1, -1, 1.4142)):
            jx, jy = ix + dx, iy + dy
            if jx < wx1 or jx > wx2 or jy < wy1 or jy > wy2:
                continue
            v = o[jy, jx]
            if v != 0 and v != n:
                continue
            if dx and dy:
                a = o[iy, jx]; b_ = o[jy, ix]
                if (a != 0 and a != n) or (b_ != 0 and b_ != n):
                    continue
            nxt = (li, jx, jy)
            ng = g_ + c
            if ng < best.get(nxt, 1e18):
                best[nxt] = ng
                heapq.heappush(heap, (ng + h(jx, jy), ng, nxt, cur))
        if allow_via:
            lo = 1 - li
            v1 = occv[li][iy, ix]; v2 = occv[lo][iy, ix]; v3 = occ[lo][iy, ix]
            if (v1 == 0 or v1 == n) and (v2 == 0 or v2 == n) and (v3 == 0 or v3 == n) and not PADCU[0, iy, ix] and not PADCU[1, iy, ix] \
                    and (via_ok is None or via_ok(ix, iy)):
                nxt = (lo, ix, iy)
                ng = g_ + VIA_COST
                if ng < best.get(nxt, 1e18):
                    best[nxt] = ng
                    heapq.heappush(heap, (ng + h(ix, iy), ng, nxt, cur))
    return None

def commit(netname, path, w, via_d=0.6, via_drill=0.3, start_xy=None, end_xy=None):
    """turn a cell path into tracks/vias, update obstacle maps. returns list of cells used"""
    n = nid(netname)
    pts = []  # (layer, x, y)
    for li, ix, iy in path:
        pts.append((li, OX + ix * G, OY + iy * G))
    lay = (F, B)
    # split by layer
    runs = []; cur = [pts[0]]
    for a, b_ in zip(pts, pts[1:]):
        if a[0] != b_[0]:
            runs.append(cur); via(netname, a[1], a[2], via_d, via_drill); stamp_via(a[1], a[2], via_d, n); cur = [b_]
        else:
            cur.append(b_)
    runs.append(cur)
    for ri, run in enumerate(runs):
        xy = [(p[1], p[2]) for p in run]
        if ri == 0 and start_xy is not None:
            xy = [start_xy] + xy
        if ri == len(runs) - 1 and end_xy is not None:
            xy = xy + [end_xy]
        # merge collinear
        out = [xy[0]]
        for i in range(1, len(xy) - 1):
            ax, ay = out[-1]; bx, by = xy[i]; cx, cy = xy[i + 1]
            if abs((bx - ax) * (cy - by) - (by - ay) * (cx - bx)) > 1e-9:
                out.append(xy[i])
        if len(xy) > 1:
            out.append(xy[-1])
        if len(out) > 1:
            track(netname, lay[run[0][0]], out, w)
            for (x1, y1), (x2, y2) in zip(out, out[1:]):
                stamp_seg(run[0][0], x1, y1, x2, y2, w, n)

def pad_cells(p, wkey='t20'):
    """router entry cells for a pad: every routable grid cell inside the pad copper (per copper layer).
    Fine-pitch pads often have only an off-centre row of free cells, so the centre cell alone is not enough."""
    x, y = p.x, p.y
    n = nid(p.net)
    a = math.radians(p.ang); ca, sa = math.cos(a), math.sin(a)
    hx, hy = max(p.sx / 2 - 0.05, 0.03), max(p.sy / 2 - 0.05, 0.03)
    bx = abs(hx * ca) + abs(hy * sa); by = abs(hx * sa) + abs(hy * ca)
    out = []
    for l in (F, B):
        if not p.IsOnLayer(l):
            continue
        li = LI[l]; occ = OCC[wkey][li]
        found = []
        for ix in range(int(math.floor((x - bx - OX) / G)), int(math.ceil((x + bx - OX) / G)) + 1):
            for iy in range(int(math.floor((y - by - OY) / G)), int(math.ceil((y + by - OY) / G)) + 1):
                dx = OX + ix * G - x; dy = OY + iy * G - y
                u = dx * ca - dy * sa; v = dx * sa + dy * ca
                if abs(u) <= hx + 0.051 and abs(v) <= hy + 0.051 and occ[iy, ix] in (0, n):
                    found.append((abs(dx) + abs(dy), (li, ix, iy)))
        found.sort()
        out += [c for _, c in found[:40]]
    if not out:
        ix, iy = cell(x, y)
        out = [(LI[l], ix, iy) for l in (F, B) if p.IsOnLayer(l)]
    return out, (x, y)

def in_poly(x, y, pts):
    c = False; j = len(pts) - 1
    for i in range(len(pts)):
        xi, yi = pts[i]; xj, yj = pts[j]
        if ((yi > y) != (yj > y)) and (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi):
            c = not c
        j = i
    return c

FAILED = []

def flood(n, wkey, start, limit=4000):
    occ = OCC[wkey]; seen = set(start); q = list(start)
    while q and len(seen) < limit:
        li, ix, iy = q.pop()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            jx, jy = ix + dx, iy + dy
            if 0 <= jx < NX and 0 <= jy < NY and (li, jx, jy) not in seen and occ[li][jy, jx] in (0, n):
                seen.add((li, jx, jy)); q.append((li, jx, jy))
    return len(seen)

def flood_info(n, wkey, cs, tree):
    a = flood(n, wkey, cs); b_ = flood(n, wkey, list(tree)[:50])
    return '[%s%s]' % ('pad-boxed:%d ' % a if a < 4000 else '', 'tree-boxed:%d' % b_ if b_ < 4000 else '')

def route_net(netname, w=0.2, wkey='t20', seeds=None, skip_refs=(), via_d=0.6, via_drill=0.3):
    """connect all pads of a net (plus optional seed cells = existing copper of the net)"""
    n = nid(netname)
    pads = [p for p in PADS if p.ref not in skip_refs and p.net == netname and (p.onF or p.onB) and p.attr != 'npth']
    items = []
    seen = set()
    for p in pads:
        cs, xy = pad_cells(p, wkey)
        key = (p.ref, p.num, round(p.x, 2), round(p.y, 2))
        if key in seen:
            continue
        seen.add(key); items.append((cs, xy, p))
    if not items and not seeds:
        return
    tree = set(seeds or [])
    todo = items[:]
    if not tree:
        cs, xy, p = todo.pop(0)
        tree.update(cs)
    while todo:
        # nearest remaining pad to the tree (by cell distance to any tree cell, sampled)
        tl = list(tree)
        samp = tl if len(tl) < 400 else tl[::max(1, len(tl) // 400)]
        def d(it):
            cx, cy = it[0][0][1], it[0][0][2]
            return min(abs(cx - s[1]) + abs(cy - s[2]) for s in samp)
        todo.sort(key=d)
        cs, xy, p = todo.pop(0)
        if any(c in tree for c in cs):
            continue
        targets = set(cs)
        xs_ = [s[1] for s in samp] + [c[1] for c in cs]; ys_ = [s[2] for s in samp] + [c[2] for c in cs]
        path = None
        for margin, mexp in ((60, 150000), (150, 400000), (1000, 900000)):
            win = (max(0, min(xs_) - margin), max(0, min(ys_) - margin), min(NX - 1, max(xs_) + margin), min(NY - 1, max(ys_) + margin))
            path = astar(n, wkey, list(tree), targets, window=win, max_exp=mexp)
            if path:
                break
        if not path:
            FAILED.append((netname, FPREF(p), p.GetNumber() + flood_info(n, wkey, cs, tree)))
            continue
        commit(netname, path, w, via_d, via_drill, end_xy=xy)
        tree.update(path)
        tree.update(cs)

def FPREF(p):
    return p.ref

def fanout(netname, poly=None, w=0.3, wkey='t30', skip_refs=(), maxr=45):
    """SMD pads of a plane net: short stub + via into the plane (via must lie inside poly if given)"""
    n = nid(netname)
    occv = OCC['via']
    for p in PADS:
        if True:
            if p.ref in skip_refs or p.net != netname or p.attr != 'smd' or not (p.onF or p.onB):
                continue
            if any(nn == netname and abs(vx - p.x) <= p.sx / 2 + p.sy / 2 and abs(vy - p.y) <= p.sx / 2 + p.sy / 2 and math.hypot(vx - p.x, vy - p.y) < max(p.sx, p.sy) / 2 for (nn, vx, vy, vd) in VIAS):
                continue
            cs, xy = pad_cells(p, wkey)
            li, ix, iy = cs[0]
            def ok(jx, jy):
                if PADCU[0, jy, jx] or PADCU[1, jy, jx]:
                    return False
                a = occv[0][jy, jx]; b_ = occv[1][jy, jx]
                if not ((a == 0 or a == n) and (b_ == 0 or b_ == n)):
                    return False
                if poly is not None and not in_poly(OX + jx * G, OY + jy * G, poly):
                    return False
                return True
            # is there already a via of this net touching the pad area? (zones handle those)
            cand = []
            for r in range(4, maxr):
                for jx in range(max(1, ix - r), min(NX - 1, ix + r + 1)):
                    for jy in (iy - r, iy + r):
                        if 0 < jy < NY - 1 and ok(jx, jy):
                            cand.append((abs(jx - ix) + abs(jy - iy), jx, jy))
                for jy in range(max(1, iy - r + 1), min(NY - 1, iy + r)):
                    for jx in (ix - r, ix + r):
                        if 0 < jx < NX - 1 and ok(jx, jy):
                            cand.append((abs(jx - ix) + abs(jy - iy), jx, jy))
                if len(cand) >= 6:
                    break
            done = False
            for _, jx, jy in sorted(cand)[:12]:
                win = (max(0, min(ix, jx) - 20), max(0, min(iy, jy) - 20), min(NX - 1, max(ix, jx) + 20), min(NY - 1, max(iy, jy) + 20))
                path = astar(n, wkey, [(li, ix, iy)], {(li, jx, jy)}, allow_via=False, window=win, max_exp=20000)
                if path:
                    commit(netname, path, w, start_xy=xy)
                    vx, vy = OX + jx * G, OY + jy * G
                    via(netname, vx, vy, 0.6, 0.3); stamp_via(vx, vy, 0.6, n)
                    done = True
                    break
            if not done:
                FAILED.append((netname + ' fanout', p.ref, p.num))

def zone_cells(netname):
    out = []
    for (nn, layer, pts, soft) in ZONES:
        if nn != netname:
            continue
        li = LI[layer]
        xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
        for ix in range(int((min(xs) - OX) / G) + 2, int((max(xs) - OX) / G) - 1, 3):
            for iy in range(int((min(ys) - OY) / G) + 2, int((max(ys) - OY) / G) - 1, 3):
                x, y = OX + ix * G, OY + iy * G
                if in_poly(x, y, pts) and OCC['t25'][li][iy, ix] in (0, nid(netname)):
                    out.append((li, ix, iy))
    return out

def track_cells(netname):
    out = []
    for (nn, layer, x1, y1, x2, y2, w) in TRACKS:
        if nn == netname and layer in LI:
            L = math.hypot(x2 - x1, y2 - y1); st = max(1, int(L / G))
            for s in range(st + 1):
                ix, iy = cell(x1 + (x2 - x1) * s / st, y1 + (y2 - y1) * s / st)
                out.append((LI[layer], ix, iy))
    for (nn, x, y, d) in VIAS:
        if nn == netname:
            ix, iy = cell(x, y); out += [(0, ix, iy), (1, ix, iy)]
    return out

if DO_SIGNALS:
    t0 = time.time()
    build_obstacles()
    print('obstacle map built in %.1fs' % (time.time() - t0))
    if '--debug' in sys.argv:
        for ref, num in (('U5', '19'), ('U5', '32'), ('J5', 'A6'), ('U8', '9'), ('U5', '9')):
            p = pad(ref, num); li = 1 if p.onB and not p.onF else 0
            ix, iy = cell(p.x, p.y); n = nid(p.net)
            print(ref, num, p.net, 'at', p.x, p.y, 'size', p.sx, p.sy, 'ang', p.ang, 'layer', li, 'netid', n)
            for k in ('t20', 'via'):
                print('  map', k)
                for jy in range(iy - 8, iy + 9):
                    print('   %7.2f ' % (OY + jy * G) + ' '.join('%3d' % OCC[k][li][jy, jx] for jx in range(ix - 14, ix + 15)))
        sys.exit(0)
    if '--only' in sys.argv:
        for nn in sys.argv[sys.argv.index('--only') + 1].split(','):
            nf = len(FAILED); ntr = len(TRACKS)
            pl = [p for p in PADS if p.net == nn]
            for p in pl:
                cs, xy = pad_cells(p, 't20')
                print('   pad %s.%s (%.2f,%.2f) layers F=%s B=%s entry cells=%d first=%s occ=%s' % (p.ref, p.num, p.x, p.y, p.onF, p.onB, len(cs), cs[0], OCC['t20'][cs[0][0]][cs[0][2], cs[0][1]]))
            route_net(nn, 0.2, 't20')
            print(nn, 'failed' if len(FAILED) > nf else 'ok', FAILED[nf:], 'segments', len(TRACKS) - ntr)
        sys.exit(0)
    POWER_REFS = tuple(lg[k] for lg in LEGS for k in ('hs', 'ls'))
    print('lane cells reserved:', reserve_lanes())
    PLANE_NETS = ('GND', '+3.3V', '+48V', 'Vdrive')
    allnets = sorted(set(p.net for p in PADS if p.net and not p.net.startswith('unconnected')))
    def hpwl(nn):
        xs = [p.x for p in PADS if p.net == nn]
        ys = [p.y for p in PADS if p.net == nn]
        return (max(xs) - min(xs)) + (max(ys) - min(ys))
    done = set()
    # 1. gate-drive nets, bootstrap, switch-node sense per leg (short, critical)
    for lg in LEGS:
        u = lg['u']
        for nn in ('Net-(%s-OUTA)' % u, 'Net-(%s-OUTB)' % u):
            route_net(nn, 0.3, 't30'); done.add(nn)
    for nn in allnets:
        if nn.startswith('Net-(D') and nn.endswith('-K)') and nn[5] in '4567':
            route_net(nn, 0.25, 't25'); done.add(nn)
    for lg in LEGS:
        sw = '/phase_leg_%s/SW' % lg['n']
        route_net(sw, 0.25, 't30', seeds=zone_cells(sw) + track_cells(sw), skip_refs=POWER_REFS + (lg['L'],)); done.add(sw)
    for nn in allnets:
        if nn.startswith('Net-(Q') and nn.endswith('PadG)'):
            done.add(nn)
    # 2. crystal and regulator-critical nets
    for nn in allnets:
        if 'ECO' in nn or nn in ('Net-(C23-Pad1)', 'Net-(U2-BST)', 'Net-(U2-FB)', 'Net-(U2-VCC)', 'Net-(U1-VREG)', 'Net-(U1-VDD_VIN)'):
            route_net(nn, 0.25, 't25'); done.add(nn)
    route_net('Net-(U2-SW)', 0.5, 't50'); done.add('Net-(U2-SW)')
    done.update(('GND', '+3.3V', '+48V'))
    fanout('+3.3V', PLANE_POLY['+3.3V'])
    fanout('+48V', PLANE_POLY['+48V'], skip_refs=('U1',))
    route_net('+48V', 0.3, 't30', seeds=zone_cells('+48V') + track_cells('+48V'), skip_refs=('J2', 'J3'))
    for nn in ('/I_PHSA', '/I_PHSB', '/I_PHSC', '/I_PHSD', '+3.3VA'):
        route_net(nn, 0.2 if nn != '+3.3VA' else 0.3, 't20' if nn != '+3.3VA' else 't30'); done.add(nn)
    def plane_fanout():
        fanout('GND', None, skip_refs=POWER_REFS)
    # 4. bus sense resistor to the nearest bus copper
    route_net('Vdrive', 0.25, 't30', seeds=zone_cells('Vdrive') + track_cells('Vdrive'),
              skip_refs=POWER_REFS + ('C3', 'C4', 'U1') + tuple(lg[k] for lg in LEGS for k in ('cf', 'cb')))
    route_net('Vdrive', 0.25, 't30', seeds=zone_cells('Vdrive'), skip_refs=tuple(r for r in FP if r != 'U1')) if False else None
    done.add('Vdrive')
    # 5. everything else, shortest first; supplies wider
    rest = [nn for nn in allnets if nn not in done]
    rest.sort(key=hpwl)
    for nn in rest:
        if nn in ('+12V', '+5V', '+3.3VA', '/mcu/USB_VBUS'):
            continue
        if 'PHASE_OUT' in nn:
            continue
        route_net(nn, 0.2, 't20')
    for nn in ('+5V', '/mcu/USB_VBUS'):
        route_net(nn, 0.3, 't30')
    route_net('+12V', 0.3, 't30', seeds=track_cells('+12V'))
    plane_fanout()
    print('routing done in %.1fs; failed: %d' % (time.time() - t0, len(FAILED)))
    byn = {}
    for fl in FAILED:
        byn.setdefault(fl[0], []).append('%s.%s' % (fl[1], fl[2]))
    for k, v in byn.items():
        print('  FAILED %-34s %s' % (k, ' '.join(v)))

# ---------------- ground pours on both outer layers
zone('GND', F, rect(120, 54, 162, 120), prio=0, name='GND_F')
zone('GND', B, rect(120, 54, 162, 120), prio=0, name='GND_B')

filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())
pcbnew.SaveBoard(sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith('--') else sys.argv[1], board)
print('saved; tracks:', len(TRACKS), 'vias:', len(VIAS))
