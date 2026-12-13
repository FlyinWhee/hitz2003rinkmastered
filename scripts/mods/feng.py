"""NHL Hitz 2003 front-end packages (EA Black Box "FEng", FE/packages.cmn): parse, edit, write.

A package is a tree of chunks: 4-byte tag + u32 length (FEng, PkHd, TypS, TLs, Res, Obj, PkgR,
Targ, MsgN, EDat). Inside objects ('FOb\\xea') and other leaf chunks, fields are 2-byte tag + u16
length (ObjD: Ot type, On name, OP guid/name hash/flags, PA parent guid, St UTF-16 text, ...;
Scrp: scripts; MsgR: message responses Mi/MC then Ri/Ru/Rt triples).

Names hash with the game's FEHash (sub_00172650): h = -1; h = h * 33 + upper(c).

    python feng.py dump <package name> [--from packages.cmn]
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
XBOX_FE = os.path.join(os.environ.get('NHLHITZ_GAME') or os.path.normpath(os.path.join(HERE, '..', '..', 'extracted')), 'FE')


def fehash(s):
    h = 0xFFFFFFFF
    for c in s.encode('latin-1'):
        if 0x61 <= c <= 0x7A:
            c -= 0x20
        h = (h * 33 + c) & 0xFFFFFFFF
    return h


# ---------------------------------------------------------------- big chunks (4-byte tag, u32 length)
class Chunk:
    def __init__(self, tag, data=b'', kids=None):
        self.tag, self.data, self.kids = tag, data, kids

    def build(self):
        body = b''.join(k.build() for k in self.kids) if self.kids is not None else self.data
        return self.tag + struct.pack('<I', len(body)) + body


CONTAINERS = {b'FEn\xe7', b'Obj\xcc'}


def parse_chunks(buf, start=0, end=None):
    end = len(buf) if end is None else end
    out, p = [], start
    while p + 8 <= end:
        tag = buf[p:p + 4]
        ln = struct.unpack_from('<I', buf, p + 4)[0]
        if p + 8 + ln > end:
            raise ValueError('bad chunk %r at %d' % (tag, p))
        if tag in CONTAINERS:
            out.append(Chunk(tag, kids=parse_obj_list(buf, p + 8, p + 8 + ln) if tag == b'Obj\xcc'
                             else parse_chunks(buf, p + 8, p + 8 + ln)))
        else:
            out.append(Chunk(tag, bytes(buf[p + 8:p + 8 + ln])))
        p += 8 + ln
    return out


def parse_obj_list(buf, start, end):
    """the Obj chunk: 'Butn' (u32 count) then FOb objects -- all plain chunks"""
    out, p = [], start
    while p + 8 <= end:
        tag = buf[p:p + 4]
        ln = struct.unpack_from('<I', buf, p + 4)[0]
        out.append(Chunk(tag, bytes(buf[p + 8:p + 8 + ln])))
        p += 8 + ln
    return out


# ---------------------------------------------------------------- small fields (2-byte tag, u16 length)
def fields(data):
    """[(tag, bytes)] of a leaf chunk made of 2-byte-tag fields; nested 4-byte chunks (Scrp, MsgR, ObjD)
    are returned as (tag4, bytes) too"""
    out, p = [], 0
    while p + 4 <= len(data):
        t4 = data[p:p + 4]
        if t4 in (b'ObjD', b'Scrp', b'MsgR'):
            ln = struct.unpack_from('<I', data, p + 4)[0]
            out.append((t4, data[p + 8:p + 8 + ln]))
            p += 8 + ln
            continue
        tag = data[p:p + 2]
        ln = struct.unpack_from('<H', data, p + 2)[0]
        out.append((tag, data[p + 4:p + 4 + ln]))
        p += 4 + ln
    return out


def build_fields(fs):
    out = b''
    for tag, val in fs:
        if len(tag) == 4:
            out += tag + struct.pack('<I', len(val)) + val
        else:
            out += tag + struct.pack('<H', len(val)) + val
    return out


def obj_info(data):
    """name, guid, name hash, text, parent guid of an FOb"""
    info = {}
    for tag, val in fields(data):
        if tag == b'ObjD':
            for t, v in fields(val):
                if t == b'On':
                    info['name'] = v.split(b'\0')[0].decode('latin-1')
                elif t == b'OP':
                    info['guid'], info['hash'] = struct.unpack_from('<II', v)
                elif t == b'PA':
                    info['parent'] = struct.unpack_from('<I', v)[0]
                elif t == b'St':
                    info['text'] = v.decode('utf-16le', 'replace').rstrip('\0')
                elif t == b'Ot':
                    info['type'] = struct.unpack_from('<I', v)[0]
        elif tag == b'MsgR':
            info['msgr'] = msg_responses(val)
        elif tag == b'Scrp':
            for t, v in fields(val):
                if t == b'Sn':
                    info.setdefault('scripts', []).append(v.split(b'\0')[0].decode('latin-1'))
    return info


def msg_responses(val):
    """[(message hash, [(kind, value, target)])]"""
    out, cur = [], None
    trip = {}
    for t, v in fields(val):
        n = struct.unpack_from('<I', v)[0] if len(v) >= 4 else None
        if t == b'Mi':
            cur = (n, [])
            out.append(cur)
        elif t == b'Ri':
            trip = {'kind': n}
        elif t == b'Ru':
            trip['value'] = n
        elif t == b'Rt':
            trip['target'] = n
            cur[1].append((trip.get('kind'), trip.get('value'), n))
    return out


# ---------------------------------------------------------------- packages.cmn
def bundle_packages(path=None):
    """{package name: bytes} from FE/packages.cmn (an uncompressed RLTE bundle)"""
    path = path or os.path.join(XBOX_FE, 'packages.cmn')
    b = open(path, 'rb').read()
    count = struct.unpack_from('<I', b, 8)[0]
    out = {}
    for k in range(count):
        h, off, size, _ = struct.unpack_from('<4I', b, 0x20 + 16 * k)
        d = b[off:off + size]
        i = d.find(b'.fng\0')
        j = d.rfind(b'\0', 0, i) + 1
        name = d[j:i + 4].decode('latin-1')
        out[name] = (h, d)
    return out


def write_bundle(pkgs):
    """{name: (hash, bytes)} -> RLTE bytes, in the given (the disc's) order; the game searches the
    index linearly, so the order is kept as it was rather than sorted"""
    ents = list(pkgs.values())
    head = 0x20 + 16 * len(ents)
    out = bytearray(b'RLTE' + struct.pack('<II', head - 8, len(ents)) + b'\0' * 20)
    off = head
    idx, blobs = [], []
    for h, d in ents:
        pad = d + b'\0' * (-len(d) % 4)
        idx.append(struct.pack('<IIII', h, off, len(d), 0))
        blobs.append(pad)
        off += len(pad)
    return bytes(out) + b''.join(idx) + b''.join(blobs)


def message_names(pkg_chunks):
    names = {}
    for c in pkg_chunks[0].kids:
        if c.tag == b'MsgN':
            for t, v in fields(c.data):
                if t == b'MN':
                    s = v.split(b'\0')[0].decode('latin-1')
                    names[fehash(s)] = s
    return names


def dump(name, path=None):
    pkgs = bundle_packages(path)
    h, d = pkgs[name]
    pk = parse_chunks(d)
    assert b''.join(c.build() for c in pk) == d, 'round trip differs'
    names = message_names(pk)
    objs = []
    for c in pk[0].kids:
        if c.tag == b'Obj\xcc':
            for o in c.kids:
                if o.tag == b'FOb\xea':
                    objs.append(obj_info(o.data))
                else:
                    print('[%s] %s' % (o.tag, o.data.hex(' ')))
    guid = {o.get('guid'): o.get('name') for o in objs}
    for o in objs:
        for s in o.get('scripts', []):
            names.setdefault(fehash(s), 'script:' + s)
    nm = lambda v: names.get(v, guid.get(v, hex(v) if v is not None else '-'))
    for o in objs:
        print('%-26s guid %05x parent %-6s text %r scripts %s' % (o.get('name'), o.get('guid', 0), hex(o.get('parent', 0)),
                                                                 o.get('text'), o.get('scripts')))
        for m, rs in o.get('msgr', []):
            print('      on %-26s -> %s' % (nm(m), ', '.join('%d:%s@%s' % (k, nm(v), guid.get(t, hex(t))) for k, v, t in rs)))
    for c in pk[0].kids:
        if c.tag == b'PkgR':
            print('package responses:')
            for m, rs in msg_responses(c.data):
                print('      on %-26s -> %s' % (nm(m), ', '.join('%d:%s@%s' % (k, nm(v), guid.get(t, hex(t))) for k, v, t in rs)))
        if c.tag == b'Targ':
            print('targets:')
            for t, v in fields(c.data):
                if t == b'Mt':
                    vals = struct.unpack('<%dI' % (len(v) // 4), v)
                    print('      %-26s -> %s' % (nm(vals[0]), [guid.get(g, hex(g)) for g in vals[1:]]))


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('cmd', choices=['dump'])
    ap.add_argument('name')
    ap.add_argument('--from', dest='src')
    a = ap.parse_args()
    dump(a.name, a.src)
