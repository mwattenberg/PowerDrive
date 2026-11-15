"""Generate the XDP720 PG-LIQFN-23-1 footprint from datasheet Figure 49 (recommended footprint, top view).
Coordinates below are the drawing's (x right, y up, origin at package centre, pin 1 bottom-left); KiCad y = -y."""
import sys
pads = []  # (number, x, y, w, h)
def P(num, x, y, w, h): pads.append((str(num), x, y, w, h))
# exposed pad A (VIN): 2.35 x 3.4, centre offset -0.075
P(24, -0.075, 0.0, 2.35, 3.4)
# top row K: 0.27 x 0.75, pins 16..11 left -> right
for i, n in enumerate((16, 15, 14, 13, 12, 11)):
    P(n, -1.575 + 0.5 * i, 2.875, 0.27, 0.75)
# top-left corner block E: pin 17 (DNC)
P(17, -2.33, 2.7325, 0.84, 1.035)   # 0.02 narrower than drawn, for 0.2 mm to pad 16
# left column L: 0.7 x 0.27, pins 18..21 top -> bottom
for i, n in enumerate((18, 19, 20, 21)):
    P(n, -2.4, 1.85 - 0.5 * i, 0.7, 0.27)
# bottom-left block B: pin 22 (VIN)
P(22, -2.3325, -2.12, 0.835, 2.26)
# G: pin 23 (VIN sense)
P(23, -1.55, -2.55, 0.27, 1.4)
# bottom row J: 0.27 x 0.8, pins 1..5 left -> right
for i, n in enumerate((1, 2, 3, 4, 5)):
    P(n, -0.5 + 0.5 * i, -2.85, 0.27, 0.8)
# bottom-right corner F (L-shaped 0.885 x 0.76: 0.32 bar along the top, 0.27 leg on the left), two rectangles: pin 6
P(6, 2.3075, -2.65, 0.885, 0.32)       # top bar
P(6, 2.0, -2.87, 0.27, 0.76)           # left leg
# right column: C pin 7 (VOUT), H pins 8, 9, D pin 10 (VIN)
P(7, 2.325, -0.925, 0.85, 1.57)
P(8, 2.325, 0.225, 0.85, 0.27)
P(9, 2.325, 1.275, 0.85, 0.27)
P(10, 2.295, 2.445, 0.91, 1.61)
paste = [  # simplified stencil apertures for the large pads (number '', paste only)
    (-0.65, 0.83, 1.0, 1.5), (0.5, 0.83, 1.0, 1.5), (-0.65, -0.83, 1.0, 1.5), (0.5, -0.83, 1.0, 1.5),   # exposed pad, 2x2
    (-2.3325, -2.12, 0.5, 1.9), (2.325, -0.925, 0.5, 1.25), (2.295, 2.445, 0.55, 1.3), (-2.32, 2.7325, 0.5, 0.7),
]
big = {'24', '22', '7', '10', '17'}
L = []
L.append('(footprint "XDP720_PG-LIQFN-23-1"')
L.append('  (version 20240108)')
L.append('  (generator "konnect")')
L.append('  (layer "F.Cu")')
L.append('  (descr "Infineon XDP720, PG-LIQFN-23-1, 5.0x6.0x1.3 mm. Copper pads per datasheet Figure 49 (recommended footprint): exposed pad 2.35x3.4 (pad 24, VIN), VIN blocks pins 10 and 22, VOUT block pin 7. Pin 1 is the first pad of the 5-pad row, next to the long VIN-sense pad 23. Solder-mask openings and stencil apertures are simplified (full pad openings, reduced paste on the large pads) rather than the datasheet finger pattern.")')
L.append('  (attr smd)')
for num, x, y, w, h in pads:
    layers = '"F.Cu" "F.Mask"' if num in big else '"F.Cu" "F.Paste" "F.Mask"'
    L.append('  (pad "%s" smd rect (at %s %s) (size %s %s) (layers %s))' % (num, round(x, 4), round(-y, 4), w, h, layers))
for x, y, w, h in paste:
    L.append('  (pad "" smd rect (at %s %s) (size %s %s) (layers "F.Paste"))' % (round(x, 4), round(-y, 4), w, h))
L.append('  (fp_rect (start -3.0 -3.5) (end 3.0 3.5) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
L.append('  (fp_poly (pts (xy -2.5 -3.0) (xy 2.5 -3.0) (xy 2.5 3.0) (xy -1.9 3.0) (xy -2.5 2.4)) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
for (x1, y1, x2, y2) in ((-2.61, -3.11, -1.9, -3.11), (2.61, -3.11, 1.5, -3.11), (2.61, 3.11, 2.9, 3.11), (-2.61, 3.11, -2.9, 3.11)):
    pass
L.append('  (fp_circle (center -3.25 3.3) (end -3.1 3.3) (stroke (width 0.1) (type solid)) (fill solid) (layer "F.SilkS"))')
L.append('  (fp_text reference "REF**" (at 0 -4.4 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))')
L.append('  (fp_text value "XDP720_PG-LIQFN-23-1" (at 0 4.6 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))')
L.append('  (model "${KIPRJMOD}/Library/PowerDrive.3dshapes/PG-LIQFN-23-1.step"')
L.append('    (offset (xyz 0 0 0))')
L.append('    (scale (xyz 1 1 1))')
L.append('    (rotate (xyz 0 0 %s))' % (sys.argv[2] if len(sys.argv) > 2 else '-90'))
L.append('  )')
L.append(')')
open(sys.argv[1], 'w', encoding='utf-8', newline='\n').write('\n'.join(L) + '\n')
print('pads', len(pads), 'paste', len(paste))
