"""The helmet's own designs (not run by the Studio: its outputs are the grey masks
masks/<design>/mask_<layer>.png, 255 = all the layer's colour; the layers are the helmet's 'primary',
'secondary' and 'extra', over its shell 'base'). A design is chosen apart from the pads' style.

The helmet's texture (256x128), measured on the model: x 0..180 is the shell unwrapped round the face
opening, the crown at the top of the picture, the chin at the bottom, the ears at the sides; the opening
is the half disc x 52..130, y 60..100 (its flat side the brow); x 182..256 is the back plate, upright.
Nothing is mirrored: every texel is its own place. The cage takes one texel of the back plate's picture
(218, 70): a design leaves the back plate alone. The forehead between the vents (x 76..106, y 20..48) is
kept clear for the team's logo (jerseys.MASK_LOGO).

rays     stripes fanning out from the face opening to the shell's edge, four a side ('primary'), each
         with a thin trim along both edges ('secondary'); none up the middle, where the logo sits.
sweep    two bands a side swept back from the opening: one from its upper corner up toward the crown's
         back, one under it along the jaw ('primary'), each edged with a stripe ('secondary'); the
         forehead and the chin stay the shell's colour.
crown    the crown and the chin in 'primary', their edge toward the opening jagged (a row of spikes),
         a thin line along it ('secondary').
arcs     a wide band over the crown from the brow to the back with a thinner line each side, an arc a
         side from behind the ear to the chin close under the opening, the jaw and chin under a gap
         ('primary'); a thin stripe along their edges ('secondary'); one more line a side over the crown
         ('extra': unpainted until given a colour).
bolts    all the shell in 'primary' but a band round the opening, whose edge is a few large lightning
         teeth; the edge outlined and a thin line inside it ('secondary').
The side panels (the ears: about x 7..41 and 141..175, y 50..80) are where a logo goes on a helmet
whose forehead is painted (jerseys.MASK_LOGO 'sides').

usage: paint_masks.py <this folder>"""
import os
import sys
import numpy as np
from PIL import Image

OUT = sys.argv[1]
W, H, S = 256, 128, 4
yy, xx = np.mgrid[0:H * S, 0:W * S].astype(np.float32)
x, y = (xx + 0.5) / S, (yy + 0.5) / S
CX, CY = 91.0, 66.0                                      # the rays' centre, inside the opening
ang = np.degrees(np.arctan2(x - CX, -(y - CY)))          # 0 up (the crown), +-90 the ears, 180 the chin
# the opening and its dark rim: the rays start outside them
rim = ((x - 91) / 44.0) ** 2 + ((y - 59) / 46.0) ** 2 <= 1
shell = (x < 180.5) & ~(rim & (y > 54))


def surface():
    """where each texel is on the helmet's model (up, forward, lateral: metres), from the game's own model
    (Equipg.pck, read with the Studio's modules): the texture is not an even unwrap (a line straight on the
    picture bends on the helmet), so a design whose lines must run straight is drawn on these, not on x, y.
    Texels no triangle covers take their nearest neighbour's"""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
    import jerseys, logos, logo3d
    d = open(os.path.join(logos.XBOX, 'Player', 'Equipment', 'Equipg.pck'), 'rb').read()
    h = logo3d.parse(d[jerseys.EQUIPG['mask']:])
    V = h['V']
    T = np.concatenate([np.array(logo3d.strip_tris(list(m['idx'])), np.int64).reshape(-1, 3) for m in h['mats'] if 'mask' in m['tex'].lower()])
    P = np.full((H * S, W * S, 3), np.nan, np.float32)
    for t in T:
        uv, p = V[t, 6:8] * [W * S, H * S], V[t, :3]
        A = np.array([[uv[1, 0] - uv[0, 0], uv[2, 0] - uv[0, 0]], [uv[1, 1] - uv[0, 1], uv[2, 1] - uv[0, 1]]])
        if abs(np.linalg.det(A)) < 1e-9:
            continue
        x0, y0 = np.maximum(np.floor(uv.min(0)).astype(int) - 1, 0)
        x1, y1 = np.minimum(np.ceil(uv.max(0)).astype(int) + 1, [W * S - 1, H * S - 1])
        gy, gx = np.mgrid[y0:y1 + 1, x0:x1 + 1]
        b = np.linalg.solve(A, np.stack([gx.ravel() + 0.5 - uv[0, 0], gy.ravel() + 0.5 - uv[0, 1]]))
        ins = (b[0] >= -0.02) & (b[1] >= -0.02) & (b[0] + b[1] <= 1.02)
        P[gy.ravel()[ins], gx.ravel()[ins]] = p[0] + np.outer(b[0][ins], p[1] - p[0]) + np.outer(b[1][ins], p[2] - p[0])
    for _ in range(400):                                 # grow into the gaps
        hole = np.isnan(P[..., 0])
        if not hole.any():
            break
        ok = (~hole).astype(np.float32)
        Z = np.where(hole[..., None], 0, P)
        num, den = np.zeros_like(Z), np.zeros_like(ok)
        for dy_, dx_ in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            num += np.roll(Z, (dy_, dx_), (0, 1)); den += np.roll(ok, (dy_, dx_), (0, 1))
        fill = hole & (den > 0)
        P[fill] = num[fill] / den[fill][:, None]
    return P[..., 0], P[..., 1], np.abs(P[..., 2])


# up (-0.046 the chin's tip .. 0.227 the crown), forward (-0.118 the back .. 0.193 the chin), out from the middle
# (0 .. 0.115); the opening: its brow at up 0.186, forward 0.105, its foot at up 0.037, forward 0.175
pu, pf, pz = surface()


def save(design, layer, m):
    d = os.path.join(OUT, 'masks', design)
    os.makedirs(d, exist_ok=True)
    Image.fromarray((m * 255).astype(np.uint8)).resize((W, H), Image.BOX).save(os.path.join(d, 'mask_%s.png' % layer))


RAYS, HALF, TRIM = (38, 76, 114, 150), 8.5, 3.5          # each ray's direction a side, its half width, its trim (degrees)
ang3 = np.degrees(np.arctan2(pz, pu - 0.11))            # seen from the front, round the opening's middle: 0 up, 180 the chin
near = np.min([np.abs(ang3 - a) for a in RAYS], axis=0)
save('rays', 'primary', (shell & (near < HALF)).astype(np.float32))
save('rays', 'secondary', (shell & (near >= HALF) & (near < HALF + TRIM)).astype(np.float32))
# ---- sweep: t grows down the picture and falls away to the sides, so a band of t climbs as it leaves the opening
dx, dy = np.abs(x - CX), y - CY
t = dy + 0.55 * dx
up = (t >= 3) & (t < 17)
jaw = (t >= 52) & (dx > 22)
save('sweep', 'primary', (shell & (up | jaw)).astype(np.float32))
save('sweep', 'secondary', (shell & (((t >= -2) & (t < 3)) | ((t >= 17) & (t < 22)) | ((t >= 46) & (t < 52) & (dx > 22)))).astype(np.float32))

# ---- crown: spikes 20 texels apart, steep on one side, mirrored about the middle
u = (dx / 20.0) % 1.0
spike = np.where(u < 0.7, u / 0.7, (1 - u) / 0.3)
top, bot = 28 + 13 * spike, 110 - 9 * spike
save('crown', 'primary', (shell & ((y < top) | (y > bot))).astype(np.float32))
save('crown', 'secondary', (shell & (((y >= top) & (y < top + 2.5)) | ((y <= bot) & (y > bot - 2.5)))).astype(np.float32))
# ---- g: texels out from the opening's rim (the brow flat, the rest the rim's ellipse); room: how far the shell
# goes that way (54 over the crown, 47 at the ears, 23 under the chin); gn = g / room: 0 the rim, 1 the edge
adx = np.abs(x - 91)
g = np.where(y >= 54, (np.sqrt((adx / 44.0) ** 2 + ((y - 59) / 46.0) ** 2) - 1) * 45,
             np.where(adx <= 44, 54 - y, np.hypot(adx - 44, 54 - y)))
a2 = np.abs(np.degrees(np.arctan2(x - 91, -(y - 62))))  # 0 the crown, 90 the ears, 180 the chin
room = np.where(a2 < 90, 47 + 7 * np.cos(np.radians(a2)), 47 + 24 * np.cos(np.radians(a2)))
gn = g / room

# ---- arcs (a real two-colour mask), drawn on the model so its lines run straight: over the crown a wide
# band from the brow to the back, wider as it goes back, and a thinner line each side of it, fanning with it
# (angles round the helmet's front-to-back axis); below, an arc a side from behind the ear down to the chin,
# close under the opening (a flat cut through the helmet, tilted down to the front), a gap of the shell under
# it, wider to the back, then all the jaw and chin ('primary'). A thin stripe along each of their edges
# ('secondary': the shell's or the primary's colour hides it); one more line a side outside the crown's three
# ('extra': five bands over the crown once it has a colour)
T = 0.004                                               # the stripes' width (metres: ~1.6 texels)
f = 1 + np.clip(0.105 - pf, 0, 0.22) / 0.22 * 0.7       # the fan: 1 at the brow, 1.7 at the back
k = np.degrees(np.arctan2(pz, pu - 0.10)) / f           # degrees off the top, round the axis at up 0.10
Ta = np.degrees(T / 0.11) / f
band, line = k < 14, (k >= 19.5) & (k < 24.5)
q1, q2, q3 = (pu - c + s_ * (pf - 0.175) for c, s_ in ((0.030, 0.30), (0.016, 0.22), (0.003, 0.12)))   # over 0: above the cut
arc, jaw = (q1 < 0) & (q2 >= 0), q3 < 0
trim = ((k >= 14) & (k < 14 + Ta)) | ((k >= 19.5 - Ta) & (k < 19.5)) | ((k >= 24.5) & (k < 24.5 + Ta)) |        ((q1 >= 0) & (q1 < T)) | ((q2 < 0) & (q2 >= -T)) | ((q3 >= 0) & (q3 < T))
save('arcs', 'primary', (shell & (band | line | arc | jaw)).astype(np.float32))
save('arcs', 'secondary', (shell & trim & ~(band | line | arc | jaw)).astype(np.float32))
save('arcs', 'extra', (shell & (k >= 30) & (k < 35)).astype(np.float32))

# ---- bolts: the shell in 'primary' but for a band round the opening, the band's outer edge a few large
# lightning teeth of the colour (each a long slope with a step in it and a short drop back, mirrored about the middle) pointing in at the
# opening: down from the crown, up from the chin; the edge outlined, a thin line inside the colour ('secondary')
BOLT = ((0, 0.22, 0.48, 0.56, 0.84, 1), (0, 0, 0.45, 0.25, 1, 0))  # a tooth: up, a step back (the bolt's kink), up to its point, back
TEETH = 3.5                                             # a side
u = (a2 / 180.0 * TEETH + 0.5) % 1.0
tooth = np.interp(u, BOLT[0], BOLT[1])
edge = (0.66 - 0.48 * tooth) * room                    # texels out from the rim
save('bolts', 'primary', (shell & (g >= edge)).astype(np.float32))
save('bolts', 'secondary', (shell & (((g >= edge - 2.4) & (g < edge)) | ((g >= edge + 3.2) & (g < edge + 4.6)))).astype(np.float32))
print('ok')
