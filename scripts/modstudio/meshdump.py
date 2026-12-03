"""Read the renderer's draw captures (RECOMP_MESH_DUMP, backend_d3d11.c mesh_dump): per draw the
vertex program's constants, the attribute layout, the indices and the raw vertices, with the keys of
its textures. Used to learn how the game builds and places a model (the Choose Jerseys skater, his
helmet) instead of guessing it.

    python meshdump.py <capture dir> [flip]      lists one frame's draws (the last captured one)
"""
import glob
import os
import struct
import sys

import numpy as np

MAGIC = 0x3148534D                          # 'MSH1'
OFF_CONST, OFF_ATTR, OFF_IMM, OFF_IDX = 0, 3072, 3328, 3584
# NV097_SET_VERTEX_DATA_ARRAY_FORMAT types
T_UB_D3D, T_S1, T_F, T_UB_OGL, T_S32K, T_CMP = 0, 1, 2, 4, 5, 6


def read(path):
    b = open(path, 'rb').read()
    magic, flip, n, nidx, nblock, ff, valid = struct.unpack('<7I', b[:28])
    if magic != MAGIC:
        raise ValueError(path)
    keys = struct.unpack('<4Q', b[28:60])
    blk = b[60:60 + nblock]
    C = np.frombuffer(blk[:3072], '<f4').reshape(192, 4)
    ad = np.frombuffer(blk[OFF_ATTR:OFF_ATTR + 256], '<u4').reshape(16, 4)
    imm = np.frombuffer(blk[OFF_IMM:OFF_IMM + 256], '<f4').reshape(16, 4)
    idx = np.frombuffer(blk[OFF_IDX:OFF_IDX + 4 * nidx], '<u4')
    return dict(path=path, flip=flip, n=n, nidx=nidx, ff=ff, keys=[k if valid >> i & 1 else 0 for i, k in enumerate(keys)],
                C=C, ad=ad, imm=imm, idx=idx, blk=blk)


def attr(d, slot, count=None):
    """attribute `slot` of every vertex the indices reach, as floats (n x size)"""
    addr, stride, ts, isconst = (int(v) for v in d['ad'][slot])
    typ, size = ts & 0xFF, ts >> 8 & 0xFF
    n = int(d['idx'].max()) + 1 if count is None else count
    if isconst or not size:
        return np.tile(d['imm'][slot], (n, 1))
    blk = d['blk']
    out = np.zeros((n, size if typ != T_CMP else 3), np.float32)
    for i in range(n):
        a = (addr + i * stride) % len(blk)
        if typ == T_F:
            out[i] = struct.unpack_from('<%df' % size, blk, a)
        elif typ in (T_UB_OGL, T_UB_D3D):
            v = np.frombuffer(blk, np.uint8, size, a).astype(np.float32) / 255.0
            out[i] = v if typ == T_UB_OGL or size < 3 else v[[2, 1, 0, 3][:size]]
        elif typ == T_S1:
            out[i] = np.frombuffer(blk, '<i2', size, a).astype(np.float32) / 32767.0
        elif typ == T_S32K:
            out[i] = np.frombuffer(blk, '<i2', size, a).astype(np.float32)
        elif typ == T_CMP:
            w = struct.unpack_from('<I', blk, a)[0]
            x, y, z = w & 0x7FF, w >> 11 & 0x7FF, w >> 22 & 0x3FF
            out[i] = [(x - 2048 if x > 1023 else x) / 1023.0, (y - 2048 if y > 1023 else y) / 1023.0,
                      (z - 1024 if z > 511 else z) / 511.0]
    return out


def layout(d):
    out = []
    for s in range(16):
        addr, stride, ts, isconst = (int(v) for v in d['ad'][s])
        if not isconst and ts >> 8 & 0xFF:
            out.append((s, stride, ts & 0xFF, ts >> 8 & 0xFF))
    return out


def frame(cap, flip=None):
    fs = sorted(glob.glob(os.path.join(cap, 'mesh_*.bin')))
    flips = sorted({int(os.path.basename(f).split('_')[1]) for f in fs})
    flip = flips[-1] if flip is None else flip
    return [read(f) for f in fs if int(os.path.basename(f).split('_')[1]) == flip]


if __name__ == '__main__':
    for d in frame(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else None):
        print(d['n'], d['nidx'], 'ff' if d['ff'] else 'vp', ['%016X' % k if k else '-' for k in d['keys']], layout(d))
