"""Import a GameCube Dolphin texture pack (e.g. the NHL Hitz Legacy GN3E5D pack) into a recomp mod.

Dolphin names a replacement after the GameCube texture it replaces: tex1_<w>x<h>[_m]_<hash>[_<tlut
hash>]_<format>.png, where <hash> is XXH64 of the texture's level-0 data in GameCube format (and
<tlut hash> XXH64 of the palette entries it uses). The recomp sees Xbox textures, so the link is
made through the original disc files:

  1. GameCube disc (.iso/.ciso): every texture chunk ('DImg') -> its Dolphin hash, and its bank
     file and original name (e.g. Stadium/ana.dtp, board_adcool.tga). Compressed bundles
     (jerseys\\Jerseys.cmn) are unpacked first; their unnamed jersey textures are identified by
     the bundle entry hash, which is the same on both consoles.
  2. Xbox disc (the extracted folder): the texture chunk ('XImg') with the same bank and name
     (falling back to the name, with the same size) -> its key, XXH3 of the level-0 bytes the game
     uploads (the renderer computes the same key at run time, mod_tex_key in backend_d3d11.c).
     16/32-bit textures get keys for both their file (linear) and swizzled layouts.
  3. The pack's PNG is copied to mods/<name>/textures/<KEY>_<original name>.png.

Every pairing is verified: the GameCube original and the Xbox texture it maps to must decode to
the same picture (any format; the Xbox jerseys are twice the GameCube size and are compared
scaled down). Same-named textures with different content -- an arena's own faceoff circles,
say -- are rejected instead of spreading to every arena.
A manifest (textures/manifest.json) lists every pack image with what it was mapped to, for review
in Hitz Mod Studio. Nothing from either disc is copied; only the pack's own images are.

    python gc_textures.py --gc <GameCube image> --xbox <extracted Xbox folder> --pack <pack .zip
                          or folder> --mod <mod name>
"""
import argparse
import collections
import json
import os
import re
import struct
import sys
import zipfile

import xxhash
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gcdisc import Disc            # noqa: E402
from img_chunks import chunks      # noqa: E402
import lzss                        # noqa: E402
import numpy as np                 # noqa: E402
import texcodec                    # noqa: E402

SKIP_EXT = {'.avi', '.jbc', '.dat', '.hdr', '.sfx', '.txt', '.db', '.cty', '.elf', '.dol_', '.bin'}
PNG_RE = re.compile(r'tex1_(\d+)x(\d+)(?:_m)?_([0-9a-f]{16})(?:_([0-9a-f]{16}))?_(\d+)\.png$', re.I)
MAX_DIFF = 14.0     # mean RGB difference allowed between the two consoles' originals (lossy re-encodes)


def level0_size(fmt, w, h):
    f = fmt.upper()
    if f.startswith('DXT1'):
        return w * h // 2
    if f.startswith('DXT'):
        return w * h
    if f.startswith('PAL8') or f.startswith('P8'):
        return w * h
    if f.startswith('8888'):
        return w * h * 4
    if f.startswith('1555') or f.startswith('3555') or f.startswith('565') or f.startswith('4444'):
        return w * h * 2
    return 0


def bank_key(path):
    return os.path.splitext(path.replace('\\', '/'))[0].lower()


def _rebase(buf, c):
    """the chunk's own bytes, with offsets relative to them (so the file can be let go)"""
    s = c['start']
    c2 = dict(c, start=0, end=c['end'] - s, hdr_end=c['hdr_end'] - s)
    return bytes(buf[s:c['end']]), c2


def file_chunks(path, buf):
    """yield (bank, name, chunk bytes, chunk) for every texture in a file -- compressed bundles unpacked"""
    bank = bank_key(path)
    packed = None
    if buf[:4] == b'RLTE' and len(buf) > 0x30:
        for e in ('little', 'big'):
            count = struct.unpack_from('<I' if e == 'little' else '>I', buf, 8)[0]
            if 0 < count < 100000 and 0x20 + 16 * count <= len(buf):
                ents = lzss.entries(buf, e)
                if all(off + p <= len(buf) for _, off, _, p in ents) and any(p for *_, p in ents):
                    packed = ents
                break
    if packed:
        for h, off, size, p in packed:
            if not p:
                continue
            d = lzss.decompress(buf[off:off + p], size)
            for c in chunks(d):
                b, c2 = _rebase(d, c)
                yield 'jerseys' if 'jersey' in bank else bank, '#%08x' % h, b, c2
        return
    for c in chunks(buf):
        b, c2 = _rebase(buf, c)
        yield bank, c['name'].lower(), b, c2


def dolphin_hashes(b, c):
    """[(texture hash, tlut hash or None)] for the candidate data positions of a GameCube chunk"""
    n = level0_size(c['fmt'], c['w'], c['h'])
    if not n:
        return []
    out = []
    if c['fmt'].upper().startswith('PAL8'):
        st = c['hdr_end'] + 8
        if st + n <= c['end']:
            idx = np.frombuffer(b[st:st + n], dtype=np.uint8)
            lo, hi = int(idx.min()), int(idx.max())
            pal = b[st + n:st + n + 512]
            out.append((xxhash.xxh64(b[st:st + n]).hexdigest(), xxhash.xxh64(pal[2 * lo:2 * (hi + 1)]).hexdigest()))
        return out
    for st in {c['end'] - n, c['hdr_end'] + 8, c['hdr_end'] + 4, c['hdr_end']}:
        if c['hdr_end'] <= st and st + n <= c['end']:
            out.append((xxhash.xxh64(b[st:st + n]).hexdigest(), None))
    return out


def gc_index(gc_path, log=print):
    """{dolphin hash: [record]}, record = dict(bank, name, w, h, fmt, tlut, data, c)"""
    disc = Disc(gc_path)
    out = collections.defaultdict(list)
    nchunks = 0
    for path, off, size in disc.files():
        if os.path.splitext(path)[1].lower() in SKIP_EXT or size < 64:
            continue
        for bank, name, b, c in file_chunks(path, disc.read(off, size)):
            hs = dolphin_hashes(b, c)
            if not hs:
                continue
            nchunks += 1
            rec = dict(bank=bank, name=name, w=c['w'], h=c['h'], fmt=c['fmt'], data=b, c=c, file=path)
            for th, tl in hs:
                out[th].append(dict(rec, tlut=tl))
    log('GameCube: %d texture chunks indexed' % nchunks)
    return out


def xbox_keys(b, c):
    """the renderer keys of an Xbox chunk: its level-0 bytes, plus their swizzled layout for 16/32-bit"""
    n = level0_size(c['fmt'], c['w'], c['h'])
    st = c['hdr_end'] + 4
    if not n or st + n > c['end']:
        return []
    lvl = b[st:st + n]
    keys = [xxhash.xxh3_64(lvl).intdigest()]
    bpp = n // (c['w'] * c['h']) if c['w'] * c['h'] else 0
    f = c['fmt'].upper()
    if bpp in (2, 4) and not f.startswith('DXT') and not f.startswith('PAL'):
        w, h = c['w'], c['h']
        px = np.frombuffer(lvl, dtype=np.uint16 if bpp == 2 else np.uint32).reshape(-1)
        sw = np.empty_like(px)
        sw[texcodec._swizzle_index(w, h).reshape(-1)] = px
        keys.append(xxhash.xxh3_64(sw.tobytes()).intdigest())
    return keys


def xbox_index(xbox_dir, log=print):
    """{(bank, name): [record]} and {name: [record]}, record = dict(w, h, keys, fmt, data, c, file)"""
    by_bank = collections.defaultdict(list)
    by_name = collections.defaultdict(list)
    nchunks = 0
    for root, _, files in os.walk(xbox_dir):
        for f in files:
            if os.path.splitext(f)[1].lower() in SKIP_EXT | {'.xbe'}:
                continue
            full = os.path.join(root, f)
            rel = os.path.relpath(full, xbox_dir)
            buf = open(full, 'rb').read()
            for bank, name, b, c in file_chunks(rel, buf):
                keys = xbox_keys(b, c)
                if not keys:
                    continue
                nchunks += 1
                rec = dict(w=c['w'], h=c['h'], keys=keys, fmt=c['fmt'], data=b, c=c, file=rel, name=name)
                by_bank[(bank, name)].append(rec)
                by_name[name].append(rec)
    log('Xbox: %d texture chunks indexed' % nchunks)
    return by_bank, by_name


def _shrink(img, w, h):
    fy, fx = img.shape[0] // h, img.shape[1] // w
    if fy < 1 or fx < 1 or img.shape[0] != h * fy or img.shape[1] != w * fx:
        return None
    return img.reshape(h, fy, w, fx, -1).astype(np.float32).mean(axis=(1, 3))


_decoded = {}


def picture_diff(g, x):
    """mean RGB difference between a GameCube record and an Xbox record (scaled to the smaller), or None"""
    key = id(g['data'])
    if key not in _decoded:
        _decoded[key] = texcodec.gc_decode(g['data'], g['c'])
    a = _decoded[key]
    b = texcodec.xb_decode(x['data'], x['c'])
    if a is None or b is None:
        return None
    w, h = min(g['w'], x['w']), min(g['h'], x['h'])
    a, b = _shrink(a, w, h), _shrink(b, w, h)
    if a is None or b is None:
        return None
    return float(np.abs(a[..., :3] - b[..., :3]).mean())


def pack_pngs(pack):
    """yield (relative name, w, h, hash, tlut hash, reader) for every Dolphin PNG"""
    if zipfile.is_zipfile(pack):
        z = zipfile.ZipFile(pack)
        for n in z.namelist():
            m = PNG_RE.search(n)
            if m and '__MACOSX' not in n:
                yield n, int(m.group(1)), int(m.group(2)), m.group(3).lower(), (m.group(4) or '').lower() or None, \
                    (lambda n=n: z.read(n))
    else:
        for root, _, files in os.walk(pack):
            for f in files:
                m = PNG_RE.search(f)
                if m:
                    p = os.path.join(root, f)
                    yield os.path.relpath(p, pack).replace('\\', '/'), int(m.group(1)), int(m.group(2)), \
                        m.group(3).lower(), (m.group(4) or '').lower() or None, (lambda p=p: open(p, 'rb').read())


def group_of(rel):
    """the pack folder an image sits in, without the pack's own top folder (e.g. 'Teams/TOR')"""
    parts = rel.replace('\\', '/').split('/')[:-1]
    if len(parts) > 1:
        parts = parts[1:]
    return '/'.join(parts) or '(top)'


def import_pack(gc, xbox, pack, mod, include_ice=False, log=print):
    root = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ['LOCALAPPDATA']), 'NHLHitz2003', 'mods', mod)
    dest = os.path.join(root, 'textures')
    orig_dir = os.path.join(root, 'studio', 'orig')
    os.makedirs(dest, exist_ok=True)
    os.makedirs(orig_dir, exist_ok=True)
    for d in (dest, os.path.join(dest, '.off')):    # the previous import's files, live or switched off
        for f in (os.listdir(d) if os.path.isdir(d) else []):
            if re.match(r'^[0-9A-F]{16}_.*\.png$', f) or f == 'manifest.json':
                os.remove(os.path.join(d, f))
    gci = gc_index(gc, log)
    by_bank, by_name = xbox_index(xbox, log)
    stats = collections.Counter()
    written = set()
    manifest = []
    for rel, w, h, hsh, tlut, read in pack_pngs(pack):
        stats['pngs'] += 1
        entry = dict(png=rel, group=group_of(rel), w=w, h=h, files=[], status='', name='', targets=[])
        manifest.append(entry)
        hits = gci.get(hsh, [])
        if tlut:
            exact = [r for r in hits if r['tlut'] == tlut]
            hits = exact or hits
        if not hits:
            entry['status'] = 'unmatched'
            stats['no GameCube texture with that hash'] += 1
            continue
        entry['name'] = hits[0]['name']
        if not include_ice and all(r['name'].startswith('ice_') for r in hits):
            entry['status'] = 'skipped-ice'
            stats['skipped: rink ice marking (--include-ice to keep)'] += 1
            continue
        keys = {}
        rejected = 0
        for g in hits:
            recs = [r for r in by_bank.get((g['bank'], g['name']), []) if r['w'] % g['w'] == 0 and r['h'] % g['h'] == 0
                    and r['w'] // g['w'] == r['h'] // g['h']]
            if not recs and not g['name'].startswith('#'):
                recs = [r for r in by_name.get(g['name'], []) if (r['w'], r['h']) == (g['w'], g['h'])]
            for r in recs:
                d = picture_diff(g, r)
                if d is not None and d < MAX_DIFF:
                    for k in r['keys']:
                        keys[k] = r
                    entry['targets'].append(dict(file=r['file'], name=r['name'], w=r['w'], h=r['h'],
                                                 fmt=r['fmt'], diff=round(d, 1), start=r['c'].get('src_start')))
                else:
                    rejected += 1
        if not keys:
            entry['status'] = 'rejected' if rejected else 'no-xbox-texture'
            stats['rejected: Xbox texture of that name differs' if rejected else 'no Xbox texture of that name and size'] += 1
            continue
        data = read()
        nm = hits[0]['name']
        safe = re.sub(r'[^A-Za-z0-9_.#-]', '_', os.path.splitext(nm)[0]).replace('#', 'j')[:40]
        for key in keys:
            fn = '%016X_%s.png' % (key, safe)
            out = os.path.join(dest, fn)
            if out not in written:
                with open(out, 'wb') as fh:
                    fh.write(data)
                written.add(out)
            entry['files'].append(fn)
        entry['status'] = 'mapped'
        first = next(iter(keys.values()))
        entry['orig'] = '%016X.png' % first['keys'][0]
        op = os.path.join(orig_dir, entry['orig'])
        if not os.path.exists(op):
            img = texcodec.xb_decode(first['data'], first['c'])
            if img is not None:
                Image.fromarray(np.ascontiguousarray(img)).save(op)
        stats['mapped'] += 1
    with open(os.path.join(dest, 'manifest.json'), 'w') as fh:
        json.dump({'pack': os.path.abspath(pack), 'images': manifest}, fh, indent=1)
    for k, v in stats.most_common():
        log('  %-40s %d' % (k, v))
    log('%d replacement file(s) in %s' % (len(written), dest))
    return stats


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gc', required=True)
    ap.add_argument('--xbox', required=True)
    ap.add_argument('--pack', required=True)
    ap.add_argument('--mod', required=True)
    ap.add_argument('--include-ice', action='store_true',
                    help='also replace rink ice markings (the Legacy pack re-saved ones show a faint square)')
    a = ap.parse_args()
    import_pack(a.gc, a.xbox, a.pack, a.mod, a.include_ice)


if __name__ == '__main__':
    main()
