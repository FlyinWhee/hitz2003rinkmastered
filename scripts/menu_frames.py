"""The menus' frame tiles redrawn as glass (prototype, the user's design of 2026-12-15).

    python scripts/menu_frames.py <mod>

Each tile of the game's frame kit (Fe/images.cmn main_*, plus_01, mini_folder, t_horizontal_small) keeps its
shape, read from its own pixels; the black band becomes translucent, with a light line where the game has one.
Written into the mod as menu pictures at 4x. The mod's mod.ini then needs menu_frame_layer=1, menu_band=,
menu_panel= (docs/MOD_FORMATS.md "Menu frames")."""
import sys, os, io, re
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, 'modstudio'), HERE, os.path.join(HERE, 'mods')]
import numpy as np, cv2
from PIL import Image
import menuart as m
K, SS, PAD = 4, 8, 6                         # output scale, working scale, replicated border (texels)
BAND = (100, 146, 176, 0.50)                 # the band between the lines
LINE = (168, 214, 238, 1.0)                  # the lines
LW, GLOW, GLOW_A = 1.05, 2.2, 0.30           # line width, glow reach (texels), glow strength
KIT = re.compile(r'^(main_(?!away|home).*|plus_01|mini_folder|t_horizontal_small)$')

def tile(im):
    src = np.asarray(im).astype(np.float32)
    a0 = src[..., 3] / 255
    lit = (src[..., :3].max(-1) > 50) & (a0 > 0.5)                   # the game's line pixels
    a = np.pad(a0, PAD, mode='edge')
    H, W = a0.shape
    def runs(v):                                                    # a line running along a tile edge: the band ends there
        out, i = np.zeros(len(v), bool), 0
        while i < len(v):
            j = i
            while j < len(v) and v[j]: j += 1
            if j - i >= 4: out[i:j] = True
            i = max(j, i + 1)
        return out
    top, bot, lef, rig = runs(lit[0]), runs(lit[-1]), runs(lit[:, 0]), runs(lit[:, -1])
    a[:PAD, PAD:PAD + W][:, top] = 0; a[PAD + H:, PAD:PAD + W][:, bot] = 0
    a[PAD:PAD + H, :PAD][lef] = 0; a[PAD:PAD + H, PAD + W:][rig] = 0
    if top[0] or lef[0]: a[:PAD, :PAD] = 0
    if top[-1] or rig[0]: a[:PAD, PAD + W:] = 0
    if bot[0] or lef[-1]: a[PAD + H:, :PAD] = 0
    if bot[-1] or rig[-1]: a[PAD + H:, PAD + W:] = 0
    big = cv2.resize(a, None, fx=SS, fy=SS, interpolation=cv2.INTER_CUBIC)
    big = cv2.GaussianBlur(big, (0, 0), SS * 0.45)
    mask = (big > 0.5).astype(np.uint8)
    d = cv2.distanceTransform(mask, cv2.DIST_L2, 5) / SS            # texels from the open, inside the band
    cov = np.clip((big - 0.5) * 6 + 0.5, 0, 1)                      # soft edge
    line = np.clip((LW - d) * SS / 2 + 0.5, 0, 1) * mask
    lm = cv2.resize(np.pad(((src[..., :3].max(-1) > 50) & (a0 > 0.25)).astype(np.float32), PAD, mode='edge'), None, fx=SS, fy=SS, interpolation=cv2.INTER_NEAREST)
    lm = cv2.GaussianBlur(cv2.dilate(lm, np.ones((3 * SS, 3 * SS), np.uint8)), (0, 0), SS * 0.4)   # a line only where the game has one
    line = line * lm
    glow = lm * np.exp(-np.maximum(d - LW, 0) / (GLOW / 2.5)) * GLOW_A * mask
    t = np.clip(line + glow * (1 - line), 0, 1)[..., None]
    rgb = np.array(BAND[:3], np.float32) * (1 - t) + np.array(LINE[:3], np.float32) * t
    al = (BAND[3] * (1 - t[..., 0]) + LINE[3] * t[..., 0]) * cov
    pre = np.dstack([rgb * al[..., None], al * 255])
    p = PAD * SS
    pre = pre[p:-p, p:-p]
    h, w = pre.shape[0] * K // SS, pre.shape[1] * K // SS
    pre = cv2.resize(pre, (w, h), interpolation=cv2.INTER_AREA)
    al = pre[..., 3:4]
    rgb = np.where(al > 0.5, pre[..., :3] / np.maximum(al, 1e-3) * 255, np.array(LINE[:3], np.float32))
    return Image.fromarray(np.dstack([np.clip(rgb, 0, 255), np.clip(al, 0, 255)]).astype(np.uint8), 'RGBA')

def main():
    mod = sys.argv[1]
    for r in list(m.index()['images'].values()):
        if KIT.match(r['name']) and not r['locked']:
            b = io.BytesIO()
            tile(m.original(r['id'])).save(b, 'PNG')
            print(r['id'], m.set_image(mod, r['id'], b.getvalue()).get('size'))


if __name__ == '__main__':
    main()
