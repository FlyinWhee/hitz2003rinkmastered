"""Build the Mod Studio's runtime pack: what the Rinkmastered app downloads when a player asks for the Studio.

Most players never open the Studio, and it needs a lot (numpy, Pillow, OpenCV, MediaPipe for the faces made
from photos), so none of that is in the app: it is one archive per system, fetched on request from the Studio
page, checked against tool/rinktool/studio-pack.json and kept in the app's own folder (tool/rinktool/studio.py).
The Studio's own pages and scripts (a few MB) stay in the app, so they always match its version and a new
Studio does not mean a new download.

    python scripts/make_studio_pack.py lock            resolve the packages again (scripts/studio_pack.lock.json)
    python scripts/make_studio_pack.py [windows|linux] the archives into build/toolchain/, then the manifest

An archive holds python/: a standalone CPython 3.12 (the toolchain's pin) with the packages installed. Every
file comes from the lock, pinned by SHA-256. Upload the archives to the release named in the manifest's "url"
(tag studio-<id>; create it with `gh release create ... --latest=false`: the app's update feed reads
the release marked Latest). Changed packages mean a new PACK_ID.
"""
import json
import re
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

import make_toolchain as mt

ROOT = mt.ROOT
LOCK = ROOT / 'scripts' / 'studio_pack.lock.json'
MANIFEST = ROOT / 'tool' / 'rinktool' / 'studio-pack.json'
PACK_ID = 'sp2'   # sp2: + imageio-ffmpeg (the intro movie's converter, movie.py)
RELEASE_URL = 'https://github.com/FlyinWhee/hitz2003rinkmastered/releases/download/studio-%s/' % PACK_ID
# the headless OpenCV: the same cv2 without window support (no Qt / X11 libraries needed on Linux)
WANT = ['pillow==13.0.0', 'numpy==2.5.5', 'xxhash==4.1.0', 'resvg_py==0.5.0', 'mediapipe==1.4.0',
        'opencv-contrib-python-headless==5.1.0.95', 'imageio-ffmpeg==0.8.2']   # ffmpeg: a mod's intro movie
REPLACED = ('opencv_contrib_python-',)          # mediapipe asks for the full one: the headless one stands in
PLATFORMS = {'windows': ['win_amd64'],
             'linux': ['manylinux_2_28_x86_64', 'manylinux_2_27_x86_64', 'manylinux_2_17_x86_64', 'manylinux2014_x86_64']}
# never used by the Studio: Python's own tests and Tk, MediaPipe's tests, OpenCV's video decoder
SKIP = re.compile(r'(^|/)(test|tests|idlelib|tkinter|tcl|turtledemo|ensurepip|__pycache__)/|/lib/(tcl|tk|itcl|thread)[\d.]+/'
                  r'|opencv_videoio_ffmpeg\w*\.dll$')


def lock():
    out = {}
    for osname, plats in PLATFORMS.items():
        with tempfile.TemporaryDirectory() as d:
            cmd = [sys.executable, '-m', 'pip', 'download', '-q', '--disable-pip-version-check', '--only-binary=:all:',
                   '--python-version', '3.12', '-d', d]
            for p in plats:
                cmd += ['--platform', p]
            subprocess.run(cmd + WANT, check=True)
            rows = []
            for w in sorted(Path(d).glob('*.whl')):
                if w.name.startswith(REPLACED):
                    continue
                name, ver = w.name.split('-')[:2]
                with urllib.request.urlopen('https://pypi.org/pypi/%s/%s/json' % (name.replace('_', '-'), ver)) as r:
                    urls = json.load(r)['urls']
                u = next(x for x in urls if x['filename'] == w.name)
                if u['digests']['sha256'] != mt.sha256(w):
                    raise SystemExit('PyPI and the downloaded file differ: ' + w.name)
                rows.append({'url': u['url'], 'sha256': u['digests']['sha256']})
        out[osname] = rows
        print(osname, len(rows), 'packages')
    LOCK.write_text(json.dumps(out, indent=1) + '\n')


class Pruned(mt.Archive):
    def add(self, name, data, mode=0o644, link=None):
        if not SKIP.search(name):
            super().add(name, data, mode, link)


def add_package(arc, whl, site):
    """a wheel installed the way pip does it, without its command-line scripts"""
    with zipfile.ZipFile(whl) as z:
        for zi in z.infolist():
            if zi.is_dir():
                continue
            n = zi.filename
            m = re.match(r'[^/]+\.data/(purelib|platlib)/(.+)', n)
            if m:
                n = m.group(2)
            elif re.match(r'[^/]+\.data/', n):
                continue
            arc.add(site + n, z.read(zi), mt.wheel_mode(zi))


def build(osname):
    py = mt.fetch(*mt.PINS[osname]['python'])
    wheels = [mt.fetch(w['url'], w['sha256']) for w in json.loads(LOCK.read_text())[osname]]
    name = 'rinkmastered-studio-%s-%s.tar.xz' % (osname, PACK_ID)
    path = mt.OUT / name
    print('building', name)
    arc = Pruned(str(path) + '.part')
    mt.add_python(arc, py)
    site = 'python/Lib/site-packages/' if osname == 'windows' else 'python/lib/python3.12/site-packages/'
    for w in wheels:
        add_package(arc, w, site)
    arc.add('studio-pack-id.txt', (PACK_ID + '\n').encode())
    size = sum(m.size for m in arc.t.getmembers())
    arc.close()
    Path(str(path) + '.part').replace(path)
    e = {'file': name, 'sha256': mt.sha256(path), 'size': path.stat().st_size, 'unpacked': size}
    print('  %s: %d MB, %d MB unpacked, %d files' % (name, e['size'] >> 20, size >> 20, len(arc.names)))
    return e


def main():
    if sys.argv[1:] == ['lock']:
        return lock()
    man = json.loads(MANIFEST.read_text()) if MANIFEST.is_file() else {}
    if man.get('id') != PACK_ID:
        man = {}
    man.update({'id': PACK_ID, 'url': RELEASE_URL})
    for osname in sys.argv[1:] or ['windows', 'linux']:
        man[osname] = build(osname)
    MANIFEST.write_text(json.dumps(man, indent=2) + '\n')
    print('manifest:', MANIFEST)


if __name__ == '__main__':
    main()
