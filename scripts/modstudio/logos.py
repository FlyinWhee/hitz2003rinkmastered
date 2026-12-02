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
    keep_ids = np.nonzero(sizes >= 0.02 * sizes.max())[0]
    keep = np.isin(lab, keep_ids)
    keep = np.array(Image.fromarray(keep.astype(np.uint8) * 255).resize(img.size, Image.NEAREST)
                    .filter(ImageFilter.MaxFilter(9))) > 0
    a[..., 3] = np.where(keep, a[..., 3], 0)
    m &= keep
    ys, xs = np.nonzero(m)
    out = Image.fromarray(a)
    return out.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))


def source_logo(svg=None, png=None, width=1600):
    """the logo, marks stripped, cropped tight, as a big RGBA image"""
    img = render_svg(svg, width) if svg is not None else Image.open(png).convert('RGBA')
    return strip_marks(img)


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


def style_crop(logo, w, h, rim=2.2, fill=1.25):
    """records / schedule art: the styled logo, scaled to the width and cut off at the bottom"""
    k = 2                                      # draw the face bigger and crop
    face = style_face(logo, size=w * k, rim=rim * k, margin=0)
    a = np.array(face)[..., 3]
    ys, xs = np.nonzero(a > 8)
    face = face.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    face = face.resize((round(w * fill), round(face.height * w * fill / face.width)), Image.LANCZOS)
    out = Image.new('RGBA', (w, h))
    out.alpha_composite(face, ((w - face.width) // 2, round(h * 0.72 - face.height / 2)))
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


def style_ice(logo, quarters, strength=0.72, box=0.86):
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
    # the centre line: 22-px dash period from the top edge, mirrored about the middle
    band = slice(112, 145)
    tile = a[0:22, band, :3]
    rows = np.where(np.arange(256) < 128, np.arange(256) % 22, (255 - np.arange(256)) % 22)
    line = tile[rows]
    rgb[:, band] = np.where(inside[:, band, None], line, rgb[:, band])
    # the logo
    S = 256 * SS
    lg = _fit(logo, S * box, S * box)
    canvas = Image.new('RGBA', (S, S))
    canvas.alpha_composite(lg, ((S - lg.width) // 2, (S - lg.height) // 2))
    canvas = _down(canvas, (256, 256))
    c = np.asarray(canvas, np.float32) / 255.0
    k = c[..., 3:]                              # the logo covers the line; its colours are washed
    rgb = rgb * (1 - k) + (c[..., :3] * strength + ice * (1 - strength)) * k
    out = _compose(rgb, np.ones((256, 256), np.float32))
    return [out.crop((x, y, x + 128, y + 128)) for x, y in ((0, 0), (128, 0), (0, 128), (128, 128))]


# ------------------------------------------------------------------ into a mod
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
XBOX = os.path.join(REPO, 'extracted')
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


def nhl_svg(abbr):
    import nhl
    return nhl._get(SVG_URL % abbr, binary=True, max_age=30 * 86400).decode('utf-8')


def slot_looks(slot, logo):
    """{look: (texture name, records it replaces, new picture)} for game slot `slot` (0..29)
    (looks, not names, key it: Los Angeles' face and menu icon are both la.tga)"""
    ab, city = SLOT_ART[slot]
    pack = pack_of(slot)
    out = {}
    face = style_face(logo)
    out['face'] = (city + '.tga', _recs(city + '.tga', 128), face)
    icon_recs = _recs(ab + '.tga', 64)
    if icon_recs:
        out['icon'] = (ab + '.tga', icon_recs, style_icon(logo, np.array(_orig(icon_recs[0]))[..., 3]))
    out['rec'] = (ab + '_rec_logo.tga', _recs(ab + '_rec_logo.tga'), style_crop(logo, 128, 64))
    out['cal'] = (ab + '_cal.tga', _recs(ab + '_cal.tga'), style_crop(logo, 64, 32))
    out['spot'] = ('logo_spot.tga', _recs('logo_spot.tga', file=pack), style_spot(logo))
    q = [_recs('ice_center%d.tga' % i, file=pack) for i in (1, 2, 3, 4)]
    if all(q):
        for i, im in enumerate(style_ice(logo, [_orig(r[0]) for r in q])):
            out['ice%d' % (i + 1)] = ('ice_center%d.tga' % (i + 1), q[i], im)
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
        built = dict(zip(sorted(sources), ex.map(lambda s: slot_looks(s, sources[s]), sorted(sources))))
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
    log('%d logo texture(s), %d 3D logo model(s)' % (written, len(repl)))
    return dict(textures=written, models=len(repl))


def build(mod, slots=None, log=print):
    """the logos of these slots (all 30 when None) into the mod: the user's own where set, else NHL.com"""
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


def listing(mod):
    """per NHL slot: its abbreviation, whether the user set their own logo, whether it is built"""
    import nhl
    dest = os.path.join(_root(mod), 'textures', 'logos')
    have = os.listdir(dest) if os.path.isdir(dest) else []
    return [dict(slot=s, nhl=nhl_abbr(s), art=ab_of(s), custom=bool(custom_path(mod, s)),
                 built=any('_%s_face' % ab_of(s) in f for f in have)) for s in sorted(SLOT_ART)]


def preview(mod, slot, look):
    """a built look of a slot as PNG bytes; 'ice' puts the four centre-ice quarters together"""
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
    f = find(look)
    return open(f, 'rb').read() if f else None


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser(description="put the NHL teams' current logos (or the mod's own) into a mod")
    ap.add_argument('mod')
    ap.add_argument('slots', nargs='*', type=int, help='game slots: 0-29, 50 (VGK), 54 (SEA) (default: all)')
    a = ap.parse_args()
    build(a.mod, a.slots or None)
