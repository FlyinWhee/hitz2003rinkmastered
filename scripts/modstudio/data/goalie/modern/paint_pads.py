"""The modern goalie pads' art, painted in the game's own hand over the white pad sheet (not run by the
Studio: its outputs are the styles' pads.png / pads_clean.png and the T-Style's colour regions).

The leather is the original white pad's, moved: whole pieces of its seam-free leather fill the new
panels (a strip for a strip, a knee roll for a knee roll), so every scuff and smear is the artist's own
stroke and the wear still grows toward the boot. A piece laid flat (a face panel) loses its own
pillowing (its column means); the new seams give theirs. The seams are drawn to the original's measured
profile: a 2-texel core at ~105, a halo fading over 5 texels to the panel's ~222. The clean twin
(pads_clean.png, the Scuffs slider's other end) is the same pad, the leather's strokes smoothed away.

Designs:
  tstyle    a flat-faced pad with a thigh rise of stitched ribs, three flat knee rolls, a shin of stitched
            panels crossed by diagonals, a boot break, a plain outer roll
  baseline  a sleek pad: one flat face broken at the knee and the boot, stitched just inside its edges

Layout (texels, measured on goalie.pck's pad mesh): x 0..33 inner side, 36..137 front, 137..153 outer
roll, 153..186 outer side, the back beyond (not painted: the white kit's). Both pads share it, mirrored.

usage: paint_pads.py <white pads.png> <this folder> [seed]"""
import os
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

SRC, OUT = sys.argv[1], sys.argv[2]
SEED = int(sys.argv[3]) if len(sys.argv) > 3 else 11
orig = np.asarray(Image.open(SRC).convert('RGB')).astype(np.float32)
OL = orig.mean(-1)
H = W = 256
S = 4                                   # the seams are drawn at 4x
XI, FX0, FX1, ROLL1, SIDE1 = 9, 35, 137, 153, 186
SX = (7.0, 34.0, 138.0, 154.0)          # the original's own column seams
TOP, THIGH, K1, K2, KNEE, BOOT, TOE = 12, 48, 70, 92, 114, 205, 247
FI = FX0 + 8                            # the front's inner binding ends
RIBS = [(37, 56), (63, 82), (89, 108), (115, 134)]      # the original's seam-free pieces: thigh ribs,
STRIP = [(11, 31), (38, 57), (157, 184)]                # long strips (rows 122..244; the last from 56),
ROLLS = ((54, 72), (77, 95), (100, 117))                # the knee rolls (x 28..135)


def blur(a, r):
    return np.asarray(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(np.float32)


def small(im, r=0.0):
    a = im.resize((W, H), Image.BOX)
    return np.asarray(a.filter(ImageFilter.GaussianBlur(r)) if r else a).astype(np.float32) / 255


def halo(im, r):
    a = np.asarray(im.resize((W, H), Image.BOX).filter(ImageFilter.GaussianBlur(r))).astype(np.float32)
    return a / max(a.max(), 1)


def paint(design):
    rng = np.random.default_rng(SEED)
    L = OL.copy()
    own = np.zeros((H, W), np.float32)      # 1: a flattened piece (takes the halo of the seams on the original's)

    def piece(sx0, sx1, sy0, sy1, dx0, dx1, dy0, dy1, flat=True, flip=None, feather=0, level=None, over=0):
        p = OL[sy0:sy1, sx0:sx1].copy()
        if flip if flip is not None else rng.random() < 0.5:
            p = p[:, ::-1]
        if flat:
            cm = p.mean(0, keepdims=True)
            p = p - cm + (level or np.percentile(cm, 80))
            if level:                        # one face of several strips: no band darker than its neighbour
                p = p - blur(np.repeat(p.mean(1, keepdims=True), 8, 1), 10)[:, :1] + level
        x0 = int(round(dx0)) - feather
        w, h = int(round(dx1)) + over - x0, dy1 - dy0     # over: under the next piece's feather
        q = np.asarray(Image.fromarray(np.clip(p, 0, 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)).astype(np.float32)
        a = np.ones((h, w), np.float32)
        if feather:                          # melts into the piece on its left: no seam between them
            a[:, :2 * feather] = np.linspace(0, 1, 2 * feather + 2, dtype=np.float32)[1:-1][None, :]
        L[dy0:dy1, x0:x0 + w] = L[dy0:dy1, x0:x0 + w] * (1 - a) + q * a
        if flat:
            own[dy0:dy1, x0:x0 + w] = 1

    deep = Image.new('L', (W * S, H * S), 0)      # panel joints: the original's seam
    deepO = Image.new('L', (W * S, H * S), 0)     # ... those lying on the original's own seams
    fine = Image.new('L', (W * S, H * S), 0)      # stitched lines: thinner, lighter
    dd, df, do = ImageDraw.Draw(deep), ImageDraw.Draw(fine), ImageDraw.Draw(deepO)

    def wob(pts, amp=0.14, step=9):
        """a hand-drawn line: the points resampled, nudged a fraction of a texel"""
        out = []
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            n = max(int(np.hypot(x1 - x0, y1 - y0) / step), 1)
            for i in range(n):
                t = i / n
                out.append((x0 + (x1 - x0) * t + rng.normal(0, amp), y0 + (y1 - y0) * t + rng.normal(0, amp)))
        out.append(pts[-1])
        return [(x * S, y * S) for x, y in out]

    def D(*pts, w=2.0):
        dd.line(wob(list(pts)), fill=255, width=int(round(w * S)), joint='curve')

    def F(*pts, w=1.0):
        df.line(wob(list(pts), 0.10), fill=255, width=int(round(w * S)), joint='curve')

    edges = np.linspace(FI, FX1, 5)
    cols = edges[1:-1]
    tabs = []
    rolls = np.ones((H, W), np.float32)             # < 1: art that keeps the artist's own pillowing
    regions = {}

    # ---- both designs: the sheet's columns (the sides' edges, the front's two, the roll), the top band,
    # the inner binding, the roll and the sides broken at the knee and the boot, the toe
    piece(141, 152, 14, 244, FX0, FI, TOP, TOE)
    piece(157, 184, 46, 122, XI, FX0 - 2, 46, 122, flat=False, flip=True)   # the inner side beside the knee
    for x in SX:
        do.line(wob([(x, 0), (x, 256)], 0.08), fill=255, width=int(1.3 * S))
    do.line(wob([(0, TOP - 0.5), (SIDE1, TOP - 0.5)], 0.08), fill=255, width=int(1.7 * S))
    F((FI, TOP), (FI, TOE), w=1.2)
    for x0, x1 in ((XI, FX0), (FX1, ROLL1), (ROLL1, SIDE1)):
        D((x0, KNEE + (3 if x0 == FX1 else 0)), (x1, KNEE + (3 if x0 == FX1 else 0)), w=1.8)
        D((x0, BOOT - (2 if x0 == FX1 else 0)), (x1, BOOT - (2 if x0 == FX1 else 0)), w=1.8)
    D((ROLL1, THIGH), (SIDE1, THIGH), w=1.6)
    D((FX0, KNEE), (FX1, KNEE), w=2.2)
    D((FX0, BOOT), (FX1, BOOT), w=2.2)
    D((FX0, TOE), (FX1, TOE), w=1.8)

    if design == 'tstyle':
        order = rng.permutation(4)
        for i in range(4):                                                  # the thigh rise's ribs
            x0, x1 = RIBS[order[i]]
            piece(x0, x1, 15, 46, edges[i], edges[i + 1], TOP, THIGH)
        for (sy0, sy1), (dy0, dy1) in zip(ROLLS, ((THIGH, K1), (K1, K2), (K2, KNEE))):
            piece(28, 135, sy0, sy1, FI, FX1, dy0, dy1, flat=False, flip=False)   # the knee rolls
        for i, (k, off, fl) in enumerate([(0, 0, False), (2, 20, True), (1, 8, False), (2, 0, False)]):
            x0, x1 = STRIP[k]                                               # the shin's panels, the boot's
            piece(x0, x1, 122 + off, 122 + off + (BOOT - KNEE), edges[i], edges[i + 1], KNEE, BOOT, flip=fl)
            x0, x1 = STRIP[(k + 1) % 3]
            piece(x0, x1, 202, 244, edges[i], edges[i + 1], BOOT, TOE, flip=not fl)
        rolls[THIGH - 4:KNEE + 4, FI:FX1] = 0.25
        D((FI, THIGH), (FX1, THIGH))
        for x in cols:                                                      # stitched ribs, a diagonal across
            F((x, TOP + 1), (x, THIGH - 1))
        F((cols[0] + 4, THIGH - 2), (cols[2] + 6, TOP + 2))
        for y in (K1, K2):
            D((FI, y), (FX1, y))
        for x in cols:                                                      # the shin's panel lines, two diagonals
            F((x, KNEE + 2), (x, BOOT - 1))
            F((x, BOOT + 2), (x, TOE - 1))
        F((cols[2] + 2, KNEE + 2), (cols[0] - 6, BOOT - 22), w=1.1)
        F((cols[2] + 20, KNEE + 34), (cols[1] + 10, BOOT - 2), w=1.1)
        F((cols[2] + 4, BOOT + 2), (cols[1] + 4, TOE - 2))
        for x in (cols[0], cols[2]):
            tabs += [(x + 3, TOP + 9, 0), (x + 3, THIGH - 6, 1)]
            tabs += [(x, KNEE + 14, 0), (x, KNEE + 44, 0), (x, BOOT - 16, 0), (x, BOOT + 12, 0), (x, BOOT + 24, 0)]
        for y in (K1, K2):
            tabs += [(FI + 12, y, 1), (FX1 - 12, y, 1)]
        tabs += [(FI + 10, KNEE + 4, 1), (FX1 - 10, KNEE + 4, 1)]
        # the colour regions of its Classic set: the outer roll (and the side beyond it), the outer knee
        # rolls, the centre one
        regions = {'classic': {'roll': [(SX[2], 0, SIDE1, H)], 'knee': [(FI, THIGH, SX[2], K1), (FI, K2, SX[2], KNEE)],
                               'centre': [(FI, K1, SX[2], K2)]}}
    else:
        # the face: three flat panels (thigh to the knee, shin, boot), each of four strips melted together
        TIGHT = [(13, 29), (40, 55), (159, 182)]                           # the strips, clear of their seams' halos
        fe = np.linspace(FI, FX1, 7)
        for dy0, dy1, lo in ((TOP, KNEE, (122, 122, 56)), (KNEE, BOOT, (122, 122, 100)), (BOOT, TOE, (201, 201, 200))):
            h = dy1 - dy0
            for i in range(6):
                k = (i * 2 + (dy0 // 50)) % 3
                x0, x1 = TIGHT[k]
                sy = int(rng.integers(lo[k], max(244 - h, lo[k]) + 1))
                piece(x0, x1, sy, sy + h, fe[i], fe[i + 1], dy0, dy1, flip=bool(rng.integers(2)), feather=3 if i else 0, over=3 if i < 5 else 0,
                      level=219 - 5 * (dy0 == BOOT))
        for y0, y1 in ((TOP, KNEE), (KNEE, BOOT), (BOOT, TOE)):             # stitched just inside each panel's edge
            a, b, c, d = FI + 4, y0 + 4.5, FX1 - 4, y1 - 4.5
            df.rounded_rectangle([a * S, b * S, c * S, d * S], radius=3 * S, outline=255, width=int(0.9 * S))
        for x in (cols[0], cols[2]):                                        # the boot's lacing
            tabs += [(x, BOOT + 13, 0), (x, BOOT + 21, 0), (x, BOOT + 29, 0)]
        regions = {'plain': {}}

    tabI = Image.new('L', (W * S, H * S), 0)      # lace tabs: small pale loops with a dark edge
    tabE = Image.new('L', (W * S, H * S), 0)
    for x, y, horiz in tabs:
        w, h = (2.0, 0.8) if horiz else (0.8, 2.0)
        box = [(x - w) * S, (y - h) * S, (x + w) * S, (y + h) * S]
        ImageDraw.Draw(tabE).rounded_rectangle([box[0] - S * 0.6, box[1] - S * 0.6, box[2] + S * 0.6, box[3] + S * 0.6], radius=S, fill=255)
        ImageDraw.Draw(tabI).rounded_rectangle(box, radius=S * 0.8, fill=255)

    dc, fc = np.maximum(small(deep, 0.45), small(deepO, 0.45)), small(fine, 0.4)
    # a seam's darkness varies along its length, as a brush does
    var = np.asarray(Image.fromarray(rng.integers(0, 255, (H // 6 + 1, W // 6 + 1), dtype=np.uint8)).resize((W, H), Image.BICUBIC)).astype(np.float32) / 255
    dc = np.clip(dc * 1.25, 0, 1) * (0.86 + 0.20 * var)
    fc = np.clip(fc * 1.15, 0, 1) * (0.62 + 0.38 * var)
    # the pillowing: each panel sinks into its seams (the original: 146, 172, 190, 203, 212 from the core)
    hd, hw = np.clip(halo(deep, 2.4) * 1.9, 0, 1), np.clip(halo(deep, 5.0) * 2.2, 0, 1)
    hdO, hwO = np.clip(halo(deepO, 2.4) * 1.9, 0, 1), np.clip(halo(deepO, 5.0) * 2.2, 0, 1)
    hf = np.clip(halo(fine, 1.5) * 1.6, 0, 1)
    shade = 1 - rolls * (0.17 * hd ** 1.2 + 0.07 * hw) - own * (0.17 * hdO ** 1.2 + 0.07 * hwO) - 0.05 * hf
    xs = np.arange(W, dtype=np.float32)[None, :]
    u = np.clip((xs - FX1) / (ROLL1 - FX1), 0, 1)
    shade = np.where((xs > FX1) & (xs < ROLL1), shade * (0.93 + 0.09 * np.sin(np.pi * u)), shade)   # the roll's round
    hi = np.zeros((H, W), np.float32)             # a soft highlight under each joint: the leather catching light
    for y in ((TOP, THIGH, K1, K2, KNEE, BOOT) if design == 'tstyle' else (TOP, KNEE, BOOT)):
        hi[y + 3:y + 6, FI + 3:FX1 - 3] = 1
    hi = blur(hi * 255, 1.6) / 255
    te, ti = small(tabE, 0.35), small(tabI, 0.3)

    def finish(leather):
        lum = (leather + 4) * shade + 7 * hi
        lum = lum * (1 - dc) + 104.0 * dc
        lum = lum * (1 - 0.50 * fc) + 128 * 0.50 * fc
        lum = lum * (1 - 0.6 * te) + 120 * 0.6 * te
        lum = lum * (1 - ti) + 236 * ti
        return blur(lum, 0.38)[:, :SIDE1]         # the original's softness

    # the clean twin's leather: the strokes smoothed away, the artist's own pillowing (broad) kept
    cl = np.asarray(Image.fromarray(np.clip(L, 0, 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(7))).astype(np.float32)
    cl = np.minimum(blur(cl, 3.0), 226) * 0.985
    d = os.path.join(OUT, design)
    os.makedirs(d, exist_ok=True)
    pics = {}
    for nm, lea in (('pads', L), ('pads_clean', cl)):
        g = np.clip(finish(lea), 0, 255).astype(np.uint8)
        pics[nm] = Image.fromarray(np.stack([g, g, g], -1))
        pics[nm].save(os.path.join(d, nm + '.png'))
    for pat, lays in regions.items():                 # the sub-styles' regions that follow this build's panels
        if not lays:
            continue
        os.makedirs(os.path.join(OUT, 'patterns', pat), exist_ok=True)
        for ly, rects in lays.items():
            m = Image.new('L', (W * S, H * S), 0)
            for x0, y0, x1, y1 in rects:
                ImageDraw.Draw(m).rectangle([x0 * S, y0 * S, x1 * S, y1 * S], fill=255)
            m.resize((W, H), Image.BOX).save(os.path.join(OUT, 'patterns', pat, 'pads_%s.png' % ly))
    return pics


if __name__ == '__main__':
    o = Image.fromarray(orig.astype(np.uint8)).crop((0, 0, SIDE1, H))
    sheet = [o]
    for design in ('tstyle', 'baseline'):
        p = paint(design)
        sheet += [p['pads'], p['pads_clean']]
    both = Image.new('RGB', ((SIDE1 + 6) * len(sheet), H), (40, 40, 40))
    for i, im in enumerate(sheet):
        both.paste(im, (i * (SIDE1 + 6), 0))
    if len(sys.argv) > 4:
        both.resize((both.width * 2, H * 2), Image.NEAREST).save(sys.argv[4])
    print('ok')
