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
import re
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
    """(sheet 512x512, back 256x256) float arrays, 1 = flat white cloth: the Studio's own base
    (data/base/, made by make_base.py and refined by hand); without it, the old median of every team's
    white, cached as PNG"""
    own = [os.path.join(HERE, 'data', 'base', f) for f in ('uniform_base.png', 'uniform_base_back.png')]
    if all(os.path.exists(f) for f in own):
        return tuple(np.asarray(Image.open(f).convert('L'), np.float32) / 255 / WHITE for f in own)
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


def _box(a, r):
    """a box blur, radius r (cumulative sums; edges repeated)"""
    c = np.cumsum(np.pad(a, ((r + 1, r), (0, 0)), mode='edge'), 0)
    a = (c[2 * r + 1:] - c[:-2 * r - 1]) / (2 * r + 1)
    c = np.cumsum(np.pad(a, ((0, 0), (r + 1, r)), mode='edge'), 1)
    return (c[:, 2 * r + 1:] - c[:, :-2 * r - 1]) / (2 * r + 1)


WEAVE_CAP = 0.11


class Paint:
    """flat colours painted over the white base. The base's broad shading (the folds: it blurred) multiplies
    the colour; its fine detail (the weave and vent holes) is added at the same strength on every colour,
    times `weave` -- as the game's own sheets (measured on 37: about +-7.5 levels on light and dark cloth
    alike; a plain multiply let it fade with the colour, to +-1 on navy)"""
    def __init__(self, shade, weave=1.0):
        self.sh = shade
        self.folds = _box(_box(shade, 4), 4)
        self.weave = float(weave)
        self.c = np.ones(shade.shape + (3,), np.float32)
        H, W = shade.shape
        self.yy, self.xx = np.mgrid[0:H, 0:W].astype(np.float32)

    def rect(self, x0, y0, x1, y1, col):
        if col:
            m = (self.xx >= x0) & (self.xx < x1) & (self.yy >= y0) & (self.yy < y1)
            self.c[m] = rgb(col)

    def blend(self, a, col):
        """col over the sheet where a (0..1, the sheet's shape) covers it"""
        if col:
            self.c = self.c * (1 - a[..., None]) + rgb(col) * a[..., None]

    def line(self, pts, w, col, ss=4):
        """a polyline `w` px wide, anti-aliased (drawn at ss x then box-filtered)"""
        if not col or w <= 0 or len(pts) < 2:
            return
        from PIL import ImageDraw
        H, W = self.sh.shape
        m = Image.new('L', (W * ss, H * ss), 0)
        d = ImageDraw.Draw(m)
        q = [(x * ss, y * ss) for x, y in pts]
        d.line(q, fill=255, width=max(1, int(round(w * ss))), joint='curve')
        r = w * ss / 2
        for x, y in (q[0], q[-1]):
            d.ellipse((x - r, y - r, x + r, y + r), fill=255)
        a = np.asarray(m.resize((W, H), Image.BOX), np.float32)[..., None] / 255
        self.c = self.c * (1 - a) + rgb(col) * a

    def out(self):
        # the detail softly capped near the weave's own size (99% of the chest's within +-0.10): the sheet's
        # region edges (pants, gloves, the never-drawn blocks: up to +-0.47) are not cloth
        detail = WEAVE_CAP * np.tanh((self.sh - self.folds) / WEAVE_CAP)
        return np.clip(self.c * self.folds[..., None] + self.weave * detail[..., None], 0, 1)


# Stripe styles, in the sheet's own pixels (the original artists painted the sheet flat, so it is
# edited flat): each a list of (width px, colour role) stacked from the hem's bottom edge upward,
# and from the sleeve's cuff side toward the shoulder; 'rest' runs to the end (the shoulder / the
# jersey's bottom). Roles: body, c2 (main stripe), c3 (accent), c4 (second accent).
STYLES = {
    'none':    dict(hem=[], sleeve=[]),
    'trim':    dict(hem=[(12, 'c2')], sleeve=[(8, 'c2')]),                   # a hem band and a cuff band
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
DEFAULTS = dict(style='classic', body='#F4F4F4', c2='#1F3F7A', c3='#F4F4F4', c4='#C8102E', collar='',
                pants='#1F1F1F', gloves='', socks='', helmet='', glove_cuff='', glove_fingers='',
                sock_stripes=None,
                num_fill='', num_in='', num_out='', name_fill='', name_out='',
                hem_y=500, hem_scale=1.0, sleeve_x=26, sleeve_scale=1.0, sleeve_top=128, sock_y=60, sock_scale=1.0,
                crest_x=256, crest_y=378, crest_w=100, crest_on=True, crest_img='',
                shoulder_on=False, shoulder_img='', shoulder_x=140, shoulder_y=263, shoulder_w=34,
                hem_stripes=None, sleeve_stripes=None,
                side_on=False, side_col='', side_w=22, side_back=14, side_top=322, side_arm=0,
                collar_in='', collar_in_w=4, tab_on=False, tab_col='', collar_nhl=False, font='', weave=1.4,
                num_font='', name_font='', num_in_w=3, num_out_w=3, num_size=100, num_width=100,
                name_out_w=2, name_size=100, name_width=100,
                pant_stripes=None, pant_x=63, waist_y=434,
                pant_img='', pant_img_x=63, pant_img_y=96, pant_img_w=48, pant_img_rot=0, pant_img_col='',
                pant_img_aspect=1.0, pant_img_flip=False,
                sleeve_tilt=0, sleeve_hi=308, sleeve_slant='wave')
# (the shoulder zone's settings, zone_*: ZONE_DEFAULTS, added below)
# sleeve_tilt: the sleeve bands cut on a slant around the arm (the Predators'): a sleeve's rows run once
# around the arm (back ~208, outside ~250, front ~283, underarm ~308, the back again past ~340), so a
# tilted cut is a wave across them, every band edge moved sleeve_tilt * cos(row from sleeve_hi) px up
# the arm: highest at row sleeve_hi, lowest opposite. Edges at the cuff (x 0) or the shoulder stay put.
# (Measured on the skater, 2026-12-06: the rows run evenly around the arm, ~2.3 degrees a row, its radius
# ~26 px, so the wave is a flat cut through the arm.) sleeve_slant 'straight': straight lines instead of
# the wave: the edge peaks at row sleeve_hi (+sleeve_tilt) and falls evenly both ways around the arm to
# the opposite side (-sleeve_tilt): a V on the sheet.
# Team colours: body, c2, c3, c4 (the Jersey tab's Colours). Every other colour may name one of them
# instead of a hex (pants='c2'): it follows that colour (_full resolves them before painting).
TEAM_ROLES = ('body', 'c2', 'c3', 'c4')
COLOUR_KEYS = ('collar', 'collar_in', 'tab_col', 'zone_col', 'zone_line', 'pants', 'gloves', 'glove_cuff', 'glove_fingers', 'socks', 'helmet',
               'num_fill', 'num_in', 'num_out', 'name_fill', 'name_out', 'side_col',
               'pant_img_col')
# pant_img: a picture on the side of the pants ('' none, 'logo' the team's logo, else as crest_img), centred
# (pant_img_x, pant_img_y) on the shell, pant_img_w its longest side, turned pant_img_rot degrees
# (anticlockwise), pant_img_col: one colour for all of it ('' its own colours). Both legs share the shell,
# so the other leg shows it mirrored (both facing the same way along the body).
# Pants (measured on the skater, each texel's facing in its leg's frame): the shell `ppants` x 0..126,
# y 0..192, both legs sharing it: across, the back at x 0, the outside ~x 54..72 (the pose: 63 between),
# the front at 126, y down the leg. Above it the waist piece (`cooperalls`, x 384..512, y 344..512, mostly
# under the jersey) turned a quarter: the legs side by side across, around the leg down the sheet (back
# ~352, outside ~428..440, front ~480) at twice the texels per centimetre. pant_stripes: [(width px,
# colour)] across the side of the leg, centred on pant_x (the first toward the back), carried on the
# waist piece as bands centred on waist_y at twice the width.
# weave: how strongly the cloth's weave and vent holes show (Paint; 1 = the game's own strength)
# font: the <art> (logos.SLOT_ART, or a national team) whose digits and name letters the numbers borrow,
# '' = the team's own. The game reads each glyph's box from the team's own table (FONT, beside the
# pixels), so a borrowed glyph is redrawn into that box: its height, the box's width (font_refit).
# hem_stripes / sleeve_stripes: the template's own [(width px or 'rest', colour role or '#hex')], none =
# its style's (a style is only a preset of the two lists).
# Side panels (measured on the skater: the front column's edges x 128 / 384 are the side seams; the
# armpit is about y 330 on them; the back texture runs 1:1 across, its row 512 - y; a sleeve's underarm is
# rows ~288..336, centred 308, its shoulder end x 128 / 384): side_w px of the front from the seam,
# side_back px of the back, from side_top down to the hem, and side_arm px along the underarm from the
# shoulder toward the cuff.
SIDE_ARM_Y = 308
NECK_X = 256
# crest_img / shoulder_img: 'nhl:<variant>' one of the NHL's versions of the logo (nhl_list), or a picture
# from the team's own art (art_list; '' = the team's logo, its
# light or dark version by the cloth under it). Shoulder patches as the game's own were placed (tor_h,
# can_h, wsh_h ...): one each end of the shoulder band, centred (shoulder_x, shoulder_y) and mirrored
# at 512 - x, each turned a quarter so its top points at the neck (on the model +x at the left patch,
# -x at the right: the left turned clockwise, the right anticlockwise; not mirrored)
SHOULDER_X = 128                       # a sleeve's shoulder edge (from its cuff edge)
# sleeve_top: where a sleeve's 'rest' band (the block style's) stops on its way to the shoulder (sheet
# px from the cuff; SHOULDER_X = all the way): above it the sleeve is the jersey's colour
# the name-and-number back (256x256) is upside down like the sheet's back: a front row y is its 512 - y
# (the originals: det_a's front white band rows 456..488, its back's 28..56)


def _full(t):
    """a template with its defaults, colours that follow a team colour resolved to it"""
    t = {**DEFAULTS, **migrate(t)}
    for k in COLOUR_KEYS:
        if t.get(k) in TEAM_ROLES:
            t[k] = t[t[k]] or t['body']
    return t


def _role(t, role):
    if role == 'none':                  # a stripe with no colour: it keeps its width, what's under shows
        return ''
    if role.startswith('#'):
        return role
    return t.get(role) or t['body'] if role != 'body' else t['body']


def sock_stripes(t):
    """the sock's stripes, [(width px, colour role or '#hex')] from its top edge (sock_y) down toward
    the ankle: the template's own list, or (none set) the jersey's hem stripes at sock_scale"""
    if t.get('sock_stripes') is not None:
        return [(float(w), c) for w, c in t['sock_stripes']], 1.0
    hem, sleeve = stripe_lists(t)
    sock = [x for x in hem if x[0] != 'rest'] or sleeve
    return [x for x in sock if x[0] != 'rest'], t['sock_scale']


# The gloves (sheet x 0..128, y 424..512): the user's own layout, drawn over the sheet (2026-12-03):
# the fingers' backs at the top left, the cuff a band near the bottom (the last rows, below it, stay the
# hand's colour: the cuff's roll). Everything else on the glove is the hand.
GLOVE = (0, 424, 128, 512)
GLOVE_FINGERS = [(0, 431, 52, 460)]
GLOVE_CUFF = [(0, 492, 125, 508)]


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


def paint_template(t, shade, logo, shoulder=None, pant_pic=None):
    """the 512x512 uniform sheet and the 256x256 back for a template (see DEFAULTS)"""
    t = _full(t)
    hem_l, sleeve_l = stripe_lists(t)
    shade = shade.copy()
    for x0, y0, x1, y1 in GLOVE_CUFF:        # the game's glove has its maker's marks there: plain cloth (each
        row = np.median(shade[y0:y1, x0:x1], 1, keepdims=True)      # row's median, at the cloth's brightness)
        shade[y0:y1, x0:x1] = row * (0.92 / row.mean())
    p = Paint(shade, t['weave'])
    p.rect(0, 0, 512, 512, t['body'])
    zone_paint(p, t)                                        # the shoulders and arms
    side_panels(p, t)                                       # under the hem stripes and sleeve bands
    for a, b, col in hem_bands(t, hem_l):
        p.rect(128, a, 384, b, col)                         # front
        p.rect(128, 512 - b, 384, 512 - a, col)             # back, upside down
    top = max(min(float(t['sleeve_top']), SHOULDER_X), t['sleeve_x'])
    for a, b, col in _stack(t, sleeve_l, t['sleeve_x'], t['sleeve_scale'], top):
        sleeve_band(p, t, a, b, col)
    zone_flare(p, t)                                        # cut into the sleeve bands
    collar_paint(p, t)
    p.rect(0, 0, 128, 192, t['pants'])
    p.rect(384, 344, 512, 512, t['pants'])
    pant_stripes(p, t)
    hand = t['gloves'] or t['pants']
    p.rect(*GLOVE, hand)
    for r in GLOVE_CUFF:
        p.rect(*r, t['glove_cuff'] or hand)
    for r in GLOVE_FINGERS:
        p.rect(*r, t['glove_fingers'] or hand)
    p.rect(384, 0, 512, 128, t['socks'] or t['body'])
    items, scale = sock_stripes(t)
    for a, b, col in _stack(t, items, t['sock_y'], scale, 128):
        p.rect(384, a, 512, min(b, 128), col)
    img = p.out()
    if logo is not None and t['crest_on']:
        img = print_logo(img, logo, t['crest_x'], t['crest_y'], t['crest_w'], shade)
    if shoulder is not None and t['shoulder_on']:
        img = print_patch(img, shoulder, t['shoulder_x'], t['shoulder_y'], t['shoulder_w'], -90, shade)
        img = print_patch(img, shoulder, 512 - t['shoulder_x'], t['shoulder_y'], t['shoulder_w'], 90, shade)
    if pant_pic is not None:
        img = print_pant(img, pant_pic, t, shade)
    if t['collar_nhl'] and nhl_shield() is not None:
        img = _print(img, logos._fit(nhl_shield(), NHL_W, NHL_W), 512, NHL_Y, shade, 0.95)
    return img


# The shell's texels are wider around the leg than down it (measured on the skater, each triangle's 3D size
# per texel: ~2.2x on the side of the leg, x 48..80; 1.5..3.5 elsewhere): a picture squeezed across by this
# much shows in its own proportions there. pant_img_aspect: the user's correction on top (1 = true shape).
PANT_ASPECT = 2.2


def print_pant(img, pic, t, shade, strength=0.95):
    """the pants' picture, kept on the shell (x 0..128, y 0..192)"""
    w = max(4, int(t['pant_img_w']))
    lg = logos._fit(pic, w, w).convert('RGBA')
    if t['pant_img_col']:
        a = lg.getchannel('A')
        lg = Image.new('RGBA', lg.size, t['pant_img_col'])
        lg.putalpha(a)
    if t['pant_img_flip']:              # left-right: the sheet runs from the back of the leg (x 0) to the front
        lg = lg.transpose(Image.FLIP_LEFT_RIGHT)
    lg = lg.rotate(t['pant_img_rot'], resample=Image.BICUBIC, expand=True)
    lg = lg.resize((max(1, round(lg.width * float(t['pant_img_aspect']) / PANT_ASPECT)), lg.height), Image.LANCZOS)
    canvas = Image.new('RGBA', (img.shape[1], img.shape[0]))
    canvas.paste(lg, (int(round(t['pant_img_x'] - lg.width / 2)), int(round(t['pant_img_y'] - lg.height / 2))))   # may hang off the edge
    c = np.asarray(canvas, np.float32) / 255
    c[192:, :, 3] = 0
    c[:, 128:, 3] = 0
    a = c[..., 3:] * strength
    printed = c[..., :3] * (0.3 + 0.7 * np.clip(shade, 0, 1.1)[..., None])
    return np.clip(img * (1 - a) + printed * a, 0, 1)


# The collar (measured on the skater, 2026-12-06): the strip's rows 129..144 lie flat around the neck,
# row 129 against the neck (the inner edge), 144 the outer; along it x 389 is the back of the neck and
# ~511 the front, both halves sharing it mirrored (the game's own Columbus collar: red inside, navy out).
# collar_in: a band collar_in_w rows wide along the inner edge ('' none). The neck's V on the front runs
# from (221, 288) / (291, 288) down to its tip (256, 300), where the collar's outer edge (row 144) meets
# it. tab_on: the modern collar's insert, part of the collar at its front, in tab_col ('' the jersey's):
# TAB_TOP px around the neck at the neck edge, TAB_BOT at the outer edge, both the collar's colours
# stopping at it. collar_nhl: the NHL's shield on it, centred on the front (the strip's x 512, each half
# showing its half, mirrored) at row NHL_Y, NHL_W px (the league's own silver and black, assets.nhle.com
# NHL_light.svg). The sizes were set by the user in the Studio (2026-12-06), the same on every jersey.
COLLAR_Y0, COLLAR_Y1 = 129, 144
TAB_TOP, TAB_BOT = 16, 24
NHL_Y, NHL_W = 137, 12


def collar_paint(p, t):
    col = t['collar'] or t['c2']
    p.rect(384, 128, 512, 160, col)
    if t['collar_in'] and t['collar_in_w'] > 0:
        p.rect(384, 128, 512, COLLAR_Y0 + float(t['collar_in_w']), t['collar_in'])
    if t['tab_on']:                                      # over both its colours
        top, bot = float(TAB_TOP), float(TAB_BOT)
        px, py = p.xx + 0.5, p.yy + 0.5
        d = np.clip((py - COLLAR_Y0) / (COLLAR_Y1 - COLLAR_Y0), 0, 1)     # 0 at the neck edge, 1 at the outer edge
        half = (top + (bot - top) * d) / 2                                 # x 512: the front centre
        cov = np.clip(half - (512 - px) + 0.5, 0, 1) * (p.xx >= 384) * (p.yy >= 128) * (p.yy < 160)
        p.blend(cov.astype(np.float32), t['tab_col'] or t['body'])


_SHIELD = []


def nhl_shield():
    """the NHL's shield (RGBA), or None (offline)"""
    if not _SHIELD:
        try:
            _SHIELD.append(logos.source_logo(svg=logos.nhl_svg('NHL', 'light'), width=400))
        except Exception:       # noqa: BLE001
            _SHIELD.append(None)
    return _SHIELD[0]


def paint_template_back(t, shade):
    t = _full(t)
    p = Paint(shade, t['weave'])
    p.rect(0, 0, 256, 256, t['body'])
    if t['side_on'] and t['side_back'] > 0:              # the panels wrap past the seams: the back's edges
        col, bw = _role(t, t['side_col'] or 'c2'), t['side_back']
        p.rect(0, 0, bw, 512 - t['side_top'], col)
        p.rect(256 - bw, 0, 256, 512 - t['side_top'], col)
    for a, b, col in hem_bands(t, stripe_lists(t)[0]):  # over the panels
        p.rect(0, 512 - b, 256, 512 - a, col)
    zone_back_paint(p, t)
    return p.out()


def stripe_lists(t):
    """(hem, sleeve) stripe lists: the template's own, else its style's"""
    st = STYLES.get(t.get('style'), STYLES['none'])
    fix = lambda L: [(w if w == 'rest' else float(w), c) for w, c in L]
    hem = t.get('hem_stripes')
    sleeve = t.get('sleeve_stripes')
    return (fix(hem) if hem is not None else st['hem']), (fix(sleeve) if sleeve is not None else st['sleeve'])


def hem_bands(t, hem):
    """[(y0, y1, colour)] of the hem stripes on the front: stacked up from hem_y; a leading 'rest' is a
    band from the bottom edge up to hem_y (the block style)"""
    if not hem:
        return []
    if hem[0][0] == 'rest':
        return [(t['hem_y'], 512, _role(t, hem[0][1]))] + _stack(t, hem[1:], t['hem_y'], t['hem_scale'], 288)
    return _stack(t, hem, t['hem_y'], t['hem_scale'], 288)


def side_panels(p, t):
    """the side panels on the sheet: the front's edges from side_top to the bottom edge (the hem stripes
    are drawn over them), and (if side_arm) the underarm of each sleeve"""
    if not t['side_on']:
        return
    col = _role(t, t['side_col'] or 'c2')
    w, top = t['side_w'], t['side_top']
    arm_h = (w + t['side_back']) / 2                     # the underarm band: the panel's whole width
    a0 = max(SHOULDER_X - t['side_arm'], 0)
    for s in (1, -1):                                    # left (from x 128 inward), then right (from 384)
        X = lambda x: x if s == 1 else 512 - x
        def rect(x0, y0, x1, y1, c):
            a, b = sorted((X(x0), X(x1)))
            p.rect(a, y0, b, y1, c)
        rect(128, top, 128 + w, 512, col)
        if t['side_arm'] > 0:
            rect(a0, SIDE_ARM_Y - arm_h, SHOULDER_X, SIDE_ARM_Y + arm_h, col)


SLEEVE_Y0, SLEEVE_Y1 = 188, 346
YOKE_ARM_Y1 = 310                        # the old yoke's arm (yoke_arm) stopped here (migrate)


def _cap_cov(xx, yy, e, y0, y1, r):
    """how much of each pixel the left sleeve's shoulder cap covers: x e..128 (shoulder), rows y0..y1,
    its two corners toward the cuff rounded by r"""
    px, py = xx + 0.5, yy + 0.5
    cov = np.clip(np.minimum(np.minimum(px - e, SHOULDER_X - px), np.minimum(py - y0, y1 - py)) + 0.5, 0, 1)
    r = max(0.0, min(r, SHOULDER_X - e, (y1 - y0) / 2))
    if r > 0:
        cx = e + r
        for cy, beyond in ((y0 + r, py < y0 + r), (y1 - r, py > y1 - r)):
            corner = (px < cx) & beyond
            cov = np.where(corner, np.minimum(cov, np.clip(r - np.hypot(px - cx, py - cy) + 0.5, 0, 1)), cov)
    return cov.astype(np.float32)


SLEEVE_TURN = SLEEVE_Y1 - SLEEVE_Y0      # rows once around the arm


def sleeve_band(p, t, a, b, col):
    """one sleeve band, x a..b from the cuff, on both sleeves; slanted by sleeve_tilt (see DEFAULTS)"""
    tilt = float(t.get('sleeve_tilt') or 0)
    if not col:
        return
    if tilt == 0:
        p.rect(a, SLEEVE_Y0, b, SLEEVE_Y1, col)               # left sleeve: cuff at x 0
        p.rect(512 - b, SLEEVE_Y0, 512 - a, SLEEVE_Y1, col)   # right sleeve: cuff at x 512
        return
    rows = (p.yy >= SLEEVE_Y0) & (p.yy < SLEEVE_Y1)
    turn = (p.yy + 0.5 - float(t['sleeve_hi'])) / SLEEVE_TURN
    if t.get('sleeve_slant') == 'straight':
        off = tilt * (1 - 4 * np.abs((turn + 0.5) % 1.0 - 0.5))   # +tilt at sleeve_hi, -tilt opposite
    else:
        off = tilt * np.cos(2 * np.pi * turn)
    A = a + off if a > 0 else np.full_like(off, a)
    B = b + off if b < SHOULDER_X else np.full_like(off, b)
    for xx in (p.xx, 511 - p.xx):
        px = xx + 0.5
        cov = np.clip(np.minimum(px - A, B - px) + 0.5, 0, 1) * rows * (xx < SHOULDER_X)
        p.blend(cov.astype(np.float32), col)


def _inset_cov(xx, yy, e, edge, r, upper):
    """how much of each pixel the left sleeve's inset covers: x e..128 (shoulder), rows from the sleeve's
    edge to `edge` (upper: 188..edge, else edge..346), the corner at (e, edge) rounded by r"""
    inx = (xx >= e) & (xx < SHOULDER_X)
    iny = (yy >= SLEEVE_Y0) & (yy < edge) if upper else (yy >= edge) & (yy < SLEEVE_Y1)
    cov = (inx & iny).astype(np.float32)
    r = max(0.0, min(r, SHOULDER_X - e, (edge - SLEEVE_Y0) if upper else (SLEEVE_Y1 - edge)))
    if r > 0:
        cx, cy = e + r, (edge - r) if upper else (edge + r)
        px, py = xx + 0.5, yy + 0.5
        corner = (px < cx) & ((py > cy) if upper else (py < cy)) & inx & iny
        cov = np.where(corner, np.clip(r - np.hypot(px - cx, py - cy) + 0.5, 0, 1), cov)
    return cov


# ------------------------------------------------------------------ the shoulder zone
# One design for the shoulders and the arms (2026-12-06; it replaced the shoulders' yoke, the stripes down
# the arm and the arm insets, which were three takes on it): a zone over the tops of the shoulders and the
# outside of the arms, its own colour inside (zone_col, '' none), a line and stripes along its edges.
#   zone_chest: its front edge across the chest, 'flat' (row zone_front, dipping zone_curve toward the
#     sides: the old yoke), 'v' (straight from the arm's front edge at the shoulder seam down to the neck's
#     tip at (256, zone_front): the Blue Jackets', the Capitals'), or 'none' (the arms only).
#   On each sleeve: zone_arm px down the arm from the shoulder (128: to the cuff; 0: a cap alone), between
#     rows zone_arm_back and zone_arm_front (a sleeve's rows run once around the arm: back of the arm ~208,
#     top ~245, front ~283, underarm ~308; 188 = the sleeve's edge, all the way round the back), its end
#     toward the cuff rounded by zone_round; zone_end 'flare' instead (the Flyers' cut): past the zone the
#     upper arm is the jersey's colour over the sleeve stripes, the zone flaring into them at the elbow
#     (concave corners, zone_round).
#   The cap: with a flat chest whose edge at the seam (zone_front + zone_curve) runs below the arm's front
#     edge (or zone_arm 0), a cap joins them: sleeve x 100..128, rows 228 down to the chest's edge (the
#     old yoke's cap), its cuff-side corners rounded by zone_round.
#   On the back (the name-and-number back, its row 256 at the shoulders): down to zone_back at the middle;
#     at the sides zone_back_side, 0 = meeting the arm's back edge at the armhole (SEAM_BACK), the curve
#     between following the chest's shape (flat: level in the middle; v: straight).
#   Edges: zone_line (zone_line_w) along the outline, inside it; zone_stripes [[width, colour]] stacked
#     beside it, zone_stripe_side 'out' (outside the zone; the first tucked under the line) or 'in'.
#     zone_edges 'both': all round (the chest, the arm, its end, the back); 'front': the chest and the
#     arm's front edge only. zone_chest_stripes: the stripes across the chest too (else the line alone).
# Measured on the skater (2026-12-06): a sleeve's row r at the shoulder seam is the front's row r (rows
# ~245..300); on the back the armhole runs from the shoulder top (sleeve row 245 = the back's row 244.4)
# down to the armpit (sleeve rows 188 / 346 = the back's 191.7).
SEAM_BACK = ((188.0, 215.9, 233.0, 245.3), (191.7, 215.0, 232.0, 244.4))
CAP_X, CAP_TOP = 100.0, 228.0
ZONE_DEFAULTS = dict(zone_on=False, zone_col='', zone_chest='flat', zone_front=300, zone_curve=0, zone_arm=0,
                     zone_arm_front=290, zone_arm_back=228, zone_end='round', zone_round=0, zone_back=31,
                     zone_back_side=0, zone_line='', zone_line_w=4, zone_stripes=None, zone_stripe_side='out',
                     zone_edges='both', zone_chest_stripes=True)


def seam_back(row):
    """the back's (BAK) row where a sleeve's row meets it at the armhole"""
    return float(np.interp(row, *SEAM_BACK))


def zone_back_depth(t):
    """(middle, sides): how far the zone runs down the back from its row 256"""
    side = float(t['zone_back_side'])
    if side <= 0:
        side = 256 - seam_back(float(t['zone_arm_back']) if t['zone_arm'] > 0 else CAP_TOP)
    return float(t['zone_back']), side


def _zone_bands(t, lw, tuck):
    """the stripes beside the outline: [(d0, d1, colour)], d px from the outline, + outward"""
    out, pos, res = t['zone_stripe_side'] != 'in', 0.0, []
    for i, (w, c) in enumerate(t.get('zone_stripes') or []):
        w, ext = float(w), (lw / 2 if i == 0 and tuck else 0.0)
        res.append((pos - ext, pos + w, _role(t, c)) if out else (-lw - pos - w, -lw - pos + ext, _role(t, c)))
        pos += w
    return res, out


def _zone_edges(p, t, pieces, fill, line, lw):
    """paint the zone's pieces [(piece, stripes too, line too)]: a piece is cov(d) (the piece grown by d px,
    0..1) or ('lines', f(d0, d1, colour), cov) drawn as lines. Every piece's outside stripes, then each
    one's line and fill, then the inside stripes (the old features' order, kept so they paint the same)"""
    bands, out = _zone_bands(t, lw, tuck=not fill)
    ring = lambda cov, a, b: np.clip(cov(b) - cov(a), 0, 1).astype(np.float32)

    def stripes():
        for piece, with_stripes, _ in pieces:
            for a, b, col in bands if with_stripes else []:
                if not col:                              # 'none': a gap
                    continue
                if callable(piece):
                    p.blend(ring(piece, a, b), col)
                else:
                    piece[1](a, b, col)
    if out or not fill:
        stripes()
    for piece, _, with_line in pieces:
        w = lw if with_line else 0.0
        if not callable(piece):
            if fill:
                p.blend(piece[2](-w), fill)
            if w:
                piece[1](-w, 0.0, line)
        elif fill:
            if w:
                p.blend(piece(0.0), line)
            p.blend(piece(-w), fill)
        elif w:
            p.blend(ring(piece, -w, 0.0), line)
    if fill and not out:
        stripes()


def _union(*covs):
    covs = [c for c in covs if c is not None]
    return (lambda d: np.maximum.reduce([c(d) for c in covs])) if covs else None


def zone_paint(p, t):
    """the zone on the sheet: the arms and the chest (the stripes and the line along them; see
    ZONE_DEFAULTS). Under the side panels, the hem stripes and the sleeve stripes."""
    if not t['zone_on']:
        return
    fill = t['zone_col']
    line = _role(t, t['zone_line']) if t['zone_line'] and t['zone_line_w'] > 0 else ''
    lw = float(t['zone_line_w']) if line else 0.0
    both, r = t['zone_edges'] != 'front', float(t['zone_round'])
    L, back, front = float(t['zone_arm']), float(t['zone_arm_back']), float(t['zone_arm_front'])
    flare = t['zone_end'] == 'flare'
    yf, curve = max(228.0, float(t['zone_front'])), float(t['zone_curve'])
    chest, seam = t['zone_chest'], yf + curve
    rows = (p.yy >= SLEEVE_Y0) & (p.yy < SLEEVE_Y1)
    pieces = []
    for xx in (p.xx, 511 - p.xx):                        # the left sleeve (cuff at x 0), then the right
        def cap(e, y0, y1, rr, grow_all, xx=xx):
            if y1 <= y0:
                return None
            if grow_all:
                return lambda d: _cap_cov(xx, p.yy, e - d, y0 - d, y1 + d, max(rr + d, 0.0)) * rows
            return lambda d: _cap_cov(xx, p.yy, e, y0, y1 + d, rr) * rows
        arm = cap(SHOULDER_X - L, back, front, 0.0 if flare else r, both) if L > 0 else None
        join = None
        if chest == 'flat' and (L <= 0 or seam > front):
            join = cap(CAP_X, CAP_TOP, min(seam, SLEEVE_Y1), r, both)
        cov = _union(arm, join)
        if cov is not None:
            pieces.append((cov, not flare, not flare))
    px, py = p.xx + 0.5, p.yy + 0.5
    front_m = (p.xx >= 128) & (p.xx < 384) & (p.yy >= 228)
    stripes_too = bool(t['zone_chest_stripes'])
    if chest == 'flat' and yf > 228:
        edge = yf + curve * ((px - NECK_X) / 128) ** 2
        pieces.append((lambda d: (np.clip(edge + d - py + 0.5, 0, 1) * front_m).astype(np.float32), stripes_too, True))
    elif chest == 'v':
        tip = float(t['zone_front'])
        vb = front + (tip - front) * (1 - np.abs(px - NECK_X) / 128)

        def lines(a, b, col):                            # a band d a..b beside the V, drawn as lines
            m = (a + b) / 2
            for x in (SHOULDER_X, 512 - SHOULDER_X):
                p.line([(x, front + m), (NECK_X, tip + m)], b - a, col)
        vfill = lambda d: (np.clip(vb + d - py + 0.5, 0, 1) * front_m).astype(np.float32)
        pieces.append((('lines', lines, vfill), stripes_too, True))
    _zone_edges(p, t, pieces, fill, line, lw)


def zone_flare(p, t):
    """zone_end 'flare': the upper arm past the zone, shoulder to its end, back in the jersey's colour over
    the sleeve stripes, the corners at the zone's end concave (zone_round), the line along the cut"""
    if not (t['zone_on'] and t['zone_end'] == 'flare' and t['zone_arm'] > 0):
        return
    line = _role(t, t['zone_line']) if t['zone_line'] and t['zone_line_w'] > 0 else ''
    e, r = SHOULDER_X - float(t['zone_arm']), float(t['zone_round'])
    lw = float(t['zone_line_w']) if line else 0.0
    for xx in (p.xx, 511 - p.xx):
        for upper, edge in ((True, float(t['zone_arm_back'])), (False, float(t['zone_arm_front']))):
            if lw > 0:
                p.blend(_inset_cov(xx, p.yy, e, edge, r, upper), line)
                p.blend(_inset_cov(xx, p.yy, e + lw, edge - lw if upper else edge + lw, max(r - lw, 0), upper), t['body'])
            else:
                p.blend(_inset_cov(xx, p.yy, e, edge, r, upper), t['body'])


def zone_back_paint(p, t):
    """the zone on the name-and-number back: from its row 256 down to the curve zone_back_depth gives"""
    if not t['zone_on']:
        return
    fill = t['zone_col']
    both = t['zone_edges'] != 'front'
    line = _role(t, t['zone_line']) if both and t['zone_line'] and t['zone_line_w'] > 0 else ''
    lw = float(t['zone_line_w']) if line else 0.0
    if not fill and not (both and (lw or t.get('zone_stripes'))):
        return
    mid, side = zone_back_depth(t)
    u = np.abs(p.xx + 0.5 - 128) / 128
    depth = mid + (side - mid) * (u if t['zone_chest'] == 'v' else u * u)
    edge, py = 256 - depth, p.yy + 0.5
    cov = lambda d: np.clip(py - (edge - d) + 0.5, 0, 1).astype(np.float32)
    if not both:
        if fill:
            p.blend(cov(0.0), fill)
        return
    _zone_edges(p, t, [(cov, True, True)], fill, line, lw)


# the settings the zone replaced, as they were (for migrate)
OLD_ZONE = dict(yoke='', yoke_front=300, yoke_back=18, yoke_arm=0, yoke_line='', yoke_line_w=4, yoke_round=0,
                yoke_curve=0, arm_on=False, arm_line='', arm_line_w=4, arm_y=280, arm_stripe='', arm_stripe_w=16,
                arm_stripes=None, arm_chest_all=False, arm_chest=True, arm_vy=298, arm_side='in',
                inset_on=False, inset_col='', inset_elbow=60, inset_top=236, inset_bot=290, inset_r=22,
                inset_line='', inset_line_w=5)


def migrate(t):
    """a template saved before the shoulder zone (yoke_*, arm_*, inset_*) in the zone's settings (it paints
    the same); anything else is returned as it is"""
    if not any(k in t for k in OLD_ZONE):
        return t
    o = {**OLD_ZONE, **{k: t[k] for k in OLD_ZONE if k in t}}
    n = {k: v for k, v in t.items() if k not in OLD_ZONE}
    if 'zone_on' in t:                                   # already moved over; the old keys were left behind
        return n
    res = lambda c: _role(_full(n), c) if c else ''
    z = dict(ZONE_DEFAULTS)
    arm = [(float(w), c) for w, c in o['arm_stripes']] if o['arm_stripes'] is not None else (
        [(float(o['arm_stripe_w']), o['arm_stripe'])] if o['arm_stripe'] and o['arm_stripe_w'] > 0 else [])
    if o['yoke']:
        z.update(zone_on=True, zone_col=o['yoke'], zone_chest='flat', zone_front=max(228, o['yoke_front']),
                 zone_curve=o['yoke_curve'], zone_line=o['yoke_line'], zone_line_w=o['yoke_line_w'],
                 zone_round=o['yoke_round'], zone_back=o['yoke_back'], zone_back_side=o['yoke_back'],
                 zone_edges='both', zone_arm=0)
        if o['yoke_arm']:
            z.update(zone_arm=o['yoke_arm'], zone_arm_back=SLEEVE_Y0, zone_arm_front=YOKE_ARM_Y1)
        if o['arm_on']:                                  # a band down the arm in the yoke's colour (Winnipeg)
            ok = (o['arm_line_w'] <= 0 and len(arm) == 1 and o['arm_side'] == 'out' and not o['yoke_arm']
                  and res(arm[0][1]).upper() == res(o['yoke']).upper())
            if not ok:
                raise ValueError('migrate: a yoke with arm stripes that are not a band in its colour')
            z.update(zone_arm=128, zone_arm_back=o['arm_y'] - arm[0][0], zone_arm_front=o['arm_y'])
    elif o['arm_on']:
        lw = float(o['arm_line_w'])
        z.update(zone_on=True, zone_col='', zone_chest='v' if o['arm_chest'] else 'none',
                 zone_front=o['arm_vy'] + lw / 2, zone_arm=128, zone_arm_front=o['arm_y'] + lw / 2,
                 zone_arm_back=SLEEVE_Y0, zone_line=o['arm_line'] or 'c2', zone_line_w=o['arm_line_w'],
                 zone_stripes=[[w, c] for w, c in arm], zone_stripe_side='out' if o['arm_side'] != 'out' else 'in',
                 zone_edges='front', zone_chest_stripes=bool(o['arm_chest_all']), zone_back=0, zone_back_side=0)
    if o['inset_on']:
        if o['inset_col'] not in ('', 'body') or (o['arm_on'] and not o['yoke']):
            raise ValueError('migrate: an arm inset this cannot express')
        lw = float(o['inset_line_w']) if o['inset_line'] else 0.0
        z.update(zone_on=True, zone_end='flare', zone_arm=128 - o['inset_elbow'], zone_arm_back=o['inset_top'],
                 zone_arm_front=o['inset_bot'], zone_round=o['inset_r'])
        if lw:
            if z['zone_col'] and res(o['inset_line']).upper() == res(z['zone_col']).upper() and not z['zone_line']:
                z.update(zone_arm=z['zone_arm'] - lw, zone_arm_back=o['inset_top'] - lw,     # the outline in the
                         zone_arm_front=o['inset_bot'] + lw, zone_round=max(o['inset_r'] - lw, 0))   # zone's colour
            elif not z['zone_line']:
                z.update(zone_line=o['inset_line'], zone_line_w=o['inset_line_w'])
            else:
                raise ValueError('migrate: an arm inset outline beside a shoulder line')
    return {**n, **z}


DEFAULTS.update(ZONE_DEFAULTS)


WAIST_SCALE = 2.0      # the waist piece's texels per the shell's (measured: 0.0027 / 0.0053 units a texel)


def pant_stripes(p, t):
    """the stripes down the side of each leg: vertical on the pant shell, centred on pant_x; on the waist
    piece across, centred on waist_y, twice as wide (its finer texels), kept within it"""
    items = [(float(w), c) for w, c in (t.get('pant_stripes') or []) if w != 'rest']
    if not items:
        return
    total = sum(w for w, _ in items)
    x, y = t['pant_x'] - total / 2, t['waist_y'] - total * WAIST_SCALE / 2
    for w, c in items:
        col = _role(t, c)
        p.rect(max(x, 0), 0, min(x + w, 128), 192, col)
        p.rect(384, max(y, 344), 512, min(y + w * WAIST_SCALE, 512), col)
        x += w
        y += w * WAIST_SCALE


def font_table(name):
    """(picture RGBA, {char: (x0, y0, x1, y1) px}) of a digits / letters texture and its glyph table:
    the bundle entry's FONT chunk (u16 first char, count, height, 0; per glyph 4 floats u0 v0 u1 v1
    and u16 width, advance)"""
    import struct
    import lzss
    if name in _FONTS:
        return _FONTS[name]
    r = texture(name)
    buf, ents = _bundle()
    e = ents.get(_hash(name))
    out = None
    if r is not None and e:
        o, u, p = e
        d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
        i = d.find(b'FONT')
        if i >= 0:
            b = d[i + 8:i + 8 + struct.unpack_from('<I', d, i + 4)[0]]
            first, count = struct.unpack_from('<2H', b, 0)
            H, W = r[0].shape[:2]
            boxes = {}
            for k in range(count):
                u0, v0, u1, v1, w, adv = struct.unpack_from('<4f2H', b, 8 + 20 * k)
                if w:
                    boxes[chr(first + k)] = (round(u0 * W), round(v0 * H), round(u1 * W), round(v1 * H))
            out = (r[0], boxes)
    _FONTS[name] = out
    return out


_FONTS = {}


def font_refit(dst, src):
    """the texture `dst` (e.g. wsh_h09) drawn with the glyphs of `src` (det_h09): each of src's
    glyphs scaled into dst's box for that character; dst's own glyph where src has none"""
    d, s = font_table(dst), font_table(src)
    if d is None or s is None:
        return d[0] if d else None
    out = Image.new('RGBA', (d[0].shape[1], d[0].shape[0]))
    own, theirs = Image.fromarray(d[0]), Image.fromarray(s[0])
    for ch, (x0, y0, x1, y1) in d[1].items():
        if x1 <= x0 or y1 <= y0:
            continue
        if ch in s[1]:
            sx0, sy0, sx1, sy1 = s[1][ch]
            g = theirs.crop((sx0, sy0, sx1, sy1)).resize((x1 - x0, y1 - y0), Image.LANCZOS)
        else:
            g = own.crop((x0, y0, x1, y1))
        out.paste(g, (x0, y0))
    return np.asarray(out)


def font_art(t, art):
    """the <art> whose glyphs a template's numbers use"""
    f = t.get('font') or ''
    return f if f in SHEET_TEAMS else art


def glyphs(t, art, sd, part):
    """the digits ('09') or name letters ('AZ') texture for a template, in its font (uncoloured)"""
    nm = '%s_%s%s' % (art, sd, part)
    fa = font_art(t, art)
    if fa == art:
        r = texture(nm)
        return r[0] if r is not None else None
    return font_refit(nm, '%s_%s%s' % (fa, sd, part))


def font_list():
    """[{art, label}] of the digit styles in the game, by name"""
    names = {a: c for a, c in logos.SLOT_ART.values()}
    names.update(can='Team Canada', cze='Czech Republic', fin='Finland', rus='Russia', swe='Sweden', usa='Team USA',
                 jhk='Hong Kong', jmc='Monte Carlo', la='Los Angeles', nj='New Jersey', tb='Tampa Bay', sj='San Jose',
                 nyi='NY Islanders', nyr='NY Rangers', stl='St. Louis', col='Colorado')
    lab = lambda a: names.get(a, a).replace('_', ' ').title() if a not in ('nyi', 'nyr') else names[a]
    return sorted((dict(art=a, label=lab(a)) for a in SHEET_TEAMS), key=lambda x: x['label'])


def numbers_colours(t):
    t = _full(t)
    light = float(rgb(t['body']) @ W3) > 0.6
    fill = t['num_fill'] or (t['c2'] if light else '#F4F4F4')
    inner = t['num_in'] or (t['c3'] if t['c3'] and t['c3'] != fill else t['body'])
    outer = t['num_out'] or (t['body'] if not light else t['c2'])
    return fill, inner, outer


def name_colours(t):
    """the name bar's letters: (fill, outline); empty ones follow the number's fill and inner outline"""
    t = _full(t)
    fill, inner, _ = numbers_colours(t)
    return t['name_fill'] or fill, t['name_out'] or inner


# ------------------------------------------------------------------ numbers and names drawn from a font
# The game prints a player's number and name from the team's digits (<art>_h09, 512x256) and letters
# (<art>_hAZ, 256x128), each glyph in a fixed box (its FONT table): the box sets the glyph's size on the
# back, so a glyph drawn here fills its box. Their transparency is all or nothing (the game's 1555), so
# a glyph's outer edge is hard; inside it the colours are smoothed (drawn at GLYPH_SS x).
# num_font / name_font: a font file ('b:<file>' one of these, bundled from Google Fonts, OFL; 'm:<file>'
# one of the mod's own, studio/fonts/), '' = the game's glyphs (font: whose, recoloured); name_font ''
# follows the numbers, 'game' keeps the game's letters. Widths in sheet px: num_in_w (the inner outline),
# num_out_w (the outer one), name_out_w; a colour 'none' leaves its outline out. num_size / name_size:
# the glyph's height, % of its box; num_width / name_width: its width, % (squeezed to fit the box).
FONTS_DIR = os.path.join(HERE, 'data', 'fonts')
BUNDLED_FONTS = [                   # (file, label, variable font's axes or None)
    ('Graduate-Regular.ttf', 'Graduate (collegiate block)', None),
    ('Oswald[wght].ttf', 'Oswald Bold', [700]),
    ('Anton-Regular.ttf', 'Anton', None),
    ('BebasNeue-Regular.ttf', 'Bebas Neue', None),
    ('SairaExtraCondensed-Bold.ttf', 'Saira Extra Condensed Bold', None),
    ('SairaCondensed-Bold.ttf', 'Saira Condensed Bold', None),
    ('SairaCondensed-Black.ttf', 'Saira Condensed Black', None),
    ('Teko[wght].ttf', 'Teko SemiBold', [600]),
    ('BigShouldersDisplay[wght].ttf', 'Big Shoulders Display ExtraBold', [800]),
    ('AlfaSlabOne-Regular.ttf', 'Alfa Slab One (slab)', None),
    ('ArchivoBlack-Regular.ttf', 'Archivo Black', None),
    ('BarlowCondensed-Bold.ttf', 'Barlow Condensed Bold', None),
    ('BarlowCondensed-ExtraBold.ttf', 'Barlow Condensed ExtraBold', None),
    ('BarlowCondensed-BoldItalic.ttf', 'Barlow Condensed Bold Italic', None),
    ('ChakraPetch-Bold.ttf', 'Chakra Petch Bold (angular)', None),
    ('BlackOpsOne-Regular.ttf', 'Black Ops One (stencil)', None),
    ('Staatliches-Regular.ttf', 'Staatliches', None),
    ('RussoOne-Regular.ttf', 'Russo One', None),
    ('SquadaOne-Regular.ttf', 'Squada One', None),
    ('Kanit-Bold.ttf', 'Kanit Bold', None),
    ('Kanit-BoldItalic.ttf', 'Kanit Bold Italic', None),
    ('FjallaOne-Regular.ttf', 'Fjalla One', None),
    ('RobotoCondensed[wght].ttf', 'Roboto Condensed Bold', [700]),
]
GLYPH_SS = 4
FONT_EXT = ('.ttf', '.otf')


def mod_fonts_dir(mod):
    return os.path.join(logos._root(mod), 'studio', 'fonts')


def ttf_list(mod):
    """[{id, label}] the fonts a number or name can use: the bundled ones, then the mod's own"""
    out = [dict(id='b:' + f, label=lab, wght=ax[0] if ax else None) for f, lab, ax in BUNDLED_FONTS]
    d = mod_fonts_dir(mod) if mod else ''
    if d and os.path.isdir(d):
        out += [dict(id='m:' + f, label=os.path.splitext(f)[0] + ' (your font)')
                for f in sorted(os.listdir(d)) if f.lower().endswith(FONT_EXT)]
    return out


def ttf_add(mod, name, data):
    """a font file of the user's into the mod (studio/fonts/); its id"""
    from PIL import ImageFont
    import io
    base = re.sub(r'[^A-Za-z0-9 ._()\[\]-]+', '_', os.path.basename(name or 'font.ttf')).strip() or 'font.ttf'
    if not base.lower().endswith(FONT_EXT):
        raise ValueError('a .ttf or .otf font file')
    ImageFont.truetype(io.BytesIO(data), 40)            # it opens as a font
    d = mod_fonts_dir(mod)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, base), 'wb') as f:
        f.write(data)
    return 'm:' + base


def ttf_file(fid, mod):
    """a font id's file path (for the Studio's font previews), or None"""
    kind, _, f = (fid or '').partition(':')
    f = os.path.basename(f)
    if kind == 'b' and any(b[0] == f for b in BUNDLED_FONTS):
        return os.path.join(FONTS_DIR, f)
    if kind == 'm' and mod and f.lower().endswith(FONT_EXT):
        p = os.path.join(mod_fonts_dir(mod), f)
        return p if os.path.isfile(p) else None
    return None


def _ttf(fid, mod, px):
    from PIL import ImageFont
    kind, _, f = fid.partition(':')
    if kind == 'b':
        hit = next((b for b in BUNDLED_FONTS if b[0] == f), None)
        if not hit:
            return None
        font = ImageFont.truetype(os.path.join(FONTS_DIR, f), px)
        if hit[2]:
            try:
                font.set_variation_by_axes(hit[2])
            except Exception:       # noqa: BLE001
                pass
        return font
    if kind == 'm' and mod:
        p = os.path.join(mod_fonts_dir(mod), os.path.basename(f))
        return ImageFont.truetype(p, px) if os.path.exists(p) else None
    return None


def _grow(m, r):
    """m (bool) grown by r px: alternately a square and a cross step (an octagon, near a disc)"""
    for i in range(int(round(r))):
        g = m.copy()
        g[1:] |= m[:-1]; g[:-1] |= m[1:]; g[:, 1:] |= m[:, :-1]; g[:, :-1] |= m[:, 1:]
        if i % 2 == 0:
            g[1:, 1:] |= m[:-1, :-1]; g[:-1, :-1] |= m[1:, 1:]; g[1:, :-1] |= m[:-1, 1:]; g[:-1, 1:] |= m[1:, :-1]
        m = g
    return m


def _ink(font, s):
    from PIL import ImageDraw
    w, h = font.getbbox(s)[2] + 8, font.getbbox(s)[3] + 8
    im = Image.new('L', (max(w, 1), max(h, 1)), 0)
    ImageDraw.Draw(im).text((4, 4), s, font=font, fill=255)
    return np.asarray(im) > 127


def draw_glyphs(shape, boxes, fid, mod, cols, widths, size=100, width=100, ref='0123456789'):
    """a digits / letters texture (RGBA uint8, `shape`) with every glyph of `boxes` drawn from the font
    `fid`: its fill and its outlines (cols: fill, then each outline from the inside out; widths px each,
    a 'none' / '' colour or a width 0 leaves it out), as tall as its box (size %), its width (width %)
    squeezed to fit"""
    SS = GLYPH_SS
    layers = [(c, float(w)) for c, w in zip(cols[1:], widths) if c and c != 'none' and float(w) > 0]
    pad = sum(w for _, w in layers)
    bh = max(y1 - y0 for x0, y0, x1, y1 in boxes.values())
    probe = _ttf(fid, mod, 200)
    if probe is None:
        return None
    m = _ink(probe, ref)
    ys = np.nonzero(m.any(1))[0]
    ref_h = (ys[-1] - ys[0] + 1) if len(ys) else 200
    target = max(bh * size / 100.0 - 2 * pad, 4) * SS
    font = _ttf(fid, mod, max(int(round(200 * target / ref_h)), 4))
    rm = _ink(font, ref)
    rys = np.nonzero(rm.any(1))[0]
    top, bot = (rys[0], rys[-1] + 1) if len(rys) else (0, rm.shape[0])
    out = np.zeros(shape[:2] + (4,), np.float32)
    fill_rgb = rgb(cols[0]) if cols[0] and cols[0] != 'none' else None
    for ch, (x0, y0, x1, y1) in boxes.items():
        bw, bhh = x1 - x0, y1 - y0
        if bw <= 0 or bhh <= 0 or not ch.strip():
            continue
        g = _ink(font, ch)
        xs = np.nonzero(g.any(0))[0]
        if not len(xs):
            continue
        g = g[top:bot, xs[0]:xs[-1] + 1]                 # the glyph, on the reference's line
        gw = g.shape[1] * width / 100.0
        room = (bw - 2 * pad) * SS
        gw = max(1, int(round(min(gw, room))))
        g = np.asarray(Image.fromarray(g.astype(np.uint8) * 255).resize((gw, g.shape[0]), Image.LANCZOS)) > 127
        H, W = bhh * SS, bw * SS
        canvas = np.zeros((H, W), bool)
        oy, ox = int(round((H - g.shape[0]) / 2)), int(round((W - g.shape[1]) / 2))
        sy0, sx0 = max(0, -oy), max(0, -ox)
        gy = g[sy0:sy0 + H - max(oy, 0), sx0:sx0 + W - max(ox, 0)]
        canvas[max(oy, 0):max(oy, 0) + gy.shape[0], max(ox, 0):max(ox, 0) + gy.shape[1]] = gy
        masks, cur = [canvas], canvas
        for _, w in layers:
            cur = _grow(cur, w * SS)
            masks.append(cur)
        col = np.zeros((H, W, 3), np.float32)
        for (c, _), mk in zip(reversed(layers), reversed(masks[1:])):
            col[mk] = rgb(c)
        if fill_rgb is not None:
            col[canvas] = fill_rgb
        cover = masks[-1] if fill_rgb is not None or layers else canvas
        if fill_rgb is None:                              # no fill: a see-through middle
            cover = cover & ~canvas
        cv = cover.reshape(bhh, SS, bw, SS).mean((1, 3))
        cs = (col * cover[..., None]).reshape(bhh, SS, bw, SS, 3).sum((1, 3)) / np.maximum(cover.reshape(bhh, SS, bw, SS).sum((1, 3)), 1)[..., None]
        a = (cv >= 0.5).astype(np.float32)
        out[y0:y1, x0:x1, :3] = cs
        out[y0:y1, x0:x1, 3] = a
    return (np.clip(out, 0, 1) * 255).astype(np.uint8)


def glyph_texture(t, art, sd, part, mod=None):
    """the finished digits ('09') or letters ('AZ') texture of a template: drawn from its font, or the
    game's glyphs recoloured (RGBA uint8), or None"""
    t = _full(t)
    nm = '%s_%s%s' % (art, sd, part)
    if part == '09':
        fid, cols = t['num_font'], numbers_colours(t)
        widths, size, width, ref = (t['num_in_w'], t['num_out_w']), t['num_size'], t['num_width'], '0123456789'
    else:
        fid = t['num_font'] if t['name_font'] == '' else ('' if t['name_font'] == 'game' else t['name_font'])
        cols, widths = name_colours(t), (t['name_out_w'],)
        size, width, ref = t['name_size'], t['name_width'], 'ABCDEFGHIJKLMNOPQRSTUVWXYZ'
    if fid:
        own = font_table(nm)
        if own is not None:
            img = draw_glyphs(own[0].shape, own[1], fid, mod, cols, widths, size, width, ref)
            if img is not None:
                return img
    g = glyphs(t, art, sd, part)
    if g is None:
        r = texture(nm)
        g = r[0] if r is not None else None
    return recolour(g, cols) if g is not None else None


# The helmet (HE<art><h|a>A, 128x128): the shell painted over the original Las Vegas slot's white home
# helmet (no decals): its shell is all but the tan straps and inside and the chin strap along the
# bottom; the shell keeps the helmet's own shading. Empty = the game's own helmet for the slot.
_HELMET = None


def helmet_base():
    global _HELMET
    if _HELMET is None:
        a = texture('HEjmchA')[0][..., :3].astype(np.float32) / 255
        lum = a @ W3
        sat = a.max(-1) - a.min(-1)
        tan = (sat > 0.10) & (a[..., 0] > a[..., 2] + 0.06)      # the straps and the inside
        tan = _dil(~_dil(~tan, 1), 1)                             # opened: the seams' thin warm lines are shell
        shell = ~tan
        shell[104:, :] = False                                     # the chin strap along the bottom
        _HELMET = (a, shell, lum / np.median(lum[shell & (lum > 0.4)]))
    return _HELMET


def paint_helmet(t):
    """the template's helmet (RGBA uint8): the shell in its colour, automatic ('') the jersey's"""
    t = _full(t)
    a, shell, shade = helmet_base()
    out = a.copy()
    out[shell] = np.clip(rgb(t['helmet'] or t['body']) * (0.25 + 0.75 * shade[shell, None]), 0, 1)
    return np.concatenate([(out * 255).astype(np.uint8), np.full(a.shape[:2] + (1,), 255, np.uint8)], -1)


def print_logo(img, logo, cx, cy, w, shade, strength=0.95):
    """the crest printed into the cloth, flat on the sheet as the originals: its colours times the
    cloth's shading"""
    return _print(img, logos._fit(logo, w, w * 1.45), cx, cy, shade, strength)


def print_patch(img, logo, cx, cy, w, turn, shade, strength=0.95):
    """a shoulder patch: the logo fitted in a w x w square, turned `turn` degrees (anticlockwise)"""
    lg = logos._fit(logo, w, w).rotate(turn, resample=Image.BICUBIC, expand=True)
    return _print(img, lg, cx, cy, shade, strength)


def _print(img, lg, cx, cy, shade, strength):
    canvas = Image.new('RGBA', (img.shape[1], img.shape[0]))
    canvas.alpha_composite(lg, (int(round(cx - lg.width / 2)), int(round(cy - lg.height / 2))))
    c = np.asarray(canvas, np.float32) / 255
    a = c[..., 3:] * strength
    printed = c[..., :3] * (0.3 + 0.7 * np.clip(shade, 0, 1.1)[..., None])
    return np.clip(img * (1 - a) + printed * a, 0, 1)     # white on bright folds goes past 1: no wrap to black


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
    cols = list(cols)
    for i in range(1, len(cols)):                        # 'none': an inner outline takes the colour inside it
        if (not cols[i] or cols[i] == 'none') and i < len(by_depth) - 1:
            cols[i] = cols[i - 1]
    for v, col in zip(by_depth, cols):
        m = alpha & (np.abs(keys - v) < 1e-6)
        if not col or col == 'none':                     # the outer one (or the fill) left out: see-through
            out[m, 3] = 0
            continue
        base = lum[m].mean() if m.any() else 1
        out[m, :3] = np.clip(rgb(col) * (0.85 + 0.15 * lum[m, None] / max(base, 1e-3)), 0, 1)
    rest = alpha & ~np.isin(keys, by_depth)
    if rest.any():
        c = cols[min(len(cols) - 1, 1)]
        out[rest, :3] = rgb(c if c and c != 'none' else cols[0])
    return (np.clip(out, 0, 1) * 255).astype(np.uint8)


def _is_dark(col):
    return float(rgb(col) @ W3) < 0.6


# ------------------------------------------------------------------ team templates
W_ = '#F4F4F4'


def _pair(style, dark, c2, c3, pants, c4='', away_c2=None, away_c3=None, **kw):
    """a team's two templates: the dark home one and the white away one (stripes in the dark colour)"""
    home = dict(style=style, body=dark, c2=c2, c3=c3, c4=c4, pants=pants, **kw)
    away = dict(style=style, body=W_, c2=away_c2 or dark, c3=away_c3 or (c2 if c2 != W_ else c3), c4=c4,
                pants=pants, **{k: v for k, v in kw.items() if k not in ('zone_on', 'zone_col', 'socks')})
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
    'PHI': _pair('single', '#F74902', '#111111', W_, '#111111', zone_on=True, zone_col='#111111'),
    'PIT': _pair('classic', '#111111', '#FCB514', W_, '#111111'),
    'SJS': _pair('classic', '#006D75', '#111111', W_, '#111111'),
    'STL': _pair('classic', '#002F87', '#FCB514', '#041E42', '#041E42'),
    'TBL': _pair('double', '#002868', W_, W_, '#002868', away_c2='#002868'),
    'TOR': _pair('double', '#00205B', W_, W_, '#00205B', away_c2='#00205B'),
    'UTA': _pair('classic', '#111111', '#6CACE4', W_, '#111111'),
    'VAN': _pair('classic', '#00205B', '#00843D', W_, '#00205B'),
    'VGK': _pair('block', '#B4975A', '#333F42', W_, '#333F42', c4='#C8102E', away_c2='#333F42', away_c3='#B4975A',
                 hem_y=474, sleeve_x=24, sleeve_top=104, gloves=W_, glove_cuff='#B4975A', glove_fingers='#B4975A'),
    'WSH': _pair('trim', '#C8102E', '#041E42', W_, '#041E42', away_c2='#041E42', away_c3='#C8102E',
                 hem_y=512, sleeve_x=0, crest_w=128, crest_y=372, gloves='#C8102E', glove_cuff='#041E42',
                 side_on=True, side_col='c2', side_w=22, side_back=16, side_top=322, side_arm=0,
                 zone_on=True, zone_chest='v', zone_front=282, zone_arm=128, zone_arm_front=282, zone_arm_back=188,
                 zone_line='c2', zone_stripes=[[16, 'c3']], zone_edges='front', zone_chest_stripes=False),
    'WPG': _pair('classic', '#041E42', '#007ECA', W_, '#041E42', away_c3='#007ECA'),
    'SEA': _pair('classic', '#001628', '#99D9D9', '#355464', '#001628', away_c2='#001628', away_c3='#99D9D9'),
}
# Vegas' socks: charcoal with gold, white, red, white bands (home), white with the same (away)
# their home numbers dark grey outlined in white, the name small and dark grey; helmets grey / white
TEMPLATES['VGK']['home'].update(num_fill='#333F42', num_in=W_, num_out='#B4975A', name_fill='#333F42',
                                name_out='#333F42', helmet='#333F42')
TEMPLATES['VGK']['away'].update(helmet=W_)
TEMPLATES['VGK']['home'].update(socks='#333F42', sock_y=44, sock_stripes=[[10, '#B4975A'], [5, W_], [9, '#C8102E'], [5, W_]])
TEMPLATES['VGK']['away'].update(socks=W_, sock_y=44, sock_stripes=[[10, '#B4975A'], [5, '#333F42'], [9, '#C8102E'], [5, '#333F42']])
# Washington (2023 home and away): navy side panels; a navy line down the front of each arm, turning across
# the chest to the neck's tip, a wider stripe inside it on the arm (white at home, red away); a hem band
# (navy at home, red away), navy cuffs; socks with a stripe over a navy lower leg
# Winnipeg (2023): the home with stripes over the arms and at the hem; the away a navy band down the
# outside of each arm joined by navy shoulders, the same blue / white / blue stripes over it
TEMPLATES['WPG']['home'].update(hem_stripes=[[25, 'c2'], [15, 'c3'], [8, 'c2']], sleeve_x=14,
                                sleeve_stripes=[[4, 'c2'], [10, 'c3'], [4, 'c2'], [10, 'body'], [4, 'c2'], [10, 'c3'], [4, 'c2']])
TEMPLATES['WPG']['away'].update(zone_on=True, zone_col='#041E42', zone_front=300, zone_back=40, hem_y=512,
                                hem_stripes=[[22, 'c2'], [14, 'c3'], [6, 'c2']], sleeve_x=14,
                                sleeve_stripes=[[4, 'c2'], [10, 'c3'], [4, 'c2'], [10, 'body'], [4, 'c2'], [10, 'c3'], [4, 'c2']],
                                zone_arm=128, zone_arm_back=188, zone_arm_front=282)
TEMPLATES['WSH']['home'].update(helmet='#041E42', num_fill=W_, num_in='#041E42', hem_y=512,
                                hem_stripes=[[24, 'body'], [10, 'c2']], sock_y=60, sock_stripes=[[6, 'c3'], [62, 'c2']])
TEMPLATES['WSH']['away'].update(helmet=W_, num_fill='#C8102E', num_in='#041E42', hem_y=512,
                                hem_stripes=[[24, 'c2'], [10, 'c3']],
                                sock_y=58, sock_stripes=[[8, 'c3'], [5, 'body'], [62, 'c2']])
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
                goalie=st.get('goalie', goalie_default(ab)),
                home=dict(DEFAULTS, **dict(tp['home'], **migrate(st.get('home', {})))),
                away=dict(DEFAULTS, **dict(tp['away'], **migrate(st.get('away', {})))))


def save_state(mod, ab, state):
    f = _state_file(mod)
    os.makedirs(os.path.dirname(f), exist_ok=True)
    allst = json.load(open(f)) if os.path.exists(f) else {}
    allst[ab] = dict(mode=state['mode'], goalie=state.get('goalie', goalie_default(ab)),
                     home=state['home'], away=state['away'])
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
    t = _full(t)
    crest = picture(mod, ab, t['crest_img'], _is_dark(t['body']))
    shoulder = picture(mod, ab, t['shoulder_img'], _is_dark((t['zone_on'] and t['zone_col']) or t['body'])) if t['shoulder_on'] else None
    pant = picture(mod, ab, '' if t['pant_img'] == 'logo' else t['pant_img'], _is_dark(t['pants'])) if t['pant_img'] else None
    return paint_template(t, sheet_base, crest, shoulder, pant), paint_template_back(t, back_base)


def picture(mod, ab, name, dark_bg):
    """a picture for a jersey: one of the team's own (art_image), or (none, or gone) its logo"""
    im = art_image(mod, ab, name) if name else None
    if im is not None:
        return im
    light, dark = team_logos(mod, ab)
    return dark if dark_bg else light


# ------------------------------------------------------------------ the team's own pictures
# Crests and shoulder patches beyond the team's logo (an alternate crest, a shoulder mark): .png or .svg
# kept per team in the mod (studio/uniform_art/<abbr>/), so a .hitzmod package carries them. Loaded as the
# Logos tab loads a logo (cropped tight, trademark marks stripped).
ART_EXT = ('.png', '.svg')
_ART = {}


def _art_dir(mod, ab):
    return os.path.join(logos._root(mod), 'studio', 'uniform_art', ab)


def art_list(mod, ab):
    """[{name, w, h}] of the team's pictures"""
    d = _art_dir(mod, ab)
    out = []
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if f.lower().endswith(ART_EXT):
            im = art_image(mod, ab, f)
            if im is not None:
                out.append(dict(name=f, w=im.width, h=im.height))
    return out


NHL_PIC = 'nhl:'                # a picture name for one of the NHL's versions of the team logo: nhl:<variant>
_NHL_PICS = {}
_NHL_SIZE = {}


def nhl_list(ab):
    """[{name, label, w, h}] of the NHL's versions of the team's logo"""
    out = []
    for v, label in logos.nhl_variants(ab):
        k = (ab, v)
        if k not in _NHL_SIZE:          # its shape, from a small render (the list only needs that)
            try:
                im = logos.source_logo(svg=logos.nhl_svg(ab, v), width=400)
                _NHL_SIZE[k] = (im.width, im.height)
            except Exception:   # noqa: BLE001
                _NHL_SIZE[k] = None
        if _NHL_SIZE[k]:
            out.append(dict(name=NHL_PIC + v, label=label, w=_NHL_SIZE[k][0], h=_NHL_SIZE[k][1]))
    return out


def art_image(mod, ab, name):
    if name.startswith(NHL_PIC):
        k = (ab, name)
        if k not in _NHL_PICS:
            try:
                _NHL_PICS[k] = logos.source_logo(svg=logos.nhl_svg(ab, name[len(NHL_PIC):]))
            except Exception:   # noqa: BLE001
                _NHL_PICS[k] = None
        return _NHL_PICS[k]
    f = os.path.join(_art_dir(mod, ab), os.path.basename(name))
    if not os.path.isfile(f):
        return None
    k = (f, os.path.getmtime(f))
    if k not in _ART:
        try:
            _ART[k] = logos._load(f)
        except Exception:       # noqa: BLE001
            _ART[k] = None
    return _ART[k]


def art_add(mod, ab, name, data):
    """store a picture (bytes) under a safe version of its file name; its name"""
    base, ext = os.path.splitext(os.path.basename(name or 'picture.png'))
    ext = ext.lower()
    if ext not in ART_EXT:
        raise ValueError('a picture is a .png or an .svg')
    base = re.sub(r'[^A-Za-z0-9_-]+', '-', base).strip('-')[:40] or 'picture'
    d = _art_dir(mod, ab)
    os.makedirs(d, exist_ok=True)
    tmp = os.path.join(d, '.new' + ext)
    with open(tmp, 'wb') as fh:
        fh.write(data)
    try:
        logos._load(tmp)
    except Exception:
        os.remove(tmp)
        raise ValueError('that file is not a picture this can read')
    fn = base + ext
    os.replace(tmp, os.path.join(d, fn))
    return fn


def art_remove(mod, ab, name):
    f = os.path.join(_art_dir(mod, ab), os.path.basename(name))
    if os.path.isfile(f):
        os.remove(f)


def art_thumb(mod, ab, name, size=96):
    import io
    im = art_image(mod, ab, name)
    if im is None:
        return None
    im = logos._fit(im, size, size)
    b = io.BytesIO()
    im.save(b, 'PNG')
    return b.getvalue()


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


# ------------------------------------------------------------------ goalie gear
# Each team's two goalies (<art>_g<item>.tga, <art>_g2<item>.tga, DXT1, inside the bundle's entries
# under names of their own) wear 2003 team art. Each team picks a kit (2026-12-03, the user's choice):
# its original, or one of the game's own plain sets. 'white' is stitched: each piece taken whole from a
# team whose own is already blank, the blocker's maker lettering filled from the board around it.
GEAR_ITEMS = ('mask', 'pads', 'blocker', 'glove', 'stick', 'stickblade')
GEAR_WHITE = dict(pads='tor', mask='cchi2', glove='cbat2', blocker='car', stick='cbuf', stickblade='box2')
# kit: (label, the set it comes from: one set for every piece, or a {piece: set} mix)
GOALIE_KITS = {'white': ('White', GEAR_WHITE),
               'white_wood': ('White, wood stick', 'cla2'),
               'white_black': ('White, black trim', 'cchi2'),
               'black': ('Black', 'def')}
_GEAR = None


def gear_index():
    """{art (with '2' for the second goalie): {item: (picture RGBA, renderer keys)}}, from a scan of the
    bundle (its entries aren't found by these names)"""
    global _GEAR
    if _GEAR is None:
        import re
        import gc_textures
        import img_chunks
        import lzss
        import texcodec
        buf, ents = _bundle()
        _GEAR = {}
        for o, u, p in ents.values():
            d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
            for c in img_chunks.chunks(d):
                m = re.fullmatch(r'([a-z]+)_g(2?)(%s)\.tga' % '|'.join(GEAR_ITEMS), c['name'].lower())
                if m:
                    b, c2 = gc_textures._rebase(d, c)
                    a = texcodec.xb_decode(b, c2)
                    if a is not None:
                        _GEAR.setdefault(m.group(1) + m.group(2), {})[m.group(3)] = (
                            np.ascontiguousarray(a), gc_textures.xbox_keys(b, c2))
    return _GEAR


def goalie_kit(kit):
    """{item: RGBA uint8}: one of GOALIE_KITS; cached as PNGs in CACHE"""
    os.makedirs(CACHE, exist_ok=True)
    fs = {it: os.path.join(CACHE, 'goalie_%s_%s.png' % (kit, it)) for it in GEAR_ITEMS}
    if all(os.path.exists(f) for f in fs.values()):
        return {it: np.asarray(Image.open(f).convert('RGBA')) for it, f in fs.items()}
    g = gear_index()
    src = GOALIE_KITS[kit][1]
    out = {}
    for it in GEAR_ITEMS:
        a = g[src if isinstance(src, str) else src[it]][it][0].copy()
        if kit == 'white' and it == 'blocker':                       # Carolina's lettering on the board and the small logo
            f = a[..., :3].astype(np.float32) / 255
            sat = f.max(-1) - f.min(-1)
            yy, xx = np.mgrid[0:a.shape[0], 0:a.shape[1]]
            hole = _dil(((sat > 0.05) & (f[..., 0] > f[..., 2] + 0.03)) | (sat > 0.12), 1)
            hole &= (yy < 66) | ((yy >= 108) & (xx < 96))     # not the fist's own colours
            for i in range(3):
                f[..., i] = _fill(np.where(hole, np.nan, f[..., i]))
            a[..., :3] = (np.clip(f, 0, 1) * 255).astype(np.uint8)
        Image.fromarray(a).save(fs[it])
        out[it] = a
    return out


_GEAR_KEYS = None


def gear_keys():
    """{set: {item: [renderer keys]}}, cached in CACHE/goalie_keys.json (the scan takes a while)"""
    global _GEAR_KEYS
    if _GEAR_KEYS is None:
        f = os.path.join(CACHE, 'goalie_keys.json')
        if os.path.exists(f):
            _GEAR_KEYS = json.load(open(f))
        else:
            _GEAR_KEYS = {g: {it: list(ks) for it, (_, ks) in items.items()} for g, items in gear_index().items()}
            os.makedirs(CACHE, exist_ok=True)
            json.dump(_GEAR_KEYS, open(f, 'w'))
    return _GEAR_KEYS


def goalie_default(ab):
    """a team's kit unless the user picks: plain white where the look changed since 2002 (as the
    pennants), else its own"""
    return 'white' if ab in logos.PENNANT_NEW else 'original'


def goalie_strip(kit, ab=None):
    """a kit's pieces side by side (pads, mask, blocker, glove, stick, blade) as a picture; 'original':
    the team's own first goalie's"""
    import nhl
    if kit == 'original':
        art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
        f = os.path.join(CACHE, 'goalie_orig_%s_%%s.png' % art)
        if not all(os.path.exists(f % it) for it in GEAR_ITEMS):     # every team's at once: one scan
            os.makedirs(CACHE, exist_ok=True)
            for s in nhl.SLOT_OF.values():
                a0 = logos.SLOT_ART[s][0]
                for it, (a, _) in gear_index().get(a0, {}).items():
                    Image.fromarray(a).save(os.path.join(CACHE, 'goalie_orig_%s_%s.png' % (a0, it)))
        pics = {it: np.asarray(Image.open(f % it).convert('RGBA')) for it in GEAR_ITEMS}
    else:
        pics = goalie_kit(kit)
    order = ('pads', 'mask', 'blocker', 'glove', 'stick', 'stickblade')
    out = Image.new('RGBA', (sum(pics[i].shape[1] for i in order) + 6 * (len(order) - 1), 256))
    x = 0
    for i in order:
        out.paste(Image.fromarray(pics[i]), (x, 0))
        x += pics[i].shape[1] + 6
    return out


def gear_arts(art):
    """the gear sets of a slot's art: both goalies"""
    g = gear_keys()
    return [n for n in (art, art + '2') if n in g]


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
        st = team_state(mod, ab)
        if st['goalie'] in GOALIE_KITS:       # both goalies in a plain kit (a set sharing a texture
            kit = goalie_kit(st['goalie'])    # with them -- some classic ones do -- changes with it)
            for g in gear_arts(art):
                for it, ks in gear_keys()[g].items():
                    if ks:
                        _write(dest, ks, kit[it], '%s_%s_g%s' % (ab, g, it)); n += 1
        tex = {}
        for sd in 'ha':
            for part in PARTS:
                r = texture(part % (art, sd))
                if r is not None:
                    tex[part % (art, sd)] = r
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
            hel = paint_helmet(t)
            if hel is not None and 'HE%s%sA' % (art, sd) in tex:
                _write(dest, tex['HE%s%sA' % (art, sd)][1], hel, '%s_HE%s%sA' % (ab, art, sd)); n += 1
            for part in ('09', 'AZ'):
                if nm + part in tex:
                    g = glyph_texture(t, art, sd, part, mod)
                    _write(dest, tex[nm + part][1], g if g is not None else tex[nm + part][0],
                           '%s_%s%s' % (ab, nm, part)); n += 1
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
    kits = [['original', 'Original (2003)']] + [[k, v[0]] for k, v in GOALIE_KITS.items()]
    return dict(teams=out, styles=styles, defaults=DEFAULTS, shoulder_x=SHOULDER_X, goalie_kits=kits)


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
    t = _full(t)
    sd = 'h' if side == 'home' else 'a'
    r = glyph_texture(t, art, sd, '09', mod)
    if r is None:
        return None
    img = Image.fromarray(r)
    az = glyph_texture(t, art, sd, 'AZ', mod)
    if az is not None:                                   # the name's letters under the digits
        both = Image.new('RGBA', (img.width, img.height + az.shape[0] + 8))
        both.paste(img, (0, 0))
        both.paste(Image.fromarray(az), (0, img.height + 8))
        img = both
    b = io.BytesIO()
    img.save(b, 'PNG')
    return b.getvalue()


# ------------------------------------------------------------------ the player model (3D preview)
def player_mesh(path=None, data=None):
    """a skater model ('ksPX': Player/playerx.pck's first by default, or the chunk `data`) as {positions, uvs, parts}:
    positions in model space (metres, z up) -- the file stores them already placed, each vertex with
    its bones and weights; uvs (0..1; the texel-unit ones, as for linear textures, divided by 256);
    parts: {material name: [triangle vertex indices]} from the triangle strips.

    'ksPX' model: 0x10 u32 batch count, u32 vertex block offset (from 0x18); 0x18 name; 0x58 hash;
    0x64 materials, 0x40 bytes each (name ...); bone table; per batch a record (u16 its vertex count,
    u8 id, u8 parts, u32 parts' offset, 12 bytes) whose parts are (u16 index count, u8 material, u8 1
    = strip, u32 offset of u16 indices counted from the batch's first vertex); then each batch's
    vertices, 36 bytes: xyz, 4 bone bytes (weight k's bone is byte k; v1 UB_OGL in the skinning program),
    4 s16 weights, 4 bytes (a packed normal), uv -- followed in player.pck by 12 bytes per vertex."""
    import struct
    d = data if data is not None else open(path or os.path.join(logos.XBOX, 'Player', 'playerx.pck'), 'rb').read()
    nbatch, voff = struct.unpack('<II', d[0x10:0x18])
    nmat = struct.unpack('<I', d[8:12])[0]
    mats = [d[0x64 + 0x40 * i:0x64 + 0x40 * i + 0x30].split(b'\0')[0].decode('latin-1') for i in range(nmat)]
    # the batch records: (u16 vertex count, u8 id 1.., u8 parts) + u32 offset of the parts, 12 bytes
    recs = []
    for o in range(0x64 + 0x40 * nmat, 0x18 + voff - 8, 4):
        cnt, bid, n = struct.unpack('<HBB', d[o:o + 4])
        off = struct.unpack('<I', d[o + 4:o + 8])[0] + 0x18
        if bid == len(recs) + 1 and 0 < n <= 32 and o < off < 0x18 + voff:
            recs.append((cnt, n, off))
            if len(recs) == nbatch:
                break
    # vertices, batch after batch: n x 36 bytes, in some models (player.pck) then n x 12 more bytes
    # (not vertex attributes); the chunk's size (0x04, + 8) tells which
    total = sum(r[0] for r in recs)
    end = struct.unpack('<I', d[4:8])[0] + 8
    extra = 12 if end - (0x18 + voff) == 48 * total else 0
    a, pos, uv, bones, weights = 0x18 + voff, [], [], [], []
    for nverts, _, _ in recs:
        for k in range(nverts):
            px, py, pz = struct.unpack('<3f', d[a:a + 12])
            u, v = struct.unpack('<2f', d[a + 28:a + 36])
            if u > 1.5 or v > 1.5:
                u, v = u / 256.0, v / 256.0
            pos.append((px, py, pz)); uv.append((u, v))
            bones.append(list(d[a + 12:a + 16]))
            weights.append([round(w / 32767.0, 5) for w in struct.unpack('<4h', d[a + 16:a + 24])])
            a += 36
        a += extra * nverts
    nv = len(pos)
    parts = {m: [] for m in mats}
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


# What the game draws on Choose Jerseys, read from a renderer capture (RECOMP_MESH_DUMP, meshdump.py)
# rather than worked out: the skater is Player/player.pck's "player" model, skinned with 28 bone
# matrices (vertex-program constants 96..179); the helmet is Player/Equipment/Equip.pck's he00_0
# ('xoB', logo3d.parse: the shell takes the team's HE<art><h|a>A, the visor visor.tga), drawn
# fixed-function with its own model matrix. import_pose keeps one player's bones and helmet matrix
# from a captured frame in data/choose_jerseys.json; figure() rebuilds that player from the game's
# files with it. The head is left out.
POSE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data', 'choose_jerseys.json')


def _ksPX(path, name):
    d = open(path, 'rb').read()
    i = 0
    while True:
        i = d.find(b'ksPX', i)
        if i < 0:
            return None
        if d[i + 0x18:i + 0x58].split(b'\0')[0] == name.encode():
            return d[i:]
        i += 4


def skater_mesh():
    """the Choose Jerseys skater (player.pck "player"), as player_mesh"""
    return player_mesh(data=_ksPX(os.path.join(logos.XBOX, 'Player', 'player.pck'), 'player'))


def helmet_model():
    import logo3d
    d = open(os.path.join(logos.XBOX, 'Player', 'Equipment', 'Equip.pck'), 'rb').read()
    i = d.find(b'he00_0\0')
    return logo3d.parse(d[i - 0x18:]) if i >= 0x18 else None


def import_pose(capture_dir, flip, player=0):
    """from a RECOMP_MESH_DUMP capture of Choose Jerseys: player `player`'s bone matrices (from his
    uniform draws) and helmet model matrix (world = M x model; the helmet draw's composite matrix,
    rows 0..3, undone with the body's camera: rows 187..190 and the viewport, 58 / 59, against its
    screen offset, 74), into data/choose_jerseys.json."""
    import meshdump
    fr = meshdump.frame(capture_dir, flip)
    sheet = {k for a, _ in logos.SLOT_ART.values() for s in 'ha' for k in (texture('%s_%s' % (a, s)) or (None, []))[1]}
    bodies, helmets, seen = [], [], set()
    for d in fr:                                     # each player is drawn twice (his reflection)
        if not d['ff'] and d['keys'][0] in sheet and d['nidx'] == 474:
            bodies.append(d)
        if d['ff'] and d['nidx'] == 3003:
            helmets.append(d)
    bd, hd = bodies[2 * player], helmets[2 * player]
    C = bd['C'].astype(np.float64)
    A = C[187:191]
    c74 = hd['C'][74].astype(np.float64)
    T = np.array([[C[58, 0], 0, 0, C[59, 0] - c74[0]], [0, C[58, 1], 0, C[59, 1] - c74[1]],
                  [0, 0, C[58, 2], C[59, 2] - c74[2]], [0, 0, 0, 1]])
    M = np.linalg.solve(T @ A, hd['C'][0:4].astype(np.float64))
    data = dict(source='RECOMP_MESH_DUMP flip %d, player %d' % (flip, player),
                bones=np.round(C[96:180], 6).tolist(), helmet=np.round(M, 6).tolist())
    os.makedirs(os.path.dirname(POSE), exist_ok=True)
    with open(POSE, 'w') as fh:
        json.dump(data, fh)
    return data


def figure():
    """the preview's skater as the game shows him on Choose Jerseys: {positions (world, z up), uvs,
    parts: {material: triangles}}; the helmet's parts are 'helmet' (and 'visor', not shown)."""
    import logo3d
    m = skater_mesh()
    P = np.array(m['positions']); B = np.array(m['bones']); W = np.array(m['weights'])
    parts = dict(m['parts']); U = [list(t) for t in m['uvs']]
    pose = json.load(open(POSE))
    R = np.array(pose['bones'])
    X = np.zeros_like(P)
    for k in range(4):                               # the vertex program: bone byte b -> rows 96 + b .. +2
        i = B[:, k]
        X += W[:, k, None] * np.einsum('nij,nj->ni', np.stack([R[i], R[i + 1], R[i + 2]], 1), np.c_[P, np.ones(len(P))])
    h = helmet_model()
    if h is not None:
        V = h['V']
        H = np.c_[V[:, :3], np.ones(len(V))] @ np.array(pose['helmet']).T
        base = len(X)
        N = V[:, 3:6]
        for x in h['mats']:
            T = np.array(logo3d.strip_tris(list(x['idx'])), np.int64).reshape(-1, 3)
            f = np.cross(V[T[:, 1], :3] - V[T[:, 0], :3], V[T[:, 2], :3] - V[T[:, 0], :3])
            back = np.einsum('ij,ij->i', f, N[T].sum(1)) < 0       # wound against the file's own normals
            T[back] = T[back][:, [1, 0, 2]]
            T += base
            parts.setdefault('visor' if x['tex'] == 'visor.tga' else 'helmet', []).extend(T.tolist())
        X = np.vstack([X, H[:, :3] / H[:, 3:4]]); U += V[:, 6:8].tolist()
    return dict(positions=np.round(X, 5).tolist(), uvs=U, parts=parts)
