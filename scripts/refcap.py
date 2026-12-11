"""Read a bug capture (F12 in game; backend_d3d11.c bugcap_frame): the ref's draws, one per frame he
was drawn, from ref_ring.bin in %LOCALAPPDATA%\\NHLHitz2003\\bugcap\\<date-time>\\.

    python refcap.py <capture dir> [every]     a line per `every`-th frame (default 10) and the gaps

Each entry keeps the vertex program's 192 constants. The ref's skeleton: rows 96..176, 3 rows per bone
(a 3x4 matrix, translation in the w column); rows 177..179 the camera's. A line shows the flip, his draws
that frame and his first bone's translation, so a slide off the faceoff shows as a steady drift.
"""
import os
import sys

import numpy as np

MAGIC = 0x31434652      # 'RFC1'


def read(d):
    b = open(os.path.join(d, 'ref_ring.bin'), 'rb').read()
    magic, n, es, flip = np.frombuffer(b[:16], '<u4')
    if magic != MAGIC:
        raise ValueError('not a ref ring: ' + d)
    e = np.frombuffer(b[16:16 + int(n) * int(es)], np.uint8).reshape(int(n), int(es))
    hdr = e[:, :16].copy().view('<u4')                  # flip, draw number, index count, his draws
    c = e[:, 16:16 + 3072].copy().view('<f4').reshape(int(n), 192, 4)
    return dict(flip=int(flip), hdr=hdr, c=c)


def bone(c, k):
    """bone k's translation (the w column of its 3 rows)"""
    return c[:, 96 + 3 * k:99 + 3 * k, 3]


def main():
    d = sys.argv[1]
    every = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    r = read(d)
    h, c = r['hdr'], r['c']
    print('capture at flip %d: %d frames with the ref, flips %d..%d' % (r['flip'], len(h), h[0, 0], h[-1, 0]))
    t = bone(c, 0)
    for i in range(len(h)):
        gap = i and h[i, 0] - h[i - 1, 0] > 1
        if gap:
            print('  -- not drawn for %d frames' % (h[i, 0] - h[i - 1, 0] - 1))
        if gap or i % every == 0 or i == len(h) - 1:
            print('flip %6d  draws %2d  bone0 %8.3f %8.3f %8.3f' % (h[i, 0], h[i, 3], *t[i]))


if __name__ == '__main__':
    main()
