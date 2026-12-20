"""The menus' fonts for a mod: the seven of Fe/fonts.cmn, read for the Studio's drawings of the screens and
redrawn from a font file.

A font of the bundle is a glyph table (per character its cell on the sheet, its advance, its offset, and its
kerning: the characters before it that move it) and the sheet, a DXT3 texture. The cell's size in texels is also
its size on screen, so a mod's font has two parts: mods/<mod>/FE/fonts.cmn, the bundle with the new tables and
game-sized sheets, and textures/menufonts/<KEY>_<font>.png, the same sheet at HD times the size, which the
renderer shows in its place (KEY: the new sheet's, gc_textures.xbox_keys). The choices are kept in
studio/menufonts.json.

How the game lays out a string (from captured draws, 2026-12-15): each glyph at pen + its offset, the pen then
moved by its advance and the next one's kerning; centred text is centred on its width up to the last glyph's
right edge; a line is a cell high, and text centred in height has its cells' middle at its place.
"""
import functools
import io
import json
import os
import re
import struct
import threading

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import gc_textures
import hitzdata
import texcodec

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
GAME = os.environ.get('NHLHITZ_GAME') or os.path.join(REPO, 'extracted')
HD, SS = 4, 2                   # the sharp sheet's size; drawn at SS times that and averaged

# id: name, what it is for, cap top and baseline rows in its cell (the fill's), lean in degrees, fill, outline,
# the characters kept from the game whatever the font (marks, cursors, and the pad's buttons)
FONTS = {
    'title_18': ('Headings', 'the name of each screen, at the top', 6, 24, 13, '#000000', '#c6c6c6', '', ()),
    'med_bold_16': ('Menu items', 'menu entries, lists, values, pop-ups', 5, 21, 0, '#dedede', '#000000', '@_', ()),
    'med_ital_15': ('Italic labels', 'button prompts, labels, names, the line on the title screen', 6, 21, 13, '#d2d2d2', '#000000', '', (140, 141)),
    'med_black_16': ('Black on white', 'the lists of teams, calendars, seedings', 5, 21, 0, '#000000', '#efefef', '', ()),
    'help_text': ('Help text', 'the help pages and tutorials (with the buttons in the line)', 11, 22, 0, '#dedede', '#000000', '<>\\', tuple(range(140, 150))),
    'copy_10': ('Small print', 'the legal lines', 4, 14, 0, '#bdbabd', '#000000', '', ()),
    'fixed_scroll': ('Ticker', 'the jukebox\'s song line', 6, 16, 0, '#e7e7e7', '#000000', '@<>\\', ()),
}
# the words' case (mod.ini menu_case, menu_case_keep; the exe rewrites the layouts' words, hitz_fe_patch.c
# patch_case): only fonts with both cases. UPPER and lower also point the font's other letters at these, so the
# words the game's code fills in (names, teams) follow.
CASEABLE = ('title_18', 'med_bold_16', 'med_ital_15', 'med_black_16')
CASES = ('', 'upper', 'lower', 'title', 'sentence')
KEEP_BUILTIN = 'NHL NHLPA CPU MVP HQ OT AI TV II III IV GM PIM GAA HUD DVD PC USA'   # = CASE_KEEP_BUILTIN
MARKS = (0x99, 0xA9, 0xAE)      # TM, (c), (R): the game's small ones, always
OUTLINE = 2.0                   # the originals', in the game's units
DEFAULT = dict(font='', size=100, width=100, fit=True, weight=0, slant=None, outline=OUTLINE, space=0, dy=0, fill='', line='')
RANGE = dict(size=(50, 160), width=(40, 200), weight=(0, 3), slant=(0, 25), outline=(0, 4), space=(-4, 8), dy=(-8, 8))
BUTTONS = {140: 'a', 141: 'b', 142: 'y', 143: 'x', 144: 'lt', 145: 'rt', 146: 'ltrt', 147: 'lb', 148: 'rb', 149: 'view'}
STRETCH, SPREAD = 1.15, 3.0     # how far "fit" widens a narrow font's letters, then its spacing (units)
# the letters a font's width is judged by: the menus' own mix, small letters and capitals
USUAL = 'exhibitionfranchiseseasontourneyoptionsminigameshockeyschoolSELECTBACKHELPCONTINUETEAMSPLAYERS'
_LOCK = threading.RLock()


def _disc():
    for d in ('Fe', 'FE', 'fe'):
        p = os.path.join(GAME, d, 'fonts.cmn')
        if os.path.exists(p):
            return p
    raise ValueError('the game\'s Fe/fonts.cmn is not there')


def _mine(mod):
    return os.path.join(hitzdata.MODS, mod, 'FE', 'fonts.cmn')


def _tex(mod):
    return os.path.join(hitzdata.MODS, mod, 'textures', 'menufonts')


def _file(mod):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'menufonts.json')


def _parse(path, t):
    """{font: dict(i its entry, head the chunk up to the sheet, glyphs {code: (x, y, w, h, advance, offset)},
    order [code], kern {code: {the one before: move}}, w, h, name, crc, key, sheet RGBA)}"""
    import logo3d
    with open(path, 'rb') as fh:
        d = fh.read()
    out = {}
    for i, (_, o, size, _p) in enumerate(logo3d.read_bundle(d)):
        e = d[o:o + size]
        ml = struct.unpack_from('<I', e, 12)[0]
        m = e[16:16 + ml]
        n, nk, _, ko = struct.unpack_from('<IIII', m, 4)
        pairs = [struct.unpack_from('<If', m, ko - 8 + 8 * k) for k in range(nk)]
        glyphs, kern, order = {}, {}, []
        for g in range(n):
            c, cn, x, y, w, h, adv, xo, k0 = struct.unpack_from('<HH6fI', m, 20 + 32 * g)
            glyphs[c] = (x, y, w, h, adv, xo)
            order.append(c)
            if cn:
                kern[c] = dict(pairs[k0:k0 + cn])
        (_, name, b, c), = gc_textures.file_chunks('Fe/fonts.cmn', e[16 + ml:])
        out[re.sub(r'\.tga$', '', name)] = dict(
            i=i, meta=m, glyphs=glyphs, order=order, kern=kern, w=c['w'], h=c['h'], name=c['name'], crc=c['crc'],
            key=gc_textures.xbox_keys(b, c)[0], sheet=np.ascontiguousarray(texcodec.xb_decode(b, c)))
    return out


_parse = functools.lru_cache(maxsize=6)(_parse)


def _load(path):
    return _parse(path, os.path.getmtime(path))


def game():
    return _load(_disc())


def current(mod):
    """the fonts as this mod shows them"""
    return _load(_mine(mod)) if mod and os.path.exists(_mine(mod)) else game()


def settings(mod):
    """{font: its choices} of the fonts this mod redraws"""
    f = _file(mod) if mod else ''
    if not f or not os.path.exists(f):
        return {}
    with open(f, encoding='utf-8') as fh:
        return {k: dict(DEFAULT, **v) for k, v in json.load(fh).items() if k in FONTS}


def lib_fonts(mod):
    """the files of the font library this mod's menus use (jerseys.keep_lib_fonts)"""
    return {v['font'][2:] for v in settings(mod).values() if v['font'].startswith('u:')}


def cases(mod):
    """{font: 'upper' | 'lower' | 'title' | 'sentence'} of mod.ini's menu_case"""
    import modpkg
    out = {}
    for t in (modpkg._ini(mod).get('mod', 'menu_case', fallback='') if mod else '').replace(',', ' ').split():
        f, _, c = t.partition(':')
        if f in CASEABLE and c in CASES[1:]:
            out[f] = c
    return out


def keep_words(mod):
    import modpkg
    return modpkg._ini(mod).get('mod', 'menu_case_keep', fallback='') if mod else ''


def _swap(table, kern, order, case):
    """the glyph table and kerning with the small letters pointing at the capitals (upper) or the other way"""
    if case not in ('upper', 'lower'):
        return table, kern
    m = {}
    for c in order:
        if not chr(c).isascii() or not chr(c).isalpha():
            continue
        t = ord(chr(c).upper() if case == 'upper' else chr(c).lower())
        if t != c and t in table:
            m[c] = t
    new = dict(table)
    for c, t in m.items():
        new[c] = table[t]
    mk = lambda c: m.get(c, c)
    nk = {c: {p: kern.get(mk(c), {}).get(mk(p), 0.0) for p in before} for c, before in kern.items()}
    return new, nk


def set_case(mod, f, case):
    """the words of font f in this case ('' as the layouts have them)"""
    import modpkg
    if f not in CASEABLE or case not in CASES:
        raise ValueError('no such case for that font')
    with _LOCK:
        cs = cases(mod)
        was = cs.get(f, '')
        if case:
            cs[f] = case
        else:
            cs.pop(f, None)
        modpkg.set_info(mod, dict(menu_case=' '.join('%s:%s' % kv for kv in sorted(cs.items()))))
        if {was, case} & {'upper', 'lower'}:              # the font itself changes
            save(mod, [f], settings(mod).get(f))


def set_keep(mod, words):
    """words kept as written, whatever the case (NHL, CPU are kept anyway)"""
    import modpkg
    ws = re.findall(r"[A-Za-z0-9']+", str(words or ''))
    modpkg.set_info(mod, dict(menu_case_keep=' '.join(dict.fromkeys(ws))[:480]))


# ------------------------------------------------------------------ drawing
def _rgb(c):
    return np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)], np.float32)


def _big(im, k):
    """k times the size, smooth, the colours of clear pixels kept out of the edges"""
    return im if k == 1 else im.convert('RGBa').resize((im.width * k, im.height * k), Image.BICUBIC).convert('RGBA')


def _button(cell, code, k):
    """a button's cell with the modern art the game shows (data/buttons, from make_glyphs.py), fitted where the
    old one sat (hitz_glyphs.c draw_glyph)"""
    a = np.asarray(cell)[..., 3] > 40
    ys, xs = np.nonzero(a.any(1))[0], np.nonzero(a.any(0))[0]
    x, y, w, h = int(xs[0]), int(ys[0]), int(xs[-1] - xs[0] + 1), int(ys[-1] - ys[0] + 1)
    if code == 149:                                     # View sits as A does, not as the old wide oval
        x, y, w, h = 4, 1, 24, 30
    g = Image.open(os.path.join(HERE, 'data', 'buttons', BUTTONS[code] + '.png')).convert('RGBA')
    g = g.crop(g.getchannel('A').point(lambda v: 255 * (v > 40)).getbbox())
    s = min(w * k / g.width, h * k / g.height)
    g = g.resize((max(1, round(g.width * s)), max(1, round(g.height * s))), Image.LANCZOS)
    out = Image.new('RGBA', (cell.width * k, cell.height * k))
    out.paste(g, (round(x * k + (w * k - g.width) / 2), round(y * k + (h * k - g.height) / 2)))
    return out


def _kept(f, code, k):
    """a character's cell as the game draws it, k times its size"""
    src = game()[f]
    x, y, w, h = (int(v) for v in src['glyphs'][code][:4])
    cell = Image.fromarray(src['sheet'][y:y + h, x:x + w])
    return _button(cell, code, k) if code in FONTS[f][8] else _big(cell, k)


def _mask(font, ch, K, width, tan, up, down, mid):
    """a character as a mask (L) and its left edge and middle line's row: (mask, left, row of the baseline), all
    in 1 / K units; squeezed above / below the baseline when taller than `up` / `down`"""
    x0, y0, x1, y1 = font.getbbox(ch, anchor='ls')
    if x1 <= x0 or y1 <= y0:
        return None
    x0, y0, x1, y1 = int(np.floor(x0)) - 1, min(int(np.floor(y0)) - 1, 0), int(np.ceil(x1)) + 1, max(int(np.ceil(y1)) + 1, 0)
    im = Image.new('L', (x1 - x0, y1 - y0), 0)
    ImageDraw.Draw(im).text((-x0, -y0), ch, font=font, fill=255, anchor='ls')
    box = im.getbbox()
    if not box:
        return None
    a, b = -y0 - box[1], box[3] + y0                   # its ink above and below the baseline
    ka, kb = min(1.0, up / a) if a > 0 else 1.0, min(1.0, down / b) if b > 0 else 1.0
    top, bot = im.crop((0, 0, im.width, -y0)), im.crop((0, -y0, im.width, im.height))
    w = max(1, round(im.width * width))
    ha, hb = round(top.height * ka), round(bot.height * kb)
    out = Image.new('L', (w, ha + hb))
    if ha:
        out.paste(top.resize((w, ha), Image.LANCZOS), (0, 0))
    if hb:
        out.paste(bot.resize((w, hb), Image.LANCZOS), (0, ha))
    left = x0 * width
    if tan:                                             # leaned about the middle of the capitals: it stays put
        ext = int(np.ceil((ha + hb) * tan)) + 2
        shift = (ha - mid) * tan                        # the top row's move right
        lo = min(0.0, shift - (ha + hb) * tan)
        out = out.transform((w + ext, out.height), Image.AFFINE, (1, tan, lo - shift, 0, 1, 0), Image.BICUBIC)
        left += lo
    box = out.getbbox()
    out = out.crop((box[0], 0, box[2], out.height))
    return out, left + box[0], ha


def _has(font, missing, ch):
    """the font has this character (not its empty box)"""
    if ch == ' ':
        return True
    m = font.getmask(ch)
    return m.size[0] > 0 and m.size[1] > 0 and (m.size, bytes(m)) != missing


def _encode(rgba):
    """DXT3 blocks of a picture (its ends on each block's darkest and lightest visible pixel)"""
    h, w = rgba.shape[:2]
    b = rgba.reshape(h // 4, 4, w // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.float32)
    n = len(b)
    a4 = np.clip(np.round(b[..., 3] / 17), 0, 15).astype(np.uint8)
    lum = b[..., :3].sum(2)
    seen = a4 > 0
    any_ = seen.any(1)
    hi = np.where(seen, lum, -1).argmax(1)
    lo = np.where(seen, lum, 1e9).argmin(1)
    i = np.arange(n)
    c = np.stack([b[i, hi, :3], b[i, lo, :3]], 1) * any_[:, None, None]
    q = (np.round(c[..., 0] / 255 * 31).astype(np.uint32) << 11) | (np.round(c[..., 1] / 255 * 63).astype(np.uint32) << 5) | np.round(c[..., 2] / 255 * 31).astype(np.uint32)
    e = np.stack([(q >> 11) / 31 * 255, (q >> 5 & 63) / 63 * 255, (q & 31) / 31 * 255], -1)
    pal = np.stack([e[:, 0], e[:, 1], (2 * e[:, 0] + e[:, 1]) / 3, (e[:, 0] + 2 * e[:, 1]) / 3], 1)
    idx = ((b[:, :, None, :3] - pal[:, None]) ** 2).sum(-1).argmin(2).astype(np.uint32)
    out = np.zeros((n, 16), np.uint8)
    out[:, :8] = a4[:, 0::2] | a4[:, 1::2] << 4
    out[:, 8:10] = q[:, 0].astype('<u2').view(np.uint8).reshape(-1, 2)
    out[:, 10:12] = q[:, 1].astype('<u2').view(np.uint8).reshape(-1, 2)
    word = (idx << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype('<u4')
    out[:, 12:] = word.view(np.uint8).reshape(-1, 4)
    return out.tobytes()


def _fonts_at(st, mod, px):
    import jerseys
    f = jerseys._ttf(st['font'], mod, px)
    if f is None:
        raise ValueError('the font file %s is not there' % st['font'][2:])
    return f


def italic(st, mod):
    """the font file is an italic already: it is not leaned unless asked"""
    return 'italic' in ' '.join(x or '' for x in _fonts_at(st, mod, 20).getname()).lower() or 'oblique' in st['font'].lower()


def _deg(f, st, mod):
    """how far the letters lean: as set, else as the game's do"""
    if st['slant'] is not None:
        return st['slant']
    try:
        return 0 if italic(st, mod) else FONTS[f][4]
    except (OSError, ValueError):
        return FONTS[f][4]


def draw(f, st, mod):
    """font f redrawn with the choices st: (glyph table, kerning, sharp sheet RGBA image, w, h), the table in the
    game's units on a w x h sheet"""
    src = game()[f]
    _, _, cap, base, _, fill, line, keep, buttons = FONTS[f]
    K = HD * SS
    cell_h = int(max(g[3] for c, g in src['glyphs'].items() if c not in buttons))
    ol = float(st['outline'])
    weight = float(st['weight'])
    probe = _fonts_at(st, mod, 400)
    ink = probe.getbbox('H', anchor='ls')
    want = max((base - cap) * st['size'] / 100.0 - 2 * weight, 3) * K
    font = _fonts_at(st, mod, max(8, round(400 * want / max(1, -ink[1]))))
    m = font.getmask('￾')
    missing = (m.size, bytes(m))
    chars = [c for c in src['order'] if c not in buttons and c not in MARKS and chr(c) not in keep and _has(font, missing, chr(c))]
    if not any(chr(c).isalpha() for c in chars):
        raise ValueError('that font has no letters the menus can use')
    adv = {c: font.getlength(chr(c)) / K for c in chars}
    wide, space = st['width'] / 100.0, st['space']
    if st['fit']:                                       # words as long as the game's: the layouts count on it
        L = [(adv[ord(ch)], src['glyphs'][ord(ch)][4]) for ch in USUAL if ord(ch) in adv]
        new, old, n = sum(a for a, _ in L), sum(b for _, b in L), max(1, len(L))
        k = (old - n * (2 * weight + space)) / max(new, 1e-3)
        if k < wide:                                    # wider than the game's: narrowed
            wide = max(k, 0.3)
        else:                                           # narrower: widened a little, then spaced out
            wide = min(k, wide * STRETCH)
            space += min(max(0.0, (old - new * wide) / n - 2 * weight - space), SPREAD)
    tan = float(np.tan(np.radians(_deg(f, st, mod))))
    row = base + st['dy'] - weight                      # the baseline's row in the cell
    grow = ol + weight
    pad = int(np.ceil(grow))

    def build(gw):
        """the cells, the letters drawn gw times as wide as they advance (1: as the font has them)"""
        cells = {}                                      # code -> (w, picture or mask, offset, advance)
        for c in src['order']:
            g = src['glyphs'][c]
            if c not in chars:
                cells[c] = dict(w=int(g[2]), h=int(g[3]), keep=True, xo=g[5], adv=g[4])
                continue
            a = float(g[4]) if c == 32 and st['fit'] else adv[c] * wide + 2 * weight + space
            r = _mask(font, chr(c), K, wide * gw, tan, (row - grow) * K, (cell_h - row - grow) * K, (row - cap) * K / 2)
            if r is None:
                cells[c] = dict(w=1, h=cell_h, adv=a, xo=0.0)
                continue
            im, left, up = r
            cells[c] = dict(w=int(np.ceil(im.width / K)) + 2 * pad, h=cell_h, im=im, up=up, pad=pad, adv=a,
                            xo=left / K + weight - pad + adv[c] * wide * (1 - gw) / 2)   # narrowed about its middle
        return cells

    def pack(cells, W, H, gap):
        """rows of cells, the tallest first; True when they fit on W x H"""
        x = y = rowh = 0
        for c in sorted(cells, key=lambda c: (-cells[c]['h'], -cells[c]['w'])):
            q = cells[c]
            if x + q['w'] + gap > W:
                x, y, rowh = 0, y + rowh + gap, 0
            q['x'], q['y'] = x + gap // 2 + gap % 2, y + gap // 2 + gap % 2
            x += q['w'] + gap
            rowh = max(rowh, q['h'])
        return y + rowh + gap <= H

    # The game's own sheet size, never larger (a mod's fonts once came out on sheets twice the size, user
    # 2026-12-19): tighter gaps first, then letters drawn a little narrower (their advance kept, so lines
    # stay as long), at most to 70%
    W, H = src['w'], src['h']
    for gw in [1.0] + [1.0 - 0.03 * k for k in range(1, 11)]:
        cells = build(gw)
        if pack(cells, W, H, 2) or pack(cells, W, H, 1):
            break
    else:
        for _ in range(4):                              # still too many: as before, a larger sheet
            W, H = (W * 2, H) if W <= H else (W, H * 2)
            if pack(cells, W, H, 1):
                break
    import jerseys
    mask = Image.new('L', (W * K, H * K), 0)
    for q in cells.values():
        if 'im' in q:
            mask.paste(q['im'], (q['x'] * K + q['pad'] * K, q['y'] * K + round(row * K) - q['up']))
    ink = np.asarray(mask) > 127
    if weight:
        ink = jerseys._grow(ink, weight * K)
    edge = jerseys._grow(ink, ol * K) if ol else ink
    cover = lambda a: a.reshape(H * HD, SS, W * HD, SS).mean((1, 3), dtype=np.float32)
    ca, ce = cover(ink)[..., None], cover(edge)[..., None]
    col = (_rgb(st['fill'] or fill) * ca + _rgb(st['line'] or line) * np.maximum(ce - ca, 0)) / np.maximum(ce, 1e-3)
    sharp = Image.fromarray(np.concatenate([col, ce * 255], 2).round().clip(0, 255).astype(np.uint8))
    table = {}
    for c, q in cells.items():
        if q.get('keep'):
            sharp.paste(_kept(f, c, HD), (q['x'] * HD, q['y'] * HD))
        table[c] = (float(q['x']), float(q['y']), float(q['w']), float(q['h']), round(q['adv'] * 4) / 4, round(q['xo'], 3))
    kern = {}
    for c, before in src['kern'].items():               # the pairs the game has, the font's own moves
        kern[c] = {p: 0.0 if c not in chars or p not in chars else
                   round((font.getlength(chr(p) + chr(c)) - font.getlength(chr(p)) - font.getlength(chr(c))) / K * wide * 4) / 4
                   for p in before}
    return table, kern, sharp, W, H


def _meta(f, table, kern):
    """the font's glyph table chunk with these places and kerning"""
    src = game()[f]
    m = bytearray(src['meta'])
    ko = struct.unpack_from('<I', m, 16)[0] - 8
    for g, c in enumerate(src['order']):
        struct.pack_into('<6f', m, 24 + 32 * g, *table[c])
        k0 = struct.unpack_from('<I', m, 48 + 32 * g)[0]
        for k, v in enumerate(kern.get(c, {}).values()):
            struct.pack_into('<f', m, ko + 8 * (k0 + k) + 4, v)
    return bytes(m)


def _plain(f, case):
    """the game's own font with its letters swapped for this case: (the bundle entry, None)"""
    import logo3d
    src = game()[f]
    table, kern = _swap({c: tuple(g) for c, g in src['glyphs'].items()}, src['kern'], src['order'], case)
    with open(_disc(), 'rb') as fh:
        d = fh.read()
    _, o, n, _p = logo3d.read_bundle(d)[src['i']]
    e = d[o:o + n]
    ml = struct.unpack_from('<I', e, 12)[0]
    return e[:16] + _meta(f, table, kern) + e[16 + ml:], None


def _entry(f, table, kern, sharp, w, h):
    """(the bundle entry, its sheet's key)"""
    src = game()[f]
    m = _meta(f, table, kern)
    small = np.asarray(sharp.convert('RGBa').resize((w, h), Image.BOX).convert('RGBA'))
    data = _encode(small)
    sheet = texcodec.xb_chunk(src['name'], src['crc'], w, h, 'DXT3', 2, data)
    body = struct.pack('<II', 0x00015010, len(m)) + bytes(m) + sheet
    import xxhash
    return struct.pack('<II', 0x80015011, len(body)) + body, xxhash.xxh3_64(data).intdigest()


def _clean(st):
    """a font's choices from the page, checked"""
    out = dict(DEFAULT)
    out['font'] = str(st.get('font') or '')
    out['fit'] = bool(st.get('fit', True))
    for k, (lo, hi) in RANGE.items():
        v = st.get(k, DEFAULT[k])
        out[k] = None if v is None and k == 'slant' else max(lo, min(hi, float(DEFAULT[k] if v is None else v)))
    for k in ('fill', 'line'):
        v = str(st.get(k) or '')
        out[k] = v.lower() if re.match(r'^#[0-9a-fA-F]{6}$', v) else ''
    return out


def save(mod, ids, st):
    """these fonts redrawn with the choices st (None, or no font file: the game's own again)"""
    import logo3d
    with _LOCK:
        have = settings(mod)
        st = _clean(st) if st and st.get('font') else None
        cs = cases(mod)
        swapped = {f for f, c in cs.items() if c in ('upper', 'lower')}
        made = {}
        for f in ids:
            if f not in FONTS:
                raise ValueError('no such menu font')
            if st:
                table, kern, sharp, w, h = draw(f, st, mod)
                table, kern = _swap(table, kern, game()[f]['order'], cs.get(f))
                made[f] = _entry(f, table, kern, sharp, w, h) + (sharp,)
                have[f] = st
            else:
                have.pop(f, None)
                if f in swapped:
                    made[f] = _plain(f, cs[f]) + (None,)
        with open(_disc(), 'rb') as fh:
            base = fh.read()
        ents = logo3d.read_bundle(base)
        inbundle = set(have) | swapped
        if inbundle:
            old = _load(_mine(mod)) if os.path.exists(_mine(mod)) else {}
            raw = open(_mine(mod), 'rb').read() if old else b''
            repl = {}
            for f in inbundle:
                i = game()[f]['i']
                if f in made:
                    repl[i] = made[f][0]
                elif old:
                    _, o, n, _p = logo3d.read_bundle(raw)[i]
                    repl[i] = raw[o:o + n]
            assert len(ents) == len(game())
            os.makedirs(os.path.dirname(_mine(mod)), exist_ok=True)
            tmp = _mine(mod) + '.new'
            with open(tmp, 'wb') as fh:
                fh.write(logo3d.rebuild(base, repl))
            os.replace(tmp, _mine(mod))
        elif os.path.exists(_mine(mod)):
            os.remove(_mine(mod))
        os.makedirs(_tex(mod), exist_ok=True)
        for n in os.listdir(_tex(mod)):
            if any(n.endswith('_%s.png' % f) for f in ids):
                os.remove(os.path.join(_tex(mod), n))
        for f, (_, key, sharp) in made.items():
            if sharp is not None:
                sharp.save(os.path.join(_tex(mod), '%016X_%s.png' % (key, f)))
        if not os.listdir(_tex(mod)):
            os.rmdir(_tex(mod))
        os.makedirs(os.path.dirname(_file(mod)), exist_ok=True)
        if have:
            with open(_file(mod), 'w', encoding='utf-8') as fh:
                json.dump(have, fh, indent=1)
        elif os.path.exists(_file(mod)):
            os.remove(_file(mod))
        import jerseys
        jerseys.keep_lib_fonts(mod)


# ------------------------------------------------------------------ for the page
def listing(mod):
    """the fonts with their tables (the Studio lays its drawings out with them) and the mod's choices"""
    import jerseys
    import menuart
    now, st, cs = current(mod), settings(mod), cases(mod)
    v = int(os.path.getmtime(_mine(mod)) * 1000) if mod and os.path.exists(_mine(mod)) else 0
    used = menuart.font_use()
    table = lambda x: dict(w=x['w'], h=x['h'], line=max(g[3] for c, g in x['glyphs'].items() if c < 127),
                           glyphs={c: [round(q, 3) for q in g] for c, g in x['glyphs'].items()},
                           kern={c: {p: k for p, k in d.items() if k} for c, d in x['kern'].items() if any(d.values())})
    return dict(v=v, fonts=[dict(id=f, label=d[0], what=d[1], lean=d[4], fill=d[5], line=d[6], now=table(now[f]), game=table(game()[f]),
                                 set=dict(st[f], deg=_deg(f, st[f], mod)) if f in st else None, screens=used.get(f, []),
                                 case=cs.get(f, ''), caseable=f in CASEABLE) for f, d in FONTS.items()],
                default=DEFAULT, range=RANGE, ttfs=jerseys.ttf_list(mod), keep=keep_words(mod), keep_builtin=KEEP_BUILTIN)


def sheet(mod, f, what='now'):
    """a font's sheet as the game shows it, HD times its size: a mod's sharp one, else the game's own with the
    modern buttons"""
    if f not in FONTS:
        raise ValueError('no such menu font')
    if what == 'now' and mod and f in settings(mod) and os.path.isdir(_tex(mod)):
        for n in os.listdir(_tex(mod)):
            if n.endswith('_%s.png' % f):
                return Image.open(os.path.join(_tex(mod), n)).convert('RGBA')
    src = game()[f]
    im = _big(Image.fromarray(src['sheet']), HD)
    for c in FONTS[f][8]:
        x, y = (int(q) for q in src['glyphs'][c][:2])
        im.paste(_kept(f, c, HD), (x * HD, y * HD))
    return im


def text(mod, s, f='med_ital_15', pad=8):
    """a line of text as the game draws it, white, at the font's own size with pad around"""
    font, im = current(mod)[f], sheet(mod, f)
    g, pen, at, prev = font['glyphs'], 0.0, [], None
    for c in map(ord, s):
        c = c if c in g else 32
        pen += font['kern'].get(c, {}).get(prev, 0)
        at.append((pen + g[c][5], g[c]))
        pen, prev = pen + g[c][4], c
    lo = min([0] + [x for x, _ in at])
    w, h = max([1] + [x + q[2] for x, q in at]) - lo, max(q[3] for c, q in g.items() if c < 127)
    out = Image.new('RGBA', (round((w + 2 * pad) * HD), round((h + 2 * pad) * HD)))
    for x, q in at:
        cell = im.crop(tuple(round(v * HD) for v in (q[0], q[1], q[0] + q[2], q[1] + q[3])))
        out.alpha_composite(cell, (max(0, round((x - lo + pad) * HD)), pad * HD))
    return out.resize((round(w + 2 * pad), round(h + 2 * pad)), Image.LANCZOS)
