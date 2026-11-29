"""Find NHL Hitz 2003 texture chunks in game files.

Both consoles store textures in tagged chunks inside the texture banks, models and bundles:
  GameCube: 'DImg' (big-endian), Xbox: 'XImg' (little-endian, so the bytes read 'gmIX').
  +0  magic            +4  u32 chunk size (bytes after this field)
  +8  u32 name length  +12 name (NUL-padded, the original .tga file name)
  then u32 checksum, u32 width, u32 height, 4-byte format tag ('DXT1'; on Xbox reversed '1TXD'),
  then the rest of the header; the pixel data ends the chunk.

    python img_chunks.py <file> [...]     survey: name, size, format, header size per chunk
"""
import struct
import sys

MAGIC = {b'DImg': '>', b'gmIX': '<'}


def chunks(buf):
    """yield dict(name, w, h, fmt, hdr, data_off, end, endian) for every image chunk in buf"""
    for magic, e in MAGIC.items():
        pos = buf.find(magic)
        while pos >= 0:
            try:
                size, nlen = struct.unpack_from(e + 'II', buf, pos + 4)
                end = pos + 8 + size
                if 0 <= nlen <= 256:
                    name = buf[pos + 12:pos + 12 + nlen].split(b'\0')[0].decode('latin-1')
                    q = pos + 12 + nlen
                    if nlen == 0 and e == '>':
                        # unnamed GameCube chunks (jerseys) pad the header with zeros up to the checksum
                        while q < pos + 64 and struct.unpack_from('>I', buf, q)[0] == 0:
                            q += 4
                    crc, w, h = struct.unpack_from(e + 'III', buf, q)
                    tag = buf[q + 12:q + 16]
                    fmt = (tag if e == '>' else tag[::-1]).decode('latin-1', 'replace')
                    if 0 < w <= 4096 and 0 < h <= 4096 and end <= len(buf):
                        yield dict(name=name, w=w, h=h, fmt=fmt, crc=crc, hdr_end=q + 16,
                                   start=pos, end=end, endian=e)
            except struct.error:
                pass
            pos = buf.find(magic, pos + 4)


if __name__ == '__main__':
    for path in sys.argv[1:]:
        buf = open(path, 'rb').read()
        for c in chunks(buf):
            print('%-28s %4dx%-4d %-5s data %6d  hdr-tail %d' % (c['name'], c['w'], c['h'], c['fmt'],
                  c['end'] - c['hdr_end'], 0))
