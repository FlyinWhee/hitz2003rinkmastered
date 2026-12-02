"""Team uniforms for a mod: an all-white uniform built from the game's own textures, painted with a
team's colours and stripes, the crest printed into the cloth.

The game's uniform textures (Jerseys/JerseysComp.cmn, LZSS bundle entries named by the game's
lowercase x33 hash; docs/MOD_FORMATS.md "Uniforms"):
  <art>_h / <art>_a       512x512  the uniform sheet (jersey front and back, sleeves, pants, socks,
                                    gloves, collar); _h the home team's, _a the visitors'
  <art>_hBAK / _aBAK      256x256  the back the game prints the name and number on
  <art>_h09 / _a09        512x256  the digits 0-9 in the team's style
  <art>_hAZ / _aAZ        256x128  the letters of the name bar
  HE<art>hA / HE<art>aA   128x128  the helmet
(<art> as logos.SLOT_ART: mtl, atl, jmc ...)

The white base: the shading every team's sheet shares (the game paints flat colour over one
set of folds): where a team's sheet is plain white, its brightness; the pants, the gear panels and
the gloves from Team Czech's plain one-colour pieces (their brightest channel, contrast eased). It is
built from the user's own game files and cached; nothing from the game ships with the Studio.

Where things are on the sheet (grid test in a match, 2026-12-02):
  jersey front  x 128..384, y 288..512 (the model stretches its lower rows: see FRONT_F2Y)
  jersey back   x 128..384, y 0..256, upside down (hem at y 0)
  shoulder band x 100..412, y 228..300;  sleeves x 0..128 / 384..512, y 188..346, cuff at the
  outer edge (x 0 / 512; the glove hides ~20 px), shoulder at the inner edge
  pants x 0..128, y 0..190;  socks x 384..512, y 0..128;  collar strip x 384..512, y 128..160
  gloves x 0..128, y 424..512;  pants' brand panels x 384..512, y 344..512
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import logos  # noqa: E402

BUNDLE = os.path.join(logos.XBOX, 'Jerseys', 'JerseysComp.cmn')
CACHE = os.path.join(os.environ.get('LOCALAPPDATA', '.'), 'NHLHitz2003', 'modstudio', 'cache')
WHITE = 0.93                                     # the base's flat white cloth
W3 = np.array([0.299, 0.587, 0.114], np.float32)

# torso fraction (0 at the collar .. 1 at the hem) -> row of the sheet's jersey front
FRONT_F2Y = [(0.0, 288), (0.15, 320), (0.27, 352), (0.37, 384), (0.57, 416), (0.73, 448), (0.87, 480), (1.0, 512)]
CUFF_X = 20                                      # the glove covers the sleeve's first ~20 px


# ------------------------------------------------------------------ the game's textures
def _hash(s):
    h = 0xFFFFFFFF
    for ch in s.encode('latin-1'):
        c = ch + 32 if 65 <= ch <= 90 else ch
        if c > 127:
            c -= 256
        h = (h * 33 + c) & 0xFFFFFFFF
    return h


_ENTS = None


def _bundle():
    global _ENTS
    if _ENTS is None:
        import lzss
        buf = open(BUNDLE, 'rb').read()
        _ENTS = (buf, {h: (o, u, p) for h, o, u, p in lzss.entries(buf, 'little')})
    return _ENTS


def texture(name):
    """(picture RGBA array, renderer keys) of one of the game's uniform textures, or None"""
    import gc_textures
    import img_chunks
    import lzss
    import texcodec
    buf, ents = _bundle()
    e = ents.get(_hash(name))
    if not e:
        return None
    o, u, p = e
    d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
    for c in img_chunks.chunks(d):
        b, c2 = gc_textures._rebase(d, c)
        a = texcodec.xb_decode(b, c2)
        if a is not None:
            return np.ascontiguousarray(a), gc_textures.xbox_keys(b, c2)
    return None


SHEET_TEAMS = sorted(set(a for a, _ in logos.SLOT_ART.values()) | {'can', 'cze', 'fin', 'rus', 'swe', 'usa'})


# ------------------------------------------------------------------ the white base
def _dil(m, r):
    return np.asarray(Image.fromarray(m.astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(2 * r + 1))) > 0


def _white_median(arrs):
    L, M = [], []
    for a in arrs:
        a = a[..., :3].astype(np.float32) / 255
        lum = a @ W3
        sat = a.max(-1) - a.min(-1)
        wht = (sat < 0.07) & (lum > 0.45)
        M.append(wht & ~_dil(~wht, 4))
        L.append(lum)
    L, M = np.stack(L), np.stack(M)
    with np.errstate(all='ignore'):
        import warnings
        with warnings.catch_warnings():
            warnings.simplefilter('ignore')
            return np.nanmedian(np.where(M, L, np.nan), 0), M.sum(0)


def _from_one(a, rect):
    """a one-colour piece of a team's sheet as white cloth: its brightest channel over its median,
    contrast eased to white cloth's"""
    x0, y0, x1, y1 = rect
    v = a[y0:y1, x0:x1, :3].astype(np.float32).max(-1) / 255
    return np.clip(0.92 * (v / np.median(v)) ** 0.55, 0, 1.0)


def _fill(out):
    hole = np.isnan(out)
    v = np.nan_to_num(out, nan=0.0)
    w = (~hole).astype(np.float32)
    for r in (2, 4, 8, 16, 32):
        if not hole.any():
            break
        bv, bw = logos._blur(v, r), logos._blur(w, r)
        take = hole & (bw > 0.05)
        v = np.where(take, bv / np.maximum(bw, 1e-3), v)
        hole &= ~take
    return np.where(hole, WHITE, v)


ONE_COLOUR = [((0, 0, 128, 192), 'cze_h'), ((384, 344, 512, 512), 'cze_h'), ((0, 424, 128, 512), 'cze_h')]


def white_bases(refresh=False):
    """(sheet 512x512, back 256x256) float arrays, 1 = flat white cloth; cached as PNG"""
    os.makedirs(CACHE, exist_ok=True)
    fs, fb = os.path.join(CACHE, 'uniform_white.png'), os.path.join(CACHE, 'uniform_white_back.png')
    if not refresh and os.path.exists(fs) and os.path.exists(fb):
        return (np.asarray(Image.open(fs), np.float32) / 255 / WHITE, np.asarray(Image.open(fb), np.float32) / 255 / WHITE)
    sheets, backs = {}, {}
    for t in SHEET_TEAMS:
        for sd in 'ha':
            r = texture('%s_%s' % (t, sd))
            if r is not None:
                sheets['%s_%s' % (t, sd)] = r[0]
            r = texture('%s_%sBAK' % (t, sd))
            if r is not None:
                backs[t + sd] = r[0]
    med, cov = _white_median(list(sheets.values()))
    out = np.where(cov >= 3, med, np.nan)
    for rect, src in ONE_COLOUR:
        x0, y0, x1, y1 = rect
        out[y0:y1, x0:x1] = _from_one(sheets[src], rect)
    out = np.where(np.isnan(out) & (cov >= 1), med, out)
    sheet = _fill(out)
    bm, bc = _white_median(list(backs.values()))
    back = _fill(np.where(bc >= 1, bm, np.nan))
    Image.fromarray((np.clip(sheet, 0, 1) * 255).astype(np.uint8)).save(fs)
    Image.fromarray((np.clip(back, 0, 1) * 255).astype(np.uint8)).save(fb)
    return sheet / WHITE, back / WHITE


# ------------------------------------------------------------------ painting
def rgb(h):
    h = h.lstrip('#')
    return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], np.float32) / 255


def front_y(f):
    xs, ys = zip(*FRONT_F2Y)
    return float(np.interp(f, xs, ys))


class Paint:
    def __init__(self, shade):
        self.sh = shade
        self.c = np.ones(shade.shape + (3,), np.float32)
        H, W = shade.shape
        self.yy, self.xx = np.mgrid[0:H, 0:W].astype(np.float32)

    def rect(self, x0, y0, x1, y1, col):
        if col:
            m = (self.xx >= x0) & (self.xx < x1) & (self.yy >= y0) & (self.yy < y1)
            self.c[m] = rgb(col)

    def out(self):
        return np.clip(self.c * self.sh[..., None], 0, 1)


def paint_sheet(u, shade, logo):
    """the 512x512 uniform sheet for a uniform spec (see UNIFORMS)"""
    p = Paint(shade)
    p.rect(0, 0, 512, 512, u['body'])
    # hem stripes: (from, to) as fractions of the torso height from the bottom of the jersey
    for a, b, col in u.get('hem', []):
        y0, y1 = front_y(1 - b), front_y(1 - a)
        p.rect(128, y0, 384, y1, col)                           # front
        p.rect(128, 512 - y1, 384, 512 - y0, col)               # back (upside down)
    p.rect(100, 228, 412, 300, u.get('yoke'))
    # sleeves: (from, to) as fractions of the arm from the cuff (0) to the shoulder (1)
    for a, b, col in u.get('sleeve', []):
        xa, xb = CUFF_X + a * (128 - CUFF_X), CUFF_X + b * (128 - CUFF_X)
        if a <= 0:
            xa = 0
        p.rect(xa, 188, xb, 346, col)
        p.rect(512 - xb, 188, 512 - xa, 346, col)
    p.rect(384, 128, 512, 160, u.get('collar', u['body']))
    p.rect(0, 0, 128, 192, u['pants'])
    p.rect(384, 344, 512, 512, u['pants'])
    p.rect(0, 424, 128, 512, u.get('gloves', u['pants']))
    # socks: base, then bands as fractions from the top of the sock (knee) down
    p.rect(384, 0, 512, 128, u.get('socks', u['body']))
    for a, b, col in u.get('sock_bands', []):
        p.rect(384, 128 * a, 512, 128 * b, col)
    img = p.out()
    if logo is not None:
        img = print_logo(img, logo, 256, front_y(0.45), 86 * u.get('crest', 1.0), shade)
    return img


def paint_back(u, shade):
    """the 256x256 back the game prints the name and number on (upright, hem at the bottom)"""
    p = Paint(shade)
    p.rect(0, 0, 256, 256, u['body'])
    for a, b, col in u.get('hem', []):
        p.rect(0, 256 * (1 - b), 256, 256 * (1 - a), col)
    if u.get('yoke'):
        p.rect(0, 0, 256, 18, u['yoke'])
    return p.out()


def print_logo(img, logo, cx, cy, w, shade, strength=0.95):
    """the crest printed into the cloth: its colours times the cloth's shading"""
    lg = logos._fit(logo, w, w * 1.45)
    canvas = Image.new('RGBA', (img.shape[1], img.shape[0]))
    canvas.alpha_composite(lg, (int(round(cx - lg.width / 2)), int(round(cy - lg.height / 2))))
    c = np.asarray(canvas, np.float32) / 255
    a = c[..., 3:] * strength
    printed = c[..., :3] * (0.3 + 0.7 * np.clip(shade, 0, 1.1)[..., None])
    return img * (1 - a) + printed * a


def recolour(arr, cols):
    """the team's digits / letters in new colours: the original's colours ordered from the edge in
    (outer outline, inner outline, fill), each replaced by cols[...] (fill first)"""
    a = arr.astype(np.float32) / 255
    alpha = a[..., 3] > 0.5
    if not alpha.any():
        return arr
    depth = np.zeros(alpha.shape, np.int32)
    cur = alpha.copy()
    for k in range(1, 12):
        cur = ~_dil(~cur, 1) & alpha
        depth += cur
    q = np.round(a[..., :3] * 4) / 4
    keys = q[..., 0] * 25 + q[..., 1] * 5 + q[..., 2]
    vals, counts = np.unique(keys[alpha], return_counts=True)
    main = [v for v, n in sorted(zip(vals, counts), key=lambda x: -x[1]) if n > 0.04 * alpha.sum()][:3]
    by_depth = sorted(main, key=lambda v: -depth[alpha & (keys == v)].mean())     # fill first
    out = a.copy()
    lum = a[..., :3] @ W3
    for v, col in zip(by_depth, cols):
        m = alpha & (np.abs(keys - v) < 1e-6)
        base = lum[m].mean() if m.any() else 1
        out[m, :3] = np.clip(rgb(col) * (0.85 + 0.15 * lum[m, None] / max(base, 1e-3)), 0, 1)
    rest = alpha & ~np.isin(keys, by_depth)
    if rest.any():                                   # anti-aliasing between colours: nearest new colour
        out[rest, :3] = rgb(cols[min(len(cols) - 1, 1)])
    return (np.clip(out, 0, 1) * 255).astype(np.uint8)


# ------------------------------------------------------------------ uniform specs
def style(kind, body, c2, c3, **kw):
    """a uniform from a stripe preset: body colour, main stripe colour c2, accent c3"""
    if kind == 'classic':          # three hem stripes and three sleeve stripes (c2 c3 c2)
        hem = [(0.06, 0.10, c2), (0.10, 0.125, c3), (0.125, 0.165, c2)]
        sleeve = [(0.30, 0.37, c2), (0.37, 0.41, c3), (0.41, 0.48, c2)]
    elif kind == 'block':          # a wide hem band with a thin accent above; upper sleeves in c2
        hem = [(0.0, 0.16, c2), (0.16, 0.19, c3)]
        sleeve = [(0.66, 1.0, c2), (0.50, 0.66, c3), (0.45, 0.50, c2)]
    elif kind == 'single':         # one thick stripe edged in the accent
        hem = [(0.05, 0.07, c3), (0.07, 0.15, c2), (0.15, 0.17, c3)]
        sleeve = [(0.32, 0.34, c3), (0.34, 0.46, c2), (0.46, 0.48, c3)]
    elif kind == 'double':         # two equal stripes
        hem = [(0.06, 0.10, c2), (0.12, 0.16, c2)]
        sleeve = [(0.32, 0.37, c2), (0.40, 0.45, c2)]
    else:
        hem, sleeve = [], []
    u = dict(body=body, hem=hem, sleeve=sleeve, collar=c2, socks=body,
             sock_bands=[(0.48, 0.56, c2), (0.56, 0.62, c3), (0.62, 0.70, c2)])
    u.update(kw)
    return u


W_ = '#F4F4F4'
# each NHL team's uniforms as of 2025-26 (home dark, away white), from the stripe presets; a first pass
# to correct by eye in the editor. nums: (fill, inner outline, outer outline). helmet: its colour.
def _team(kind, dark, c2, c3, pants, nums_home, nums_away, away_c2=None, away_c3=None, **kw):
    home = style(kind, dark, c2, c3, pants=pants, numbers=nums_home, **kw)
    away = style(kind, W_, away_c2 or dark, away_c3 or c3, pants=pants, numbers=nums_away,
                 **{k: v for k, v in kw.items() if k not in ('yoke', 'socks')})
    return dict(home=home, away=away)


UNIFORMS = {
    'ANA': _team('classic', '#111111', '#FC4C02', W_, '#111111', (W_, '#FC4C02', '#111111'), ('#111111', '#FC4C02', W_)),
    'BOS': _team('classic', '#111111', '#FFB81C', W_, '#111111', ('#FFB81C', W_, '#111111'), ('#111111', '#FFB81C', W_)),
    'BUF': _team('classic', '#003087', '#FFB81C', W_, '#003087', (W_, '#FFB81C', '#003087'), ('#003087', '#FFB81C', W_)),
    'CGY': _team('classic', '#C8102E', '#111111', '#F1BE48', '#111111', (W_, '#111111', '#F1BE48'), ('#C8102E', '#111111', W_)),
    'CAR': _team('classic', '#CE1126', '#111111', W_, '#111111', (W_, '#111111', '#CE1126'), ('#CE1126', '#111111', W_)),
    'COL': _team('classic', '#6F263D', '#236192', W_, '#236192', (W_, '#236192', '#6F263D'), ('#6F263D', '#236192', W_)),
    'CBJ': _team('single', '#002654', '#CE1126', W_, '#002654', (W_, '#CE1126', '#002654'), ('#002654', '#CE1126', W_)),
    'DAL': _team('single', '#006847', '#111111', W_, '#111111', (W_, '#111111', '#006847'), ('#006847', '#111111', W_)),
    'EDM': _team('classic', '#00205B', '#FF4C00', W_, '#00205B', (W_, '#FF4C00', '#00205B'), ('#00205B', '#FF4C00', W_),
                 away_c2='#00205B', away_c3='#FF4C00'),
    'FLA': _team('classic', '#C8102E', '#041E42', '#B9975B', '#041E42', (W_, '#041E42', '#B9975B'), ('#C8102E', '#041E42', '#B9975B')),
    'LAK': _team('double', '#111111', W_, '#A2AAAD', '#111111', (W_, '#111111', W_), ('#111111', W_, '#111111'),
                 away_c2='#111111'),
    'MIN': _team('classic', '#154734', '#A6192E', '#EDDCB4', '#154734', ('#EDDCB4', '#A6192E', '#154734'), ('#154734', '#A6192E', '#EDDCB4')),
    'NSH': _team('classic', '#FFB81C', '#041E42', W_, '#041E42', ('#041E42', W_, '#041E42'), ('#041E42', '#FFB81C', W_)),
    'NJD': _team('classic', '#CE1126', '#111111', W_, '#111111', (W_, '#111111', '#CE1126'), ('#CE1126', '#111111', W_)),
    'NYI': _team('classic', '#00539B', '#F47D30', W_, '#00539B', ('#F47D30', W_, '#00539B'), ('#00539B', '#F47D30', W_)),
    'OTT': _team('classic', '#111111', '#C52032', W_, '#111111', (W_, '#C52032', '#111111'), ('#111111', '#C52032', W_),
                 away_c2='#C52032', away_c3='#111111'),
    'PHI': _team('single', '#F74902', '#111111', W_, '#111111', (W_, '#111111', '#F74902'), ('#F74902', '#111111', W_),
                 yoke='#111111'),
    'PIT': _team('classic', '#111111', '#FCB514', W_, '#111111', ('#FCB514', W_, '#111111'), ('#111111', '#FCB514', W_)),
    'SJS': _team('classic', '#006D75', '#111111', W_, '#111111', (W_, '#111111', '#E57200'), ('#006D75', '#111111', W_)),
    'STL': _team('classic', '#002F87', '#FCB514', '#041E42', '#041E42', (W_, '#FCB514', '#041E42'), ('#002F87', '#FCB514', W_),
                 away_c2='#002F87', away_c3='#FCB514'),
    'TBL': _team('double', '#002868', W_, W_, '#002868', (W_, '#002868', W_), ('#002868', W_, '#002868'), away_c2='#002868'),
    'TOR': _team('double', '#00205B', W_, W_, '#00205B', (W_, '#00205B', W_), ('#00205B', W_, '#00205B'), away_c2='#00205B'),
    'UTA': _team('classic', '#111111', '#6CACE4', W_, '#111111', (W_, '#6CACE4', '#111111'), ('#111111', '#6CACE4', W_)),
    'VAN': _team('classic', '#00205B', '#00843D', W_, '#00205B', (W_, '#00843D', '#00205B'), ('#00205B', '#00843D', W_)),
    'VGK': dict(home=dict(body='#B4975A', hem=[(0.0, 0.16, '#333F42'), (0.16, 0.19, W_)],
                          sleeve=[(0.62, 1.0, '#333F42'), (0.45, 0.62, W_), (0.40, 0.45, '#C8102E')],
                          collar='#333F42', pants='#333F42', socks='#B4975A',
                          sock_bands=[(0.48, 0.66, '#333F42'), (0.66, 0.72, W_), (0.72, 0.75, '#C8102E')],
                          numbers=(W_, '#333F42', '#B4975A')),
                away=dict(body=W_, hem=[(0.0, 0.16, '#333F42'), (0.16, 0.19, '#B4975A')],
                          sleeve=[(0.62, 1.0, '#333F42'), (0.45, 0.62, '#B4975A'), (0.40, 0.45, '#C8102E')],
                          collar='#333F42', pants='#333F42', socks=W_,
                          sock_bands=[(0.48, 0.66, '#333F42'), (0.66, 0.72, '#B4975A'), (0.72, 0.75, '#C8102E')],
                          numbers=('#333F42', '#B4975A', W_))),
    'WSH': _team('classic', '#C8102E', '#041E42', W_, '#041E42', (W_, '#041E42', '#C8102E'), ('#041E42', '#C8102E', W_),
                 away_c2='#041E42', away_c3='#C8102E'),
    'WPG': _team('classic', '#041E42', '#004C97', W_, '#041E42', (W_, '#004C97', '#041E42'), ('#041E42', '#004C97', W_)),
    'SEA': _team('classic', '#001628', '#99D9D9', '#355464', '#001628', ('#99D9D9', '#355464', '#001628'), ('#001628', '#99D9D9', '#355464'),
                 away_c2='#001628', away_c3='#99D9D9'),
}
# the teams whose uniforms are redrawn (a new team in the slot, or a look changed since 2002, as the
# pennants: logos.PENNANT_NEW); every other team keeps its 2003 uniforms, home and away swapped (dark
# at home). The specs above cover every team, for when one is switched over.
GENERATE = set(logos.PENNANT_NEW)
KEEP = set(UNIFORMS) | {'MTL', 'DET', 'NYR', 'CHI'}
KEEP -= GENERATE


def _is_dark(col):
    return float(rgb(col) @ W3) < 0.6


# ------------------------------------------------------------------ into a mod
def _write(dest, keys, img, tag):
    if isinstance(img, np.ndarray):
        img = Image.fromarray(img if img.dtype == np.uint8 else (np.clip(img, 0, 1) * 255).astype(np.uint8))
    for k in keys:
        img.save(os.path.join(dest, '%016X_%s.png' % (k, tag)))


def build(mod, teams=None, log=print):
    """every NHL team's uniforms into the mod (textures/uniforms/): generated from UNIFORMS, or the
    game's own swapped (KEEP); home is the dark uniform"""
    import nhl
    sheet_base, back_base = white_bases()
    dest = os.path.join(logos._root(mod), 'textures', 'uniforms')
    os.makedirs(dest, exist_ok=True)
    for f in os.listdir(dest):
        if f.endswith('.png'):
            os.remove(os.path.join(dest, f))
    n = 0
    for slot, ab in sorted(((s, a) for a, s in nhl.SLOT_OF.items()), key=lambda x: x[1]):
        if teams and ab not in teams:
            continue
        art = logos.SLOT_ART[slot][0]
        tex = {}
        for sd in 'ha':
            for part in ('%s_%s', '%s_%sBAK', '%s_%s09', '%s_%sAZ', 'HE%s%sA'):
                r = texture(part % (art, sd))
                if r is not None:
                    tex[part % (art, sd)] = r
        if ab in KEEP:          # dark at home: each home texture gets the away picture and back
            for part in ('%s_%s', '%s_%sBAK', '%s_%s09', '%s_%sAZ', 'HE%s%sA'):
                h, a = part % (art, 'h'), part % (art, 'a')
                if h in tex and a in tex:
                    _write(dest, tex[h][1], tex[a][0], '%s_%s' % (ab, h))
                    _write(dest, tex[a][1], tex[h][0], '%s_%s' % (ab, a))
                    n += 2
            continue
        spec = UNIFORMS.get(ab)
        if not spec:
            log('  %s: no uniform spec' % ab)
            continue
        logo = logos.source_for(mod, slot)
        try:                    # the crest on a dark jersey: the NHL's dark-background logo (white details)
            dark = logo if logos.custom_path(mod, slot) else logos.source_logo(svg=logos.nhl_svg(ab, 'dark'))
        except Exception:       # noqa: BLE001
            dark = logo
        for sd, key in (('h', 'home'), ('a', 'away')):
            u = spec[key]
            crest = dark if _is_dark(u['body']) else logo
            nm = '%s_%s' % (art, sd)
            if nm in tex:
                _write(dest, tex[nm][1], paint_sheet(u, sheet_base, crest), '%s_%s' % (ab, nm))
                n += 1
            if nm + 'BAK' in tex:
                _write(dest, tex[nm + 'BAK'][1], paint_back(u, back_base), '%s_%sBAK' % (ab, nm))
                n += 1
            nums = u.get('numbers')
            if nums:
                for part in ('09', 'AZ'):
                    if nm + part in tex:
                        cols = nums if part == '09' else (nums[0], nums[1])
                        _write(dest, tex[nm + part][1], recolour(tex[nm + part][0], cols), '%s_%s%s' % (ab, nm, part))
                        n += 1
    log('%d uniform texture(s) in %s' % (n, dest))
    return n


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser(description="the NHL teams' uniforms into a mod")
    ap.add_argument('mod')
    ap.add_argument('teams', nargs='*', help='NHL abbreviations (default: all)')
    ap.add_argument('--refresh-base', action='store_true')
    a = ap.parse_args()
    if a.refresh_base:
        white_bases(refresh=True)
    build(a.mod, set(t.upper() for t in a.teams) or None)
