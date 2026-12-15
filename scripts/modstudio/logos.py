"""Team logos for a mod: the NHL's current logos (official SVGs), drawn in the game's own style.

The game shows a team's logo in several looks; each is redrawn from the source logo at the
original texture's size, so new logos sit next to the untouched art without standing out:

  face   <city>.tga      128x128  the spinning 3D logo's face: embossed colours, chrome rim
  icon   <abbr>.tga       64x64   menu tile: the logo zoomed into a rounded chrome-framed tile
  rec    <abbr>_rec_logo 128x64   records screens: the logo zoomed, cut off at the bottom
  cal    <abbr>_cal       64x32   the schedule: the same, smaller
  spot   logo_spot       128x128  painted on the ice (arena pack Stadium/<abbr>.xtp): flat, white edge

The source: assets.nhle.com/logos/nhl/svg/<NHL abbr>_light.svg, or the user's own PNG/SVG.
Marks around the logo (the (R) and TM) are dropped: they are separate small shapes.

The result goes in the mod as texture replacements (mods/<mod>/textures/<KEY>_<name>.png), keyed
like the GameCube pack import (gc_textures.xbox_keys), so the renderer swaps them in.
"""
import io
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))

SVG_URL = 'https://assets.nhle.com/logos/nhl/svg/%s_light.svg'
SS = 4                      # supersampling for the styling passes

# per game slot (nhl.SLOTS order): the texture names that slot's logo goes by
#            icon / rec / cal prefix, 3D face, arena pack
SLOT_ART = [('ana', 'anaheim'), ('atl', 'atlanta'), ('bos', 'boston'), ('buf', 'buffalo'), ('cgy', 'calgary'),
            ('car', 'carolina'), ('chi', 'chicago'), ('col', 'colorodo'), ('clm', 'columbus'), ('dal', 'dallas'),
            ('det', 'detroit'), ('edm', 'edmonton'), ('fla', 'florida'), ('la', 'la'), ('min', 'minnesota'),
            ('mtl', 'montreal'), ('nsh', 'nashville'), ('nj', 'new jersey'), ('nyi', 'nyislanders'),
            ('nyr', 'nyrangers'), ('ott', 'ottawa'), ('phi', 'philadelphia'), ('phx', 'phoenix'),
            ('pit', 'pittsburgh'), ('sj', 'san jose'), ('stl', 'st_louis'), ('tb', 'tampa_bay'),
            ('tor', 'toronto'), ('van', 'vancouver'), ('wsh', 'washington')]
SLOT_ART = dict(enumerate(SLOT_ART))
# the extra NHL slots (nhl.EXTRA_SLOTS): Monte Carlo's art is "jmc" but its 3D logo the Las Vegas one
# (jlv) and its arena j_lv; Hong Kong's "jhk", 3D logo jsea, arena j_seat
SLOT_ART[50] = ('jmc', 'jlv')
SLOT_ART[54] = ('jhk', 'jsea')
SLOT_PACK = {50: 'j_lv', 54: 'j_seat'}           # arena texture pack when it is not Stadium/<icon>.xtp


def pack_of(slot):
    return 'Stadium/%s.xtp' % SLOT_PACK.get(slot, SLOT_ART[slot][0])


# The extra slots' own packs (j_lv, j_seat) are junior rinks, kept for the franchise tour. Outside
# franchise the game gives the stadium an NHL arena with Stadium/<pack>.xtp from the mod (hitz_teams.c,
# mod.ini pack<slot>=): a copy of an NHL team's pack whose own textures (centre ice, ice logo: the only
# ones no two NHL packs share) are this team's. Their first level's last block is changed so the
# renderer's keys differ from the donor's, and the logos are written for those keys.
NHL_ARENA = {50: 'ana', 54: 'van'}              # slot: the NHL team's pack it is made from
ARENA_OWN = ('logo_spot.tga', 'ice_center1.tga', 'ice_center2.tga', 'ice_center3.tga', 'ice_center4.tga')


def arena_pack_name(slot):
    return nhl_abbr(slot).lower()


def arena_pack(slot):
    """(bytes of an extra slot's NHL arena pack, {texture name: record} of its own textures)"""
    import gc_textures
    import img_chunks
    buf = bytearray(open(os.path.join(XBOX, 'Stadium', NHL_ARENA[slot] + '.xtp'), 'rb').read())
    for c in list(img_chunks.chunks(bytes(buf))):
        if c['name'].lower() in ARENA_OWN:
            buf[c['hdr_end'] + 4 + gc_textures.level0_size(c['fmt'], c['w'], c['h']) - 1] ^= (0x40 | slot) & 0xFF
    data, recs = bytes(buf), {}
    for c in img_chunks.chunks(data):
        nm = c['name'].lower()
        if nm in ARENA_OWN:
            b, c2 = gc_textures._rebase(data, c)
            recs[nm] = dict(w=c['w'], h=c['h'], keys=gc_textures.xbox_keys(b, c2), fmt=c['fmt'], data=b, c=c2,
                            file='Stadium/%s.xtp' % arena_pack_name(slot), name=nm)
    return data, recs


# ------------------------------------------------------------------ source logo
def render_svg(svg, width):
    try:
        import resvg_py
    except ImportError:
        raise ValueError('SVG logos need resvg-py: .venv\\Scripts\\python -m pip install resvg-py')
    png = resvg_py.svg_to_bytes(svg_string=svg if isinstance(svg, str) else svg.decode('utf-8'), width=int(width))
    return Image.open(io.BytesIO(bytes(png))).convert('RGBA')


def _components(mask):
    """4-connected components of a bool mask: (labels, sizes); small pure-numpy union-find over runs"""
    h, w = mask.shape
    lab = np.zeros((h, w), np.int32)
    parent = [0]

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for y in range(h):
        row = mask[y]
        if not row.any():
            continue
        d = np.diff(np.concatenate(([0], row.astype(np.int8), [0])))
        for s, e in zip(np.nonzero(d == 1)[0], np.nonzero(d == -1)[0]):
            above = lab[y - 1, s:e] if y else np.zeros(0, np.int32)
            ids = set(int(v) for v in np.unique(above) if v)
            if ids:
                roots = sorted(set(find(i) for i in ids))
                r = roots[0]
                for o in roots[1:]:
                    parent[o] = r
            else:
                r = len(parent)
                parent.append(r)
            lab[y, s:e] = r
    roots = np.array([find(i) for i in range(len(parent))], np.int32)
    lab = roots[lab]
    sizes = np.bincount(lab.ravel(), minlength=len(parent))
    sizes[0] = 0
    return lab, sizes


def strip_marks(img):
    """drop the small shapes standing apart from the logo (the (R) / TM marks); crop to what's left"""
    a = np.array(img)
    m = a[..., 3] > 24
    small = img.resize((img.width // 4, img.height // 4), Image.BOX)
    sm = np.array(small)[..., 3] > 6
    lab, sizes = _components(sm)
    if sizes.max() == 0:
        return img
    keep_ids = list(np.nonzero(sizes >= 0.02 * sizes.max())[0])
    # a small shape with two or more other modest ones near it (a word in small letters, a row of stars)
    # is part of the logo; the marks stand alone (measured on all 32 teams: one shape each, the (R) / TM)
    modest = [i for i in np.nonzero((sizes > 0) & (sizes < 0.1 * sizes.max()))[0]]
    if modest:
        cen = np.array([[c.mean() for c in np.nonzero(lab == i)] for i in modest])
        near = np.hypot(*(cen[:, None] - cen[None]).transpose(2, 0, 1)) < 0.08 * max(sm.shape)
        keep_ids += [i for k, i in enumerate(modest) if sizes[i] < 0.02 * sizes.max() and near[k].sum() - 1 >= 2]
    keep = np.isin(lab, keep_ids)
    keep = np.array(Image.fromarray(keep.astype(np.uint8) * 255).resize(img.size, Image.NEAREST)
                    .filter(ImageFilter.MaxFilter(9))) > 0
    a[..., 3] = np.where(keep, a[..., 3], 0)
    m &= keep
    ys, xs = np.nonzero(m)
    out = Image.fromarray(a)
    return out.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))


SOURCE_V = 1            # bump when render_svg / strip_marks change what they make (the disk cache's key)


def source_logo(svg=None, png=None, width=1600):
    """the logo, marks stripped, cropped tight, as a big RGBA image. An SVG's is kept on disk (keyed by the
    SVG itself): rendering and stripping one takes ~0.4 s, and the Studio asks for every team's often"""
    if svg is None:
        return strip_marks(key_background(Image.open(png).convert('RGBA')))
    import hashlib
    import nhl
    key = hashlib.sha1(('%d|%d|' % (SOURCE_V, int(width))).encode() + (svg if isinstance(svg, bytes) else svg.encode('utf-8'))).hexdigest()
    f = os.path.join(nhl.CACHE, 'logos', key + '.png')
    if os.path.exists(f):
        try:
            return Image.open(f).convert('RGBA')
        except OSError:
            pass                    # a broken file: made again
    img = strip_marks(render_svg(svg, width))
    try:
        os.makedirs(os.path.dirname(f), exist_ok=True)
        tmp = f + '.%d.%d.tmp' % (os.getpid(), __import__('threading').get_ident())
        img.save(tmp, 'PNG', compress_level=1)
        os.replace(tmp, f)
    except OSError:
        pass
    return img


def key_background(img, tol=40):
    """a picture with no transparency (a logo saved on white): the plain colour around it, connected to
    its edges, made transparent; its edge pixels fade by how close they are to that colour"""
    a = np.array(img)
    if a[..., 3].min() < 250:
        return img
    rgb = a[..., :3].astype(np.int16)
    edge = np.concatenate([rgb[0], rgb[-1], rgb[:, 0], rgb[:, -1]])
    bg = np.median(edge, 0)
    if np.mean(np.abs(edge - bg).max(-1) < tol) < 0.9:       # no plain colour round it: leave it
        return img
    dist = np.abs(rgb - bg).max(-1)
    near = Image.fromarray(np.where(dist < tol, 255, 0).astype(np.uint8)).copy()   # own pixels: floodfill writes them
    h, w = dist.shape
    from PIL import ImageDraw
    for x, y in [(0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1)] + [(x, 0) for x in range(0, w, 16)] + \
            [(x, h - 1) for x in range(0, w, 16)] + [(0, y) for y in range(0, h, 16)] + [(w - 1, y) for y in range(0, h, 16)]:
        if near.getpixel((x, y)) == 255:
            ImageDraw.floodfill(near, (x, y), 128)
    out = np.array(near) == 128
    ring = np.array(Image.fromarray(out.astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(3))) > 0
    alpha = np.where(out, 0, 255).astype(np.float32)
    soft = ring & ~out                                          # anti-aliased edge: fade toward the colour
    alpha[soft] = np.clip((dist[soft] - tol * 0.25) / (tol * 1.5) * 255, 0, 255)
    a[..., 3] = alpha.astype(np.uint8)
    return Image.fromarray(a)


# ------------------------------------------------------------------ styling helpers
def _f(img):
    return np.asarray(img, np.float32) / 255.0


def _blur(x, r):
    """~gaussian blur (sigma r) of a float 2-D array: three box passes per axis, edges clamped"""
    x = np.asarray(x, np.float32)
    k = max(1, int(round(np.sqrt(12 * r * r / 3 + 1))))     # box width giving sigma r over 3 passes
    k += (k + 1) % 2
    p = k // 2
    for axis in (0, 1):
        for _ in range(3):
            pad = [(0, 0), (0, 0)]
            pad[axis] = (p + 1, p)
            c = np.cumsum(np.pad(x, pad, mode='edge'), axis=axis, dtype=np.float64)
            hi = np.take(c, np.arange(k, c.shape[axis]), axis=axis)
            lo = np.take(c, np.arange(0, c.shape[axis] - k), axis=axis)
            x = ((hi - lo) / k).astype(np.float32)
    return x


def _dilate(m, r):
    return _blur(m.astype(np.float32), r * 0.6) > 0.12


def _shade(height, strength, light=(-0.55, -0.75, 1.0)):
    """lambert relative to a flat surface (1.0 on the flat) and a specular term, from a height map"""
    gy, gx = np.gradient(height)
    nx, ny, nz = -gx * strength, -gy * strength, np.ones_like(height)
    n = np.sqrt(nx * nx + ny * ny + nz * nz)
    L = np.array(light, np.float32)
    L = L / np.linalg.norm(L)
    d = (nx * L[0] + ny * L[1] + nz * L[2]) / n
    diff = d / L[2]
    spec = np.clip((d - L[2]) / (1 - L[2]), 0, 1) ** 3
    return diff, spec


def _colour_edges(rgb, alpha):
    """where neighbouring pixels change colour (region outlines), 0..1"""
    lum = rgb * alpha[..., None]
    gy, gx = np.gradient(lum, axis=(0, 1))
    e = np.sqrt((gx ** 2 + gy ** 2).sum(-1))
    return np.clip(e * 3.0, 0, 1)


def emboss(rgb, alpha, scale, depth=1.0, bevel=(1.5, 4.0, 9.0), dome=14.0):
    """the game's lit, bevelled look inside a logo: every colour region rounded off from its edges
    in (several widths, so wide regions shade across), the whole logo domed a little, lit from the
    top left with a glossy highlight"""
    edges = np.maximum(_colour_edges(rgb, alpha), 1 - alpha)
    h = sum((1 - _blur(edges, b * scale)) * b for b in bevel) / sum(bevel)
    h = h * alpha + 0.8 * _blur(alpha, dome * scale)
    diff, spec = _shade(h, 9.0 * depth * scale)
    out = rgb * np.clip(0.20 + 0.80 * diff, 0.15, 1.6)[..., None] + 0.9 * spec[..., None]
    return np.clip(out, 0, 1)


def chrome(mask, scale, top=0.92, bottom=0.45):
    """a bevelled silver band filling mask"""
    h, w = mask.shape
    grad = np.linspace(top, bottom, h, dtype=np.float32)[:, None] * np.ones((1, w), np.float32)
    height = _blur(mask.astype(np.float32), 1.6 * scale)
    diff, spec = _shade(height, 3.0 * scale)
    v = np.clip(grad * (0.45 + 0.55 * diff) + 0.7 * spec, 0, 1)
    return np.stack([v * 0.97, v * 0.98, v], -1)


def _fit(logo, w, h):
    s = min(w / logo.width, h / logo.height)
    return logo.resize((max(1, round(logo.width * s)), max(1, round(logo.height * s))), Image.LANCZOS)


def _compose(rgb, alpha):
    return Image.fromarray((np.dstack([np.clip(rgb, 0, 1), np.clip(alpha, 0, 1)]) * 255 + 0.5).astype(np.uint8), 'RGBA')


def _down(img, size):
    return img.resize(size, Image.LANCZOS)


# ------------------------------------------------------------------ the looks
def style_face(logo, size=128, rim=3.2, margin=2):
    """the 3D logo's face: embossed logo, chrome rim around it, a dark hairline outside"""
    S = size * SS
    r = rim * SS
    inner = _fit(logo, S - 2 * (r + margin * SS) - 2 * SS, S - 2 * (r + margin * SS) - 2 * SS)
    canvas = Image.new('RGBA', (S, S))
    canvas.alpha_composite(inner, ((S - inner.width) // 2, (S - inner.height) // 2))
    c = _f(canvas)
    rgb, a = c[..., :3], c[..., 3]
    body = emboss(rgb, a, SS)
    ring = _dilate(a > 0.5, r)
    outer = _dilate(ring, 0.9 * SS)
    metal = chrome(ring, SS)
    dark = np.array([0.10, 0.10, 0.13], np.float32)
    out = np.where(outer[..., None], dark, 0)
    out = np.where(ring[..., None], metal, out)
    out = out * (1 - a[..., None]) + body * a[..., None]
    alpha = np.maximum(outer.astype(np.float32), a)
    return _down(_compose(out, alpha), (size, size))


def style_spot(logo, size=128, edge=2.5, box=(102, 70)):
    """painted on the ice: flat colours, a white edge, 1-bit alpha"""
    S = size * SS
    inner = _fit(logo, box[0] * SS - 2 * edge * SS, box[1] * SS - 2 * edge * SS)
    canvas = Image.new('RGBA', (S, S))
    canvas.alpha_composite(inner, ((S - inner.width) // 2, (S - inner.height) // 2))
    c = _f(canvas)
    rgb, a = c[..., :3], c[..., 3]
    ring = _dilate(a > 0.5, edge * SS)
    out = np.where(ring[..., None], np.float32(0.96), 0) * (1 - a[..., None]) + rgb * a[..., None]
    img = _down(_compose(out, np.maximum(ring, a)), (size, size))
    arr = np.array(img)
    arr[..., 3] = np.where(arr[..., 3] > 127, 255, 0)
    return Image.fromarray(arr)


# The game draws these two stretched, and its own art is made the other way round to come out right
# (measured on all 32 teams' originals against their 3D logo faces): records art is squeezed to half its
# width, schedule art is 1.25 times too wide.
REC_SQUEEZE = 0.5
CAL_SQUEEZE = 1.25

# Records art shows about a quarter of the logo's height, and the game's own is framed team by team: the
# share of the logo's height that is the strip's middle, per NHL logo (0 = top edge).
REC_FOCUS = dict(ANA=.38, WPG=.42, BOS=.28, BUF=.33, CGY=.30, CAR=.45, CHI=.38, COL=.40, CBJ=.37, DAL=.46, DET=.38,
                 EDM=.50, FLA=.47, LAK=.40, MIN=.30, MTL=.50, NSH=.35, NJD=.42, NYI=.35, NYR=.13, OTT=.50, PHI=.50,
                 UTA=.42, PIT=.13, SJS=.63, STL=.13, TBL=.42, TOR=.48, VAN=.42, WSH=.55, VGK=.38, SEA=.33)
REC_FOCUS_OWN = 0.4             # a logo of the user's own


def _stretched(logo, size, rim, width, squeeze):
    """the styled logo `width` wide, drawn for a texture the game stretches"""
    face = style_face(logo, size=size, rim=rim, margin=0)
    ys, xs = np.nonzero(np.array(face)[..., 3] > 8)
    face = face.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    return face.resize((width, max(1, round(face.height * width / face.width / squeeze))), Image.LANCZOS)


def style_rec(logo, focus=REC_FOCUS_OWN, w=128, h=64):
    """records art: a strip of the logo, its whole width, around `focus`; never past its top or bottom"""
    face = _stretched(logo, w * 2, 4.4, round(w * 0.94), REC_SQUEEZE)
    y = round(h / 2 - focus * face.height)
    y = min(2, max(h - 2 - face.height, y)) if face.height > h - 4 else (h - face.height) // 2
    out = Image.new('RGBA', (w, h))
    out.paste(face, ((w - face.width) // 2, y))
    return out


def style_cal(logo, w=64, h=32):
    """schedule art: the logo at the left from its top, cut off at the bottom (a low one stands on it)"""
    face = _stretched(logo, w * 2, 4.4, round(w * 0.88), CAL_SQUEEZE)
    out = Image.new('RGBA', (w, h))
    out.paste(face, (0, max(1, h - face.height)))
    return out


def style_icon(logo, template_alpha, size=64):
    """the menu tile: logo zoomed in on a light ground, chrome frame, gloss on the top half;
    template_alpha: the original tile's alpha (the same rounded tile for every team)"""
    S = size * SS
    ta = np.asarray(Image.fromarray(template_alpha).resize((S, S), Image.BILINEAR), np.float32) / 255.0
    tile = ta > 0.5
    ys, xs = np.nonzero(tile)
    x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
    tw, th = x1 - x0 + 1, y1 - y0 + 1
    # zoom: the logo's height ~ the tile's, centred, cut by the tile
    s = max(th * 1.15 / logo.height, tw * 1.05 / logo.width)
    lg = logo.resize((round(logo.width * s), round(logo.height * s)), Image.LANCZOS)
    canvas = Image.new('RGBA', (S, S))
    canvas.alpha_composite(lg, ((S - lg.width) // 2 + 0, y0 + (th - lg.height) // 2))
    c = _f(canvas)
    rgb, a = c[..., :3], c[..., 3]
    body = emboss(rgb, a, SS, depth=0.8)
    yy = np.linspace(0, 1, S, dtype=np.float32)[:, None]
    ground = np.clip(0.97 - 0.25 * (yy - y0 / S), 0.6, 1)[..., None] * np.ones((1, S, 3), np.float32)
    out = ground * (1 - a[..., None]) + body * a[..., None]
    # frame: a band along the tile's edge
    inner = ~_dilate(~tile, 2.2 * SS) & tile
    frame = tile & ~inner
    metal = chrome(frame | ~tile, SS, top=0.95, bottom=0.40)
    out = np.where(frame[..., None], metal, out)
    hair = tile & _dilate(~tile, 0.8 * SS)
    out = np.where(hair[..., None], out * 0.35, out)
    gloss = (yy < (y0 + th * 0.45) / S) & inner
    out = np.where(gloss[..., None], out + (1 - out) * 0.22, out)
    return _down(_compose(out, ta), (size, size))


def style_ice(logo, quarters, strength=0.72, box=0.86, reach=96):
    """centre ice: the original's four 128x128 quarters (ice_center1..4: top left, top right, bottom
    left, bottom right) with the old logo cleared, the dashed red line redrawn through the circle
    and the new logo painted in, washed into the ice like the originals"""
    full = Image.new('RGBA', (256, 256))
    for q, xy in zip(quarters, ((0, 0), (128, 0), (0, 128), (128, 128))):
        full.alpha_composite(q.convert('RGBA'), xy)
    a = np.asarray(full, np.float32) / 255.0
    rgb = a[..., :3].copy()
    yy, xx = np.mgrid[0:256, 0:256]
    r = np.hypot(xx - 127.5, yy - 127.5)
    ice = np.median(rgb[2:8, 2:8].reshape(-1, 3), axis=0)
    inside = r < 112.0                          # the ring is at ~118 px; keep it and what's outside
    rgb[inside] = ice
    # the centre line, redrawn: its solid red profile from the top rows (above the ring), white dashes
    # every 22 px (rows 11..20 of each period, as the originals), mirrored about the middle. A dash's
    # width is the original's own: its first dash (rows 12..19, the line's own pixels above the ring) is
    # measured column by column against the solid profile (7 px of white inside the 10 px of red, a
    # little off centre), not the whole red core
    band = slice(112, 145)
    prof = rgb[0:4, band].mean(0)
    white = 247 / 255.0
    first = a[13:19, band, :3].mean(0)          # the middle of the first dash (the ring is above it)
    room = white - prof[:, 2]                   # blue: red and white differ most there
    colw = np.where(room > 0.15, np.clip((first[:, 2] - prof[:, 2]) / np.maximum(room, 1e-3), 0, 1), 0.0)
    dash = prof * (1 - colw[:, None]) + white * colw[:, None]
    w = np.zeros(22, np.float32)
    w[11], w[12:19], w[19], w[20] = 0.6, 1.0, 0.95, 0.4
    rows = np.where(np.arange(256) < 128, np.arange(256) % 22, (255 - np.arange(256)) % 22)
    line = prof[None] * (1 - w[rows, None, None]) + dash[None] * w[rows, None, None]
    rgb[:, band] = np.where(inside[:, band, None], line, rgb[:, band])
    # the logo: no part of it further than `reach` px from the centre (the ring's inside is ~112)
    S = 256 * SS
    lg = _fit(logo, S * box, S * box)
    al = np.asarray(lg, np.float32)[..., 3]
    ys, xs = np.nonzero(al > 64)
    if len(xs):
        far = np.hypot(xs + 0.5 - lg.width / 2.0, ys + 0.5 - lg.height / 2.0).max()
        k = min(1.0, reach * SS / far)
        lg = _fit(logo, S * box * k, S * box * k)
    canvas = Image.new('RGBA', (S, S))
    canvas.alpha_composite(lg, ((S - lg.width) // 2, (S - lg.height) // 2))
    canvas = _down(canvas, (256, 256))
    c = np.asarray(canvas, np.float32) / 255.0
    k = c[..., 3:]                              # the logo covers the line; its colours are washed
    rgb = rgb * (1 - k) + (c[..., :3] * strength + ice * (1 - strength)) * k
    out = _compose(rgb, np.ones((256, 256), np.float32))
    return [out.crop((x, y, x + 128, y + 128)) for x, y in ((0, 0), (128, 0), (0, 128), (128, 128))]


# division-champion pennants: b_<icon><div>.tga, 128x128, one per 2002 division
DIVISIONS = (('at', 'ATLANTIC'), ('ce', 'CENTRAL'), ('ne', 'NORTHEAST'), ('nw', 'NORTHWEST'),
             ('pa', 'PACIFIC'), ('se', 'SOUTHEAST'))
FONT = os.path.join(os.environ.get('WINDIR', 'C:\\Windows'), 'Fonts', 'bahnschrift.ttf')
# teams whose pennant is redrawn by default: a new team in the slot, or a logo / colours changed enough
# since 2002 that the game's own pennant (its wordmark, cloth colours) no longer fits; the others keep
# their hand-made originals. The Studio can switch any team either way (studio/logos/pennants.json).
PENNANT_NEW = {'ANA', 'WPG', 'UTA', 'VGK', 'SEA', 'BUF', 'CBJ', 'DAL', 'FLA', 'LAK', 'NSH', 'PIT', 'TBL', 'WSH'}


# the pennant's folds, as the user sketched them over the game's own (2026-12-02): soft grey U creases
# where the cloth sags between its two top corners. (centre, half-span: in banner half-widths; end y,
# dip: in pixels of the 128-px texture; stroke width, darkness)
PENNANT_FOLDS = [(-0.05, 0.42, 6.5, 7.0, 1.4, 0.16),      # small, shallow, under the rod
                 (0.00, 0.82, 13.0, 30.0, 1.8, 0.20),     # the big sag from corner to corner
                 (0.12, 0.70, 16.0, 26.0, 1.2, 0.10),     # ... doubled on its right
                 (0.00, 0.64, 59.0, 11.0, 1.6, 0.16),     # middle
                 (0.00, 0.60, 89.0, 9.5, 1.6, 0.16)]      # above the notch


def _cloth(size=128, x0=32, x1=96, notch=105, dark=2.1, width=2.2, light=0.1, power=2.2, grain=0.02,
           edge=0.18, hem=5, shadow=0.20, seed=3):
    """our own pennant blank (the game's plain ones, like the Avalanche's, are this shape): a 64-px
    banner, full height, with a swallowtail notch; its cloth as a brightness map (1 = flat): the U folds
    (PENNANT_FOLDS), a little grain, a grey outline down the sides and across the top, the top hem,
    a shadow above the notch. Drawn at 4x and reduced."""
    S = SS
    W = H = size * S
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32) / S
    cx, half = (x0 + x1) / 2.0, (x1 - x0) / 2.0
    t = (xx - cx) / half
    inside = (xx >= x0) & (xx < x1)
    cut = yy > notch + (size - notch) * np.clip(np.abs(t), 0, 1)
    alpha = (inside & ~cut).astype(np.float32)
    shade = np.ones_like(xx)
    for c, span, yend, dip, w, d in PENNANT_FOLDS:
        u = (t - c) / span                                   # -1 .. 1 along the fold
        line = yend + dip * (1 - np.clip(np.abs(u), 0, 1) ** power)
        taper = np.clip(1 - np.abs(u), 0, 1) ** 0.6 * (np.abs(u) <= 1)
        dist = yy - line
        ww = w * width
        shade -= dark * d * taper * np.exp(-(dist / ww) ** 2)                               # the crease
        shade += dark * d * light * taper * np.exp(-((dist + 1.6 * ww) / (1.2 * ww)) ** 2)  # lit above it
    rng = np.random.RandomState(seed)
    nz = rng.randn(size // 4 + 2, size // 8 + 2).astype(np.float32)
    shade += grain * np.asarray(Image.fromarray(nz, 'F').resize((W, H), Image.BICUBIC), np.float32)
    shade -= shadow * np.clip(1 - np.abs(t) / 0.95, 0, 1) ** 0.7 * np.exp(-((yy - (notch - 6)) / 10.0) ** 2)
    dx = np.minimum(xx - x0, x1 - xx)
    shade -= edge * np.exp(-(dx / 0.8) ** 2) + edge * np.exp(-(yy / 0.8) ** 2)
    shade -= 0.05 * ((yy < hem) & (yy > 1))
    shade += 0.04 * np.exp(-((yy - hem - 1) / 1.0) ** 2)
    al = Image.fromarray((alpha * 255).astype(np.uint8)).resize((size, size), Image.LANCZOS)
    sh = Image.fromarray(shade.astype(np.float32), 'F').resize((size, size), Image.BOX)
    return np.asarray(al, np.float32) / 255.0, np.clip(np.asarray(sh, np.float32), 0.45, 1.12)


def team_colour(logo):
    """the logo's main dark colour (lettering on a white pennant): the most common saturated colour
    that is dark enough to read on white, else its darkest common colour"""
    small = np.asarray(logo.convert('RGBA').resize((96, max(1, round(96 * logo.height / logo.width))), Image.BILINEAR),
                       np.float32) / 255.0
    px = small[small[..., 3] > 0.9][:, :3]
    if not len(px):
        return np.array([0.1, 0.15, 0.3], np.float32)
    lum = px @ np.array([0.299, 0.587, 0.114], np.float32)
    sat = px.max(-1) - px.min(-1)
    q = np.round(px * 4) / 4
    keys, counts = np.unique(q, axis=0, return_counts=True)
    best, score = None, 0
    for k, n in zip(keys, counts):
        l = k @ np.array([0.299, 0.587, 0.114])
        s = k.max() - k.min()
        if l < 0.55 and (s > 0.2 or l < 0.2):
            sc = n * (1000.0 if s > 0.2 and n >= 0.06 * len(px) else 1.0)   # a real team colour over black
            if sc > score:
                best, score = k, sc
    if best is None:
        best = px[np.argmin(lum)]
    return np.clip(np.asarray(best, np.float32) * 0.92, 0, 1)


def style_pennant(logo, division):
    """a pennant in the plain style of the game's (the Avalanche's): white cloth with folds and a
    swallowtail, the logo on top, '<DIVISION> / DIVISION / CHAMPIONS' in the team's colour below"""
    from PIL import ImageDraw, ImageFont
    alpha, folds = _cloth()
    H, W = alpha.shape
    ys, xs = np.nonzero(alpha > 0.5)
    x0, x1 = xs.min(), xs.max() + 1                    # the banner's width inside the 128x128 texture
    bw = x1 - x0
    S = SS
    # the logo, top: as wide as the banner allows, at most ~45% of its height
    lg = _fit(logo, (bw - 6) * S, int(H * 0.42) * S)
    canvas = Image.new('RGBA', (W * S, H * S))
    canvas.alpha_composite(lg, ((W * S - lg.width) // 2, 5 * S + (int(H * 0.42) * S - lg.height) // 2))
    # the lettering
    col = tuple(int(c * 255) for c in team_colour(logo)) + (255,)
    d = ImageDraw.Draw(canvas)
    lines = (division, 'DIVISION', 'CHAMPIONS')
    top, step = int(H * 0.49) * S, int(H * 0.11) * S
    sw = max(1, S // 4)                              # a little bolder, as the game's lettering
    for i, t in enumerate(lines):
        size = step * 1.2
        while True:
            f = ImageFont.truetype(FONT, int(size))
            f.set_variation_by_name('Bold Condensed')
            l, tp, r, b = d.textbbox((0, 0), t, font=f, stroke_width=sw)
            if r - l <= (bw - 4) * S or size < 8:
                break
            size *= 0.96
        d.text(((W * S - (r - l)) // 2 - l, top + i * step + (step - (b - tp)) // 2 - tp), t, font=f, fill=col,
               stroke_width=sw, stroke_fill=col)
    art = np.asarray(_down(canvas, (W, H)), np.float32) / 255.0
    cloth = np.full((H, W, 3), 0.96, np.float32)
    rgb = cloth * (1 - art[..., 3:]) + art[..., :3] * art[..., 3:]
    rgb = rgb * folds[..., None]
    return _compose(rgb, alpha)


# ------------------------------------------------------------------ into a mod
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
XBOX = (os.environ.get('NHLHITZ_GAME') or os.path.join(REPO, 'extracted'))
_INDEX = None


LOGO_FILES = ['Fe/asynch.cmn', 'Fe/images.cmn', 'Fe/3DLogos.cmn'] + [pack_of(s) for s in SLOT_ART]


def _index():
    """{name: [Xbox texture record]} of the files holding team logos (as gc_textures.xbox_index)"""
    global _INDEX
    if _INDEX is None:
        import gc_textures
        _INDEX = {}
        for rel in LOGO_FILES:
            full = os.path.join(XBOX, *rel.split('/'))
            if not os.path.exists(full):
                continue
            buf = open(full, 'rb').read()
            for bank, name, b, c in gc_textures.file_chunks(rel, buf):
                keys = gc_textures.xbox_keys(b, c)
                if keys:
                    _INDEX.setdefault(name, []).append(dict(w=c['w'], h=c['h'], keys=keys, fmt=c['fmt'], data=b,
                                                            c=c, file=rel.replace('/', '\\'), name=name))
    return _INDEX


def _recs(name, w=None, file=None):
    return [r for r in _index().get(name, []) if (w is None or r['w'] == w)
            and (file is None or r['file'].replace('\\', '/').lower() == file.lower())]


def _orig(rec):
    import texcodec
    return Image.fromarray(np.ascontiguousarray(texcodec.xb_decode(rec['data'], rec['c']))).convert('RGBA')


def nhl_svg(abbr, variant='light'):
    """the NHL's logo SVG: 'light' (for light backgrounds) or 'dark' (for dark ones: white details), or
    one of NHL_VARIANTS' others"""
    import nhl
    url = SVG_URL.replace('_light', '_' + variant) % abbr
    return nhl._get(url, binary=True, max_age=30 * 86400).decode('utf-8')


# the versions of a team's logo the NHL publishes (assets.nhle.com/logos/nhl/svg/<abbr>_<variant>.svg):
# every team has the first two; a few (2026: Calgary, Washington) a secondary logo too
NHL_VARIANTS = [('light', 'Logo'), ('dark', 'Logo, dark-jersey version'),
                ('secondary_light', 'Secondary logo'), ('secondary_dark', 'Secondary logo, dark-jersey version')]


LOGO_TABLE = 'https://records.nhl.com/site/api/logo'


def nhl_history(abbr):
    """[(variant, label)] of a team's past logos: the NHL records site's logo table (every franchise's,
    by season range and background; its files <abbr>_<from>-<to>_<light|dark>.svg beside the current ones)"""
    import re
    import nhl
    try:
        rows = nhl._get(LOGO_TABLE, max_age=30 * 86400).get('data', [])
    except Exception:           # noqa: BLE001  (offline: just the current ones)
        return []
    out = []
    for r in sorted(rows, key=lambda r: (r.get('startSeason', 0), r.get('background') != 'light')):
        m = re.match(r'%s_(\d{4})\d{4}-\d{4}(\d{4})_(light|dark)\.svg$' % re.escape(abbr),
                     (r.get('secureUrl') or '').rsplit('/', 1)[-1])
        if m:
            label = '%s-%s logo%s' % (m.group(1), m.group(2)[2:], ', dark-jersey version' if m.group(3) == 'dark' else '')
            out.append((r['secureUrl'].rsplit('/', 1)[-1][len(abbr) + 1:-4], label))
    return out


def nhl_variants(abbr):
    """[(variant, label)] of the logos the NHL has for a team, current then past (checked once a month,
    the answer kept)"""
    return nhl_current(abbr) + nhl_history(abbr)


def nhl_current(abbr):
    """[(variant, label)] of NHL_VARIANTS the team has"""
    import json
    import time
    import urllib.error
    import nhl
    f = os.path.join(nhl.CACHE, 'logo_variants.json')
    known = json.load(open(f)) if os.path.exists(f) else {}
    have = known.get(abbr)
    if not have or time.time() - have.get('t', 0) > 30 * 86400:
        found = []
        for v, _ in NHL_VARIANTS:
            try:
                nhl_svg(abbr, v)
                found.append(v)
            except urllib.error.HTTPError:
                pass
            except OSError:                 # offline: the two every team has, and ask again next time
                return NHL_VARIANTS[:2]
        known[abbr] = have = dict(t=time.time(), v=found)
        os.makedirs(nhl.CACHE, exist_ok=True)
        with open(f, 'w') as fh:
            json.dump(known, fh)
    return [(v, lab) for v, lab in NHL_VARIANTS if v in have['v']]


def slot_looks(slot, logo, pennant=False, own=False):
    """{look: (texture name, records it replaces, new picture)} for game slot `slot`
    (looks, not names, key it: Los Angeles' face and menu icon are both la.tga); pennant: redraw the
    six division-champion pennants too; own: the logo is the user's, not the NHL team's"""
    ab, city = SLOT_ART[slot]
    pack = pack_of(slot)
    out = {}
    face = style_face(logo)
    out['face'] = (city + '.tga', _recs(city + '.tga', 128), face)
    icon_recs = _recs(ab + '.tga', 64)
    if icon_recs:
        out['icon'] = (ab + '.tga', icon_recs, style_icon(logo, np.array(_orig(icon_recs[0]))[..., 3]))
    out['rec'] = (ab + '_rec_logo.tga', _recs(ab + '_rec_logo.tga'), style_rec(logo, REC_FOCUS_OWN if own else REC_FOCUS[nhl_abbr(slot)]))
    out['cal'] = (ab + '_cal.tga', _recs(ab + '_cal.tga'), style_cal(logo))
    if slot in NHL_ARENA:                       # its NHL arena's (the junior rink keeps the fictional team's)
        own = arena_pack(slot)[1]
        spot, q = [own['logo_spot.tga']], [[own['ice_center%d.tga' % i]] for i in (1, 2, 3, 4)]
    else:
        spot, q = _recs('logo_spot.tga', file=pack), [_recs('ice_center%d.tga' % i, file=pack) for i in (1, 2, 3, 4)]
    out['spot'] = ('logo_spot.tga', spot, style_spot(logo))
    if all(q):
        for i, im in enumerate(style_ice(logo, [_orig(r[0]) for r in q])):
            out['ice%d' % (i + 1)] = ('ice_center%d.tga' % (i + 1), q[i], im)
    if pennant:
        for code, name in DIVISIONS:
            nm = 'b_%s%s.tga' % (ab, code)
            out['pen_' + code] = (nm, _recs(nm), style_pennant(logo, name))
    return out, face


def nhl_abbr(slot):
    import nhl
    return {v: k for k, v in nhl.SLOT_OF.items()}[slot]


def ab_of(slot):
    return SLOT_ART[slot][0]


def _root(mod):
    import hitzdata
    return os.path.join(hitzdata.MODS, mod)


def custom_path(mod, slot):
    """the user's own logo for a slot, if any: studio/logos/<abbr>.svg or .png"""
    for ext in ('.svg', '.png'):
        f = os.path.join(_root(mod), 'studio', 'logos', ab_of(slot) + ext)
        if os.path.exists(f):
            return f
    return None


def set_custom(mod, slot, data, ext):
    """store the user's own logo for a slot (bytes of an .svg or .png) and check it reads"""
    if ext not in ('.svg', '.png'):
        raise ValueError('a logo is an .svg or a .png')
    d = os.path.join(_root(mod), 'studio', 'logos')
    os.makedirs(d, exist_ok=True)
    tmp = os.path.join(d, '.new' + ext)
    with open(tmp, 'wb') as fh:
        fh.write(data)
    try:
        _load(tmp)
    except Exception:
        os.remove(tmp)
        raise ValueError('that file is not a picture this can read')
    clear_custom(mod, slot)                  # only once the new one reads
    os.replace(tmp, os.path.join(d, ab_of(slot) + ext))


def clear_custom(mod, slot):
    f = custom_path(mod, slot)
    while f:
        os.remove(f)
        f = custom_path(mod, slot)


def _load(f):
    if f.lower().endswith('.svg'):
        return source_logo(svg=open(f, encoding='utf-8').read())
    return source_logo(png=f)


def source_for(mod, slot):
    """a slot's logo: the user's own if set, else the NHL team's current one"""
    import nhl
    f = custom_path(mod, slot) if mod else None
    return _load(f) if f else source_logo(svg=nhl_svg(nhl_abbr(slot)))


def _pennant_file(mod):
    return os.path.join(_root(mod), 'studio', 'logos', 'pennants.json')


def pennant_on(mod, slot):
    """whether this slot's pennants are redrawn: the user's choice, else PENNANT_NEW"""
    import json
    f = _pennant_file(mod) if mod else None
    ch = json.load(open(f)) if f and os.path.exists(f) else {}
    ab = nhl_abbr(slot)
    return bool(ch[ab]) if ab in ch else ab in PENNANT_NEW


def set_pennant(mod, slot, on):
    import json
    f = _pennant_file(mod)
    os.makedirs(os.path.dirname(f), exist_ok=True)
    ch = json.load(open(f)) if os.path.exists(f) else {}
    ch[nhl_abbr(slot)] = bool(on)
    with open(f, 'w') as fh:
        json.dump(ch, fh, indent=1)


def apply(mod, sources, log=print):
    """write the logos into a mod. sources: {slot: logo picture (source_logo)}.
    Texture replacements go to mods/<mod>/textures/logos/ (that slot's earlier ones removed first);
    the 3D logo models to mods/<mod>/FE/3DLogos.cmn, the slots' models replaced in the mod's copy
    (or the game's, the first time; entries keep their order, so either works)."""
    import concurrent.futures
    import logo3d
    root = _root(mod)
    dest = os.path.join(root, 'textures', 'logos')
    os.makedirs(dest, exist_ok=True)
    tags = tuple('_%s_' % ab_of(s) for s in sources)
    for f in os.listdir(dest):
        if f.lower().endswith('.png') and any(t in f for t in tags):
            os.remove(os.path.join(dest, f))
    _index()
    with concurrent.futures.ThreadPoolExecutor(4) as ex:      # numpy lets these overlap
        built = dict(zip(sorted(sources), ex.map(lambda s: slot_looks(s, sources[s], pennant_on(mod, s),
                                                                  bool(custom_path(mod, s))),
                                                 sorted(sources))))
    owner = {}                                  # texture key -> slot, to catch shared textures
    written = 0
    faces = {}
    for slot, (looks, face) in built.items():
        faces[slot] = face
        for look, (name, recs, img) in looks.items():
            if not recs:
                log('  %s: no %s in the game; skipped' % (ab_of(slot), name))
                continue
            for r in recs:
                for k in r['keys']:
                    if owner.get(k, slot) != slot:
                        log('  %s: %s is shared with %s; skipped' % (ab_of(slot), name, ab_of(owner[k])))
                        continue
                    owner[k] = slot
                    img.save(os.path.join(dest, '%016X_%s_%s.png' % (k, ab_of(slot), look)))
                    written += 1
    # the 3D models
    fe = os.path.join(root, 'FE')
    mine = os.path.join(fe, '3DLogos.cmn')
    orig = open(os.path.join(XBOX, 'Fe', '3DLogos.cmn'), 'rb').read()
    base = open(mine, 'rb').read() if os.path.exists(mine) else orig
    if len(logo3d.read_bundle(base)) != len(logo3d.read_bundle(orig)):
        base = orig
    by_face = {}                    # every model showing a face (New Jersey has two, same name)
    for i, ch in logo3d.all_models(orig):
        for m in logo3d.parse(ch)['mats']:
            if m['tex'] not in logo3d.NOT_FACE:
                by_face.setdefault(m['tex'].lower(), []).append((i, ch))
                break
    repl = {}
    for slot, face in faces.items():
        hits = by_face.get(SLOT_ART[slot][1] + '.tga')
        if not hits:
            log('  %s: no 3D logo model found' % ab_of(slot))
        for i, ch in hits or []:
            repl[i] = logo3d.model_chunk(ch, np.array(face)[..., 3])
    os.makedirs(fe, exist_ok=True)
    with open(mine, 'wb') as fh:
        fh.write(logo3d.rebuild(base, repl))
    for slot in sources:                        # the extra teams' NHL arenas
        if slot in NHL_ARENA:
            d = os.path.join(root, 'Stadium')
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, arena_pack_name(slot) + '.xtp'), 'wb') as fh:
                fh.write(arena_pack(slot)[0])
            log('  %s: NHL arena Stadium/%s.xtp (from %s)' % (ab_of(slot), arena_pack_name(slot), NHL_ARENA[slot]))
    log('%d logo texture(s), %d 3D logo model(s)' % (written, len(repl)))
    return dict(textures=written, models=len(repl))


def build(mod, slots=None, log=print):
    """the logos of these slots (all 32 NHL teams when None) into the mod: the user's own where set, else NHL.com"""
    sources = {}
    for slot in (sorted(SLOT_ART) if slots is None else slots):
        try:
            sources[slot] = source_for(mod, slot)
        except Exception as e:                          # noqa: BLE001
            log('  %s: no logo (%s)' % (ab_of(slot), e))
    return apply(mod, sources, log)


def remove(mod):
    """take the logos out of the mod (back to the game's)"""
    root = _root(mod)
    dest = os.path.join(root, 'textures', 'logos')
    for f in os.listdir(dest) if os.path.isdir(dest) else []:
        if f.lower().endswith('.png'):
            os.remove(os.path.join(dest, f))
    f = os.path.join(root, 'FE', '3DLogos.cmn')
    if os.path.exists(f):
        os.remove(f)
    for slot in NHL_ARENA:
        f = os.path.join(root, 'Stadium', arena_pack_name(slot) + '.xtp')
        if os.path.exists(f):
            os.remove(f)


def listing(mod):
    """per NHL slot: its abbreviation, whether the user set their own logo, whether it is built"""
    import nhl
    dest = os.path.join(_root(mod), 'textures', 'logos')
    have = os.listdir(dest) if os.path.isdir(dest) else []
    return [dict(slot=s, nhl=nhl_abbr(s), art=ab_of(s), custom=bool(custom_path(mod, s)),
                 built=any('_%s_face' % ab_of(s) in f for f in have), pennant=pennant_on(mod, s),
                 pennant_built=any('_%s_pen_at' % ab_of(s) in f for f in have))
            for s in sorted(SLOT_ART, key=lambda s: nhl_abbr(s))]


def preview(mod, slot, look):
    """a built look of a slot as PNG bytes; 'ice' puts the four centre-ice quarters together; 'pen'
    is the Atlantic pennant (the redrawn one, or the game's when the team keeps its own)"""
    dest = os.path.join(_root(mod), 'textures', 'logos')
    have = sorted(os.listdir(dest)) if os.path.isdir(dest) else []

    def find(lk):
        for f in have:
            if f.endswith('_%s_%s.png' % (ab_of(slot), lk)):
                return os.path.join(dest, f)
    if look == 'ice':
        q = [find('ice%d' % i) for i in (1, 2, 3, 4)]
        if not all(q):
            return None
        full = Image.new('RGBA', (256, 256))
        for f, xy in zip(q, ((0, 0), (128, 0), (0, 128), (128, 128))):
            full.paste(Image.open(f).convert('RGBA'), xy)
        b = io.BytesIO()
        full.save(b, 'PNG')
        return b.getvalue()
    if look == 'pen':
        f = find('pen_at')
        if f:
            return open(f, 'rb').read()
        r = _recs('b_%sat.tga' % ab_of(slot))               # the game's own
        if not r:
            return None
        b = io.BytesIO()
        _orig(r[0]).save(b, 'PNG')
        return b.getvalue()
    f = find(look)
    return open(f, 'rb').read() if f else None


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser(description="put the NHL teams' current logos (or the mod's own) into a mod")
    ap.add_argument('mod')
    ap.add_argument('slots', nargs='*', type=int, help='game slots: 0-29, 50 (VGK), 54 (SEA) (default: all)')
    a = ap.parse_args()
    build(a.mod, a.slots or None)
