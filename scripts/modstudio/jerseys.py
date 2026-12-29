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
  <art>_<yy> ... HE<art><yy>A       the throwbacks, by year (game_jerseys)
  <art>_3 ... HE<art>3A             the alternate (third) jersey's five, as the home ones: 14 teams have
                                    them (and Pittsburgh, never offered); for the others the game adds
                                    them as copies of the home ones (alts.txt, hitz_jersey_patch.c)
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
CACHE = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ.get('LOCALAPPDATA', '.')), 'NHLHitz2003', 'modstudio', 'cache')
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


# The alternate (third) jersey: the game asks for <art>_3, _3BAK, _309, _3AZ and HE<art>3A when a team's
# teams.db byte 185 (its regular jerseys) is 3 (sub_0018EE70; the alternate needs no unlock, the throwbacks
# do and are counted apart). 14 teams have them; for any other team the game copies its five home ones
# under those names into its jersey bundle (textures/uniforms/alts.txt, hitz_jersey_patch.c), each copy
# salted with its own byte (alt_salt: ALT_SALT + the art's place among them, so two teams whose home
# textures are twins still get alternates of their own; the twins' salts stop at 64).
ALT_SALT = 0xA5
SIDES = {'home': 'h', 'away': 'a', 'alt': '3'}


def side_sd(side):
    """'home' / 'away' / 'alt' (or already 'h' / 'a' / '3') as the textures' letter"""
    return SIDES.get(side, side if side in ('h', 'a', '3') else 'a')


def game_has_alt(art):
    """the game's bundle holds this art's own alternate (<art>_3)"""
    return _hash(art + '_3') in _bundle()[1]


_ALT_ARTS = None


def alt_arts():
    """the NHL arts the game has no alternate for, in a fixed order (alt_salt)"""
    global _ALT_ARTS
    if _ALT_ARTS is None:
        _ALT_ARTS = sorted(a for a in _nhl_arts() if not game_has_alt(a))
    return _ALT_ARTS


def alt_salt(art):
    return ALT_SALT + alt_arts().index(art)


def _alt_source(name):
    """for an alternate texture the game lacks: (the home one it is copied from, the art), else None"""
    m = re.fullmatch(r'(HE)?([a-z]+)(_?)3(BAK|09|AZ|A)?', name)
    if not m or _hash(name) in _bundle()[1]:
        return None
    he, art, us, part = m.groups()
    if art not in alt_arts():
        return None
    if he and part == 'A' and not us:
        return 'HE%shA' % art, art
    if not he and us and part != 'A':
        return '%s_h%s' % (art, part or ''), art
    return None


def _entry(name):
    """a bundle entry (offset, unpacked, packed) by texture name; an alternate the game lacks: its home one's"""
    ents = _bundle()[1]
    e = ents.get(_hash(name))
    if not e:
        src = _alt_source(name)
        e = ents.get(_hash(src[0])) if src else None
    return e


def alt_lines(art):
    """alts.txt's lines for one art: '<new hash> <home hash> <name>' per part: the exe adds each as a copy of
    the home entry (hitz_jersey_patch.c), salted as salt.txt says (salt_list)"""
    ents = _bundle()[1]
    return ['%08X %08X %s' % (_hash(part % (art, '3')), _hash(part % (art, 'h')), part % (art, '3'))
            for part in PARTS if _hash(part % (art, 'h')) in ents]


# The jerseys the game holds for a team besides its alternate: its 2003 pair (h white, a dark) and the
# throwbacks (<art>_<yy>, five textures each as any other). A player unlocks 53 of them; UNOFFERED are on the
# disc but in no list of the game's. Any can be the team's alternate (st['alt_pick'], alt_mode 'game'): the
# build copies its five pictures into the mod as the alternate's, as it does a template's, and its digits' and
# letters' places into backs.ini (game_glyph_ini).
UNOFFERED = {'ana_95', 'ana_98', 'car_79', 'car_93', 'cgy_81', 'col_81', 'phx_94', 'pit_91', 'pit_92', 'pit_95', 'stl_92'}
# the city a throwback is from, where it is not the team's (the game's own names: "1980 QUEBEC JERSEY")
PICK_CITY = {'atl': 'Atlanta', 'car': 'Hartford', 'clm': 'Cleveland', 'col_76': 'Colorado', 'col': 'Quebec', 'min': 'Minnesota',
             'nj_74': 'Kansas City', 'phx': 'Winnipeg', 'sj_74': 'California'}


def game_jerseys(art):
    """[{code, name, note}] of the jerseys the game holds for an NHL art: its alternate ('3'), its 2003 dark and
    white, its throwbacks by year. None for a team the game does not have (its art is a made-up team's)"""
    if art not in {logos.SLOT_ART[s][0] for s in range(30)}:
        return []
    ents, out = _bundle()[1], []
    if game_has_alt(art):
        out.append(dict(code='3', name='2003 alternate', note=''))
    out += [dict(code='a', name='2003 away (dark)', note=''), dict(code='h', name='2003 home (white)', note='')]
    for y in range(100):
        k = '%s_%02d' % (art, y)
        if _hash(k) in ents:
            city = PICK_CITY.get(k) or PICK_CITY.get(art) or ''
            out.append(dict(code='%02d' % y, name=('19%02d %s' % (y, city)).strip(),
                            note='never offered in the game' if k in UNOFFERED else 'a throwback players unlock'))
    return out


def jersey_thumb(ab, code):
    """a small picture of one of the game's jerseys: its front and its back"""
    import nhl
    r = texture('%s_%s' % (logos.SLOT_ART[nhl.SLOT_OF[ab]][0], code))
    if r is None:
        return None
    s = Image.fromarray(r[0]).convert('RGB')
    out = Image.new('RGB', (258, 112))
    out.paste(s.crop((128, 288, 384, 512)).resize((128, 112), Image.LANCZOS), (0, 0))
    out.paste(s.crop((128, 0, 384, 224)).rotate(180).resize((128, 112), Image.LANCZOS), (130, 0))
    return out


# An alternate's own goalie gear (st['alt_gear'] 'own', st['alt_goalie'] its design: the goalie keys): the
# game names a side's gear from the same parts as its jersey (sub_00149640, "%s_G%sPads"); when the side
# wears the alternate and alts.txt lists <art>_g3mask, the exe makes the suffix "3", so the game loads
# <art>_g3<item>: six entries added as copies of the first goalie's <art>_g<item> (alt_gear_lines), each
# salted with its own byte (ALT_GEAR_SALT + the art's place among the NHL arts) so its picture is its own.
# Both goalies wear it with the alternate.
ALT_GEAR_SALT = 0xC8
GOALIE_KEYS = ('goalie', 'goalie_cols', 'goalie_style', 'goalie_pattern', 'goalie_wear', 'goalie_look', 'goalie_mask',
               'goalie_mask_logo', 'goalie_mask_img', 'goalie_mask_outline', 'goalie_mask_size', 'goalie_mask_dx',
               'goalie_mask_dy')


def alt_gear_salt(art):
    return ALT_GEAR_SALT + sorted(_nhl_arts()).index(art)


def alt_gear_lines(art):
    """alts.txt's lines for an alternate's own gear: '<new hash> <first goalie's hash> <name>' per item"""
    ents = _bundle()[1]
    return ['%08X %08X %s' % (_hash('%s_g3%s' % (art, it)), _hash('%s_g%s' % (art, it)), '%s_g3%s' % (art, it))
            for it in GEAR_ITEMS if _hash('%s_g%s' % (art, it)) in ents]


def alt_gear_keys(art):
    """{item: renderer keys} of the alternate gear copies as the game will hold them (salted)"""
    import gc_textures
    import img_chunks
    import lzss
    buf, ents = _bundle()
    out = {}
    for it in GEAR_ITEMS:
        e = ents.get(_hash('%s_g%s' % (art, it)))
        if not e:
            continue
        o, u, p = e
        d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
        for c in img_chunks.chunks(d):
            b, c2 = gc_textures._rebase(d, c)
            out[it] = gc_textures.xbox_keys(_salted(b, c2, alt_gear_salt(art)), c2)
            break
    return out


def gear_kit(mod, ab, st):
    """{item: RGBA} of a goalie design (the goalie keys of st): a plain kit, the modern set, or the team's
    own 2003 set ('original')"""
    if st['goalie'] == 'modern':
        return modern_kit(modern_cols(st), goalie_style(st), st.get('goalie_wear', 1.0), mask_opts(mod, ab, st, modern_cols(st)))
    if st['goalie'] in GOALIE_KITS:
        return goalie_kit(st['goalie'])
    return goalie_pics('original', ab)


def texture(name):
    """(picture RGBA array, renderer keys) of one of the game's uniform textures, or None. A twin the
    Studio paints (salt_list) is keyed as the game will hold it: with its one salted byte. An alternate
    texture the game lacks: the home one, keyed as the game's salted copy (ALT_SALT)"""
    import gc_textures
    import img_chunks
    import lzss
    import texcodec
    buf, ents = _bundle()
    e = ents.get(_hash(name))
    src = None if e else _alt_source(name)
    if src:
        e = ents.get(_hash(src[0]))
    if not e:
        return None
    o, u, p = e
    d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
    for c in img_chunks.chunks(d):
        b, c2 = gc_textures._rebase(d, c)
        a = texcodec.xb_decode(b, c2)
        if a is not None:
            x = alt_salt(src[1]) if src else salt_list().get(_hash(name))
            if x:
                b = _salted(b, c2, x)
            return np.ascontiguousarray(a), gc_textures.xbox_keys(b, c2)
    return None


# Twins: bundle entries whose textures are byte-identical (Vegas' and Seattle's helmets, a team's home
# and away letters) share their renderer keys, so the last picture loaded for those bytes shows on all
# of them. Each twin the Studio paints is salted: one byte of its level 0 XORed with its rank in its
# group + 1 (the low byte of the last pixel for 1555 / 8888, the last byte for DXT), both here (its keys)
# and by the game, which writes it so into its jersey bundle from textures/uniforms/salt.txt
# (hitz_jersey_patch.c).
_TWINS = None
_SALTS = None
SALT_FMTS = {'1555': 2, '8888': 4, 'DXT1': 1, 'DXT3': 1, 'DXT5': 1}


def _level0(b, c):
    import gc_textures
    st = c['hdr_end'] + 4
    n = gc_textures.level0_size(c['fmt'], c['w'], c['h'])
    return st, n if n and st + n <= len(b) else 0


def _salted(b, c, x):
    st, n = _level0(b, c)
    if not n or c['fmt'] not in SALT_FMTS:
        return b
    b = bytearray(b)
    b[st + n - SALT_FMTS[c['fmt']]] ^= x
    return bytes(b)


def twins():
    """{entry hash: (its salt, its chunk's name)} for every entry of the bundle sharing its texture
    bytes with another; cached in CACHE/twins.json (the scan reads the whole bundle)"""
    global _TWINS
    if _TWINS is None:
        f = os.path.join(CACHE, 'twins.json')
        if os.path.exists(f):
            _TWINS = {int(h): tuple(v) for h, v in json.load(open(f)).items()}
            return _TWINS
        import collections
        import img_chunks
        import lzss
        import xxhash
        buf, ents = _bundle()
        groups, names = collections.defaultdict(list), {}
        for h, (o, u, p) in ents.items():
            d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
            for c in img_chunks.chunks(d):
                st, n = _level0(d, c)
                if n and c['fmt'] in SALT_FMTS:
                    groups[(c['fmt'], xxhash.xxh3_64(d[st:st + n]).intdigest())].append(h)
                    names[h] = c['name'].lower()
                break
        _TWINS = {h: (r + 1, names[h]) for g in groups.values() if len(g) > 1 for r, h in enumerate(sorted(g))}
        os.makedirs(CACHE, exist_ok=True)
        json.dump({str(h): v for h, v in _TWINS.items()}, open(f, 'w'))
    return _TWINS


def _nhl_arts():
    import nhl
    return {logos.SLOT_ART[s][0] for s in nhl.SLOT_OF.values()}


GEAR_RE = r'([a-z]+)_g(2?)(mask|pads|blocker|glove|stick|stickblade)\.tga'


def salt_list():
    """{entry hash: salt} of the twins among the textures the Studio paints for the NHL teams (their
    uniform parts, by name; their goalies' gear, by chunk name), every team built or not, so the list
    is the same whichever team a build covers"""
    global _SALTS
    if _SALTS is None:
        import re
        tw, arts = twins(), _nhl_arts()
        names = {_hash(part % (art, sd)) for art in arts for sd in 'ha3' for part in PARTS}
        gear = {h for h, (_, nm) in tw.items() if (lambda m: m and m.group(1) in arts)(re.fullmatch(GEAR_RE, nm))}
        _SALTS = {h: tw[h][0] for h in names | gear if h in tw}
        ents = _bundle()[1]                     # the alternates the game copies from the home ones (texture)
        _SALTS.update({_hash(part % (art, '3')): alt_salt(art) for art in alt_arts()
                       for part in PARTS if _hash(part % (art, 'h')) in ents})
        _SALTS.update({_hash('%s_g3%s' % (art, it)): alt_gear_salt(art) for art in arts
                       for it in GEAR_ITEMS if _hash('%s_g%s' % (art, it)) in ents})
    return _SALTS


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


# The pant shell (y 0..192) and the waist piece (from y 344) share their edge rows with the sleeves (y 188..346:
# measured, both): the sleeve's seam runs under the arm in plain sight while those pants edges sit under the
# jersey, so the sleeves keep the shared rows (a pants colour there was a line along the underarm, 2026-12-11).
PANTS_Y1, WAIST_Y0 = 188, 346
ONE_COLOUR = [((0, 0, 128, PANTS_Y1), 'cze_h'), ((384, WAIST_Y0, 512, 512), 'cze_h'), ((0, 424, 128, 512), 'cze_h')]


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
                hem_y=500, hem_scale=1.0, hem_peak=0, hem_peak_back=0, sleeve_x=26, sleeve_scale=1.0, sleeve_top=128, sock_y=60, sock_scale=1.0,
                crest_x=256, crest_y=378, crest_w=100, crest_on=True, crest_img='',
                shoulder_on=False, shoulder_img='', shoulder_x=140, shoulder_y=263, shoulder_w=34,
                shoulder_at='shoulder', sleeve_logo_x=38, sleeve_logo_y=250,
                hem_stripes=None, sleeve_stripes=None,
                side_on=False, side_col='', side_w=22, side_back=14, side_top=322, side_arm=0,
                collar_in='', collar_in_w=4, tab_on=False, tab_col='', collar_nhl=False, font='', weave=1.4,
                num_font='', name_font='', num_in_w=3, num_out_w=3, num_size=100, num_width=100,
                name_out_w=2, name_size=100, name_width=100, name_h=36, num_wt=0, name_wt=0, num_slant=0, name_slant=0,
                num_x=0, num_y=0, num_gap=4, name_x=0, name_y=0, name_gap=1,
                name_plate=False, name_plate_fill='', name_plate_line='', name_plate_line_w=2, name_plate_w=180, name_plate_pad=4,
                anum_on=False, anum_font='', anum_fill='', anum_in='', anum_out='', anum_in_w=1, anum_out_w=1,
                anum_size=85, anum_width=100, anum_gap=2, anum_x=0, anum_y=0,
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
               'num_fill', 'num_in', 'num_out', 'name_fill', 'name_out', 'name_plate_fill', 'name_plate_line', 'side_col', 'anum_fill', 'anum_in', 'anum_out',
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
# its style's. A hem stripe may carry a third item, 'front': on the front only, the back left plain under
# it (a band at the crest's height; 'body' stripes below it lift it there). None =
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
# shoulder_at 'sleeve': the shoulder patches on the sleeves instead (some jerseys carry a logo between
# their sleeve stripes): one each arm, centred (sleeve_logo_x px from the cuff, row sleeve_logo_y: the
# outside of the arm ~250) and at 512 - x on the other sleeve, its top toward the shoulder. A sleeve's
# row r at the shoulder seam is the shoulder band's row r (one strip from the cuff to the neck), so it is
# turned as the shoulder patches are. The Studio's 'Centre on the stripes' puts it at sleeve_centre.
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


def glove_plain(shade):
    """the cuff of the base's gloves without its maker's marks (in place)"""
    for x0, y0, x1, y1 in GLOVE_CUFF:        # the game's glove has them there: plain cloth (each
        row = np.median(shade[y0:y1, x0:x1], 1, keepdims=True)      # row's median, at the cloth's brightness)
        shade[y0:y1, x0:x1] = row * (0.92 / row.mean())


def glove_paint(p, t):
    hand = t['gloves'] or t['pants']
    p.rect(*GLOVE, hand)
    for r in GLOVE_CUFF:
        p.rect(*r, t['glove_cuff'] or hand)
    for r in GLOVE_FINGERS:
        p.rect(*r, t['glove_fingers'] or hand)


def paint_template(t, shade, logo, shoulder=None, pant_pic=None):
    """the 512x512 uniform sheet and the 256x256 back for a template (see DEFAULTS)"""
    t = _full(t)
    hem_l, sleeve_l = stripe_lists(t)
    shade = shade.copy()
    glove_plain(shade)
    p = Paint(shade, t['weave'])
    p.rect(0, 0, 512, 512, t['body'])
    zone_paint(p, t)                                        # the shoulders and arms
    side_panels(p, t)                                       # under the hem stripes and sleeve bands
    for a, b, col, front in hem_bands(t, hem_l):
        hem_band(p, a, b, col, 128, 384, t['hem_peak'])                     # front
        if not front:
            hem_band(p, a, b, col, 128, 384, t['hem_peak_back'], back=True)  # back, upside down
    top = max(min(float(t['sleeve_top']), SHOULDER_X), t['sleeve_x'])
    for a, b, col in _stack(t, sleeve_l, t['sleeve_x'], t['sleeve_scale'], top):
        sleeve_band(p, t, a, b, col)
    zone_flare(p, t)                                        # cut into the sleeve bands
    collar_paint(p, t)
    p.rect(0, 0, 128, PANTS_Y1, t['pants'])
    p.rect(384, WAIST_Y0, 512, 512, t['pants'])
    pant_stripes(p, t)
    glove_paint(p, t)
    p.rect(384, 0, 512, 128, t['socks'] or t['body'])
    items, scale = sock_stripes(t)
    for a, b, col in _stack(t, items, t['sock_y'], scale, 128):
        p.rect(384, a, 512, min(b, 128), col)
    img = p.out()
    if logo is not None and t['crest_on']:
        img = print_logo(img, logo, t['crest_x'], t['crest_y'], t['crest_w'], shade)
    if shoulder is not None and t['shoulder_on']:
        sx, sy = ((t['sleeve_logo_x'], t['sleeve_logo_y']) if t['shoulder_at'] == 'sleeve'
                  else (t['shoulder_x'], t['shoulder_y']))
        img = print_patch(img, shoulder, sx, sy, t['shoulder_w'], -90, shade)
        img = print_patch(img, shoulder, 512 - sx, sy, t['shoulder_w'], 90, shade)
    if pant_pic is not None:
        img = print_pant(img, pant_pic, t, shade)
    if t['collar_nhl'] and nhl_shield() is not None:
        img = _print(img, logos._fit(nhl_shield(), NHL_W, NHL_W), 512, NHL_Y, shade, 0.95)
    return seam_gutter(img)


# Texture filtering reads past a sleeve's edge rows (188 / 345): the pants' rows beside them showed as a line
# along the arm when it is seen small (mip levels: 2026-12-11). A few hidden pants rows (under the jersey)
# repeat the sleeve's edge instead.
SEAM_GUTTER = 4


def seam_gutter(img):
    img = img.copy()
    for x0, x1 in ((0, 128), (384, 512)):
        img[PANTS_Y1 - SEAM_GUTTER:PANTS_Y1, x0:x1] = img[PANTS_Y1, x0:x1]
    img[WAIST_Y0:WAIST_Y0 + SEAM_GUTTER, 384:512] = img[WAIST_Y0 - 1, 384:512]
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
    c[PANTS_Y1:, :, 3] = 0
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
    for a, b, col, front in hem_bands(t, stripe_lists(t)[0]):  # over the panels
        if not front:
            hem_band(p, a, b, col, 0, 256, t['hem_peak_back'], back=True)
    zone_back_paint(p, t)
    for r in name_plate(t):
        p.rect(*r)
    return p.out()


def stripe_lists(t):
    """(hem, sleeve) stripe lists: the template's own, else its style's"""
    st = STYLES.get(t.get('style'), STYLES['none'])
    fix = lambda L: [(x[0] if x[0] == 'rest' else float(x[0]), x[1]) for x in L]
    hem = t.get('hem_stripes')
    sleeve = t.get('sleeve_stripes')
    return (fix(hem) if hem is not None else st['hem']), (fix(sleeve) if sleeve is not None else st['sleeve'])


def hem_bands(t, hem):
    """[(y0, y1, colour, front only)] of the hem stripes on the front: stacked up from hem_y; a leading
    'rest' is a band from the bottom edge up to hem_y (the block style); front only: the stripe's third
    item 'front' (the template's own list), the back plain under it"""
    if not hem:
        return []
    own = t.get('hem_stripes') or []
    front = [len(x) > 2 and x[2] == 'front' for x in own] if len(own) == len(hem) else [False] * len(hem)
    if hem[0][0] == 'rest':
        out = [(t['hem_y'], 512, _role(t, hem[0][1]))] + _stack(t, hem[1:], t['hem_y'], t['hem_scale'], 288)
    else:
        out = _stack(t, hem, t['hem_y'], t['hem_scale'], 288)
    return [(a, b, c, f) for (a, b, c), f in zip(out, front)]


def hem_band(p, a, b, col, x0, x1, peak, back=False):
    """a hem stripe (front rows a..b) across x0..x1; peak: px it rises at the middle, straight down to the
    side seams (the Avalanche's pointed hem; 0: straight). A band at the bottom edge keeps it. back: the
    sheet's upside-down back (its hem at row 0)"""
    if not col:
        return
    peak = float(peak or 0)
    if peak <= 0:
        if back:
            p.rect(x0, 512 - b, x1, 512 - a, col)
        else:
            p.rect(x0, a, x1, b, col)
        return
    half = (x1 - x0) / 2
    off = peak * np.clip(1 - np.abs(p.xx + 0.5 - (x0 + half)) / half, 0, 1)
    py = p.yy + 0.5
    if back:
        lo, hi = 512 - b + off, (512 - a + off)
        lo = np.where(b >= 511, -1.0, lo)
    else:
        lo, hi = a - off, (b - off)
        hi = np.where(b >= 511, 513.0, hi)
    cov = np.clip(np.minimum(py - lo, hi - py) + 0.5, 0, 1) * (p.xx >= x0) * (p.xx < x1)
    p.blend(cov.astype(np.float32), col)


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


def sleeve_centre(t, row=None):
    """the middle of the sleeve stripes (px from the cuff) at a row (default sleeve_logo_y), a tilt
    included: where shoulder_at 'sleeve' puts its logo when centred"""
    t = _full(t)
    row = float(t['sleeve_logo_y'] if row is None else row)
    widths = [w for w, _ in stripe_lists(t)[1] if w != 'rest']
    x = float(t['sleeve_x']) + sum(widths) * float(t['sleeve_scale']) / 2
    tilt = float(t.get('sleeve_tilt') or 0)
    if tilt and float(t['sleeve_x']) > 0:
        turn = (row + 0.5 - float(t['sleeve_hi'])) / SLEEVE_TURN
        x += tilt * ((1 - 4 * abs((turn + 0.5) % 1.0 - 0.5)) if t.get('sleeve_slant') == 'straight'
                     else float(np.cos(2 * np.pi * turn)))
    return x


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
        p.rect(max(x, 0), 0, min(x + w, 128), PANTS_Y1, col)
        p.rect(384, max(y, WAIST_Y0), 512, min(y + w * WAIST_SCALE, 512), col)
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
    e = _entry(name)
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


def lib_fonts_dir():
    """the user's font library (every mod's: 'u:<file>'), %LOCALAPPDATA%\\NHLHitz2003\\fonts: fonts kept
    out of the repo (no licence to ship them, e.g. fan-made team lettering); a build bakes the glyphs
    into the mod's textures, so a mod never needs them to run"""
    import hitzdata
    return os.path.join(os.path.dirname(hitzdata.MODS), 'fonts')


def mod_lib_dir(mod):
    """the mod's copies of the library fonts it uses (studio/fonts/library/): a package carries them, so
    the mod stays editable without the library (the user's mods are for personal use)"""
    return os.path.join(mod_fonts_dir(mod), 'library')


def _lib_path(f, mod=None):
    """a library font's file: the user's library, else the mod's copy; or None"""
    f = os.path.basename(f)
    if not f.lower().endswith(FONT_EXT):
        return None
    for d in ([lib_fonts_dir()] + ([mod_lib_dir(mod)] if mod else [])):
        p = os.path.join(d, f)
        if os.path.isfile(p):
            return p
    return None


def keep_lib_fonts(mod):
    """every library font the mod's templates (numbers, names, arms) and menus use copied into the mod (new or
    changed ones); the count copied"""
    import filecmp
    st = {}
    if os.path.exists(_state_file(mod)):
        st = json.load(open(_state_file(mod)))
    used = {v[2:] for team in st.values() if isinstance(team, dict)
            for t in [team.get(side) or {} for side in ('home', 'away', 'alt')] + list((team.get('alt_num') or {}).values())
            for k in ('num_font', 'name_font', 'anum_font') for v in [t.get(k) or ''] if v.startswith('u:')}
    import menufonts
    used |= menufonts.lib_fonts(mod)
    n = 0
    for f in sorted(used):
        src = os.path.join(lib_fonts_dir(), os.path.basename(f))
        dst = os.path.join(mod_lib_dir(mod), os.path.basename(f))
        if os.path.isfile(src) and not (os.path.isfile(dst) and filecmp.cmp(src, dst, shallow=False)):
            os.makedirs(mod_lib_dir(mod), exist_ok=True)
            import shutil
            shutil.copyfile(src, dst)
            n += 1
    return n


_FONT_NAMES = {}


def _font_name(path):
    """a font file's own family name (cached by path and time), or its file name"""
    from PIL import ImageFont
    try:
        k = (path, os.path.getmtime(path))
    except OSError:
        return os.path.splitext(os.path.basename(path))[0]
    if k not in _FONT_NAMES:
        try:
            fam, style = ImageFont.truetype(path, 20).getname()
            _FONT_NAMES[k] = fam + ('' if style in ('Regular', 'Normal', None, '') else ' ' + style)
        except Exception:       # noqa: BLE001
            _FONT_NAMES[k] = os.path.splitext(os.path.basename(path))[0]
    return _FONT_NAMES[k]


def ttf_list(mod):
    """[{id, label}] the fonts a number or name can use: the bundled ones, then the mod's own"""
    out = [dict(id='b:' + f, label=lab, wght=ax[0] if ax else None, group='b') for f, lab, ax in BUNDLED_FONTS]
    d = lib_fonts_dir()
    if os.path.isdir(d) or (mod and os.path.isdir(mod_lib_dir(mod))):
        lib = [] if not os.path.isdir(d) else sorted((dict(id='u:' + f, label=_font_name(os.path.join(d, f)), group='u')
                      for f in os.listdir(d) if f.lower().endswith(FONT_EXT)), key=lambda x: x['label'].lower())
        have = {x['id'] for x in lib}
        md = mod_lib_dir(mod) if mod else ''
        if md and os.path.isdir(md):                    # carried by the mod, not in this library
            lib += [dict(id='u:' + f, label=_font_name(os.path.join(md, f)), group='u') for f in os.listdir(md)
                    if f.lower().endswith(FONT_EXT) and 'u:' + f not in have]
            lib.sort(key=lambda x: x['label'].lower())
        for x in lib:                                   # two fonts of one name: their files tell them apart
            if sum(y['label'] == x['label'] for y in lib) > 1:
                x['label'] += ' (%s)' % os.path.splitext(x['id'][2:])[0]
        out += lib
    d = mod_fonts_dir(mod) if mod else ''
    if d and os.path.isdir(d):
        out += [dict(id='m:' + f, label=os.path.splitext(f)[0] + ' (your font)', group='m')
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
    if kind == 'u':
        return _lib_path(f, mod)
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
    if kind == 'u':
        p = _lib_path(f, mod)
        return ImageFont.truetype(p, px) if p else None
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


def _glyph_font(fid, mod, bh, size, pad, ref):
    """the font sized so `ref` is bh * size% - 2 pad px tall (at GLYPH_SS x), and that line's top and
    bottom rows; or None"""
    probe = _ttf(fid, mod, 200)
    if probe is None:
        return None
    m = _ink(probe, ref)
    ys = np.nonzero(m.any(1))[0]
    ref_h = (ys[-1] - ys[0] + 1) if len(ys) else 200
    target = max(bh * size / 100.0 - 2 * pad, 4) * GLYPH_SS
    font = _ttf(fid, mod, max(int(round(200 * target / ref_h)), 4))
    rm = _ink(font, ref)
    rys = np.nonzero(rm.any(1))[0]
    return font, ((rys[0], rys[-1] + 1) if len(rys) else (0, rm.shape[0]))


def _layers(cols, widths):
    return [(c, float(w)) for c, w in zip(cols[1:], widths) if c and c != 'none' and float(w) > 0]


def _shear(g, slant):
    """a glyph mask (bool) leaned right by `slant` degrees (italic: its top moved right, its bottom row
    in place), wider by its height x tan"""
    t = np.tan(np.radians(float(slant)))
    H, W = g.shape
    extra = int(np.ceil(H * t))
    out = np.zeros((H, W + extra), bool)
    for y in range(H):
        dx = int(round((H - 1 - y) * t))
        out[y, dx:dx + W] = g[y]
    return out


def draw_glyphs(shape, boxes, fid, mod, cols, widths, size=100, width=100, ref='0123456789', weight=0, out=None, slant=0):
    """a digits / letters texture (RGBA uint8, `shape`) with every glyph of `boxes` drawn from the font
    `fid`: its fill (grown `weight` px: bolder) and its outlines (cols: fill, then each outline from the
    inside out; widths px each, a 'none' / '' colour or a width 0 leaves it out), as tall as its box
    (size %), its width (width %) squeezed to fit, leaned `slant` degrees (italic); drawn into `out`
    (RGBA uint8) if given"""
    SS = GLYPH_SS
    layers = _layers(cols, widths)
    weight = max(float(weight or 0), 0.0)
    pad = sum(w for _, w in layers) + weight
    bh = max(y1 - y0 for x0, y0, x1, y1 in boxes.values())
    f = _glyph_font(fid, mod, bh, size, pad, ref)
    if f is None:
        return None
    font, (top, bot) = f
    base = out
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
        lean = g.shape[0] * np.tan(np.radians(float(slant or 0)))   # what the slant adds
        room = (bw - 2 * pad) * SS - lean
        gw = max(1, int(round(min(gw, room))))
        g = np.asarray(Image.fromarray(g.astype(np.uint8) * 255).resize((gw, g.shape[0]), Image.LANCZOS)) > 127
        if slant:
            g = _shear(g, slant)
        H, W = bhh * SS, bw * SS
        canvas = np.zeros((H, W), bool)
        oy, ox = int(round((H - g.shape[0]) / 2)), int(round((W - g.shape[1]) / 2))
        sy0, sx0 = max(0, -oy), max(0, -ox)
        gy = g[sy0:sy0 + H - max(oy, 0), sx0:sx0 + W - max(ox, 0)]
        canvas[max(oy, 0):max(oy, 0) + gy.shape[0], max(ox, 0):max(ox, 0) + gy.shape[1]] = gy
        if weight:
            canvas = _grow(canvas, weight * SS)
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
    img = (np.clip(out, 0, 1) * 255).astype(np.uint8)
    if base is not None:                                  # onto another drawing (its boxes kept)
        keep = np.ones(shape[:2], bool)
        for x0, y0, x1, y1 in boxes.values():
            keep[y0:y1, x0:x1] = False
        img[keep] = base[keep]
    return img


# ------------------------------------------------------------------ the mod's own glyph boxes
# Drawn from a font file, a template's glyphs get boxes of their own instead of the game's: each as wide
# as its glyph (with its outlines and weight), the letters name_h px tall (the game's 28; real jerseys'
# names are ~38 % of the number's height: ~36 against its 99). The Studio packs them into the digits /
# letters texture row by row and backs.ini carries the boxes (num_box / name_box: 'code x0 y0 x1 y1' in
# texels, num_h / name_h); the hook (hitz_backs.c) writes them into the font's glyph table before the
# game lays the number / name out, so the game centres and spaces them itself (a glyph steps its width
# + 1 in a name, the digits 4 apart). The digits keep the game's height (99, real size: ~30 cm) and its
# two rows above the arm digits (ARM_Y). A name wider than NAME_FIT px (its steps and gaps) is set in
# the condensed letters (NAME_COND % wide, name_cond). No texture grows (a taller letters texture
# crashed the match's loader, 2026-12-06): the letters stay in the game's 256 x 128, and the condensed
# ones go into the digits texture's free room (right of the digits' last row, above the arm digits);
# for those the hook points the letters' font at the digits texture.
NAME_H_GAME, NAME_H_MAX, NAME_FIT, NAME_COND = 28, 38, 224, 72
_GW = {}


def glyph_widths(fid, mod, chars, bh, size, width, pad, ref, slant=0):
    """{char: box width px} of each glyph drawn bh tall (size %) and width % wide, leaned slant degrees,
    pad px round it"""
    key = (fid, mod, chars, bh, size, width, pad, ref, slant)
    if key in _GW:
        return _GW[key]
    f = _glyph_font(fid, mod, bh, size, pad, ref)
    out = {}
    if f is not None:
        font, (top, bot) = f
        lean = (bot - top) * np.tan(np.radians(float(slant or 0)))
        out['lean'] = int(round(lean / GLYPH_SS))          # (not a glyph: what the slant adds, px)
        for ch in chars:
            g = _ink(font, ch)
            xs = np.nonzero(g.any(0))[0]
            if len(xs):
                out[ch] = int(np.ceil(((xs[-1] - xs[0] + 1) * float(width) / 100.0 + lean) / GLYPH_SS + 2 * pad))
    _GW[key] = out
    return out


def _pack(ws, h, W, y, x0=0):
    """boxes for glyphs ws ({char: width}) in rows h tall from row y, x0..W across: ({char: box}, the end row)"""
    boxes, x = {}, x0
    for ch, w in ws.items():
        w = min(w, W - x0)
        if x + w > W:
            x, y = x0, y + h
        boxes[ch] = (x, y, x + w, y + h)
        x += w
    return boxes, (y + h if boxes else y)


def _glyph_style(t, part):
    """(font id, colours, outline widths, size %, width %, reference line, weight) of the digits / letters"""
    if part == '09':
        return (t['num_font'], numbers_colours(t), (t['num_in_w'], t['num_out_w']), t['num_size'], t['num_width'],
                '0123456789', float(t['num_wt']))
    fid = t['num_font'] if t['name_font'] == '' else ('' if t['name_font'] == 'game' else t['name_font'])
    return (fid, name_colours(t), (t['name_out_w'],), t['name_size'], t['name_width'], 'ABCDEFGHIJKLMNOPQRSTUVWXYZ',
            float(t['name_wt']))


def _slant(t, part):
    return float(t['num_slant'] if part == '09' else t['name_slant'])


def glyph_layout(t, art, sd, part, mod=None):
    """a template's own glyph boxes (drawn from a font file): dict(shape, h, boxes, cond: the condensed
    letters' boxes or None, width, cond_width) or None (the game's boxes)"""
    t = _full(t)
    fid, cols, widths, size, width, ref, wt = _glyph_style(t, part)
    raw = font_raw('%s_%s%s' % (art, sd, part))
    if not fid or raw is None:
        return None
    first, count, gh, recs = raw
    chars = ''.join(chr(first + k) for k in range(count) if recs[k][4])
    pad = sum(w for _, w in _layers(cols, widths)) + max(wt, 0)
    sl = _slant(t, part)

    def fit(w0, H, W, y, x0, ylim, floor):
        """the glyphs at width w0 %, narrowed (6 % a step, down to floor x w0) until they fit by row ylim:
        (boxes, width %, lean) or None"""
        w = float(w0)
        while w >= w0 * floor - 1e-6:
            ws = dict(glyph_widths(fid, mod, chars, H, size, w, pad, ref, sl))
            lean = ws.pop('lean', 0)
            if not ws:
                return None
            boxes, end = _pack(ws, H, W, y, x0)
            if end <= ylim:
                return boxes, w, lean
            w *= 0.94
        return None
    if part == '09':
        r = fit(width, gh, 512, 0, 0, ARM_Y - 2, 0.6)
        if r is None:
            return None
        return dict(shape=(256, 512), h=gh, boxes=r[0], cond=None, width=r[1], cond_width=r[1], lean=r[2])
    h = max(16, min(NAME_H_MAX, int(t['name_h'])))
    r = fit(width, h, 256, 0, 0, 128, 0.5)
    if r is None:
        return None
    boxes, width, lean = r
    cond, cw = None, float(width) * NAME_COND / 100.0
    free = _free09(t, art, sd, mod)
    if free:
        x0, y0, y1 = free
        c = fit(cw, h, 512, y0, x0, y1, 0.7)
        if c is not None:
            cond, cw = c[0], c[1]
    return dict(shape=(128, 256), h=h, boxes=boxes, cond=cond, width=width, cond_width=cw, lean=lean)


def _free09(t, art, sd, mod=None):
    """the digits texture's free room for the condensed letters: (x0, y0, y1), right of the digits'
    last row and above the arm digits, or None"""
    lay = glyph_layout(t, art, sd, '09', mod)
    if lay is not None:
        bs = list(lay['boxes'].values())
    else:
        raw = font_raw('%s_%s09' % (art, sd))
        if raw is None:
            return None
        bs = [(round(r[0] * 512), round(r[1] * 256), round(r[2] * 512), round(r[3] * 256)) for r in raw[3] if r[4]]
    if not bs:
        return None
    top = max(b[1] for b in bs)
    x0 = max(b[2] for b in bs if b[1] == top) + 1
    y1 = min(ARM_Y - 2, 256)
    return (x0, top, y1) if x0 < 500 and top < y1 else None


def glyph_table(t, art, sd, part, mod=None, cond=False):
    """the glyph table the game lays a template's number / name out with: font_raw's (first, count,
    height, records), the template's own boxes in it (normalised to its texture); None for the
    condensed letters if it has none"""
    raw = font_raw('%s_%s%s' % (art, sd, part))
    lay = glyph_layout(t, art, sd, part, mod)
    if raw is None or lay is None:
        return None if cond else raw
    boxes = lay['cond'] if cond else lay['boxes']
    if boxes is None:
        return None
    first, count, _, recs = raw
    H, W = (256, 512) if cond else lay['shape']        # the condensed letters: in the digits texture
    recs = list(recs)
    ln = lay.get('lean', 0)
    for ch, (x0, y0, x1, y1) in boxes.items():
        a = max(1, x1 - x0 - ln)                        # the step: the box but the slant's lean
        recs[ord(ch) - first] = (x0 / W, y0 / H, x1 / W, y1 / H, a, a)
    return (first, count, lay['h'], recs, ln)


def glyph_ini(t, art, sd, mod=None):
    """a template's own glyph boxes as backs.ini lines"""
    out = []
    for part, pre in (('09', 'num'), ('AZ', 'name')):
        lay = glyph_layout(t, art, sd, part, mod)
        if lay is None:
            continue
        ln = lay.get('lean', 0)
        box = lambda bs: ','.join('%d %d %d %d %d %d' % ((ord(c),) + b + (max(1, b[2] - b[0] - ln),)) for c, b in bs.items())
        out += ['%s_h=%d' % (pre, lay['h']), '%s_box=%s' % (pre, box(lay['boxes']))]
        if lay['cond']:
            out += ['name_cond=%s' % box(lay['cond']), 'name_fit=%d' % NAME_FIT]
    return out


def game_glyph_ini(art, sd):
    """the places of one of the game's jerseys' own digits and letters as backs.ini lines (its glyph tables), for
    a copy of it painted over another jersey, whose tables place them differently"""
    out = []
    for part, pre, W, H in (('09', 'num', 512, 256), ('AZ', 'name', 256, 128)):
        raw = font_raw('%s_%s%s' % (art, sd, part))
        if raw is None:
            continue
        first, _, h, recs = raw
        out += ['%s_h=%d' % (pre, h), '%s_box=%s' % (pre, ','.join(
            '%d %d %d %d %d %d' % (first + k, round(r[0] * W), round(r[1] * H), round(r[2] * W), round(r[3] * H), r[4])
            for k, r in enumerate(recs) if r[4]))]
    return out


def glyph_texture(t, art, sd, part, mod=None, arm=True):
    """the finished digits ('09') or letters ('AZ') texture of a template: drawn from its font, or the
    game's glyphs recoloured (RGBA uint8), or None; the digits carry the arm cells (sleeve numbers on)"""
    t = _full(t)
    if part == '09' and arm and t['anum_on']:
        g = glyph_texture(t, art, sd, part, mod, arm=False)
        a = arm_digits(t, art, sd, mod)
        return arm_cells(g, a, t) if g is not None and a else g
    nm = '%s_%s%s' % (art, sd, part)
    if part == '09':                                    # with the condensed letters, if any
        g = _glyph_texture(t, art, sd, part, mod)
        az = glyph_layout(t, art, sd, 'AZ', mod)
        if g is not None and az is not None and az['cond']:
            fid, cols, widths, size, width, ref, wt = _glyph_style(t, 'AZ')
            g = draw_glyphs(g.shape, az['cond'], fid, mod, cols, widths, size, az['cond_width'], ref, wt, g, _slant(t, 'AZ'))
        return g
    return _glyph_texture(t, art, sd, part, mod)


def _glyph_texture(t, art, sd, part, mod=None):
    nm = '%s_%s%s' % (art, sd, part)
    fid, cols, widths, size, width, ref, wt = _glyph_style(t, part)
    if fid:
        lay = glyph_layout(t, art, sd, part, mod)
        if lay is not None:
            img = draw_glyphs(lay['shape'], lay['boxes'], fid, mod, cols, widths, size, lay['width'], ref, wt, slant=_slant(t, part))
            if img is not None:
                return img
        own = font_table(nm)
        if own is not None:
            img = draw_glyphs(own[0].shape, own[1], fid, mod, cols, widths, size, width, ref, wt, slant=_slant(t, part))
            if img is not None:
                return img
    g = glyphs(t, art, sd, part)
    if g is None:
        r = texture(nm)
        g = r[0] if r is not None else None
    if g is None:
        return None
    return recolour_own(g, cols) if t.get('own_glyphs') else recolour(g, cols)


# ------------------------------------------------------------------ the name and number on the back
# In a match the game builds each player's back on the CPU (2026-12-06, read from the code): the team's
# back (<art>_<s>BAK, 256x256) with his number (sub_00149A40) and name (sub_00149B30) stamped on, each
# glyph copied 1:1 from its box in the digits / letters texture (sub_00149950, alpha all or nothing).
# The back texture is stored turned half round (its top row at the hem), and the stamp turns each glyph
# with it; seen as worn (from behind, collar up), positions count x from the left and y up from the hem,
# a glyph's bottom-left corner at (x, y):
#   number: '%d' ('%02d' for 0); one digit at x = 128 - w/2, two at x = 128 - (w1 + w2 + 4)/2, the
#           second w1 + 4 after the first; y = 135 - height/2 (height: the table's, 99)
#   name:   x = 128 - W/2, W = the sum of (width + 1) over its characters in the table (upper case;
#           ' and - count); then each A-Z is stamped and steps width + 1, anything else steps 4 unstamped
#           (so ' and - are never drawn); y = 210 - height/2 (28)
# (w: each glyph's table width; halves rounded down.) The mod moves them per team and side
# (hitz_jersey_patch.c, backs.ini written by build()): num_x / num_y / name_x / name_y px (y up), num_gap
# the digits' gap (game 4: e = gap - 4 more, the first digit e/2 left, the second e - e/2 right), name_gap
# each step's gap (game 1: e = gap - 1 more per character, the whole name -(e * its characters in the
# table)/2, rounded down).
BACK_GAME = dict(num_cx=128, num_cy=135, num_gap=4, name_cx=128, name_cy=210, name_gap=1, name_step=4)
BACK_KEYS = ('num_x', 'num_y', 'num_gap', 'name_x', 'name_y', 'name_gap')
_FONT_RAW = {}


def font_raw(name):
    """a digits / letters texture's glyph table: (first char, count, height, [(u0, v0, u1, v1, width,
    advance)]) or None"""
    import struct
    import lzss
    if name in _FONT_RAW:
        return _FONT_RAW[name]
    buf, ents = _bundle()
    e = _entry(name)
    out = None
    if e:
        o, u, p = e
        d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
        i = d.find(b'FONT')
        if i >= 0:
            b = d[i + 8:i + 8 + struct.unpack_from('<I', d, i + 4)[0]]
            first, count, height = struct.unpack_from('<3H', b, 0)
            recs = [struct.unpack_from('<4f2H', b, 8 + 20 * k) for k in range(count)]
            out = (first, count, height, recs)
    _FONT_RAW[name] = out
    return out


def _glyph_rec(raw, ch):
    first, count, _, recs = raw[:4]
    k = ord(ch.upper()) - first
    return recs[k] if 0 <= k < count else None


def name_plate(t):
    """the box behind the name (name_plate): [(x0, y0, x1, y1, colour)] on the back as stored, its outline then its
    fill. Part of the back's picture, so one width for every player; it follows the name's place and letters' height"""
    t = _full(t)
    if not t['name_plate']:
        return []
    letters = name_colours(t)[0]
    far = lambda a, b: float(np.abs(rgb(a) - rgb(b)).sum())
    fill = t['name_plate_fill'] or max((c for c in (t['c2'], t['c3'], t['c4'], '#F4F4F4', '#1A1A1A') if c and c != 'none' and far(c, t['body']) > 0.3),
                                       key=lambda c: far(c, letters))          # automatic: what the letters show best on
    line = t['name_plate_line'] or letters
    ttf = t['num_font'] if t['name_font'] == '' else t['name_font'] != 'game'
    h = (int(t['name_h']) if ttf else 28) + 2 * int(t['name_plate_pad'])
    w, lw = int(t['name_plate_w']), 0 if line == 'none' else int(t['name_plate_line_w'])
    x0 = BACK_GAME['name_cx'] - int(t['name_x']) - w // 2
    y0 = BACK_GAME['name_cy'] + int(t['name_y']) - h // 2
    x1, y1 = x0 + w, y0 + h
    out = [(x0, y0, x1, y0 + lw, line), (x0, y1 - lw, x1, y1, line), (x0, y0, x0 + lw, y1, line), (x1 - lw, y0, x1, y1, line)] if lw else []
    return out + ([(x0 + lw, y0 + lw, x1 - lw, y1 - lw, fill)] if fill != 'none' else [])


def plate_on(back, t):
    """the box behind the name on one of the game's own backs (uint8), on the cloth's folds; as it is without one"""
    rects = name_plate(t)
    if not rects:
        return back
    p = Paint(white_bases()[1], DEFAULTS['weave'])
    out, m = np.array(back, np.uint8), np.zeros(p.sh.shape, bool)
    for r in rects:
        p.rect(*r)
        m |= (p.xx >= r[0]) & (p.xx < r[2]) & (p.yy >= r[1]) & (p.yy < r[3])
    out[m, :3] = (np.clip(p.out(), 0, 1) * 255).astype(np.uint8)[m]
    return out


def back_tables(t, art, sd, mod=None):
    """(digits, letters, condensed letters) tables of a template, for back_layout"""
    return (glyph_table(t, art, sd, '09', mod), glyph_table(t, art, sd, 'AZ', mod),
            glyph_table(t, art, sd, 'AZ', mod, cond=True))


def name_span(name_raw, name, gap):
    """how wide a name is set (each character in the table: its width + gap)"""
    first, count = name_raw[:2]
    return sum(_glyph_rec(name_raw, c)[4] + gap for c in name if 0 <= ord(c.upper()) - first < count)


def back_layout(t, num_raw, name_raw, number, name, name_cond=None):
    """where the game stamps a player's number and name on the back, with the template's moves:
    [(part '09' / 'AZ', glyph record, x, y)] (x from the left, y up from the bottom); a name wider than
    NAME_FIT in name_raw is set in name_cond (the condensed letters) if given"""
    t = _full(t)
    npart = 'AZ'
    if name_cond is not None and name_raw is not None and name and name_span(name_raw, name, int(t['name_gap'])) > NAME_FIT:
        name_raw, npart = name_cond, '09'                # the condensed letters live in the digits texture
    out = []
    lean = lambda raw: (raw[4] // 2) if raw is not None and len(raw) > 4 else 0
    if num_raw is not None and number is not None:
        s = '%02d' % number if number == 0 else '%d' % number
        h = num_raw[2]
        y = BACK_GAME['num_cy'] - (h >> 1) + int(t['num_y'])
        r1 = _glyph_rec(num_raw, s[0])
        if len(s) == 1 and r1:
            out.append(('09', r1, BACK_GAME['num_cx'] - (r1[4] >> 1) + int(t['num_x']) - lean(num_raw), y))
        elif len(s) >= 2:
            r2 = _glyph_rec(num_raw, s[1])
            if r1 and r2:
                e = int(t['num_gap']) - BACK_GAME['num_gap']
                x0 = BACK_GAME['num_cx'] - ((r1[4] + r2[4] + 4) >> 1) + int(t['num_x']) - lean(num_raw)
                out.append(('09', r1, x0 - (e // 2), y))
                out.append(('09', r2, x0 + r1[4] + 4 + e - (e // 2), y))
    if name_raw is not None and name:
        first, count, h = name_raw[:3]
        inside = [c for c in name if 0 <= ord(c.upper()) - first < count]
        W = sum(_glyph_rec(name_raw, c)[4] + 1 for c in inside)
        e = int(t['name_gap']) - BACK_GAME['name_gap']
        x = BACK_GAME['name_cx'] - (W >> 1) + int(t['name_x']) - ((e * len(inside)) // 2) - lean(name_raw)
        y = BACK_GAME['name_cy'] - (h >> 1) + int(t['name_y'])
        for c in name:
            if c.isascii() and c.isalpha():
                r = _glyph_rec(name_raw, c)
                if r:
                    out.append((npart, r, x, y))
                x += (r[4] if r else 0) + 1 + e
            else:
                x += BACK_GAME['name_step'] + e
    return out


def compose_back(back, glyphs, layout):
    """the back (float RGB 0..1 or RGBA uint8, 256x256, as stored: turned half round) with the layout's
    glyphs stamped on as the game does (each glyph's box copied 1:1, its opaque pixels only, upright as
    worn); glyphs: {'09': RGBA, 'AZ': RGBA}"""
    out = np.array(back, np.float32)
    if out.max() > 1.5:
        out = out / 255.0
    out = out[::-1, ::-1, :3].copy()                    # as worn
    H = out.shape[0]
    for part, rec, x, y in layout:
        g = glyphs.get(part)
        if g is None:
            continue
        gh, gw = g.shape[:2]
        u0, v0, u1, v1 = rec[:4]
        sx, sy, sw, sh = int(gw * u0), int(gh * v0), int(gw * (u1 - u0)), int(gh * (v1 - v0))
        top = H - y - sh                                  # y counts up from the bottom
        src = g[sy:sy + sh, sx:sx + sw]
        for r in range(src.shape[0]):
            yy = top + r
            if not 0 <= yy < H:
                continue
            row = src[r]
            for c in np.nonzero(row[:, 3] >= 128)[0]:
                xx = x + c
                if 0 <= xx < out.shape[1]:
                    out[yy, xx] = row[c, :3] / 255.0
    return out[::-1, ::-1].copy()                       # stored again


SAMPLE_NAME, SAMPLE_NUMBER = 'MCDAVID', 97


def back_with_name(mod, art, sd, t, back, name=SAMPLE_NAME, number=SAMPLE_NUMBER):
    """a template's back with a player's name and number on it, as the game prints them"""
    glyphs = {p: glyph_texture(t, art, sd, p, mod) for p in ('09', 'AZ')}
    tb = back_tables(t, art, sd, mod)
    lay = back_layout(t, tb[0], tb[1], number, name, tb[2])
    return compose_back(back, glyphs, lay)


def arms_with_number(mod, art, sd, t, number=SAMPLE_NUMBER):
    """what a template's arms show for a number (RGBA, ARM_H x ARM_A), or None (no sleeve numbers)"""
    arm = arm_digits(t, art, sd, mod)
    return arm_picture(arm, t, number) if arm else None


def backs_ini(t, art=None, sd=None, mod=None):
    """a template's moves as backs.ini lines (only those off the game's), and its sleeve numbers"""
    t = _full(t)
    mv = {k: int(t[k]) for k in BACK_KEYS}
    if art:                                             # a slanted glyph leans right of its step: back by half
        for part, k in (('09', 'num_x'), ('AZ', 'name_x')):
            lay = glyph_layout(t, art, sd, part, mod)
            if lay is not None:
                mv[k] -= lay.get('lean', 0) // 2
    out = ['%s=%d' % (k, mv[k]) for k in BACK_KEYS if mv[k] != DEFAULTS[k]]
    if art:
        out += glyph_ini(t, art, sd, mod)
    if art and t['anum_on']:
        out += arm_ini(t, arm_digits(t, art, sd, mod))
    return out


# ------------------------------------------------------------------ numbers on the arms
# The skater models carry two quads on each upper arm, side by side: NUMBER_10 (the tens) and NUMBER_01
# (the ones), about 6 cm wide and 10 cm tall each, sharing their middle edge (and its vertices: each arm
# shows one stretch of texture). The game never draws them (no texture). The mod's sleeve numbers
# (hitz_backs.c) draw them from the player's own back, made ARM_ROWS rows taller: the back is a linear
# texture (texture coordinates in texels, no mipmaps) and the game's stamp counts rows from the start of
# its memory, so the rows below it change nothing of the back. Rows 257..288, cols 1..38 hold the arm
# window (38 x 32 texels; row 256, row 289 and col 0, col 39 stay clear so nothing bleeds in), at the
# jersey's own resolution (~3.2 texels a cm on the sleeve and the back's number alike, measured on the
# meshes 2026-12-06): 12 x 10 cm. When the game stamps a player's number on his back, the hook stamps his
# sleeve number into the window with the game's own stamp, digit by digit, from the arm digits the Studio
# draws into the digits texture below its glyph boxes (digit d at x = 38 d + 1, y = ARM_Y, arm_h tall,
# its own width). Seen from outside, the arm reads a (0 at the tens' outer edge .. 38 at the ones') by b
# (0 at the top .. 32): the digits centred, (38 - total) / 2 + arm_x from the tens' edge, total = the
# widths and the gaps, (32 - h) / 2 - arm_y from the top; the window holds it turned half round (the
# stamp turns glyphs so: col 38 - a, row 288 - b). The rows round the digits are transparent (and in the
# sleeve's colour and grain under that).
ARM_A, ARM_H, ARM_PITCH, ARM_Y, ARM_ROWS = 38, 32, 38, 200, 34
_ARM_MAP = {}


def arm_strip(m):
    """{vertex: (s, t)} of a skater mesh's arm quads: s 0 the tens' outer edge, 0.5 the shared edge, 1 the
    ones' outer edge; t 0 the top (each quad's wider end), 1 the bottom"""
    P = np.array(m['positions']).reshape(-1, 3)
    q01 = np.array(m['parts']['NUMBER_01']).reshape(-1, 3)
    q10 = np.array(m['parts']['NUMBER_10']).reshape(-1, 3)
    out = {}

    def quads(tris):                                    # pairs of triangles -> 4-vertex sets
        sets = [set(t) for t in tris.tolist()]
        return [sets[i] | sets[i + 1] for i in range(0, len(sets), 2)]
    for a in quads(q01):
        b = next(x for x in quads(q10) if len(x & a) == 2)
        shared = sorted(a & b)
        ones, tens = sorted(a - b), sorted(b - a)
        near = lambda v, pool: min(pool, key=lambda o: np.linalg.norm(P[v] - P[o]))
        rows = [(v, near(v, ones), near(v, tens)) for v in shared]
        wide = [np.linalg.norm(P[v] - P[o]) + np.linalg.norm(P[v] - P[t]) for v, o, t in rows]
        top = int(np.argmax(wide))                      # the top pair is the wider one
        for k, (v, o, tn) in enumerate(rows):
            tt = 0.0 if k == top else 1.0
            out[v] = (0.5, tt)
            out[o] = (1.0, tt)
            out[tn] = (0.0, tt)
    return out


def arm_colours(t):
    t = _full(t)
    f, i, o = numbers_colours(t)
    return t['anum_fill'] or f, t['anum_in'] or i, t['anum_out'] or o


def arm_digits(t, art, sd, mod=None):
    """the arm digits of a template: {digit: RGBA ARM_H x w, the digit's own columns} or None (off)"""
    t = _full(t)
    if not t['anum_on']:
        return None
    h = max(12, min(ARM_H, int(round(ARM_H * float(t['anum_size']) / 100))))
    wmax = (ARM_A - int(t['anum_gap'])) // 2            # two digits and their gap fit the arm
    fid = t['anum_font'] or t['num_font']
    if fid == 'game':
        fid = ''
    cells = {}
    if fid:
        boxes = {str(d): (40 * d, 0, 40 * d + wmax, h) for d in range(10)}
        img = draw_glyphs((h, 400), boxes, fid, mod, arm_colours(t), (t['anum_in_w'], t['anum_out_w']),
                          100, t['anum_width'], slant=_slant(t, '09'))
        if img is not None:
            for d in range(10):
                cells[d] = img[:, 40 * d:40 * d + wmax]
    if not cells:                                       # the team's own 2003 digits, made smaller
        g = glyph_texture(t, art, sd, '09', mod, arm=False)
        raw = font_raw('%s_%s09' % (art, sd))
        if g is None or raw is None:
            return None
        gh, gw = g.shape[:2]
        for d in range(10):
            r = _glyph_rec(raw, str(d))
            if not r:
                continue
            sx, sy, sw, sh = int(gw * r[0]), int(gh * r[1]), int(gw * (r[2] - r[0])), int(gh * (r[3] - r[1]))
            c = g[sy:sy + sh, sx:sx + sw].astype(np.float32)
            if c.size == 0:
                continue
            w = max(1, min(wmax, int(round(sw * h / max(sh, 1) * float(t['anum_width']) / 100))))
            c[..., :3] *= c[..., 3:4] / 255.0           # premultiplied, then the alpha all or nothing
            sm = np.stack([np.asarray(Image.fromarray(c[..., k]).resize((w, h), Image.LANCZOS)) for k in range(4)], -1)
            al = np.clip(sm[..., 3], 0, 255)
            rgb_ = np.clip(sm[..., :3] / np.maximum(al[..., None] / 255.0, 1e-3), 0, 255)
            cells[d] = np.dstack([rgb_, np.where(al >= 128, 255, 0)]).astype(np.uint8)
    out = {}
    for d, c in cells.items():
        xs = np.nonzero((c[..., 3] >= 128).any(0))[0]
        if len(xs):
            out[d] = c[:, xs[0]:xs[-1] + 1]
    return out or None


def arm_cells(g09, arm, t):
    """the digits texture with the arm digits drawn below its glyph boxes (digit d at x = 38 d + 1)"""
    g = np.array(g09, np.uint8)
    g[ARM_Y:ARM_Y + ARM_H, 0:10 * ARM_PITCH] = 0
    for d, D in arm.items():
        h, w = D.shape[:2]
        g[ARM_Y:ARM_Y + h, ARM_PITCH * d + 1:ARM_PITCH * d + 1 + w] = D
    return g


def arm_layout(arm, t, number):
    """the arm digits' places for a number, as the hook works them out: [(digit, a, b)] (a from the tens'
    outer edge, b from the top), or []"""
    t = _full(t)
    s = '%02d' % number if number == 0 else '%d' % number
    ds = [int(c) for c in s]
    if any(d not in arm for d in ds):
        return []
    gap = int(t['anum_gap'])
    h = next(iter(arm.values())).shape[0]
    total = sum(arm[d].shape[1] for d in ds) + gap * (len(ds) - 1)
    if total > ARM_A:
        return []
    a = min(max((ARM_A - total) // 2 + int(t['anum_x']), 0), ARM_A - total)
    b = min(max((ARM_H - h) // 2 - int(t['anum_y']), 0), ARM_H - h)
    out = []
    for d in ds:
        out.append((d, a, b))
        a += arm[d].shape[1] + gap
    return out


def arm_picture(arm, t, number):
    """what the arms show for a number: RGBA ARM_H x ARM_A (seen from outside, the tens' edge left)"""
    out = np.zeros((ARM_H, ARM_A, 4), np.uint8)
    for d, a, b in arm_layout(arm, t, number):
        D = arm[d]
        m = D[..., 3] >= 128
        out[b:b + D.shape[0], a:a + D.shape[1]][m] = D[m]
    return out


def arm_rows(sheet, back):
    """the back made ARM_ROWS rows taller (RGBA uint8): the rows below it transparent, in the sleeve's colour
    and grain (from the jersey round the arm quads)"""
    if '_g' not in _ARM_MAP:
        m = skater_mesh()
        P = np.array(m['positions']).reshape(-1, 3)
        U = np.array(m['uvs'], np.float32)
        arm = arm_strip(m)
        jv = np.array(sorted(set(np.array(m['parts']['pjersey']).ravel().tolist())))
        uvs = []
        for side in (1, -1):                            # each arm: the jersey vertices nearest its quads
            vs = [v for v in arm if np.sign(P[v][1]) == side] or list(arm)
            d = np.linalg.norm(P[jv] - P[vs].mean(0), axis=1)
            uvs += U[jv[np.argsort(d)[:4]]].tolist()
        _ARM_MAP['_g'] = np.array(uvs)
    s = np.asarray(sheet, np.float32)
    s = s / 255.0 if s.max() > 1.5 else s
    H, W = s.shape[:2]
    col = np.median(np.array([s[min(H - 1, int(v * H)), min(W - 1, int(u * W)), :3] for u, v in _ARM_MAP['_g']]), 0)
    u, v = np.median(_ARM_MAP['_g'], 0)
    y0 = min(max(int(v * H) - ARM_ROWS // 2, 0), H - ARM_ROWS)
    b = np.asarray(back, np.float32)
    b = b / 255.0 if b.max() > 1.5 else b
    bw = b.shape[1]
    reps = -(-bw // 40)
    grain = np.tile(s[y0:y0 + ARM_ROWS, min(max(int(u * W) - 20, 0), W - 40):][:, :40, :3], (1, reps, 1))[:, :bw]
    dev = grain - col
    dev[np.abs(dev).max(-1) > 0.08] = 0
    rows = np.clip(col + dev, 0, 1)
    out = np.zeros((b.shape[0] + ARM_ROWS, bw, 4), np.uint8)
    out[:b.shape[0], :, :3] = (np.clip(b[..., :3], 0, 1) * 255).round()
    out[:b.shape[0], :, 3] = 255
    out[b.shape[0]:, :, :3] = (rows * 255).round()
    return out


def arm_ini(t, arm):
    """a template's arm lines for backs.ini (the hook's layout: the digits' height and widths, the gap, the
    moves)"""
    if not arm:
        return []
    t = _full(t)
    h = next(iter(arm.values())).shape[0]
    return ['arm=1', 'arm_h=%d' % h, 'arm_w=%s' % ','.join(str(arm[d].shape[1] if d in arm else 0) for d in range(10)),
            'arm_gap=%d' % int(t['anum_gap']), 'arm_x=%d' % int(t['anum_x']), 'arm_y=%d' % int(t['anum_y'])]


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
    'COL': _pair('classic', '#6F263D', '#236192', W_, '#236192',
                 hem_stripes=[('rest', 'c2'), (5, 'c3')], hem_y=488, hem_peak=30, hem_peak_back=30),   # pointed hem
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


_GAME_ALT_ON = {}


def game_alt_on(slot):
    """the game offers this team slot an alternate out of the box (the disc's teams.db byte 185 is 3)"""
    if slot not in _GAME_ALT_ON:
        import hitzdata
        p = os.path.join(hitzdata.XBOX_FE, 'teams.db')
        b = open(p, 'rb').read() if os.path.exists(p) else b''
        o = slot * hitzdata.TEAM_SIZE + 185
        _GAME_ALT_ON[slot] = o < len(b) and b[o] >= 3
    return _GAME_ALT_ON[slot]


ALT_MODES = ('off', 'game', 'template')


def alt_default(ab):
    """a team's alternate as the game has it: its own where the game offers one, else none"""
    import nhl
    slot = nhl.SLOT_OF[ab]
    return 'game' if game_alt_on(slot) and game_has_alt(logos.SLOT_ART[slot][0]) else 'off'


def _pick_of(ab, code):
    """a team's saved alt_pick if the game has that jersey, else '' (its own alternate)"""
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    return code if code and code != '3' and any(j['code'] == code for j in game_jerseys(art)) else ''


def team_state(mod, ab):
    """{'mode': 'template' | 'keep', 'home': {...}, 'away': {...}, 'alt_mode': 'off' | 'game' | 'template',
    'alt': {...}} for an NHL team in this mod (alt: the alternate jersey's template, the home one to start)"""
    st = {}
    f = _state_file(mod)
    if os.path.exists(f):
        st = json.load(open(f)).get(ab, {})
    tp = TEMPLATES.get(ab) or _pair('classic', '#1F3F7A', W_, W_, '#1F1F1F')
    am = st.get('alt_mode')
    return dict(mode=st.get('mode', 'template' if ab in GENERATE else 'keep'),
                alt_mode=am if am in ALT_MODES else alt_default(ab),
                alt=dict(DEFAULTS, **dict(tp['home'], **migrate(st.get('alt') or st.get('home', {})))),
                alt_pick=_pick_of(ab, st.get('alt_pick')),
                alt_kit={c: clean_kit(k) for c, k in (st.get('alt_kit') or {}).items() if clean_kit(k)},
                alt_num={c: clean_num(k) for c, k in (st.get('alt_num') or {}).items()},
                goalie=st.get('goalie', goalie_default(ab)),
                goalie_cols=goalie_raw(st.get('goalie_cols')), goalie_style=st.get('goalie_style', 'baseline'),
                goalie_pattern=st.get('goalie_pattern', ''), goalie_wear=st.get('goalie_wear', 1.0),
                goalie_look=st.get('goalie_look', ''), goalie_mask=st.get('goalie_mask', ''),
                goalie_mask_logo=st.get('goalie_mask_logo', ''), goalie_mask_img=st.get('goalie_mask_img', ''),
                goalie_mask_outline=bool(st.get('goalie_mask_outline')),
                goalie_mask_size=st.get('goalie_mask_size', 1.0), goalie_mask_dx=st.get('goalie_mask_dx', 0),
                goalie_mask_dy=st.get('goalie_mask_dy', 0),
                alt_gear='own' if st.get('alt_gear') == 'own' else 'team', alt_goalie=st.get('alt_goalie'),
                home=dict(DEFAULTS, **dict(tp['home'], **migrate(st.get('home', {})))),
                away=dict(DEFAULTS, **dict(tp['away'], **migrate(st.get('away', {})))))


def save_state(mod, ab, state):
    f = _state_file(mod)
    os.makedirs(os.path.dirname(f), exist_ok=True)
    allst = json.load(open(f)) if os.path.exists(f) else {}
    allst[ab] = dict(mode=state['mode'], goalie=state.get('goalie', goalie_default(ab)),
                     home=state['home'], away=state['away'])
    if state.get('alt_mode') in ALT_MODES:      # the alternate jersey: off, the game's own, or its template
        allst[ab]['alt_mode'] = state['alt_mode']
    if state.get('alt_pick'):                   # which of the game's jerseys 'game' is ('' its own alternate)
        allst[ab]['alt_pick'] = state['alt_pick']
    kits = {c: clean_kit(k) for c, k in (state.get('alt_kit') or {}).items() if clean_kit(k)}
    if kits:                                    # the gloves' and helmet's colours, per jersey of the game's
        allst[ab]['alt_kit'] = kits
    if state.get('alt_num'):                    # its numbers and names, the same way
        allst[ab]['alt_num'] = {c: clean_num(k) for c, k in state['alt_num'].items()}
    if state.get('alt'):
        allst[ab]['alt'] = state['alt']
    if state.get('alt_gear') == 'own':          # the alternate's own goalie gear, and its design (kept when off)
        allst[ab]['alt_gear'] = 'own'
    if state.get('alt_goalie'):
        allst[ab]['alt_goalie'] = {k: v for k, v in state['alt_goalie'].items() if k in GOALIE_KEYS}
    if state.get('goalie_cols'):
        allst[ab]['goalie_cols'] = state['goalie_cols']
    if state.get('goalie_style'):
        allst[ab]['goalie_style'] = state['goalie_style']
    if state.get('goalie_pattern'):
        allst[ab]['goalie_pattern'] = state['goalie_pattern']
    if state.get('goalie_look') not in (None, ''):          # the look's number, or 'custom': every region
        allst[ab]['goalie_look'] = state['goalie_look']
    for k in ('goalie_mask', 'goalie_mask_logo', 'goalie_mask_img', 'goalie_mask_outline'):   # the helmet's own design, its logo
        if state.get(k):
            allst[ab][k] = state[k]
    for k, d in (('goalie_mask_size', 1.0), ('goalie_mask_dx', 0), ('goalie_mask_dy', 0)):   # the logo's size and place, off the usual
        if state.get(k) not in (None, '', d):
            allst[ab][k] = float(state[k])
    if state.get('goalie_wear') is not None:
        allst[ab]['goalie_wear'] = float(state['goalie_wear'])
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
    sheet, back = paint_template(t, sheet_base, crest, shoulder, pant), paint_template_back(t, back_base)
    return sheet, back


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
    """the game's own texture for a team (side 'h' / 'a' ...), as a picture"""
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    r = texture(('HE%s%sA' % (art, side)) if part == 'HE' else '%s_%s%s' % (art, side, part))
    return Image.fromarray(r[0]) if r else None


# One of the game's jerseys as the alternate keeps its cloth; its gloves (an area of the sheet of their own) and
# its helmet (a texture of its own) can take colours: st['alt_kit'][<jersey code>] = {KIT_KEYS: '#hex'}, a key
# that is missing as the game has it. Painted as a template's are.
KIT_KEYS = ('gloves', 'glove_cuff', 'glove_fingers', 'helmet')


def clean_kit(kit):
    return {k: v for k, v in (kit or {}).items() if k in KIT_KEYS and re.fullmatch(r'#[0-9A-Fa-f]{6}', str(v))}


def _hand(sheet):
    """the colour of a sheet's gloves (the cuff's right half: no maker's marks), '#hex'"""
    return '#%02X%02X%02X' % tuple(int(v) for v in np.median(sheet[494:506, 50:120, :3].reshape(-1, 3), 0))


def kit_sheet(sheet, kit):
    """a sheet (RGBA uint8) with its gloves painted in a kit's colours, or None (left as they are)"""
    if not any(k in kit for k in KIT_KEYS[:3]):
        return None
    shade = white_bases()[0].copy()
    glove_plain(shade)
    p = Paint(shade)
    glove_paint(p, dict(dict(gloves=_hand(sheet), glove_cuff='', glove_fingers=''), **kit))
    x0, y0, x1, y1 = GLOVE
    out = np.array(sheet, np.uint8)
    out[y0:y1, x0:x1, :3] = (np.clip(p.out()[y0:y1, x0:x1, :3], 0, 1) * 255).round()
    return out


def kit_helmet(kit):
    """the helmet in a kit's colour (a plain shell, its 2003 marks gone), or None (left as it is)"""
    return paint_helmet({'helmet': kit['helmet']}) if 'helmet' in kit else None


# Its numbers, name and sleeve numbers can be the mod's too: st['alt_num'][<jersey code>] = {on, the template keys of
# the Numbers tab (NUM_KEYS), body c2 c3 c4: the jersey's colours, for the automatic ones}; off: the game's. Drawn as a
# template's, from the jersey's own digits and letters (its code in place of the side's letter in their names).
NUM_KEYS = tuple(k for k in DEFAULTS if k.startswith(('num_', 'name_', 'anum_')))


def clean_num(st):
    """a saved alt_num entry with every key"""
    return dict({k: DEFAULTS[k] for k in NUM_KEYS + TEAM_ROLES}, on=bool(st.get('on')), **{k: st[k] for k in NUM_KEYS + TEAM_ROLES if k in st})


def _glyph_layers(arr):
    """a digits / letters texture's colours from the inside out: ([their most common RGB], per pixel its layer or -1).
    Close shades are one colour (a fill has some); a rare one between two goes to the nearer"""
    a = np.asarray(arr)
    alpha = a[..., 3] > 127
    px = a[alpha][:, :3].astype(np.int32)
    lay = np.full(alpha.shape, -1, np.int32)
    if not len(px):
        return [], lay
    cols, inv, counts = np.unique(px, axis=0, return_inverse=True, return_counts=True)
    inv = inv.reshape(-1)
    mids, share = [], []
    for c in np.argsort(-counts):
        d = [np.linalg.norm(cols[c] - m) for m in mids]
        if d and min(d) < 72:
            share[int(np.argmin(d))] += counts[c]
        else:
            mids.append(cols[c]); share.append(counts[c])
    keep = sorted(np.argsort(share)[::-1][:3], key=lambda n: -share[n])
    mids = [mids[n] for n in keep if share[n] > 0.04 * len(px)] or [mids[keep[0]]]
    nearest = lambda: np.argmin(np.stack([np.linalg.norm(cols - m, axis=1) for m in mids]), 0)[inv]
    near = nearest()
    if len(mids) == 3:                                   # the blur between two colours is no outline of its own
        for n in range(3):
            lo, hi = (mids[i].astype(np.float32) for i in range(3) if i != n)
            t = float(np.dot(mids[n] - lo, hi - lo) / max(1.0, float(np.dot(hi - lo, hi - lo))))
            off = float(np.linalg.norm(lo + t * (hi - lo) - mids[n]))
            m = np.zeros(alpha.shape, bool)
            m[alpha] = near == n
            solid = (m[1:, 1:] & m[:-1, 1:] & m[1:, :-1] & m[:-1, :-1]).sum() / max(1, m.sum())   # a real one is a band
            if 0.1 < t < 0.9 and off < (51 if solid < 0.05 else 30 if solid < 0.15 else 6 if solid < 0.26 else 0):
                del mids[n]
                near = nearest()
                break
    depth, cur = np.zeros(alpha.shape, np.int32), alpha.copy()
    for _ in range(11):
        cur = ~_dil(~cur, 1) & alpha
        depth += cur
    dp = depth[alpha]
    order = sorted(range(len(mids)), key=lambda n: -dp[near == n].mean() if (near == n).any() else 0)
    lay[alpha] = np.array([order.index(n) for n in range(len(mids))])[near]
    return [mids[n] for n in order], lay


def _hex(c):
    return '#%02X%02X%02X' % tuple(int(v) for v in c)


def drawn_num(st):
    """an alt_num entry to draw with (glyph_texture ...): the jersey's own glyphs recoloured by recolour_own"""
    return dict(clean_num(st), own_glyphs=True)


def glyph_colours(arr):
    """a digits / letters texture's [fill, inner outline, outer outline], 'none' where it has fewer"""
    out = [_hex(c) for c in _glyph_layers(arr)[0]] or ['#F4F4F4']
    return out + ['none'] * (3 - len(out))


def recolour_own(arr, cols):
    """one of the game's jerseys' digits / letters with the colours that were changed (cols: fill, inner, outer): a
    colour still its own leaves its pixels as they are; 'none': an inner outline takes the colour inside it, the
    outer one turns see-through"""
    mids, lay = _glyph_layers(arr)
    out = np.array(arr, np.uint8)
    cols = list(cols)[:len(mids)]
    for n, c in enumerate(cols):
        if c and c != 'none' and c.upper() == _hex(mids[n]):
            continue
        m = lay == n
        if not c or c == 'none':
            if n == len(mids) - 1 and n:
                out[m, 3] = 0
                continue
            cols[n] = c = cols[n - 1] if n else _hex(mids[0])
        shade = out[m][:, :3].astype(np.float32) @ W3 - float(np.array(mids[n], np.float32) @ W3)   # its shading kept
        out[m, :3] = np.clip(rgb(c) * 255 + shade[:, None] * 0.6, 0, 255)
    return out


def num_start(art, code, chips):
    """an alt_num entry to start from: the jersey's own digits and letters in their own colours"""
    n, l = (glyph_colours(texture('%s_%s%s' % (art, code, p))[0]) for p in ('09', 'AZ'))
    c = (chips + chips[:1] * 4)[:4] if chips else [DEFAULTS[k] for k in TEAM_ROLES]
    return clean_num(dict(zip(TEAM_ROLES, c), on=True, num_fill=n[0], num_in=n[1], num_out=n[2], name_fill=l[0], name_out=l[1]))


def game_preview(mod, ab, code, kit=None, num=None, names=None):
    """one of the game's jerseys as the editor shows it: as the template preview (sheet, back at 520, helmet below it,
    the arms beside it: RGBA), in its kit's colours, with the name and number of names on it"""
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    tex = {p: texture(p % (art, code)) for p in PARTS}
    if tex[PARTS[0]] is None:
        return None
    kit, num = clean_kit(kit), drawn_num(num) if num and num.get('on') else None
    sheet, back = tex[PARTS[0]][0], tex['%s_%sBAK'][0]
    painted, hel = kit_sheet(sheet, kit), kit_helmet(kit)
    if num:
        back = plate_on(back, num)
    if names:
        t, name, number = num or DEFAULTS, names.get('name', SAMPLE_NAME), names.get('number', SAMPLE_NUMBER)
        bk = np.asarray(back, np.float32)[..., :3] / 255
        if num:
            bk = back_with_name(mod, art, code, t, bk, name, number)
        else:
            raw = [font_raw('%s_%s%s' % (art, code, p)) for p in ('09', 'AZ')]
            bk = compose_back(bk, {p: tex['%%s_%%s%s' % p][0] for p in ('09', 'AZ')}, back_layout(t, raw[0], raw[1], number, name))
        back = (np.clip(bk, 0, 1) * 255).astype(np.uint8)
    out = Image.new('RGBA', (776, 512), (29, 32, 38, 255))
    out.paste(Image.fromarray(sheet if painted is None else painted).convert('RGB'), (0, 0))
    out.paste(Image.fromarray(back).convert('RGB'), (520, 0))
    out.paste(Image.fromarray(tex['HE%s%sA'][0] if hel is None else hel).convert('RGB'), (520, 264))
    arm = arms_with_number(mod, art, code, num, names.get('number', SAMPLE_NUMBER)) if num and names else None
    if arm is not None:
        out.paste(Image.fromarray(arm), (656, 264))
    return out


def jersey_colours(art, code):
    """one of the game's jerseys' colours for the editor: {hand, shell (as the game has them), chips: its main ones,
    num: the numbers to start from (num_start)}"""
    s, he = texture('%s_%s' % (art, code)), texture('HE%s%sA' % (art, code))
    if s is None:
        return {}
    px = np.concatenate([s[0][288:512, 128:384, :3].reshape(-1, 3), s[0][0:128, 384:512, :3].reshape(-1, 3)]).astype(np.int32)
    chips = []
    q = Image.fromarray(px.reshape(-1, 256, 3).astype(np.uint8)).quantize(16, Image.MEDIANCUT)
    pal = q.getpalette()
    for n, i in sorted(q.getcolors(), reverse=True):        # the shades of one colour once (the most of it)
        c = np.array(pal[3 * i:3 * i + 3])
        if n > px.shape[0] * 0.012 and all(np.abs(c - d).max() > 48 and _hue_far(c, d) for d in chips):
            chips.append(c)
    hexc = lambda c: '#%02X%02X%02X' % tuple(int(v) for v in c)
    shell = np.median(he[0][..., :3][helmet_base()[1]], 0) if he is not None else (128, 128, 128)
    chips = [hexc(c) for c in chips[:7]]
    return dict(hand=_hand(s[0]), shell=hexc(shell), chips=chips, num=num_start(art, code, chips))


def _hue_far(c, d):
    """two colours differ in more than their shade (a fold's shadow is the same cloth)"""
    a, b = c / max(np.linalg.norm(c), 1), d / max(np.linalg.norm(d), 1)
    return float(a @ b) < 0.985 or abs(int(c.max()) - int(d.max())) > 110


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
        for h, (o, u, p) in ents.items():
            d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
            for c in img_chunks.chunks(d):
                m = re.fullmatch(r'([a-z]+)_g(2?)(%s)\.tga' % '|'.join(GEAR_ITEMS), c['name'].lower())
                if m:
                    b, c2 = gc_textures._rebase(d, c)
                    a = texcodec.xb_decode(b, c2)
                    if a is not None:
                        gear = m.group(1) + m.group(2)
                        if salt_list().get(h):              # a twin the Studio paints: keyed salted
                            b = _salted(b, c2, salt_list()[h])
                        _GEAR.setdefault(gear, {})[m.group(3)] = (np.ascontiguousarray(a), gc_textures.xbox_keys(b, c2))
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


# The modern kit (2026-12-07): goalie gear in styles whose layers are only coloured, never drawn per team
# (the user's design: a style picker, then per item a base colour and primary / secondary stripes). A
# style is a folder, data/goalie/modern/<style>/: <item>.png, its own art for the columns it covers (the
# pads' front, sides and roll, x 0..185; the white kit's art elsewhere: the pads' back and straps, and
# whatever it has no picture of), and per layer a grey mask <item>_<layer>.png (255 = all the layer's
# colour). The base layer, if not drawn, is the style's own columns and every pale unsaturated texel
# of the rest of the art (laces, stitching, the leather fist, cage clips, vents and the backplate's cross keep
# theirs); a stripe layer is only ever drawn. Each layer tints over the ones before it, keeping the art's
# shading: colour x (texel / the layer's white).
MODERN_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data', 'goalie', 'modern')
_STYLES = None
LAYER_NAMES = dict(base='Base colour', primary='Primary stripes', secondary='Secondary stripes', extra='Extra bands', cage='Cage', tape='Blade tape')


def goalie_styles():
    """{style: {name, patterns: {pattern: {name, <item>: [[layer, label, default colour]]}}}}: the folders
    of MODERN_DIR with a style.json, in their 'order'. A pattern (the Studio's sub-style) is a set of colour
    regions of the pieces (the pads; the blocker and catcher if it names them, else the standard layers),
    shared by every style: patterns/patterns.json, its masks patterns/<pattern>/<item>_<layer>.png"""
    global _STYLES
    if _STYLES is None:
        found = []
        pats = json.load(open(os.path.join(MODERN_DIR, 'patterns', 'patterns.json'), encoding='utf-8'))
        for k in sorted(os.listdir(MODERN_DIR)):
            f = os.path.join(MODERN_DIR, k, 'style.json')
            if os.path.exists(f):
                found.append((k, dict(json.load(open(f, encoding='utf-8')),      # 'styles': only theirs
                                      patterns={pk: pv for pk, pv in pats.items() if k in pv.get('styles', [k])})))
        _STYLES = dict(sorted(found, key=lambda x: x[1].get('order', 99)))
    return _STYLES


def style_of(style):
    """(style, pattern) of a 'style' or 'style/pattern' name: a known pair (else the first)"""
    S = goalie_styles()
    k, _, pk = (style or '').partition('/')
    if k not in S:
        k = 'baseline' if 'baseline' in S else next(iter(S))
    pats = S[k]['patterns']
    return k, pk if pk in pats else S[k].get('pattern') if S[k].get('pattern') in pats else next(iter(pats))


def style_layers(style):
    """{item: [[layer, label, default colour, the style has it]]} of a style/pattern: the pads' are the
    pattern's own, the other pieces' the standard ones"""
    k, pk = style_of(style)
    art = _modern_art(k + '/' + pk)
    have = {}
    for it, (_, lays, _) in art.items():
        have.setdefault(COLS_OF.get(it, it), set()).update(lays)
    out = {}
    for it in MODERN_ITEMS:
        if it in goalie_styles()[k]['patterns'][pk]:
            out[it] = [[ly, n, d, True] for ly, n, d in goalie_styles()[k]['patterns'][pk][it]]
        else:
            nm = dict(LAYER_NAMES, base='Shell' if it == 'mask' else 'Stick' if it == 'stick' else 'Base colour')
            out[it] = [[ly, nm[ly], MODERN_DEFAULT[it][ly], ly in have.get(it, ())] for ly in ITEM_LAYERS[it]]
    return out


def pattern_looks(style):
    """[[name, [[group label, default colour, [[item, layer]]]]]] of a style/pattern: its looks, each a
    way to colour the set with a few colours: groups of regions that take one colour together, on the
    pads, the blocker and the catcher at once (patterns.json 'looks': a group's regions are layer names,
    meaning every piece's, or 'item:layer'). A pattern without any gets one, a group per layer name, if
    every piece gives a name the same default."""
    k, pk = style_of(style)
    pat, L = goalie_styles()[k]['patterns'][pk], style_layers(style)
    items = [it for it in ('pads', 'blocker', 'glove') if it in L]
    have = {it: [ly for ly, _, _, has in L[it] if has] for it in items}
    out = []
    for look in pat.get('looks', []):
        groups = []
        for label, d, regs in look['groups']:
            z = []
            for r in regs:
                it, _, ly = r.rpartition(':')
                z += [[i, ly] for i in ([it] if it else items) if ly in have.get(i, ()) and [i, ly] not in z]
            if z:
                groups.append([label, d, z])
        out.append([look['name'], groups])
    if not out:
        names = []
        for it in items:
            names += [(ly, n, d) for ly, n, d, has in L[it] if has and ly not in [x[0] for x in names]]
        if all(d == dd for ly, _, d in names for it in items for l2, _, dd, has in L[it] if l2 == ly and has):
            out.append(['Matched set', [[n, d, [[it, ly] for it in items if ly in have[it]]] for ly, n, d in names]])
    return out


MODERN_ITEMS = {'pads': 'Pads', 'blocker': 'Blocker', 'glove': 'Catcher', 'mask': 'Mask', 'stick': 'Stick'}
# textures that take another item's colours: the stick's blade and paddle (the shaft is 'stick')
COLS_OF = {'stickblade': 'stick'}
# the blade's tape on the stickblade texture (x0, y0, x1, y1): the blade is its lower half (the tape
# between dark heel and toe ends), the paddle its upper half
BLADE_TAPE = (8, 66, 103, 125)
MODERN_LAYERS = ('base', 'primary', 'secondary')
# the helmet's cage: its bars all sample one point of the mask texture (texel 218, 70, on the backplate's
# cross: the game's own masks colour the cage so), a small patch round it its own layer (a few texels of
# the cross take the cage's colour too)
CAGE_TEXEL, CAGE_R = (218.3, 70.5), 2.5
# art the auto base layer leaves alone (x0, y0, x1, y1): the blocker's glove inside, its fingers
BASE_KEEP = {'blocker': [(70, 68, 128, 108)]}
ITEM_LAYERS = {it: MODERN_LAYERS + (('extra', 'cage') if it == 'mask' else ()) for it in ('pads', 'blocker', 'glove', 'mask')}
ITEM_LAYERS['stick'] = ITEM_LAYERS['stickblade'] = ('base', 'tape')
# a layer's colour: a team colour of the home uniform (body c2 c3 c4), 'away' (the away uniform's body:
# usually the white), or a '#hex'
MODERN_DEFAULT = {it: dict(base='body' if it == 'mask' else 'away', primary='c2' if it == 'mask' else 'body',
                           secondary='c3' if it == 'mask' else 'c2') for it in MODERN_ITEMS}
MODERN_DEFAULT['mask']['cage'] = '#C8CCD0'
MODERN_DEFAULT['mask']['extra'] = ''                     # a helmet design's extra bands: unpainted (the shell shows) until given a colour
MODERN_DEFAULT['stick'] = dict(base='body', tape='#EEEEEE')
_MODERN = {}


def modern_colour(st, v):
    """a layer's colour as a hex, from the team state (its home / away templates)"""
    if v and v.startswith('#'):
        return v
    if v == 'away':
        return _full(st['away'])['body']
    h = _full(st['home'])
    return h.get(v) or h['body']


def goalie_raw(saved):
    """{item: {layer: colour}} as saved (a layer left out follows its default); the first modern kit's
    {pads, gloves, mask: colour} read as base colours"""
    saved = saved or {}
    out = {}
    for it in MODERN_ITEMS:
        v = saved.get(it, saved.get('gloves') if it in ('blocker', 'glove') else None)
        out[it] = {k: c for k, c in (dict(base=v) if isinstance(v, str) else (v or {})).items() if c}
    return out


def goalie_cols(saved, style='baseline'):
    """{item: {layer: colour}} with the style's defaults"""
    L = style_layers(style)
    return {it: dict({ly: d for ly, _, d, _ in L[it]}, **c) for it, c in goalie_raw(saved).items()}


def goalie_style(st):
    """a team state's 'style/pattern'"""
    return '/'.join(style_of('%s/%s' % (st.get('goalie_style') or 'baseline', st.get('goalie_pattern') or '')))


def modern_cols(st):
    """{item: {layer: hex}} of a team's modern kit"""
    return {it: {ly: modern_colour(st, v) if v else '' for ly, v in c.items()} for it, c in goalie_cols(st.get('goalie_cols'), goalie_style(st)).items()}


def _modern_art(style):
    """{item: (RGBA uint8, {layer: mask float 0..1}, its clean twin RGB float 0..1)}: a style/pattern's
    uncoloured kit, cached. The clean twin (the Scuffs slider's other end): <item>_clean.png, else the
    art's pale texels lifted to its white (seams and dark detail stay)"""
    sk, pk = style_of(style)
    style = sk + '/' + pk
    if style in _MODERN:
        return _MODERN[style]
    d = os.path.join(MODERN_DIR, sk)
    pat = goalie_styles()[sk]['patterns'][pk]
    ownl = {it: [ly for ly, _, _ in v] for it, v in pat.items() if it in MODERN_ITEMS}   # the pattern's own regions
    white = goalie_kit('white')
    kit = {}
    for it in GEAR_ITEMS:
        a = white[it].copy()
        own = os.path.join(d, it + '.png')
        cov = np.zeros(a.shape[:2], bool)
        if os.path.exists(own):
            o = np.asarray(Image.open(own).convert('RGB'))
            h, w = min(o.shape[0], a.shape[0]), min(o.shape[1], a.shape[1])
            a[:h, :w, :3] = o[:h, :w]
            cov[:h, :w] = True
        lays = {}
        if it == 'stickblade':                      # the blade's tape (its pale texels), the rest the stick
            for ly in ITEM_LAYERS[it]:
                f = os.path.join(d, '%s_%s.png' % (it, ly))
                if os.path.exists(f):
                    lays[ly] = np.asarray(Image.open(f).convert('L').resize(a.shape[1::-1])).astype(np.float32) / 255
            f = a[..., :3].astype(np.float32) / 255
            if 'tape' not in lays:
                x0, y0, x1, y1 = BLADE_TAPE
                t = np.zeros(a.shape[:2], np.float32)
                t[y0:y1, x0:x1] = np.clip((f[y0:y1, x0:x1].mean(-1) - 0.42) / 0.12, 0, 1)
                lays['tape'] = np.asarray(Image.fromarray((t * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(3))
                                          .filter(ImageFilter.MinFilter(3))).astype(np.float32) / 255
            if 'base' not in lays:
                lays['base'] = 1 - lays['tape']
                # the stick's art is dark grey: lifted to the white of the other pieces, its grain kept,
                # so a colour shows at its own strength
                b = lays['base'] > 0.5
                k = 0.86 / max(float(np.median(f.mean(-1)[b])), 0.05)
                lift = np.clip(f * k, 0, 1)
                f = f * (1 - lays['base'][..., None]) + lift * lays['base'][..., None]
                a[..., :3] = (f * 255 + 0.5).astype(np.uint8)
        elif it == 'stick':                         # the shaft: all the stick's colour
            f = os.path.join(d, 'stick_base.png')
            lays['base'] = (np.asarray(Image.open(f).convert('L').resize(a.shape[1::-1])).astype(np.float32) / 255
                            if os.path.exists(f) else np.ones(a.shape[:2], np.float32))
        elif it in MODERN_ITEMS:
            for ly in ownl.get(it, MODERN_LAYERS):
                f = os.path.join(MODERN_DIR, 'patterns', pk, '%s_%s.png' % (it, ly)) if it in ownl else os.path.join(d, '%s_%s.png' % (it, ly))
                if os.path.exists(f):
                    lays[ly] = np.asarray(Image.open(f).convert('L').resize(a.shape[1::-1])).astype(np.float32) / 255
            if it == 'mask' and 'cage' not in lays:  # the cage's point (CAGE_TEXEL), soft-edged
                yy, xx = np.mgrid[0:a.shape[0], 0:a.shape[1]].astype(np.float32)
                r = np.hypot(xx + 0.5 - CAGE_TEXEL[0], yy + 0.5 - CAGE_TEXEL[1])
                lays['cage'] = np.clip(CAGE_R + 0.5 - r, 0, 1)
            if 'base' not in lays:                  # the style's own columns, and every pale texel elsewhere
                f = a[..., :3].astype(np.float32) / 255     # (the pads' back and straps too: the user's call)
                lum, sat = f.mean(-1), f.max(-1) - f.min(-1)
                m = np.clip((lum - 0.20) / 0.14, 0, 1) * np.clip((0.12 - sat) / 0.05, 0, 1)
                m = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.MedianFilter(3))
                               ).astype(np.float32) / 255
                m[cov] = 1.0
                lays['base'] = m
            if 'base' in lays and not os.path.exists(os.path.join(MODERN_DIR, 'patterns', pk, it + '_base.png') if it in ownl else os.path.join(d, it + '_base.png')):
                for x0, y0, x1, y1 in BASE_KEEP.get(it, ()):
                    lays['base'][y0:y1, x0:x1] = 0
        f = a[..., :3].astype(np.float32) / 255
        cf = os.path.join(d, it + '_clean.png')
        if os.path.exists(cf):
            clean = f.copy()
            o = np.asarray(Image.open(cf).convert('RGB')).astype(np.float32) / 255
            h, w = min(o.shape[0], a.shape[0]), min(o.shape[1], a.shape[1])
            clean[:h, :w] = o[:h, :w]
        else:
            lum = f.mean(-1)
            b = lays.get('base')
            ref = max(float(np.percentile(lum[b > 0.5], 97)) if b is not None and (b > 0.5).any() else 0.9, 0.05)
            sh = lum / ref
            w = np.clip((sh - 0.62) / 0.2, 0, 1) * (b if b is not None else 0) * 0.8
            clean = f + (np.clip(f / np.maximum(sh, 0.05)[..., None], 0, 1) - f) * (w[..., None] if b is not None else 0)
        order = ownl.get(it) or ITEM_LAYERS.get(it, ())
        if it == 'mask' and it in ownl and 'cage' not in order:
            order = list(order) + ['cage']
        kit[it] = (a, {ly: lays[ly] for ly in order if ly in lays}, clean)
    _MODERN[style] = kit
    return kit


# the helmet's logo: where (centre x, y, the box it fits), measured on the model's texture: the forehead between
# the vents, or both side panels
MASK_LOGO = {'top': [(91, 34, 30, 26)], 'sides': [(24, 65, 34, 30), (158, 65, 34, 30)]}
_MASKS = None


def goalie_masks():
    """{design: {name, layers: {layer: mask float 0..1}}}: the helmet's own designs, chosen apart from the
    pads' style (MODERN_DIR/masks/masks.json, their masks masks/<design>/mask_<primary|secondary|extra>.png,
    drawn by paint_masks.py); 'plain' has none"""
    global _MASKS
    if _MASKS is None:
        d = os.path.join(MODERN_DIR, 'masks')
        _MASKS = json.load(open(os.path.join(d, 'masks.json'), encoding='utf-8'))
        for k, v in _MASKS.items():
            v['layers'] = {}
            for ly in ('primary', 'secondary', 'extra'):
                f = os.path.join(d, k, 'mask_%s.png' % ly)
                if os.path.exists(f):
                    v['layers'][ly] = np.asarray(Image.open(f).convert('L')).astype(np.float32) / 255
    return _MASKS


MASK_S = 4                                              # the helmet's surface map: samples a texel, each way
_MASK_SURF = None


def mask_surface():
    """where each point of the helmet's picture is on its model: (128*MASK_S, 256*MASK_S, 3) float32 metres (up,
    forward, across: the model's own, one sign each side of the middle), from the game's own model
    (Equipg.pck). The picture is not an even unwrap (above the ears a texel covers a third of the height it does
    below them), so anything that must keep its shape on the helmet is drawn through this. Points no triangle
    covers take their nearest neighbour's. Cached in CACHE/mask_surface.npy"""
    global _MASK_SURF
    if _MASK_SURF is not None:
        return _MASK_SURF
    f = os.path.join(CACHE, 'mask_surface.npy')
    if os.path.exists(f):
        _MASK_SURF = np.load(f)
        return _MASK_SURF
    import logo3d
    W, H, S = 256, 128, MASK_S
    d = open(os.path.join(logos.XBOX, 'Player', 'Equipment', 'Equipg.pck'), 'rb').read()
    h = logo3d.parse(d[EQUIPG['mask']:])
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
    os.makedirs(CACHE, exist_ok=True)
    np.save(f, P)
    _MASK_SURF = P
    return P


def _surf_at(P, cx, cy):
    """the helmet's point at texel (cx, cy), and the picture's x and y directions there (metres a texel)"""
    S = MASK_S
    H, W = P.shape[:2]
    i, j = int(np.clip(cy * S, 2 * S, H - 1 - 2 * S)), int(np.clip(cx * S, 2 * S, W - 1 - 2 * S))
    dX = (P[i, j + 2 * S] - P[i, j - 2 * S]) / 4
    dY = (P[i + 2 * S, j] - P[i - 2 * S, j]) / 4
    return P[i, j], dX, dY


def mask_stamp(a, logo, at, outline=None, size=1.0, dx=0, dy=0):
    """the helmet's picture (RGBA uint8) with a logo on it: at MASK_LOGO[at], laid on the model like a decal (its
    size in metres fixed by its box at the usual spot, so moving it keeps its shape where the picture is
    squeezed); `outline` (a hex): a line of that colour round it, ~1.5 texels (drawn at 4x); size: times the
    usual box; dx, dy: texels across (the forehead's: to the right; the sides': each away from the opening,
    toward the back of the shell) and down, moving its centre"""
    im = Image.fromarray(a).convert('RGBA')
    k, o = 4, 6
    size = min(max(float(size or 1), 0.3), 3.0)
    P = mask_surface()
    S = MASK_S
    for cx, cy, w, h in MASK_LOGO.get(at, ()):
        _, dX0, dY0 = _surf_at(P, cx, cy)
        mpt = float(np.sqrt(np.linalg.norm(dX0) * np.linalg.norm(dY0)))   # metres a texel at the usual spot
        cx, cy = cx + float(dx or 0) * (-1 if at == 'sides' and cx < 91 else 1), cy + float(dy or 0)
        lg = logos._fit(logo.convert('RGBA'), max(4, int(w * k * size)), max(4, int(h * k * size)))
        tile = Image.new('RGBA', (lg.width + 4 * o, lg.height + 4 * o))
        if outline:
            al = Image.new('L', tile.size, 0)
            al.paste(lg.getchannel('A'), (2 * o, 2 * o))
            al = al.filter(ImageFilter.MaxFilter(2 * o + 1)).filter(ImageFilter.GaussianBlur(1))
            tile = Image.merge('RGBA', [Image.new('L', tile.size, int(c * 255 + 0.5)) for c in rgb(outline)] + [al])
        tile.alpha_composite(lg, (2 * o, 2 * o))
        # the decal's frame at its centre: across (the picture's x), up (against the picture's y), out
        C, dX, dY = _surf_at(P, cx, cy)
        # its plane: fitted to the shell within 3 cm of the centre (the picture's own directions are noise where
        # it is squeezed), facing the way the picture's x, y turn
        pts = P[::2, :181 * S:2].reshape(-1, 3)
        pts = pts[np.linalg.norm(pts - C, axis=1) < 0.03]
        n = np.linalg.svd(pts - pts.mean(0), full_matrices=False)[2][2] if len(pts) > 8 else np.cross(dX, dY)
        if n @ np.cross(dX, dY) < 0:
            n = -n
        n /= np.linalg.norm(n) or 1
        e1 = dX - n * (dX @ n)
        e1 /= np.linalg.norm(e1) or 1
        e2 = np.cross(n, e1)
        if e2 @ dY > 0:                                   # the decal's down follows the picture's down
            e2 = -e2
        tw, th = tile.width, tile.height
        mpp = mpt / k                                     # metres a tile pixel
        r = 0.5 * np.hypot(tw, th) * mpp
        x0, x1 = int(max(0, cx - 3 * w * size)), int(min(181, cx + 3 * w * size))
        y0, y1 = int(max(0, cy - 3 * h * size)), int(min(im.height, cy + 3 * h * size))
        if x1 <= x0 or y1 <= y0:
            continue
        Q = P[y0 * S:y1 * S, x0 * S:x1 * S] - C
        u = (Q @ e1) / mpp + tw / 2                       # tile pixel across
        v = -(Q @ e2) / mpp + th / 2                      # tile pixel down
        near = (np.abs(Q @ n) < 0.4 * r) & (np.linalg.norm(Q, axis=-1) < 1.2 * r)   # the shell round the spot only
        side = np.sign((np.arange(x0 * S, x1 * S) + 0.5) / S - 91)
        if at == 'sides':                                 # the stamp stays on its own side of the helmet
            near &= (side == np.sign(cx - 91))[None, :]
        T = np.asarray(tile, np.float32)
        ui, vi = np.floor(u - 0.5), np.floor(v - 0.5)
        fu, fv = (u - 0.5 - ui)[..., None], (v - 0.5 - vi)[..., None]

        def px(yy, xx):
            ok = (xx >= 0) & (xx < tw) & (yy >= 0) & (yy < th) & near
            out = T[np.clip(yy, 0, th - 1).astype(int), np.clip(xx, 0, tw - 1).astype(int)]
            return out * ok[..., None]
        smp = (px(vi, ui) * (1 - fu) * (1 - fv) + px(vi, ui + 1) * fu * (1 - fv) +
               px(vi + 1, ui) * (1 - fu) * fv + px(vi + 1, ui + 1) * fu * fv)
        # premultiplied, then down to texels (each texel the mean of its S x S samples)
        al = smp[..., 3:] / 255
        pm = np.concatenate([smp[..., :3] * al, al], -1)
        hh, ww = (y1 - y0), (x1 - x0)
        pm = pm.reshape(hh, S, ww, S, 4).mean((1, 3))
        A = pm[..., 3:]
        rgbv = np.where(A > 1e-4, pm[..., :3] / np.maximum(A, 1e-4), 0)
        patch = Image.fromarray(np.concatenate([np.clip(rgbv, 0, 255), np.clip(A * 255, 0, 255)], -1).round().astype(np.uint8), 'RGBA')
        im.alpha_composite(patch, (x0, y0))
    return np.asarray(im).copy()


def mask_opts(mod, ab, st, cols):
    """a team state's helmet for modern_kit: {design, at, logo (a picture), outline (a hex), size, dx, dy}; cols: its
    kit's hex colours"""
    at = st.get('goalie_mask_logo') or ''
    m = (cols or {}).get('mask') or {}
    return dict(design=st.get('goalie_mask') or '', at=at,
                logo=picture(mod, ab, st.get('goalie_mask_img') or '', _is_dark(m.get('base') or '#FFFFFF')) if at in MASK_LOGO and mod and ab else None,
                outline=(m.get('outline') or '#FFFFFF') if st.get('goalie_mask_outline') else None,
                size=st.get('goalie_mask_size') or 1.0, dx=st.get('goalie_mask_dx') or 0, dy=st.get('goalie_mask_dy') or 0)


def modern_kit(cols, style='baseline', wear=1.0, mask=None):
    """{item: RGBA uint8}: a style in these colours ({item: {layer: hex}}), painted as the jersey is
    (Paint): the layers' flat colours times the art's broad shading (its folds: blurred), its fine detail
    (seams, grain, any texture drawn into the art) added back at the same strength on every colour, so it
    reads as well on navy as on white (a plain multiply fades it with the colour)"""
    out = {}
    wear = min(max(float(wear), 0.0), 1.0)                  # the Scuffs slider: 0 the clean twin, 1 as painted
    mask = mask or {}
    for it, (a, lays, clean) in _modern_art(style).items():
        a = a.copy()
        if it == 'mask' and goalie_masks().get(mask.get('design'), {}).get('layers'):   # the helmet's design: over its shell
            own, lays = goalie_masks()[mask['design']]['layers'], dict(lays)
            lays = {k: v for kk in lays for k, v in ([(kk, lays[kk])] + (list(own.items()) if kk == 'base' else []))}
        if wear < 1:
            a[..., :3] = ((clean + (a[..., :3].astype(np.float32) / 255 - clean) * wear) * 255 + 0.5).astype(np.uint8)
        todo = [(m, (cols.get(COLS_OF.get(it, it)) or {}).get(ly)) for ly, m in lays.items()]
        todo = [(m, hx) for m, hx in todo if hx and m.any()]
        if todo:
            f = a[..., :3].astype(np.float32) / 255
            lum = f.mean(-1)
            base = lays.get('base', todo[0][0])
            ref = max(np.percentile(lum[base > 0.5], 97) if (base > 0.5).any() else 0.9, 0.05)
            sh = lum / ref                                   # the art's white = 1
            folds = _box(_box(sh, 2), 2)
            detail = GEAR_DETAIL_CAP * np.tanh((sh - folds) / GEAR_DETAIL_CAP)
            c, cover = f.copy(), np.zeros_like(lum)
            for m, hx in todo:
                c = c * (1 - m[..., None]) + rgb(hx) * m[..., None]
                cover = cover + m * (1 - cover)
            painted = np.clip(c * np.clip(folds, 0, 1.1)[..., None] + detail[..., None], 0, 1)
            f = f * (1 - cover[..., None]) + painted * cover[..., None]
            a[..., :3] = (f * 255 + 0.5).astype(np.uint8)
        if it == 'mask' and mask.get('logo') is not None:
            a = mask_stamp(a, mask['logo'], mask.get('at'), mask.get('outline'), mask.get('size', 1.0), mask.get('dx', 0), mask.get('dy', 0))
        out[it] = a
    return out


# the gear's fine detail, softly capped: seams and stitching are part of it (wider than the jersey's weave)
GEAR_DETAIL_CAP = 0.35


_GEAR_KEYS = None


def gear_keys():
    """{set: {item: [renderer keys]}}, cached in CACHE/goalie_keys.json (the scan takes a while)"""
    global _GEAR_KEYS
    if _GEAR_KEYS is None:
        f = os.path.join(CACHE, 'goalie_keys2.json')       # 2: twins salted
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


def goalie_strip(kit, ab=None, cols=None, style='baseline', wear=1.0, mask=None):
    """a kit's pieces side by side (pads, mask, blocker, glove, stick, blade) as a picture; 'original':
    the team's own first goalie's; 'modern': in these colours ({part: hex}, else its defaults' white)"""
    pics = goalie_pics(kit, ab, cols, style, wear, mask)
    order = ('pads', 'mask', 'blocker', 'glove', 'stick', 'stickblade')
    out = Image.new('RGBA', (sum(pics[i].shape[1] for i in order) + 6 * (len(order) - 1), 256))
    x = 0
    for i in order:
        out.paste(Image.fromarray(pics[i]), (x, 0))
        x += pics[i].shape[1] + 6
    return out


def goalie_pics(kit, ab=None, cols=None, style='baseline', wear=1.0, mask=None):
    """{item: RGBA uint8} of a kit (as goalie_strip; 'modern': {item: {layer: hex}} in a style)"""
    import nhl
    if kit == 'modern':
        pics = modern_kit(cols or {it: dict(base='#F4F4F4') for it in MODERN_ITEMS}, style, wear, mask)
    elif kit == 'original':
        art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
        f = os.path.join(CACHE, 'goalie_orig_%s_%%s.png' % art)
        if not all(os.path.exists(f % it) for it in GEAR_ITEMS):     # every team's at once: one scan
            os.makedirs(CACHE, exist_ok=True)
            for s in nhl.SLOT_OF.values():
                a0 = logos.SLOT_ART[s][0]
                for it, (a, _) in gear_index().get(a0, {}).items():
                    Image.fromarray(a).save(os.path.join(CACHE, 'goalie_orig_%s_%s.png' % (a0, it)))
        pics = {it: np.asarray(Image.open(f % it).convert('RGBA')) for it in GEAR_ITEMS}
    elif kit != 'modern':
        pics = goalie_kit(kit)
    return pics


def gear_arts(art):
    """the gear sets of a slot's art: both goalies"""
    g = gear_keys()
    return [n for n in (art, art + '2') if n in g]


# ------------------------------------------------------------------ the crowd's jerseys
# The fans in the stands wear Stadium/FanTex/<art>_<h|a>.xbt (one 256x128 DXT3 picture each, the 30 NHL
# teams only): x 0..114 a jersey drawn for the fan's body (a sleeve along the top, x 3..76, y 0..25, its
# cuff at the right; under it the body, x 0..114, its front from x 28; the crest at
# about 71, 65; the neck's skin in the collar's V), then his jeans, hands and face (each team its own).
# A template's fan: the same cloth (the white of the game's own white fans, their folds) in the
# template's colours, its hem and sleeve stripes, crest and collar, drawn bolder than the uniform's
# as the game's own are; everything else of the picture as the game has it.
FAN_W, FAN_H, FAN_X1 = 256, 128, 115
FAN_SLEEVE = (3, 0, 77, 25)                     # the sleeve strip: shoulder at its left, cuff at its right
FAN_FRONT_X0, FAN_HEM_Y, FAN_YOKE_Y = 0, 127.0, 41.0
FAN_CHEST_K = 0.35                              # texels per sheet pixel round the crest: a chest band keeps its place behind it
# the hem dips in the middle to follow his body: the game's own fans, 34 of them measured, about 7 texels
# in a V from x 33 and 109 to the crest's x; none at the chest (Montreal's band is flat)
FAN_DIP, FAN_DIP_W, FAN_DIP_Y = 7.0, 38.0, (82.0, 100.0)
FAN_NECK = ((55.5, 23.0), (72.5, 46.0), (88.5, 23.0))      # the collar's V: its edge on the skin
FAN_COLLAR = (1.5, 3.5)                         # how far from that edge its inner and outer colours reach
FAN_PATCH = ((39.5, 33.0), (105.5, 33.0), 0.32) # the shoulder patches (Chicago's own fans); texels per sheet pixel
FAN_CREST = (71.0, 68.0, 0.30)                  # centre x, y; texels per sheet pixel of crest_w
FAN_HEM_K, FAN_SLEEVE_K = 0.5, 0.57             # texels per sheet pixel: the hem stripes (bold, as the game's), the sleeve's length
_FAN = _FANS = None
FAN_DONOR = 'ana'                              # the crowd picture a team the game has none for starts from


def fan_textures():
    """{'<art>_<h|a>': (RGBA array, renderer keys)} of the game's fan pictures"""
    import gc_textures
    import img_chunks
    import texcodec
    global _FANS
    if _FANS is not None:
        return _FANS
    out = {}
    d = os.path.join(logos.XBOX, 'Stadium', 'FanTex')
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if f.lower().endswith('.xbt'):
            buf = open(os.path.join(d, f), 'rb').read()
            c = next(iter(img_chunks.chunks(buf)), None)
            a = texcodec.xb_decode(buf, c) if c else None
            if a is not None and a.shape[:2] == (FAN_H, FAN_W):
                out[f[:-4].lower()] = (np.ascontiguousarray(a), gc_textures.xbox_keys(buf, c))
    _FANS = out
    return out


def fan_file(abbr, art, sd, slot):
    """a team's crowd picture: (the file the mod needs, or None; its bytes; the renderer keys its picture
    goes by; the game's picture it starts from). The game opens stadium/fantex/<abbr>_<h|a>.xbt by the
    team's abbreviation in teams.db, lower case (sub_00052A90), so a team whose abbreviation changed
    (Winnipeg WPG, not ATL) needs its 2003 picture under the new name: a copy (same keys, so the picture
    written for the 2003 one is the one shown). A team the game has none for (Vegas, Seattle) gets
    FAN_DONOR's, its first level's last block changed so that its keys are its own. Either way the
    texture inside is renamed to <abbr>_<h|a>.tga: the crowd finds its shirts by that name's hash
    (sub_00044B10), so a copy still named ana_h.tga loads but no fan wears it."""
    import gc_textures
    import img_chunks
    fans = fan_textures()
    d = os.path.join(logos.XBOX, 'Stadium', 'FanTex')
    want, own = '%s_%s' % (abbr.lower(), sd), '%s_%s' % (art, sd)
    if own in fans:
        if want == own:
            return None, None, fans[own][1], fans[own][0]
        return want + '.xbt', fan_renamed(open(os.path.join(d, own + '.xbt'), 'rb').read(), want), fans[own][1], fans[own][0]
    buf = bytearray(open(os.path.join(d, '%s_%s.xbt' % (FAN_DONOR, sd)), 'rb').read())
    c = next(iter(img_chunks.chunks(bytes(buf))))
    buf[c['hdr_end'] + 4 + gc_textures.level0_size(c['fmt'], c['w'], c['h']) - 1] ^= (0x40 | slot) & 0xFF
    b = fan_renamed(bytes(buf), want)
    return want + '.xbt', b, gc_textures.xbox_keys(b, next(iter(img_chunks.chunks(b)))), fans['%s_%s' % (FAN_DONOR, sd)][0]


def name_hash(name):
    """the game's hash of a texture name (sub_001DE170): -1, then h * 33 + each byte; a chunk's header
    keeps it after the name"""
    h = 0xFFFFFFFF
    for ch in name.encode('latin-1'):
        h = (h * 33 + ch) & 0xFFFFFFFF
    return h


def fan_renamed(b, stem):
    """a crowd file (one little-endian gmIX chunk) whose texture is named <stem>.tga, with the header's
    size, name length and name hash to match; the pixels (so the renderer keys) are unchanged"""
    import struct
    size, nlen = struct.unpack_from('<II', b, 4)
    name = (stem + '.tga').encode('latin-1') + b'\0'
    q = 12 + nlen                                       # the name hash, then the picture's header and pixels
    return (b[:4] + struct.pack('<II', size + len(name) - nlen, len(name)) + name
            + struct.pack('<I', name_hash(stem + '.tga')) + b[q + 4:])


def _abbrs(mod):
    """{slot: the team's abbreviation} in the mod's teams.db"""
    import hitzdata
    return {i: t['abbr'] for i, t in enumerate(hitzdata.decode(hitzdata.read_files(mod))['teams'])}


def fan_picture(mod, ab, side, t=None):
    """the fan picture (RGBA uint8) a team's side gets in the mod: painted from the template `t`, or
    (None: the team keeps the game's jerseys) the game's other side's, as its jerseys are swapped"""
    import nhl
    slot = nhl.SLOT_OF[ab]
    art, sd = logos.SLOT_ART[slot][0], 'h' if side == 'home' else 'a'
    fans = fan_textures()
    if t is None:
        other = '%s_%s' % (art, 'a' if sd == 'h' else 'h')
        return fans[other][0] if other in fans else fan_file(ab, art, sd, slot)[3]
    return fan_paint(mod, ab, t, fan_file(ab, art, sd, slot)[3])


def fan_paint(mod, ab, t, own):
    """paint_fan with the team's own crest and shoulder patch, picked as the player's are (render)"""
    t = _full(t)
    crest = picture(mod, ab, t['crest_img'], _is_dark(t['body']))
    patch = picture(mod, ab, t['shoulder_img'], _is_dark((t['zone_on'] and t['zone_col']) or t['body'])) if t['shoulder_on'] else None
    return paint_fan(t, own, crest, patch)


def fan_base():
    """(cloth: float, 1 = flat white; jersey: bool; rest: RGB uint8, the picture round the jersey; collar:
    bool, the jersey's edge along the neck) from all the game's fans: the jersey is what is not skin in
    most of them, its cloth the median of their white jerseys"""
    global _FAN
    if _FAN is None:
        st = np.stack([a for a, _ in fan_textures().values()])[..., :3].astype(np.float32)
        skin = np.abs(st - np.array([189, 132, 109], np.float32)).max(-1) < 40
        jersey = skin.mean(0) < 0.5
        jersey[:, FAN_X1:] = False
        lum, sat = st.mean(-1), st.max(-1) - st.min(-1)
        white = (sat < 28) & (lum > 120)
        import warnings
        with warnings.catch_warnings():
            warnings.simplefilter('ignore')
            med = np.nanmedian(np.where(white, lum, np.nan), 0)
        med[white.sum(0) < 4] = np.nan
        for _ in range(64):                                 # the gaps (crests, hems): from round them
            hole = np.isnan(med)
            if not hole.any():
                break
            ok, z = (~hole).astype(np.float32), np.nan_to_num(med)
            num = sum(np.roll(z, sh, (0, 1)) for sh in ((0, 1), (0, -1), (1, 0), (-1, 0)))
            den = sum(np.roll(ok, sh, (0, 1)) for sh in ((0, 1), (0, -1), (1, 0), (-1, 0)))
            f = hole & (den > 0)
            med[f] = num[f] / den[f]
        cloth = med / max(np.percentile(med[jersey], 90), 1.0)
        neck = ~jersey
        neck[:, :50] = neck[:, 96:] = False
        neck[:25] = neck[52:] = False
        collar = _dil(neck, 4) & jersey
        cloth[collar] = 0.98      # (the game's collars left their stripes in it)
        _FAN = (cloth.astype(np.float32), jersey, np.median(st, 0).astype(np.uint8), collar)
    return _FAN


def fan_rows(t, x, y):
    """the player sheet's front row (y) shown at each point of the fan's front: round the crest at the
    crest's scale (so a chest band stays behind it), at the hem bolder (FAN_HEM_K) and dipped"""
    top, full = FAN_DIP_Y
    dip = FAN_DIP * (4.0 / 7 - np.clip(np.abs(x - FAN_CREST[0]) / FAN_DIP_W, 0, 1))
    y = y - dip * np.clip((y - top) / (full - top), 0, 1)
    cy, fy = min(float(t['crest_y']), 400.0), FAN_CREST[1]
    knots = ((fy - 60 * FAN_CHEST_K, cy - 60), (fy + 30 * FAN_CHEST_K, cy + 30),
             (FAN_HEM_Y - 72 * FAN_HEM_K, 440.0), (FAN_HEM_Y, 512.0))
    return np.interp(y, [k[0] for k in knots], [k[1] for k in knots])


def _fan_print(f, pic, cx, cy, w):
    """a picture printed on the fan's shirt, w texels wide at most, centred at (cx, cy)"""
    lg = logos._fit(pic.convert('RGBA'), int(w * 4), int(w * 1.15 * 4))
    lg = lg.resize((max(1, round(lg.width / 4)), max(1, round(lg.height / 4))), Image.LANCZOS)
    im = Image.fromarray((np.clip(f, 0, 1) * 255 + 0.5).astype(np.uint8)).convert('RGBA')
    im.alpha_composite(lg, (int(round(cx - lg.width / 2)), int(round(cy - lg.height / 2))))
    return np.asarray(im, np.float32)[..., :3] / 255


def paint_fan(t, own, logo=None, shoulder=None):
    """a fan picture (RGBA uint8) for a template: `own` the game's picture for that team and side (its
    jeans, hands and face are kept)"""
    t = _full(t)
    cloth, jersey, rest, _ = fan_base()
    k = 4
    c = np.empty((FAN_H * k, FAN_W * k, 3), np.float32)
    c[:] = rgb(t['body'])
    yy, xx = np.mgrid[0:FAN_H * k, 0:FAN_W * k].astype(np.float32)
    x, y = (xx + 0.5) / k, (yy + 0.5) / k
    sx0, sy0, sx1, sy1 = FAN_SLEEVE
    strip = (y < sy1)
    front = ~strip & (x >= FAN_FRONT_X0)
    arm = ~strip & (x < FAN_FRONT_X0)
    if t['zone_on'] and t['zone_col']:                      # the shoulders, and the arms when the zone runs down them
        c[front & (y < FAN_YOKE_Y)] = rgb(t['zone_col'])
        if float(t['zone_arm']) > 0.5 * SHOULDER_X:
            c[arm | strip] = rgb(t['zone_col'])
    hem_l, sleeve_l = stripe_lists(t)
    row = fan_rows(t, x, y)
    if float(t['hem_peak'] or 0) > 0:                       # the pointed hem (sheet px: the fan's front is the sheet's)
        rise = float(t['hem_peak']) * np.clip(1 - np.abs(x - FAN_CREST[0]) / FAN_CREST[0], 0, 1)
        row = np.where(row > 400, row + rise, row)
    for a, b, col, _ in hem_bands(t, hem_l):                # up from the hem (a band at the very edge: all below it)
        if col:
            c[front & (row >= a) & ((row < b) | (b >= 511))] = rgb(col)
    top = max(min(float(t['sleeve_top']), SHOULDER_X), t['sleeve_x'])
    for a, b, col in _stack(t, sleeve_l, t['sleeve_x'], t['sleeve_scale'], top):   # in from the cuff
        if col:
            c[strip & (x <= sx1 - a * FAN_SLEEVE_K) & (x > sx1 - b * FAN_SLEEVE_K)] = rgb(col)
    (x0, y0), (xt, yt), (x1, _) = FAN_NECK                  # the collar: along the V, the neck edge's colour, then its own
    dl = ((yt - y0) * (xt - x) - (xt - x0) * (yt - y)) / np.hypot(yt - y0, xt - x0)
    dr = ((yt - y0) * (x - xt) - (x1 - xt) * (yt - y)) / np.hypot(yt - y0, x1 - xt)
    off = np.maximum(dl, dr)                                # texels out from the skin
    inner, outer = FAN_COLLAR
    c[front & (off < outer)] = rgb(t['collar'] or t['c2'])
    if t['collar_in'] and t['collar_in_w'] > 0:
        c[front & (off < inner)] = rgb(t['collar_in'])
    img = Image.fromarray((c * 255 + 0.5).astype(np.uint8)).resize((FAN_W, FAN_H), Image.BOX)
    f = np.asarray(img, np.float32) / 255
    if logo is not None and t['crest_on']:
        cx, cy, ck = FAN_CREST
        f = _fan_print(f, logo, cx, cy, max(8.0, float(t['crest_w']) * ck))
    if shoulder is not None and t['shoulder_on']:
        *spots, ck = FAN_PATCH
        if t['shoulder_at'] == 'sleeve':                    # on the sleeve strip, its top toward the shoulder
            cx = sx1 - float(t['sleeve_logo_x']) * FAN_SLEEVE_K
            f = _fan_print(f, shoulder.convert('RGBA').rotate(90, resample=Image.BICUBIC, expand=True),
                           cx, (sy0 + sy1) / 2, max(6.0, float(t['shoulder_w']) * ck))
        else:
            for cx, cy in spots:
                f = _fan_print(f, shoulder, cx, cy, max(6.0, float(t['shoulder_w']) * ck))
    f = np.clip(f * np.clip(cloth, 0, 1.12)[..., None], 0, 1)
    out = own.copy()
    out[:, :FAN_X1, :3] = rest[:, :FAN_X1]
    out[..., :3][jersey] = (f[jersey] * 255 + 0.5).astype(np.uint8)
    out[..., 3] = 255
    return out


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
    with open(os.path.join(dest, 'salt.txt'), 'w', newline='\n') as fh:   # the twins the game salts (texture)
        fh.write(''.join('%08X %d\n' % (h, x) for h, x in sorted(salt_list().items())))
    n = 0
    ini = _backs_ini_read(dest)                # the name and number moves (hitz_jersey_patch.c)
    # every back as tall if any team has sleeve numbers: a player's back is made once and refreshed from
    # whichever team's he wears (sub_000448F0) at the size of the one he has (hitz_backs.c backs_refit
    # copes with a mismatch, but a back too short has no arm window)
    tall = any((st_['mode'] == 'template' and any(_full(st_[k])['anum_on'] for k in ('home', 'away'))) or
               (st_['alt_mode'] == 'template' and _full(st_['alt'])['anum_on']) or
               (st_['alt_mode'] == 'game' and _alt_num(st_)['anum_on'])
               for st_ in (team_state(mod, a_) for a_ in nhl.SLOT_OF))
    alt_on = {}                                # each built team's alternate offered or not (teams.db, alts.txt)
    fans = fan_textures()
    abbrs = _abbrs(mod)
    fan_dir = os.path.join(logos._root(mod), 'Stadium', 'FanTex')     # the crowd files the game asks for by abbreviation
    fan_made = set()
    for ab in abs_:
        art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
        ff = {sd: fan_file(abbrs[nhl.SLOT_OF[ab]], art, sd, nhl.SLOT_OF[ab]) for sd in 'ha'}
        for sd, (fname, data, _, _) in ff.items():
            if fname:
                os.makedirs(fan_dir, exist_ok=True)
                with open(os.path.join(fan_dir, fname), 'wb') as fh:
                    fh.write(data)
                fan_made.add(fname.lower())
        for sd in 'ha':
            ini.pop('%s_%s' % (art, sd), None)
        st = team_state(mod, ab)
        if st['goalie'] in GOALIE_KITS or st['goalie'] == 'modern':   # both goalies in a plain kit (a set
            kit = gear_kit(mod, ab, st)
            # (one sharing a texture with them -- some classic ones do -- changes with it)
            for g in gear_arts(art):
                for it, ks in gear_keys()[g].items():
                    if ks:
                        _write(dest, ks, kit[it], '%s_%s_g%s' % (ab, g, it)); n += 1
        n += _build_alt(mod, ab, art, st, dest, ini, tall, alt_on)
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
                    ph, pa = tex[a][0], tex[h][0]
                    if tall and part == '%s_%sBAK':
                        ph = arm_rows(tex['%s_a' % art][0], ph)
                        pa = arm_rows(tex['%s_h' % art][0], pa)
                    _write(dest, tex[h][1], ph, '%s_%s' % (ab, h))
                    _write(dest, tex[a][1], pa, '%s_%s' % (ab, a))
                    n += 2
            if art + '_h' in fans and art + '_a' in fans:       # the crowd with them (none of its own: the donor's as it is)
                _write(dest, fans[art + '_h'][1], fans[art + '_a'][0], '%s_fan_h' % ab)
                _write(dest, fans[art + '_a'][1], fans[art + '_h'][0], '%s_fan_a' % ab)
                n += 2
            continue
        for sd, key in (('h', 'home'), ('a', 'away')):
            t = st[key]
            nm = '%s_%s' % (art, sd)
            sheet, back = render(mod, ab, t)
            if nm in tex:
                _write(dest, tex[nm][1], sheet, '%s_%s' % (ab, nm)); n += 1
            if nm + 'BAK' in tex:                 # (sleeve numbers: rows below it, hitz_backs.c)
                _write(dest, tex[nm + 'BAK'][1], arm_rows(sheet, back) if tall else back,
                       '%s_%sBAK' % (ab, nm)); n += 1
            hel = paint_helmet(t)
            if hel is not None and 'HE%s%sA' % (art, sd) in tex:
                _write(dest, tex['HE%s%sA' % (art, sd)][1], hel, '%s_HE%s%sA' % (ab, art, sd)); n += 1
            for part in ('09', 'AZ'):
                if nm + part in tex:
                    g = glyph_texture(t, art, sd, part, mod)
                    _write(dest, tex[nm + part][1], g if g is not None else tex[nm + part][0],
                           '%s_%s%s' % (ab, nm, part)); n += 1
            _, _, fkeys, fown = ff[sd]                # the crowd's jersey
            _write(dest, fkeys, fan_paint(mod, ab, t, fown), '%s_fan_%s' % (ab, sd)); n += 1
            lines = backs_ini(t, art, sd, mod)
            if lines:
                ini[nm] = lines
    if not teams and os.path.isdir(fan_dir):    # every team built: crowd files no team asks for any more
        for f in os.listdir(fan_dir):
            if f.lower().endswith('.xbt') and f.lower() not in fan_made:
                os.remove(os.path.join(fan_dir, f))
    if fan_made:
        log("%d crowd file(s) under the teams' abbreviations in %s" % (len(fan_made), fan_dir))
    _backs_ini_write(dest, ini)
    _alts_write(mod, dest, alt_on, log)
    k = keep_lib_fonts(mod)
    if k:
        log('%d library font(s) copied into the mod (studio/fonts/library)' % k)
    log('%d uniform texture(s) in %s' % (n, dest))
    return n


def _alt_num(st):
    """the numbers of the game's jersey a team has as its alternate (alt_num); off: only defaults"""
    n = st['alt_num'].get(st['alt_pick'] or '3') or {}
    return drawn_num(n if n.get('on') else {})


def _build_alt(mod, ab, art, st, dest, ini, tall, alt_on):
    """a team's alternate jersey: 'off' (not offered), 'game' (the game's own, where it has one, or a copy of the
    one picked from game_jerseys) or
    'template' (painted from st['alt'] over the game's own or over the copy of the home ones the exe
    adds, alts.txt). Returns the textures written"""
    am, pick = st['alt_mode'], st['alt_pick'] if st['alt_mode'] == 'game' else ''
    if am == 'game' and not pick and not game_has_alt(art):
        am = 'off'
    alt_on[ab] = 'template' if pick else am   # a picked jersey is painted as a template's is (alts.txt)
    nm = art + '_3'
    ini.pop(nm, None)
    if am == 'off':
        return 0
    n = 0
    if st.get('alt_gear') == 'own':           # its own goalie gear: the six copies, painted (alt_gear_lines)
        g = dict(st, **{k: v for k, v in (st.get('alt_goalie') or {}).items() if k in GOALIE_KEYS})
        g['goalie_cols'] = goalie_raw(g.get('goalie_cols'))
        if am == 'template':                  # its team colours: the alternate's (a blue alternate, blue-based gear)
            g['home'] = st['alt']
        kit, keys = gear_kit(mod, ab, g), alt_gear_keys(art)
        for it, ks in keys.items():
            if it in kit:
                _write(dest, ks, kit[it], '%s_%s_g3%s' % (ab, art, it)); n += 1
        alt_on[ab] += '+gear'
    tex = {}
    for part in PARTS:
        r, src = texture(part % (art, '3')), texture(part % (art, pick)) if pick else None
        if r is not None:
            tex[part % (art, '3')] = (src[0], r[1]) if src else r
    if am == 'game':                          # its cloth as it is (rows below the back when every back is tall)
        kit = st['alt_kit'].get(pick or '3', {})
        num, code, bk = _alt_num(st), pick or '3', nm + 'BAK'
        if num['on'] and num['name_plate'] and bk in tex:
            tex[bk] = (plate_on(tex[bk][0], num), tex[bk][1])
            if not pick and not tall:
                _write(dest, tex[bk][1], tex[bk][0], '%s_%s' % (ab, bk)); n += 1
        if pick:                              # the picked jersey's five pictures, and where its digits and letters are
            for part in PARTS:
                k = part % (art, '3')
                if k in tex and not (tall and part == '%s_%sBAK'):
                    _write(dest, tex[k][1], tex[k][0], '%s_%s' % (ab, k)); n += 1
            ini[nm] = game_glyph_ini(art, pick)
        if num['on']:                         # its numbers and names in the mod's look; a font's places over the jersey's own
            for part in ('09', 'AZ'):
                g = glyph_texture(num, art, code, part, mod)
                if g is not None and nm + part in tex:
                    _write(dest, tex[nm + part][1], g, '%s_%s%s' % (ab, nm, part)); n += 0 if pick else 1
            own = backs_ini(num, art, code, mod)
            have = {ln.split('=')[0] for ln in own}
            ini[nm] = own + [ln for ln in game_glyph_ini(art, code) if ln.split('=')[0] not in have]
        sheet, hel = kit_sheet(tex[nm][0], kit) if nm in tex else None, kit_helmet(kit)
        if sheet is not None:
            _write(dest, tex[nm][1], sheet, '%s_%s' % (ab, nm)); n += 1
        if hel is not None and 'HE%s3A' % art in tex:
            _write(dest, tex['HE%s3A' % art][1], hel, '%s_HE%s3A' % (ab, art)); n += 1
        if tall and nm in tex and nm + 'BAK' in tex:
            _write(dest, tex[nm + 'BAK'][1], arm_rows(tex[nm][0], tex[nm + 'BAK'][0]), '%s_%sBAK' % (ab, nm)); n += 1
        return n
    t = st['alt']
    sheet, back = render(mod, ab, t)
    if nm in tex:
        _write(dest, tex[nm][1], sheet, '%s_%s' % (ab, nm)); n += 1
    if nm + 'BAK' in tex:
        _write(dest, tex[nm + 'BAK'][1], arm_rows(sheet, back) if tall else back, '%s_%sBAK' % (ab, nm)); n += 1
    hel = paint_helmet(t)
    if hel is not None and 'HE%s3A' % art in tex:
        _write(dest, tex['HE%s3A' % art][1], hel, '%s_HE%s3A' % (ab, art)); n += 1
    for part in ('09', 'AZ'):
        if nm + part in tex:
            g = glyph_texture(t, art, '3', part, mod)
            _write(dest, tex[nm + part][1], g if g is not None else tex[nm + part][0], '%s_%s%s' % (ab, nm, part)); n += 1
    lines = backs_ini(t, art, '3', mod)
    if lines:
        ini[nm] = lines
    return n


ALTS_TXT = 'alts.txt'


def _alts_write(mod, dest, alt_on, log=print):
    """the alternates offered: each built team's teams.db byte 185 (its regular jerseys: 3 = home, away
    and the alternate; sub_0018EE70) in the mod's FE/teams.db, and textures/uniforms/alts.txt, the
    alternates the exe adds to the jersey bundle as copies of the home ones (teams without the game's own)"""
    import hitzdata
    import nhl
    if not alt_on:
        return
    files = hitzdata.read_files(mod)
    tb = files['teams.db']
    changed = []
    for ab, am in alt_on.items():
        am = am.split('+')[0]
        o = nhl.SLOT_OF[ab] * hitzdata.TEAM_SIZE + 185
        want = 3 if am != 'off' else 2
        if o < len(tb) and tb[o] in (2, 3) and tb[o] != want:
            tb[o] = want
            changed.append(ab)
    if changed:
        hitzdata.save(mod, {'teams.db': tb})
        log('alternate jersey %s: %s (FE/teams.db)' % ('changed for', ', '.join(sorted(changed))))
    p = os.path.join(dest, ALTS_TXT)
    keep = {}                                 # the other teams' lines, when only some are built
    built = {logos.SLOT_ART[nhl.SLOT_OF[ab]][0] for ab in alt_on}
    if os.path.exists(p):
        for ln in open(p, encoding='utf-8'):
            f = ln.split()
            if len(f) == 3 and not f[0].startswith(';'):
                m = (re.fullmatch(r'(?:HE)?([a-z]+?)_?3(?:BAK|09|AZ|A)?', f[2])
                     or re.fullmatch(r'([a-z]+)_g3(?:%s)' % '|'.join(GEAR_ITEMS), f[2]))
                if m and m.group(1) not in built:
                    keep[f[2]] = ln.strip()
    for ab, am in alt_on.items():
        art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
        if am.split('+')[0] == 'template' and art in alt_arts():
            for ln in alt_lines(art):
                keep[ln.split()[2]] = ln
        if am.endswith('+gear'):
            for ln in alt_gear_lines(art):
                keep[ln.split()[2]] = ln
    if keep:
        with open(p, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('; the alternate jerseys the game adds as copies of the home ones: new hash, home hash, name (Mod Studio)\n')
            fh.write(''.join(keep[k] + '\n' for k in sorted(keep)))
    elif os.path.exists(p):
        os.remove(p)


BACKS_INI = 'backs.ini'


def _backs_ini_read(dest):
    """{section: [lines]} of the mod's backs.ini"""
    out, cur = {}, None
    p = os.path.join(dest, BACKS_INI)
    if os.path.exists(p):
        for ln in open(p, encoding='utf-8'):
            ln = ln.strip()
            if ln.startswith('[') and ln.endswith(']'):
                cur = ln[1:-1].lower()
                out[cur] = []
            elif cur and '=' in ln and not ln.startswith(';'):
                out[cur].append(ln)
    return out


def _backs_ini_write(dest, ini):
    """backs.ini: per <art>_<h|a> (the game's texture names) the moves of its name and number, px, y up
    (read by hitz_jersey_patch.c; none: the game's places)"""
    p = os.path.join(dest, BACKS_INI)
    secs = {k: v for k, v in ini.items() if v}
    if not secs:
        if os.path.exists(p):
            os.remove(p)
        return
    with open(p, 'w', encoding='utf-8', newline='\r\n') as f:
        f.write('; the name and number on each back, moved from the game\'s places (px; y up). Written by the Mod Studio.\n')
        for k in sorted(secs):
            f.write('[%s]\n%s\n' % (k, '\n'.join(secs[k])))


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
    return dict(teams=out, styles=styles, defaults=DEFAULTS, shoulder_x=SHOULDER_X, goalie_kits=kits,
                goalie_items=[[k, v] for k, v in MODERN_ITEMS.items()],
                goalie_masks=[[k, v['name'], list(v['layers'])] for k, v in goalie_masks().items()],   # [design, name, its layers]
                # [style, name, [[pattern, name, {item: [[layer, label, default, has]]}, its looks]], its usual pattern]
                goalie_styles=[[k, v['name'], [[pk, pv['name'], style_layers(k + '/' + pk), pattern_looks(k + '/' + pk)]
                                               for pk, pv in v['patterns'].items()], style_of(k)[1]]
                               for k, v in goalie_styles().items()])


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


def numbers_preview(mod, ab, side, t, name=SAMPLE_NAME, number=SAMPLE_NUMBER, back=None):
    """the template's back with a name and number on it as the game stamps them (256x256, `back`: the
    template's own back, float RGB), then its digits and letters (a PNG)"""
    import io
    import nhl
    art = logos.SLOT_ART[nhl.SLOT_OF[ab]][0]
    t = _full(t)
    sd = side_sd(side)
    r = glyph_texture(t, art, sd, '09', mod)
    if r is None:
        return None
    az = glyph_texture(t, art, sd, 'AZ', mod)
    if back is None:
        back = render(mod, ab, t)[1]
    tb = back_tables(t, art, sd, mod)
    lay = back_layout(t, tb[0], tb[1], number, name, tb[2])
    bk = Image.fromarray((np.clip(compose_back(back, {'09': r, 'AZ': az}, lay), 0, 1) * 255).astype(np.uint8)).convert('RGBA')
    bk = bk.rotate(180).resize((512, 512), Image.NEAREST)  # shown as worn, as wide as the digits
    parts = [bk, Image.fromarray(r)] + ([Image.fromarray(az)] if az is not None else [])
    img = Image.new('RGBA', (max(p.width for p in parts), sum(p.height for p in parts) + 8 * (len(parts) - 1)))
    y = 0
    for p in parts:
        img.paste(p, (0, y))
        y += p.height + 8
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


# The goalie, from a renderer capture of a match (2026-12-07, flip 2400: the Islanders' goalie in a relaxed
# stance, head straight ahead -- flip 1800 was a lunge, the head turned; 1200 the faceoff crouch): goalie.pck's 'Player33' (what a match draws: its vertex bytes are the
# draws'; 'Player', 2804 vertices, numbers its bones otherwise) skinned with one bone palette for all his
# draws (rows 96..179, as the skater), his mask Equipg.pck 'Ghe00_0' (the team's _gmask) and his stick
# Equipg.pck 'stick' (_gstick, _gstickblade) drawn fixed-function with their own model matrices, undone
# with the body's camera as the skater's helmet (import_pose); the mask rides bone 30 (the head: its
# offset from it the same in every frame to 3e-5), the stick no one bone. Kept in data/goalie_pose.json.
GOALIE_POSE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data', 'goalie_pose.json')
EQUIPG = {'mask': 3532, 'stick': 0}             # the models' offsets in Equipg.pck


def import_goalie_pose(capture_dir, flip, body, mask, stick):
    """from a RECOMP_MESH_DUMP capture of a match: the goalie's bones (his body draw `body`, a draw
    number) and the model matrices of his mask and stick draws (drawn with the same camera)."""
    import meshdump
    fr = {d['n']: d for d in meshdump.frame(capture_dir, flip)}
    bd = fr[body]
    C = bd['C'].astype(np.float64)
    A = C[187:191]

    def solve(od):
        c74 = od['C'][74].astype(np.float64)
        T = np.array([[C[58, 0], 0, 0, C[59, 0] - c74[0]], [0, C[58, 1], 0, C[59, 1] - c74[1]],
                      [0, 0, C[58, 2], C[59, 2] - c74[2]], [0, 0, 0, 1]])
        return np.round(np.linalg.solve(T @ A, od['C'][0:4].astype(np.float64)), 6).tolist()
    data = dict(source='RECOMP_MESH_DUMP flip %d, draws %d / %d / %d' % (flip, body, mask, stick),
                bones=np.round(C[96:180], 6).tolist(), mask=solve(fr[mask]), stick=solve(fr[stick]))
    with open(GOALIE_POSE, 'w') as fh:
        json.dump(data, fh)
    return data


def goalie_figure():
    """the preview's goalie as a match shows him (GOALIE_POSE): goalie.pck's 'Player33' posed, as
    player_mesh; the jersey and pants take the uniform sheet, 'numbers' the back, Pads / Blocker / Glove
    / gmask / gstick / gstickblade their gear pictures (the mask and stick placed as the game draws them)"""
    import logo3d
    m = player_mesh(data=_ksPX(os.path.join(logos.XBOX, 'Player', 'goalie.pck'), 'Player33'))
    P = np.array(m['positions']); B = np.array(m['bones']); W = np.array(m['weights'])
    parts = dict(m['parts']); U = [list(t) for t in m['uvs']]
    pose = json.load(open(GOALIE_POSE))
    R = np.array(pose['bones'])
    X = np.zeros_like(P)
    for k in range(4):
        i = B[:, k]
        X += W[:, k, None] * np.einsum('nij,nj->ni', np.stack([R[i], R[i + 1], R[i + 2]], 1), np.c_[P, np.ones(len(P))])
    d = open(os.path.join(logos.XBOX, 'Player', 'Equipment', 'Equipg.pck'), 'rb').read()
    for nm, off in EQUIPG.items():
        h = logo3d.parse(d[off:])
        V = h['V']
        H = np.c_[V[:, :3], np.ones(len(V))] @ np.array(pose[nm]).T
        base = len(X)
        N = V[:, 3:6]
        for x in h['mats']:
            T = np.array(logo3d.strip_tris(list(x['idx'])), np.int64).reshape(-1, 3)
            f = np.cross(V[T[:, 1], :3] - V[T[:, 0], :3], V[T[:, 2], :3] - V[T[:, 0], :3])
            back = np.einsum('ij,ij->i', f, N[T].sum(1)) < 0       # wound against the file's own normals
            T[back] = T[back][:, [1, 0, 2]]
            T += base
            item = 'g' + re.sub(r'^[a-z0-9]+_g', '', x['tex'].lower()).split('.')[0]    # buf_gmask.tga -> gmask
            parts.setdefault(item, []).extend(T.tolist())
        X = np.vstack([X, H[:, :3] / H[:, 3:4]]); U += V[:, 6:8].tolist()
    return dict(positions=np.round(X, 5).tolist(), uvs=U, parts=parts)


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
    for v, (s, tt) in arm_strip(m).items():          # the arm quads: the arm picture (arms_with_number)
        U[v] = [s, tt]
    return dict(positions=np.round(X, 5).tolist(), uvs=U, parts=parts)
