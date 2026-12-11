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
stripes  the arcs' bands over the crown (a wide one in the middle, a thinner line each side, 'primary',
         trimmed in 'secondary', one more line a side in 'extra') carried on under the face opening straight
         down the chin: stripes over the front only, nothing on the sides.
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
    """where each texel is on the helmet's model (up, forward, lateral: metres; jerseys.mask_surface, at S
    samples a texel): the texture is not an even unwrap (a line straight on the picture bends on the helmet),
    so a design whose lines must run straight is drawn on these, not on x, y"""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
    import jerseys
    assert jerseys.MASK_S == S
    P = jerseys.mask_surface()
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
# ---- sweep, on the model: two flat cuts through the helmet seen from the side (q, q2: a point's height where
# its cut meets the front). The upper band leaves the opening's upper corner and runs straight back, a little
# down, to the shell's back edge, the forehead and the crown above it left alone; the jaw is all the shell
# under the lower cut, rising a little to the back, but the chin's middle
q = pu - 0.176 * pf
q2 = pu + 0.167 * pf
SW = 0.006                                              # the edging stripes' width (metres)
up = (q >= 0.130) & (q < 0.157) & (pz > 0.05)           # off the brow
jaw = (q2 < 0.040) & (pz > 0.042)
save('sweep', 'primary', (shell & (up | jaw)).astype(np.float32))
save('sweep', 'secondary', (shell & ((((q >= 0.130 - SW) & (q < 0.130)) | ((q >= 0.157) & (q < 0.157 + SW))) & (pz > 0.05) |
                                     ((q2 >= 0.040) & (q2 < 0.040 + SW) & (pz > 0.042)))).astype(np.float32))

# ---- crown, on the model: the crown is the shell above a cut tilted back over the top of the head, the chin
# the shell under a cut parallel to it (qc: where a point's cut meets the front); each edge a row of spikes
# pointing at the opening, spaced along the edge's own length on the helmet (not the picture's, which is
# squeezed above the ears), steep on one side, mirrored about the middle
qc = pu - 0.58 * pf
P3 = np.stack([pu, pf, np.where(x < 91, -pz, pz)], -1)


def along(level, sel):
    """each point's place along the cut qc == level (metres from the edge's middle): the nearest of the edge's
    samples, which run left to right across the picture"""
    m = shell & sel & (np.abs(qc - level) < 0.0015)
    ys, xs = np.nonzero(m)
    pts = np.array([P3[int(np.median(ys[xs == c])), c] for c in np.unique(xs)[::2]])
    s_ = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(pts, axis=0), axis=1))])
    s_ -= s_[-1] / 2
    Q = P3.reshape(-1, 3)
    out = np.empty(len(Q), np.float32)
    for i in range(0, len(Q), 30000):
        out[i:i + 30000] = s_[((Q[i:i + 30000, None, :] - pts[None]) ** 2).sum(2).argmin(1)]
    return np.abs(out.reshape(pu.shape))


def spikes(a_, period):
    u_ = (a_ / period) % 1.0
    return np.where(u_ < 0.7, u_ / 0.7, (1 - u_) / 0.3)


TOP, BOT, CT = 0.172, -0.056, 0.006
top = TOP + 0.017 - 0.034 * spikes(along(TOP, y < 60), 0.053)
bot = BOT - 0.011 + 0.022 * spikes(along(BOT, y > 70), 0.045)
save('crown', 'primary', (shell & ((qc > top) | (qc < bot))).astype(np.float32))
save('crown', 'secondary', (shell & (((qc <= top) & (qc > top - CT)) | ((qc >= bot) & (qc < bot + CT)))).astype(np.float32))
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

# ---- stripes: the arcs' three bands over the crown (and its 'extra' pair) carried on below the face opening,
# straight down the front of the chin; nothing on the sides. Over the crown they are the arcs' own (angles
# round the front-to-back axis, fanning to the back); on the chin (in front, under the opening) a band is a
# distance out from the middle: the width the crown's has at the brow (up 0.186: 0.086 over the axis)
chin = (pu < 0.10) & (pf > 0.06)
r0 = 0.086
cw = lambda deg: r0 * np.tan(np.radians(deg))           # the brow's width of an angle off the top
# on the chin a stripe keeps its painted width as the chin turns to the sides: sw is the distance round the
# surface from the middle (each height's cross-section walked out from the centre line), not straight across
sw = np.full(pu.shape, 9.0, np.float32)
ca = np.arctan2(pz, pf - 0.09)                          # round the chin's own axis: sorts a cross-section
for h0 in np.arange(-0.06, 0.104, 0.004):
    sel = chin & (pu >= h0) & (pu < h0 + 0.004)
    if sel.sum() < 4:
        continue
    aa, zz, ff = ca[sel], pz[sel], pf[sel]
    edges = np.linspace(0, aa.max() + 1e-6, 25)          # the cross-section's mean point in each angle step
    idx = np.digitize(aa, edges) - 1
    cnt = np.bincount(idx, minlength=24)[:24]
    ok = cnt > 0
    mz = (np.bincount(idx, zz, 24)[:24][ok] / cnt[ok])
    mf = (np.bincount(idx, ff, 24)[:24][ok] / cnt[ok])
    ma = (np.bincount(idx, aa, 24)[:24][ok] / cnt[ok])
    run = np.concatenate([[mz[0]], mz[0] + np.cumsum(np.hypot(np.diff(mz), np.diff(mf)))])
    v = np.interp(aa, ma, run)
    t_ = sw[sel]; t_[:] = v; sw[sel] = t_
crown = (pu >= 0.10)
cband, cline = chin & (sw < cw(14)), chin & (sw >= cw(19.5)) & (sw < cw(24.5))
ctrim = chin & (((sw >= cw(14)) & (sw < cw(14) + T)) | ((sw >= cw(19.5) - T) & (sw < cw(19.5))) |
                ((sw >= cw(24.5)) & (sw < cw(24.5) + T)))
ktrim = ((k >= 14) & (k < 14 + Ta)) | ((k >= 19.5 - Ta) & (k < 19.5)) | ((k >= 24.5) & (k < 24.5 + Ta))
sp = (crown & (band | line)) | cband | cline
save('stripes', 'primary', (shell & sp).astype(np.float32))
save('stripes', 'secondary', (shell & ((crown & ktrim) | ctrim) & ~sp).astype(np.float32))
save('stripes', 'extra', (shell & ((crown & (k >= 30) & (k < 35)) | (chin & (sw >= cw(30)) & (sw < cw(35))))).astype(np.float32))

# ---- bolts, on the model: the shell in 'primary' but for a band round the opening, the band's outer edge a
# few large lightning teeth of the colour (each a long slope with a step in it and a short drop back,
# mirrored about the middle) pointing in at the opening; the edge outlined, a thin line inside the colour
# ('secondary'). g3: metres from the opening's rim, straight through the model; room3: how far the shell
# goes each way, seen from the front (the same angle the rays use)
edge_tx = shell & ~np.roll(shell, -S, 0) | shell & ~np.roll(shell, S, 0) | shell & ~np.roll(shell, S, 1) | shell & ~np.roll(shell, -S, 1)
edge_tx &= (np.abs(x - 91) < 50) & (y > 50) & (y < 108)  # the rim, not the picture's outer edge
R = np.stack([pu[edge_tx], pf[edge_tx], pz[edge_tx]], 1)[::7]
Q = np.stack([pu.ravel(), pf.ravel(), pz.ravel()], 1)
g3 = np.concatenate([np.sqrt(((Q[i:i + 20000, None, :] - R[None]) ** 2).sum(2).min(1)) for i in range(0, len(Q), 20000)]).reshape(pu.shape)
bins = np.arange(0, 181, 6)
far = np.array([np.percentile(g3[shell & (ang3 >= lo) & (ang3 < lo + 6)], 97) if (shell & (ang3 >= lo) & (ang3 < lo + 6)).any() else np.nan for lo in bins[:-1]])
far = np.interp(np.arange(len(far)), np.flatnonzero(~np.isnan(far)), far[~np.isnan(far)])
far = np.convolve(np.pad(far, 2, 'edge'), np.ones(5) / 5, 'valid')
room3 = np.interp(ang3, bins[:-1] + 3, far)
BOLT = ((0, 0.22, 0.48, 0.56, 0.84, 1), (0, 0, 0.45, 0.25, 1, 0))  # a tooth: up, a step back (the bolt's kink), up to its point, back
TEETH = 3.5                                             # a side
u = (ang3 / 180.0 * TEETH + 0.5) % 1.0
tooth = np.interp(u, BOLT[0], BOLT[1])
edge = (0.66 - 0.48 * tooth) * room3                    # metres out from the rim
BT = 0.004
save('bolts', 'primary', (shell & (g3 >= edge)).astype(np.float32))
save('bolts', 'secondary', (shell & (((g3 >= edge - 1.7 * BT) & (g3 < edge)) | ((g3 >= edge + 2.3 * BT) & (g3 < edge + 3.3 * BT)))).astype(np.float32))
print('room3', ' '.join('%d:%.3f' % (bb, f_) for bb, f_ in zip(bins[::3], far[::3])))
print('ok')
