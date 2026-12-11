"""The sub-styles' colour regions that are drawn by rule, not by hand (not run by the Studio: its outputs
are the grey masks patterns/<pattern>/<item>_<layer>.png, 255 = all the layer's colour). Each is traced
from a photo of a real set (close to its style, not a copy).

chevron  (from renders and game photos of one maker's set, 2026-12) a big arrowhead on the outer side:
         'main' a triangle on the roll's side, from the pad's top outer corner in to a point near the
         middle of the face above the knee, back out to the roll above the boot (and on over the roll
         and the outer side); 'upper' all of the pad above a diagonal from the inner edge at the point's
         height down to the roll at the boot (round the arrowhead: the top inner panel and a band under
         the arrowhead's lower arm); 'line' a thin swoosh in it beside the arrowhead, both arms, thickest
         at the point; 'lower' a triangle in the inner bottom corner, from the inner edge below the knee
         to the toe. The base is what is left: a diagonal band from the inner edge to the boot's outer
         corner. (Real sets: main + line coloured, upper the base's colour or a second colour, lower the
         main's or the base's.)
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
diagonals  (Baseline) a few diagonal bands, all running from the roll down toward the inner edge: 'tri' a
         triangle in the inner top corner, 'line' a thin line beside it from the top to the inner edge
         below the knee, 'band' a band from the roll at the knee to the toe's inner corner, 'toe' the
         face below the band; 'roll' the outer roll.
crossbands (T-Style) 'roll' the outer roll; 'band1' and 'band2', two bands straight across the face (the
         first and the third knee roll); 'diag' two triangles below them: one against
         the roll, tapering down to it, one in the boot's inner corner.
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


# ---- chevron: after the diagonals (its helpers)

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
# the whole of the board's front on the model (measured as the pad's): x 25..123, y 2..61, the laced strip at
# the cuff's end part of it; a bevel 2..5 texels wide runs round it (x 20..125, y 0..66)
BOARD = lambda p: (123 - p[1] * 98, 61.5 - p[0] * 59.5)
BOARDS = ('diagonals', 'crossbands', 'chevron')
GLOVE = lambda p: ((1 - p[1]) * 52, p[0] * 60)


def sweep(a):
    """all that lies left of / under a strip's edge: straight down the long edge at u = a, then swept out
    across the board to the cuff's end (the strips nest: a wider one's edge runs parallel outside)"""
    cx, cy = a + 0.03, 0.52 - 0.9 * (a - 0.24)
    return [(0, 0), (a, 0), (cx, cy), (cx + (1 - cy) * 0.93, 1), (0, 1)]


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


# ---- diagonals (X across the whole front as slash's, the roll from 0.79): traced from game photos. The
# edges all lie at nearly one angle; the line and the band are narrow at the top and widen downward (their
# upper edge the common angle, their lower one a little flatter)
def wide(pts):
    """the face as the goalie model maps it (measured: every texel's triangle against the pad's front
    direction): the front is x 27..150 (the painter's face starts at 43, but the 16 texels inside it are
    on the front too), rows ~26..215 flat on; x 12..27 is the inner side wall, which a goalie's stance
    turns to the front: a drawing reaches it too (SIDE: each row's colour at the face's edge carried
    across it), or a strip of the base colour shows down the pad's inner edge"""
    return [((u * 111 - 16 * RU) / 95 if u <= RU else u, v) for u, v in pts]


FACE0, SIDE0 = 27, 12


DIAG = {          # (large: on the goalie the face reads narrow, and small shapes get lost)
    'tri': [(wide(pp((0, -0.06), (0.60, -0.06), (0, 0.60))), None)],
    'line': [(wide(pp((0.68, -0.06), (0.74, -0.06), (0, 0.82), (0, 0.687))), None)],
    'band': [(wide(pp((0.79, 0.22), (0.79, 0.36), (0.23, 1.06), (0.026, 1.06))), None)],
    'toe': [(wide(pp((0.79, 0.36), (0.79, 1.06), (0.23, 1.06))), None)],
    'roll': [([(RU, -0.06), (1.3, -0.06), (1.3, 1.06), (RU, 1.06)], None)],
}
# the blocker's board and the catcher's wrist cover carry the pad's drawing the same way round (X from the
# pad's inner edge; the strip beyond 0.88 is the pad's roll), at the angle the photos
# show on the board
KD = {
    'tri': [(0, -0.05), (0.48, -0.05), (0, 0.79)],
    'line': [(0.56, -0.05), (0.62, -0.05), (0.07, 1.05), (0, 1.05), (0, 0.93)],
    'band': [(0.88, 0.01), (0.88, 0.18), (0.49, 1.05), (0.287, 1.05)],
    'toe': [(0.88, 0.18), (0.88, 1.05), (0.49, 1.05)],
    'roll': [(0.88, -0.05), (1.12, -0.05), (1.12, 1.05), (0.88, 1.05)],
}
# (the board has no strip of its own along the outer edge: the band and the panel run out over it and its bevel)
G_DIAG = {ly: [([(1 - (1.12 if X == 0.88 else X), v) for X, v in q], None)] for ly, q in KD.items() if ly != 'roll'}
C_DIAG = {ly: [(q, None)] for ly, q in KD.items()}        # the cuff's end is the pad's inner edge, the hand its roll

# ---- chevron (X across the whole front as slash's: 0 the inner edge, the roll from 0.79; Y down), measured
# on a front render of the set (the pad 158 x 445 px): the arrowhead's point at X 0.45, Y 0.357
def swoosh(pts):
    """a tapered line: (X, Y, half width) along its centre -> its outline"""
    return [(x - h, y) for x, y, h in pts] + [(x + h, y) for x, y, h in reversed(pts)]


V_MAIN = [(1.3, -0.06), (1.02, -0.06), (0.97, 0.03), (0.45, 0.357), (0.835, 0.72), (1.0, 0.80), (1.3, 0.80)]
V_UPPER = [(-0.4, -0.06), (1.3, -0.06), (1.3, 0.86), (1.0, 0.84), (0.68, 0.72), (0.0, 0.364), (-0.4, 0.364)]
V_LOWER = [(-0.4, 0.58), (0.0, 0.58), (0.03, 0.60), (0.52, 0.937), (0.60, 1.06), (-0.4, 1.06)]
# the line: beside the arrowhead (0.165 further in), from high on its upper arm round the point and half way
# down the lower arm; a little heavier than the render's (small shapes get lost on the goalie)
V_LINE1 = swoosh([(0.675, 0.105, 0.006), (0.516, 0.18, 0.016), (0.424, 0.236, 0.025), (0.34, 0.29, 0.034), (0.262, 0.344, 0.036),
                  (0.235, 0.362, 0.034)])
V_LINE2 = swoosh([(0.235, 0.352, 0.034), (0.262, 0.372, 0.036), (0.34, 0.425, 0.030), (0.41, 0.48, 0.022), (0.485, 0.533, 0.015),
                  (0.56, 0.587, 0.010), (0.61, 0.62, 0.005)])
CHEVRON = {
    'main': [(wide(pp(*V_MAIN)), None)],
    'upper': [(wide(pp(*V_UPPER)), wide(pp(*V_MAIN)))],
    'line': [(wide(pp(*V_LINE1)), None), (wide(pp(*V_LINE2)), None)],
    'lower': [(wide(pp(*V_LOWER)), None)],
}
# the blocker's board and the catcher's cuff (X from the pad's inner edge as KD; no roll): the render's
# board has the arrowhead narrower (its point a third of the way in) and the lower triangle larger (from
# the inner edge at 0.40 to 0.6 across at the cuff)
KV_MAIN = [(1.12, -0.05), (0.98, -0.05), (0.66, 0.38), (1.0, 0.79), (1.12, 0.79)]
KV_UPPER = [(-0.05, -0.05), (1.12, -0.05), (1.12, 0.90), (1.0, 0.88), (0.0, 0.36), (-0.05, 0.36)]
KV_LOWER = [(-0.05, 0.40), (0.0, 0.40), (0.60, 1.05), (-0.05, 1.05)]
KV_LINE1 = swoosh([(0.80, 0.10, 0.008), (0.66, 0.24, 0.022), (0.565, 0.345, 0.036), (0.54, 0.385, 0.034)])
KV_LINE2 = swoosh([(0.54, 0.375, 0.034), (0.565, 0.41, 0.036), (0.65, 0.50, 0.022), (0.74, 0.60, 0.008)])
KV = {
    'main': [(KV_MAIN, None)],
    'upper': [(KV_UPPER, KV_MAIN)],
    'line': [(KV_LINE1, None), (KV_LINE2, None)],
    'lower': [(KV_LOWER, None)],
}
G_CHEVRON = {ly: [([(1 - u, v) for u, v in q], m and [(1 - u, v) for u, v in m]) for q, m in parts] for ly, parts in KV.items()}
C_CHEVRON = KV

# ---- crossbands (the unit pad's own u, v): the bands are the T-Style's outer knee rolls
# (rows 48..70 and 92..114: the Classic set's 'knee', one colour each), the centre roll between them the base colour
V = lambda y: (y - 12) / 235.0
U0 = (27 - 43) / 95.0 * RU                                   # the face's inner edge on the model
CROSS = {
    'band1': [([(U0, V(48)), (RU, V(48)), (RU, V(70)), (U0, V(70))], None)],
    'mid': [([(U0, V(70)), (RU, V(70)), (RU, V(92)), (U0, V(92))], None)],       # the roll between the two: its own colour
    'band2': [([(U0, V(92)), (RU, V(92)), (RU, V(114)), (U0, V(114))], None)],
    'diag': [([(RU, V(114)), (0.20, V(114)), (RU, 0.787)], None),           # both cut at one angle
             ([(U0, 0.53), (0, 0.61), (0.675, 1.06), (U0, 1.06)], None)],
    'roll': [([(RU, -0.06), (1.3, -0.06), (1.3, 1.06), (RU, 1.06)], None)],
}
# the blocker's board: the fingers' half in the diagonals' colour, cut on a slant; a corner at the cuff in the first band's
G_CROSS = {
    'diag': [([(-0.05, -0.05), (1.05, -0.05), (1.05, 0.30), (-0.05, 0.73)], None)],
    'band1': [([(1.05, 0.53), (1.05, 1.05), (0.26, 1.05)], None)],
}
G_CROSS = {ly: [([(1 - u, 1 - v) for u, v in q], m) for q, m in parts] for ly, parts in G_CROSS.items()}   # turned half round: as the photos show it
# the catcher: a stripe on the wrist cover by the hand; 'body' all of the glove beyond the cuff
C_CROSS = {'band1': [([(0.84, 0), (0.95, 0), (0.95, 1), (0.84, 1)], None)]}
C_ALL = [([(48, 0), (128, 0), (128, 128), (48, 128)], None)]


def board(parts):
    """a blocker layer over the whole front and its bevel (the inner edge's rows carried onto the bevel)"""
    m = draw(128, parts, BOARD, (20, 2, 125, 67))
    m.paste(m.crop((0, 2, 128, 3)).resize((128, 2)), (0, 0))
    return m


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


for pat, pads, gloves, cuff, maps in (('chevron', CHEVRON, G_CHEVRON, C_CHEVRON, CUFFS), ('panels', PANELS, G_PANELS, C_PANELS, WRIST),
                                     ('bolt', BOLT, G_BOLT, C_BOLT, CUFFS), ('slash', SLASH, G_SLASH, C_SLASH, CUFFS),
                                     ('diagonals', DIAG, G_DIAG, C_DIAG, CUFFS), ('crossbands', CROSS, G_CROSS, C_CROSS, CUFFS)):
    d = os.path.join(OUT, 'patterns', pat)             # shared by every style
    os.makedirs(d, exist_ok=True)
    for ly, parts in pads.items():
        m = draw(256, parts, PAD, (0, 0, 186, 256))
        if pat in BOARDS and ly != 'roll':           # across the inner side wall
            m.paste(m.crop((FACE0 + 1, 0, FACE0 + 2, 256)).resize((FACE0 + 1 - SIDE0, 256)), (SIDE0, 0))
        m.save(os.path.join(d, 'pads_%s.png' % ly))
    for ly, parts in gloves.items():
        (board(parts) if pat in BOARDS else draw(128, parts, BLOCKER, (40, 2, 119, 62))).save(os.path.join(d, 'blocker_%s.png' % ly))
    for ly, parts in (cuff or gloves).items():
        if cuff:
            w = 44 if maps is CUFFS else 128
            m = ImageChops.lighter(draw(128, parts, maps[0], (0, 0, w, 61)), draw(128, parts, maps[1], (0, 61, w, 128)))
        else:
            m = draw(128, parts, GLOVE, (0, 0, 52, 60))
        m.save(os.path.join(d, 'glove_%s.png' % ly))
    if pat == 'slash':
        draw(128, C_BODY, lambda q: q, (48, 0, 128, 61)).save(os.path.join(d, 'glove_body.png'))
    if pat == 'crossbands':
        draw(128, C_ALL, lambda q: q, (48, 0, 128, 128)).save(os.path.join(d, 'glove_body.png'))
print('ok')
