"""The sub-styles' colour regions that are drawn by rule, not by hand (not run by the Studio: its outputs
are the grey masks patterns/<pattern>/<item>_<layer>.png, 255 = all the layer's colour). Each is traced
from a photo of a real set (close to its style, not a copy).

chevron  a swept chevron growing out of the outer roll: a long arm from the roll's top down to a point
         near the pad's inner edge below the knee, a shorter arm back down to the roll at the boot.
         'edge' the outer stripe along both arms, 'line' a stripe inside it and two arrow outlines
         nested in the body, 'chevron' the body between them and the roll, 'roll' the outer roll above
         where the stripes cross it.
panels   a pad of panels, each its own colour: 'col' a column down the outer side (the roll and a little
         of the face) ending in a point below the knee; 'stripe' a wide stripe beside it that bends into
         a diagonal band running out to the roll; 'line' piping along the stripe's inner and lower edge;
         'band' the diagonal band under the stripe, from the inner edge to the roll; 'face' the lower
         face under it; 'stripe2' a short stripe into the boot's outer block; the base is the inner
         upper panel. (Real sets fill these differently: any zone may take the base's colour.)
bolt     a dark panel down the outer side ('outer': from a point high on the roll, the roll itself to
         below the knee, then spreading across the lower face to the toe) and beside it a bolt ('bolt')
         whose edge against the base colour zigzags down the face: in to the knee, back out, in again
         above the boot, then straight down to the toe.
slash    a pad cut on one long diagonal: 'wedge' all that lies outside / below a line from the top of the
         roll down across the face to the inner edge below the knee (then down that edge to the toe);
         in it 'stripe', a long stripe from a point high on the roll down to the toe, and 'dart', a
         narrow dart between the stripe and the wedge's edge; 'outer' the roll and the side outside the
         stripe; in the inner panel above (the base) 'arrow', an arrow outline along the top corner, and
         'corner', the corner it cuts off. (Real sets fill these differently, some not at all.)
The blocker's board and the catcher have their own drawings of each.

The pads are drawn on a unit pad as photographed from the front: u from the inner edge (0) across the
face to the roll (0.73) and the roll's outer edge (1), v from the top (0) to the toe (1); beyond u 0 / 1
the inner / outer side. In texels (as paint_pads.py): the face x 43..138, the roll 138..154, the outer
side to 186, the inner side 0..43; y 12..247.

usage: paint_regions.py <this folder>"""
import os
import sys
from PIL import Image, ImageChops, ImageDraw

OUT = sys.argv[1]
S = 4
RU = 0.73                                 # the roll begins


def PAD(p):
    u, v = p
    x = 43 + u / RU * 95 if u <= RU else 138 + (u - RU) / (1 - RU) * 16 if u <= 1 else 154 + (u - 1) * 111
    return x, 12 + v * 235


# ---- chevron (pads): nested chevrons (top on the roll, point, bottom on the roll); the stripes lie between
E = [(RU, 0.0), (0.12, 0.56), (RU, 0.84)]             # the edge stripe's outside
LW = [(RU, 0.035), (0.18, 0.56), (RU, 0.775)]         # the line's outside
B = [(RU, 0.085), (0.24, 0.56), (RU, 0.725)]          # the body
# two arrow outlines nested in it: the body's own shape, the tip cut flat
ARROW = [(0.70, 0.30), (0.445, 0.548), (0.445, 0.60), (0.70, 0.688)]
ARROW2 = [(0.70, 0.405), (0.555, 0.546), (0.555, 0.588), (0.70, 0.637)]
# the stripes run on across the roll and the side (the short arm's slope)
ROLL = [(RU, -0.06), (1.3, -0.06), (1.3, 0.987), (RU, 0.725)]
ROLL_L = [(RU, 0.725), (1.3, 0.987), (1.3, 1.037), (RU, 0.775)]
ROLL_E = [(RU, 0.775), (1.3, 1.037), (1.3, 1.102), (RU, 0.84)]
CHEVRON = {       # layer: [(polygon, minus this polygon) or ('stroke', points, width in texels)]
    'roll': [(ROLL, None)],
    'chevron': [(B, None)],
    'edge': [(E, LW), (ROLL_E, None)],
    'line': [(LW, B), ('stroke', ARROW, 3.0), ('stroke', ARROW2, 2.2), (ROLL_L, None)],
}

# ---- panels (pads): painted in this order
PANELS = {
    'col': [([(1.3, -0.06), (0.525, -0.06), (0.525, 0.026), (0.68, 0.07), (0.68, 0.507), (0.97, 0.61), (1.3, 0.60)], None)],
    'band': [([(-0.4, 0.42), (0.0, 0.42), (0.355, 0.50), (0.987, 0.722), (1.3, 0.74), (1.3, 0.82), (0.987, 0.807),
               (0.0, 0.507), (-0.4, 0.507)], None)],
    'face': [([(-0.4, 0.507), (0.0, 0.507), (0.987, 0.807), (1.3, 0.82), (1.3, 1.06), (-0.4, 1.06)], None)],
    'stripe': [([(0.525, 0.026), (0.38, 0.026), (0.38, 0.493), (0.987, 0.704), (1.3, 0.72), (1.3, 0.615), (0.97, 0.61),
                 (0.68, 0.507), (0.68, 0.07)], None)],
    'stripe2': [([(0.464, 0.689), (0.464, 0.745), (0.68, 0.805), (0.68, 0.90), (0.86, 0.965), (1.3, 0.965), (1.3, 0.86),
                  (0.987, 0.847)], None)],
    'line': [([(0.38, 0.026), (0.355, 0.026), (0.355, 0.50), (0.987, 0.722), (0.987, 0.704), (0.38, 0.493)], None)],
}

# ---- the gloves: drawn on a unit board as they are photographed, the fingers up: u across (0..1), v
# from the fingers' end (0) to the cuff's (1). Both glove textures run along the arm, the cuff end at
# the left: the blocker's board face is x 40..119, y 2..62; the back of the catcher's cuff x 0..52, y 0..60.
# Measured on the goalie model: the board's texture y grows toward its outer edge (away from the body),
# which a photo from the front shows at the left (u = 0); the catcher's upper half (y 0..61) is the back
# of the hand, its lower half the palm side, the cuff x 0..44 on both.
BLOCKER = lambda p: (119 - p[1] * 79, 62 - p[0] * 60)
GLOVE = lambda p: ((1 - p[1]) * 52, p[0] * 60)


def sweep(a):
    """all that lies left of / under a strip's edge: straight down the long edge at u = a, then swept out
    across the board to the cuff's end (the strips nest: a wider one's edge runs parallel outside)"""
    cx, cy = a + 0.03, 0.52 - 0.9 * (a - 0.24)
    return [(0, 0), (a, 0), (cx, cy), (cx + (1 - cy) * 0.93, 1), (0, 1)]


G_CHEVRON = {     # a strip down one long edge, swept out at the cuff; a wedge in the cuff's corner
    'chevron': [(sweep(0.24), None)],
    'edge': [(sweep(0.36), sweep(0.29)), ([(0, 0.74), (0.40, 1), (0, 1)], None)],
    'line': [(sweep(0.29), sweep(0.24)), ('stroke', [(0.10, 0.22), (0.125, 0.60), (0.36, 0.86)], 1.6),
             ([(0, 0.67), (0.49, 1), (0.40, 1), (0, 0.74)], None)],
}
# panels, the blocker (the board as photographed): the pad's drawing in small: the column down the outer
# edge ending in a point at the cuff, the stripe beside it bending into a diagonal band to the outer
# edge, piping along it, a base band, the block's colour again in the inner corner at the cuff
G_PANELS = {
    'col': [([(0, 0), (0.47, 0), (0.30, 0.10), (0.30, 0.72), (0, 0.865)], None)],
    'band': [([(0.675, 0.705), (1, 0.55), (1, 0.79), (0.43, 1), (0.03, 1)], None)],
    'face': [([(1, 0.79), (1, 1), (0.43, 1)], None)],
    'stripe': [([(0.47, 0), (0.62, 0), (0.64, 0.69), (0, 0.99), (0, 0.865), (0.30, 0.72), (0.30, 0.10)], None)],
    'line': [([(0.62, 0), (0.65, 0), (0.675, 0.705), (0.03, 1), (0, 1), (0, 0.99), (0.64, 0.69)], None)],
}
# panels, the catcher's wrist cover (a along it from the cuff's end, b across; the bands' ends cut to a
# point toward the hand): the block's colour at the cuff's end, a stripe, a base band with piping on
# its far side, and the body (the back of the hand, the palm side) in the stripes' colour
chev = lambda a: [(0, 0), (a, 0), (a + 0.12, 0.4), (a - 0.05, 1), (0, 1)]
C_PANELS = {
    'col': [(chev(0.33), None)],
    'stripe': [(chev(0.55), chev(0.33))],
    'band': [(chev(0.74), chev(0.55))],
    'face': [([(0.80, 0), (0.92, 0.4), (0.75, 1), (2.6, 1), (2.6, 0)], None)],
    'line': [(chev(0.80), chev(0.74))],
}
WRIST = (lambda q: (q[0] * 52, q[1] * 61), lambda q: (q[0] * 52, 61 + q[1] * 67))


# ---- bolt: the pads (the bolt is painted first, the outer panel over it)
BOLT = {
    'bolt': [([(1.3, 0.09), (0.97, 0.115), (0.41, 0.37), (0.565, 0.51), (0.20, 0.66), (0.16, 1.06), (1.3, 1.06)], None)],
    'outer': [([(1.3, 0.10), (0.985, 0.12), (RU - 0.005, 0.27), (RU - 0.005, 0.60), (0.405, 0.74), (0.20, 1.06), (1.3, 1.06)], None),
              ([(RU, 0.27), (0.48, 0.36), (RU, 0.315)], None)],          # a slash off the panel into the bolt
}
# the blocker's board: the same two, the dark panel down the outer edge, the zigzag across the board
G_BOLT = {
    'bolt': [([(0, 0), (0.19, 0), (0.71, 0.47), (0.46, 0.67), (0.85, 1), (0, 1)], None)],
    'outer': [([(0, 0.05), (0.17, 0.05), (0.38, 0.30), (0.385, 0.66), (0.20, 0.80), (0.27, 1), (0, 1)], None),
              ([(0.38, 0.30), (0.60, 0.44), (0.38, 0.36)], None)],
}
# the catcher's wrist cover (a along it from the cuff's end, b across): a dark band along one edge with
# a jagged inner side, the bolt over the rest, the base colour cutting in at the far corner in a zigzag;
# drawn on the back of the cuff and on its palm side
C_BOLT = {
    'bolt': [([(0, 0), (1, 0), (1, 0.55), (0.58, 0.70), (0.74, 0.80), (0.55, 1), (0, 1)], None)],
    'outer': [([(0, 0), (1, 0), (1, 0.20), (0.45, 0.40), (0.32, 0.30), (0.16, 0.45), (0.22, 1), (0, 1)], None)],
}
CUFFS = (lambda q: (q[0] * 44, q[1] * 61), lambda q: (q[0] * 44, 61 + q[1] * 66))


# ---- slash: traced on the photo's own pad (X across the whole front, the roll from 0.79; Y down)
def PP(X, Y):
    return (X / 0.79 * RU if X <= 0.79 else RU + (X - 0.79) / 0.21 * (1 - RU)), Y


def pp(*pts):
    return [PP(*q) for q in pts]


S_EDGE = pp((0.97, 0.0), (0.79, 0.10), (0.64, 0.25), (0.53, 0.35), (0.42, 0.45), (0.30, 0.55), (0.17, 0.65),
            (0.11, 0.69), (0.10, 0.80), (0.07, 0.93), (0.05, 1.0))
SLASH = {         # painted in this order
    'corner': [([(-0.06, -0.06), PP(0.53, -0.06), PP(0.53, 0.0), (0.0, 0.195), (-0.06, 0.215)], None)],
    'arrow': [(pp((0.53, 0.0), (0.70, 0.0), (0.50, 0.10), (0.35, 0.20), (0.20, 0.30), (0.04, 0.40), (0.0, 0.43))
               + [(-0.06, 0.45), (-0.06, 0.215), (0.0, 0.195)],
               pp((0.43, 0.10), (0.10, 0.22), (0.07, 0.24), (0.07, 0.31), (0.09, 0.315)))],
    'wedge': [(S_EDGE + [(PP(0.05, 0)[0], 1.06), (1.3, 1.06), (1.3, -0.06), (PP(0.97, 0)[0], -0.06)], None)],
    'outer': [([PP(1.0, 0.15), PP(0.79, 0.43), (RU, 1.06), (1.3, 1.06), (1.3, 0.15)], None)],
    'stripe': [(pp((0.985, 0.15), (1.0, 0.17), (0.87, 0.30), (0.80, 0.40), (0.72, 0.50), (0.66, 0.60), (0.60, 0.70),
                   (0.54, 0.80), (0.49, 0.90), (0.46, 0.97), (0.45, 1.06), (0.26, 1.06), (0.28, 0.97), (0.33, 0.90),
                   (0.42, 0.80), (0.51, 0.70), (0.59, 0.60), (0.66, 0.50), (0.74, 0.40), (0.83, 0.30), (0.92, 0.20)), None)],
    'dart': [(pp((0.56, 0.465), (0.50, 0.57), (0.40, 0.68), (0.30, 0.78), (0.22, 0.88), (0.17, 0.93), (0.16, 0.92),
                 (0.20, 0.80), (0.23, 0.70), (0.27, 0.65), (0.40, 0.57), (0.54, 0.47)), None)],
}
# the blocker's board as photographed (the board X 0.03..0.75 of the photo's crop)
def bp(*pts):
    return [((X - 0.03) / 0.72, Y) for X, Y in pts]


G_SLASH = {
    'corner': [(bp((0.28, -0.05), (0.80, -0.05), (0.80, 0.285), (0.28, 0.03)), None)],
    'arrow': [(bp((0.14, 0.03), (0.28, 0.03), (0.80, 0.285), (0.80, 0.42), (0.73, 0.55), (0.62, 0.45), (0.45, 0.30), (0.25, 0.13)),
               bp((0.46, 0.18), (0.73, 0.31), (0.72, 0.39), (0.705, 0.395), (0.60, 0.30)))],
    'wedge': [(bp((0.0, 0.05), (0.03, 0.08), (0.15, 0.18), (0.30, 0.36), (0.42, 0.52), (0.52, 0.65), (0.58, 0.74), (0.57, 0.85),
                  (0.55, 1.05), (0.0, 1.05)), None)],
    'outer': [(bp((0.0, 0.15), (0.05, 0.20), (0.10, 0.40), (0.17, 0.60), (0.20, 0.80), (0.21, 1.05), (0.0, 1.05)), None)],
    'stripe': [(bp((0.05, 0.19), (0.065, 0.20), (0.14, 0.40), (0.21, 0.60), (0.27, 0.80), (0.32, 1.05), (0.21, 1.05), (0.20, 0.80),
                   (0.17, 0.60), (0.10, 0.40)), None)],
    'dart': [(bp((0.295, 0.495), (0.40, 0.65), (0.47, 0.76), (0.44, 0.88), (0.42, 0.975), (0.41, 0.97), (0.37, 0.80), (0.33, 0.65)), None)],
}
# the catcher's wrist cover (a along it from the cuff's end, b across): all of it the wedge's colour, the
# stripe and the dart as bands across it near the hand; 'body' is the back of the hand (the photos' sets
# colour it or leave it white)
C_SLASH = {
    'wedge': [([(0, 0), (0.94, 0), (0.99, 1), (0, 1)], None)],
    'stripe': [([(0.50, 0), (0.63, 0), (0.70, 1), (0.55, 1)], None)],
    'dart': [([(0.73, 0.04), (0.80, 0.04), (0.92, 0.96), (0.83, 0.58)], None)],
}
C_BODY = [([(48, 0), (128, 0), (128, 61), (48, 61)], None)]


def draw(size, parts, tf, clip):
    """a layer's mask: its parts through the point map tf, inside clip (x0, y0, x1, y1); drawn at 4x"""
    def poly(p):
        m = Image.new('L', (size * S, size * S), 0)
        ImageDraw.Draw(m).polygon([(x * S, y * S) for x, y in map(tf, p)], fill=255)
        return m
    out = Image.new('L', (size * S, size * S), 0)
    for part in parts:
        if part[0] == 'stroke':
            m = Image.new('L', out.size, 0)
            pts = [(x * S, y * S) for x, y in map(tf, part[1])]
            ImageDraw.Draw(m).line(pts, fill=255, width=int(round(part[2] * S)), joint='curve')
        else:
            m = poly(part[0])
            if part[1]:
                m = ImageChops.subtract(m, poly(part[1]))
        out = ImageChops.lighter(out, m)
    c = Image.new('L', out.size, 0)
    ImageDraw.Draw(c).rectangle([v * S for v in clip], fill=255)
    return ImageChops.multiply(out, c).resize((size, size), Image.BOX)


for pat, pads, gloves, cuff, maps in (('chevron', CHEVRON, G_CHEVRON, None, None), ('panels', PANELS, G_PANELS, C_PANELS, WRIST),
                                     ('bolt', BOLT, G_BOLT, C_BOLT, CUFFS), ('slash', SLASH, G_SLASH, C_SLASH, CUFFS)):
    d = os.path.join(OUT, 'patterns', pat)             # shared by every style
    os.makedirs(d, exist_ok=True)
    for ly, parts in pads.items():
        draw(256, parts, PAD, (0, 0, 186, 256)).save(os.path.join(d, 'pads_%s.png' % ly))
    for ly, parts in gloves.items():
        draw(128, parts, BLOCKER, (40, 2, 119, 62)).save(os.path.join(d, 'blocker_%s.png' % ly))
    for ly, parts in (cuff or gloves).items():
        if cuff:
            w = 44 if maps is CUFFS else 128
            m = ImageChops.lighter(draw(128, parts, maps[0], (0, 0, w, 61)), draw(128, parts, maps[1], (0, 61, w, 128)))
        else:
            m = draw(128, parts, GLOVE, (0, 0, 52, 60))
        m.save(os.path.join(d, 'glove_%s.png' % ly))
    if pat == 'slash':
        draw(128, C_BODY, lambda q: q, (48, 0, 128, 61)).save(os.path.join(d, 'glove_body.png'))
print('ok')
