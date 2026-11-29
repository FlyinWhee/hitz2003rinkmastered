"""The LZSS used by NHL Hitz 2003's compressed bundles (jerseys\\jerseysComp.cmn, Heads\\FacesComp.cmn).

Ported from the game's streaming decoder (Xbox sub_00147C50; the GameCube build uses the same
scheme). 4 KB window starting at 0, zero-filled. Flags come as 16-bit words, big-endian, read
LSB first: 1 = match, 0 = literal byte. A match is two bytes b0 b1: length (b0 & 15) + 3, source
= absolute window position ((b0 & 0xF0) << 4) | b1.

Compressed bundles are RLTE bundles whose index entries are [hash, offset, unpacked size,
packed size]; each entry decompresses to one texture chunk.
"""
import struct


def decompress(src, out_size):
    win = bytearray(4096)
    out = bytearray()
    wp = 0
    i, n = 0, len(src)
    flags = 1
    while len(out) < out_size and i < n:
        if flags == 1:
            if i + 2 > n:
                break
            flags = (src[i] << 8 | src[i + 1]) | 0x10000
            i += 2
        if flags & 1:
            if i + 2 > n:
                break
            b0, b1 = src[i], src[i + 1]
            i += 2
            ln = (b0 & 15) + 3
            sp = ((b0 & 0xF0) << 4) | b1
            for _ in range(ln):
                c = win[sp]
                win[wp] = c
                out.append(c)
                sp = (sp + 1) & 0xFFF
                wp = (wp + 1) & 0xFFF
        else:
            c = src[i]
            i += 1
            win[wp] = c
            out.append(c)
            wp = (wp + 1) & 0xFFF
        flags >>= 1
    return bytes(out[:out_size])


def compress(data):
    """a valid (greedy, hash-chained) stream for the decoder above"""
    win_mask = 0xFFF
    out = bytearray()
    n = len(data)
    pos = 0
    heads = {}
    tokens = []

    def flush():
        flags = 0
        body = bytearray()
        for k, t in enumerate(tokens):
            if isinstance(t, int):
                body.append(t)
            else:
                flags |= 1 << k
                body += t
        out.extend(((flags >> 8) & 0xFF, flags & 0xFF))
        out.extend(body)
        tokens.clear()

    # window position of data[p] is p & 0xFFF; a match may only reference the last 4096-18 bytes
    while pos < n:
        best_len, best_src = 0, 0
        if pos + 3 <= n:
            key = data[pos:pos + 3]
            cands = heads.get(key)
            if cands:
                for cand in reversed(cands[-16:]):
                    if pos - cand > 4096 - 18:
                        continue
                    ln = 0
                    while ln < 18 and pos + ln < n and data[cand + ln] == data[pos + ln]:
                        ln += 1
                    if ln > best_len:
                        best_len, best_src = ln, cand
                        if ln == 18:
                            break
        if best_len >= 3:
            sp = best_src & win_mask
            tokens.append(bytes((((sp >> 4) & 0xF0) | (best_len - 3), sp & 0xFF)))
            step = best_len
        else:
            tokens.append(data[pos])
            step = 1
        for p in range(pos, min(pos + step, n - 2)):
            heads.setdefault(data[p:p + 3], []).append(p)
        pos += step
        if len(tokens) == 16:
            flush()
    if tokens:
        flush()
    return bytes(out)


def entries(buf, endian):
    """[(hash, offset, unpacked size, packed size)] of a compressed RLTE bundle"""
    e = '<' if endian == 'little' else '>'
    count = struct.unpack_from(e + 'I', buf, 8)[0]
    return [struct.unpack_from(e + '4I', buf, 0x20 + 16 * k) for k in range(count)]


def unpack_all(buf, endian):
    """{hash: unpacked chunk bytes}"""
    return {h: decompress(buf[off:off + packed], size) for h, off, size, packed in entries(buf, endian)}
