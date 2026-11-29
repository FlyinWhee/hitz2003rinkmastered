"""Import a GameCube Dolphin texture pack (e.g. the NHL Hitz Legacy GN3E5D pack) into a recomp mod.

Dolphin names a replacement after the GameCube texture it replaces: tex1_<w>x<h>[_m]_<hash>[_<tlut
hash>]_<format>.png, where <hash> is XXH64 of the texture's level-0 data in GameCube format. The
recomp sees Xbox textures, so the link is made through the original disc files:

  1. GameCube disc (.iso/.ciso): every texture chunk ('DImg') -> its Dolphin hash, and its bank
     file and original name (e.g. Stadium/ana.dtp, board_adcool.tga).
  2. Xbox disc (the extracted folder): the texture chunk ('XImg') with the same bank and name
     (falling back to the name, with the same size) -> its key, XXH3 of the level-0 bytes the game
     uploads (the renderer computes the same key at run time, mod_tex_key in backend_d3d11.c).
  3. The pack's PNG is copied to mods/<name>/textures/<KEY>_<original name>.png.

Every pairing is verified: the GameCube original and the Xbox texture it maps to must decode to
the same picture (DXT1/CMPR for now). Same-named textures with different content -- an arena's
own faceoff circles, say -- are rejected instead of spreading to every arena.
Nothing from either disc is copied; only the pack's own images are.

    python gc_textures.py --gc <GameCube image> --xbox <extracted Xbox folder> --pack <pack .zip
                          or folder> --mod <mod name>
"""
import argparse
import collections
import os
import re
import sys
import zipfile

import xxhash

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gcdisc import Disc            # noqa: E402
from img_chunks import chunks      # noqa: E402
import numpy as np                 # noqa: E402
from texdecode import cmpr, dxt1   # noqa: E402

SKIP_EXT = {'.avi', '.jbc', '.dat', '.hdr', '.sfx', '.txt', '.db', '.cty', '.elf', '.dol_', '.bin'}
PNG_RE = re.compile(r'tex1_(\d+)x(\d+)(?:_m)?_([0-9a-f]{16})(?:_[0-9a-f]{16})?_(\d+)\.png$', re.I)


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
    return 0


def bank_key(path):
    return os.path.splitext(path.replace('\\', '/'))[0].lower()


def gc_index(gc_path):
    """{dolphin hash: [(bank, name, w, h)]} -- several candidate data positions per chunk"""
    disc = Disc(gc_path)
    out = collections.defaultdict(list)
    nchunks = 0
    for path, off, size in disc.files():
        if os.path.splitext(path)[1].lower() in SKIP_EXT or size < 64:
            continue
        buf = disc.read(off, size)
        for c in chunks(buf):
            n = level0_size(c['fmt'], c['w'], c['h'])
            if not n:
                continue
            nchunks += 1
            cands = {c['end'] - n, c['hdr_end'] + 8, c['hdr_end'] + 4, c['hdr_end']}
            for start in cands:
                if c['hdr_end'] <= start and start + n <= c['end']:
                    hsh = xxhash.xxh64(buf[start:start + n]).hexdigest()
                    out[hsh].append((bank_key(path), c['name'].lower(), c['w'], c['h'], c['fmt'], bytes(buf[start:start + n])))
    print('GameCube: %d texture chunks indexed' % nchunks)
    return out


def xbox_index(xbox_dir):
    """{(bank, name): [(w, h, key)]} and {name: [(w, h, key)]}"""
    by_bank = collections.defaultdict(list)
    by_name = collections.defaultdict(list)
    nchunks = 0
    for root, _, files in os.walk(xbox_dir):
        for f in files:
            if os.path.splitext(f)[1].lower() in SKIP_EXT | {'.xbe'}:
                continue
            full = os.path.join(root, f)
            buf = open(full, 'rb').read()
            rel = os.path.relpath(full, xbox_dir)
            for c in chunks(buf):
                n = level0_size(c['fmt'], c['w'], c['h'])
                start = c['hdr_end'] + 4
                if not n or start + n > c['end']:
                    continue
                nchunks += 1
                key = xxhash.xxh3_64(buf[start:start + n]).intdigest()
                rec = (c['w'], c['h'], key, c['fmt'], bytes(buf[start:start + n]))
                by_bank[(bank_key(rel), c['name'].lower())].append(rec)
                by_name[c['name'].lower()].append(rec)
    print('Xbox: %d texture chunks indexed' % nchunks)
    return by_bank, by_name


_decoded = {}


def same_picture(gfmt, gdata, xfmt, xdata, w, h):
    """True when the GameCube and Xbox originals decode to the same picture (DXT1/CMPR only)"""
    if not (gfmt.upper().startswith('DXT1') and xfmt.upper().startswith('DXT1')):
        return False
    if gdata not in _decoded:
        _decoded[gdata] = cmpr(gdata, w, h).astype(np.int16)
    a = _decoded[gdata]
    b = dxt1(xdata, w, h).astype(np.int16)
    return float(np.abs(a - b).mean()) < 2.0


def pack_pngs(pack):
    """yield (relative name, w, h, hash, reader) for every Dolphin PNG"""
    if zipfile.is_zipfile(pack):
        z = zipfile.ZipFile(pack)
        for n in z.namelist():
            m = PNG_RE.search(n)
            if m and '__MACOSX' not in n:
                yield n, int(m.group(1)), int(m.group(2)), m.group(3).lower(), (lambda n=n: z.read(n))
    else:
        for root, _, files in os.walk(pack):
            for f in files:
                m = PNG_RE.search(f)
                if m:
                    p = os.path.join(root, f)
                    yield p, int(m.group(1)), int(m.group(2)), m.group(3).lower(), (lambda p=p: open(p, 'rb').read())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gc', required=True)
    ap.add_argument('--xbox', required=True)
    ap.add_argument('--pack', required=True)
    ap.add_argument('--mod', required=True)
    ap.add_argument('--include-ice', action='store_true',
                    help='also replace rink ice markings (the Legacy pack re-saved ones show a faint square)')
    a = ap.parse_args()
    dest = os.path.join(os.environ['LOCALAPPDATA'], 'NHLHitz2003', 'mods', a.mod, 'textures')
    os.makedirs(dest, exist_ok=True)

    gc = gc_index(a.gc)
    by_bank, by_name = xbox_index(a.xbox)
    stats = collections.Counter()
    written = set()
    for rel, w, h, hsh, read in pack_pngs(a.pack):
        stats['pngs'] += 1
        hits = gc.get(hsh)
        if hits and not a.include_ice and all(h[1].startswith('ice_') for h in hits):
            stats['skipped: rink ice marking (--include-ice to keep)'] += 1
            continue
        if not hits:
            stats['no GameCube texture with that hash'] += 1
            continue
        keys = set()
        rejected = 0
        for bank, name, gw, gh, gfmt, gdata in hits:
            recs = [r for r in by_bank.get((bank, name), []) if (r[0], r[1]) == (gw, gh)]
            if not recs:
                recs = [r for r in by_name.get(name, []) if (r[0], r[1]) == (gw, gh)]
            for r in recs:
                if same_picture(gfmt, gdata, r[3], r[4], gw, gh):
                    keys.add(r[2])
                else:
                    rejected += 1
            names = name
        if rejected and not keys:
            stats['rejected: Xbox texture of that name differs'] += 1
            continue
        if not keys:
            stats['no Xbox texture of that name and size'] += 1
            continue
        data = read()
        safe = re.sub(r'[^A-Za-z0-9_.-]', '_', os.path.splitext(names)[0])[:40]
        for key in keys:
            out = os.path.join(dest, '%016X_%s.png' % (key, safe))
            if out not in written:
                with open(out, 'wb') as fh:
                    fh.write(data)
                written.add(out)
        stats['mapped'] += 1
    for k, v in stats.most_common():
        print('  %-40s %d' % (k, v))
    print('%d replacement file(s) in %s' % (len(written), dest))


if __name__ == '__main__':
    main()
