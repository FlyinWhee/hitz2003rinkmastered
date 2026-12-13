"""Hitz Mod Studio: a mod's replacement art (team logos, jerseys, gear ...), imported from a Dolphin
texture pack by gc_textures.py and reviewed here.

mods/<mod>/textures/<KEY>_<name>.png        live: the renderer loads these (key = mod_tex_key)
mods/<mod>/textures/.off/<KEY>_<name>.png   switched off in the Studio (dot folders are not scanned)
mods/<mod>/textures/manifest.json           every pack image and what it was mapped to
mods/<mod>/studio/orig/<KEY>.png            the original Xbox texture, decoded, for side-by-side review
mods/<mod>/studio/art.json                  Studio state: images replaced with the user's own PNG
"""
import base64
import glob
import io
import json
import os
import sys
import zipfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import gc_textures  # noqa: E402
import hitzdata  # noqa: E402

REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
DEFAULT_ON = ('Teams', 'Equip')     # what this Studio is for; arenas and menus start switched off


def _root(mod):
    return os.path.join(hitzdata.MODS, mod)


def _tex(mod):
    return os.path.join(_root(mod), 'textures')


def _off(mod):
    return os.path.join(_tex(mod), '.off')


_mcache = {}


def manifest(mod):
    """the import manifest, cached until the file changes"""
    p = os.path.join(_tex(mod), 'manifest.json')
    if not os.path.exists(p):
        return None
    mt = os.path.getmtime(p)
    if _mcache.get(mod, (None,))[0] != mt:
        _mcache[mod] = (mt, json.load(open(p)))
    return _mcache[mod][1]


THUMB = 160


def thumb(mod, i, kind, v=''):
    """a small cached PNG of image(): what the review grid shows"""
    d = os.path.join(_root(mod), 'studio', 'thumbs')
    p = os.path.join(d, '%d_%s.png' % (i, kind))
    st = _state(mod)
    fresh = os.path.exists(p) and not (kind == 'mod' and st.get('touched', {}).get(str(i), 0) > os.path.getmtime(p))
    if not fresh:
        img = Image.open(io.BytesIO(image(mod, i, kind))).convert('RGBA')
        img.thumbnail((THUMB, THUMB))
        os.makedirs(d, exist_ok=True)
        img.save(p, 'PNG')
    return open(p, 'rb').read()


def _state(mod):
    p = os.path.join(_root(mod), 'studio', 'art.json')
    return json.load(open(p)) if os.path.exists(p) else {'custom': {}}


def _save_state(mod, st):
    d = os.path.join(_root(mod), 'studio')
    os.makedirs(d, exist_ok=True)
    json.dump(st, open(os.path.join(d, 'art.json'), 'w'), indent=1)


def _enabled(mod, e):
    return bool(e['files']) and all(os.path.exists(os.path.join(_tex(mod), f)) for f in e['files'])


def listing(mod):
    m = manifest(mod)
    if not m:
        return {'images': [], 'pack': None}
    st = _state(mod)
    out = []
    for i, e in enumerate(m['images']):
        out.append({'i': i, 'group': e['group'], 'name': e['name'], 'status': e['status'], 'w': e['w'], 'h': e['h'],
                    'on': _enabled(mod, e), 'orig': bool(e.get('orig')), 'custom': str(i) in st['custom'],
                    'target': (e['targets'][0] if e['targets'] else None)})
    return {'images': out, 'pack': m.get('pack')}


def image(mod, i, kind):
    """PNG bytes: kind 'mod' (what the game will show), 'orig' (the Xbox original) or 'pack' (the pack's own)"""
    e = manifest(mod)['images'][i]
    if kind == 'orig':
        return open(os.path.join(_root(mod), 'studio', 'orig', e['orig']), 'rb').read()
    if kind == 'mod':
        for f in e['files']:
            for d in (_tex(mod), _off(mod)):
                p = os.path.join(d, f)
                if os.path.exists(p):
                    return open(p, 'rb').read()
    pack = manifest(mod)['pack']
    if zipfile.is_zipfile(pack):
        return zipfile.ZipFile(pack).read(e['png'])
    return open(os.path.join(pack, e['png']), 'rb').read()


def toggle(mod, indices, on):
    m = manifest(mod)
    os.makedirs(_off(mod), exist_ok=True)
    src, dst = (_off(mod), _tex(mod)) if on else (_tex(mod), _off(mod))
    n = 0
    for i in indices:
        for f in m['images'][i]['files']:
            a, b = os.path.join(src, f), os.path.join(dst, f)
            if os.path.exists(a):
                os.replace(a, b)
                n += 1
    return n


def replace(mod, i, png_b64):
    """the user's own picture for an image (kept at its size; the renderer scales replacements)"""
    data = base64.b64decode(png_b64.split(',')[-1])
    img = Image.open(io.BytesIO(data)).convert('RGBA')
    buf = io.BytesIO()
    img.save(buf, 'PNG')
    e = manifest(mod)['images'][i]
    if not e['files']:
        raise ValueError('this image is not mapped to a game texture, so it cannot be replaced')
    on = _enabled(mod, e) or not any(os.path.exists(os.path.join(_off(mod), f)) for f in e['files'])
    d = _tex(mod) if on else _off(mod)
    os.makedirs(d, exist_ok=True)
    for f in e['files']:
        with open(os.path.join(d, f), 'wb') as fh:
            fh.write(buf.getvalue())
    st = _state(mod)
    st['custom'][str(i)] = True
    st.setdefault('touched', {})[str(i)] = __import__('time').time()
    _save_state(mod, st)
    return {'ok': True}


def revert(mod, i):
    """back to the pack's own picture"""
    e = manifest(mod)['images'][i]
    data = image(mod, i, 'pack')
    on = _enabled(mod, e)
    d = _tex(mod) if on else _off(mod)
    for f in e['files']:
        with open(os.path.join(d, f), 'wb') as fh:
            fh.write(data)
    st = _state(mod)
    st['custom'].pop(str(i), None)
    st.setdefault('touched', {})[str(i)] = __import__('time').time()
    _save_state(mod, st)
    return {'ok': True}


def guesses():
    """likely inputs next to the checkout: the GameCube disc image and Dolphin texture packs"""
    up = os.path.dirname(REPO)
    gc = [p for p in glob.glob(os.path.join(up, '*.ciso')) + glob.glob(os.path.join(up, '*.gcm'))
          + [q for q in glob.glob(os.path.join(up, '*.iso')) if 'xiso' not in q.lower()]]
    packs = []
    for z in glob.glob(os.path.join(up, 'mods', '*.zip')):
        try:
            if any(gc_textures.PNG_RE.search(n) for n in zipfile.ZipFile(z).namelist()[:4000]):
                packs.append(z)
        except zipfile.BadZipFile:
            pass
    return {'gc': gc, 'packs': packs}


def run_import(mod, gc, pack, include_ice=False):
    lines = []
    stats = gc_textures.import_pack(gc, (os.environ.get('NHLHITZ_GAME') or os.path.join(REPO, 'extracted')), pack, mod, include_ice, log=lines.append)
    m = manifest(mod)
    off = [i for i, e in enumerate(m['images']) if e['files'] and not e['group'].startswith(DEFAULT_ON)]
    toggle(mod, off, False)
    _save_state(mod, {'custom': {}})
    import shutil
    shutil.rmtree(os.path.join(_root(mod), 'studio', 'thumbs'), ignore_errors=True)
    return {'log': lines, 'stats': dict(stats), 'switched_off': len(off)}
