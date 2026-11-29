"""Infer how a GameCube NHL Hitz 2003 database file differs in byte order from the Xbox one.

The two consoles share the front-end databases (FE/*.db): same record sizes, same field
offsets, same values -- but the GameCube (PowerPC) stores multi-byte numbers big-endian and the
Xbox little-endian. A mod made for the GameCube therefore cannot be copied over as is; every
16- and 32-bit field has to be byte-swapped while byte fields and text stay as they are.

No published layout exists, so this infers one: for a candidate record size it compares, at
each field offset, the distribution of values in the Xbox original with the distribution in the
GameCube file read three ways (unchanged, 16-bit swapped, 32-bit swapped). The reading whose
values look like the Xbox ones wins. It works even when the mod changed every record (new
rosters), because ratings, ages and IDs stay in the same ranges.

    python gc_db_layout.py <xbox.db> <gamecube.db> [record_size]

prints the chosen record size and a per-offset map: '.' byte, 'h' 16-bit swap, 'w' 32-bit swap.
"""
import collections
import struct
import sys


def columns(buf, rs, off, fmt, size):
    n = len(buf) // rs
    return [struct.unpack_from(fmt, buf, r * rs + off)[0] for r in range(n) if r * rs + off + size <= len(buf)]


def likeness(a, b):
    """overlap of two value distributions, 0..1"""
    if not a or not b:
        return 0.0
    ca, cb = collections.Counter(a), collections.Counter(b)
    return sum(min(ca[v], cb[v]) for v in ca) / max(len(a), len(b))


def layout(xb, gc, rs):
    """per-offset decisions for record size rs: list of ('.'|'h'|'w', confidence)"""
    out = ['.'] * rs
    conf = [0.0] * rs
    off = 0
    while off < rs:
        best = ('.', 0.0, 1)
        if off % 4 == 0 and off + 4 <= rs:
            x = columns(xb, rs, off, '<I', 4)
            same = likeness(x, columns(gc, rs, off, '<I', 4))
            w = likeness(x, columns(gc, rs, off, '>I', 4))
            h = likeness(x, [((v & 0xFFFF) << 16 | v >> 16) for v in columns(gc, rs, off, '>I', 4)])
            if w > same + 0.05 and w >= h:
                best = ('w', w - same, 4)
        if best[0] == '.' and off % 2 == 0 and off + 2 <= rs:
            x = columns(xb, rs, off, '<H', 2)
            same = likeness(x, columns(gc, rs, off, '<H', 2))
            h = likeness(x, columns(gc, rs, off, '>H', 2))
            if h > same + 0.05:
                best = ('h', h - same, 2)
        for k in range(best[2]):
            out[off + k] = best[0] if k == 0 else '-'
            conf[off + k] = best[1]
        off += best[2]
    return out, conf


def best_record_size(xb, gc, sizes):
    """record size whose layout makes the swapped GameCube data look most like the Xbox data"""
    best = None
    for rs in sizes:
        if len(xb) % rs:
            continue
        lay, _ = layout(xb, gc, rs)
        conv = convert(gc, rs, lay)
        score = likeness_bytes(xb, conv, rs)
        if best is None or score > best[0] + 1e-9:
            best = (score, rs, lay)
    return best


def likeness_bytes(xb, conv, rs):
    n = len(xb) // rs
    tot = 0.0
    for off in range(rs):
        tot += likeness([xb[r * rs + off] for r in range(n)], [conv[r * rs + off] for r in range(n)])
    return tot / rs


def convert(gc, rs, lay):
    out = bytearray(gc)
    for base in range(0, len(gc) - rs + 1, rs):
        for off, k in enumerate(lay):
            if k == 'h':
                out[base + off:base + off + 2] = gc[base + off:base + off + 2][::-1]
            elif k == 'w':
                out[base + off:base + off + 4] = gc[base + off:base + off + 4][::-1]
    return out


if __name__ == '__main__':
    xb = open(sys.argv[1], 'rb').read()
    gc = open(sys.argv[2], 'rb').read()
    if len(sys.argv) > 3:
        sizes = [int(sys.argv[3])]
    else:
        sizes = [d for d in range(2, min(len(xb), 4096) + 1) if len(xb) % d == 0 and d % 2 == 0]
    score, rs, lay = best_record_size(xb, gc, sizes)
    print('record size %d (%d records), byte likeness after conversion %.3f' % (rs, len(xb) // rs, score))
    print(''.join(lay))
