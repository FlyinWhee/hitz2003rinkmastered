"""Player heads and faces (docs/MOD_FORMATS.md "Heads and faces").

The game keys a player's head model (`Heads/Heads.cmn`, an LZSS-packed `ksPX` chunk) and face texture
(`Heads/FacesComp.cmn`, a stored 512x512 DXT1 `gmIX` chunk) by his name key (`hitzdata.name_key`). Every
head has the same 546 vertices, triangles and uvs; only the positions differ.

First step (2026-12-14): a mod's player borrows a game player's head and face. `borrow` writes the mod's
own `Heads/Heads.cmn` and `Heads/FacesComp.cmn` (the game's entries, then one more per borrowing player),
which the game reads in place of the disc's (the mod folder overlays the game's files).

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


def borrow(mod, pairs):
    """pairs: {"First Last" of the mod's player: "First Last" of a game player}. Writes the mod's two bundles
    (from the disc's every time, so the call lists every borrowing player). Returns the keys added."""
    hd = open(os.path.join(HEADS, 'Heads.cmn'), 'rb').read()
    fd = open(os.path.join(HEADS, 'FacesComp.cmn'), 'rb').read()
    heads, faces = raw_entries(hd), raw_entries(fd)
    hk, fk = {e[0]: e for e in heads}, {e[0]: e for e in faces}
    added = []
    for player, donor in pairs.items():
        new, src = hitzdata.name_key(*_split(player)), hitzdata.name_key(*_split(donor))
        if src not in hk or src not in fk:
            raise ValueError('%s has no head or no face in the game' % donor)
        if new in hk or new in fk:
            raise ValueError('%s already has a head in the game' % player)
        heads.append((new,) + hk[src][1:])
        faces.append((new,) + fk[src][1:])
        hk[new], fk[new] = heads[-1], faces[-1]
        added.append(new)
    d = os.path.join(hitzdata.MODS, mod, 'Heads')
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, 'Heads.cmn'), 'wb').write(write_bundle(heads, HEAD_ALIGN))
    open(os.path.join(d, 'FacesComp.cmn'), 'wb').write(write_bundle(faces))
    return added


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
