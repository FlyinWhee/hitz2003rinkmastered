"""Ed25519 signatures (RFC 8032), pure Python: verifying the update feed needs no extra library.

Slow (a few hundredths of a second a signature) and not constant-time; fine for checking one small
signed file, and for the release script that signs it. Not for anything secret-timing sensitive.
"""
import hashlib

P = 2 ** 255 - 19
L = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
I = pow(2, (P - 1) // 4, P)


def _H(m):
    return hashlib.sha512(m).digest()


def _xrecover(y):
    xx = (y * y - 1) * pow(D * y * y + 1, P - 2, P)
    x = pow(xx, (P + 3) // 8, P)
    if (x * x - xx) % P:
        x = x * I % P
    if x % 2:
        x = P - x
    return x


_BY = 4 * pow(5, P - 2, P) % P
B = (_xrecover(_BY) % P, _BY % P, 1, _xrecover(_BY) * _BY % P)
ZERO = (0, 1, 1, 0)


def _add(p, q):
    x1, y1, z1, t1 = p
    x2, y2, z2, t2 = q
    a = (y1 - x1) * (y2 - x2) % P
    b = (y1 + x1) * (y2 + x2) % P
    c = t1 * 2 * D * t2 % P
    d = z1 * 2 * z2 % P
    e, f, g, h = b - a, d - c, d + c, b + a
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s, p):
    q = ZERO
    while s:
        if s & 1:
            q = _add(q, p)
        p = _add(p, p)
        s >>= 1
    return q


def _enc(p):
    x, y, z, _ = p
    zi = pow(z, P - 2, P)
    x, y = x * zi % P, y * zi % P
    return int.to_bytes(y | ((x & 1) << 255), 32, 'little')


def _dec(s):
    if len(s) != 32:
        raise ValueError('bad point')
    y = int.from_bytes(s, 'little')
    sign = y >> 255
    y &= (1 << 255) - 1
    if y >= P:
        raise ValueError('bad point')
    x = _xrecover(y)
    if (x & 1) != sign:
        x = P - x
    p = (x, y, 1, x * y % P)
    xx, yy = x * x % P, y * y % P
    if (-xx + yy - 1 - D * xx * yy) % P:
        raise ValueError('point not on the curve')
    return p


def _eq(p, q):
    x1, y1, z1, _ = p
    x2, y2, z2, _ = q
    return (x1 * z2 - x2 * z1) % P == 0 and (y1 * z2 - y2 * z1) % P == 0


def _secret(seed):
    h = _H(seed)
    a = int.from_bytes(h[:32], 'little')
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def public_key(seed):
    a, _ = _secret(seed)
    return _enc(_mul(a, B))


def sign(seed, msg):
    a, prefix = _secret(seed)
    A = _enc(_mul(a, B))
    r = int.from_bytes(_H(prefix + msg), 'little') % L
    R = _enc(_mul(r, B))
    k = int.from_bytes(_H(R + A + msg), 'little') % L
    return R + int.to_bytes((r + k * a) % L, 32, 'little')


def verify(public, msg, sig):
    if len(sig) != 64:
        return False
    try:
        A = _dec(public)
        R = _dec(sig[:32])
    except ValueError:
        return False
    s = int.from_bytes(sig[32:], 'little')
    if s >= L:
        return False
    k = int.from_bytes(_H(sig[:32] + public + msg), 'little') % L
    return _eq(_mul(s, B), _add(R, _mul(k, A)))
