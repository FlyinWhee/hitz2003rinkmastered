"""The compiled shaders a Linux player gets (native/linux-dxvk/shadercache-seed.tar.xz).

DXVK has no HLSL compiler and Bazzite / SteamOS carry none, so the Linux game can only use shaders compiled on
Windows: without the core ones its renderer does not start (sound and controls, no picture). The cache keys are
the same on both systems (native/src/shader_cache_format.h): a hash of the HLSL text, so ANY change to the HLSL in
backend_d3d11.c or d3d11_*_hlsl.h makes the seed stale.

    python scripts/shader_seed.py make <cache folder> [<cache folder> ...]   pack the .bin files of Windows runs
    python scripts/shader_seed.py check [<seed.tar.xz>]      exit 1 unless it holds the core shaders of today's source

To renew it: run the Windows development build with RECOMP_D3D11_SHADERCACHE_DIR set to an empty folder through the
menus and a match, then make. RECOMP_NO_HLSL=1 plays the Windows build as Linux does (no compiler), to check it.
The shaders are this project's own HLSL; nothing in them comes from the disc.
"""
import io
import re
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SEED = ROOT / 'native' / 'linux-dxvk' / 'shadercache-seed.tar.xz'
SRC = ROOT / 'native' / 'src'
# (file, variable, entry, target): what the renderer cannot start or show a frame without
CORE = [('backend_d3d11.c', 'k_hlsl', 'vs_main', 'vs_4_0'), ('backend_d3d11.c', 'k_hlsl', 'ps_main', 'ps_4_0'),
        ('d3d11_rc_hlsl.h', 'k_hlsl_rc', 'vs_rc', 'vs_4_0'), ('d3d11_rc_hlsl.h', 'k_hlsl_rc', 'ps_rc', 'ps_4_0'),
        ('backend_d3d11.c', 'k_hlsl_aspect', 'vs_a', 'vs_4_0'), ('backend_d3d11.c', 'k_hlsl_aspect', 'ps_a', 'ps_4_0'),
        ('backend_d3d11.c', 'k_hlsl_post', 'vs_p', 'vs_4_0'), ('backend_d3d11.c', 'k_hlsl_post', 'ps_p', 'ps_4_0'),
        ('backend_d3d11.c', 'k_hlsl_lxov', 'vs_o', 'vs_4_0'), ('backend_d3d11.c', 'k_hlsl_lxov', 'ps_o', 'ps_4_0')]
TOKEN = re.compile(r'\s+|/\*.*?\*/|//[^\n]*|"((?:[^"\\]|\\.)*)"', re.S)


def literal(text, var):
    """the value of  static const char <var>[] = "..." "...";"""
    i = text.index('static const char %s[] =' % var) + len('static const char %s[] =' % var)
    out = []
    while text[i] != ';':
        m = TOKEN.match(text, i)
        if not m:
            raise ValueError('%s: not a plain string at "%s"' % (var, text[i:i + 40]))
        if m.group(1) is not None:
            out.append(re.sub(r'\\(.)', lambda e: {'n': '\n', 't': '\t'}.get(e.group(1), e.group(1)), m.group(1)))
        i = m.end()
    return ''.join(out).encode('utf-8')


def name(src, entry, target):      # sc_hash_key
    h = 14695981039346656037
    for b in src + ('|%s|%s|opt3|d3dcompiler47|f3' % (entry, target)).encode():
        h = (h ^ b) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return '%s_%016x.bin' % (target, h)


def core():
    out = {}
    for f, var, entry, target in CORE:
        text = (SRC / f).read_text(encoding='utf-8')
        out[name(literal(text, var), entry, target)] = '%s %s' % (var, entry)
    return out


def check(path=SEED):
    if not Path(path).is_file():
        return ['%s is missing' % path]
    with tarfile.open(path) as t:
        have = set(t.getnames())
    return ['%s (%s)' % (n, w) for n, w in core().items() if n not in have]


def make(folders):
    files = {}
    for d in folders:
        for p in Path(d).glob('*.bin'):
            files[p.name] = p.read_bytes()
    with tarfile.open(SEED, 'w:xz', preset=9) as t:
        for n in sorted(files):
            ti = tarfile.TarInfo(n)
            ti.size = len(files[n])
            t.addfile(ti, io.BytesIO(files[n]))
    print(SEED, len(files), 'shaders,', SEED.stat().st_size, 'bytes')


if __name__ == '__main__':
    if sys.argv[1:2] == ['make'] and len(sys.argv) > 2:
        make(sys.argv[2:])
    elif sys.argv[1:2] != ['check']:
        sys.exit(__doc__)
    missing = check(*sys.argv[2:3]) if sys.argv[1] == 'check' else check()
    if missing:
        sys.exit('THE LINUX GAME WOULD SHOW NO PICTURE: the seed lacks\n  ' + '\n  '.join(missing))
    print('shader seed: the core shaders of this source are in it')
