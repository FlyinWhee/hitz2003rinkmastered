"""Generate the modern (Xbox One layout) button glyphs in the game's glossy gem style.

Shapes and letters come from Kenney's Input Prompts (CC0, scripts/assets/kenney_input_prompts); the
gloss, bevel, outline and colours are drawn here to sit with the game's 2002 art. The Duke's black and
white buttons become LB and RB (what xinput_device.c maps them to), the L / R triggers LT / RT.

The game shows button glyphs two ways, and both are matched by the content hash of the decoded
texture (texture_content_hash.h, the same key the texture pack uses):
  * whole textures in FE/images.cmn and FE/asynch.cmn (accept_button.tga ...), replaced outright;
  * cells of two font sheets in FE/fonts.cmn (help_text: codes 140-148, med_ital_15: 140-141, drawn
    inline in help and tutorial text). Only the cell rectangles are stored; hitz_glyphs.c builds the
    replacement sheet at run time from the game's own pixels, so no game art is copied into the exe.

    python scripts/make_glyphs.py [--preview out.png] [--game extracted]

writes native/src/hitz_glyphs_data.h (one 128x128 PNG per glyph, the hash tables, the cells) and the same
glyphs as files in scripts/modstudio/data/buttons/.
"""
import argparse
import io
import os
import struct
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'scripts', 'assets', 'kenney_input_prompts')
OUT = os.path.join(ROOT, 'native', 'src', 'hitz_glyphs_data.h')
SIZE = 128
PNGS = os.path.join(ROOT, 'scripts', 'modstudio', 'data', 'buttons')    # the same glyphs for the Studio (menufonts.py)

# glyph ids (hitz_glyphs.h HG_*), in order
GLYPHS = ['a', 'b', 'x', 'y', 'lb', 'rb', 'lt', 'rt', 'ltrt', 'view']
COL = {'a': (124, 194, 66), 'b': (232, 69, 44), 'x': (46, 143, 224), 'y': (246, 184, 28)}
# the game's textures -> glyph
TEXTURES = {'accept_button.tga': 'a', 'back_button.tga': 'b', 'secondary_button.tga': 'x', 'secondary_2.tga': 'y',
            'help_button.tga': 'lb', 'tertiary_left.tga': 'rb', 'left_trigger.tga': 'lt', 'right_trigger.tga': 'rt',
            'toggle_button.tga': 'ltrt',
            # the View button (opens the edition's options) has no Duke counterpart: it takes the place of
            # circle_hilight.tga, a 32x32 texture no package names and no session drew (texture dumps)
            'circle_hilight.tga': 'view'}
# font sheet characters -> glyph (help_text 146-149 appear in no text; 149, a wide oval, carries View)
# textures replaced by plain black (no glyph): the loading screen's controls card
BLANK_TEXTURES = {'tip_1.tga'}
# textures drawn fully transparent while the new controls screen is on: the old controls screen's
# OCTOFRAME bracket, left in place as the renderer's "this screen is up" marker
CLEAR_TEXTURES = {'octoframe.tga'}
FONT_CELLS = {'help_text.tga': {140: 'a', 141: 'b', 142: 'y', 143: 'x', 144: 'lt', 145: 'rt', 146: 'ltrt',
                                147: 'lb', 148: 'rb', 149: 'view'},
              'med_ital_15.tga': {140: 'a', 141: 'b'}}


# ---------------------------------------------------------------- the game's files
def c565(v):
    return np.array([((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31], np.int32)


def dxt(data, w, h, alpha):
    """DXT1 / DXT3 level 0 -> RGBA, bit-identical to the renderer's decode (the hashes depend on it)"""
    out = np.zeros((h, w, 4), np.uint8)
    bs = 16 if alpha else 8
    p = 0
    for by in range(0, max(h, 4), 4):
        for bx in range(0, max(w, 4), 4):
            blk = data[p:p + bs]; p += bs
            if alpha:
                av = int.from_bytes(blk[:8], 'little'); cb = blk[8:]
            else:
                cb = blk
            c0, c1, bits = struct.unpack_from('<HHI', cb)
            k0, k1 = c565(c0), c565(c1)
            if alpha or c0 > c1:
                pal = [k0, k1, (2 * k0 + k1) // 3, (k0 + 2 * k1) // 3]; pa = [255] * 4
            else:
                pal = [k0, k1, (k0 + k1) // 2, np.zeros(3, np.int32)]; pa = [255, 255, 255, 0]
            for i in range(16):
                x, y = bx + (i & 3), by + (i >> 2)
                if x >= w or y >= h:
                    continue
                k = (bits >> (2 * i)) & 3
                out[y, x, :3] = pal[k]
                out[y, x, 3] = ((av >> (4 * i)) & 15) * 17 if alpha else pa[k]
    return out


def pxhash(img):
    """texture_content_hash.h px_hash over the decoded BGRA pixels"""
    h, w = img.shape[:2]
    head = struct.pack('<II', w, h)
    bgra = img[..., [2, 1, 0, 3]].tobytes()
    return (zlib.crc32(bgra, zlib.crc32(head)) << 32) | zlib.adler32(bgra, zlib.adler32(head))


def chunk_texture(d, k):
    """the gmIX chunk at k: (name, decoded RGBA)"""
    nl = struct.unpack_from('<I', d, k + 8)[0]
    name = d[k + 12:k + 12 + nl].split(b'\0')[0].decode('latin-1').lower()
    q = k + 12 + nl
    w, h = struct.unpack_from('<II', d, q + 4)
    kind = d[q + 12:q + 16]
    if kind not in (b'1TXD', b'3TXD'):
        return name, None
    return name, dxt(d[q + 20:], w, h, kind == b'3TXD')


def footprint(img, x=0, y=0, w=None, h=None):
    """the visible part (alpha > 40) of img, or of its (x, y, w, h) region: (x0, y0, w, h) in its pixels"""
    a = img[y:y + (h or img.shape[0]), x:x + (w or img.shape[1]), 3]
    ys = np.where(a.max(1) > 40)[0]; xs = np.where(a.max(0) > 40)[0]
    if not len(ys):
        return 0, 0, a.shape[1], a.shape[0]
    return int(xs[0]), int(ys[0]), int(xs[-1] - xs[0] + 1), int(ys[-1] - ys[0] + 1)


def texture_hashes(path, boxes, blanks=None):
    """{content hash: glyph}; boxes[glyph] = the original's footprint and size (it decides the new one's);
    blanks collects the hashes of BLANK_TEXTURES"""
    d = open(path, 'rb').read()
    found = {}
    k = d.find(b'gmIX')
    while k >= 0:
        nl = struct.unpack_from('<I', d, k + 8)[0]
        if nl <= 128:
            name = d[k + 12:k + 12 + nl].split(b'\0')[0].decode('latin-1').lower()
            if blanks is not None and (name in BLANK_TEXTURES or name in CLEAR_TEXTURES):
                _, img = chunk_texture(d, k)
                if img is not None:
                    blanks[pxhash(img)] = name
            if name in TEXTURES:
                _, img = chunk_texture(d, k)
                if img is not None:
                    found.setdefault(pxhash(img), TEXTURES[name])
                    boxes.setdefault(TEXTURES[name], (footprint(img), img.shape[1], img.shape[0]))
        k = d.find(b'gmIX', k + 4)
    return found


def font_sheets(path):
    """[(hash, w, h, [(glyph, x, y, w, h)])] for the sheets in FONT_CELLS"""
    d = open(path, 'rb').read()
    rd = lambda p: struct.unpack_from('<I', d, p)[0]
    out = []
    p = 0
    while p + 16 < len(d):
        if rd(p) == 0x80015011 and rd(p + 8) == 0x00015010:
            ml = rd(p + 12); m = p + 16; cnt = rd(m + 4); end = p + 8 + rd(p + 4)
            name, img = chunk_texture(d, d.find(b'gmIX', m + ml, end))
            if name in FONT_CELLS and img is not None:
                cells = []
                for i in range(cnt):
                    g = m + 20 + 32 * i
                    code = rd(g) & 0xFFFF
                    if code in FONT_CELLS[name]:
                        x, y, w, h = (int(v) for v in struct.unpack_from('<4f', d, g + 4))
                        fx, fy, fw, fh = footprint(img, x, y, w, h)     # where the old button sat in its cell
                        cells.append((FONT_CELLS[name][code], x, y, w, h, x + fx, y + fy, fw, fh))
                # View sits where A does in its cell (149's own oval is wide and short)
                a = [c for c in cells if c[0] == 'a']
                if a:
                    cells = [c if c[0] != 'view' else c[:5] + (c[1] + a[0][5] - a[0][1], c[2] + a[0][6] - a[0][2]) + a[0][7:]
                             for c in cells]
                out.append((pxhash(img), img.shape[1], img.shape[0], name, cells))
            p = end
        else:
            p += 4
    return out


# ---------------------------------------------------------------- the gem style
def blur(m, r):
    im = Image.fromarray((np.clip(m, 0, 1) * 255).astype(np.uint8))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(r)), np.float32) / 255.0


def masks(name):
    """shape (outline filled in) and letter (Kenney's letters are holes in the shape)"""
    a = np.asarray(Image.open(os.path.join(ASSETS, name + '.png')).convert('RGBA'), np.float32)[..., 3] / 255.0
    h, w = a.shape
    big = Image.new('L', (w + 2, h + 2), 0)
    big.paste(Image.fromarray(((a > 0.5) * 255).astype(np.uint8)), (1, 1))
    ImageDraw.floodfill(big, (0, 0), 128)
    outside = np.asarray(big, np.uint8)[1:-1, 1:-1] == 128
    filled = np.where(outside, 0.0, 1.0)
    shape = np.where(outside, a, np.maximum(blur(filled, 0.6), a))
    letter = np.clip(filled - a, 0, 1) * (1 - outside)
    return shape, letter


def gloss(shape, top, bot, rim, letter, lcol):
    h, w = shape.shape
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    ys = np.where(shape.max(1) > 0.5)[0]; xs = np.where(shape.max(0) > 0.5)[0]
    y0, y1, x0, x1 = ys[0], ys[-1], xs[0], xs[-1]
    t = np.clip((yy - y0) / max(1, y1 - y0), 0, 1)[..., None]
    rgb = np.array(top, np.float32) / 255 * (1 - t) + np.array(bot, np.float32) / 255 * t
    inner = blur(shape, 5)
    edge = np.clip((0.75 - inner) / 0.75, 0, 1) * shape                       # bevel: rim colour at the edge
    rgb = rgb * (1 - 0.55 * edge[..., None]) + np.array(rim, np.float32) / 255 * 0.55 * edge[..., None]
    b3 = blur(shape, 3)
    lit = np.clip(b3 - np.roll(np.roll(b3, 4, 0), 4, 1), 0, 1)               # the lit top-left edge
    rgb = rgb + 0.55 * lit[..., None]
    cx, cy, rx, ry = (x0 + x1) / 2, y0 + (y1 - y0) * 0.20, (x1 - x0) * 0.30, (y1 - y0) * 0.13
    avoid = 1 - np.clip(blur(letter, 4) * 3, 0, 1)                            # the shine stays off the letter
    spec = np.clip(1 - ((xx - cx) / rx) ** 2 - ((yy - cy) / ry) ** 2, 0, 1) ** 0.8 * 0.30 * inner * avoid
    rgb = rgb + spec[..., None]
    ol = np.clip(blur(letter, 3.0) * 3, 0, 1) * (1 - letter)                 # dark outline round the letter
    rgb = rgb * (1 - ol[..., None])
    rgb = rgb * (1 - letter[..., None]) + np.array(lcol, np.float32) / 255 * letter[..., None]
    return np.dstack([np.clip(rgb, 0, 1), shape])


def gem(btn):
    """one glyph, RGBA float, Kenney's canvas size"""
    if btn in COL:
        sh, le = masks('xbox_button_' + btn)
        c = np.array(COL[btn], np.float32)
        return gloss(sh, tuple(np.clip(c * 1.1 + 15, 0, 255)), tuple(c * 0.40), tuple(c * 0.25), le, (250, 250, 250))
    sh, le = masks('xbox_button_view' if btn == 'view' else 'xbox_' + btn)
    a = gloss(sh, (58, 60, 64), (8, 8, 10), (200, 200, 205), le, (245, 245, 245))
    ring = np.clip(sh - np.clip((blur(sh, 2.5) - 0.55) / 0.3, 0, 1), 0, 1) * sh   # a light rim, like the
    a[..., :3] = a[..., :3] * (1 - 0.8 * ring[..., None]) + 0.82 * 0.8 * ring[..., None]   # original L / R border
    return a


def crop(a):
    ys = np.where(a[..., 3].max(1) > 0.02)[0]; xs = np.where(a[..., 3].max(0) > 0.02)[0]
    return a[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1]


def to_image(a):
    return Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8), 'RGBA')


def placed(parts, box, tw0, th0):
    """the cropped part(s) side by side, fitted (aspect kept, centred) into box = the original glyph's
    footprint (x, y, w, h) on its tw0 x th0 texture, on a SIZE x SIZE canvas: the new glyph covers the
    same place the old one did, so every prompt keeps its spacing"""
    ims = [to_image(crop(p)) for p in parts]
    gap = 0.06 * max(i.width for i in ims) if len(ims) > 1 else 0
    tw = sum(i.width for i in ims) + gap * (len(ims) - 1); th = max(i.height for i in ims)
    kx, ky = SIZE / tw0, SIZE / th0
    bx, by, bw, bh = box[0] * kx, box[1] * ky, box[2] * kx, box[3] * ky
    s = min(bw / tw, bh / th)
    canvas = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    x = bx + (bw - tw * s) / 2
    for im in ims:
        w, h = max(1, round(im.width * s)), max(1, round(im.height * s))
        canvas.alpha_composite(im.resize((w, h), Image.LANCZOS), (round(x), round(by + (bh - h) / 2)))
        x += (im.width + gap) * s
    return canvas


def build_glyphs(boxes):
    out = {}
    for g in GLYPHS:
        box, tw0, th0 = boxes['a' if g == 'view' else g]   # View matches the A glyph beside it
        out[g] = placed([gem('lt'), gem('rt')] if g == 'ltrt' else [gem(g)], box, tw0, th0)
    return out


# ---------------------------------------------------------------- output
def c_bytes(name, data):
    lines = ['static const unsigned char %s[%d] = {' % (name, len(data))]
    for i in range(0, len(data), 24):
        lines.append('    ' + ','.join('%d' % b for b in data[i:i + 24]) + ',')
    lines.append('};')
    return '\n'.join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--preview')
    ap.add_argument('--game', default=os.path.join(ROOT, 'extracted'))
    a = ap.parse_args()
    fe = os.path.join(a.game, 'Fe')
    if not os.path.isdir(fe):
        fe = os.path.join(a.game, 'fe')
    tex, boxes, blanks = {}, {}, {}
    for f in ('images.cmn', 'asynch.cmn'):
        tex.update(texture_hashes(os.path.join(fe, f), boxes, blanks))
    if set(blanks.values()) != BLANK_TEXTURES | CLEAR_TEXTURES:
        raise SystemExit('blank / clear textures not found: %s' % sorted((BLANK_TEXTURES | CLEAR_TEXTURES) - set(blanks.values())))
    clears = {h: n for h, n in blanks.items() if n in CLEAR_TEXTURES}
    blanks = {h: n for h, n in blanks.items() if n in BLANK_TEXTURES}
    sheets = font_sheets(os.path.join(fe, 'fonts.cmn'))
    missing = set(TEXTURES.values()) - set(tex.values())
    if missing:
        raise SystemExit('textures not found for: %s' % sorted(missing))
    glyphs = build_glyphs(boxes)
    os.makedirs(PNGS, exist_ok=True)
    for g in GLYPHS:
        glyphs[g].save(os.path.join(PNGS, g + '.png'), optimize=True)

    src = ['/* Generated by scripts/make_glyphs.py: do not edit. Modern button glyphs (gem style, from',
           ' * Kenney Input Prompts, CC0) and the game textures / font cells they replace (hitz_glyphs.c). */',
           '#include <stdint.h>', '']
    for i, g in enumerate(GLYPHS):
        buf = io.BytesIO(); glyphs[g].save(buf, 'PNG', optimize=True)
        src.append(c_bytes('hg_png_%s' % g, buf.getvalue()))
    src.append('static const struct { const unsigned char *png; unsigned size; } HG_PNG[%d] = {' % len(GLYPHS))
    src += ['    { hg_png_%s, sizeof hg_png_%s },' % (g, g) for g in GLYPHS]
    src.append('};')
    src.append('/* whole textures (FE/images.cmn, FE/asynch.cmn): content hash -> glyph */')
    src.append('static const struct { uint64_t hash; int glyph; } HG_TEX[%d] = {' % len(tex))
    src += ['    { 0x%016XULL, %d },   /* %s */' % (h, GLYPHS.index(g), g) for h, g in sorted(tex.items(), key=lambda kv: GLYPHS.index(kv[1]))]
    src.append('};')
    src.append('/* textures drawn as plain black: the pre-match controls card (Duke buttons, "PRESS THE WHITE')
    src.append(' * BUTTON"); the renderer fades to black over the loading instead (backend_d3d11.c, loading fade) */')
    src.append('static const uint64_t HG_BLANK[%d] = { %s };' % (len(blanks), ', '.join('0x%016XULL' % h for h in sorted(blanks))))
    src.append('/* textures drawn fully transparent while the new controls screen is on: the old screen\'s OCTOFRAME')
    src.append(' * bracket, kept in place as the renderer\'s "the controls screen is up" marker */')
    src.append('static const uint64_t HG_CLEAR[%d] = { %s };' % (len(clears), ', '.join('0x%016XULL' % h for h in sorted(clears))))
    src.append('/* font sheets (FE/fonts.cmn): content hash, size, and per button character its cell (x, y, w, h:')
    src.append(' * cleared) and the old glyph\'s footprint in it (fx, fy, fw, fh: the new glyph is fitted there) */')
    src.append('typedef struct { int glyph, x, y, w, h, fx, fy, fw, fh; } HgCell;')
    src.append('static const struct { uint64_t hash; int w, h, n; HgCell cell[10]; } HG_SHEET[%d] = {' % len(sheets))
    for h, w, hh, name, cells in sheets:
        body = ', '.join('{ %d, %d, %d, %d, %d, %d, %d, %d, %d }' % ((GLYPHS.index(c[0]),) + tuple(c[1:])) for c in cells)
        src.append('    { 0x%016XULL, %d, %d, %d, { %s } },   /* %s */' % (h, w, hh, len(cells), body, name))
    src.append('};')
    open(OUT, 'w', newline='\n').write('\n'.join(src) + '\n')
    print('wrote %s: %d glyphs, %d textures, %d font sheets' % (OUT, len(GLYPHS), len(tex), len(sheets)))
    if a.preview:
        sheet = Image.new('RGBA', (len(GLYPHS) * (SIZE + 8), SIZE), (34, 36, 42, 255))
        for i, g in enumerate(GLYPHS):
            sheet.alpha_composite(glyphs[g], (i * (SIZE + 8), 0))
        sheet.save(a.preview)


if __name__ == '__main__':
    main()
