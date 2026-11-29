"""Decode GameCube and Xbox NHL Hitz 2003 texture chunks to RGBA, and write Xbox chunks and bundles.

GameCube (big-endian, tiled):  CMPR ('DXT1'), C8 ('PAL8': 8x4 tiles of indices + RGB5A3 palette),
                               RGB5A3 ('3555', 4x4 tiles), RGBA8 ('8888', 4x4 tiles, AR then GB).
Xbox (little-endian):          DXT1/DXT3 (linear blocks), A8R8G8B8 ('8888', linear BGRA),
                               A1R5G5B5 ('1555', linear) -- these bundles are not swizzled.
Chunk tail word (after the format tag): 0xFF, alpha type (0 none, 1 one-bit, 2 full), 0, extra mip
levels; level 0 follows. GameCube PAL8 tails carry the palette size instead: ff 02 <count-1> 00, then
4 more bytes, then the indices, then the palette (32-byte aligned).

Bundles ('RLTE'): 'RLTE', u32 (index end - 8), u32 count, 20 zero bytes, then per entry
u32 name hash, u32 offset, u32 size (chunk incl. its 8-byte header), u32 0 -- sorted by hash --
then the chunks. The name hash is the same on both consoles, so a GameCube entry's hash is reused.
"""
import struct

import numpy as np

from img_chunks import chunks
from texdecode import cmpr, dxt1


# ---------------------------------------------------------------- helpers
def _rgb5a3(v):
    v = v.astype(np.uint32)
    opaque = (v & 0x8000) != 0
    r = np.where(opaque, ((v >> 10) & 31) * 255 // 31, ((v >> 8) & 15) * 17)
    g = np.where(opaque, ((v >> 5) & 31) * 255 // 31, ((v >> 4) & 15) * 17)
    b = np.where(opaque, (v & 31) * 255 // 31, (v & 15) * 17)
    a = np.where(opaque, 255, ((v >> 12) & 7) * 255 // 7)
    return np.stack([r, g, b, a], -1).astype(np.uint8)


def _untile(tiles, w, h, tw, th):
    """(ntiles, th, tw, C) tiles in row-major tile order -> (h, w, C)"""
    nx, ny = (w + tw - 1) // tw, (h + th - 1) // th
    img = tiles.reshape(ny, nx, th, tw, -1).transpose(0, 2, 1, 3, 4).reshape(ny * th, nx * tw, -1)
    return img[:h, :w]


def _swizzle_index(w, h):
    """NV2A swizzle: linear index -> swizzled position (bits of x and y interleaved, x first)"""
    xs, ys = np.meshgrid(np.arange(w), np.arange(h))
    out = np.zeros((h, w), dtype=np.int64)
    bit, xb, yb = 0, 1, 1
    while xb < w or yb < h:
        if xb < w:
            out |= ((xs & xb) != 0).astype(np.int64) << bit
            bit += 1
            xb <<= 1
        if yb < h:
            out |= ((ys & yb) != 0).astype(np.int64) << bit
            bit += 1
            yb <<= 1
    return out


# ---------------------------------------------------------------- GameCube decoding
def gc_decode(buf, c):
    """RGBA (h, w, 4) of a GameCube chunk, or None for an unsupported format"""
    w, h, fmt, start, end = c['w'], c['h'], c['fmt'].upper(), c['hdr_end'], c['end']
    if fmt.startswith('DXT1'):
        n = max(w, 8) * max(h, 8) // 2
        return cmpr(buf[end - n:end] if end - n >= start else buf[start + 8:start + 8 + n], w, h)
    if fmt.startswith('PAL8'):
        count = buf[start + 2] + 1
        idx_at = start + 8
        n = ((w + 7) // 8 * 8) * ((h + 3) // 4 * 4)
        idx = np.frombuffer(buf[idx_at:idx_at + n], dtype=np.uint8)
        pal_at = idx_at + n
        pal = _rgb5a3(np.frombuffer(buf[pal_at:pal_at + count * 2], dtype='>u2'))
        if len(pal) < 256:
            pal = np.concatenate([pal, np.zeros((256 - len(pal), 4), np.uint8)])
        tiles = idx.reshape(-1, 4, 8)
        return pal[_untile(tiles[..., None], w, h, 8, 4)[..., 0]]
    if fmt.startswith('3555'):
        n = ((w + 3) // 4 * 4) * ((h + 3) // 4 * 4) * 2
        v = np.frombuffer(buf[start + 8:start + 8 + n], dtype='>u2').reshape(-1, 4, 4)
        return _untile(_rgb5a3(v), w, h, 4, 4)
    if fmt.startswith('8888'):
        nt = ((w + 3) // 4) * ((h + 3) // 4)
        t = np.frombuffer(buf[start + 8:start + 8 + nt * 64], dtype=np.uint8).reshape(nt, 2, 16, 2)
        a, r, g, b = t[:, 0, :, 0], t[:, 0, :, 1], t[:, 1, :, 0], t[:, 1, :, 1]
        rgba = np.stack([r, g, b, a], -1).reshape(nt, 4, 4, 4)
        return _untile(rgba, w, h, 4, 4)
    return None


# ---------------------------------------------------------------- Xbox decoding
def xb_decode(buf, c):
    w, h, fmt, s = c['w'], c['h'], c['fmt'].upper(), c['hdr_end'] + 4
    if fmt.startswith('DXT1'):
        return dxt1(buf[s:s + w * h // 2], w, h)
    if fmt.startswith('DXT3'):
        return dxt3(buf[s:s + w * h], w, h)
    if fmt.startswith('8888') or fmt.startswith('1555'):
        bpp = 4 if fmt.startswith('8888') else 2
        raw = np.frombuffer(buf[s:s + w * h * bpp], dtype=np.uint8 if bpp == 4 else '<u2')
        if bpp == 4:
            px = raw.reshape(h, w, 4)                      # B G R A, linear
            return np.stack([px[..., 2], px[..., 1], px[..., 0], px[..., 3]], -1)
        v = raw.reshape(h, w).astype(np.uint32)
        return np.stack([((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31,
                         np.where(v & 0x8000, 255, 0)], -1).astype(np.uint8)
    return None


def dxt3(data, w, h):
    img = dxt1(bytes(b for i in range(0, len(data), 16) for b in data[i + 8:i + 16]), w, h).copy()
    a = np.frombuffer(data, dtype=np.uint8).reshape(-1, 16)[:, :8]
    nib = np.stack([a & 15, a >> 4], -1).reshape(-1, 16) * 17
    bw = max(w // 4, 1)
    blocks = nib.reshape(-1, 4, 4)
    alpha = blocks.reshape(h // 4, bw, 4, 4).transpose(0, 2, 1, 3).reshape(h, w)
    img[..., 3] = alpha
    return img


# ---------------------------------------------------------------- Xbox writing
def cmpr_to_dxt1(data, w, h):
    """GameCube CMPR level 0 -> Xbox DXT1 level 0 (lossless re-arrangement)"""
    bw, bh = max(w // 4, 1), max(h // 4, 1)
    tw, th = (bw + 1) // 2, (bh + 1) // 2
    b = np.frombuffer(data[:tw * th * 32], dtype=np.uint8).reshape(th, tw, 2, 2, 8)
    b = b.transpose(0, 2, 1, 3, 4).reshape(th * 2, tw * 2, 8)[:bh, :bw].reshape(-1, 8).copy()
    out = np.empty_like(b)
    out[:, 0], out[:, 1], out[:, 2], out[:, 3] = b[:, 1], b[:, 0], b[:, 3], b[:, 2]   # colours to LE
    rows = b[:, 4:8].astype(np.uint32)
    word = np.zeros(len(b), dtype=np.uint32)
    for y in range(4):
        for x in range(4):
            word |= ((rows[:, y] >> (6 - 2 * x)) & 3) << (2 * (y * 4 + x))
    out[:, 4:8] = word.view(np.uint8).reshape(-1, 4)
    return out.tobytes()


def rgba_to_xb8888(img):
    """linear B G R A (the game's 8888 textures are not swizzled)"""
    return np.ascontiguousarray(np.stack([img[..., 2], img[..., 1], img[..., 0], img[..., 3]], -1)).tobytes()


def rgba_to_xb1555(img):
    """linear little-endian A1R5G5B5, as the original portraits"""
    i = img.astype(np.uint16)
    v = ((i[..., 3] >= 128).astype(np.uint16) << 15) | ((i[..., 0] >> 3) << 10) | ((i[..., 1] >> 3) << 5) | (i[..., 2] >> 3)
    return v.astype('<u2').tobytes()


def xb_chunk(name, crc, w, h, fmt, alpha, data):
    """an Xbox 'XImg' chunk with level 0 only, padded to 4 bytes"""
    nm = name.encode('latin-1') + b'\0'
    body = struct.pack('<I', len(nm)) + nm + struct.pack('<III', crc, w, h) + fmt.encode()[::-1] \
        + bytes([0xFF, alpha, 0, 0]) + data
    body += b'\0' * (-(len(body) + 8) % 4)
    return b'gmIX' + struct.pack('<I', len(body)) + body


def gc_to_xb_chunk(buf, c):
    """the Xbox chunk for a GameCube chunk: DXT1 stays DXT1, everything else becomes 8888"""
    w, h = c['w'], c['h']
    if c['fmt'].upper().startswith('DXT1'):
        n = max(w, 8) * max(h, 8) // 2
        data = cmpr_to_dxt1(buf[c['end'] - n:c['end']], w, h)
        img = cmpr(buf[c['end'] - n:c['end']], w, h)
        alpha = 1 if (img[..., 3] < 255).any() else 0
        return xb_chunk(c['name'], c['crc'], w, h, 'DXT1', alpha, data)
    img = gc_decode(buf, c)
    if img is None:
        return None
    return xb_chunk(c['name'], c['crc'], w, h, '8888', 2, rgba_to_xb8888(img))


def build_bundle(entries):
    """entries: [(name hash, chunk bytes)] -> an Xbox 'RLTE' bundle"""
    entries = sorted(entries, key=lambda e: e[0])
    head = 0x20 + 16 * len(entries)
    out = bytearray(b'RLTE' + struct.pack('<II', head - 8, len(entries)) + b'\0' * 20)
    off = head
    for crc, ch in entries:
        out += struct.pack('<IIII', crc, off, len(ch), 0)
        off += len(ch)
    for _, ch in entries:
        out += ch
    return bytes(out)
