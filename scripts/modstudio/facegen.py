"""A player's head and face from his headshot (docs/MOD_FORMATS.md "Heads and faces").

Every head of the game has the same 546 vertices, triangles and uvs, so the game's own heads are the model:

  * the texture: the photo's face is warped into the fixed uv layout (each of the 478 face landmarks has a
    home in the layout, learned from renders of the game's heads); hair, ears, sides and neck come from the
    game's texture closest in skin and hair colour, tinted to the photo's;
  * the shape: the average head of the ~500 NHL-style heads, bent to the photo's proportions (each landmark's
    offset from where the average headshot puts it; depth trusted half).

Needs opencv and mediapipe (in the app's Studio pack, scripts/make_studio_pack.py); the two mediapipe models are fetched once
into the Studio's cache.

    python facegen.py template                    learn data/face_template.npz (once; ~2 min)
    python facegen.py calibrate <photo folder>    add the photo population's offsets to the template
    python facegen.py test <photo folder>         does a made head show its photo's proportions?
    python facegen.py make <mod> "First Last=<photo.png>" ... [--sheet out.png] [--no-shape]
"""
import os
import struct
import sys
import urllib.request

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import faces
import hitzdata

TEMPLATE = os.path.join(HERE, 'data', 'face_template.npz')
TS = 512                                  # the game's face texture
MASTER = 1024                             # textures are made at this size, then reduced (a mod may one day keep it)
NV = 546
VSTRIDE = 36
MODELS = {
    'face_landmarker.task': 'https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task',
    'selfie_multiclass.tflite': 'https://storage.googleapis.com/mediapipe-models/image_segmenter/selfie_multiclass_256x256/float32/latest/selfie_multiclass_256x256.tflite',
}
# players.db byte 57 (the hand texture: newhand_light, newhand, newhand3, newhand4, light to dark) from the photo's
# skin (LAB of 255, `photo_hands`): tone = L - 1.5 (b - 142), yellower skin reading darker than its lightness alone,
# averaged over the forehead (no beard, but the flash shines on it, darker skin most) and the cheeks under the eyes
# (no shine). 20 NHL.com headshots: Toews 200, Caufield 188, Larkin 177, Spence 172 | Robertson 162, Marner 160,
# Kyrou 154 | Mayers 150, Nurse 145, Simmonds 133, Miller 130 | Jones 106, Byfield 104, Kane 104
HANDS = ((166, 2), (152, 1), (118, 3), (-999, 4))
BEARD_GRAIN = 2.8                         # fine contrast (L of 255) where stubble starts: clean jaws 1.6-2.4, beards 3.9-5.0
SC = 1 / 0.42                             # renders: head metres -> picture widths


# ---------------------------------------------------------------- the game's heads

def _dxt1_decode(d, w, h):
    b = np.frombuffer(d, np.dtype([('c0', '<u2'), ('c1', '<u2'), ('ix', '<u4')]), (w // 4) * (h // 4))

    def rgb(c):
        c = c.astype(np.int32)
        return np.stack([(c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31], -1)
    p0, p1 = rgb(b['c0']), rgb(b['c1'])
    four = (b['c0'] > b['c1'])[:, None]
    pal = np.stack([p0, p1, np.where(four, (2 * p0 + p1) // 3, (p0 + p1) // 2), np.where(four, (p0 + 2 * p1) // 3, 0)], 1)
    ix = (b['ix'][:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    px = np.take_along_axis(pal, ix[..., None].astype(np.int64), 1)
    return px.reshape(h // 4, w // 4, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(h, w, 3).astype(np.uint8)


def _dxt1_encode(img):
    """RGB (h, w, 3) uint8 -> DXT1, four-colour blocks; ends along each block's main colour axis"""
    h, w = img.shape[:2]
    px = img.reshape(h // 4, 4, w // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3).astype(np.float64)
    mean = px.mean(1, keepdims=True)
    d = px - mean
    cov = np.einsum('nik,nil->nkl', d, d)
    ax = np.ones((len(px), 3)) / np.sqrt(3)
    for _ in range(6):                                           # power iteration: the main axis
        ax = np.einsum('nkl,nl->nk', cov, ax)
        ax /= np.maximum(np.linalg.norm(ax, axis=1, keepdims=True), 1e-9)
    t = np.einsum('nik,nk->ni', d, ax)
    lo, hi = t.min(1), t.max(1)
    inset = (hi - lo) / 16
    e0 = mean[:, 0] + ax * (hi - inset)[:, None]
    e1 = mean[:, 0] + ax * (lo + inset)[:, None]

    def q(c):
        c = np.clip(np.round(c), 0, 255)
        r, g, b = (np.round(c[:, 0] * 31 / 255).astype(np.uint32), np.round(c[:, 1] * 63 / 255).astype(np.uint32),
                   np.round(c[:, 2] * 31 / 255).astype(np.uint32))
        return (r << 11) | (g << 5) | b
    c0, c1 = q(e0), q(e1)
    swap = c0 < c1
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)

    def un(c):
        return np.stack([(c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31], -1).astype(np.float64)
    p0, p1 = un(c0), un(c1)
    pal = np.stack([p0, p1, (2 * p0 + p1) / 3, (p0 + 2 * p1) / 3], 1)        # n, 4, 3
    ix = ((px[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1).astype(np.uint32)   # n, 16
    ix[c0 == c1] = 0
    bits = (ix << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    out = np.zeros(len(px), np.dtype([('c0', '<u2'), ('c1', '<u2'), ('ix', '<u4')]))
    out['c0'], out['c1'], out['ix'] = c0, c1, bits
    return out.tobytes()


class Game:
    """the game's heads and faces, read once"""

    def __init__(self):
        import lzss
        hd = open(os.path.join(faces.HEADS, 'Heads.cmn'), 'rb').read()
        self.fd = open(os.path.join(faces.HEADS, 'FacesComp.cmn'), 'rb').read()
        self.fidx = {k: (o, u) for k, o, u, p in faces.read_index(self.fd)}
        self.chunk, self.name = {}, {}
        for k, o, u, p in faces.read_index(hd):
            b = bytes(lzss.decompress(hd[o:o + p], u)) if p else hd[o:o + u]
            if b[:4] == b'ksPX' and k in self.fidx and self._voff(b) + NV * VSTRIDE <= len(b):
                self.chunk[k] = b
                self.name[k] = b[0x18:0x58].split(b'\0')[0].decode('latin-1')
        self.keys = sorted(self.chunk)
        b = self.chunk[self.keys[0]]
        v = self._verts(b)
        self.uv = v[:, 28:36].copy().view('<f4').astype(np.float64)
        self.part = self.parts(b)
        self.face_t = np.array(self.part['pface'])
        self.hair_t = np.array(self.part['phair'])
        self.tri = np.concatenate([self.face_t, self.hair_t])
        self.pos = np.stack([self._verts(self.chunk[k])[:, :12].copy().view('<f4') for k in self.keys]).astype(np.float64)
        # two families of heads (the NHL-style ones and the fictional teams'): the first shape direction splits them
        x = self.pos.reshape(len(self.keys), -1)
        u = np.linalg.svd(x - x.mean(0), full_matrices=False)[0][:, 0]
        side = u > (u.max() + u.min()) / 2
        self.main = side if side.sum() > len(side) / 2 else ~side
        nose = int(np.argmin(((self.uv - (0.5, 0.6)) ** 2).sum(1)))
        c = self.pos[self.main].mean((0, 1))
        self.front = 1.0 if self.pos[self.main][:, nose, 1].mean() > c[1] else -1.0
        self.mid = c

    @staticmethod
    def _voff(b):
        return 0x18 + struct.unpack_from('<I', b, 0x14)[0]

    def _verts(self, b):
        return np.frombuffer(b, np.uint8, NV * VSTRIDE, self._voff(b)).reshape(NV, VSTRIDE)

    @staticmethod
    def parts(d, nv=NV):
        """{material name: triangles} of a head model chunk"""
        nmat, nbone, nbatch, voff = struct.unpack_from('<IIII', d, 8)
        mats = [d[0x64 + 0x40 * i:0x64 + 0x40 * i + 0x30].split(b'\0')[0].decode('latin-1') for i in range(nmat)]
        recs = []
        for o in range(0x64 + 0x40 * nmat, 0x18 + voff - 8, 4):
            cnt, bid, n = struct.unpack_from('<HBB', d, o)
            off = struct.unpack_from('<I', d, o + 4)[0] + 0x18
            if bid == len(recs) + 1 and 0 < n <= 32 and o < off < 0x18 + voff:
                recs.append((cnt, n, off))
                if len(recs) == nbatch:
                    break
        parts, base = {}, 0
        for nverts, n, off in recs:
            for k in range(n):
                cnt, mat, _ = struct.unpack_from('<HBB', d, off + 8 * k)
                io = struct.unpack_from('<I', d, off + 8 * k + 4)[0] + 0x18
                idx = [base + i for i in struct.unpack_from('<%dH' % cnt, d, io)]
                tris = parts.setdefault(mats[mat], [])
                for i in range(cnt - 2):
                    t = idx[i:i + 3]
                    if len(set(t)) == 3 and max(t) < nv:
                        tris.append(t if i % 2 == 0 else [t[1], t[0], t[2]])
            base += nverts
        return parts

    def tex(self, k, size=TS):
        import cv2
        o, u = self.fidx[k]
        t = _dxt1_decode(self.fd[o + 0x20:o + 0x20 + TS * TS // 2], TS, TS)
        return t if size == TS else cv2.resize(t, (size, size), interpolation=cv2.INTER_CUBIC)

    def face_chunk(self, like, rgb):
        """a face texture chunk: `like`'s header, `rgb` (512x512) and its smaller levels"""
        import cv2
        o, u = self.fidx[like]
        out, s, img = bytearray(self.fd[o:o + 0x20]), TS, rgb
        while s >= 4:
            out += _dxt1_encode(img)
            s //= 2
            if s >= 4:
                img = cv2.resize(img, (s, s), interpolation=cv2.INTER_AREA)
        if len(out) != u:
            raise ValueError('face chunk %d bytes, the game expects %d' % (len(out), u))
        return bytes(out)

    def normals(self, pos):
        t = self.tri
        n = np.cross(pos[t[:, 1]] - pos[t[:, 0]], pos[t[:, 2]] - pos[t[:, 0]])
        out = np.zeros_like(pos)
        for i in range(3):
            np.add.at(out, t[:, i], n)
        # vertices doubled along uv seams share a place: one normal for all of them
        key = np.round(pos * 1e5).astype(np.int64)
        _, inv = np.unique(key, axis=0, return_inverse=True)
        acc = np.zeros((inv.max() + 1, 3))
        np.add.at(acc, inv.ravel(), out)
        out = acc[inv.ravel()]
        return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12)

    def head_chunk(self, like, pos):
        """a head model chunk: `like`'s, with these vertex positions and their normals"""
        b = bytearray(self.chunk[like])
        a = self._voff(b)
        v = np.frombuffer(bytes(b), np.uint8, NV * VSTRIDE, a).reshape(NV, VSTRIDE).copy()
        old = v[:, 24:28].copy().view('<u4')[:, 0].astype(np.int64)

        def sg(x, bits):
            return np.where(x >= 1 << (bits - 1), x - (1 << bits), x)
        stored = np.stack([sg(old & 0x7ff, 11) / 1023, sg((old >> 11) & 0x7ff, 11) / 1023, sg((old >> 22) & 0x3ff, 10) / 511], 1)
        mine = self.normals(self.pos[self.keys.index(like)])
        sign = 1.0 if (stored * mine).sum() > 0 else -1.0          # the game's winding against mine
        n = sign * self.normals(pos)
        x = np.round(n[:, 0] * 1023).astype(np.int64) & 0x7ff
        y = np.round(n[:, 1] * 1023).astype(np.int64) & 0x7ff
        z = np.round(n[:, 2] * 511).astype(np.int64) & 0x3ff
        v[:, :12] = pos.astype('<f4').view(np.uint8).reshape(NV, 12)
        v[:, 24:28] = (x | (y << 11) | (z << 22)).astype('<u4').view(np.uint8).reshape(NV, 4)
        b[a:a + NV * VSTRIDE] = v.tobytes()
        return bytes(b)


_game = None


def game():
    global _game
    if _game is None:
        _game = Game()
    return _game


# ---------------------------------------------------------------- landmarks and hair in a picture

def _model(name):
    d = os.path.join(os.environ.get('LOCALAPPDATA', os.path.expanduser('~')), 'NHLHitz2003', 'modstudio', 'models')
    p = os.path.join(d, name)
    if not os.path.exists(p):
        os.makedirs(d, exist_ok=True)
        req = urllib.request.Request(MODELS[name], headers={'User-Agent': 'modstudio'})
        with urllib.request.urlopen(req, timeout=120) as r:
            data = r.read()
        open(p + '.tmp', 'wb').write(data)
        os.replace(p + '.tmp', p)
    return p


_det = _seg = None


def landmarks(rgb):
    """478 face landmarks (x, y, depth) in pixels, or None"""
    global _det
    import mediapipe as mp
    from mediapipe.tasks import python as mpp
    from mediapipe.tasks.python import vision as mpv
    if _det is None:
        _det = mpv.FaceLandmarker.create_from_options(mpv.FaceLandmarkerOptions(
            base_options=mpp.BaseOptions(model_asset_path=_model('face_landmarker.task')), num_faces=1,
            min_face_detection_confidence=0.3, min_face_presence_confidence=0.3))
    r = _det.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(rgb)))
    if not r.face_landmarks:
        return None
    h, w = rgb.shape[:2]
    return np.array([(p.x * w, p.y * h, p.z * w) for p in r.face_landmarks[0]])


def classes(rgb):
    """per pixel: 0 background, 1 hair, 2 body skin, 3 face skin, 4 clothes, 5 other"""
    global _seg
    import mediapipe as mp
    from mediapipe.tasks import python as mpp
    from mediapipe.tasks.python import vision as mpv
    if _seg is None:
        _seg = mpv.ImageSegmenter.create_from_options(mpv.ImageSegmenterOptions(
            base_options=mpp.BaseOptions(model_asset_path=_model('selfie_multiclass.tflite')), output_category_mask=True))
    m = _seg.segment(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(rgb)))
    return m.category_mask.numpy_view().reshape(rgb.shape[:2]).copy()


def load_photo(path):
    """a headshot (a file, or its bytes) -> (rgb on grey, opaque mask), twice the size (the landmark model
    likes a larger face)"""
    import cv2
    raw = np.frombuffer(path, np.uint8) if isinstance(path, (bytes, bytearray)) else np.fromfile(path, np.uint8)
    im = cv2.imdecode(raw, cv2.IMREAD_UNCHANGED)
    if im is None:
        raise ValueError('not a picture')
    if im.ndim == 2:
        im = cv2.cvtColor(im, cv2.COLOR_GRAY2BGR)
    a = im[..., 3].astype(np.float32) / 255 if im.shape[2] == 4 else np.ones(im.shape[:2], np.float32)
    rgb = im[..., 2::-1].astype(np.float32) * a[..., None] + 128 * (1 - a[..., None])
    f = 2 if max(im.shape[:2]) < 700 else 1
    rgb = cv2.resize(rgb.astype(np.uint8), None, fx=f, fy=f, interpolation=cv2.INTER_CUBIC)
    a = cv2.resize(a, None, fx=f, fy=f, interpolation=cv2.INTER_LINEAR)
    return rgb, a > 0.8


# ---------------------------------------------------------------- the template (learned from the game's heads)

def _bary(p, a, b, c):
    v0, v1, v2 = b - a, c - a, p - a
    d = v0[..., 0] * v1[..., 1] - v1[..., 0] * v0[..., 1]
    d = np.where(np.abs(d) < 1e-12, 1e-12, d)
    u = (v2[..., 0] * v1[..., 1] - v1[..., 0] * v2[..., 1]) / d
    v = (v0[..., 0] * v2[..., 1] - v2[..., 0] * v0[..., 1]) / d
    return np.stack([1 - u - v, u, v], -1)


def render(g, pos, tex, size=TS):
    """the head seen from the front, no perspective -> picture, triangle under each pixel, vertices on screen"""
    import cv2
    v = pos - g.mid
    s = np.stack([size / 2 - g.front * v[:, 0] * SC * size, size / 2 - (v[:, 2] - 0.02) * SC * size], 1)
    depth = (g.front * v[:, 1])[g.tri].mean(1)
    img = np.full((size, size, 3), 128, np.uint8)
    ids = np.full((size, size), -1, np.int32)
    ts = tex.shape[0]
    for ti in np.argsort(depth):
        tr = g.tri[ti]
        dst = s[tr].astype(np.float32)
        src = (g.uv[tr] * ts).astype(np.float32)
        x, y, w, h = cv2.boundingRect(dst)
        x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, size), min(y + h, size)
        if x1 <= x0 or y1 <= y0:
            continue
        m = cv2.getAffineTransform(src, (dst - (x0, y0)).astype(np.float32))
        patch = cv2.warpAffine(tex, m, (x1 - x0, y1 - y0), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT)
        mask = np.zeros((y1 - y0, x1 - x0), np.uint8)
        cv2.fillConvexPoly(mask, np.round(dst - (x0, y0)).astype(np.int32), 1)
        mb = mask.astype(bool)
        img[y0:y1, x0:x1][mb] = patch[mb]
        ids[y0:y1, x0:x1][mb] = ti
    return img, ids, s


def _to_head(g, lm):
    """picture landmarks -> the head's axes (any scale): x across, y depth, z up"""
    return np.stack([-g.front * lm[:, 0], -g.front * lm[:, 2], -lm[:, 1]], 1)


def _align(a, ref, w=None):
    """a (n, 3) moved, turned and scaled onto ref (least squares, weights w)"""
    w = np.ones(len(a)) if w is None else w
    w = w / w.sum()
    ca, cr = (a * w[:, None]).sum(0), (ref * w[:, None]).sum(0)
    a0, r0 = a - ca, ref - cr
    u, s, vt = np.linalg.svd((a0 * w[:, None]).T @ r0)
    d = np.diag([1, 1, np.sign(np.linalg.det(u @ vt))])
    rot = u @ d @ vt
    sc = (s * np.diag(d)).sum() / ((a0 ** 2) * w[:, None]).sum()
    return sc * a0 @ rot + cr


def build_template(log=print):
    """render every game head, find its landmarks, learn where each landmark lives on the mesh"""
    g = game()
    n = len(g.keys)
    lm = np.zeros((n, 478, 3))
    luv = np.full((n, 478, 2), np.nan)
    ok = np.zeros(n, bool)
    for i, k in enumerate(g.keys):
        img, ids, s = render(g, g.pos[i], g.tex(k))
        m = landmarks(img)
        if m is None:
            continue
        ok[i], lm[i] = True, m
        xy = np.clip(np.round(m[:, :2]).astype(int), 0, TS - 1)
        t = ids[xy[:, 1], xy[:, 0]]
        good = t >= 0
        tr = g.tri[t[good]]
        w = _bary(m[good, :2], s[tr[:, 0]], s[tr[:, 1]], s[tr[:, 2]])
        luv[i, good] = (w[..., None] * g.uv[tr]).sum(1)
        if i % 100 == 0:
            log('heads rendered: %d / %d' % (i, n))
    home = np.nanmedian(luv[ok], 0)
    seen = (~np.isnan(luv[ok]).any(2)).mean(0)
    valid = ~np.isnan(home).any(1) & (seen > 0.9)
    spread = np.nanstd(luv[ok], 0).mean(1) * TS
    # landmark -> vertices, through the face triangle its home falls in
    bm = np.zeros((478, NV))
    a, b, c = g.uv[g.face_t[:, 0]], g.uv[g.face_t[:, 1]], g.uv[g.face_t[:, 2]]
    for j in np.nonzero(valid)[0]:
        w = _bary(home[j][None], a, b, c)
        inside = w.min(1) > -1e-6
        ti = int(np.nonzero(inside)[0][0]) if inside.any() else int(np.argmax(w.min(1)))
        ww = np.clip(w[ti], 0, 1)
        bm[j, g.face_t[ti]] = ww / ww.sum()
    # what the landmark model sees on a render, against where the mesh says the landmark is
    sel = ok & g.main
    vi = np.nonzero(valid)[0]
    res = []
    for i in np.nonzero(sel)[0]:
        ref = bm[vi] @ g.pos[i]
        res.append(_align(_to_head(g, lm[i][vi]), ref) - ref)
    res = np.array(res)
    bias = np.zeros((478, 3))
    noise = np.ones((478, 3))
    bias[vi], noise[vi] = res.mean(0), res.std(0)
    np.savez_compressed(TEMPLATE, home=home, valid=valid, spread=spread, bm=bm, bias=bias, noise=noise,
                        photo_bias=np.zeros((478, 3)), photo_sd=np.ones((478, 3)), photo_n=0)
    log('landmarks found on %d / %d heads; %d landmarks have a home; spread in the texture: median %.1f px'
        % (ok.sum(), n, valid.sum(), np.median(spread[valid])))


_tpl = None


def template():
    global _tpl
    if _tpl is None:
        z = np.load(TEMPLATE)
        _tpl = {k: z[k] for k in z.files}
    return _tpl


# ---------------------------------------------------------------- shape

class Shape:
    """The average head of the main family, bent to a picture's proportions.

    Tried first (2026-12-14): explaining the landmarks with the main ways the game's heads differ. On 100
    held-out game heads that was no better than the average head (4.3 mm against 4.6): the game's heads do
    not carry the face's proportions in their vertices, its textures do. So the picture leads: each landmark's
    offset from where the average headshot puts it moves the mesh around its home, smoothly."""

    def __init__(self):
        g, t = game(), template()
        # where a head sits and how big it is cannot be read from a picture: the average of both
        fv = np.unique(g.face_t)
        p = g.pos[g.main]
        mid = p[:, fv].mean(1, keepdims=True)
        size = np.sqrt(((p[:, fv] - mid) ** 2).sum((1, 2)) / len(fv))
        self.mu = ((p - mid) / size[:, None, None]).mean(0) * size.mean() + mid.mean(0)
        self.vi = np.nonzero(t['valid'])[0]
        self.bm = t['bm'][self.vi]
        self.bias = t['bias'][self.vi]
        self.w = (1 / np.maximum(t['noise'][self.vi], 2e-4) ** 2).sum(1)
        self.home = self.bm @ self.mu                               # the landmarks on the average head
        self.photo_bias = t['photo_bias'][self.vi]
        self.photo_sd = t['photo_sd'][self.vi] if 'photo_sd' in t else None

    def offsets(self, lm, photo=True):
        """each landmark's offset from its home, the landmark model's habits (and the average photo's) taken off"""
        a = _align(_to_head(game(), lm[self.vi]), self.home + self.bias, self.w) - self.bias - self.home
        return a - self.photo_bias if photo else a

    def fit(self, lm, photo=True, strength=1.0, depth=0.5, reach=0.022, smooth=0.01):
        """landmarks -> (vertex positions, how unusual the face is in population deviations)"""
        d = self.offsets(lm, photo)
        quiet = smile(lm)
        if quiet > 0:                                    # what the smile moved says nothing of his face at rest
            moved = set(LIP_OUT_UP + LIP_OUT_LO + LIP_IN_UP + LIP_IN_LO + SMILE_AROUND)
            d[[i for i, l in enumerate(self.vi) if l in moved]] *= 1 - quiet
        z = np.zeros(1)
        if photo and self.photo_sd is not None:
            z = np.abs(d) / np.maximum(self.photo_sd, 1e-5)
            d = np.clip(d, -3 * self.photo_sd, 3 * self.photo_sd)   # a landmark gone astray moves nothing far
        d = d * strength * (1, depth, 1)

        def k(a, b):
            r2 = ((a[:, None] - b[None]) ** 2).sum(-1)
            return np.exp(-r2 / (2 * reach ** 2))
        kk = k(self.home, self.home)
        alpha = np.linalg.solve(kk + smooth * len(self.home) / 40 * np.eye(len(self.home)), d)
        return self.mu + k(self.mu, self.home) @ alpha, z


def calibrate(folder, log=print):
    """the average real headshot should give the average head: learn what photos add, landmark by landmark"""
    global _tpl
    sh = Shape()
    res = []
    for f in sorted(os.listdir(folder)):
        try:
            rgb, _ = load_photo(os.path.join(folder, f))
        except ValueError:
            continue
        lm = landmarks(rgb)
        if lm is not None:
            res.append(sh.offsets(lm, photo=False))
    res = np.array(res)
    pb, ps = np.zeros((478, 3)), np.ones((478, 3))
    pb[sh.vi] = np.median(res, 0)
    ps[sh.vi] = 1.4826 * np.median(np.abs(res - np.median(res, 0)), 0)
    np.savez_compressed(TEMPLATE, **dict(template(), photo_bias=pb, photo_sd=ps, photo_n=len(res)))
    _tpl = None
    log('photo offsets learned from %d headshots (mean size %.1f mm); players differ by %.1f mm across, %.1f up, %.1f in depth (one deviation, mean over landmarks)'
        % (len(res), 1000 * np.linalg.norm(pb[sh.vi], axis=1).mean(), *(1000 * ps[sh.vi].mean(0)[[0, 2, 1]])))


def test_shape(folder, log=print):
    """does the made head show the photo's proportions? Render it, find its landmarks, compare with the photo's"""
    import cv2
    g, sh = game(), Shape()
    e = {'average head': [], 'made head': []}
    for f in sorted(os.listdir(folder)):
        try:
            rgb, opaque = load_photo(os.path.join(folder, f))
        except ValueError:
            continue
        lm = landmarks(rgb)
        if lm is None:
            continue
        tex = cv2.resize(texture(rgb, opaque, lm)[0], (TS, TS), interpolation=cv2.INTER_AREA)
        want = sh.offsets(lm)
        for name, pos in (('average head', sh.mu), ('made head', sh.fit(lm)[0])):
            got = landmarks(render(g, pos, tex)[0])
            if got is not None:
                e[name].append(np.abs(sh.offsets(got, photo=False) - want)[:, [0, 2]].mean())
    for name, v in e.items():
        log('%s: landmarks %.2f mm from the photo\'s (across and up; %d pictures)' % (name, 1000 * np.mean(v), len(v)))


# ---------------------------------------------------------------- texture

class Donors:
    """what each game texture offers: skin and hair colour, how clean its jaw is, its hairline, how bald it is"""

    def __init__(self):
        import cv2
        g, t = game(), template()
        self.hull = self._hull(TS)
        inner = cv2.erode(self.hull, np.ones((41, 41), np.uint8)) > 0
        yy, xx = np.mgrid[:TS, :TS]
        ring = (cv2.dilate(self.hull, np.ones((31, 31), np.uint8)) > 0) & ~(cv2.erode(self.hull, np.ones((21, 21), np.uint8)) > 0) & (yy > 0.55 * TS) & (yy < 0.86 * TS)
        hair = np.zeros((TS, TS), bool)
        hair[70:200, 8:70] = hair[70:200, 442:504] = hair[4:30, 150:362] = True
        crown = np.zeros((TS, TS), bool)
        crown[4:30, 150:362] = True                                     # the top of the scalp
        self.info = {}
        for i, k in enumerate(g.keys):
            if not g.main[i]:
                continue
            lab = cv2.cvtColor(g.tex(k), cv2.COLOR_RGB2LAB).astype(np.float32)
            skin = np.median(lab[inner], 0)
            beard = float((lab[ring][:, 0] < skin[0] - 28).mean())
            sk = _skinlike(lab, skin) > 0.3
            beard += float((lab[sk][:, 0] > skin[0] + 22).mean())          # glare counts against a donor too
            hcol = np.median(lab[hair], 0)
            self.info[k] = (skin, hcol, beard, self.hairline(_skinlike(lab, skin) < 0.5), float(_skinlike(lab, skin)[crown].mean()))

    @staticmethod
    def _hull(size, raised=False):
        import cv2
        t = template()
        pts = (_points(t['home']) * size).astype(np.float32) if raised else (t['home'][t['valid']] * size).astype(np.float32)
        m = np.zeros((size, size), np.uint8)
        cv2.fillConvexPoly(m, cv2.convexHull(pts).astype(np.int32), 255)
        return m

    def hairline(self, not_skin):
        """how far down the forehead the hair comes, as a share of the texture's height (middle columns)"""
        n = not_skin.shape[0]
        band = not_skin[:int(0.36 * n), int(0.42 * n):int(0.58 * n)].mean(1) > 0.5
        rows = np.nonzero(band)[0]
        top = np.nonzero(self.hull[:, TS // 2])[0][0] / TS
        return max(top, (rows.max() + 1) / n) if len(rows) else top

    def pick(self, skin, hair, hairline, beard_share=0.0, n=1, bald=0.0):
        """the closest game texture (n > 1: the n closest, closest first). bald: how bare the photo's scalp is (0..1;
        the game's bald heads, Yushkevich, Messier, Demitra, read 0.45-0.9, nearly all the others 0): weighs more
        than skin, which the texture is tinted to anyway"""
        def dist(k):
            s, h, beard, hl, crown = self.info[k]
            d = np.abs(s - skin) @ (1, 2, 2) + 400 * max(0.0, beard - 0.02 - beard_share) + 100 * abs(hl - hairline) \
                + 120 * abs(crown - bald)
            if hair is not None:
                d += 1.5 * (np.abs(h - hair) @ (1, 2, 2))
            return d
        return min(self.info, key=dist) if n == 1 else sorted(self.info, key=dist)[:n]


def _skinlike(lab, skin):
    return np.exp(-(((lab - skin) * (0.5, 1, 1)) ** 2).sum(-1) / (2 * 14.0 ** 2))


# The landmarks stop at the top of the forehead. The warp is carried further up, over the hairline, by pushing
# the forehead's arc away from the point between the eyes, the same way in the picture and in the layout.
ARC = [10, 338, 297, 332, 284, 109, 67, 103, 54]
ARC_MID = 168
ARC_REACH = 2.2
# The same under the jaw, away from the nose's base: the photo's jaw shadow, the beard under the jaw and the top
# of the neck land on the layout's under-jaw band (without it the photo ended in a point at the chin)
JAW = [172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397]
JAW_MID = 2
JAW_REACH = 1.3


def _points(xy):
    """landmark places (478, 2) -> the warp's control points: the valid landmarks, then the raised arc"""
    t = template()
    jaw = [j for j in JAW if t['valid'][j]]
    return np.concatenate([xy[t['valid']], xy[ARC_MID] + ARC_REACH * (xy[ARC] - xy[ARC_MID]),
                           xy[JAW_MID] + JAW_REACH * (xy[jaw] - xy[JAW_MID])])


# The lips (MediaPipe's numbering), corner to corner. The game's faces have the mouth closed; a smiling photo's
# open mouth would put its teeth in the layout's thin gap between the lips: the gap is closed instead (`smile`).
LIP_OUT_UP = [61, 185, 40, 39, 37, 0, 267, 269, 270, 409, 291]
LIP_OUT_LO = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291]
LIP_IN_UP = [78, 191, 80, 81, 82, 13, 312, 311, 310, 415, 308]
LIP_IN_LO = [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308]
# what a smile moves besides the lips: around the mouth's corners and the cheeks above them (left out of the shape)
SMILE_AROUND = [57, 287, 186, 410, 43, 273, 106, 335, 204, 424, 212, 432, 202, 422, 92, 322, 165, 391, 167, 393,
                 216, 436, 206, 426, 205, 425, 207, 427, 214, 434]


# the folds a smile digs, beside the nose down round the mouth's corner to the chin's side (the nostril's own shadow is left out)
FOLDS = [[206, 216, 212, 202, 210], [426, 436, 432, 422, 430]]


def smile(lm):
    """0 (mouth closed, at rest) .. 1 (an open, wide smile), from the mouth's opening and width (shares of the
    face's width; at rest about 0 and 0.38, NHL.com's broad smiles 0.06-0.10 and 0.46-0.51)"""
    fw = np.linalg.norm(lm[234, :2] - lm[454, :2])
    gap = np.linalg.norm(lm[13, :2] - lm[14, :2]) / fw
    wide = np.linalg.norm(lm[61, :2] - lm[291, :2]) / fw
    return float(max(np.clip((gap - 0.012) / 0.03, 0, 1), np.clip((wide - 0.41) / 0.05, 0, 1)))


LIP_ENDS = 0.13                           # the share of a smiling lip's length left out at each corner


def _span(line, cut):
    """a line of points, resampled (as many points) over its length less `cut` of it at each end"""
    d = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
    at = np.linspace(cut, 1 - cut, len(line)) * d[-1]
    return np.stack([np.interp(at, d, line[:, 0]), np.interp(at, d, line[:, 1])], 1)


def _lip_tris(img, lm, size, interp, out):
    """the lips warped on their own (over `out`): the photo's upper lip (outer edge to inner edge, the inner
    edge taken a little into the lip: it borders the teeth) onto the layout's upper lip (outer edge to the line
    the lips meet on), the lower the same. The general warp's triangles cross the layout's near-zero gap between
    the lips any which way and pull the teeth in."""
    import cv2
    t = template()
    h = t['home'] * size
    xy = lm[:, :2]
    meet = (h[LIP_IN_UP] + h[LIP_IN_LO]) / 2
    for outer, inner in ((LIP_OUT_UP, LIP_IN_UP), (LIP_OUT_LO, LIP_IN_LO)):
        so, si = xy[outer], xy[inner] + 0.3 * (xy[outer] - xy[inner])
        so[0], so[-1], si[0], si[-1] = xy[61], xy[291], xy[61], xy[291]       # the corners: the outer corners
        # a smile pulls the lips' ends out thin and pale: closed, the mouth would read as only its red middle.
        # The ends are left out and the fuller rest spread over the layout's whole mouth.
        so, si = _span(so, LIP_ENDS), _span(si, LIP_ENDS)
        do, di = h[outer].copy(), meet.copy()
        do[0], do[-1], di[0], di[-1] = h[61], h[291], h[61], h[291]
        for i in range(len(outer) - 1):
            for src, dst in (((so[i], so[i + 1], si[i + 1]), (do[i], do[i + 1], di[i + 1])),
                             ((so[i], si[i + 1], si[i]), (do[i], di[i + 1], di[i]))):
                d = np.float32(dst)
                e1, e2 = d[1] - d[0], d[2] - d[0]
                if abs(e1[0] * e2[1] - e1[1] * e2[0]) < 1e-3:
                    continue
                x, y, w, hh = cv2.boundingRect(d)
                x0, y0, x1, y1 = max(x - 1, 0), max(y - 1, 0), min(x + w + 1, size), min(y + hh + 1, size)
                if x1 <= x0 or y1 <= y0:
                    continue
                m = cv2.getAffineTransform(np.float32(src), d - np.float32((x0, y0)))
                patch = cv2.warpAffine(img, m, (x1 - x0, y1 - y0), flags=interp, borderMode=cv2.BORDER_REFLECT)
                mk = np.zeros((y1 - y0, x1 - x0), np.uint8)
                cv2.fillConvexPoly(mk, np.round((d - (x0, y0)) * 4).astype(np.int32), 1, cv2.LINE_8, 2)
                out[y0:y1, x0:x1][mk.astype(bool)] = patch[mk.astype(bool)]
    return out


_donors = None
_warp_tris = {}


def _tris(size):
    """the landmarks' homes, triangulated once per texture size"""
    import cv2
    if size not in _warp_tris:
        t = template()
        tp = _points(t['home']) * size
        sub = cv2.Subdiv2D((-size, -size, 3 * size, 3 * size))
        for p in tp:
            sub.insert((float(p[0]), float(p[1])))
        tl = []
        for tr in sub.getTriangleList():
            pts = tr.reshape(3, 2)
            if (np.abs(pts) > 2 * size).any():
                continue
            ii = [int(np.argmin(((tp - q) ** 2).sum(1))) for q in pts]
            if len(set(ii)) == 3:
                tl.append(ii)
        _warp_tris[size] = (tp, np.array(tl))
    return _warp_tris[size]


def _warp(img, lm, size, interp, closed=0.0):
    import cv2
    t = template()
    tp, tl = _tris(size)
    src_pts = _points(lm[:, :2])
    out = np.zeros((size, size) + img.shape[2:], np.float32)
    for tri in tl:
        dst = tp[tri].astype(np.float32)
        src = src_pts[tri].astype(np.float32)
        x, y, w, h = cv2.boundingRect(dst)
        x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, size), min(y + h, size)
        if x1 <= x0 or y1 <= y0:
            continue
        m = cv2.getAffineTransform(src, (dst - (x0, y0)).astype(np.float32))
        patch = cv2.warpAffine(img, m, (x1 - x0, y1 - y0), flags=interp, borderMode=cv2.BORDER_REFLECT)
        mk = np.zeros((y1 - y0, x1 - x0), np.uint8)
        cv2.fillConvexPoly(mk, np.round(dst - (x0, y0)).astype(np.int32), 1)
        out[y0:y1, x0:x1][mk.astype(bool)] = patch[mk.astype(bool)]
    if closed > 0:                                     # an open mouth: the lips on their own, the teeth left out
        lips = _lip_tris(img, lm, size, interp, out.copy())
        out = out + closed * (lips - out) if closed < 1 else lips
    return out


def _hairline_rows(skin, size):
    """per column: the row where the forehead's skin starts, coming down from the top (nan: none found)"""
    import cv2
    run = cv2.blur(skin.astype(np.float32), (1, max(3, size // 48)))
    top, low = int(0.03 * size), int(0.34 * size)
    ok = run[top:low] > 0.6
    return np.where(ok.any(0), ok.argmax(0) + top, np.nan)


def _move_hairline(dlab, near, hair_uv, reach, size):
    """the donor's texture with its hairline brought to the photo's (the forehead's columns, rows above the brows)"""
    import cv2
    xs = np.arange(size)
    hd = _hairline_rows(near > 0.5, size)
    hp = _hairline_rows(reach & ~hair_uv, size)                    # the photo's: skin under hair, where the warp reaches
    seen = (reach & hair_uv)[:int(0.34 * size)].any(0)             # only columns where the photo shows hair above skin
    good = ~np.isnan(hd) & ~np.isnan(hp) & seen & (xs > 0.3 * size) & (xs < 0.7 * size)
    if good.sum() < size // 16:
        return dlab, near
    k = int(size / 12) | 1
    w = cv2.GaussianBlur(good.astype(np.float32)[None], (k, 1), 0)[0]
    fill = lambda a: np.interp(xs, xs[good], a[good])
    hd, hp = fill(hd), fill(hp)
    hd = cv2.GaussianBlur(hd.astype(np.float32)[None], (k, 1), 0)[0]
    hp = cv2.GaussianBlur(hp.astype(np.float32)[None], (k, 1), 0)[0]
    hp = np.clip(hd + w * (hp - hd), 0.03 * size, 0.33 * size)
    low = 0.36 * size
    yy, xx = np.mgrid[:size, :size].astype(np.float32)
    up = yy * (hd / hp)[None]
    down = hd[None] + (yy - hp[None]) * ((low - hd) / (low - hp))[None]
    src = np.where(yy <= hp[None], up, np.where(yy < low, down, yy)).astype(np.float32)
    return (cv2.remap(dlab, xx, src, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT),
            cv2.remap(near, xx, src, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT))


def _blur(a, m, sigma):
    """blur of a inside the mask m only"""
    import cv2
    num = cv2.GaussianBlur(a * m[..., None], (0, 0), sigma)
    den = cv2.GaussianBlur(m, (0, 0), sigma)
    return num / np.maximum(den, 1e-4)[..., None]


def _no_teeth(warped, size):
    """teeth still showing in the closed lips (a thin lip under a moustache, landmarks a little off): what is
    paler and less red than the lips is filled in from the lip around it"""
    import cv2
    f = size / TS
    h = template()['home'] * size
    lips = np.zeros((size, size), np.uint8)
    cv2.fillPoly(lips, [np.round(np.concatenate([h[LIP_OUT_UP], h[LIP_OUT_LO][::-1]])).astype(np.int32)], 1)
    img = warped.astype(np.uint8)
    lab = cv2.cvtColor(img, cv2.COLOR_RGB2LAB).astype(np.float32)
    med = np.median(lab[lips > 0], 0)
    lips = cv2.dilate(lips, np.ones((int(5 * f) | 1,) * 2, np.uint8))      # the corners' dark specks too
    teeth = (lips > 0) & (lab[..., 1] < med[1] - 7) & (lab[..., 0] > med[0] + 10) & (cv2.erode(lips, np.ones((int(7 * f) | 1,) * 2, np.uint8)) > 0)
    dark = (lips > 0) & (lab[..., 0] < med[0] - 30)                # the mouth's inside
    # ... and beside the corners, where an open mouth is wider than its landmarks: whiter than the skin around
    zone = cv2.dilate(lips, np.ones((int(40 * f) | 1, int(9 * f) | 1), np.uint8).T)
    skin = np.median(lab[(zone > 0) & (lips == 0)], 0)
    beside = (zone > 0) & (lips == 0) & (lab[..., 0] > skin[0] + 9) & (lab[..., 1] < skin[1] - 6)
    lips = zone
    bad = cv2.dilate((teeth | dark | beside).astype(np.uint8), np.ones((int(2 * f) | 1,) * 2, np.uint8)) & lips
    if bad.sum() < 4 or bad.sum() > 0.15 * lips.sum():
        return warped
    return cv2.inpaint(img, bad, 4 * f, cv2.INPAINT_TELEA).astype(np.float32)


def _lip_line(face, donor, amount, size):
    """lips closed by the warp have no line where they meet and no shadow at the corners (the photo's had teeth
    between them), and read as a small pale shape: the game texture's own line and corners are put on them (its
    fine shading there, the dark side only)"""
    import cv2
    f = size / TS
    h = template()['home'] * size
    lips = np.zeros((size, size), np.uint8)
    cv2.fillPoly(lips, [np.round(np.concatenate([h[LIP_OUT_UP], h[LIP_OUT_LO][::-1]])).astype(np.int32)], 1)
    zone = cv2.dilate(lips, np.ones((int(5 * f) | 1, int(21 * f) | 1), np.uint8))
    zone = cv2.GaussianBlur(zone.astype(np.float32), (0, 0), 2 * f)
    dl = donor[..., 0].astype(np.float32)
    line = np.minimum(cv2.GaussianBlur(dl, (0, 0), 0.8 * f) - cv2.GaussianBlur(dl, (0, 0), 7 * f), 0)
    face = face.copy()
    face[..., 0] += amount * zone * line
    return face


CREASE = 0.85                             # how much of a smile's folds goes (1: all of that band of detail)


def _uncrease(face, donor, amount, size):
    """a smile's marks around a mouth that was closed: the folds from the nose's wings round the mouth's corners
    and the bunched cheeks beside them. In that area (not the lips, not a beard) the detail the size of a fold
    is taken out of the photo and the game texture's own put in its place; finer detail (pores, stubble) and the
    broad shading stay."""
    import cv2
    f = size / TS
    h = template()['home'] * size
    c = (h[61] + h[291]) / 2
    half = np.linalg.norm(h[291] - h[61]) / 2
    top, low = h[2, 1], h[152, 1]                                    # under the nose .. the chin
    yy, xx = np.mgrid[:size, :size].astype(np.float32)
    area = np.clip(1.6 - np.abs(xx - c[0]) / (1.65 * half), 0, 1) * np.clip((yy - top) / (10 * f), 0, 1) \
        * np.clip((low - yy) / (14 * f), 0, 1)
    lips = np.zeros((size, size), np.uint8)
    cv2.fillPoly(lips, [np.round(np.concatenate([h[LIP_OUT_UP], h[LIP_OUT_LO][::-1]])).astype(np.int32)], 1)
    lips = cv2.GaussianBlur(cv2.dilate(lips, np.ones((int(3 * f) | 1,) * 2, np.uint8)).astype(np.float32), (0, 0), 2 * f)
    # between the mouth's corners (under the nose, on the chin) there is no fold: a moustache, however light, stays
    amount = amount * np.clip((np.abs(xx - c[0]) / half - 1.05) / 0.3, 0, 1)
    w = (CREASE * cv2.GaussianBlur(area, (0, 0), 4 * f) * (1 - lips) * amount)[..., None]
    donor = donor.astype(np.float32)
    band = lambda a, fine: cv2.GaussianBlur(a, (0, 0), fine * f) - cv2.GaussianBlur(a, (0, 0), 16 * f)
    face = face - w * (band(face, 2.5) - 0.4 * band(donor, 2.5)) * (1, 0.7, 0.7)
    # the folds themselves are thin lines: along their path the finer detail goes too
    path = np.zeros((size, size), np.uint8)
    for line in FOLDS:
        cv2.polylines(path, [np.round(h[line]).astype(np.int32)], False, 1, int(44 * f), cv2.LINE_AA)
    w = (cv2.GaussianBlur(path.astype(np.float32), (0, 0), 6 * f) * (1 - lips) * amount)[..., None]
    return face - CREASE * w * band(face, 0.9) * (1, 0.8, 0.8)


def texture(rgb, opaque, lm, size=MASTER, donor=None, light=0.5):
    """a headshot and its landmarks -> (face texture at `size`, donor key, details for a contact sheet)"""
    import cv2
    global _donors
    g = game()
    if _donors is None:
        _donors = Donors()
    f = size / TS
    cls = classes(rgb)
    hair_px = (cls == 1) & opaque
    plab = cv2.cvtColor(rgb, cv2.COLOR_RGB2LAB).astype(np.float32)
    hair = np.median(plab[hair_px], 0) if hair_px.sum() > 300 else None

    sm = smile(lm)
    warped = np.clip(_warp(rgb, lm, size, cv2.INTER_CUBIC, sm), 0, 255)
    if sm > 0:
        warped = _no_teeth(warped, size)
    # the photo's own hair over the forehead stays (his hairline); the background and the collar do not
    # (with a margin: at the face's outline the cheek turns away, a few shaded pixels the layout stretches wide)
    out_px = ((cls == 0) | (cls == 4) | ~opaque).astype(np.uint8)
    margin = max(3, int(round(0.03 * np.linalg.norm(lm[234, :2] - lm[454, :2]))) * 2 + 1)      # ~6% of the face's width
    not_face = _warp(cv2.dilate(out_px, np.ones((margin, margin), np.uint8)).astype(np.float32), lm, size, cv2.INTER_LINEAR, sm)
    hair_uv = _warp(hair_px.astype(np.float32), lm, size, cv2.INTER_LINEAR, sm) > 0.5
    hull = Donors._hull(size)
    k1 = int(9 * f) | 1
    wide = cv2.erode(Donors._hull(size, True), np.ones((k1, k1), np.uint8)) > 0
    rows = np.mgrid[:size, :size][0]
    # the photo's area: inside the landmarks, over the hairline, under the jaw
    core = ((cv2.erode(hull, np.ones((k1, k1), np.uint8)) > 0) | (wide & ((rows < 0.3 * size) | (rows > 0.6 * size)))).astype(np.float32)
    # his hair stays over the forehead only: beside the cheeks it is the edge of the picture's face, a dark smear
    core *= (not_face < 0.5) & ~(cv2.dilate(hair_uv.astype(np.uint8), np.ones((int(7 * f) | 1,) * 2, np.uint8)) > 0) | (rows < 0.3 * size) & (not_face < 0.5)
    core = cv2.erode(core, np.ones((int(5 * f) | 1,) * 2, np.uint8))

    wlab = cv2.cvtColor(warped.astype(np.uint8), cv2.COLOR_RGB2LAB).astype(np.float32)
    inner = cv2.erode(hull, np.ones((int(41 * f) | 1,) * 2, np.uint8)) > 0
    cheeks = inner & (core > 0) & ~hair_uv
    skin = np.median(wlab[cheeks], 0)
    # a beard: darker than his skin and grainy, below the nose (a smooth shadow is not one)
    ll = wlab[..., 0]
    grain = cv2.GaussianBlur(np.abs(ll - cv2.GaussianBlur(ll, (0, 0), 2 * f)), (0, 0), 6 * f)
    dark = cv2.GaussianBlur(np.clip((skin[0] - 10 - ll) / 14, 0, 1), (0, 0), 4 * f)
    beard = dark * np.clip((grain - BEARD_GRAIN) / (0.5 * BEARD_GRAIN), 0, 1) * (rows > 0.52 * size) * (core > 0)
    beard_share = float(beard[(rows > 0.6 * size) & (core > 0)].mean())
    ranked = _donors.pick(skin, hair, _donors.hairline(hair_uv & (hull > 0)), beard_share, n=8, bald=_bald(lm, cls, opaque))
    if donor is None or donor not in _donors.info:
        donor = ranked[0]
    dskin, dhair = _donors.info[donor][:2]
    dlab = cv2.cvtColor(g.tex(donor, size), cv2.COLOR_RGB2LAB).astype(np.float32)
    # the donor's skin takes the photo's tone, its hair the photo's colour; the jersey at the bottom stays
    near = _skinlike(dlab, dskin)
    dlab, near = _move_hairline(dlab, near, hair_uv, wide & (not_face < 0.5), size)
    # (the jersey: bluish, low in the texture, its edge a curve that dips under the chin)
    jersey = ((rows > 0.74 * size) & (dlab[..., 2] < 116) & (near < 0.3)).astype(np.float32)
    body = 1 - np.clip(cv2.GaussianBlur(cv2.dilate(jersey, np.ones((int(5 * f) | 1,) * 2, np.uint8)), (0, 0), 2 * f) * 1.5, 0, 1)
    core *= body > 0.98
    soft = cv2.GaussianBlur(core, (0, 0), 7 * f)
    soft = np.clip((soft - 0.15) / 0.7, 0, 1)                    # the photo fully inside, gone at the edge
    soft = soft * soft * (3 - 2 * soft)
    # under the jaw the photo thins out with the distance from the jawline (its neck is in deep shade)
    past = cv2.distanceTransform((cv2.erode(hull, np.ones((k1, k1), np.uint8)) == 0).astype(np.uint8), cv2.DIST_L2, 5)
    soft *= np.where(rows > 0.6 * size, np.clip(1 - past / (34 * f), 0, 1) ** 0.7, 1)
    out = dlab + (skin - dskin) * (near * body)[..., None]
    if hair is not None:
        # what is nearer the donor's hair colour than its skin is hair (a shadow by the ear is not)
        dh = (((dlab - dhair) * (0.5, 1, 1)) ** 2).sum(-1)
        ds = (((dlab - dskin) * (0.5, 1, 1)) ** 2).sum(-1)
        hairy = (1 - near) * body * (1 / (1 + np.exp(-(ds - dh) / 150.0)))
        gain = float(np.clip(hair[0] / max(dhair[0], 1.0), 0.5, 1.7))
        out[..., 0] = out[..., 0] * (1 + hairy * (gain - 1))       # darker or lighter, the strands kept
        out[..., 1:] += hairy[..., None] * (hair - dhair)[1:]
    # the photo's lighting (flash, shadows) pulled halfway to the game's own shading, detail kept
    sg = 14 * f
    m = ((core > 0) & ~hair_uv).astype(np.float32)
    low_p = _blur(wlab, m, sg)
    low_d = _blur(out, m, sg)
    # ... and nearly all the way on the sides: there the cheek turns from the camera into shade, and the layout
    # spreads those few pixels over the whole side of the head
    side = np.clip((np.abs(np.mgrid[:size, :size][1] / size - 0.5) - 0.12) / 0.08, 0, 1)
    lmap = (light + (0.9 - light) * side) * (1 - np.clip(beard * 1.5, 0, 1))      # a beard is not a shadow
    face = wlab - (low_p - low_d) * np.stack([lmap, 0.6 * lmap, 0.6 * lmap], -1)
    if sm > 0:
        # (stubble too light to count as a beard is still not a fold: where the skin is grainy all over, less goes)
        stubble = np.clip((grain - 0.85 * BEARD_GRAIN) / (0.4 * BEARD_GRAIN), 0, 1)
        face = _uncrease(face, out, sm * (1 - np.maximum(np.clip(beard * 1.5, 0, 1), 0.8 * stubble)), size)
        face = _lip_line(face, out, sm, size)
    res = face * soft[..., None] + out * (1 - soft[..., None])
    # a beard does not stop where the photo does: it runs on over the donor's skin (towards the ear, under the
    # jaw), each texel taking the nearest photo texel's beard, thinning with the distance
    if beard_share > 0.12:
        inside = soft > 0.7
        dist, lab = cv2.distanceTransformWithLabels(inside.astype(np.uint8) ^ 1, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
        lut = np.zeros(lab.max() + 1, np.int64)
        lut[lab[inside]] = np.flatnonzero(inside)
        src = lut[lab]
        smooth = _blur(face, inside.astype(np.float32), 3 * f).reshape(-1, 3)[src]
        amount = cv2.GaussianBlur(beard, (0, 0), 3 * f).reshape(-1)[src]
        on = np.clip(amount * 1.6, 0, 1) * np.exp(-(dist / (60 * f)) ** 2) * near * body * (rows > 0.5 * size) * (1 - soft)
        on = cv2.GaussianBlur(on.astype(np.float32), (0, 0), 3 * f)[..., None]
        res = res * (1 - on) + cv2.GaussianBlur(smooth.astype(np.float32), (0, 0), 4 * f) * on
    res = cv2.cvtColor(np.clip(res, 0, 255).astype(np.uint8), cv2.COLOR_LAB2RGB)
    return res, donor, dict(warped=warped.astype(np.uint8), soft=soft, hair=hair, skin=skin, beard=beard, grain=grain, dark=dark,
                            beard_share=beard_share, ranked=ranked, smile=sm)


# ---------------------------------------------------------------- a mod's players

def available():
    """None when the generator can run here, else why not"""
    try:
        import cv2  # noqa: F401
        import mediapipe  # noqa: F401
    except ImportError as e:
        return 'the face generator needs opencv and mediapipe (%s)' % e
    return None


def make_one(photo, donor=None, shape=True):
    """a headshot (path or bytes) -> {head, face (the two chunks), master (rgb at MASTER), donor, ranked
    (closest donors), z}; None when no face is found"""
    import cv2
    g = game()
    rgb, opaque = load_photo(photo)
    lm = landmarks(rgb)
    if lm is None:
        return None
    master, donor, info = texture(rgb, opaque, lm, donor=donor)
    small = cv2.resize(master, (TS, TS), interpolation=cv2.INTER_AREA)
    if shape:
        global _shape
        if _shape is None:
            _shape = Shape()
        pos, z = _shape.fit(lm)
    else:
        pos, z = g.pos[g.keys.index(donor)], np.zeros(1)
    return dict(head=g.head_chunk(donor, pos), face=g.face_chunk(donor, small), master=master, small=small, pos=pos,
                donor=donor, ranked=info['ranked'], z=z, rgb=rgb, hands=_hands(rgb, opaque, lm))


def hands_for(skin, forehead=None):
    """players.db byte 57 for the photo's cheeks' and forehead's skin (LAB of 255, `_hands`)"""
    tone = lambda c: float(c[0]) - 1.5 * (float(c[2]) - 142)
    t = tone(skin) if forehead is None else (tone(skin) + tone(forehead)) / 2
    return next(v for top, v in HANDS if t >= top)


CHEEKS = ([116, 117, 118, 101, 36, 205, 187, 123], [345, 346, 347, 330, 266, 425, 411, 352])


def photo_hands(photo):
    """players.db byte 57 straight from a headshot (path or bytes), without making the face (about 0.2 s, not 4);
    None when no face is found"""
    rgb, opaque = load_photo(photo)
    lm = landmarks(rgb)
    return None if lm is None else _hands(rgb, opaque, lm)


def _hands(rgb, opaque, lm):
    """byte 57 from the photo's skin: the cheeks under the eyes and the forehead, face skin only"""
    import cv2
    cls = classes(rgb)
    m = np.zeros(rgb.shape[:2], np.uint8)
    for side in CHEEKS:
        cv2.fillPoly(m, [cv2.convexHull(np.int32(lm[side, :2]))], 1)
    m = (m > 0) & (cls == 3) & opaque
    lab = cv2.cvtColor(rgb, cv2.COLOR_RGB2LAB).astype(np.float32)
    cheeks = np.median(lab[m], 0) if m.sum() > 200 else np.median(lab[(cls == 3) & opaque], 0)
    return hands_for(cheeks, _forehead(rgb, lm, cls, opaque))


def _bald(lm, cls, opaque):
    """how bare the photo's scalp is, 0 (hair) .. 1: skin's share of the head 0.2-0.5 face widths above the hairline
    landmark (10; lower, a high forehead counts), the middle half of the face's width. Nurse 1.0, Lindholm's buzz
    cut 0.1, every haired player tried 0"""
    fw = float(np.linalg.norm(lm[234, :2] - lm[454, :2]))
    cx, y = (lm[234, 0] + lm[454, 0]) / 2, lm[10, 1]
    y0, y1 = int(max(0, y - 0.5 * fw)), int(max(0, y - 0.2 * fw))
    x0, x1 = int(max(0, cx - 0.25 * fw)), int(cx + 0.25 * fw)
    c, o = cls[y0:y1, x0:x1], opaque[y0:y1, x0:x1]
    head = o & (c != 0)
    return float(((c == 2) | (c == 3))[head].mean()) if head.sum() > 50 else 0.0


def _forehead(rgb, lm, cls, opaque):
    """the photo's forehead skin (median LAB), or None: between the brows and the hairline landmarks, face skin only"""
    import cv2
    m = np.zeros(rgb.shape[:2], np.uint8)
    pts = np.int32([lm[k, :2] for k in (107, 66, 105, 104, 103, 67, 109, 10, 338, 297, 332, 333, 334, 296, 336, 9)])
    cv2.fillPoly(m, [cv2.convexHull(pts)], 1)
    m = (m > 0) & (cls == 3) & opaque
    return np.median(cv2.cvtColor(rgb, cv2.COLOR_RGB2LAB)[m].astype(np.float32), 0) if m.sum() > 200 else None


_shape = None


def record_path(mod):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'faces.json')


def records(mod):
    """{name key (hex): {name, nhl_id, own (made from his own picture, `set_photo`), hands (players.db byte 57 for this face), donor (key), chosen (the donor was picked by hand), ranked, made}} of the
    mod's made faces"""
    import json
    p = record_path(mod)
    return json.load(open(p)) if os.path.exists(p) else {}


def save_master(mod, key, master):
    import cv2
    d = os.path.join(hitzdata.MODS, mod, 'studio', 'faces')
    os.makedirs(d, exist_ok=True)
    cv2.imencode('.png', master[..., ::-1])[1].tofile(os.path.join(d, '%08x.png' % key))


def write_records(mod, recs):
    import json
    p = record_path(mod)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p + '.tmp', 'w') as fh:
        json.dump(recs, fh, indent=1)
    os.replace(p + '.tmp', p)


# a player's own reference picture for his face, used in place of his NHL.com headshot (a smile, glasses, a player
# the NHL does not list). Only his face is made from it: his portrait is apart (`set_portrait`)

def photo_path(mod, key):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'faces', 'photos', '%08x.png' % key)


def photos(mod):
    """{"First Last": when it was added} of the mod's own pictures"""
    import json
    p = os.path.join(hitzdata.MODS, mod, 'studio', 'faces', 'photos', 'photos.json')
    return json.load(open(p)) if os.path.exists(p) else {}


def _write_photos(mod, d):
    import json
    p = os.path.join(hitzdata.MODS, mod, 'studio', 'faces', 'photos', 'photos.json')
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p + '.tmp', 'w') as fh:
        json.dump(d, fh, indent=1)
    os.replace(p + '.tmp', p)


# NHL.com's portrait crop (nhl.headshot_to_portrait) in face widths (MediaPipe 234-454), measured on 21 headshots
# (spread 0.02-0.07): centred on the face, 2.27 high, its top 0.62 above the hairline landmark (10); as wide as
# nhl.PORTRAIT_SHAPE makes it (0.77 x 2.27 = 1.748; it was 1.606 = 0.707 before 2026-12-20)
PORTRAIT_CROP = (1.748, 2.27, 0.617)


def portrait(im, lm):
    """the game's portrait (PIL RGBA, nhl.PW x nhl.PH) from a picture (BGRA) and its landmarks: NHL.com's framing,
    the background (the segmenter's) and what is outside the picture clear"""
    import cv2
    from PIL import Image
    import nhl
    a = im[..., 3:].astype(np.float32) / 255
    rgb = (im[..., 2::-1] * a + 128 * (1 - a)).astype(np.uint8)
    fg_ = (classes(rgb) != 0) & (im[..., 3] > 128)
    fg_ = cv2.morphologyEx(fg_.astype(np.uint8), cv2.MORPH_OPEN, np.ones((5, 5), np.uint8))
    fw = float(np.linalg.norm(lm[234, :2] - lm[454, :2]))
    mid = (lm[234, :2] + lm[454, :2]) / 2
    cw, ch, up = (v * fw for v in PORTRAIT_CROP)
    src = np.float32([[mid[0] - cw / 2, lm[10, 1] - up], [mid[0] + cw / 2, lm[10, 1] - up], [mid[0] - cw / 2, lm[10, 1] - up + ch]])
    dst = np.float32([[0, 0], [nhl.PW, 0], [0, nhl.PH]])
    m = cv2.getAffineTransform(src, dst)
    rgba = np.dstack([im[..., 2::-1], fg_ * 255]).astype(np.uint8)
    out = cv2.warpAffine(rgba, m, (nhl.PW, nhl.PH), flags=cv2.INTER_AREA, borderMode=cv2.BORDER_CONSTANT, borderValue=0)
    out[..., 3] = np.where(out[..., 3] >= 128, 255, 0)
    return Image.fromarray(out, 'RGBA')


def _read_picture(data):
    """picture bytes -> (BGRA, landmarks), at most 2400 px. ValueError: not a picture, or no face in it"""
    import cv2
    raw = np.frombuffer(data, np.uint8)
    im = cv2.imdecode(raw, cv2.IMREAD_UNCHANGED)
    if im is None:
        raise ValueError('not a picture')
    if im.ndim == 2 or im.shape[2] != 4:
        im = cv2.imdecode(raw, cv2.IMREAD_COLOR)                 # (turned the way the camera says)
        im = np.dstack([im, np.full(im.shape[:2], 255, np.uint8)])
    if im.dtype != np.uint8:
        im = (im / 257).astype(np.uint8)
    big = max(im.shape[:2])
    if big > 2400:
        im = cv2.resize(im, None, fx=2400 / big, fy=2400 / big, interpolation=cv2.INTER_AREA)
    a = im[..., 3:].astype(np.float32) / 255
    lm = landmarks((im[..., 2::-1] * a + 128 * (1 - a)).astype(np.uint8))
    if lm is None:
        raise ValueError('no face found in the picture')
    return im, lm


def portraits_own(mod):
    """{"First Last": when} of the portraits set by hand (`set_portrait`)"""
    import json
    import nhl
    p = os.path.join(nhl.portrait_dir(mod), 'own.json')
    return json.load(open(p)) if os.path.exists(p) else {}


def set_portrait(mod, first, last, data, headshot_url=None):
    """the player's portrait (the game's 64x128 card, studio/portraits, built into the game with the mod) cut from a
    picture (bytes) with NHL.com's framing; None: back to the NHL.com one (from `headshot_url`, when he has one).
    His face is not touched. ValueError: not a picture, or no face in it."""
    import json
    import time
    import nhl
    name = '%s %s' % (first, last)
    pfile = os.path.join(nhl.portrait_dir(mod), nhl.portrait_name(first, last))
    own = portraits_own(mod)
    if data is None:
        if os.path.exists(pfile):
            os.remove(pfile)
        own.pop(name, None)
        if headshot_url and not nhl.fetch_portraits(mod, [dict(first=first, last=last, headshot=headshot_url)], log=lambda *a: None):
            _write_own(mod, own)
            raise ValueError("NHL.com's headshot could not be fetched: he has no portrait now")
    else:
        im, lm = _read_picture(data)
        os.makedirs(os.path.dirname(pfile), exist_ok=True)
        portrait(im, lm).save(pfile)
        own[name] = int(time.time())
    _write_own(mod, own)


def _write_own(mod, own):
    import json
    import nhl
    os.makedirs(nhl.portrait_dir(mod), exist_ok=True)
    with open(os.path.join(nhl.portrait_dir(mod), 'own.json'), 'w') as fh:
        json.dump(own, fh, indent=1)


def set_photo(mod, first, last, data):
    """keeps a picture (its bytes; None: forget it) as the reference the player's face is made from, in place of
    his NHL.com headshot: cut square around the face the way NHL.com frames its headshots (what is outside the
    picture left clear). His portrait is not touched (`set_portrait`). Returns a warning for a picture that will not
    work well, or ''. ValueError: not a picture, or no face in it."""
    import time
    import cv2
    name, key = '%s %s' % (first, last), hitzdata.name_key(first, last)
    known, path = photos(mod), photo_path(mod, key)
    if data is None:
        if os.path.exists(path):
            os.remove(path)
        if known.pop(name, None) is not None:
            _write_photos(mod, known)
        return ''
    im, lm = _read_picture(data)
    fw = float(np.linalg.norm(lm[234, :2] - lm[454, :2]))
    mid = (lm[234, :2] + lm[454, :2]) / 2
    side = int(round(2.3 * fw))
    x0, y0 = int(round(mid[0] - side / 2)), int(round((lm[10, 1] + lm[152, 1]) / 2 - 0.5 * side))
    cut = np.zeros((side, side, 4), np.uint8)
    sx0, sy0, sx1, sy1 = max(x0, 0), max(y0, 0), min(x0 + side, im.shape[1]), min(y0 + side, im.shape[0])
    cut[sy0 - y0:sy1 - y0, sx0 - x0:sx1 - x0] = im[sy0:sy1, sx0:sx1]
    if side > 1024:
        cut = cv2.resize(cut, (1024, 1024), interpolation=cv2.INTER_AREA)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    cv2.imencode('.png', cut)[1].tofile(path)
    known[name] = int(time.time())
    _write_photos(mod, known)
    warn = []
    if abs(lm[1, 0] - mid[0]) / fw > 0.09 or abs(lm[234, 1] - lm[454, 1]) / fw > 0.12:
        warn.append('the face is turned or tilted: one facing the camera works best')
    if fw < 110:
        warn.append('the face is small in the picture (%d pixels wide): it will be soft' % fw)
    return '; '.join(warn)


def make(mod, players, shape=True, sheet=None, log=print, batch=8):
    """players: [{first, last, photo (path or bytes), nhl_id?, donor? (a key: by hand)}]. Writes the mod's head
    and face bundles (the game's entries plus one head and one face per player; earlier made or borrowed entries
    of the mod are kept), each face's master picture in <mod>/studio/faces/ and studio/faces.json. A player
    whose donor was chosen by hand keeps it on a remake unless the call names another ('auto': the closest
    again). Returns {name: details}."""
    import time
    import cv2
    g = game()
    recs = records(mod)
    made, rows, out = {}, [], {}

    def flush():
        if made:
            faces.add(mod, made)
            write_records(mod, recs)
            made.clear()
    for i, p in enumerate(players):
        name = '%s %s' % (p['first'], p['last'])
        key = hitzdata.name_key(p['first'], p['last'])
        old = recs.get('%08x' % key, {})
        want = p.get('donor')                      # a key (hex or int), 'auto', or None: as before
        if want == 'auto':
            want = None
        elif want is None:
            want = int(old['donor'], 16) if old.get('chosen') else None
        elif isinstance(want, str):
            want = int(want, 16)
        r = make_one(p['photo'], donor=want, shape=shape)
        if r is None:
            log('%s: no face found in the picture' % name)
            out[name] = None
            continue
        made[key] = (r['head'], r['face'])
        save_master(mod, key, r['master'])
        recs['%08x' % key] = dict(name=name, nhl_id=p.get('nhl_id'), own=bool(p.get('own')), hands=r['hands'], donor='%08x' % r['donor'], chosen=bool(want is not None and want == r['donor']),
                                  ranked=['%08x' % k for k in r['ranked']], made=int(time.time()))
        out[name] = dict(donor=g.name[r['donor']], z=r['z'], key=key)
        log('%s: hair and sides from %s; most unusual landmark %.1f deviations' % (name, g.name[r['donor']], np.abs(r['z']).max()))
        if sheet:
            dk = r['donor']
            rows.append(np.hstack([cv2.resize(r['rgb'], (TS, TS)), r['small'], render(g, r['pos'], r['small'])[0],
                                   render(g, g.pos[g.keys.index(dk)], g.tex(dk))[0]]))
        if len(made) >= batch:
            flush()
    flush()
    if sheet and rows:
        cv2.imencode('.png', np.vstack(rows)[..., ::-1])[1].tofile(sheet)
    return out


def forget(mod, first, last):
    """the player goes back to the shared head: his entries leave the mod's bundles, his record and master go"""
    key = hitzdata.name_key(first, last)
    faces.remove(mod, [key])
    recs = records(mod)
    if recs.pop('%08x' % key, None) is not None:
        write_records(mod, recs)
    p = os.path.join(hitzdata.MODS, mod, 'studio', 'faces', '%08x.png' % key)
    if os.path.exists(p):
        os.remove(p)


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['template']:
        build_template()
    elif a[:1] == ['calibrate'] and len(a) == 2:
        calibrate(a[1])
    elif a[:1] == ['test'] and len(a) == 2:
        test_shape(a[1])
    elif a[:1] == ['make'] and len(a) >= 3:
        opts = [x for x in a[2:] if x.startswith('--')]
        rest = [x for x in a[2:] if not x.startswith('--') and '=' in x]
        sheet = a[a.index('--sheet') + 1] if '--sheet' in a else None
        ps = []
        for x in rest:
            name, path = x.split('=', 1)
            first, last = faces._split(name)
            ps.append(dict(first=first, last=last, photo=path))
        make(a[1], ps, shape='--no-shape' not in opts, sheet=sheet)
    else:
        print(__doc__)
