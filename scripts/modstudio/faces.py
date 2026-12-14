"""Player heads and faces (docs/MOD_FORMATS.md "Heads and faces").

The game keys a player's head model (`Heads/Heads.cmn`, an LZSS-packed `ksPX` chunk) and face texture
(`Heads/FacesComp.cmn`, a stored 512x512 DXT1 `gmIX` chunk) by his name key (`hitzdata.name_key`). Every
head has the same 546 vertices, triangles and uvs; only the positions differ.

A mod has its own `Heads/Heads.cmn` and `Heads/FacesComp.cmn` (the game's entries, then one more per
player given a head), which the game reads in place of the disc's (the mod folder overlays the game's
files). `borrow` gives a player a game player's head and face; `add` takes made ones (facegen.py).

    python faces.py borrow <mod> "First Last=Donor First Last" ...
    python faces.py list [text]            the game's heads (those with a face), by name
"""
import os
import struct
import sys

import hitzdata

HEADS = os.path.normpath(os.path.join(hitzdata.XBOX_FE, '..', 'Heads'))
HEAD_ALIGN = 0x1000                       # Heads.cmn's entries start on 4 KB (FacesComp.cmn's are packed tight)


def read_index(d):
    """[(key, offset, unpacked size, packed size)] of an RLTE bundle"""
    n = struct.unpack_from('<I', d, 8)[0]
    return [struct.unpack_from('<4I', d, 0x20 + 16 * i) for i in range(n)]


def raw_entries(d):
    """[(key, unpacked size, packed size, the entry's bytes as stored)]"""
    return [(k, u, p, d[o:o + (p or u)]) for k, o, u, p in read_index(d)]


def write_bundle(entries, align=1):
    """[(key, unpacked size, packed size, bytes)] -> an RLTE bundle, in the order given"""
    head = 0x20 + 16 * len(entries)
    head += -head % align
    index, body, off = b'', bytearray(), head
    for k, u, p, raw in entries:
        index += struct.pack('<4I', k, off, u, p)
        body += raw + b'\0' * (-len(raw) % align)
        off = head + len(body)
    out = b'RLTE' + struct.pack('<II', head - 8, len(entries)) + b'\0' * 20 + index
    return out + b'\0' * (head - len(out)) + bytes(body)


def head_names():
    """{name as the model chunk spells it ("AdamOates"): key} of the game's heads that also have a face"""
    import lzss
    hd = open(os.path.join(HEADS, 'Heads.cmn'), 'rb').read()
    faces = {e[0] for e in read_index(open(os.path.join(HEADS, 'FacesComp.cmn'), 'rb').read())}
    out = {}
    for k, o, u, p in read_index(hd):
        if k not in faces:
            continue
        b = lzss.decompress(hd[o:o + p], 0x60) if p else hd[o:o + 0x60]
        if bytes(b[:4]) == b'ksPX':
            out[bytes(b[0x18:0x58]).split(b'\0')[0].decode('latin-1')] = k
    return out


def _split(name):
    first, _, last = name.strip().partition(' ')
    return first, last


def _bundles(mod):
    """the mod's two bundles as entry lists (the disc's when the mod has none yet), and where they go"""
    d = os.path.join(hitzdata.MODS, mod, 'Heads')
    out = []
    for name in ('Heads.cmn', 'FacesComp.cmn'):
        p = os.path.join(d, name)
        out.append(raw_entries(open(p if os.path.exists(p) else os.path.join(HEADS, name), 'rb').read()))
    return d, out[0], out[1]


def _put(entries, e):
    for i, x in enumerate(entries):
        if x[0] == e[0]:
            entries[i] = e
            return
    entries.append(e)


def _write(d, heads, faces_):
    os.makedirs(d, exist_ok=True)
    for name, data in (('Heads.cmn', write_bundle(heads, HEAD_ALIGN)), ('FacesComp.cmn', write_bundle(faces_))):
        with open(os.path.join(d, name + '.tmp'), 'wb') as fh:
            fh.write(data)
        os.replace(os.path.join(d, name + '.tmp'), os.path.join(d, name))


def borrow(mod, pairs):
    """pairs: {"First Last" of the mod's player: "First Last" of a game player}: the player gets that
    player's head and face (the mod's other heads are kept). Returns the keys set."""
    d, heads, faces_ = _bundles(mod)
    hk = {e[0]: e for e in raw_entries(open(os.path.join(HEADS, 'Heads.cmn'), 'rb').read())}
    fk = {e[0]: e for e in raw_entries(open(os.path.join(HEADS, 'FacesComp.cmn'), 'rb').read())}
    added = []
    for player, donor in pairs.items():
        new, src = hitzdata.name_key(*_split(player)), hitzdata.name_key(*_split(donor))
        if src not in hk or src not in fk:
            raise ValueError('%s has no head or no face in the game' % donor)
        if new in hk or new in fk:
            raise ValueError('%s already has a head in the game' % player)
        _put(heads, (new,) + hk[src][1:])
        _put(faces_, (new,) + fk[src][1:])
        added.append(new)
    _write(d, heads, faces_)
    return added


def add(mod, made):
    """made: {name key: (head model chunk, face texture chunk)}, both whole and unpacked (facegen.py makes
    them). The head is LZSS-packed as the game's are; the face stored."""
    import lzss
    d, heads, faces_ = _bundles(mod)
    for key, (head, face) in made.items():
        packed = bytes(lzss.compress(head))
        _put(heads, (key, len(head), len(packed), packed))
        _put(faces_, (key, len(face), 0, face))
    _write(d, heads, faces_)


def remove(mod, keys):
    """the players' own heads and faces leave the mod's bundles (the game's own players keep the disc's)"""
    d, heads, faces_ = _bundles(mod)
    disc_h = {e[0]: e for e in raw_entries(open(os.path.join(HEADS, 'Heads.cmn'), 'rb').read())}
    disc_f = {e[0]: e for e in raw_entries(open(os.path.join(HEADS, 'FacesComp.cmn'), 'rb').read())}
    keys = set(keys)
    heads = [disc_h[e[0]] if e[0] in keys else e for e in heads if e[0] not in keys or e[0] in disc_h]
    faces_ = [disc_f[e[0]] if e[0] in keys else e for e in faces_ if e[0] not in keys or e[0] in disc_f]
    _write(d, heads, faces_)


def _entry(mod, name, key):
    """the entry `key` of the mod's bundle `name` (the disc's when the mod has none), unpacked, or None"""
    p = os.path.join(hitzdata.MODS, mod, 'Heads', name) if mod else ''
    with open(p if mod and os.path.exists(p) else os.path.join(HEADS, name), 'rb') as fh:
        n = struct.unpack_from('<I', fh.read(12), 8)[0]
        fh.seek(0x20)
        idx = fh.read(16 * n)
        for i in range(n):
            k, o, u, pk = struct.unpack_from('<4I', idx, 16 * i)
            if k == key:
                fh.seek(o)
                raw = fh.read(pk or u)
                if pk:
                    import lzss
                    raw = bytes(lzss.decompress(raw, u))
                return raw
    return None


def head_model(mod, first, last):
    """the player's own head for the Studio's 3D view: {positions, uvs, parts: {pface, phair}}, or None when
    the game has none under his name (he then wears the shared head)"""
    import facegen
    import numpy as np
    b = _entry(mod, 'Heads.cmn', hitzdata.name_key(first, last))
    if not b or b[:4] != b'ksPX':
        return None
    a = 0x18 + struct.unpack_from('<I', b, 0x14)[0]
    n = (struct.unpack_from('<I', b, 4)[0] + 8 - a) // facegen.VSTRIDE
    v = np.frombuffer(b, np.uint8, n * facegen.VSTRIDE, a).reshape(n, facegen.VSTRIDE)
    parts = facegen.Game.parts(b, n)
    return {'positions': v[:, :12].copy().view('<f4').round(5).tolist(), 'uvs': v[:, 28:36].copy().view('<f4').round(5).tolist(),
            'parts': {k: parts[k] for k in ('pface', 'phair') if k in parts}}


def face_png(mod, first='', last='', key=None):
    """PNG bytes of the player's face texture (by name, or name key), or None"""
    import io
    import facegen
    from PIL import Image
    b = _entry(mod, 'FacesComp.cmn', hitzdata.name_key(first, last) if key is None else key)
    if not b or b[:4] != b'gmIX':
        return None
    w, h = struct.unpack_from('<II', b, 0x10)
    out = io.BytesIO()
    Image.fromarray(facegen._dxt1_decode(b[0x20:0x20 + w * h // 2], w, h), 'RGB').save(out, 'PNG')
    return out.getvalue()


if __name__ == '__main__':
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods'))
    if len(sys.argv) >= 4 and sys.argv[1] == 'borrow':
        got = borrow(sys.argv[2], dict(a.split('=', 1) for a in sys.argv[3:]))
        print('%d players given a head and a face in mod %s' % (len(got), sys.argv[2]))
    elif len(sys.argv) >= 2 and sys.argv[1] == 'list':
        want = sys.argv[2].lower() if len(sys.argv) > 2 else ''
        print('\n'.join(n for n in sorted(head_names()) if want in n.lower()))
    else:
        print(__doc__)
