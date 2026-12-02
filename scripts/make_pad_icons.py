"""Generate the choose-teams controller icons for all eight pads, in the original's design without the
Xbox (Duke) controller: a dark glossy modern pad (Kenney's Xbox One outline, CC0, in
scripts/assets/kenney_input_prompts) with a glowing outline in the pad's colour and its sticks and
buttons as faint recesses. The game ships controller_1..4.tga (blue, red, green, yellow outlines on a
Duke pad) and 8x8 placeholders for 5..8.

Pads 1-4 take their outline colour from the originals (the pixels that carry each icon's own colour);
5-8 are orange, purple, cyan, magenta (the player colours at 0x2F65A0, the choose-players frames' SET
ORANGE .. SET MAGENTA). Each icon fills the original's footprint, so the screen's layout is unchanged.

    python scripts/make_pad_icons.py [--preview out.png] [--from images.cmn]

writes native/src/hitz_pad_icons_data.h (128x128 RGBA, row major), which hitz_fe_patch.c puts in
FE/images.cmn and FE/asynch.cmn in place of all eight.
"""
import argparse
import os
import re
import struct

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'native', 'src', 'hitz_pad_icons_data.h')
SRC = os.path.join(ROOT, 'extracted', 'fe', 'images.cmn')
# the pad colours, at the originals' outline brightness (blue peaks near 200 there)
COLOURS = {5: (235, 120, 0), 6: (150, 40, 235), 7: (0, 215, 215), 8: (230, 0, 200)}


def c565(v):
    return np.array([((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31])


def dxt3(data, w, h):
    out = np.zeros((h, w, 4), np.uint8)
    p = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            blk = data[p:p + 16]; p += 16
            av = int.from_bytes(blk[:8], 'little')
            c0, c1, bits = struct.unpack_from('<HHI', blk, 8)
            k0, k1 = c565(c0), c565(c1)
            pal = [k0, k1, (2 * k0 + k1) // 3, (k0 + 2 * k1) // 3]
            for i in range(16):
                out[by + i // 4, bx + i % 4, :3] = pal[(bits >> (2 * i)) & 3]
                out[by + i // 4, bx + i % 4, 3] = ((av >> (4 * i)) & 15) * 17
    return out


def load(path, name):
    d = open(path, 'rb').read()
    for m in re.finditer(b'gmIX', d):
        q = m.start(); nl = struct.unpack_from('<I', d, q + 8)[0]
        if nl > 80 or d[q + 12:q + 12 + nl].split(b'\0')[0].decode('latin1') != name: continue
        o = q + 12 + nl
        _, w, h = struct.unpack_from('<III', d, o)
        assert d[o + 12:o + 16] == b'3TXD'
        return dxt3(d[o + 20:], w, h)
    raise KeyError(name)


def make(src):
    import sys as _sys
    _sys.path.insert(0, os.path.join(ROOT, 'scripts'))
    import make_glyphs as mg
    from PIL import ImageDraw
    ic = [load(src, 'controller_%d.tga' % i).astype(float) for i in (1, 2, 3, 4)]
    r, g, b = (ic[0][..., k] for k in range(3))
    blue = b - np.maximum(r, g)                                       # icon 1: blue outline
    red = ic[1][..., 0] - np.maximum(ic[1][..., 1], ic[1][..., 2])    # icon 2: red
    green = ic[2][..., 1] - np.maximum(ic[2][..., 0], ic[2][..., 2])  # icon 3: green
    yel = np.minimum(ic[3][..., 0], ic[3][..., 1]) - ic[3][..., 2]    # icon 4: yellow
    # the outline (agreed by all four icons), and each original's own outline colour at its brightest
    s = np.minimum.reduce([blue, red, green, yel]) > 60
    cols = {}
    for n in (1, 2, 3, 4):
        px = ic[n - 1][..., :3][s]
        bright = px[px.max(1) >= np.percentile(px.max(1), 70)]
        c = bright.mean(0)
        cols[n] = tuple(np.clip(c * 255.0 / max(c.max(), 1), 0, 255))   # full brightness, the hue kept
    cols.update(COLOURS)
    # the original's footprint (alpha > 40), which the new icon fills
    a0 = ic[0][..., 3]
    ys = np.where(a0.max(1) > 40)[0]; xs = np.where(a0.max(0) > 40)[0]
    fx0, fy0, fw, fh = xs[0], ys[0], xs[-1] - xs[0] + 1, ys[-1] - ys[0] + 1
    # the pad: Kenney's outline filled in, its sticks / buttons / d-pad as recesses
    N = 512
    kp = os.path.join(ROOT, 'scripts', 'assets', 'kenney_input_prompts', 'controller_xboxone.png')
    a = np.asarray(Image.open(kp).convert('RGBA').resize((N, N), Image.BICUBIC), np.float32)[..., 3] / 255
    big = Image.new('L', (N + 2, N + 2), 0)
    big.paste(Image.fromarray(((a > 0.5) * 255).astype(np.uint8)), (1, 1))
    ImageDraw.floodfill(big, (0, 0), 128)
    outside = np.asarray(big, np.uint8)[1:-1, 1:-1] == 128
    shape = np.where(outside, a, np.maximum(mg.blur((~outside).astype(np.float32), 1.2), a))
    holes = np.clip(shape - a, 0, 1) * (~outside)
    pad = mg.gloss(shape, (70, 74, 82), (14, 15, 17), (0, 0, 0), np.zeros_like(shape), (255, 255, 255))
    pad[..., :3] = pad[..., :3] * (1 - 0.7 * holes[..., None]) + np.array((30, 31, 35)) / 255 * 0.7 * holes[..., None]
    width = 14
    ring = np.clip(np.clip(mg.blur(shape, width / 2) * 3, 0, 1) - shape, 0, 1)
    glow = np.clip(mg.blur(shape, width * 1.8) * 2, 0, 1) * 0.45 * (1 - shape)
    edge = np.maximum(ring, glow)
    out = {}
    for n, col in cols.items():
        o = np.dstack([np.zeros(shape.shape + (3,)) + np.array(col) / 255, edge])
        al = pad[..., 3:4] + o[..., 3:4] * (1 - pad[..., 3:4])
        rgb = (pad[..., :3] * pad[..., 3:4] + o[..., :3] * o[..., 3:4] * (1 - pad[..., 3:4])) / np.maximum(al, 1e-6)
        im = Image.fromarray((np.clip(np.dstack([rgb, al]), 0, 1) * 255).astype(np.uint8), 'RGBA')
        # the pad and its outline fill the original's footprint; the soft glow may spill past it
        solid = np.asarray(im)[..., 3] > 150
        sy = np.where(solid.any(1))[0]; sx = np.where(solid.any(0))[0]
        bw, bh = sx[-1] - sx[0] + 1, sy[-1] - sy[0] + 1
        k = min(fw / bw, fh / bh)
        im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
        cx, cy = (sx[0] + bw / 2) * k, (sy[0] + bh / 2) * k        # the solid part's centre, scaled
        canvas = Image.new('RGBA', (128, 128), (0, 0, 0, 0))
        canvas.alpha_composite(im, (int(round(fx0 + fw / 2 - cx)), int(round(fy0 + fh / 2 - cy))))
        out[n] = np.asarray(canvas, np.uint8)
    return out, [x.astype(np.uint8) for x in ic]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--preview')
    ap.add_argument('--from', dest='src', default=SRC)
    a = ap.parse_args()
    icons, orig = make(a.src)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('/* Generated by scripts/make_pad_icons.py: the controller icons for pads 1-8 (a modern pad\n'
                 ' * with an outline in the pad colour; 128x128 RGBA). Do not edit. */\n')
        fh.write('#define HITZ_PAD_ICON_COUNT %d\n' % len(icons))
        fh.write('static const char *const k_pad_icon_names[HITZ_PAD_ICON_COUNT] = { %s };\n'
                 % ', '.join('"controller_%d.tga"' % n for n in icons))
        fh.write('static const unsigned char k_pad_icon_rgba[HITZ_PAD_ICON_COUNT][128 * 128 * 4] = {\n')
        for n, im in icons.items():
            px = im.reshape(-1)
            fh.write('  { /* controller_%d.tga */\n' % n)
            for i in range(0, len(px), 32):
                fh.write('    ' + ','.join(str(int(x)) for x in px[i:i + 32]) + ',\n')
            fh.write('  },\n')
        fh.write('};\n')
    print('wrote', OUT)
    if a.preview:   # originals 1-4 on top, the new 1-8 below, on the menus' dark blue
        sheet = Image.new('RGBA', (128 * 4, 128 * 3), (10, 20, 60, 255))
        for k, im in enumerate(orig + [icons[n] for n in sorted(icons)]):
            sheet.alpha_composite(Image.fromarray(im, 'RGBA'), (128 * (k % 4), 128 * (k // 4)))
        sheet.save(a.preview)


if __name__ == '__main__':
    main()
