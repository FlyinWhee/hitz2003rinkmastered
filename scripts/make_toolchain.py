"""Build the Rinkmaster app's build toolchain: one archive per OS, everything pinned by SHA-256.

The public app carries no game code: it recompiles and compiles the game on the player's PC from their
own disc (tool/rinktool/gamebuild.py). The tools for that are too big to unpack on every launch of a
one-file app, so they are a separate download, fetched once on the first build, checked against
tool/rinktool/toolchain.json and kept in the app's folder.

    python scripts/make_toolchain.py            both archives into build/toolchain/, then the manifest
    python scripts/make_toolchain.py windows    one of them

Each archive holds (shallow, so Windows paths stay short):
    python/     a standalone CPython 3.12 (python-build-standalone) with capstone installed in it:
                the recompiler's only library beyond the standard one
    zig/        Zig (from the ziglang wheel): the C compiler for both systems
    cmake/      Windows: CMake (from the cmake wheel; bin/ + share/)
    ninja/      Windows: Ninja
    sdk/        Linux: what the Linux link needs that a player's PC may lack: DXVK-native's headers and its
                d3d11 / dxgi libraries, SDL3's headers (from LINUX_SDK, default ../linux-sdk)

Upload the archives to the GitHub release named in the manifest's "url" (tag toolchain-<id>; create it with
`gh release create ... --latest=false`: the app's update feed reads the release marked Latest). Changing a
pin means a new TOOLCHAIN_ID, so an installed app never mixes two toolchains.
"""
import hashlib
import io
import json
import lzma
import os
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'build' / 'toolchain'
CACHE = OUT / 'downloads'
MANIFEST = ROOT / 'tool' / 'rinktool' / 'toolchain.json'
SDK = Path(os.environ.get('LINUX_SDK') or ROOT.parent / 'linux-sdk')

TOOLCHAIN_ID = 'tc1'
RELEASE_URL = 'https://github.com/FlyinWhee/hitz2003rinkmastered/releases/download/toolchain-%s/' % TOOLCHAIN_ID

PBS = 'https://github.com/astral-sh/python-build-standalone/releases/download/20261211/'
PYPI = 'https://files.pythonhosted.org/packages/'
PINS = {
    'windows': {
        'python': (PBS + 'cpython-3.12.16%2B20261211-x86_64-pc-windows-msvc-install_only.tar.gz',
                   'f9dad5bbd14035202bf9598e2032ac15d3036b6ab3e1acaaa13d3f9986168b82'),
        'capstone': (PYPI + '70/39/2138d890a8e827636b9de9924fbc8527fe83e38b6d26605b30ac55e30ebe/capstone-5.0.7-py3-none-win_amd64.whl',
                     '4ab8bcb7da8f221ff45926ca168ca33e76f7237d06fbf3c10780002faa2670e1'),
        'zig': (PYPI + 'c8/6c/2013114fa780f0cf490cdc98bdd5bf7dce706a5dbd86e50ec4132cf7d4b1/ziglang-0.17.1-py3-none-win_amd64.whl',
                '69c3dfc3aff6a297ec4017aa904782c0e450eb988982d7f675d83edce27526fb'),
        'cmake': (PYPI + 'fc/a1/d8c4cfbf1a484915cdc4019597754e69d2a7a7d0d2397a9f1543f279decc/cmake-4.5.1-py3-none-win_amd64.whl',
                  '0ed06e4d5cee956328663a33ad6b76f0ec36a8df611dba8b212c282776263fdb'),
        'ninja': (PYPI + '3f/dd/3766b5f4d32e8a9b97d195496b0b01fbbe2e1a41669dab0cd6492a6ce199/ninja-1.13.2-py3-none-win_amd64.whl',
                  '1293f4078278b70d0ee4b6cc8f3a9e030656c9b2f59909970343c4fe76070118'),
    },
    'linux': {
        'python': (PBS + 'cpython-3.12.16%2B20261211-x86_64-unknown-linux-gnu-install_only.tar.gz',
                   'cd959f38722c05b785b263c2514ef9fae32ee0f216de415986e673d6af73dda7'),
        'capstone': (PYPI + '15/3e/3a4f45dd4eda6fc8051f76bf3ed50ead6040d827000371211fbaaf057625/capstone-5.0.7-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl',
                     'b809a9654844ce0d35099121a851ddd2ab2689df1ff6687037babcedcaae6391'),
        'zig': (PYPI + '59/e3/2a34676370a11c36b7cd04ffb2439c1089c0530cf4b01408c77cf7f8d9c3/ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl',
                'ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54'),
    },
}
# the Linux SDK subset: (path in LINUX_SDK, path in the archive's sdk/)
SDK_PARTS = [('dxvk-hitz/include', 'dxvk-hitz/include'),
             ('sdl3src/SDL3-3.4.22/include', 'sdl3src/SDL3-3.4.22/include'),
             ('dxvk/usr/lib/libdxvk_d3d11.so.0', 'dxvk/usr/lib/libdxvk_d3d11.so.0'),
             ('dxvk/usr/lib/libdxvk_dxgi.so.0', 'dxvk/usr/lib/libdxvk_dxgi.so.0')]


def sha256(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def fetch(url, digest):
    CACHE.mkdir(parents=True, exist_ok=True)
    p = CACHE / url.rsplit('/', 1)[1].replace('%2B', '+')
    if not (p.is_file() and sha256(p) == digest):
        print('  downloading', p.name)
        tmp = p.with_suffix(p.suffix + '.part')
        with urllib.request.urlopen(url) as r, open(tmp, 'wb') as f:
            while True:
                b = r.read(1 << 20)
                if not b:
                    break
                f.write(b)
        got = sha256(tmp)
        if got != digest:
            tmp.unlink()
            raise SystemExit('checksum mismatch for %s: %s' % (p.name, got))
        tmp.replace(p)
    return p


class Archive:
    """a deterministic tar.xz: fixed times and owners, entries in the order added"""

    def __init__(self, path):
        self.f = lzma.open(path, 'wb', preset=6)
        self.t = tarfile.open(fileobj=self.f, mode='w', format=tarfile.PAX_FORMAT)
        self.names = set()

    def add(self, name, data, mode=0o644, link=None):
        if name in self.names:
            return
        self.names.add(name)
        ti = tarfile.TarInfo(name)
        ti.mtime, ti.uid, ti.gid, ti.uname, ti.gname = 0, 0, 0, '', ''
        if link is not None:
            ti.type, ti.linkname, ti.mode = tarfile.SYMTYPE, link, 0o777
            self.t.addfile(ti)
            return
        ti.size, ti.mode = len(data), mode
        self.t.addfile(ti, io.BytesIO(data))

    def close(self):
        self.t.close()
        self.f.close()


def wheel_mode(zi):
    m = (zi.external_attr >> 16) & 0o777
    return 0o755 if m & 0o111 else 0o644


def add_wheel(arc, whl, mapping):
    """the wheel's members whose path starts with one of mapping's prefixes, renamed to its target"""
    n = 0
    with zipfile.ZipFile(whl) as z:
        for zi in z.infolist():
            if zi.is_dir() or zi.filename.endswith('cmake-gui.exe'):
                continue
            for src, dst in mapping:
                if zi.filename.startswith(src):
                    arc.add(dst + zi.filename[len(src):], z.read(zi), wheel_mode(zi))
                    n += 1
                    break
    return n


def add_python(arc, tgz):
    with tarfile.open(tgz, 'r:gz') as t:
        for m in t.getmembers():
            if m.isdir():
                continue
            if m.issym():
                arc.add(m.name, b'', link=m.linkname)
            elif m.isfile():
                arc.add(m.name, t.extractfile(m).read(), 0o755 if m.mode & 0o111 else 0o644)


def build(osname):
    pins = PINS[osname]
    files = {k: fetch(*v) for k, v in pins.items()}
    OUT.mkdir(parents=True, exist_ok=True)
    name = 'rinkmastered-toolchain-%s-%s.tar.xz' % (osname, TOOLCHAIN_ID)
    path = OUT / name
    print('building', name)
    arc = Archive(str(path) + '.part')
    add_python(arc, files['python'])
    site = 'python/Lib/site-packages/' if osname == 'windows' else 'python/lib/python3.12/site-packages/'
    add_wheel(arc, files['capstone'], [('capstone', site + 'capstone')])
    add_wheel(arc, files['zig'], [('ziglang/', 'zig/')])
    if osname == 'windows':
        add_wheel(arc, files['cmake'], [('cmake/data/', 'cmake/')])
        if not add_wheel(arc, files['ninja'], [('ninja-1.13.2.data/scripts/', 'ninja/')]):
            raise SystemExit('ninja.exe not found in its wheel')
    else:
        for src, dst in SDK_PARTS:
            s = SDK / src
            if s.is_file():
                arc.add('sdk/' + dst, s.read_bytes(), 0o755)
            else:
                for top, _, fs in sorted(os.walk(s)):
                    for f in sorted(fs):
                        p = Path(top) / f
                        arc.add('sdk/' + dst + '/' + p.relative_to(s).as_posix(), p.read_bytes())
    arc.add('toolchain-id.txt', (TOOLCHAIN_ID + '\n').encode())
    arc.close()
    Path(str(path) + '.part').replace(path)
    entry = {'file': name, 'sha256': sha256(path), 'size': path.stat().st_size}
    print('  %s: %d MB, %d files' % (name, entry['size'] >> 20, len(arc.names)))
    return entry


def main():
    which = sys.argv[1:] or ['windows', 'linux']
    man = json.loads(MANIFEST.read_text()) if MANIFEST.is_file() else {}
    if man.get('id') != TOOLCHAIN_ID:
        man = {}
    man.update({'id': TOOLCHAIN_ID, 'url': RELEASE_URL})
    for osname in which:
        man[osname] = build(osname)
    MANIFEST.write_text(json.dumps(man, indent=2) + '\n')
    print('manifest:', MANIFEST)


if __name__ == '__main__':
    main()
