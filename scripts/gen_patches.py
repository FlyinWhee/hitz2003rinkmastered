"""Changes to the generated C, applied by prepare.py right after the recompile stage.

For what a same-size operand patch (xbe_patches.py) cannot do: a different addressing form, more
work in a loop, a function rewritten. Each patch names the function and the exact text it expects
(after the XBE patches), and fails loudly when that text is not there exactly `count` times.

    python scripts/gen_patches.py        apply to native/src/recomp/gen (prepare.py does this)
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(ROOT, 'native', 'src', 'recomp', 'gen')
LF, CRLF = chr(10), chr(13) + chr(10)   # the generated files are CRLF; patches are written with LF

# --- players8 (with xbe_patches.py players8; on by default, HITZ_PLAYERS8=0 leaves it out) ---------
# choose teams: per-pad arrays moved to connected[8] +0xB58, flag[8] +0xB60, state[8] +0xB68

# sub_000DC220(side): how many pads are on `side` (session +0x14[i]) and not flagged / not in a
# state. The original is unrolled for 4 pads. thiscall, ret 4.
DC220 = r'''void sub_000DC220(void)
{
    /* players8 (scripts/gen_patches.py): the original is unrolled for 4 pads */
    uint32_t side = MEM32(esp + 4), n = 0, i, session = MEM32(ecx + 0x598);
    edx = side;
    if (side != 3)
        for (i = 0; i < 8; i++)
            if (!MEM8(ecx + 0xB60 + i) && (i < 4 ? MEM32(session + 0x14 + 4 * i) : MEM32(0x601140u + 4 * (i - 4))) == side
                && !MEM8(ecx + 0xB68 + i))
                n++;
    eax = n;
    esp += 8; return;
}
'''

# sub_000DC380: room for more users: user records + pads in state 2 < 20. Unrolled for 4 pads.
DC380 = r'''void sub_000DC380(void)
{
    /* players8 (scripts/gen_patches.py): the original is unrolled for 4 pads */
    uint32_t i, n = 0;
    eax = MEM32(MEM32(0x4B4FFC) + 0x1690);
    if ((int32_t)eax < 0x14) { eax = (eax & ~0xFFu) | 1u; esp += 8; return; }
    for (i = 0; i < 8; i++)
        if (MEM8(ecx + 0xB68 + i) == 2) n++;
    edx = n;
    eax += n;
    eax = (eax & ~0xFFu) | (eax < 0x14u ? 1u : 0u);
    esp += 8; return;
}
'''

PLAYERS8 = [
    # (function, old text, new text, count) -- function None = whole-function replacement
    ('sub_000DC220', None, DC220, 1),
    ('sub_000DC380', None, DC380, 1),
    # the constructor clears flag[] and state[] with one dword each (4 pads): clear all 8, and
    # connected[] too
    ('sub_000DE690',
     '    edx = esi + 0xB68;\n    MEM32(edx) = edi;\n    eax = esi + 0xB60;\n    MEM32(eax) = edi;\n',
     '    edx = esi + 0xB68;\n    MEM32(edx) = edi;\n    eax = esi + 0xB60;\n    MEM32(eax) = edi;\n'
     '    MEM32(edx + 4) = edi; MEM32(eax + 4) = edi;   /* players8: 8 pads */\n'
     '    MEM32(esi + 0xB58) = edi; MEM32(esi + 0xB5C) = edi;\n'
     '    MEM32(0x601004u) = esi;   /* research: the choose-teams screen (RECOMP_HEXDUMP 0x601004*+...) */\n', 1),
]

RESET_TAIL = '''    POP32(esp, edi);
    POP32(esp, esi);
    POP32(esp, ebx);
    esp += 4; return; /* ret */
'''
RESET_DEFAULTS_5_8 = '''    { uint32_t _b = MEM32(edx + 0x74), _o, _k;   /* players8: pads 5-8 get the default controls */
      for (_o = 0x2F0; _o < 0x400; _o += 0x44) for (_k = 0; _k < 0x44; _k += 4) MEM32(_b + _o + _k) = MEM32(0x300700u + _k); }
'''

PLAYERS8.append(
    # the options reset copies the default control config (0x300700, 0x44 bytes) to 4 pads, unrolled:
    # pads 5-8 too (the block grows to 0x400 in xbe_patches.py)
    ('sub_0018F010', RESET_TAIL, RESET_DEFAULTS_5_8 + RESET_TAIL, 1))

# choose teams, the middle row: a pad waiting there sits at record k (k = connected pads before it).
# The records come from PAD 1..8's package positions: 1-4 on the right, 5-8 leftwards from PAD 1. So
# the row fills right-aligned and in pad order for any count (4 pads: as the original game).
PLAYERS8.append(
    ('sub_000DBB70',
     '    eax = ecx + eax * 4 + 0x1610;\n',
     '    { static const uint8_t _lr[8] = { 7, 6, 5, 4, 0, 1, 2, 3 };   /* players8: records left to right */\n'
     '      uint32_t _n = 0, _k;\n'
     '      for (_k = 0; _k < 8; _k++) _n += MEM8(ecx + 0xB58 + _k) != 0;   /* connected pads */\n'
     '      if (_n < ebx + 1) _n = ebx + 1;\n'
     '      eax = ecx + _lr[(8 - _n + ebx) & 7] * 12 + 0x1610; }\n', 1))

# the controller icons controller_5..8.tga: the disc's are 8x8 placeholders; the exe puts generated
# ones in FE/images.cmn (hitz_pad_icons_ensure, scripts/make_pad_icons.py), so sub_000CE350 asks for
# them as the game wrote it.

PLAYERS8.append(
    # the setup reset clears 4 user slots (0x68 dwords; xbe_patches widens it to 8) and sets each to
    # "no user" (0xFF) one by one: slots 5-8 too
    ('sub_0018EC80',
     'loc_0018EE6A: ;\n    POP32(esp, ebx);\n    esp += 4; return; /* ret */\n',
     'loc_0018EE6A: ;\n    { uint32_t _s = MEM32(edx), _k;   /* players8: user slots 5-8 = no user */\n'
     '      for (_k = 4; _k < 8; _k++) MEM32(_s + _k * 0x68) = 0xFF; }\n'
     '    { uint32_t _k;   /* players8: session pads 5-8 (extension): no user, 0, position -1, 100.0 */\n'
     '      for (_k = 0; _k < 16; _k += 4) { MEM32(0x601100u + _k) = 0xFF; MEM32(0x601110u + _k) = 0;\n'
     '        MEM32(0x601120u + _k) = 0xFFFFFFFFu; MEM32(0x601130u + _k) = 0x42C80000u;\n'
     '        MEM32(0x601140u + _k) = 3; } }   /* teams: none */\n'
     '    POP32(esp, ebx);\n    esp += 4; return; /* ret */\n', 1))

# the input module (tables moved 8 wide by xbe_patches.py INPUT_MOVES): its setup is unrolled for 4
# pads -- the pad bits 1, 2, 4, 8 and the clear of the four button-word tables
INPUT_BITS_5_8 = ('    MEM32(0x600F10) = 0x10; MEM32(0x600F14) = 0x20;   /* players8: pads 5-8 */\n'
                  '    MEM32(0x600F18) = 0x40; MEM32(0x600F1C) = 0x80;\n')
PLAYERS8 += [
    ('sub_001315C0', '    MEM32(0x600F0C) = 8;\n', '    MEM32(0x600F0C) = 8;\n' + INPUT_BITS_5_8, 1),
    ('sub_00131610', '    MEM32(0x600F0C) = 8;\n', '    MEM32(0x600F0C) = 8;\n' + INPUT_BITS_5_8, 1),
    ('sub_001313D0', '    MEM32(0x600FCC) = eax;\n',
     '    MEM32(0x600FCC) = eax;\n'
     '    { uint32_t _t, _k;   /* players8: pads 5-8 of the four button-word tables */\n'
     '      for (_t = 0x600F60; _t < 0x600FE0; _t += 0x20) for (_k = 0x10; _k < 0x20; _k += 4) MEM32(_t + _k) = 0; }\n', 1),
]

# --- the session struct (setup + 0x6C, a singleton): per-pad arrays +0x34 +0x44 +0x54 (dwords),
# +0x68 (floats) are 4 wide and reached with 8-bit offsets, so they cannot grow in place. Pads 1-4
# keep their place; pads 5-8 live in an extension block in free memory. Every indexed access is
# rewritten to choose by pad index. (Sites found by tracking the session pointer per function.)
SESSION_EXT = {0x34: 0x601100, 0x44: 0x601110, 0x54: 0x601120, 0x68: 0x601130}
SESSION_SITES = [  # (function, base, index, offset, occurrences in the generated C)
    ('sub_00067D80', 'eax', 'esi', 0x68, 1), ('sub_0006D940', 'eax', 'edi', 0x68, 1),
    ('sub_000C9900', 'esi', 'edx', 0x44, 1), ('sub_000C9900', 'edi', 'edx', 0x34, 1),
    ('sub_000C9900', 'ecx', 'edx', 0x54, 1), ('sub_000C9900', 'edx', 'eax', 0x44, 1),
    ('sub_000C9900', 'edx', 'eax', 0x34, 1), ('sub_000C9900', 'ecx', 'eax', 0x54, 1),
    ('sub_000D75D0', 'esi', 'ebx', 0x44, 1), ('sub_0011EE70', 'ebx', 'eax', 0x34, 1),
    ('sub_0011F310', 'edi', 'eax', 0x34, 1), ('sub_0011F310', 'ebx', 'eax', 0x54, 1),
    ('sub_0011F310', 'eax', 'edi', 0x54, 1),
    ('sub_0011F690', 'edx', 'esi', 0x44, 1), ('sub_0011F690', 'eax', 'esi', 0x34, 1),
    ('sub_0011F690', 'ecx', 'esi', 0x54, 1),
    ('sub_0012D0A0', 'eax', 'ebp', 0x68, 1), ('sub_0012D0A0', 'eax', 'ebx', 0x68, 2),
    ('sub_00181220', 'eax', 'esi', 0x68, 1), ('sub_00181260', 'eax', 'esi', 0x68, 1),
    ('sub_001821A0', 'eax', 'esi', 0x68, 1), ('sub_0018E070', 'eax', 'ecx', 0x44, 1),
]


def _session_split(base, idx, off):
    old = '%s + %s * 4 + 0x%X' % (base, idx, off)
    new = '((%s) < 4u ? %s : 0x%Xu + ((%s) - 4u) * 4u)' % (idx, old, SESSION_EXT[off], idx)
    return old, new


for _f, _b, _i, _o, _n in SESSION_SITES:
    _old, _new = _session_split(_b, _i, _o)
    PLAYERS8.append((_f, _old, _new, None))   # (an instruction may print its operand twice)

# D9E20 (choose players: put each pad on the team into a position) walks the pads with an offset
# register, 0x54 + 4 * pad, over +0x34 / +0x44 / +0x54 ([edx + ebp - 32 / -16 / 0]); bound 0x64 -> 0x74
# in xbe_patches.py.
for _old, _ext in (('edx + ebp + -32', 0x601100), ('edx + ebp + -16', 0x601110)):
    PLAYERS8.append(('sub_000D9E20', 'MEM32(%s)' % _old,
                     'MEM32((ebp) < 0x64u ? %s : 0x%Xu + (ebp) - 0x64u)' % (_old, _ext), 1))
PLAYERS8.append(('sub_000D9E20', 'MEM32(edx + ebp)', 'MEM32((ebp) < 0x64u ? edx + ebp : 0x601120u + (ebp) - 0x64u)', 2))

# sub_00139AB0 (controller manager: give each controller its team for the match) is unrolled for 4
# controllers: team (+0xD0) from session +0x14[i] (0, 1, anything else -1), +0xD4 from session +0x44[i]
CM_TEAMS = r'''void sub_00139AB0(void)
{
    /* players8 (scripts/gen_patches.py): the original is unrolled for 4 controllers */
    uint32_t mgr = ecx, sess = MEM32(MEM32(0x4B4F7Cu) + 0x6C), i;
    for (i = 0; i < 8; i++) {
        uint32_t c = MEM32(mgr + 4 * i), t = i < 4 ? MEM32(sess + 0x14 + 4 * i) : MEM32(0x601140u + 4 * (i - 4));
        uint32_t want = t == 0 ? 0u : t == 1 ? 1u : 0xFFFFFFFFu;
        if (!c) continue;
        if (MEM32(c + 0xD0) != want) MEM32(c + 0xD0) = want;
        MEM32(c + 0xD4) = i < 4 ? MEM32(sess + 0x44 + 4 * i) : MEM32(0x601110u + 4 * (i - 4));
    }
    eax = sess;
    esp += 4; return;
}
'''
PLAYERS8.append(('sub_00139AB0', None, CM_TEAMS, 1))

# research (RECOMP_P8_TRACE): log each human-to-player assignment (team, position slot, binding, controller)
PLAYERS8.append(('sub_0007CFB0', 'loc_0007CFB0: ;\n',
                 'loc_0007CFB0: ;\n    { extern void hitz_p8_trace(const char *, uint32_t, uint32_t, uint32_t);\n'
                 '      hitz_p8_trace("assign", ecx, MEM32(esp + 4), MEM32(esp + 8)); }\n', 1))

# --- the session's team array (+0x14, 4 wide; +0x24..+0x33 are game settings): pads 5-8's teams live
# in the extension at 0x601140. Functions that walk or index the teams have their memory accesses
# routed through hitz_team(), which sends session+0x24..+0x33 to the extension; none of them touches
# the settings there (checked: the settings writers are other functions, except FDEC0, patched by
# hand below).
TEAM_EXT = 0x601140
TEAM_REDIRECT = '''#ifndef HITZ_TEAM_REDIRECT
#define HITZ_TEAM_REDIRECT   /* players8 (scripts/gen_patches.py): session teams of pads 5-8 */
static inline uint32_t hitz_team(uint32_t a)
{
    uint32_t d = a - MEM32(MEM32(0x4B4F7Cu) + 0x6Cu);
    return d - 0x24u < 0x10u ? 0x%Xu + (d - 0x24u) : a;
}
#define MEM8_T(a)   MEM8(hitz_team(a))
#define MEM16_T(a)  MEM16(hitz_team(a))
#define MEM32_T(a)  MEM32(hitz_team(a))
#define SMEM8_T(a)  SMEM8(hitz_team(a))
#define SMEM16_T(a) SMEM16(hitz_team(a))
#define SMEM32_T(a) SMEM32(hitz_team(a))
#endif
''' % TEAM_EXT
WRAP = '<team-redirect>'
TEAM_FUNCS = [
    # indexed accesses [session + pad*4 + 0x14]
    0x0C94B0, 0x0C9900, 0x0CA6A0, 0x0CA9E0, 0x0CB120, 0x0CB350, 0x0CB5D0, 0x0CBF70, 0x0CC310,
    0x0CC3F0, 0x0CC6D0, 0x0CDB30, 0x0D7700, 0x0D90F0, 0x0D92B0, 0x0D9780, 0x0DB9E0, 0x0DBC90,
    0x0DD030, 0x11F060, 0x11F690, 0x1261C0, 0x18DE60,
    # offset walks 0x14 .. 0x34 (bounds widened in xbe_patches.py)
    0x0C8660, 0x0C97B0, 0x0CB270, 0x0CD650, 0x0D95F0, 0x0DBFB0, 0x0DE1C0, 0x0FB840, 0x132AB0,
    0x18FE90, 0x1ABE10, 0x1ABEF0,
    # pointer walks from session + 0x14, the team mask (8 pads), the choose-teams constructor
    0x0C6C40, 0x0C95D0, 0x0DBB20, 0x182F70, 0x1897E0, 0x1901B0, 0x0CD590, 0x0DE690,
    # choose teams: the per-pad update (places each pad's icon: away / home / middle), the pad reset
    # and the pad-mask handler walk session + 0x14 by pad (found when pads 5-6 drew on the away row)
    0x0DDEB0, 0x0DD210, 0x0DEFCE,
]
for _a in TEAM_FUNCS:
    PLAYERS8.append(('sub_%08X' % _a, WRAP, None, 1))
# FDEC0 walks the teams and also writes the settings at +0x24 itself: only its team reads move
PLAYERS8.append(('sub_000FDEC0', 'MEM32(eax + edi)', 'MEM32_T(eax + edi)', None))

# match stats: 190EE1 walks session + 0x14 + 4i (teams; bound 0x34 in xbe_patches.py) -- pads 5-8's
# teams are in the extension. (The function also copies teams into +0x24 itself: no WRAP.)
PLAYERS8.append(('sub_001909D0',
                 '_fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(MEM32(esi + eax)) & 0xFFFFFFFFu;',
                 '_fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(esi < 0x24u ? MEM32(esi + eax) : MEM32(0x601140u + esi - 0x24u)) & 0xFFFFFFFFu;', 1))

# choose sides (the mini games' screens, base class 0C9xxx): mini games take 2-4 players. C93E0 sets
# up PAD 1-8 (xbe_patches.py lets it write all 8 "connected" bytes at +0x12C, which other 8-wide code
# reads) but reports pads 5-8 absent, so they stay hidden and never hold up the start.
PLAYERS8.append(('sub_000C93E0', 'loc_000C944B: ;\n',
                 'loc_000C944B: ;\n    if (LO16(edi) >= 4u) eax = 0;   /* players8: mini games are 4 players */\n', 1))

# every FE screen (base class) keeps 4 per-pad event masks at +0xF4, consumed per frame by CD330 for
# 4 pads only. sub_000CD1A0(bit, pad, sound) sets one; for pads 5-8 it wrote past them (in pause >
# user control, onto the screen's session pointer at +0x108). Their events were never read: skip.
PLAYERS8.append(('sub_000CD1A0',
                 '    MEM32(eax + edx * 4 + 0xF4) = MEM32(eax + edx * 4 + 0xF4) | esi;\n',
                 '    if (edx < 4u) MEM32(eax + edx * 4 + 0xF4) = MEM32(eax + edx * 4 + 0xF4) | esi;   /* players8 */\n', 1))

# pause > user control (user_control.fng; its per-pad arrays move 8 wide in xbe_patches.py).
# 11F750: pads on a team, unrolled for 4 -> all 8
UC_TEAM_COUNT = r'''void sub_0011F750(void)
{
    /* players8 (scripts/gen_patches.py): pads on team [esp+4], session +0x14[4] and pads 5-8 */
    uint32_t s = MEM32(ecx + 0x108), t = MEM32(esp + 4), n = 0, i;
    for (i = 0; i < 4; i++) n += (MEM32(s + 0x14 + 4 * i) == t) + (MEM32(0x601140u + 4 * i) == t);
    ecx = s; edx = t; eax = n;
    esp += 8; return; /* ret 4 */
}
'''
PLAYERS8.append(('sub_0011F750', None, UC_TEAM_COUNT, 1))
# 11F7F0 walks session +0x14 (teams) and +0x44 ([.. + ebp + 0x30]) with ebp = 0x14 + 4 * pad
for _r in ('eax', 'ecx'):
    PLAYERS8.append(('sub_0011F7F0', 'MEM32(%s + ebp + 0x30)' % _r,
                     'MEM32((ebp) < 0x24u ? %s + ebp + 0x30 : 0x601110u + (ebp) - 0x24u)' % _r, 1))
# 11FA20: "team full" checks count the pads on team 0, then team 1, unrolled for 4: add pads 5-8
UC_FULL_5_8 = '    { uint32_t _k; for (_k = 0; _k < 4; _k++) ecx += MEM32(0x601140u + 4 * _k) == %s; }   /* players8 */\n'
PLAYERS8.append(('sub_0011FA20', 'loc_0011FBA3: ;\n', 'loc_0011FBA3: ;\n' + UC_FULL_5_8 % '0u', 1))
PLAYERS8.append(('sub_0011FA20', 'loc_0011FBE0: ;\n', 'loc_0011FBE0: ;\n' + UC_FULL_5_8 % 'edi', 1))
# 11EE70 (8 wide in the original) sets state[i] from a 4-wide session array at +0x00 (edi walks
# this + 0x13C + 4i): pads 5-8 would read the teams at +0x10.. instead. They start at 0.
PLAYERS8.append(('sub_0011EE70', '    eax = MEM32(edx + edi);\n',
                 '    eax = (edi - esi) < 0x14Cu ? MEM32(edx + edi) : 0u;   /* players8: pads 5-8 */\n', 1))
for _a in (0x11EE70, 0x11F7F0, 0x11FA20, 0x11FDA0, 0x11FE80):   # team walks by pad offset
    PLAYERS8.append(('sub_%08X' % _a, WRAP, None, 1))
PLAYERS8.append(('sub_0011FE80', '    MEM32_T(esi + 0x108) = eax;\n',   # research: the screen (RECOMP_HEXDUMP 0x601008*+..)
                 '    MEM32_T(esi + 0x108) = eax;\n    MEM32(0x601008u) = esi;\n'
                 '    { uint32_t _k; for (_k = 0x1D8; _k < 0x1E8; _k += 4) MEM32(esi + _k) = 0; }   /* players8: connected[8], state[8]'
                 ' lie past the original object (heap garbage otherwise) */\n', 1))

# --- on-ice rings. The game's table (0x2F3178, 9 entries of 0x20: +0 index, +4 flags, +0xC name,
# +0x10 texture) holds on1..4, on0 (Midway logo: several pads / none), off1..4; sub_000B7060 picks
# one from a player's controller bits (1, 2, 4, 8). A 17-entry table at 0x601200 adds pads 5-8
# (textures generated by scripts/make_rings.py, appended to Textures.xbt by hitz_rings_ensure).
RING_LOAD = r'''void sub_000B70D0(void)
{
    /* players8 (scripts/gen_patches.py): 17 rings -- on1..8, on0, off1..8 */
    static const char *const names[8] = { "indicatoron5.tga", "indicatoron6.tga", "indicatoron7.tga",
        "indicatoron8.tga", "indicatoroff5.tga", "indicatoroff6.tga", "indicatoroff7.tga", "indicatoroff8.tga" };
    uint32_t k, j, src, dst, name;
    for (j = 0; j < 8; j++) {               /* the new names, in free guest memory */
        const char *s = names[j];
        for (k = 0; s[k]; k++) MEM8(0x601440u + j * 0x20 + k) = (uint8_t)s[k];
        MEM8(0x601440u + j * 0x20 + k) = 0;
    }
    for (k = 0; k < 17; k++) {
        src = k < 4 ? k : k < 8 ? 0 : k == 8 ? 4 : k < 13 ? 5 + (k - 9) : 5;   /* template entry */
        dst = 0x601200u + k * 0x20;
        for (j = 0; j < 0x20; j += 4) MEM32(dst + j) = MEM32(0x2F3178u + src * 0x20 + j);
        MEM32(dst) = k;
        if (k >= 4 && k < 8) MEM32(dst + 0xC) = 0x601440u + (k - 4) * 0x20;
        if (k >= 13) MEM32(dst + 0xC) = 0x601440u + (k - 13 + 4) * 0x20;
        MEM32(dst + 0x10) = 0;
    }
    for (k = 0; k < 17; k++) {
        dst = 0x601200u + k * 0x20;
        name = MEM32(dst + 0xC);
        ecx = MEM32(0x440228);
        PUSH32(esp, name);
        PUSH32(esp, 0x000B70E5u); RECOMP_ABI_CALL(0x00044B10u, sub_00044B10);
        MEM32(dst + 0x10) = eax;
        if (eax) MEM8(eax + 0x79) = 1;
    }
    esp += 4; return;
}
'''
RING_GET = r'''void sub_000B7060(void)
{
    /* players8 (scripts/gen_patches.py): the ring for a player's controller bits, 8 pads */
    uint32_t f = MEM32(esp + 4), low = f & 0x800FFu, idx = 8, k;
    for (k = 0; k < 8; k++) if (low == (1u << k)) idx = k;
    if (((f & 0x2000u) || !(f & 0x8000u)) && idx < 8) idx += 9;      /* the 'off' ring */
    eax = MEM32(0x601200u + idx * 0x20 + 0x10);
    esp += 4; return;
}
'''
PLAYERS8.append(('sub_000B70D0', None, RING_LOAD, 1))
PLAYERS8.append(('sub_000B7060', None, RING_GET, 1))

# research: the choose-players screen has no global; remember it for RECOMP_HEXDUMP (0x601000*)
PLAYERS8.append(('sub_000DA1C0', 'loc_000DA1C0: ;\n',
                 'loc_000DA1C0: ;\n    MEM32(0x601000u) = ecx;   /* players8 research: choose-players screen */\n', 1))

# --- always: [POPUP] trace. sub_000CD800(kind, text) puts the text into the game's yes/no pop-up
# (73 callers: save questions, exit prompts, warnings); hitz_pads.c logs it.
BASE = [('sub_000CD800', 'loc_000CD800: ;\n',
         'loc_000CD800: ;\n    { extern void hitz_popup_trace(uint32_t, uint32_t); hitz_popup_trace(MEM32(esp + 4), MEM32(esp + 8)); }\n', 1)]

# The next game's date on two season screens has its year in the code (2002 / 2003 by month): a mod's
# season (mod.ini [teams] season=, hitz_teams.c) gives its own.
for _f in ('sub_000FE520', 'sub_00115E90'):
    for _v, _k in ((0x7D3, 1), (0x7D2, 0)):
        BASE.append((_f, '    eax = 0x%X;' % _v,
                     '    { extern uint32_t hitz_season_year(int); eax = hitz_season_year(%d); }' % _k, 1))

SETS = {'base': BASE}
OPTIONAL = {'players8': PLAYERS8}


def _find_function(text, name):
    m = re.search(r'^void %s\(void\)\n\{\n' % re.escape(name), text, re.M)
    if not m:
        return None
    end = text.find('\n}\n', m.end())
    return m.start(), end + 3


def apply(gen=GEN, verbose=False):
    sets = dict(SETS)
    if os.environ.get('HITZ_PLAYERS8', '1') != '0':   # 6 players by default; HITZ_PLAYERS8=0 builds the original 4
        sets.update(OPTIONAL)
    todo = [(name,) + p for name, ps in sets.items() for p in ps]
    if not todo:
        return 0
    files = sorted(f for f in os.listdir(gen) if f.startswith('recomp_') and f.endswith('.c'))
    texts, crlf = {}, {}
    for f in files:
        with open(os.path.join(gen, f), encoding='utf-8', newline='') as fh:
            t = fh.read()
        crlf[f] = CRLF in t
        texts[f] = t.replace(CRLF, LF)
    changed = set()
    for setname, func, old, new, count in todo:
        where = [f for f in files if _find_function(texts[f], func)]
        if len(where) != 1:
            raise RuntimeError('%s: %s found in %d files' % (setname, func, len(where)))
        f = where[0]
        lo, hi = _find_function(texts[f], func)
        body = texts[f][lo:hi]
        if old is None:
            body = new
        elif old == WRAP:
            # route the function's memory accesses through hitz_team() (TEAM_REDIRECT, once per file)
            n = len(re.findall(r'\bS?MEM(8|16|32)\(', body))
            if n < 1:
                raise RuntimeError('%s: %s: no memory accesses to redirect' % (setname, func))
            body = re.sub(r'\b(S?MEM(?:8|16|32))\(', r'\1_T(', body)
        else:
            n = body.count(old)
            # count None: one instruction can print its operand more than once (flags + result)
            if (count is None and n < 1) or (count is not None and n != count):
                raise RuntimeError('%s: %s: expected the text %s time(s), found %d:\n%s' % (setname, func, count, n, old))
            body = body.replace(old, new)
        texts[f] = texts[f][:lo] + body + texts[f][hi:]
        if ('_T(' in body) and 'HITZ_TEAM_REDIRECT' not in texts[f]:
            first = re.search(r'^void sub_[0-9A-F]{8}\(void\)', texts[f], re.M).start()
            first = texts[f].rfind('\n/**', 0, first) + 1 or first   # before its doc comment
            texts[f] = texts[f][:first] + TEAM_REDIRECT + '\n' + texts[f][first:]
        changed.add(f)
        if verbose:
            print('%s %s (%s)' % (setname, func, 'replaced' if old is None else 'edited'))
    for f in changed:
        with open(os.path.join(gen, f), 'w', encoding='utf-8', newline='') as fh:
            fh.write(texts[f].replace(LF, CRLF) if crlf[f] else texts[f])
    return len(todo)


if __name__ == '__main__':
    print('%d generated-C patches' % apply(verbose=True))
