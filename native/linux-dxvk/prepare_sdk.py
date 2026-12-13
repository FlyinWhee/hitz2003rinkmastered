"""Prepare DXVK-native's headers for our Linux build.

    python native/linux-dxvk/prepare_sdk.py [LINUX_SDK]

Copies <sdk>/dxvk/usr/include/dxvk to <sdk>/dxvk-hitz/include with one change: windows_base.h leaves
POINT, RECT, SIZE, LARGE_INTEGER, LUID, MEMORYSTATUS, SECURITY_ATTRIBUTES, PALETTEENTRY, RGNDATA* and
GUID to the toolkit's xbox_winnt.h / win32_compat.h, which define the same layouts under other struct
tags (two definitions of one name do not compile in C). The headers stay outside the repo.
"""
import os, re, shutil, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SDK = (sys.argv[1] if len(sys.argv) > 1 else None) or os.environ.get('LINUX_SDK') or os.path.join(ROOT, '..', 'linux-sdk')
SRC = os.path.join(SDK, 'dxvk', 'usr', 'include', 'dxvk')
DST = os.path.join(SDK, 'dxvk-hitz', 'include')

def toolkit_names():
    names = set()
    for f in ('xbox_winnt.h', 'win32_compat.h'):
        t = open(os.path.join(ROOT, 'tools', 'xboxrecomp', 'src', 'platform', f), encoding='utf-8').read()
        for m in re.finditer(r'}\s*([A-Za-z_][\w ,*]*);', t):
            for n in m.group(1).split(','):
                names.add(n.strip().lstrip('*').strip())
        for m in re.finditer(r'typedef\s+[^;{]*?\b(\w+)\s*;', t):
            names.add(m.group(1))
    return names

def patch(text, have):
    out, i = [], 0
    # each "typedef struct|union [Tag] { ... } Name, *PName;" whose first name the toolkit has is dropped
    pat = re.compile(r'typedef\s+(struct|union)\s*\w*\s*\{', re.M)
    while True:
        m = pat.search(text, i)
        if not m:
            out.append(text[i:]); break
        depth, j = 0, m.end() - 1
        while True:
            if text[j] == '{': depth += 1
            elif text[j] == '}':
                depth -= 1
                if depth == 0: break
            j += 1
        k = text.index(';', j)
        first = text[j + 1:k].split(',')[0].strip().lstrip('*').strip()
        out.append(text[i:m.start()])
        if first in have:
            out.append('/* %s: the toolkit\'s */' % first)
            extra = [n.strip().lstrip('*').strip() for n in text[j + 1:k].split(',')[1:]]
            for n in extra:   # pointer names the toolkit lacks
                if n and n not in have: out.append(' typedef %s *%s;' % (first, n))
        else:
            out.append(text[m.start():k + 1])
        i = k + 1
    return ''.join(out).replace('#ifndef GUID_DEFINED', '#define GUID_DEFINED   /* the toolkit has GUID */\n#ifndef GUID_DEFINED', 1)

if __name__ == '__main__':
    if os.path.isdir(DST): shutil.rmtree(DST)
    shutil.copytree(SRC, DST)
    p = os.path.join(DST, 'windows_base.h')
    t = open(p, encoding='utf-8').read()
    open(p, 'w', encoding='utf-8', newline='\n').write(patch(t, toolkit_names()))
    print('prepared', DST)
