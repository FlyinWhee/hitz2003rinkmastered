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

# --- players8 (with xbe_patches.py players8; opt-in HITZ_PLAYERS8=1) -----------------------------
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
            if (!MEM8(ecx + 0xB60 + i) && MEM32(session + 0x14 + 4 * i) == side && !MEM8(ecx + 0xB68 + i))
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
     '    MEM32(esi + 0xB58) = edi; MEM32(esi + 0xB5C) = edi;\n', 1),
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

PLAYERS8.append(
    # the controller icons: the Xbox packages carry controller_1..4.tga only. Until pads 5-8 get their
    # own icons (the de-Xbox work), they reuse 1-4.
    ('sub_000CE350',
     'loc_000CE394: ;\n    PUSH32(esp, edi);\n    eax = esp + 0xC;\n    PUSH32(esp, 0x2C0D08);\n',
     'loc_000CE394: ;\n    PUSH32(esp, edi > 4 ? edi - 4 : edi);   /* players8: icons 5-8 reuse 1-4 for now */\n'
     '    eax = esp + 0xC;\n    PUSH32(esp, 0x2C0D08);\n', 1))

PLAYERS8.append(
    # the setup reset clears 4 user slots (0x68 dwords; xbe_patches widens it to 8) and sets each to
    # "no user" (0xFF) one by one: slots 5-8 too
    ('sub_0018EC80',
     'loc_0018EE6A: ;\n    POP32(esp, ebx);\n    esp += 4; return; /* ret */\n',
     'loc_0018EE6A: ;\n    { uint32_t _s = MEM32(edx), _k;   /* players8: user slots 5-8 = no user */\n'
     '      for (_k = 4; _k < 8; _k++) MEM32(_s + _k * 0x68) = 0xFF; }\n'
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

# research: the choose-players screen has no global; remember it for RECOMP_HEXDUMP (0x601000*)
PLAYERS8.append(('sub_000DA1C0', 'loc_000DA1C0: ;\n',
                 'loc_000DA1C0: ;\n    MEM32(0x601000u) = ecx;   /* players8 research: choose-players screen */\n', 1))

SETS = {}
OPTIONAL = {'players8': PLAYERS8}


def _find_function(text, name):
    m = re.search(r'^void %s\(void\)\n\{\n' % re.escape(name), text, re.M)
    if not m:
        return None
    end = text.find('\n}\n', m.end())
    return m.start(), end + 3


def apply(gen=GEN, verbose=False):
    sets = dict(SETS)
    if os.environ.get('HITZ_PLAYERS8') == '1':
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
        else:
            n = body.count(old)
            if n != count:
                raise RuntimeError('%s: %s: expected the text %d time(s), found %d:\n%s' % (setname, func, count, n, old))
            body = body.replace(old, new)
        texts[f] = texts[f][:lo] + body + texts[f][hi:]
        changed.add(f)
        if verbose:
            print('%s %s (%s)' % (setname, func, 'replaced' if old is None else 'edited'))
    for f in changed:
        with open(os.path.join(gen, f), 'w', encoding='utf-8', newline='') as fh:
            fh.write(texts[f].replace(LF, CRLF) if crlf[f] else texts[f])
    return len(todo)


if __name__ == '__main__':
    print('%d generated-C patches' % apply(verbose=True))
