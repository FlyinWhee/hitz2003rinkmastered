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
  jersey front  x 128..384, y 288..512 (hem stripes ~y 440..505 on the originals)
  jersey back   x 128..384, y 0..256, upside down (hem at y 0)
  shoulder band x 100..412, y 228..300;  sleeves x 0..128 / 384..512, y 188..346, cuff at the
  outer edge (x 0 / 512), shoulder at the inner edge (sleeve bands ~25..50 px from the cuff)
Everything is placed in the sheet's own pixels, as the original artists painted it (no remapping:
the crest stays its own shape); the Studio's sliders move stripes and the crest.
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


# Stripe styles, in the sheet's own pixels (the original artists painted the sheet flat, so it is
# edited flat): each a list of (width px, colour role) stacked from the hem's bottom edge upward,
# and from the sleeve's cuff side toward the shoulder; 'rest' runs to the end (the shoulder / the
# jersey's bottom). Roles: body, c2 (main stripe), c3 (accent), c4 (second accent).
STYLES = {
    'none':    dict(hem=[], sleeve=[]),
    'classic': dict(hem=[(10, 'c2'), (6, 'c3'), (10, 'c2')], sleeve=[(9, 'c2'), (5, 'c3'), (9, 'c2')]),
    'single':  dict(hem=[(4, 'c3'), (14, 'c2'), (4, 'c3')], sleeve=[(3, 'c3'), (12, 'c2'), (3, 'c3')]),
    'double':  dict(hem=[(8, 'c2'), (6, 'body'), (8, 'c2')], sleeve=[(7, 'c2'), (5, 'body'), (7, 'c2')]),
    'triple':  dict(hem=[(6, 'c2'), (4, 'c3'), (6, 'c2'), (4, 'c3'), (6, 'c2')],
                    sleeve=[(5, 'c2'), (3, 'c3'), (5, 'c2'), (3, 'c3'), (5, 'c2')]),
    'block':   dict(hem=[('rest', 'c2'), (6, 'c3')],                       # a wide hem band to the bottom
                    sleeve=[(4, 'c4'), (14, 'c3'), ('rest', 'c2')]),       # the upper sleeve in c2
}
# a template's settings, with their defaults (from the original sheets: hem stripes ~y 440..505 on the
# front, sleeve bands ~25..50 px in from the cuff, crests ~(256, 378) ~100 px wide)
DEFAULTS = dict(style='classic', body='#F4F4F4', c2='#1F3F7A', c3='#F4F4F4', c4='#C8102E', collar='', yoke='',
                pants='#1F1F1F', gloves='', socks='', helmet='',
                num_fill='', num_in='', num_out='',
                hem_y=500, hem_scale=1.0, sleeve_x=26, sleeve_scale=1.0, sock_y=60, sock_scale=1.0,
                crest_x=256, crest_y=378, crest_w=100, crest_on=True)
SHOULDER_X = 128                       # a sleeve's shoulder edge (from its cuff edge)
BAK_SHIFT = 248                        # the name-and-number back: its hem is the front's, 248 px up


def _role(t, role):
    return t.get(role) or t['body'] if role != 'body' else t['body']


def _stack(t, items, start, scale, end):
    """[(from, to, colour)] for stripes stacked from `start` toward `end` (either direction)"""
    out, pos, sgn = [], float(start), 1.0 if end > start else -1.0
    for w, role in items:
        if w == 'rest':
            a, b = pos, float(end)
        else:
            a, b = pos, pos + sgn * w * scale
        out.append((min(a, b), max(a, b), _role(t, role)))
        pos = b
    return out


def paint_template(t, shade, logo):
    """the 512x512 uniform sheet and the 256x256 back for a template (see DEFAULTS)"""
    t = dict(DEFAULTS, **t)
    st = STYLES.get(t['style'], STYLES['none'])
    p = Paint(shade)
    p.rect(0, 0, 512, 512, t['body'])
    p.rect(100, 228, 412, 300, t['yoke'])
    hem = _stack(t, st['hem'], t['hem_y'], t['hem_scale'], 288) if st['hem'] else []
    if st['hem'] and st['hem'][0][0] == 'rest':            # block: the band runs from the bottom up
        bottom = _stack(t, st['hem'][1:], t['hem_y'], t['hem_scale'], 288)
        hem = [(t['hem_y'], 512, _role(t, st['hem'][0][1]))] + bottom
    for a, b, col in hem:
        p.rect(128, a, 384, b, col)                         # front
        p.rect(128, 512 - b, 384, 512 - a, col)             # back, upside down
    for a, b, col in _stack(t, st['sleeve'], t['sleeve_x'], t['sleeve_scale'], SHOULDER_X):
        p.rect(a, 188, b, 346, col)                         # left sleeve: cuff at x 0
        p.rect(512 - b, 188, 512 - a, 346, col)             # right sleeve: cuff at x 512
    p.rect(384, 128, 512, 160, t['collar'] or t['c2'])
    p.rect(0, 0, 128, 192, t['pants'])
    p.rect(384, 344, 512, 512, t['pants'])
    p.rect(0, 424, 128, 512, t['gloves'] or t['pants'])
    p.rect(384, 0, 512, 128, t['socks'] or t['body'])
    sock = [x for x in st['hem'] if x[0] != 'rest'] or st['sleeve']
    for a, b, col in _stack(t, [x for x in sock if x[0] != 'rest'], t['sock_y'], t['sock_scale'], 128):
        p.rect(384, a, 512, b, col)
    img = p.out()
    if logo is not None and t['crest_on']:
        img = print_logo(img, logo, t['crest_x'], t['crest_y'], t['crest_w'], shade)
    return img


def paint_template_back(t, shade):
    t = dict(DEFAULTS, **t)
    st = STYLES.get(t['style'], STYLES['none'])
    p = Paint(shade)
    p.rect(0, 0, 256, 256, t['body'])
    if st['hem'] and st['hem'][0][0] == 'rest':
        hem = [(t['hem_y'], 512, _role(t, st['hem'][0][1]))] + _stack(t, st['hem'][1:], t['hem_y'], t['hem_scale'], 288)
    else:
        hem = _stack(t, st['hem'], t['hem_y'], t['hem_scale'], 288) if st['hem'] else []
    for a, b, col in hem:
        p.rect(0, a - BAK_SHIFT, 256, b - BAK_SHIFT, col)
    if t['yoke']:
        p.rect(0, 0, 256, 18, t['yoke'])
    return p.out()


def numbers_colours(t):
    t = dict(DEFAULTS, **t)
    light = float(rgb(t['body']) @ W3) > 0.6
    fill = t['num_fill'] or (t['c2'] if light else '#F4F4F4')
    inner = t['num_in'] or (t['c3'] if t['c3'] and t['c3'] != fill else t['body'])
    outer = t['num_out'] or (t['body'] if not light else t['c2'])
    return fill, inner, outer


def print_logo(img, logo, cx, cy, w, shade, strength=0.95):
    """the crest printed into the cloth, flat on the sheet as the originals: its colours times the
    cloth's shading"""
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
    if rest.any():
        out[rest, :3] = rgb(cols[min(len(cols) - 1, 1)])
    return (np.clip(out, 0, 1) * 255).astype(np.uint8)


def _is_dark(col):
    return float(rgb(col) @ W3) < 0.6


# ------------------------------------------------------------------ team templates
W_ = '#F4F4F4'


def _pair(style, dark, c2, c3, pants, c4='', away_c2=None, away_c3=None, **kw):
    """a team's two templates: the dark home one and the white away one (stripes in the dark colour)"""
    home = dict(style=style, body=dark, c2=c2, c3=c3, c4=c4, pants=pants, **kw)
    away = dict(style=style, body=W_, c2=away_c2 or dark, c3=away_c3 or (c2 if c2 != W_ else c3), c4=c4,
                pants=pants, **{k: v for k, v in kw.items() if k not in ('yoke', 'socks')})
    return dict(home=home, away=away)


# starting points for the teams the editor redraws (first drafts, adjusted in the Studio's Uniforms tab)
TEMPLATES = {
    'ANA': _pair('classic', '#111111', '#FC4C02', W_, '#111111'),
    'BOS': _pair('classic', '#111111', '#FFB81C', W_, '#111111'),
    'BUF': _pair('classic', '#003087', '#FFB81C', W_, '#003087'),
    'CGY': _pair('classic', '#C8102E', '#111111', '#F1BE48', '#111111'),
    'CAR': _pair('classic', '#CE1126', '#111111', W_, '#111111'),
    'COL': _pair('classic', '#6F263D', '#236192', W_, '#236192'),
    'CBJ': _pair('single', '#002654', '#CE1126', W_, '#002654'),
    'DAL': _pair('single', '#006847', '#111111', W_, '#111111'),
    'EDM': _pair('classic', '#00205B', '#FF4C00', W_, '#00205B'),
    'FLA': _pair('classic', '#C8102E', '#041E42', '#B9975B', '#041E42'),
    'LAK': _pair('double', '#111111', W_, '#A2AAAD', '#111111', away_c2='#111111'),
    'MIN': _pair('classic', '#154734', '#A6192E', '#EDDCB4', '#154734'),
    'NSH': _pair('classic', '#FFB81C', '#041E42', W_, '#041E42', away_c2='#041E42', away_c3='#FFB81C'),
    'NJD': _pair('classic', '#CE1126', '#111111', W_, '#111111'),
    'NYI': _pair('classic', '#00539B', '#F47D30', W_, '#00539B'),
    'OTT': _pair('classic', '#111111', '#C52032', W_, '#111111', away_c2='#C52032', away_c3='#111111'),
    'PHI': _pair('single', '#F74902', '#111111', W_, '#111111', yoke='#111111'),
    'PIT': _pair('classic', '#111111', '#FCB514', W_, '#111111'),
    'SJS': _pair('classic', '#006D75', '#111111', W_, '#111111'),
    'STL': _pair('classic', '#002F87', '#FCB514', '#041E42', '#041E42'),
    'TBL': _pair('double', '#002868', W_, W_, '#002868', away_c2='#002868'),
    'TOR': _pair('double', '#00205B', W_, W_, '#00205B', away_c2='#00205B'),
    'UTA': _pair('classic', '#111111', '#6CACE4', W_, '#111111'),
    'VAN': _pair('classic', '#00205B', '#00843D', W_, '#00205B'),
    'VGK': _pair('block', '#B4975A', '#333F42', W_, '#333F42', c4='#C8102E', away_c2='#333F42', away_c3='#B4975A',
                 hem_y=474, sleeve_x=24),
    'WSH': _pair('classic', '#C8102E', '#041E42', W_, '#041E42', away_c2='#041E42', away_c3='#C8102E'),
    'WPG': _pair('classic', '#041E42', '#004C97', W_, '#041E42'),
    'SEA': _pair('classic', '#001628', '#99D9D9', '#355464', '#001628', away_c2='#001628', away_c3='#99D9D9'),
}
# redrawn by default (a new team in the slot, or the look changed since 2002, as the pennants); the
# others keep the game's uniforms, home and away swapped (today's NHL wears the dark one at home)
GENERATE = set(logos.PENNANT_NEW)


# ------------------------------------------------------------------ per mod
def _state_file(mod):
    return os.path.join(logos._root(mod), 'studio', 'uniforms.json')


def team_state(mod, ab):
    """{'mode': 'template' | 'keep', 'home': {...}, 'away': {...}} for an NHL team in this mod"""
    st = {}
    f = _state_file(mod)
    if os.path.exists(f):
        st = json.load(open(f)).get(ab, {})
    tp = TEMPLATES.get(ab) or _pair('classic', '#1F3F7A', W_, W_, '#1F1F1F')
    return dict(mode=st.get('mode', 'template' if ab in GENERATE else 'keep'),
                home=dict(DEFAULTS, **dict(tp['home'], **st.get('home', {}))),
                away=dict(DEFAULTS, **dict(tp['away'], **st.get('away', {}))))


def save_state(mod, ab, state):
    f = _state_file(mod)
    os.makedirs(os.path.dirname(f), exist_ok=True)
    allst = json.load(open(f)) if os.path.exists(f) else {}
    allst[ab] = dict(mode=state['mode'], home=state['home'], away=state['away'])
    with open(f, 'w') as fh:
        json.dump(allst, fh, indent=1)


_LOGOS = {}


def team_logos(mod, ab):
    """(light-background crest, dark-background crest) for a team, cached"""
    import nhl
    slot = nhl.SLOT_OF[ab]
    k = (mod, ab, logos.custom_path(mod, slot))
    if k not in _LOGOS:
        light = logos.source_for(mod, slot)
        try:
            dark = light if logos.custom_path(mod, slot) else logos.source_logo(svg=logos.nhl_svg(ab, 'dark'))
        except Exception:       # noqa: BLE001
            dark = light
        _LOGOS[k] = (light, dark)
    return _LOGOS[k]


def render(mod, ab, t):
    """(sheet, back) pictures for one template of a team"""
    sheet_base, back_base = white_bases()
    light, dark = team_logos(mod, ab)
    crest = dark if _is_dark(t.get('body', W_)) else light
    return paint_template(t, sheet_base, crest), paint_template_back(t, back_base)


def original(ab, side, part=''):
    """the game's own texture for a team (side 'h' / 'a'), as a picture"""
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    r = texture(('HE%s%sA' % (art, side)) if part == 'HE' else '%s_%s%s' % (art, side, part))
    return Image.fromarray(r[0]) if r else None


def _write(dest, keys, img, tag):
    if isinstance(img, np.ndarray):
        img = Image.fromarray(img if img.dtype == np.uint8 else (np.clip(img, 0, 1) * 255).astype(np.uint8))
    for k in keys:
        img.save(os.path.join(dest, '%016X_%s.png' % (k, tag)))


PARTS = ('%s_%s', '%s_%sBAK', '%s_%s09', '%s_%sAZ', 'HE%s%sA')


def build(mod, teams=None, log=print):
    """the NHL teams' uniforms into the mod (textures/uniforms/): each team's template, or the game's
    own with home and away swapped (dark at home)"""
    import nhl
    dest = os.path.join(logos._root(mod), 'textures', 'uniforms')
    os.makedirs(dest, exist_ok=True)
    abs_ = sorted(nhl.SLOT_OF) if not teams else sorted(teams)
    for f in os.listdir(dest):
        if f.endswith('.png') and f.split('_')[1] in abs_:
            os.remove(os.path.join(dest, f))
    n = 0
    for ab in abs_:
        art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
        tex = {}
        for sd in 'ha':
            for part in PARTS:
                r = texture(part % (art, sd))
                if r is not None:
                    tex[part % (art, sd)] = r
        st = team_state(mod, ab)
        if st['mode'] != 'template':          # dark at home: each home texture gets the away picture
            for part in PARTS:
                h, a = part % (art, 'h'), part % (art, 'a')
                if h in tex and a in tex:
                    _write(dest, tex[h][1], tex[a][0], '%s_%s' % (ab, h))
                    _write(dest, tex[a][1], tex[h][0], '%s_%s' % (ab, a))
                    n += 2
            continue
        for sd, key in (('h', 'home'), ('a', 'away')):
            t = st[key]
            nm = '%s_%s' % (art, sd)
            sheet, back = render(mod, ab, t)
            if nm in tex:
                _write(dest, tex[nm][1], sheet, '%s_%s' % (ab, nm)); n += 1
            if nm + 'BAK' in tex:
                _write(dest, tex[nm + 'BAK'][1], back, '%s_%sBAK' % (ab, nm)); n += 1
            fill, inner, outer = numbers_colours(t)
            for part, cols in (('09', (fill, inner, outer)), ('AZ', (fill, inner))):
                if nm + part in tex:
                    _write(dest, tex[nm + part][1], recolour(tex[nm + part][0], cols), '%s_%s%s' % (ab, nm, part)); n += 1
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


# ------------------------------------------------------------------ for the Studio's editor
def editor_meta(mod):
    """the teams (abbreviation, slot, city, name, mode) and the template vocabulary, for the editor"""
    import hitzdata
    import nhl
    teams = hitzdata.decode(hitzdata.read_files(mod))['teams']
    out = []
    for ab in sorted(nhl.SLOT_OF):
        s = nhl.SLOT_OF[ab]
        t = teams[s] if s < len(teams) else {}
        out.append(dict(abbr=ab, slot=s, city=t.get('city', ''), name=t.get('name', '').rstrip('\xae\x99'),
                        mode=team_state(mod, ab)['mode']))
    styles = {k: dict(hem=[[w, r] for w, r in v['hem']], sleeve=[[w, r] for w, r in v['sleeve']]) for k, v in STYLES.items()}
    return dict(teams=out, styles=styles, defaults=DEFAULTS, shoulder_x=SHOULDER_X, bak_shift=BAK_SHIFT)


def palette(mod, ab, n=8):
    """the team's colours, from its logo: the most used ones first"""
    light, _ = team_logos(mod, ab)
    a = np.asarray(light.convert('RGBA').resize((160, max(1, round(160 * light.height / light.width)))), np.float32)
    px = a[a[..., 3] > 240][:, :3]
    if not len(px):
        return []
    q = (np.round(px / 24) * 24).clip(0, 255).astype(int)
    keys, inv, counts = np.unique(q, axis=0, return_inverse=True, return_counts=True)
    out = []
    for k in np.argsort(-counts):
        if counts[k] < 0.01 * len(px):
            break
        c = px[inv.ravel() == k].mean(0)
        if all(np.abs(c - np.array(o)).sum() > 60 for o in out):
            out.append(c.tolist())
        if len(out) == n:
            break
    return ['#%02X%02X%02X' % tuple(int(round(v)) for v in c) for c in out]


def crest_aspect(mod, ab):
    light, _ = team_logos(mod, ab)
    return light.height / light.width


def numbers_preview(mod, ab, side, t):
    """the team's digits in the template's number colours (a PNG), as the game will print them"""
    import io
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    r = texture('%s_%s09' % (art, 'h' if side == 'home' else 'a'))
    if r is None:
        return None
    img = Image.fromarray(recolour(r[0], numbers_colours(t)))
    b = io.BytesIO()
    img.save(b, 'PNG')
    return b.getvalue()


# ------------------------------------------------------------------ the player model (3D preview)
def player_mesh(path=None):
    """the skater model (Player/playerx.pck, its first, most detailed model) as {positions, uvs, parts}:
    positions in model space (metres, z up) -- the file stores them already placed, each vertex with
    its bones and weights; uvs (0..1; the texel-unit ones, as for linear textures, divided by 256);
    parts: {material name: [triangle vertex indices]} from the triangle strips.

    'ksPX' model: 0x10 u32 batch count, u32 vertex block offset (from 0x18); 0x18 name; 0x58 hash;
    0x64 materials, 0x40 bytes each (name ...); bone table; per batch a record (u16 its vertex count,
    u8 id, u8 parts, u32 parts' offset, 12 bytes) whose parts are (u16 index count, u8 material, u8 1
    = strip, u32 offset of u16 indices counted from the batch's first vertex); vertices 36 bytes: xyz, 4 bone bytes
    (weight k's bone is byte k; v1 UB_OGL in the skinning program), 4 s16 weights, 4 bytes, uv."""
    import struct
    d = open(path or os.path.join(logos.XBOX, 'Player', 'playerx.pck'), 'rb').read()
    nbatch, voff = struct.unpack('<II', d[0x10:0x18])
    nmat = struct.unpack('<I', d[8:12])[0]
    mats = [d[0x64 + 0x40 * i:0x64 + 0x40 * i + 0x30].split(b'\0')[0].decode('latin-1') for i in range(nmat)]
    # vertices
    a, pos, uv, bones, weights = 0x18 + voff, [], [], [], []
    while a + 36 <= len(d):
        px, py, pz = struct.unpack('<3f', d[a:a + 12])
        u, v = struct.unpack('<2f', d[a + 28:a + 36])
        if not all(np.isfinite([px, py, pz, u, v])) or max(abs(px), abs(py), abs(pz)) > 5 or abs(u) > 4096:
            break
        if u > 1.5 or v > 1.5:
            u, v = u / 256.0, v / 256.0
        pos.append((px, py, pz)); uv.append((u, v))
        bones.append(list(d[a + 12:a + 16]))
        weights.append([round(w / 32767.0, 5) for w in struct.unpack('<4h', d[a + 16:a + 24])])
        a += 36
        if d[a:a + 4] == b'ksPX' or d[a + 2:a + 6] == b'ksPX':
            break
    nv = len(pos)
    # batches -> parts -> strips
    parts = {m: [] for m in mats}
    # find the batch records: (u16, u8 id 1.., u8 n) + u32 offset whose parts point at index data
    recs = []
    for o in range(0x64 + 0x40 * nmat, 0x18 + voff - 8, 4):
        cnt, bid, n = struct.unpack('<HBB', d[o:o + 4])
        off = struct.unpack('<I', d[o + 4:o + 8])[0] + 0x18
        if bid == len(recs) + 1 and 0 < n <= 32 and o < off < 0x18 + voff:
            recs.append((cnt, n, off))
            if len(recs) == nbatch:
                break
    base = 0
    for nverts, n, off in recs:          # a batch's indices count from its own first vertex
        for k in range(n):
            cnt, mat, kind = struct.unpack('<HBB', d[off + 8 * k:off + 8 * k + 4])
            io = struct.unpack('<I', d[off + 8 * k + 4:off + 8 * k + 8])[0] + 0x18
            idx = [base + i for i in struct.unpack('<%dH' % cnt, d[io:io + 2 * cnt])]
            tris = parts[mats[mat]] if mat < len(mats) else parts.setdefault('mat%d' % mat, [])
            for i in range(cnt - 2):
                t = idx[i:i + 3]
                if t[0] == t[1] or t[1] == t[2] or t[0] == t[2] or max(t) >= nv:
                    continue
                tris.append(t if i % 2 == 0 else (t[1], t[0], t[2]))
        base += nverts
    return dict(positions=[list(p) for p in pos], uvs=[list(t) for t in uv], bones=bones, weights=weights,
                parts={k: v for k, v in parts.items() if v})


# The model is built in a skating stance (knees bent, leaning on the stick). The Studio shows it standing:
# each limb turned about its joint, found where two bones share vertices, then linear-blend skinned
# with the vertices' own weights. Bones (byte / 3): 0 pelvis, 1 8 9 spine to chest, 2 3 4 left thigh,
# shin, skate, 5 6 7 the right; 12 13 14 15.. left shoulder, upper arm, forearm, glove; 20 21 22 23.. right.
_PARENT = {1: 0, 8: 1, 9: 8, 12: 9, 13: 12, 14: 13, 15: 14, 16: 15, 17: 15, 18: 15, 19: 15,
           20: 9, 21: 20, 22: 21, 23: 22, 24: 23, 25: 23, 26: 23, 27: 23,
           2: 0, 3: 2, 4: 3, 5: 0, 6: 5, 7: 6}
_STAND = dict(spine=(0, 0.06, 1), thighL=(-0.08, 0.03, -1), shinL=(-0.03, -0.02, -1),
              thighR=(0.08, 0.03, -1), shinR=(0.03, -0.02, -1), armL=(-0.3, 0.05, -1), foreL=(-0.08, 0.3, -1),
              armR=(0.3, 0.05, -1), foreR=(0.08, 0.3, -1))


def _rot_between(a, b):
    a = a / np.linalg.norm(a); b = b / np.linalg.norm(b)
    v = np.cross(a, b); c = float(a @ b); s = float(np.linalg.norm(v))
    if s < 1e-9:
        return np.eye(3)
    k = v / s
    K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + s * K + (1 - c) * K @ K


def standing(m, cfg=_STAND):
    """m (player_mesh) with its positions moved from the skating stance to a standing pose."""
    P = np.array(m['positions'], np.float64)
    B = np.array(m['bones']) // 3
    W = np.array(m['weights'], np.float64)

    def joint(a, b):                     # where bones a and b blend
        return P[((B == a) & (W > 0.05)).any(1) & ((B == b) & (W > 0.05)).any(1)].mean(0)

    def own(b):                          # the vertices bone b mostly carries
        return P[((B == b) & (W >= 0.5)).any(1)]

    def top(b):
        q = own(b)
        return q[q[:, 2] > q[:, 2].max() - 0.04].mean(0)

    def unit(v):
        v = np.array(v, float)
        return v / np.linalg.norm(v)

    J = dict(spine=joint(0, 1), neck=top(9), hipL=joint(0, 2), hipR=joint(0, 5), kneeL=joint(2, 3),
             kneeR=joint(5, 6), ankleL=top(4), ankleR=top(7), shL=joint(12, 13), elL=joint(13, 14),
             shR=joint(20, 21), elR=joint(21, 22), gloveL=own(15).mean(0), gloveR=own(23).mean(0))
    T = {0: (np.eye(3), np.zeros(3))}

    def world(b):
        if b not in T:
            T[b] = world(_PARENT[b])     # no turn of its own: moves with its parent
        return T[b]

    def turn(b, R, j):                   # bone b turned by R (in its parent's frame) about rest point j
        Rp, tp = world(_PARENT[b])
        T[b] = (Rp @ R, Rp @ (j - R @ j) + tp)

    def aim(b, j, frm, to):              # turn b about j so that frm points along world direction to
        Rp, _ = world(_PARENT[b])
        turn(b, _rot_between(frm - j, Rp.T @ unit(to)), j)

    aim(1, J['spine'], J['neck'], cfg['spine'])
    Rp, _ = world(1)                     # square the shoulders (the stance rolls them towards the stick)
    d = Rp @ (J['shR'] - J['shL'])
    turn(8, Rp.T @ _rot_between(d, np.array([d[0], 0.0, 0.0])) @ Rp, joint(1, 8))
    for s, th, sh, sk in (('L', 2, 3, 4), ('R', 5, 6, 7)):
        aim(th, J['hip' + s], J['knee' + s], cfg['thigh' + s])
        aim(sh, J['knee' + s], J['ankle' + s], cfg['shin' + s])
        turn(sk, world(sh)[0].T, J['ankle' + s])     # the skate keeps its rest orientation: flat
    for s, up, fore in (('L', 13, 14), ('R', 21, 22)):
        aim(up, J['sh' + s], J['el' + s], cfg['arm' + s])
        aim(fore, J['el' + s], J['glove' + s], cfg['fore' + s])
    R = np.stack([world(b)[0] if b in _PARENT else np.eye(3) for b in range(28)])
    t = np.stack([world(b)[1] if b in _PARENT else np.zeros(3) for b in range(28)])
    out = np.zeros_like(P)
    for k in range(4):
        bi = B[:, k]
        out += W[:, k, None] * (np.einsum('nij,nj->ni', R[bi], P) + t[bi])
    return dict(m, positions=np.round(out, 5).tolist())


# The head: a player's head model (Heads/HeadsNew.cmn, under the name key) is also his helmet: its
# phair (the shell) and ppads (ear pieces) take the team's helmet texture HE<art><h|a>A; the rest (pface,
# sternum = neck, pteeth, pmouth) his face texture (Heads/FacesComp.cmn), which the preview leaves out:
# a plain head under the helmet. It is stored upright in its own frame, facing -y; the body faces +y,
# so the preview turns it round and sits its neck in the collar.
HEAD = ('Adam', 'Oates')
HEAD_PARTS = {'phair': 'helmet', 'ppads': 'helmet', 'sternum': 'head', 'pface': 'head',
              'pteeth': 'head', 'pmouth': 'head'}


def _head_entry(fname, first, last):
    import hitzdata
    import lzss
    buf = open(os.path.join(logos.XBOX, 'Heads', fname), 'rb').read()
    ents = {h: (o, u, p) for h, o, u, p in lzss.entries(buf, 'little')}
    e = ents.get(hitzdata.name_key(first, last))
    if not e:
        return None
    o, u, p = e
    return lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]


def figure():
    """the preview's skater: the standing body (player_mesh, standing) and a head wearing the helmet,
    as {positions (z up), uvs, parts: {material: triangles}}; head parts named by HEAD_PARTS."""
    import tempfile
    body = standing(player_mesh())
    P = np.array(body['positions']); U = list(body['uvs'])
    parts = dict(body['parts'])
    d = _head_entry('HeadsNew.cmn', *HEAD)
    if d:
        with tempfile.NamedTemporaryFile(suffix='.pck', delete=False) as fh:
            fh.write(d)
        try:
            head = player_mesh(fh.name)
        finally:
            os.unlink(fh.name)
        H = np.array(head['positions']) * [-1, -1, 1]            # turned round to face +y
        jer = sorted({i for t in body['parts']['pjersey'] for i in t})
        collar = P[jer][P[jer][:, 2] > P[jer][:, 2].max() - 0.05]
        neck = sorted({i for t in head['parts'].get('sternum', []) for i in t}) or range(len(H))
        lift = collar[:, 2].max() - 0.075 - H[neck][:, 2].min()   # the neck's flare inside the collar
        H += [collar[:, 0].mean() - H[neck][:, 0].mean(), collar[:, 1].mean() - H[neck][:, 1].mean(), lift]
        base, mid = len(P), H.mean(0)
        for k, tris in head['parts'].items():
            T = np.array(tris)
            a, b, c = H[T[:, 0]], H[T[:, 1]], H[T[:, 2]]
            out = np.einsum('ij,ij->i', np.cross(b - a, c - a), (a + b + c) / 3 - mid) < 0
            T[out] = T[out][:, [1, 0, 2]]                         # wound outwards (the strips mix them)
            parts.setdefault(HEAD_PARTS.get(k, k), []).extend((T + base).tolist())
        P = np.vstack([P, H]); U += head['uvs']
    return dict(positions=np.round(P, 5).tolist(), uvs=U, parts=parts)
