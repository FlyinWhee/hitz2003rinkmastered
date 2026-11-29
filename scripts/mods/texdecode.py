"""Decoders for the texture formats the importer compares (numpy, RGBA uint8 arrays).

GameCube CMPR: DXT1 blocks, but big-endian colours, 2-bit indices with the leftmost pixel in the
top bits of each row byte, and the 4x4 blocks grouped into 8x8 tiles (2x2 blocks, row-major)
laid out row-major. Xbox DXT1: standard little-endian blocks in row-major order.
"""
import numpy as np


def _palette(c0, c1):
    """(N,4,4) RGBA palettes for DXT1 blocks with colours c0, c1 (uint16 arrays)"""
    def rgb(c):
        r = (c >> 11) & 31
        g = (c >> 5) & 63
        b = c & 31
        return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1).astype(np.int32)
    p0, p1 = rgb(c0), rgb(c1)
    four = (c0 > c1)[:, None]
    p2 = np.where(four, (2 * p0 + p1) // 3, (p0 + p1) // 2)
    p3 = np.where(four, (p0 + 2 * p1) // 3, 0)
    pal = np.stack([p0, p1, p2, p3], 1)
    alpha = np.full(pal.shape[:2] + (1,), 255, np.int32)
    alpha[:, 3, 0] = np.where(four[:, 0], 255, 0)
    return np.concatenate([pal, alpha], -1).astype(np.uint8)


def _blocks_to_image(px, bw, bh):
    """(bh*bw, 4, 4, 4) block pixels in row-major block order -> (bh*4, bw*4, 4)"""
    return px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)


def dxt1(data, w, h):
    bw, bh = max(w // 4, 1), max(h // 4, 1)
    b = np.frombuffer(data[:bw * bh * 8], dtype=np.uint8).reshape(-1, 8)
    c0 = b[:, 0].astype(np.uint16) | (b[:, 1].astype(np.uint16) << 8)
    c1 = b[:, 2].astype(np.uint16) | (b[:, 3].astype(np.uint16) << 8)
    bits = b[:, 4:8].astype(np.uint32)
    word = bits[:, 0] | (bits[:, 1] << 8) | (bits[:, 2] << 16) | (bits[:, 3] << 24)
    idx = (word[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3       # pixel k = y*4+x
    pal = _palette(c0, c1)
    px = np.take_along_axis(pal, idx[:, :, None].astype(np.int64).repeat(4, 2), 1)
    return _blocks_to_image(px.reshape(-1, 4, 4, 4), bw, bh)[:h, :w]


def cmpr(data, w, h):
    bw, bh = max(w // 4, 1), max(h // 4, 1)
    tw, th = (bw + 1) // 2, (bh + 1) // 2
    b = np.frombuffer(data[:tw * th * 4 * 8], dtype=np.uint8).reshape(-1, 8)
    c0 = (b[:, 0].astype(np.uint16) << 8) | b[:, 1]
    c1 = (b[:, 2].astype(np.uint16) << 8) | b[:, 3]
    rows = b[:, 4:8].astype(np.uint32)                                        # one byte per row
    shifts = (6 - 2 * np.arange(4, dtype=np.uint32))
    idx = ((rows[:, :, None] >> shifts[None, None, :]) & 3).reshape(-1, 16)
    pal = _palette(c0, c1)
    px = np.take_along_axis(pal, idx[:, :, None].astype(np.int64).repeat(4, 2), 1).reshape(-1, 4, 4, 4)
    # tiled order (tile row, tile col, sub y, sub x) -> row-major block order
    px = px.reshape(th, tw, 2, 2, 4, 4, 4).transpose(0, 2, 1, 3, 4, 5, 6).reshape(th * 2 * tw * 2, 4, 4, 4)
    return _blocks_to_image(px, tw * 2, th * 2)[:h, :w]
