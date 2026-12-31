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
import re
import shutil
import zipfile

import hitzdata

FIELDS = ('title', 'subtitle', 'subtitle_image', 'author', 'version', 'description',
          # the title screen (hitz_fe_patch.c patch_title; kernel_path.c mod_init reads them)
          'title_image', 'title_logo_image', 'title_fire', 'title_logo', 'title_puck', 'menu_movie',
          'title_logo_x', 'title_logo_y', 'title_logo_scale', 'subtitle_x', 'subtitle_y', 'subtitle_show',
          'menu_case', 'menu_case_keep',   # the menus' words' case by font (menufonts.set_case)
          'title_crop')       # the Studio's own: the background's pan and zoom (x y zoom) over title/source.png
TITLE_PNG, TITLE_SRC = 'title/title.png', 'title/source.png'       # the screen (1920x1080) and what it is cut from
LOGO_PNG, LOGO_SRC = 'title/logo.png', 'title/logo_source.png'     # the logo as the game draws it (420:245) and as given
TITLE_W, TITLE_H = 1920, 1080
EXT = '.hitzmod'
SUBTITLE_PNG = 'title/subtitle.png'
SUBTITLE_KEYS = ('B6FA7ED2CD786FBF', 'ED76EDEEEAB80935')   # title_puck_ps2.tga (8888: linear, swizzled)
SKIP = {'.package', 'movies/intro_sound.mp2'}      # the second: the Studio's copy of the intro's sound as it came (movie.py)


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
    out['has_title_image'] = os.path.exists(os.path.join(_dir(mod), *TITLE_SRC.split('/')))
    out['has_logo_image'] = os.path.exists(os.path.join(_dir(mod), *LOGO_SRC.split('/')))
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
def refresh_teams(mod):
    """mod.ini [teams] from the mod's saved teams (nhl.write_mod_ini: arena names, the season's year), on the Mod page's
    save and at the export: a mod whose Teams page was last saved by an older Studio lacks the newer lines"""
    if _ini(mod).has_section('teams'):
        import hitzdata
        import nhl
        nhl.write_mod_ini(mod, hitzdata.decode(hitzdata.read_files(mod))['teams'])


def package_name(mod):
    """the package's file name: <id>-v<version>.hitzmod (the version as typed, a leading v dropped; characters a
    file name cannot hold become _), or <id>.hitzmod without one. The name is only a label: a package unpacks to
    its mod.ini [mod] id=, so mod-v1.1.hitzmod replaces mod-v1.0's folder"""
    v = re.sub(r'[^A-Za-z0-9._-]', '_', info(mod)['version'].strip()).strip('._-')
    v = re.sub(r'^[vV](?=\d)', '', v)
    return '%s-v%s%s' % (mod, v, EXT) if v else mod + EXT


def export(mod, out, progress=None):
    """the mod as a .hitzmod, written to the open file out: every file of its folder, mod.ini with its id;
    pictures stored, the rest deflated. progress(bytes done, bytes in all, file) as it goes; what it raises
    stops the export"""
    d = _dir(mod)
    if not os.path.isdir(d):
        raise ValueError('no mod %s' % mod)
    set_info(mod, {})                                            # [mod] id= is there
    refresh_teams(mod)
    import jerseys
    jerseys.keep_lib_fonts(mod)                                  # the library fonts it uses, along
    files = []
    for root, dirs, names in os.walk(d):
        dirs.sort()
        for f in sorted(names):
            p = os.path.join(root, f)
            rel = os.path.relpath(p, d).replace(os.sep, '/')
            if rel not in SKIP and not f.endswith('.tmp'):
                files.append((rel != 'mod.ini', rel, p, os.path.getsize(p)))
    files.sort(key=lambda f: f[0])                               # mod.ini first, the rest as walked
    done, total = 0, sum(f[3] for f in files)
    tell = progress or (lambda *a: None)
    tell(0, total, '')
    with zipfile.ZipFile(out, 'w') as z:
        for _, rel, p, _size in files:
            zi = zipfile.ZipInfo.from_file(p, rel, strict_timestamps=False)
            zi.compress_type = zipfile.ZIP_STORED if rel.lower().endswith(('.png', '.jpg', '.mpg')) else zipfile.ZIP_DEFLATED
            with open(p, 'rb') as src, z.open(zi, 'w') as dst:
                while block := src.read(1 << 20):
                    dst.write(block)
                    done += len(block)
                    tell(done, total, rel)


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
    """the packages lying in mods\\: (file name, bytes), newest file first"""
    if not os.path.isdir(hitzdata.MODS):
        return []
    names = [f for f in os.listdir(hitzdata.MODS) if f.lower().endswith(EXT)]
    names.sort(key=lambda f: os.path.getmtime(os.path.join(hitzdata.MODS, f)), reverse=True)
    return [(f, open(os.path.join(hitzdata.MODS, f), 'rb').read()) for f in names]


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
    """packages dropped into mods\\ that are new or changed (as the game does at start-up: of several packages of
    one mod, mod-v1.0 and mod-v1.1, only the newest file counts)"""
    done, seen = [], set()
    for f, data in drops():
        try:
            mid = _drop_id(data, f)
            if mid.lower() in seen:
                continue
            seen.add(mid.lower())
            st = os.path.join(_dir(mid), '.package')
            if os.path.exists(st) and open(st).read() == _stamp(data):
                continue
            done.append(unpack(data, f))
        except (FileExistsError, ValueError, zipfile.BadZipFile, OSError):
            continue
    return done


# ------------------------------------------------------------------ the title screen, previewed
# ------------------------------------------------------------------ the title screen editor
def _crop(mod):
    """the background's pan (x, y: its centre's offset in screen units at 1920x1080) and zoom (1: covers the screen)"""
    try:
        x, y, z = (float(v) for v in (info(mod)['title_crop'] or '0 0 1').split())
        return x, y, max(1.0, z)
    except ValueError:
        return 0.0, 0.0, 1.0


def _render_title(mod):
    """title/title.png (1920x1080) cut from title/source.png by the pan and zoom"""
    from PIL import Image
    d = _dir(mod)
    src = Image.open(os.path.join(d, *TITLE_SRC.split('/'))).convert('RGB')
    x, y, z = _crop(mod)
    cover = max(TITLE_W / src.width, TITLE_H / src.height) * z
    w, h = max(1, round(src.width * cover)), max(1, round(src.height * cover))
    big = src.resize((w, h), Image.LANCZOS)
    out = Image.new('RGB', (TITLE_W, TITLE_H), (0, 0, 0))
    out.paste(big, (round((TITLE_W - w) / 2 + x), round((TITLE_H - h) / 2 + y)))
    out.save(os.path.join(d, *TITLE_PNG.split('/')))


def set_title_image(mod, png):
    """the title screen's picture: PNG/JPEG bytes (kept as title/source.png), or None to remove it"""
    from PIL import Image
    d = _dir(mod)
    os.makedirs(os.path.join(d, 'title'), exist_ok=True)
    for f in (TITLE_PNG, TITLE_SRC):
        p = os.path.join(d, *f.split('/'))
        if os.path.exists(p):
            os.remove(p)
    if not png:
        return set_info(mod, {'title_image': '', 'title_crop': ''})
    Image.open(io.BytesIO(png)).convert('RGB').save(os.path.join(d, *TITLE_SRC.split('/')))
    set_info(mod, {'title_crop': '0 0 1'})
    _render_title(mod)
    return set_info(mod, {'title_image': TITLE_PNG})


def set_title_crop(mod, x, y, z):
    set_info(mod, {'title_crop': '%.1f %.1f %.4f' % (float(x), float(y), max(1.0, float(z)))})
    if info(mod)['has_title_image']:
        _render_title(mod)
    return info(mod)


def set_title_logo(mod, png):
    """the HITZ logo: a PNG with a transparent background (kept as title/logo_source.png), made into the
    shape the game draws the logo at (420 x 245: title/logo.png, 1260 x 735), or None for the game's own.
    A square PNG is taken as drawn on the game's square texture and stretched like it; any other shape
    keeps its proportions"""
    from PIL import Image
    d = _dir(mod)
    os.makedirs(os.path.join(d, 'title'), exist_ok=True)
    for f in (LOGO_PNG, LOGO_SRC):
        p = os.path.join(d, *f.split('/'))
        if os.path.exists(p):
            os.remove(p)
    if not png:
        return set_info(mod, {'title_logo_image': ''})
    im = Image.open(io.BytesIO(png)).convert('RGBA')
    im.save(os.path.join(d, *LOGO_SRC.split('/')))
    W, H = 1260, 735
    if abs(im.width - im.height) <= 2:
        # a square picture is laid out like the game's own logo texture (256 x 256, squeezed sideways;
        # the game stretches it to 420 x 245): stretch it the same way, untrimmed
        out = im.resize((W, H), Image.LANCZOS)
    else:
        # any other shape is the logo as it should look: trim it (near-invisible specks, alpha < 16,
        # don't count) and fit it in without changing its proportions
        bb = im.getchannel('A').point(lambda a: 255 if a >= 16 else 0).getbbox()
        if bb:
            im = im.crop(bb)
        k = min(W * 0.96 / im.width, H * 0.96 / im.height)
        im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
        out = Image.new('RGBA', (W, H), (0, 0, 0, 0))
        out.alpha_composite(im, ((W - im.width) // 2, (H - im.height) // 2))
    out.save(os.path.join(d, *LOGO_PNG.split('/')))
    return set_info(mod, {'title_logo_image': LOGO_PNG})


def title_asset(mod, what, text=''):
    """PNG bytes for the editor: bg (the source picture), logo (the mod's, else the game's), fire (the
    flames of the game's flaming title puck, without the puck), puck (the game's plain title puck), text
    (`text` in the title screen's font, MED_ITAL_15, white, as the mod has it, at the font's own size with 8 px around)"""
    from PIL import Image
    import numpy as np
    d = _dir(mod)
    if what == 'bg':
        p = os.path.join(d, *TITLE_SRC.split('/'))
        return open(p, 'rb').read() if os.path.exists(p) else None
    if what == 'logo':
        p = os.path.join(d, *LOGO_PNG.split('/'))
        if os.path.exists(p):
            return open(p, 'rb').read()
        im = _fe_tex('title_screen.tga')
    elif what == 'fire':
        a = np.array(_fe_tex('title_puck.tga'))
        puck = np.array(_fe_tex('title_puck_no_fire.tga'))[..., 3]
        a[..., 3] = (a[..., 3] * (1 - puck / 255.0)).astype(np.uint8)
        im = Image.fromarray(a)
    elif what == 'puck':
        im = _fe_tex('title_puck_no_fire.tga')
    elif what == 'text':
        import menufonts
        im = menufonts.text(mod, text[:64])
    else:
        return None
    b = io.BytesIO()
    im.save(b, 'PNG')
    return b.getvalue()



def _fe_tex(name):
    """one of the game's FE/asynch.cmn textures, cached as PNG"""
    import jerseys
    from PIL import Image
    f = os.path.join(jerseys.CACHE, name.replace('.tga', '.png'))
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
                if c['name'].lower().endswith(name):
                    b, c2 = gc_textures._rebase(d, c)
                    os.makedirs(jerseys.CACHE, exist_ok=True)
                    Image.fromarray(texcodec.xb_decode(b, c2)).save(f)
    return Image.open(f).convert('RGBA')
