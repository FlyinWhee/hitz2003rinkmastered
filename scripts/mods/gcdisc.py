"""Read files from a GameCube disc image (plain .iso/.gcm or compact .ciso).

    python gcdisc.py <image> [list | extract <disc path> <out file>]

CISO: a 0x8000-byte header -- "CISO", u32 block size (LE), then a map of 1-byte flags saying
which blocks are stored -- followed by the stored blocks in order. Missing blocks read as zeros.
GameCube disc: game ID at 0, FST offset/size at 0x424/0x428 (big-endian). FST entries are 12
bytes: flags+name offset (u32: top byte 1 = directory), file offset (or parent), size (or next).
"""
import struct
import sys


class Disc:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(0x8000)
        self.ciso = head[:4] == b'CISO'
        if self.ciso:
            self.block = struct.unpack_from('<I', head, 4)[0]
            self.where = {}
            n = 0
            for i, flag in enumerate(head[8:0x8000]):
                if flag:
                    self.where[i] = 0x8000 + n * self.block
                    n += 1

    def read(self, off, size):
        if not self.ciso:
            self.f.seek(off)
            return self.f.read(size)
        out = bytearray()
        while size > 0:
            b, inner = divmod(off, self.block)
            take = min(size, self.block - inner)
            if b in self.where:
                self.f.seek(self.where[b] + inner)
                out += self.f.read(take)
            else:
                out += bytes(take)
            off += take
            size -= take
        return bytes(out)

    def file(self, path):
        """the bytes of one file, by its disc path (case-insensitive, either slash)"""
        want = path.replace('\\', '/').lower().lstrip('/')
        for p, off, size in self.files():
            if p.replace('\\', '/').lower().lstrip('/') == want:
                return self.read(off, size)
        raise FileNotFoundError(path)

    def files(self):
        """[(path, offset, size)] of every file on the disc"""
        fst_off, fst_size = struct.unpack('>II', self.read(0x424, 8))
        fst = self.read(fst_off, fst_size)
        count = struct.unpack_from('>I', fst, 8)[0]
        names = fst[count * 12:]
        out = []
        dirs = [(count, '')]   # (end index, path prefix)
        i = 1
        while i < count:
            while dirs and i >= dirs[-1][0]:
                dirs.pop()
            w0, a, b = struct.unpack_from('>III', fst, i * 12)
            nm_off = w0 & 0xFFFFFF
            name = names[nm_off:names.index(b'\0', nm_off)].decode('latin-1')
            prefix = dirs[-1][1] if dirs else ''
            if w0 >> 24:
                dirs.append((b, prefix + name + '/'))
            else:
                out.append((prefix + name, a, b))
            i += 1
        return out


if __name__ == '__main__':
    d = Disc(sys.argv[1])
    print('game id', d.read(0, 6).decode('latin-1'), '| ciso' if d.ciso else '')
    if len(sys.argv) < 3 or sys.argv[2] == 'list':
        for path, off, size in d.files():
            print('%10d  %s' % (size, path))
    elif sys.argv[2] == 'extract':
        want = sys.argv[3].lower()
        for path, off, size in d.files():
            if path.lower() == want:
                open(sys.argv[4], 'wb').write(d.read(off, size))
                print('wrote', size, 'bytes')
                break
        else:
            sys.exit('not found: ' + sys.argv[3])
