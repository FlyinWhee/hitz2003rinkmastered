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


FMT = {1: '<B', 2: '<H', 4: '<I'}


def _decode(xbe, va):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    r = xbe.raw(va)
    for ins in md.disasm(bytes(xbe.b[r:r + 16]), va):
        return ins
    raise ValueError('cannot decode %08X' % va)


def _operand(xbe, va, kind, old, new, why):
    """patch the immediate (kind 'imm') or displacement ('disp') of the instruction at va"""
    ins = _decode(xbe, va)
    off, size = (ins.imm_offset, ins.imm_size) if kind == 'imm' else (ins.disp_offset, ins.disp_size)
    if size not in FMT:
        raise RuntimeError('%08X %s %s: %s field of size %d' % (va, ins.mnemonic, ins.op_str, kind, size))
    mask = (1 << (8 * size)) - 1
    cur = struct.unpack_from(FMT[size], ins.bytes, off)[0]
    if cur != (old & mask):
        raise RuntimeError('%08X %s %s: expected %s %X, found %X' % (va, ins.mnemonic, ins.op_str, kind, old, cur))
    if new & mask != new:
        raise RuntimeError('%08X %s %s: %X does not fit the %d-byte field' % (va, ins.mnemonic, ins.op_str, new, size))
    return (va, off, cur, new, size, why)


# --- players8: the controller layer and the choose-teams screen, 4 -> 8 controllers -------------
# The game caps a team at 3 humans, so this gives 3v3 (6 players); the FE packages and much of the
# shared code are already 8 wide (docs/SIX_PLAYER.md). On by default (HITZ_PLAYERS8=0 leaves it out); the
# player count is capped at run time by [input] players (hitz_pads.c).

# loops and guards over controllers: `cmp x, 4` (or a 4 counter) -> 8
CONTROLLER_LOOPS = {
    0x139CB2: 'controller factory: create 8',
    0x1802FC: 'first active controller', 0x1805EC: 'first active controller',
    0x18067C: 'controller scan', 0x1806FC: 'controller scan', 0x18077C: 'controller scan',
    0x1807FC: 'controller scan', 0x18087C: 'controller scan', 0x18093C: 'controller scan',
    0x1809EC: 'controller scan', 0x180A9C: 'controller scan', 0x1812DC: 'controller scan',
    0x181520: 'controller scan', 0x181C40: 'controller scan', 0x181DF0: 'controller scan',
    0x0D9154: 'session teams vs controllers', 0x0D916A: 'session teams: any assigned',
    0x0D9170: 'session teams: any assigned (bound)',
    0x0C942F: 'choose sides (mini games): PAD 1-8 set up (pads 5-8 kept absent: gen_patches.py)',
    0x0C96BA: 'choose sides (mini games): connected pads before this one',
    0x11F55A: 'controller overlay: connected count',
    0x0E04E7: 'pause > controllers: list entry -> controller', 0x0E1022: 'pause > controllers: vibration owner',
    0x11EF1E: 'user control: slot has a controller', 0x11F50D: 'user control: update controllers',
    0x11F804: 'user control: per pad (stack counter)', 0x11FA87: 'user control: per pad (stack counter)',
    0x11FDC2: 'user control: per pad (stack counter)',
    0x07D2ED: 'team update: bind every controller on this team',
    # choose teams (0xDB8F0-0xDF0F0)
    0x0DBB4E: 'choose teams: session teams per controller', 0x0DBB55: 'choose teams: (bound)',
    0x0DBBBA: 'choose teams: controllers', 0x0DBC34: 'choose teams: slot has a controller',
    0x0DC319: 'choose teams: per-pad records', 0x0DC529: 'choose teams: pad mask',
    0x0DCD3F: 'choose teams: per pad', 0x0DD72A: 'choose teams: per pad', 0x0DD892: 'choose teams: per pad',
    0x0DDB89: 'choose teams: per pad', 0x0DDBF1: 'choose teams: pads ready', 0x0DDE8A: 'choose teams: per pad',
    0x0DE429: 'choose teams: per pad', 0x0DE4DF: 'choose teams: per pad', 0x0DE514: 'choose teams: per pad',
    0x0DE592: 'choose teams: per pad', 0x0DE65C: 'choose teams: per pad',
    0x0DE731: 'choose teams ctor: per-pad entries', 0x0DE81C: 'choose teams ctor: per pad',
    0x0DE839: 'choose teams ctor: per pad', 0x0DE8B2: 'choose teams ctor: session teams = none',
    0x0DD252: 'choose teams: per-pad update (stack counter)', 0x0DDF26: 'choose teams: per pad (stack counter)',
    0x0DF068: 'choose teams: pad mask (stack counter)',
    0x0DE6CE: 'choose teams ctor: per-pad records (vector count)',
    0x0DE704: 'choose teams ctor: per-pad groups (vector count)',
}

CT_LO, CT_HI = 0xDB8F0, 0xDF0F0          # the choose-teams screen's code
CT_SKIP = {0xDDC46,                        # add ebp, 0x5c8 on the user records, not the screen
           0xDD225}                        # an index+1 trick on state[] (0x5C3 is also flag[3]): by hand
CT_OLD_SIZE, CT_NEW_SIZE = 0xB58, 0x1670
# its 4-wide per-pad fields move past the old end, 8 wide (the connected flags at +0x5BC were
# already 8 wide but overlapped the next array)
CT_MOVES = [  # (old start, old end, new start)
    (0x5BC, 0x5C0, 0xB58),    # connected[8] (only its base is named)
    (0x5C0, 0x5C4, 0xB60),    # flag[8]
    (0x5C4, 0x5C8, 0xB68),    # state[8]
    (0x5C8, 0x628, 0xB70),    # records 8 x 0x18
    (0x628, 0xAD8, 0xC30),    # UI groups 8 x 0x12C
    (0xAE0, 0xB20, 0x1590),   # names 8 x 0x10
    (0xB24, 0xB54, 0x1610),   # entries 8 x 0xC
]


# code walking the state[] array reaches connected[] and flag[] at fixed distances, which were 4 apart
CT_RELATIVE = {0x0DD270: (0xF8, 0xF0), 0x0DD293: (0xF8, 0xF0), 0x0DDF34: (0xF8, 0xF0),   # [state - 8] -> -16
               0x0DF082: (0xFC, 0xF8)}                                                     # [state - 4] -> -8


UC_MOVES = [  # pause > user control: (old start, old end, new start); +0x1A4..+0x1D4 are four
    (0x19C, 0x1A0, 0x1D8),    # connected[8]          lists of 3 slots (a team's 3 skaters), not per pad
    (0x1A0, 0x1A4, 0x1E0),    # state[8]
]
UC_LO, UC_HI = 0x11EE70, 0x120400
UC_SKIP = {0x11FA3A}                       # an index+1 trick on state[], patched by hand
UC_OLD_SIZE, UC_NEW_SIZE = 0x1D8, 0x1E8


def _uc_move(v):
    for lo, hi, new in UC_MOVES:
        if lo <= v < hi:
            return new + (v - lo)
    return None


def _ct_move(v):
    for lo, hi, new in CT_MOVES:
        if lo <= v < hi:
            return new + (v - lo)
    return None


# the game's input module (0x1310xx-0x1322xx, read by FEng through 134530): every per-pad table is
# 4 wide, in one block of globals. It moves, in the same order and 8 wide, to free guest memory
# after the pad slots (keep clear of HITZ_PAD_SLOTS_VA .. +0x5C0).
INPUT_MOVES = [  # (old start, old end, new start); entries are 0x38-byte records or dwords
    (0x490DB8, 0x490E98, 0x600800), (0x490E98, 0x490F78, 0x6009C0), (0x490F78, 0x491058, 0x600B80),
    (0x491058, 0x491138, 0x600D40),                     # 4 x 0x38 -> 8 x 0x38 each
    (0x491138, 0x491148, 0x600F00),                     # pad bit (1, 2, 4, 8 ...)
    (0x491148, 0x491158, 0x600F20), (0x491158, 0x491168, 0x600F40),   # stick words
    (0x491168, 0x491178, 0x600F60), (0x491178, 0x491188, 0x600F80),
    (0x491188, 0x491198, 0x600FA0), (0x491198, 0x4911A8, 0x600FC0),   # button words
]
INPUT_END = 0x600FE0


def _input_move(v):
    for lo, hi, new in INPUT_MOVES:
        if lo <= v < hi:
            return new + (v - lo)
    return None


def players8(xbe):
    p = []
    # the input module's tables
    for ins in _sweep(xbe):
        if ins.mnemonic == 'call' or ins.mnemonic.startswith(('j', 'loop')):
            continue
        for off, v, kind in _fields(ins):
            n = _input_move(v)
            if n is not None:
                p.append((ins.address, off, v, n, 4, 'input module: %#x -> %#x' % (v, n)))
    for va in (0x1313D3, 0x1313DF, 0x1313EB):
        p.append(_operand(xbe, va, 'imm', 0x38, 0x70, 'input module: clear 8 records (dwords)'))
    for va, why in ((0x131EF6, 'input module: per-pad update'), (0x1316F1, 'input module: any pad'),
                    (0x0C8BFD, 'pause screen: per pad'), (0x0FBBE3, 'main menu: per pad')):
        p.append(_operand(xbe, va, 'imm', 4, 8, why))
    # the controller manager: 4 pointers + a flag (+0x10) -> 8 pointers + the flag at +0x20
    p.append(_operand(xbe, 0x08F2A5, 'imm', 0x14, 0x24, 'controller manager: 0x24 bytes'))
    p.append(_operand(xbe, 0x139C7A, 'disp', 0x10, 0x20, 'controller manager: flag to +0x20'))
    p.append(_operand(xbe, 0x1399F5, 'disp', 0x10, 0x20, 'controller manager: flag read (sub_001399F0)'))
    p.append(_operand(xbe, 0x0D9F48, 'imm', 0x64, 0x74, 'choose players: place 8 pads (offset walk 0x54 + 4 * pad)'))
    # walks over the session's teams (8 wide at +0x14) with an offset register 0x14 .. 0x24 -> 0x34
    for va in (0x0C86D7, 0x0C97EC, 0x0CB2C4, 0x0CB312, 0x0CD674, 0x0D965D, 0x0DC003, 0x0DE288,
               0x0FB9E5, 0x0FE08B, 0x132D05, 0x1900A8, 0x1ABE74, 0x1ABEB4, 0x1ABF54, 0x1ABF94):
        p.append(_operand(xbe, va, 'imm', 0x24, 0x34, 'session teams: walk 8 pads (+0x14 .. +0x33)'))
    # loops that walk the controller pointers by byte offset: `cmp x, 0x10` -> 0x20
    for va, why in ((0x131329, 'any controller: button (OR over all)'), (0x131369, 'any controller: button (OR over all)'),
                    (0x1313A9, 'any controller: button (OR over all)'), (0x139C33, 'controller manager update (re-binds pads)'),
                    (0x148271, 'controllers on a team')):
        p.append(_operand(xbe, va, 'imm', 0x10, 0x20, why))
    for va, why in sorted(CONTROLLER_LOOPS.items()):
        ins = _decode(xbe, va)
        p.append(_operand(xbe, va, 'imm', 4, 8, why))
    # choose teams: the allocation and every reference to the moved fields
    for ins in _sweep(xbe, 0x136D60, 0x136D80):
        if ins.mnemonic == 'push' and ins.op_str == hex(CT_OLD_SIZE):
            p.append(_operand(xbe, ins.address, 'imm', CT_OLD_SIZE, CT_NEW_SIZE, 'choose teams: allocation'))
    for ins in _sweep(xbe, CT_LO, CT_HI):
        if ins.address in CT_SKIP or ins.mnemonic == 'call' or ins.mnemonic.startswith(('j', 'loop')):
            continue   # (branch encodings hold relative targets, not fields)
        for off, v, kind in _fields(ins):
            n = _ct_move(v)
            if n is not None and not (kind == 'imm' and ins.mnemonic in ('cmp', 'push', 'mov') and v < 0x600 and 'ptr' not in ins.op_str):
                p.append((ins.address, off, v, n, 4, 'choose teams: field %#x -> %#x' % (v, n)))
            elif kind == 'imm' and v >= 0xFFFFF000:
                # index tricks: `mov r, -(field) ; sub r, this` (index), or -(field - 1) (index + 1)
                t = (-v) & 0xFFFFFFFF
                if _ct_move(t) is not None:
                    p.append((ins.address, off, v, (-_ct_move(t)) & 0xFFFFFFFF, 4, 'choose teams: index trick on %#x' % t))
                elif _ct_move(t + 1) is not None:
                    p.append((ins.address, off, v, (-(_ct_move(t + 1) - 1)) & 0xFFFFFFFF, 4, 'choose teams: index+1 trick on %#x' % (t + 1)))
    # the destructor and the constructor's exception cleanup destroy the records and groups too
    for va in (0x0DCFD4, 0x0DCFF1, 0x1F0E1D, 0x1F0E35, 0x1F0E70, 0x1F0E8B):
        p.append(_operand(xbe, va, 'imm', 4, 8, 'choose teams: vector destructor count'))
    for va, old in ((0x1F0E24, 0x5C8), (0x1F0E3F, 0x628), (0x1F0E7A, 0x5C8), (0x1F0E98, 0x628)):
        p.append(_operand(xbe, va, 'imm', old, _ct_move(old), 'choose teams: cleanup field'))
    # DBF70: a pad's default name is ((i + 0xAE) << 4) + this = names[i] at +0xAE0
    p.append(_operand(xbe, 0x0DBF97, 'imm', 0xAE, _ct_move(0xAE0) >> 4, 'choose teams: default name (names[] base >> 4)'))
    p.append(_operand(xbe, 0x0DBB7B, 'imm', 4, 8, 'choose teams: icon position (controller count)'))
    # the setup's per-pad user slots: 4 x 0x68 -> 8 x 0x68
    p.append(_operand(xbe, 0x192275, 'imm', 0x1A0, 0x340, 'setup: per-pad user slots, 8 x 0x68'))
    p.append(_operand(xbe, 0x190339, 'imm', 0x1A0, 0x340, 'setup: apply user + controls per pad'))
    p.append(_operand(xbe, 0x191402, 'imm', 0x1A0, 0x340, 'setup: per-pad user names'))
    p.append(_operand(xbe, 0x18ECE6, 'imm', 0x68, 0xD0, 'setup reset: clear 8 user slots (dwords)'))
    # the front end's input: pad count for FEng (per-pad states 0x88 each, allocated by count)
    p.append(_operand(xbe, 0x134070, 'imm', 4, 8, 'FE input: 8 pads (EXPERIMENT: app object +0x38/+0x68/+0x78 still 4 wide)'))
    # the options block (setup +0x74, backup +0x78): per-pad control configs at +0x1E0, 4 x 0x44 to the
    # end (0x2F0) -> room for 8 (0x400). Copies and saved profiles keep the first 0x2F0 bytes (4 pads);
    # pads 5-8 use the default config (gen_patches.py extends the reset).
    p.append(_operand(xbe, 0x192316, 'imm', 0x2F0, 0x400, 'setup: options block (+0x74) with 8 control configs'))
    p.append(_operand(xbe, 0x192324, 'imm', 0x2F0, 0x400, 'setup: options backup (+0x78) with 8 control configs'))
    for va, (old, new) in sorted(CT_RELATIVE.items()):
        p.append(_operand(xbe, va, 'disp', old, new, 'choose teams: state[] to the next array, 8 apart'))
    # pause > user control (user_control.fng, object 0x1D8, code 11EE70..120400): the same per-pad
    # layout as choose teams, moved to the end of a larger object, 8 wide
    for ins in _sweep(xbe, 0x1386A0, 0x1386B0):
        if ins.mnemonic == 'push' and ins.op_str == hex(UC_OLD_SIZE):
            p.append(_operand(xbe, ins.address, 'imm', UC_OLD_SIZE, UC_NEW_SIZE, 'user control: allocation'))
    for ins in _sweep(xbe, UC_LO, UC_HI):
        if ins.address in UC_SKIP or ins.mnemonic == 'call' or ins.mnemonic.startswith(('j', 'loop')):
            continue
        for off, v, kind in _fields(ins):
            n = _uc_move(v)
            if n is not None and not (kind == 'imm' and ins.mnemonic in ('cmp', 'push', 'mov') and 'ptr' not in ins.op_str):
                p.append((ins.address, off, v, n, 4, 'user control: field %#x -> %#x' % (v, n)))
            elif kind == 'imm' and v >= 0xFFFFF000:
                t = (-v) & 0xFFFFFFFF
                if _uc_move(t) is not None:
                    p.append((ins.address, off, v, (-_uc_move(t)) & 0xFFFFFFFF, 4, 'user control: index trick on %#x' % t))
                elif _uc_move(t + 1) is not None:
                    p.append((ins.address, off, v, (-(_uc_move(t + 1) - 1)) & 0xFFFFFFFF, 4, 'user control: index+1 trick on %#x' % (t + 1)))
    # DD225: eax = -(state - 1) - this; at DD2EF, eax + &state[i] = i + 1 (the pad number)
    p.append(_operand(xbe, 0x0DD225, 'imm', (-0x5C3) & 0xFFFFFFFF, (-(_ct_move(0x5C4) - 1)) & 0xFFFFFFFF, 'choose teams: index+1 trick on state[]'))
    # 11FA3A: edi = -(state - 1) - this, so edi + &state[i] = i + 1 (0x19F also lies in connected[])
    p.append(_operand(xbe, 0x11FA3A, 'imm', (-0x19F) & 0xFFFFFFFF, (-(0x1E0 - 1)) & 0xFFFFFFFF, 'user control: index+1 trick on state[]'))
    for va in (0x11EF42, 0x11FA95):   # [state - 4] -> connected, now 8 apart
        p.append(_operand(xbe, va, 'disp', 0xFC, 0xF8, 'user control: state[] to connected[]'))
    # the per-controller colour events ("SET BLUE" .. "SET YELLOW", 4 entries at 0x2F35E0) sent to the
    # choose-players frames and locks: the packages already answer SET ORANGE / PURPLE / CYAN / MAGENTA,
    # so an 8-entry table (hitz_pads.c, COLOUR_EVENTS_VA, filled at the first pad call) replaces it
    for va, kind in ((0x0D832E, 'imm'), (0x0D8D08, 'disp'), (0x0D8F7F, 'disp'), (0x11C950, 'disp')):
        p.append(_operand(xbe, va, kind, 0x2F35E0, 0x601600, 'choose players: 8 colour events'))
    # match stats (sub_001909D0, the event handler): every `cmp <pad>, 4 / jae` guards a write to the
    # pad's user slot ([setup] + pad * 0x68, 8 wide here), so pads 5-6 get their stats; the `cmp .., 4 /
    # jne` there compare an event type and stay. 190F13: credit a team stat to its users, 8 pads (the
    # team read goes to the extension: gen_patches.py)
    stats = list(_sweep(xbe, 0x1909D0, 0x191E00))
    for k, ins in enumerate(stats[:-1]):
        if ins.mnemonic == 'cmp' and ins.op_str in ('al, 4', 'bl, 4', 'cl, 4', 'dl, 4') and stats[k + 1].mnemonic == 'jae':
            p.append(_operand(xbe, ins.address, 'imm', 4, 8, 'match stats: pad has a user slot'))
    p.append(_operand(xbe, 0x190F13, 'imm', 0x24, 0x34, 'match stats: team stat to its users, 8 pads'))
    # pause > controllers lists one CTRn entry per pad's control config (0x44 each, 8 in the options block)
    p.append(_operand(xbe, 0x0E0C91, 'imm', 0x110, 0x220, 'pause > controllers: 8 control configs'))
    return p


SETS = {'pads8': pads8}
OPTIONAL = {'players8': players8}


def collect(xbe):
    out = []
    sets = dict(SETS)
    if os.environ.get('HITZ_PLAYERS8', '1') != '0':   # 6 players by default; HITZ_PLAYERS8=0 builds the original 4
        sets.update(OPTIONAL)
    for name, fn in sets.items():
        for p in fn(xbe):
            out.append((name,) + p)
    return out


def apply(src=XBE, dst=PATCHED, verbose=False):
    xbe = Xbe(src)
    patches = collect(xbe)
    for name, va, off, old, new, size, why in patches:
        r = xbe.raw(va) + off
        fmt = FMT[size]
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
