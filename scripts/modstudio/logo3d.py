"""The spinning 3D team logos (FE/3DLogos.cmn): read the game's logo models and build new ones.

A logo model is the logo's outline, extruded (docs/MOD_FORMATS.md, "3D logos"):
  - the face: the outline filled, flat at z = -11, its texture (<city>.tga, 128x128) mapped
    planar across it (u = 0.5 + x * K, v = 0.5 + y * K: the texture's rows run down +y);
  - a black 45-degree chamfer from the face's edge out ~4 units to z = -7.2;
  - black sides from there back to z = +11. No back face; the game draws them without culling.

Chunk ('xoB\\xd8' size, 'ptSX' size, then offsets relative to 0x18):
  0x10 u32 material count, u32 vertex block offset;  0x18 name[64];
  0x58 materials, 0x50 bytes each: u32 texture name hash, char texture[60], u32 render flags,
       u32 kind, u32 1, u32 draw record offset;
  draw records, 12 bytes each: u32 index count, u16 first vertex, u16 last vertex, u32 index offset;
  u16 triangle-strip indices (degenerate triangles join pieces);
  vertex block: u32 count, u32 stride 32, then (x, y, z, nx, ny, nz, u, v) floats;
  the bounding box (6 floats), padded to 4 bytes.
"""
import struct

import numpy as np
from PIL import Image, ImageDraw

K = 1 / 170.0          # texture units per model unit (the originals use 0.0055 .. 0.0065)
Z_FACE, Z_CHAMFER, Z_BACK = -11.0, -7.2, 11.0
CHAMFER = 3.8          # model units the chamfer steps out
MAG = b'xoB\xd8'
# the black sides' material as most logos have it (New Jersey and Phoenix use a reflection map,
# refmap.tga, instead): texture name hash, name, render flags, kind 4, 1
BLACK = struct.pack('<I', 0x04D51B7C) + b'black.tga'.ljust(60, b'\0') + struct.pack('<III', 0xC44F511A, 4, 1)
NOT_FACE = ('black.tga', 'registered.tga', 'refmap.tga')


# ------------------------------------------------------------------ reading
def parse(b):
    nmat, voff = struct.unpack('<II', b[0x10:0x18])
    mats = []
    for i in range(nmat):
        m = 0x58 + i * 0x50
        off = struct.unpack('<I', b[m + 76:m + 80])[0]
        cnt, vmin, vmax, io = struct.unpack('<IHHI', b[0x18 + off:0x18 + off + 12])
        mats.append(dict(raw=b[m:m + 76], tex=b[m + 4:m + 64].split(b'\0')[0].decode('latin-1'),
                         idx=np.frombuffer(b[0x18 + io:0x18 + io + 2 * cnt], '<u2').astype(np.int64)))
    vo = 0x18 + voff
    n, stride = struct.unpack('<II', b[vo:vo + 8])
    V = np.frombuffer(b[vo + 8:vo + 8 + n * stride], '<f4').reshape(n, stride // 4)
    return dict(name=b[0x18:0x58].split(b'\0')[0].decode('latin-1'), raw_name=b[0x18:0x58], mats=mats, V=V)


def strip_tris(I):
    out = []
    for k in range(len(I) - 2):
        a, b, c = I[k], I[k + 1], I[k + 2]
        if a == b or b == c or a == c:
            continue
        out.append((a, b, c) if k % 2 == 0 else (b, a, c))
    return out


# ------------------------------------------------------------------ outline from a picture
def _fill_holes(m):
    h, w = m.shape
    im = Image.fromarray(np.pad(m, 1).astype(np.uint8) * 255).copy()    # (Pillow 13: fromarray images are read-only views)
    ImageDraw.floodfill(im, (0, 0), 128)
    ext = np.asarray(im)[1:-1, 1:-1] == 128
    return ~ext


def _loops(m):
    """closed outlines of a bool mask along pixel edges, inside on the left (y down), as vertex lists"""
    h, w = m.shape
    p = np.pad(m, 1)
    nxt = {}
    ys, xs = np.nonzero(m)
    for y, x in zip(ys + 1, xs + 1):
        X, Y = x - 1, y - 1                      # pixel (X, Y) spans corners (X, Y) .. (X+1, Y+1)
        if not p[y - 1, x]:
            nxt.setdefault((X + 1, Y), []).append((X, Y))           # top edge, going left
        if not p[y + 1, x]:
            nxt.setdefault((X, Y + 1), []).append((X + 1, Y + 1))   # bottom edge, going right
        if not p[y, x - 1]:
            nxt.setdefault((X, Y), []).append((X, Y + 1))           # left edge, going down
        if not p[y, x + 1]:
            nxt.setdefault((X + 1, Y + 1), []).append((X + 1, Y))   # right edge, going up
    loops = []
    while nxt:
        start = next(iter(nxt))
        loop = [start]
        cur = start
        prev_dir = None
        while True:
            outs = nxt.get(cur)
            if not outs:
                break
            if len(outs) > 1 and prev_dir is not None:     # pinch point: keep turning the same way
                def turn(o):
                    d = (o[0] - cur[0], o[1] - cur[1])
                    return prev_dir[0] * d[1] - prev_dir[1] * d[0]
                outs.sort(key=turn)
            o = outs.pop(0)
            if not outs:
                del nxt[cur]
            prev_dir = (o[0] - cur[0], o[1] - cur[1])
            cur = o
            if cur == start:
                break
            loop.append(cur)
        if len(loop) >= 4:
            loops.append(np.array(loop, np.float64))
    return loops


def _dp(pts, tol):
    """Douglas-Peucker on a closed loop"""
    n = len(pts)
    if n < 4:
        return pts
    # split at the two farthest-apart points
    i0 = 0
    i1 = int(np.argmax(((pts - pts[0]) ** 2).sum(1)))

    def rec(a, b, seg):
        if len(seg) <= 2:
            return [seg[0]]
        p, q = seg[0], seg[-1]
        d = q - p
        L = np.hypot(*d)
        if L < 1e-9:
            dist = np.hypot(*(seg - p).T)
        else:
            dist = np.abs(d[0] * (seg[:, 1] - p[1]) - d[1] * (seg[:, 0] - p[0])) / L
        k = int(np.argmax(dist))
        if dist[k] > tol:
            return rec(a, a + k, seg[:k + 1]) + rec(a + k, b, seg[k:])
        return [seg[0]]
    s1 = pts[i0:i1 + 1]
    s2 = np.vstack([pts[i1:], pts[:1]])
    return np.array(rec(0, i1, s1) + rec(i1, n, s2))


def _area(P):
    x, y = P[:, 0], P[:, 1]
    return 0.5 * (x * np.roll(y, -1) - np.roll(x, -1) * y).sum()


def outlines(alpha, scale=4, tol=1.6, min_area=0.004):
    """the face's outer outlines in texture space (0..1), holes filled, little bits dropped"""
    h, w = alpha.shape
    big = np.asarray(Image.fromarray(alpha).resize((w * scale, h * scale), Image.BILINEAR)) >= 128
    big = _fill_holes(big)
    total = big.size
    out = []
    for lp in _loops(big):
        P = _dp(lp, tol * scale / 4 * 2)
        if len(P) < 3 or abs(_area(P)) < min_area * total:
            continue
        out.append(P / np.array([w * scale, h * scale]))
    return out


# ------------------------------------------------------------------ geometry
def _ear_clip(P):
    """triangles (index triples) of a simple polygon, either winding"""
    n = len(P)
    idx = list(range(n))
    sgn = 1.0 if _area(P) > 0 else -1.0
    tris = []

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    guard = 0
    while len(idx) > 3 and guard < 10 * n * n:
        guard += 1
        m = len(idx)
        cut = None
        for k in range(m):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % m]
            a, b, c = P[i0], P[i1], P[i2]
            cr = cross(a, b, c) * sgn
            if cr <= 1e-12:
                continue
            ok = True
            for j in idx:
                if j in (i0, i1, i2):
                    continue
                p = P[j]
                if (cross(a, b, p) * sgn >= 0 and cross(b, c, p) * sgn >= 0 and cross(c, a, p) * sgn >= 0):
                    ok = False
                    break
            if ok:
                cut = k
                break
        if cut is None:                       # degenerate leftovers: drop the flattest corner
            k = min(range(m), key=lambda k: abs(cross(P[idx[k - 1]], P[idx[k]], P[idx[(k + 1) % m]])))
            idx.pop(k)
            continue
        i0, i1, i2 = idx[cut - 1], idx[cut], idx[(cut + 1) % m]
        tris.append((i0, i1, i2))
        idx.pop(cut)
    if len(idx) == 3:
        tris.append(tuple(idx))
    return tris


def _offset(P, d):
    """the loop pushed outward by d (miter, limited), P counter-clockwise in y-down = outward on the right"""
    a = np.roll(P, 1, 0)
    c = np.roll(P, -1, 0)
    e1 = P - a
    e2 = c - P
    def nrm(e):
        L = np.hypot(e[:, 0], e[:, 1])[:, None]
        L[L == 0] = 1
        e = e / L
        return np.stack([e[:, 1], -e[:, 0]], 1)       # right-hand normal
    n1, n2 = nrm(e1), nrm(e2)
    n = n1 + n2
    L = np.hypot(n[:, 0], n[:, 1])[:, None]
    L[L < 1e-9] = 1
    n = n / L
    cosh = np.clip((n * n1).sum(1), 0.35, 1)[:, None]
    return P + n * d / cosh, n


def _strip(tris):
    """a triangle list as one strip, joined with degenerate triangles, each triangle starting on an
    even position so it keeps its winding"""
    L = []
    for a, b, c in tris:
        if L:
            L += [L[-1], a]
            if len(L) % 2:
                L.append(a)
        L += [a, b, c]
    return L


def build_mesh(alpha):
    """vertices (N x 8) and two triangle lists (black, face) for a face texture's alpha (128x128)"""
    verts, black, face = [], [], []

    def add(x, y, z, n, u, v):
        verts.append((x, y, z, n[0], n[1], n[2], u, v))
        return len(verts) - 1
    for T in outlines(alpha):
        # the outline must run so that 'right' is outward: y-down, inside-left loops already do
        if _area(T) > 0:
            T = T[::-1]
        P = (T - 0.5) / K                        # model units
        O, nrm = _offset(P, CHAMFER)
        n = len(P)
        f = [add(P[i, 0], P[i, 1], Z_FACE, (0, 0, -1), T[i, 0], T[i, 1]) for i in range(n)]
        for a, b, c in _ear_clip(P):
            face.append((f[a], f[b], f[c]))
        s = 0.7071
        ci = [add(P[i, 0], P[i, 1], Z_FACE, (nrm[i, 0] * s, nrm[i, 1] * s, -s), 0, 0) for i in range(n)]
        co = [add(O[i, 0], O[i, 1], Z_CHAMFER, (nrm[i, 0] * s, nrm[i, 1] * s, -s), 1, 0) for i in range(n)]
        sf = [add(O[i, 0], O[i, 1], Z_CHAMFER, (nrm[i, 0], nrm[i, 1], 0), 0, 0) for i in range(n)]
        sb = [add(O[i, 0], O[i, 1], Z_BACK, (nrm[i, 0], nrm[i, 1], 0), 0, 1) for i in range(n)]
        for i in range(n):
            j = (i + 1) % n
            black += [(ci[i], co[i], co[j]), (ci[i], co[j], ci[j]),
                      (sf[i], sb[i], sb[j]), (sf[i], sb[j], sf[j])]
    return np.array(verts, np.float32), black, face


def model_chunk(template, alpha):
    """a new model chunk for the logo whose face texture has this alpha (128x128 uint8), keeping the
    template model's name and its black and face materials"""
    t = parse(template)
    black_raw = next((m['raw'] for m in t['mats'] if m['tex'] == 'black.tga'), BLACK)
    face_raw = next(m['raw'] for m in t['mats'] if m['tex'] not in NOT_FACE)
    face_raw = face_raw[:68] + struct.pack('<I', 4) + face_raw[72:]       # kind 4, as the plain models
    black_raw = black_raw[:68] + struct.pack('<I', 4) + black_raw[72:]
    V, black, face = build_mesh(alpha)
    groups = [(black_raw, _strip(black)), (face_raw, _strip(face))]
    nmat = len(groups)
    rec0 = 0x58 + nmat * 0x50
    idx0 = rec0 + nmat * 12
    mats = b''
    recs = b''
    idx = b''
    for k, (raw, L) in enumerate(groups):
        mats += raw + struct.pack('<I', rec0 - 0x18 + 12 * k)
        L = np.array(L, np.int64)
        recs += struct.pack('<IHHI', len(L), int(L.min()), int(L.max()), idx0 - 0x18 + len(idx))
        idx += L.astype('<u2').tobytes()
    voff = idx0 + len(idx) - 0x18
    vb = struct.pack('<II', len(V), 32) + V.astype('<f4').tobytes()
    bbox = np.concatenate([V[:, :3].min(0), V[:, :3].max(0)]).astype('<f4').tobytes()
    body = struct.pack('<II', nmat, voff) + t['raw_name'] + mats + recs + idx + vb + bbox
    body += b'\0' * (-len(body) % 4)
    total = len(body) + 16
    return MAG + struct.pack('<I', total - 8) + b'ptSX' + struct.pack('<I', total - 16) + body


# ------------------------------------------------------------------ the bundle
def read_bundle(d):
    n = struct.unpack('<I', d[8:12])[0]
    return [struct.unpack('<IIII', d[0x20 + i * 16:0x30 + i * 16]) for i in range(n)]


def all_models(d):
    """[(entry index, chunk bytes)] of every model chunk in a 3DLogos.cmn"""
    out = []
    for i, (h, o, u, p) in enumerate(read_bundle(d)):
        if p == 0 and d[o:o + 4] == MAG:
            try:
                parse(d[o:o + u])
            except Exception:
                continue
            out.append((i, d[o:o + u]))
    return out


def models(d):
    """{model name: (entry index, chunk bytes)} of the logo models in a 3DLogos.cmn"""
    out = {}
    for i, (h, o, u, p) in enumerate(read_bundle(d)):
        if p == 0 and d[o:o + 4] == MAG:
            try:
                out.setdefault(parse(d[o:o + u])['name'], (i, d[o:o + u]))
            except Exception:
                pass
    return out


def rebuild(d, replace):
    """the bundle d with entries replaced: {entry index: new chunk bytes}; index order kept"""
    ents = read_bundle(d)
    head = struct.unpack('<I', d[4:8])[0] + 8
    out = bytearray(d[:head])
    off = head
    body = bytearray()
    for i, (h, o, u, p) in enumerate(ents):
        ch = replace.get(i, d[o:o + (p or u)])
        struct.pack_into('<IIII', out, 0x20 + i * 16, h, off, len(ch) if i in replace else u, 0 if i in replace else p)
        body += ch
        off += len(ch)
    return bytes(out + body)
