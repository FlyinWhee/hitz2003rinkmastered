"""Changes to the game's code made before it is recompiled (prepare.py, the recompile stage).

The recompiler turns instruction bytes into C, so a constant changed here is a constant changed in
the generated code. Every patch names the instruction it expects (address and original bytes) and
fails loudly when the XBE is not the one it was written for. Only same-size operand changes:
function boundaries and the analysis stay valid.

    python scripts/xbe_patches.py [--check]     list the patches (and verify them against the XBE)

Patch sets (see docs/SIX_PLAYER.md):
  pads8   the game's hardware pad slots: 4 x 0xB8 bytes at 0x43FF30 (with other globals right
          after them) move to 8 slots at PAD_SLOTS_VA in the free guest memory between the image
          and the toolkit region; the pad layer's loops and bounds go from 4 to 8.
"""
import argparse
import os
import struct
import sys

import capstone
from capstone import x86

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
XBE = os.path.join(ROOT, 'game_files', 'default.xbe')
PATCHED = os.path.join(ROOT, 'analysis', 'patched', 'default.xbe')   # same name: the recompiler checks it against the disassembly

MAX_PADS = 8                    # keep in step with HITZ_PADS_MAX (native/src/hitz_pads.h)
SLOT = 0xB8
OLD_SLOTS = 0x43FF30
OLD_END = OLD_SLOTS + 4 * SLOT  # 0x440210: 0x440218/0x44021C/0x440220 are other globals
PAD_SLOTS_VA = 0x00600000       # keep in step with HITZ_PAD_SLOTS_VA (native/src/hitz_pads.h)
NEW_END = PAD_SLOTS_VA + MAX_PADS * SLOT

# the game's pad layer (its own code around the XAPI calls); loop bounds are only rewritten here
PAD_LAYER = (0x40C60, 0x41AC0)


class Xbe:
    def __init__(self, path):
        self.b = bytearray(open(path, 'rb').read())
        base = struct.unpack_from('<I', self.b, 0x104)[0]
        n, sa = struct.unpack_from('<II', self.b, 0x11C)
        self.secs = []
        for i in range(n):
            o = sa - base + i * 56
            fl, va, vs, ra, rs, na = struct.unpack_from('<6I', self.b, o)
            r = na - base
            name = bytes(self.b[r:self.b.index(b'\0', r)]).decode()
            self.secs.append((name, va, vs, ra, rs))

    def raw(self, va):
        for _, sva, vs, ra, rs in self.secs:
            if sva <= va < sva + rs:
                return ra + va - sva
        raise ValueError('VA %08X not file-backed' % va)

    def text(self):
        for name, va, vs, ra, rs in self.secs:
            if name == '.text':
                return va, bytes(self.b[ra:ra + rs])
        raise ValueError('no .text')


def _sweep(xbe, lo=None, hi=None):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    va, code = xbe.text()
    if lo is not None:
        code = code[lo - va:hi - va]
        va = lo
    # linear sweep, restarting after undecodable bytes (data in .text)
    off = 0
    while off < len(code):
        last = None
        for ins in md.disasm(code[off:], va + off):
            last = ins
            yield ins
        off = (last.address + last.size - va) if last else off + 1
        if last is None:
            continue
        off += 0 if last.address + last.size - va >= len(code) else 1


def _fields(ins):
    """(offset in instruction, value) of its 32-bit displacement and immediate fields"""
    out = []
    if ins.disp_size == 4:
        out.append((ins.disp_offset, struct.unpack_from('<I', ins.bytes, ins.disp_offset)[0], 'disp'))
    if ins.imm_size == 4:
        out.append((ins.imm_offset, struct.unpack_from('<I', ins.bytes, ins.imm_offset)[0], 'imm'))
    return out


def pads8(xbe):
    """[(va, field offset, old u32 or u8, new, size, why)]"""
    patches = []
    seen = set()
    old_bounds = {OLD_END: NEW_END,                       # end of a walk from slot 0
                  0x4402C0: PAD_SLOTS_VA + 0xB0 + MAX_PADS * SLOT,   # walk over +0xB0 (connected)
                  0x4402C4: PAD_SLOTS_VA + 0xB4 + MAX_PADS * SLOT,   # walk over +0xB4 (owner)
                  4 * SLOT: MAX_PADS * SLOT}              # byte offset bound (0x2E0)
    for ins in _sweep(xbe):
        for off, v, kind in _fields(ins):
            key = (ins.address, off)
            if OLD_SLOTS <= v < OLD_END and key not in seen:
                seen.add(key)
                patches.append((ins.address, off, v, PAD_SLOTS_VA + (v - OLD_SLOTS), 4,
                                'pad slot field %+#x' % (v - OLD_SLOTS)))
            elif PAD_LAYER[0] <= ins.address < PAD_LAYER[1] and v in old_bounds and key not in seen:
                seen.add(key)
                patches.append((ins.address, off, v, old_bounds[v], 4, 'pad slot walk bound'))
    # the open loop's counter (sub_00040C80: mov dword ptr [esp + 0xc], 4)
    for ins in _sweep(xbe, 0x40C80, 0x40D20):
        if ins.mnemonic == 'mov' and ins.op_str == 'dword ptr [esp + 0xc], 4':
            patches.append((ins.address, ins.imm_offset, 4, MAX_PADS, 4, 'open loop: ports 0-%d' % (MAX_PADS - 1)))
    return patches


SETS = {'pads8': pads8}


def collect(xbe):
    out = []
    for name, fn in SETS.items():
        for p in fn(xbe):
            out.append((name,) + p)
    return out


def apply(src=XBE, dst=PATCHED, verbose=False):
    xbe = Xbe(src)
    patches = collect(xbe)
    for name, va, off, old, new, size, why in patches:
        r = xbe.raw(va) + off
        fmt = '<I' if size == 4 else '<B'
        cur = struct.unpack_from(fmt, xbe.b, r)[0]
        if cur != old:
            raise RuntimeError('%s patch at %08X+%d: expected %X, found %X' % (name, va, off, old, cur))
        struct.pack_into(fmt, xbe.b, r, new)
        if verbose:
            print('%-6s %08X  %08X -> %08X  %s' % (name, va, old, new, why))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, 'wb') as fh:
        fh.write(xbe.b)
    return patches


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--check', action='store_true', help='apply to a scratch copy only')
    a = ap.parse_args()
    patches = apply(dst=PATCHED, verbose=True)
    print('%d patches -> %s' % (len(patches), PATCHED))


if __name__ == '__main__':
    sys.exit(main())
