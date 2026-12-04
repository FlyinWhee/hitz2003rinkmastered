"""The uniform base: the plain white skater sheet (512x512) and back (256x256) every template is painted
over, as greyscale cloth shading (255 = lit white cloth). They live in data/base/ and are the source of
truth from then on: refine them by hand (any image editor) -- the Studio only reads them.

This script makes the first version from the game's own sheets, and helps with hand fixes:

  make_base.py build [--force]                 the first version (refuses to overwrite without --force)
  make_base.py export x0 y0 x1 y1 [--scale 3]  a zoomed crop to fix by hand; what is still a hole is magenta
  make_base.py apply IMAGE x0 y0 [--scale 3]   fold a fixed crop back in: only pixels that changed
  make_base.py fill x0 y0 x1 y1                 a rectangle's last holes take their neighbours' values

How the first version is made ("collage", 2026-12-03): 54 of the 76 team sheets share one shading
layer under their colours, pixel for pixel (fin_h / edm_h correlate 0.999); a few (cze, van, tor) were
redrawn with other folds, which is what made the old median base ghost. Per pixel the plainest sheet of
that family with clean white cloth there is copied (big white areas only: a logo's white inside is not
cloth); a hole left where every team has a mark (the crest) takes the best one-colour patch from any
sheet, its brightness fitted on the cloth around it; the pants and gloves (no team wears them white) come
from one sheet's one-colour piece. What is still missing is smoothed over and reported.
"""
import argparse
import os
import sys
import warnings

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import jerseys as J  # noqa: E402

BASE_DIR = os.path.join(HERE, 'data', 'base')
SHEET_PNG = os.path.join(BASE_DIR, 'uniform_base.png')
BACK_PNG = os.path.join(BASE_DIR, 'uniform_base_back.png')
HOLES_PNG = os.path.join(BASE_DIR, 'holes.png')          # what build could not fill (white = hole)
REF, REF_BACK = 'fin_h', 'fin_h'


def components(m):
    """4-connected component labels (1..; 0 = background), by union-find over row runs"""
    h, w = m.shape
    runs, rows = [], []
    for y in range(h):
        r = np.diff(np.r_[0, m[y].astype(np.int8), 0])
        s, e = np.nonzero(r == 1)[0], np.nonzero(r == -1)[0]
        rows.append(range(len(runs), len(runs) + len(s)))
        runs += [(y, a, b) for a, b in zip(s, e)]
    par = list(range(len(runs)))

    def find(i):
        while par[i] != i:
            par[i] = par[par[i]]
            i = par[i]
        return i
    for y in range(1, h):
        prev, cur = rows[y - 1], rows[y]
        i = j = 0
        while i < len(prev) and j < len(cur):
            _, a0, a1 = runs[prev[i]]
            _, b0, b1 = runs[cur[j]]
            if a0 < b1 and b0 < a1:
                ra, rb = find(prev[i]), find(cur[j])
                if ra != rb:
                    par[ra] = rb
            if a1 < b1:
                i += 1
            else:
                j += 1
    lab = np.zeros((h, w), np.int32)
    for k, (y, a, b) in enumerate(runs):
        lab[y, a:b] = find(k) + 1
    return lab


def _cloth(a, min_area):
    """(luminance, mask of clean white cloth: big white areas, away from their edges)"""
    lum = a @ J.W3
    w = ((a.max(-1) - a.min(-1)) < 0.08) & (lum > 0.40)
    lab = components(w)
    ids, cnt = np.unique(lab[lab > 0], return_counts=True)
    keep = np.isin(lab, ids[cnt >= min_area])
    return lum, keep & ~J._dil(~keep, 3)


def _corr(a, b, m):
    x, y = a[m] - a[m].mean(), b[m] - b[m].mean()
    return (x * y).sum() / np.sqrt((x * x).sum() * (y * y).sum())


def collage(srcs, ref, min_area, log=print):
    """srcs {name: RGB float}: the family collage, NaN where no family sheet has clean cloth"""
    A, M = {}, {}
    for n, a in srcs.items():
        A[n], M[n] = _cloth(a, min_area)
    fam = sorted((n for n in A if (M[ref] & M[n]).sum() > 2000 and _corr(A[ref], A[n], M[ref] & M[n]) > 0.97),
                 key=lambda n: -M[n].mean())
    log('  family: %d of %d sheets' % (len(fam), len(A)))
    L, MM = np.stack([A[n] for n in fam]), np.stack([M[n] for n in fam])
    with warnings.catch_warnings():
        warnings.simplefilter('ignore')
        cons = np.nanmedian(np.where(MM, L, np.nan), 0)
    ok = MM & (np.abs(L - cons) < 0.04)
    pick = np.where(ok.any(0), ok.argmax(0), -1)
    return np.where(pick >= 0, np.take_along_axis(L, np.maximum(pick, 0)[None], 0)[0], np.nan)


def patch_holes(out, used, srcs, log=print):
    """each hole in the used area: the one-colour patch (of any sheet) that best fits the cloth around it"""
    holes = used & np.isnan(out)
    lab = components(J._dil(holes, 2) & used)
    res = out.copy()
    lums = {n: a @ J.W3 for n, a in srcs.items()}
    chs = {n: a / (a.sum(-1, keepdims=True) + 1e-3) for n, a in srcs.items()}
    for i in np.unique(lab[lab > 0]):
        blob = (lab == i) & holes
        if not blob.any():
            continue
        reg = J._dil(blob, 6)
        ring = reg & ~J._dil(blob, 3) & ~np.isnan(out)
        if ring.sum() < 8:
            continue
        best = None
        for n in srcs:
            ch, lum = chs[n][reg], lums[n]
            if np.percentile(np.abs(ch - np.median(ch, 0)).sum(-1), 98) > 0.05 or lum[reg].min() < 0.06:
                continue
            g = np.median(out[ring] / lum[ring])
            r = np.mean(np.abs(g * lum[ring] - out[ring]))
            # never darker than the cloth around it: a dark jersey's collar V once came in that way
            if g * lum[blob].min() < out[ring].min() - 0.05:
                continue
            if best is None or r < best[0]:
                best = (r, n, g)
        if best and best[0] < 0.03:
            r, n, g = best
            put = blob | (J._dil(blob, 3) & np.isnan(res))
            res[put] = g * lums[n][put]
    left = used & np.isnan(res)
    log('  holes: %d px, %d left after patching' % (holes.sum(), left.sum()))
    return res, left


def used_masks():
    """(sheet, back) masks of the texels the skater and goalie models draw"""
    P = os.path.join(J.logos.XBOX, 'Player')
    models = [(J.skater_mesh(), None), (J.player_mesh(), None)]
    for f in ('goalie.pck', 'goaliex.pck'):
        d = open(os.path.join(P, f), 'rb').read()
        i = d.find(b'ksPX')
        while i >= 0:
            models.append((J.player_mesh(data=d[i:]), 'goalie'))
            i = d.find(b'ksPX', i + 4)
    sheet, back = Image.new('L', (512, 512), 0), Image.new('L', (256, 256), 0)
    ds, db = ImageDraw.Draw(sheet), ImageDraw.Draw(back)
    for m, kind in models:
        U = np.array(m['uvs'])
        for part, tris in m['parts'].items():
            if part == 'numbers':
                d, s = db, 256
            elif part in (('pjersey', 'cooperalls') if kind else ('pjersey', 'ppants', 'psocks', 'cooperalls', 'pgloveL', 'pgloveR')):
                d, s = ds, 512
            else:
                continue
            for t in tris:
                d.polygon([tuple(p) for p in U[list(t)] * s], fill=255)
    return np.asarray(sheet) > 0, np.asarray(back) > 0


def build(log=print):
    names = ['%s_%s' % (t, s) for t in J.SHEET_TEAMS for s in 'ha']
    sheets, backs = {}, {}
    for n in names:
        r = J.texture(n)
        if r is not None:
            sheets[n] = r[0][..., :3].astype(np.float32) / 255
        r = J.texture(n + 'BAK')
        if r is not None:
            backs[n] = r[0][..., :3].astype(np.float32) / 255
    used, used_b = used_masks()
    log('sheet:')
    out = collage(sheets, REF, 2500, log)
    for rect, src in J.ONE_COLOUR:                       # pants, lower pants, gloves: no white ones
        x0, y0, x1, y1 = rect
        out[y0:y1, x0:x1] = J._from_one(sheets[src], rect) / J.WHITE * np.nanmedian(out)
    out, left = patch_holes(out, used, sheets, log)
    log('back:')
    outb = collage(backs, REF_BACK, 1500, log)
    outb, left_b = patch_holes(outb, used_b, backs, log)
    # the white level: lit cloth at WHITE, as the old base
    k = J.WHITE / np.nanpercentile(out[used], 90)
    sheet = J._fill(out * k)
    back = J._fill(outb * k)
    os.makedirs(BASE_DIR, exist_ok=True)
    _save(sheet, SHEET_PNG)
    _save(back, BACK_PNG)
    h = np.zeros((512, 768), np.uint8)
    h[:, :512] = left * 255
    h[:256, 512:] = left_b * 255
    Image.fromarray(h).save(HOLES_PNG)
    log('wrote %s, %s (holes left: %d sheet, %d back; see %s)' % (SHEET_PNG, BACK_PNG, left.sum(), left_b.sum(), HOLES_PNG))


def _save(a, path):
    Image.fromarray((np.clip(a, 0, 1) * 255).round().astype(np.uint8)).save(path)


def _target(x0, y0):
    """(file, its array) for a crop at x0, y0: the back when x0 >= 512 (as in holes.png)"""
    if x0 >= 512:
        return BACK_PNG, 512
    return SHEET_PNG, 0


def export(x0, y0, x1, y1, scale, dest):
    path, off = _target(x0, y0)
    a = np.asarray(Image.open(path).convert('L'))
    holes = np.asarray(Image.open(HOLES_PNG))[:, off:off + a.shape[1]][:a.shape[0]] > 0 if os.path.exists(HOLES_PNG) else np.zeros_like(a, bool)
    rgb = np.stack([a] * 3, -1).copy()
    rgb[holes] = [255, 0, 255]
    im = Image.fromarray(rgb[y0:y1, x0 - off:x1 - off])
    im.resize((im.width * scale, im.height * scale), Image.NEAREST).save(dest)
    print('wrote', dest)


def apply(img, x0, y0, scale):
    """a fixed crop (export's zoom, or 1:1 with --scale 1) back into the base: its luminance, box-filtered
    down, only where it differs from the base (or the base had a hole)"""
    path, off = _target(x0, y0)
    base = np.asarray(Image.open(path).convert('L'), np.float32) / 255
    f = np.asarray(Image.open(img).convert('RGB'), np.float32) / 255
    h, w = f.shape[0] // scale, f.shape[1] // scale
    f = (f[:h * scale, :w * scale] @ J.W3).reshape(h, scale, w, scale).mean((1, 3))
    x0 -= off
    cur = base[y0:y0 + h, x0:x0 + w]
    holes = np.zeros_like(cur, bool)
    if os.path.exists(HOLES_PNG):
        hp = np.asarray(Image.open(HOLES_PNG))[:, off:off + base.shape[1]][:base.shape[0]] > 0
        holes = hp[y0:y0 + h, x0:x0 + w]
    used = used_masks()[1 if off else 0][y0:y0 + h, x0:x0 + w]       # only texels a model draws
    f = f * np.median(cur[used & ~holes] / np.maximum(f[used & ~holes], 1e-3))   # the crop at the base's level
    change = J._dil((np.abs(f - cur) > 0.04) | holes, 1) & used
    cur[change] = f[change]
    _save(base, path)
    if os.path.exists(HOLES_PNG):                         # those holes are fixed now
        hp = np.asarray(Image.open(HOLES_PNG)).copy()
        hp[y0:y0 + h, x0 + off:x0 + off + w][change] = 0
        Image.fromarray(hp).save(HOLES_PNG)
    print('applied %d px to %s' % (change.sum(), path))


def fill(x0, y0, x1, y1):
    """the holes left in a rectangle take their neighbours' values (for a few stray pixels)"""
    path, off = _target(x0, y0)
    base = np.asarray(Image.open(path).convert('L'), np.float32) / 255
    hp = np.asarray(Image.open(HOLES_PNG)).copy()
    holes = np.zeros(base.shape, bool)
    holes[y0:y1, x0 - off:x1 - off] = (hp[:base.shape[0], off:off + base.shape[1]] > 0)[y0:y1, x0 - off:x1 - off]
    n = holes.sum()
    v, ok = base.copy(), ~holes
    while holes.any():
        pv, pk = np.pad(v * ok, 1), np.pad(ok.astype(np.float32), 1)
        s = pv[:-2, 1:-1] + pv[2:, 1:-1] + pv[1:-1, :-2] + pv[1:-1, 2:]
        c = pk[:-2, 1:-1] + pk[2:, 1:-1] + pk[1:-1, :-2] + pk[1:-1, 2:]
        take = holes & (c > 0)
        if not take.any():
            break
        v[take] = s[take] / c[take]
        ok |= take
        holes &= ~take
    _save(v, path)
    hp[y0:y1, x0:x1] = 0
    Image.fromarray(hp).save(HOLES_PNG)
    print('filled %d px in %s' % (n, path))


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('build')
    b.add_argument('--force', action='store_true')
    e = sub.add_parser('export')
    for k in ('x0', 'y0', 'x1', 'y1'):
        e.add_argument(k, type=int)
    e.add_argument('--scale', type=int, default=3)
    e.add_argument('--out', default='base_crop.png')
    p = sub.add_parser('apply')
    p.add_argument('image')
    p.add_argument('x0', type=int)
    p.add_argument('y0', type=int)
    p.add_argument('--scale', type=int, default=3)
    f = sub.add_parser('fill')
    for k in ('x0', 'y0', 'x1', 'y1'):
        f.add_argument(k, type=int)
    a = ap.parse_args()
    if a.cmd == 'build':
        if os.path.exists(SHEET_PNG) and not a.force:
            sys.exit('%s exists (it may hold hand fixes): --force to rebuild it' % SHEET_PNG)
        build()
    elif a.cmd == 'export':
        export(a.x0, a.y0, a.x1, a.y1, a.scale, a.out)
    elif a.cmd == 'fill':
        fill(a.x0, a.y0, a.x1, a.y1)
    else:
        apply(a.image, a.x0, a.y0, a.scale)
