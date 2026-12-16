"""The Steam library artwork, finished on the player's PC.

The app ships only the project's own pictures (tool/art/steamart: a drawn rink, the RINKMASTERED tab). The HITZ
logo is read from the game files the player imported from their disc (TITLE_SCREEN.tga, the title screen's
logo), enlarged, given the tab, and laid over the rink. Plain Python: the app carries no image library.

Without a readable logo the pictures carry the tab alone, so the shortcut is never left bare.
"""
import struct
import zlib
from pathlib import Path

LOCKUP = (1000, 541)                # logo + tab: the whole canvas
LOGO_H = 469                        # the logo fills its top: the puck's rim ends where the locked V1's does
TITLE_LOGO = 0x658D8E60             # TITLE_SCREEN.tga in Fe/asynch.cmn (its name's hash)
PLACES = {                          # picture: (background, lockup width, centre x, centre y)
    'capsule.png': ('capsule_bg.png', 560, 300, 255),
    'header.png': ('header_bg.png', 640, 460, 212),
}


# ---------------------------------------------------------------- pictures: (width, height, rows of RGBA bytes)
def read_png(path):
    """an 8-bit RGB or RGBA PNG, not interlaced (ours)"""
    b = Path(path).read_bytes()
    i, idat = 8, []
    while i < len(b):
        n, t = struct.unpack_from('>I4s', b, i)
        if t == b'IHDR':
            w, h, depth, kind, _, _, lace = struct.unpack_from('>IIBBBBB', b, i + 8)
            if depth != 8 or kind not in (2, 6) or lace:
                raise ValueError('unsupported PNG: %s' % path)
        elif t == b'IDAT':
            idat.append(b[i + 8:i + 8 + n])
        i += 12 + n
    raw = zlib.decompress(b''.join(idat))
    c = 4 if kind == 6 else 3
    stride = w * c
    prev, rows = bytearray(stride), []
    for y in range(h):
        f = raw[y * (stride + 1)]
        r = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if f == 1:
            for k in range(c, stride):
                r[k] = (r[k] + r[k - c]) & 255
        elif f == 2:
            r = bytearray([(p + q) & 255 for p, q in zip(r, prev)])
        elif f == 3:
            for k in range(stride):
                r[k] = (r[k] + (((r[k - c] if k >= c else 0) + prev[k]) >> 1)) & 255
        elif f == 4:
            for k in range(stride):
                a, u, ul = (r[k - c], prev[k], prev[k - c]) if k >= c else (0, prev[k], 0)
                pa, pb, pc = abs(u - ul), abs(a - ul), abs(a + u - 2 * ul)
                r[k] = (r[k] + (a if pa <= pb and pa <= pc else u if pb <= pc else ul)) & 255
        prev = r
        if c == 3:
            q = bytearray(b'\xff') * (w * 4)
            q[0::4], q[1::4], q[2::4] = r[0::3], r[1::3], r[2::3]
            r = q
        rows.append(r)
    return w, h, rows


def write_png(path, im, alpha=True):
    w, h, rows = im
    raw = bytearray()
    c = 4 if alpha else 3
    for r in rows:
        if not alpha:
            q = bytearray(w * 3)
            q[0::3], q[1::3], q[2::3] = r[0::4], r[1::4], r[2::4]
            r = q
        raw.append(1)
        raw += r[:c] + bytes([(a - b) & 255 for a, b in zip(r[c:], r)])

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6 if alpha else 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b''))


# ---------------------------------------------------------------- the game's logo
def _dxt3(d, w, h):
    rows = [bytearray(w * 4) for _ in range(h)]
    i = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            al, c0, c1, ix = struct.unpack_from('<QHHI', d, i)
            i += 16
            p = [((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31) for c in (c0, c1)]
            p += [tuple((2 * a + b) // 3 for a, b in zip(*p)), tuple((a + 2 * b) // 3 for a, b in zip(*p))]
            for k in range(16):
                o = (bx + (k & 3)) * 4
                rows[by + (k >> 2)][o:o + 4] = bytes(p[(ix >> (2 * k)) & 3] + (((al >> (4 * k)) & 15) * 17,))
    return w, h, rows


def game_logo(game_files):
    """the title screen's logo from the imported game files, cut to its edges"""
    f = next(p for p in Path(game_files).glob('[Ff][Ee]/*') if p.name.lower() == 'asynch.cmn')
    with open(f, 'rb') as fh:
        fh.seek(8)
        n, = struct.unpack('<I', fh.read(4))
        if not 0 < n < 100000:
            raise ValueError('not a bundle: %s' % f)
        fh.seek(0x20)
        table = fh.read(16 * n)
        e = next(e for e in struct.iter_unpack('<4I', table) if e[0] == TITLE_LOGO)
        if e[3]:
            raise ValueError('the logo is packed in this copy')
        fh.seek(e[1])
        d = fh.read(e[2])
    at = d.index(b'gmIX')
    size, nlen = struct.unpack_from('<II', d, at + 4)
    q = at + 12 + nlen
    _, w, h = struct.unpack_from('<III', d, q)
    if d[q + 12:q + 16] != b'3TXD' or (w, h) != (256, 256):
        raise ValueError('unexpected logo picture')
    w, h, rows = _dxt3(d[q + 20:q + 20 + w * h], w, h)
    ys = [y for y in range(h) if max(rows[y][3::4]) > 127]
    xs = [x for x in range(w) if max(rows[y][x * 4 + 3] for y in ys) > 127]
    x0, x1 = xs[0], xs[-1] + 1
    return x1 - x0, len(range(ys[0], ys[-1] + 1)), [rows[y][x0 * 4:x1 * 4] for y in range(ys[0], ys[-1] + 1)]


# ---------------------------------------------------------------- scaling and laying over
def _weights(src, dst):
    """for each output pixel: (first input, weights): Catmull-Rom, widened when shrinking"""
    k = src / dst
    f = max(1.0, k)
    out = []
    for i in range(dst):
        c = (i + .5) * k - .5
        a = int(c - 2 * f) + 1 if c >= 2 * f else 0
        z = min(src - 1, int(c + 2 * f))
        ws = []
        for j in range(a, z + 1):
            t = abs(j - c) / f
            ws.append(1.5 * t ** 3 - 2.5 * t * t + 1 if t < 1 else -.5 * t ** 3 + 2.5 * t * t - 4 * t + 2 if t < 2 else 0.0)
        s = sum(ws)
        out.append((a, [v / s for v in ws]))
    return out


def resize(im, dw, dh):
    """four planes of floats per row (premultiplied), [plane][y][x], 0..255"""
    w, h, rows = im
    wx, wy = _weights(w, dw), _weights(h, dh)
    planes = []
    for c in range(4):
        mid = []
        for r in rows:
            a = r[3::4]
            v = a if c == 3 else [p * q / 255 for p, q in zip(r[c::4], a)]
            mid.append([sum(map(float.__mul__, ws, map(float, v[s:s + len(ws)]))) for s, ws in wx])
        out = []
        for s, ws in wy:
            acc = [0.0] * dw
            for j, k in enumerate(ws):
                if k:
                    acc = [p + q * k for p, q in zip(acc, mid[s + j])]
            out.append(acc)
        planes.append(out)
    return planes


def crisp(planes, gain):
    """the enlarged logo's soft edges steeper (its art is flat shapes): away from the local mean, inside the
    local range, so no halos; done on each plane"""
    res = []
    for pl in planes:
        h, w = len(pl), len(pl[0])
        out = []
        for y in range(h):
            rows = [pl[max(0, y - 3)], pl[max(0, y - 1)], pl[y], pl[min(h - 1, y + 1)], pl[min(h - 1, y + 3)]]
            hi = [max(t) for t in zip(*rows)]
            lo = [min(t) for t in zip(*rows)]
            e = 4
            hi = [hi[0]] * e + hi + [hi[-1]] * e
            lo = [lo[0]] * e + lo + [lo[-1]] * e
            hi = [max(t) for t in zip(hi, hi[2:], hi[4:], hi[6:], hi[8:])]
            lo = [min(t) for t in zip(lo, lo[2:], lo[4:], lo[6:], lo[8:])]
            out.append([max(a, min(b, (a + b) / 2 + (v - (a + b) / 2) * gain)) for v, a, b in zip(pl[y], lo, hi)])
        res.append(out)
    return res


def _over(a, b):
    """picture a over picture b, the same size (rows of RGBA bytes)"""
    rows = []
    for p, q in zip(a[2], b[2]):
        out = bytearray(q)
        for o in range(0, len(p), 4):
            t = p[o + 3]
            if not t:
                continue
            u = q[o + 3]
            if t == 255 or not u:
                out[o:o + 4] = p[o:o + 4]
                continue
            k = u * (255 - t) / 255
            n = t + k
            for c in range(o, o + 3):
                out[c] = int((p[c] * t + q[c] * k) / n + .5)
            out[o + 3] = int(n + .5)
        rows.append(out)
    return a[0], a[1], rows


def lockup(art, logo):
    """lockup V1: the tab under the logo's 20 03 band, its letters crossing the puck, on the LOCKUP canvas"""
    back, front = read_png(Path(art) / 'tab_back.png'), read_png(Path(art) / 'tab_front.png')
    if logo is None:
        return _over(front, back)
    w, h = LOCKUP
    r, g, b, a = crisp(resize(logo, w, LOGO_H), 1.8)
    rows = []
    for y in range(h):
        out = bytearray(w * 4)
        if y < LOGO_H:
            for x, v in enumerate(a[y]):
                if v >= 1:
                    v = min(255.0, v)
                    out[x * 4:x * 4 + 4] = bytes([min(255, max(0, int(p[y][x] * 255 / v + .5))) for p in (r, g, b)] + [int(v + .5)])
        rows.append(out)
    return _over(front, _over((w, h, rows), back))


def trim(im):
    w, h, rows = im
    ys = [y for y in range(h) if max(rows[y][3::4]) > 8]
    xs = [x for x in range(w) if max(r[x * 4 + 3] for r in rows) > 8]
    a, z = xs[0], xs[-1] + 1
    return z - a, ys[-1] + 1 - ys[0], [r[a * 4:z * 4] for r in rows[ys[0]:ys[-1] + 1]]


def _blur(row, r):
    """a running mean of 2 r + 1 values, three times: close to a gaussian"""
    for _ in range(3):
        n = 2 * r + 1
        p = [0.0] * (r + 1) + row + [0.0] * r
        s, acc = [0.0], 0.0
        for v in p:
            acc += v
            s.append(acc)
        row = [(s[i + n + 1] - s[i + 1]) / n for i in range(len(row))]
    return row


def lay(bg, im, width, cx, cy):
    """im, `width` wide, over bg around (cx, cy), with a soft shadow"""
    w, h, rows = bg
    dh = round(width * im[1] / im[0])
    pl = resize(im, width, dh)
    x0, y0 = round(cx - width / 2), round(cy - dh / 2)
    sh = [[0.0] * w for _ in range(h)]
    for y in range(dh):
        if 0 <= y + y0 + 6 < h:
            for x in range(width):
                if 0 <= x + x0 < w:
                    sh[y + y0 + 6][x + x0] = pl[3][y][x]
    sh = [_blur(r, 6) for r in sh]
    sh = [list(t) for t in zip(*[_blur(list(c), 6) for c in zip(*sh)])]
    out = []
    for y in range(h):
        r = bytearray(rows[y])
        dark = [1 - .72 * min(1.0, max(0.0, v / 255)) for v in sh[y]]
        for c in range(3):
            r[c::4] = bytes([int(v * k + .5) for v, k in zip(rows[y][c::4], dark)])
        if 0 <= y - y0 < dh:
            R, G, B, A = (p[y - y0] for p in pl)
            for x in range(max(0, -x0), min(width, w - x0)):
                a = A[x]
                if a > .5:
                    k = 1 - min(255.0, a) / 255
                    o = (x + x0) * 4
                    for c, v in enumerate((R[x], G[x], B[x])):
                        r[o + c] = min(255, max(0, int(r[o + c] * k + v + .5)))
        out.append(r)
    return w, h, out


def make(art, game_files, out):
    """the finished set into `out`: capsule, header, hero, logo, icon; returns whether the game's logo is on it"""
    art, out = Path(art), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    try:
        logo = game_logo(game_files)
    except (OSError, ValueError, StopIteration, struct.error, IndexError):
        logo = None
    mark = trim(lockup(art, logo))
    write_png(out / 'logo.png', mark)
    for name, (bg, width, cx, cy) in PLACES.items():
        write_png(out / name, lay(read_png(art / bg), mark, width, cx, cy), alpha=False)
    for name in ('hero.png', 'icon.png'):
        (out / name).write_bytes((art / name).read_bytes())
    return logo is not None
