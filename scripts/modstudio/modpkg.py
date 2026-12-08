"""A mod's identity (mod.ini [mod]) and its drop-in package (.hitzmod).

A mod is its folder, %LOCALAPPDATA%\\NHLHitz2003\\mods\\<id>\\: mod.ini, the game files the Studio built
(FE\\, textures\\) and the Studio's own sources (studio\\: rosters' notes, logos, uniforms ...), so a
package carries everything needed to play it and to keep editing it. A package is that folder as a
zip with the extension .hitzmod, mod.ini at its top ([mod] id= names the folder it unpacks to).

The game unpacks packages dropped into mods\\ at start-up (native/src/hitz_mods.c); the Studio's
Import does the same here. Both write mods\\<id>\\.package ("hitzmod <XXH3 of the zip, 16 hex>") and
never replace a folder without one (a mod made in the Studio).

mod.ini [mod]:
    id              the folder's name
    title           shown on the game's MODS... page and in the Studio
    subtitle        a line under the logo on the title screen (the game's font, in capitals)
    subtitle_image  a picture in the line's place (a PNG in the mod, e.g. title/subtitle.png); the game
                    shows it through title_puck_ps2.tga, a texture the Xbox game never draws, which the
                    Studio replaces with it (textures/title/<key>_subtitle.png)
    author, version, description
"""
import configparser
import io
import os
import shutil
import zipfile

import hitzdata

FIELDS = ('title', 'subtitle', 'subtitle_image', 'author', 'version', 'description')
EXT = '.hitzmod'
SUBTITLE_PNG = 'title/subtitle.png'
SUBTITLE_KEYS = ('B6FA7ED2CD786FBF', 'ED76EDEEEAB80935')   # title_puck_ps2.tga (8888: linear, swizzled)
SKIP = {'.package'}


def _dir(mod):
    return os.path.join(hitzdata.MODS, mod)


def _ini(mod):
    cp = configparser.ConfigParser(interpolation=None)
    cp.optionxform = str
    cp.read(os.path.join(_dir(mod), 'mod.ini'), encoding='utf-8-sig')
    return cp


def info(mod):
    """the mod's [mod] fields (title defaults to the folder's name)"""
    cp = _ini(mod)
    out = {k: cp.get('mod', k, fallback='') for k in FIELDS}
    out['id'] = mod
    out['title'] = out['title'] or mod
    out['from_package'] = os.path.exists(os.path.join(_dir(mod), '.package'))
    out['has_image'] = bool(out['subtitle_image']) and os.path.exists(os.path.join(_dir(mod), out['subtitle_image']))
    return out


def set_info(mod, fields):
    """write [mod] (other sections stay)"""
    cp = _ini(mod)
    if not cp.has_section('mod'):
        cp.add_section('mod')
    cp.set('mod', 'id', mod)
    for k in FIELDS:
        if k in fields:
            v = ' '.join(str(fields[k] or '').split())          # one line
            if v:
                cp.set('mod', k, v)
            else:
                cp.remove_option('mod', k)
    with open(os.path.join(_dir(mod), 'mod.ini'), 'w', encoding='utf-8') as fh:
        cp.write(fh, space_around_delimiters=False)
    return info(mod)


def set_subtitle_image(mod, png):
    """the title screen's picture: PNG bytes (trimmed, at most 512x128), or None to remove it"""
    from PIL import Image
    d = _dir(mod)
    keyed = os.path.join(d, 'textures', 'title')
    for f in os.listdir(keyed) if os.path.isdir(keyed) else []:
        if f.endswith('_subtitle.png'):
            os.remove(os.path.join(keyed, f))
    pic = os.path.join(d, *SUBTITLE_PNG.split('/'))
    if not png:
        if os.path.exists(pic):
            os.remove(pic)
        return set_info(mod, {'subtitle_image': ''})
    im = Image.open(io.BytesIO(png)).convert('RGBA')
    box = im.getchannel('A').getbbox()
    if box:
        im = im.crop(box)
    im.thumbnail((512, 128), Image.LANCZOS)
    os.makedirs(os.path.dirname(pic), exist_ok=True)
    os.makedirs(keyed, exist_ok=True)
    im.save(pic)
    for k in SUBTITLE_KEYS:
        im.save(os.path.join(keyed, '%s_subtitle.png' % k))
    return set_info(mod, {'subtitle_image': SUBTITLE_PNG})


# ------------------------------------------------------------------ packages
def export(mod):
    """the mod as a .hitzmod (bytes): every file of its folder, mod.ini with its id; pictures stored,
    the rest deflated"""
    d = _dir(mod)
    if not os.path.isdir(d):
        raise ValueError('no mod %s' % mod)
    set_info(mod, {})                                            # [mod] id= is there
    import jerseys
    jerseys.keep_lib_fonts(mod)                                  # the library fonts it uses, along
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w') as z:
        z.write(os.path.join(d, 'mod.ini'), 'mod.ini', compress_type=zipfile.ZIP_DEFLATED)
        for root, dirs, files in os.walk(d):
            dirs.sort()
            for f in sorted(files):
                rel = os.path.relpath(os.path.join(root, f), d).replace(os.sep, '/')
                if rel in SKIP or rel == 'mod.ini' or f.endswith('.tmp'):
                    continue
                kind = zipfile.ZIP_STORED if f.lower().endswith(('.png', '.jpg')) else zipfile.ZIP_DEFLATED
                z.write(os.path.join(root, f), rel, compress_type=kind)
    return b.getvalue()


def _stamp(data):
    import xxhash
    return 'hitzmod %016x\n' % xxhash.xxh3_64(data).intdigest()


def _safe(name):
    return name and not name.startswith(('/', '\\')) and ':' not in name and \
        not any(p == '..' for p in name.replace('\\', '/').split('/'))


def unpack(data, filename='', replace=False):
    """a package (bytes) into mods\\<id>\\, as the game does; returns the id. A folder that did not
    come from a package is only replaced when replace is set."""
    z = zipfile.ZipFile(io.BytesIO(data))
    names = z.namelist()
    tops = [n for n in names if n.lower() == 'mod.ini']
    inner = [n for n in names if n.lower().endswith('/mod.ini') and n.count('/') == 1]
    root = tops[0] if tops else inner[0] if inner else None
    pre = root[:-len('mod.ini')] if root else ''
    mid = ''
    if root:
        cp = configparser.ConfigParser(interpolation=None)
        cp.read_string(z.read(root).decode('utf-8-sig', 'replace'))
        mid = cp.get('mod', 'id', fallback='')
    mid = mid or os.path.splitext(os.path.basename(filename))[0]
    if not mid or any(c in mid for c in '\\/:*?"<>|') or '..' in mid:
        raise ValueError('the package has no usable mod id')
    dest = _dir(mid)
    if os.path.isdir(dest) and not os.path.exists(os.path.join(dest, '.package')) and not replace:
        raise FileExistsError(mid)
    tmp, old = dest + '.unpack', dest + '.old'
    for p in (tmp, old):
        shutil.rmtree(p, ignore_errors=True)
    os.makedirs(tmp)
    try:
        for n in names:
            if not n.startswith(pre) or n == pre:
                continue
            rel = n[len(pre):]
            if not _safe(rel):
                raise ValueError('unsafe name in the package: %s' % n)
            if rel.endswith('/') or rel == '.package':
                continue
            out = os.path.join(tmp, *rel.split('/'))
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, 'wb') as fh:
                fh.write(z.read(n))                              # CRC checked by zipfile
        with open(os.path.join(tmp, '.package'), 'w') as fh:
            fh.write(_stamp(data))
        if os.path.isdir(dest):
            os.rename(dest, old)
        os.rename(tmp, dest)
    except Exception:
        shutil.rmtree(tmp, ignore_errors=True)
        if os.path.isdir(old) and not os.path.isdir(dest):
            os.rename(old, dest)
        raise
    shutil.rmtree(old, ignore_errors=True)
    return mid


def _drop_id(data, filename):
    """the id a package unpacks to (its mod.ini [mod] id=, else its file's name)"""
    z = zipfile.ZipFile(io.BytesIO(data))
    names = z.namelist()
    root = next((n for n in names if n.lower() == 'mod.ini'), None) or \
        next((n for n in names if n.lower().endswith('/mod.ini') and n.count('/') == 1), None)
    cp = configparser.ConfigParser(interpolation=None)
    if root:
        cp.read_string(z.read(root).decode('utf-8-sig', 'replace'))
    return cp.get('mod', 'id', fallback='') or os.path.splitext(os.path.basename(filename))[0]


def drops():
    """the packages lying in mods\\: (file name, bytes)"""
    if not os.path.isdir(hitzdata.MODS):
        return []
    return [(f, open(os.path.join(hitzdata.MODS, f), 'rb').read())
            for f in sorted(os.listdir(hitzdata.MODS)) if f.lower().endswith(EXT)]


def install(data, filename='', replace=False):
    """a package opened in the Studio: unpacked, and any package dropped into mods\\ for the same mod
    removed (the game would otherwise unpack that one again over this at its next start)"""
    mid = unpack(data, filename, replace)
    for f, d in drops():
        try:
            if _drop_id(d, f) == mid and d != data:
                os.remove(os.path.join(hitzdata.MODS, f))
        except (zipfile.BadZipFile, OSError):
            pass
    return mid


def unpack_drops():
    """packages dropped into mods\\ that are new or changed (as the game does at start-up)"""
    done = []
    for f, data in drops():
        try:
            mid = _drop_id(data, f)
            st = os.path.join(_dir(mid), '.package')
            if os.path.exists(st) and open(st).read() == _stamp(data):
                continue
            done.append(unpack(data, f))
        except (FileExistsError, ValueError, zipfile.BadZipFile, OSError):
            continue
    return done


# ------------------------------------------------------------------ the title screen, previewed
def _title_logo():
    """the game's title logo (FE/asynch.cmn title_screen.tga), cached"""
    import jerseys
    from PIL import Image
    f = os.path.join(jerseys.CACHE, 'title_screen.png')
    if not os.path.exists(f):
        import gc_textures
        import img_chunks
        import logos
        import lzss
        import texcodec
        buf = open(os.path.join(logos.XBOX, 'FE', 'asynch.cmn'), 'rb').read()
        for h, o, u, p in lzss.entries(buf, 'little'):
            d = lzss.decompress(buf[o:o + p], u) if p else buf[o:o + u]
            for c in img_chunks.chunks(d):
                if c['name'].lower().endswith('title_screen.tga'):
                    b, c2 = gc_textures._rebase(d, c)
                    os.makedirs(jerseys.CACHE, exist_ok=True)
                    Image.fromarray(texcodec.xb_decode(b, c2)).save(f)
    return Image.open(f).convert('RGBA')


def _ital(text, size, fill, W):
    """text in a heavy italic (close to the game's MED_ITAL_15), centred on a W-wide strip"""
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.truetype(os.path.join(os.environ.get('WINDIR', r'C:' + chr(92) + 'Windows'), 'Fonts', 'bahnschrift.ttf'), size)
    try:
        f.set_variation_by_name('Bold')
    except Exception:       # noqa: BLE001
        pass
    tw = int(ImageDraw.Draw(Image.new('L', (1, 1))).textlength(text, font=f)) + size
    im = Image.new('RGBA', (tw, int(size * 1.4)), (0, 0, 0, 0))
    ImageDraw.Draw(im).text((size // 2, 0), text, font=f, fill=fill)
    im = im.transform(im.size, Image.AFFINE, (1, 0.22, -0.22 * im.height / 2, 0, 1, 0), Image.BICUBIC)   # slanted
    if im.width > W:
        im = im.resize((W, max(1, im.height * W // im.width)), Image.LANCZOS)
    return im


def title_preview(mod, subtitle=None):
    """the title screen as the game lays it out (640x480 units; the logo's foot at +95, the subtitle
    line at +112, PRESS START at +140), at 2x; subtitle: the text to show (None: the mod's own)"""
    from PIL import Image
    S = 2
    W, H = 640 * S, 300 * S
    out = Image.new('RGBA', (W, H), (0, 0, 0, 255))
    cy = 130 * S                                    # the screen's centre (the picture: -130 .. +170)
    logo = _title_logo().resize((346 * S, 201 * S), Image.LANCZOS)   # its quad (420 x 245, seen at 0.82)
    out.alpha_composite(logo, ((W - logo.width) // 2, cy - 3 * S - logo.height // 2))
    inf = info(mod)
    text = inf['subtitle'] if subtitle is None else subtitle
    if inf['has_image']:                            # a picture takes the line's place, as in the game
        pic = Image.open(os.path.join(_dir(mod), inf['subtitle_image'])).convert('RGBA')
        hh = 34 * S
        ww = pic.width * hh // max(1, pic.height)
        if ww > 420 * S:
            hh, ww = hh * 420 * S // ww, 420 * S
        pic = pic.resize((max(1, ww), max(1, hh)), Image.LANCZOS)
        out.alpha_composite(pic, ((W - pic.width) // 2, cy + 112 * S - pic.height // 2))
    elif text:
        t = _ital(' '.join(text.upper().split()), 15 * S, (225, 225, 225, 255), 520 * S)
        out.alpha_composite(t, ((W - t.width) // 2, cy + 112 * S - t.height // 2))
    t = _ital('PRESS START BUTTON', 19 * S, (220, 0, 0, 255), 600 * S)
    out.alpha_composite(t, ((W - t.width) // 2, cy + 140 * S - t.height // 2))
    b = io.BytesIO()
    out.convert('RGB').save(b, 'PNG')
    return b.getvalue()
