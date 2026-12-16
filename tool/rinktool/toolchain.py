"""The build tools for building the game on this PC: one pinned download, fetched on the first build.

toolchain.json (written by scripts/make_toolchain.py) names the archive for each system, its SHA-256 and
the release it is on. The archive is downloaded once, checked, and unpacked into
<app folder>/toolchain/<id>/ (python/, zig/, and cmake/ + ninja/ on Windows or sdk/ on Linux). A finished
unpack leaves a .complete marker; anything else in that folder is a broken attempt and is redone.

HITZ_TOOLCHAIN_ARCHIVE=<file> uses a local archive instead of downloading it (still checked);
HITZ_TOOLCHAIN_DIR=<folder> uses an unpacked toolchain as it is.
"""
import hashlib
import json
import os
import shutil
import tarfile
import urllib.request
from pathlib import Path

from . import paths

OS = 'windows' if paths.WINDOWS else 'linux'


def manifest(name='toolchain.json'):
    p = Path(__file__).resolve().parent / name
    if not p.is_file():
        p = paths.bundle_dir() / 'rinktool' / name
    return json.loads(p.read_text())


def layout(d):
    """{zig, cmake, ninja, linux_sdk, python} inside an unpacked toolchain folder"""
    d = Path(d)
    if paths.WINDOWS:
        return {'python': [str(d / 'python' / 'python.exe')], 'zig': d / 'zig' / 'zig.exe',
                'cmake': d / 'cmake' / 'bin' / 'cmake.exe', 'ninja': d / 'ninja' / 'ninja.exe'}
    return {'python': [str(d / 'python' / 'bin' / 'python3')], 'zig': d / 'zig' / 'zig', 'linux_sdk': d / 'sdk'}


def _sha256(p, job=None):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def _download(url, dest, size, job, what):
    part = dest.with_suffix(dest.suffix + '.part')
    done = 0
    with urllib.request.urlopen(url, timeout=60) as r, open(part, 'wb') as f:   # noqa: S310 -- the pinned release
        while True:
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
            done += len(b)
            job.stage = 'Downloading %s (%d of %d MB)' % (what, done >> 20, size >> 20)
            job.done, job.total = done, size
            if job.cancel:
                break
    if job.cancel:
        part.unlink(missing_ok=True)
        raise RuntimeError('Cancelled.')
    part.replace(dest)


def ensure(job):
    """the unpacked toolchain's folder, downloading and unpacking it the first time"""
    if os.environ.get('HITZ_TOOLCHAIN_DIR'):
        return Path(os.environ['HITZ_TOOLCHAIN_DIR'])
    return fetch_pack(job, manifest(), paths.tool_home() / 'toolchain', 'the build tools', 'HITZ_TOOLCHAIN_ARCHIVE')


def fetch_pack(job, man, base, what, archive_env):
    """a pinned pack (the build tools, the Studio's runtime) unpacked into base/<id>; returns that folder.
    archive_env names the variable that gives a local archive instead of the download (still checked)."""
    entry = man.get(OS)
    if not entry:
        raise RuntimeError('%s: nothing is published for this system yet.' % (what[0].upper() + what[1:]))
    d = base / man['id']
    if (d / '.complete').is_file():
        return d
    base.mkdir(parents=True, exist_ok=True)
    # the archive and its unpacked files at once
    need = entry['size'] + int(entry['unpacked'] * 1.1) if entry.get('unpacked') else entry['size'] * 6
    free = shutil.disk_usage(base).free
    if free < need:
        raise RuntimeError('Not enough free space for %s in %s: %.1f GB needed, %.1f GB free.'
                           % (what, base, need / 1e9, free / 1e9))
    local = os.environ.get(archive_env)
    arc = Path(local) if local else base / entry['file']
    if not (arc.is_file() and arc.stat().st_size == entry['size'] and _sha256(arc) == entry['sha256']):
        if local:
            raise RuntimeError('%s does not match its manifest: %s' % (archive_env, arc))
        try:
            _download(man['url'] + entry['file'], arc, entry['size'], job, what)
        except OSError as e:       # no connection, or the release is not there
            raise RuntimeError('Could not download %s (%s). Check your internet connection and try again.' % (what, e)) from e
        job.stage = 'Checking ' + what
        if _sha256(arc) != entry['sha256']:
            arc.unlink()
            raise RuntimeError('The download of %s is damaged (checksum mismatch). Try again.' % what)
    job.stage = 'Unpacking ' + what
    job.done, job.total = 0, entry.get('unpacked', 0)
    tmp = base / (man['id'] + '.unpacking')
    shutil.rmtree(tmp, ignore_errors=True)
    shutil.rmtree(d, ignore_errors=True)
    kw = {'filter': 'data'} if hasattr(tarfile, 'data_filter') else {}
    with tarfile.open(arc, 'r:xz') as t:
        for m in t:
            if job.cancel:
                break
            t.extract(m, tmp, **kw)
            job.done = min(job.total, job.done + m.size)
    if job.cancel:
        shutil.rmtree(tmp, ignore_errors=True)
        raise RuntimeError('Cancelled.')
    (tmp / '.complete').write_text(man['id'] + '\n')
    tmp.replace(d)
    if not local:
        arc.unlink(missing_ok=True)
    for old in base.iterdir():          # an older pack is never used again
        if old.is_dir() and old.name != man['id']:
            shutil.rmtree(old, ignore_errors=True)
    return d
