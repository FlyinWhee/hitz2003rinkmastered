"""A mod's own intro movie: any video the user picks, converted for the game (native/src/hitz_movie.c).

The game plays movies/intro.mpg in the mod's folder in place of its intro movie (FMV.avi), whole on any
screen (black bars where the shapes differ), with its sound; any length up to 6 minutes (the game's own
movie runs hidden under it as the screen's clock). The format is MPEG-1 video with MP2 sound in an MPEG
program stream, what the game's small decoder (pl_mpeg) reads on Windows and Linux. ffmpeg (the
imageio-ffmpeg package: a pinned ffmpeg for each OS) converts:

    sized to fit 1280 x 720 or 1920 x 1080 (never enlarged), its shape kept;
    the nearest MPEG-1 frame rate up to 30;
    48 kHz stereo sound (the game's mix), or none.

Beside it: intro.jpg (a frame for the Studio) and intro.json (what was converted, from what).
"""
import json
import os
import re
import subprocess
import threading
import time

import hitzdata

MAX_SECONDS = 355          # the game's longest movie (Mocap.avi, 363 s) runs under it
SIZES = {'720': (1280, 720, '6M'), '1080': (1920, 1080, '10M')}
RATES = [(24000, 1001), (24, 1), (25, 1), (30000, 1001), (30, 1)]
_jobs = {}                 # mod -> the conversion's state
_lock = threading.Lock()


def _ffmpeg():
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        raise RuntimeError("the Studio's video converter (ffmpeg) is missing: update the Studio download")


def _dir(mod):
    return os.path.join(hitzdata.MODS, mod, 'movies')


def _hide():
    return {'creationflags': 0x08000000} if os.name == 'nt' else {}     # no console window


def probe(src):
    """the source's duration (s), size, frame rate and whether it has sound, read from ffmpeg's report"""
    r = subprocess.run([_ffmpeg(), '-hide_banner', '-i', src], capture_output=True, text=True,
                       errors='replace', **_hide())
    t = r.stderr
    m = re.search(r'Duration: (\d+):(\d+):(\d+(?:\.\d+)?)', t)
    v = re.search(r'Stream #[^\n]*Video:[^\n]*?(\d{2,5})x(\d{2,5})[^\n]*?(?:, ([\d.]+) fps|, ([\d.]+) tbr)', t)
    if not m or not v:
        raise ValueError('not a video ffmpeg can read')
    fps = float(v.group(3) or v.group(4) or 30)
    sar = re.search(r'Video:[^\n]*SAR (\d+):(\d+)', t)
    w, h = int(v.group(1)), int(v.group(2))
    if sar and int(sar.group(2)):
        w = round(w * int(sar.group(1)) / int(sar.group(2)))     # anamorphic: its shown width
    return {'seconds': int(m.group(1)) * 3600 + int(m.group(2)) * 60 + float(m.group(3)),
            'w': w, 'h': h, 'fps': fps, 'sound': bool(re.search(r'Stream #[^\n]*Audio:', t))}


def _rate(fps):
    """the MPEG-1 frame rate nearest the source's, at most 30 (a 50 / 60 fps video plays at half)"""
    if fps > 31:
        fps /= 2
    return min(RATES, key=lambda r: abs(r[0] / r[1] - fps))


def _fit(w, h, size):
    mw, mh = SIZES[size][:2]
    k = min(1.0, mw / w, mh / h)
    return max(16, int(w * k) // 2 * 2), max(16, int(h * k) // 2 * 2)


def status(mod):
    """the conversion running or last run, and the movie the mod has"""
    with _lock:
        job = dict(_jobs.get(mod) or {})
    d = _dir(mod)
    meta = None
    if os.path.exists(os.path.join(d, 'intro.mpg')):
        try:
            with open(os.path.join(d, 'intro.json'), encoding='utf-8') as f:
                meta = json.load(f)
        except (OSError, ValueError):
            meta = {}
        meta['bytes'] = os.path.getsize(os.path.join(d, 'intro.mpg'))
        meta['has_thumb'] = os.path.exists(os.path.join(d, 'intro.jpg'))
    return {'job': job, 'movie': meta}


def remove(mod):
    for f in ('intro.mpg', 'intro.jpg', 'intro.json'):
        p = os.path.join(_dir(mod), f)
        if os.path.exists(p):
            os.remove(p)
    return status(mod)


def convert(mod, src, name, size='720'):
    """start converting the file src (the user's upload, removed afterwards) in the background"""
    if size not in SIZES:
        size = '720'
    info = probe(src)
    if info['seconds'] > MAX_SECONDS:
        os.remove(src)
        raise ValueError('%d:%02d long: the game plays up to %d:%02d. Trim it first.'
                         % (info['seconds'] // 60, info['seconds'] % 60, MAX_SECONDS // 60, MAX_SECONDS % 60))
    with _lock:
        if (_jobs.get(mod) or {}).get('state') == 'running':
            raise ValueError('a movie is being converted already')
        _jobs[mod] = {'state': 'running', 'pct': 0, 'msg': 'starting', 'name': name}
    threading.Thread(target=_run, args=(mod, src, name, size, info), daemon=True).start()
    return status(mod)


def _set(mod, **kw):
    with _lock:
        _jobs.setdefault(mod, {}).update(kw)


def _run(mod, src, name, size, info):
    d = _dir(mod)
    os.makedirs(d, exist_ok=True)
    out = os.path.join(d, 'intro.mpg.tmp')
    try:
        w, h = _fit(info['w'], info['h'], size)
        rn, rd = _rate(info['fps'])
        rate = SIZES[size][2]
        cmd = [_ffmpeg(), '-hide_banner', '-y', '-i', src, '-map', '0:v:0', '-map', '0:a:0?',
               '-vf', 'scale=%d:%d:flags=lanczos,setsar=1' % (w, h), '-r', '%d/%d' % (rn, rd),
               '-c:v', 'mpeg1video', '-b:v', rate, '-maxrate', rate, '-bufsize', '4M', '-g', '15', '-bf', '2',
               '-c:a', 'mp2', '-b:a', '256k', '-ar', '48000', '-ac', '2',
               '-f', 'mpeg', '-progress', 'pipe:1', '-nostats', out]
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors='replace', **_hide())
        err = []
        threading.Thread(target=lambda: err.extend(p.stderr), daemon=True).start()
        for line in p.stdout:
            if line.startswith('out_time_us=') or line.startswith('out_time_ms='):
                try:
                    t = int(line.split('=')[1]) / 1e6
                except ValueError:
                    continue
                _set(mod, pct=min(99, int(100 * t / max(info['seconds'], 0.1))), msg='converting')
        if p.wait() != 0:
            raise RuntimeError('ffmpeg failed: ' + ''.join(err[-6:]).strip()[-400:])
        _set(mod, pct=99, msg='a picture for the Studio')
        thumb = os.path.join(d, 'intro.jpg')
        subprocess.run([_ffmpeg(), '-hide_banner', '-y', '-ss', '%.2f' % min(info['seconds'] * 0.3, 10), '-i', out,
                        '-frames:v', '1', '-vf', 'scale=480:-2', '-f', 'image2', thumb], capture_output=True, **_hide())
        os.replace(out, os.path.join(d, 'intro.mpg'))
        with open(os.path.join(d, 'intro.json'), 'w', encoding='utf-8') as f:
            json.dump({'source': name, 'seconds': round(info['seconds'], 2), 'w': w, 'h': h,
                       'fps': round(rn / rd, 3), 'sound': info['sound'], 'size': size,
                       'made': time.strftime('%Y-%m-%d %H:%M')}, f, indent=1)
        _set(mod, state='done', pct=100, msg='done')
    except Exception as e:                                    # noqa: BLE001 (the page shows it)
        _set(mod, state='error', msg=str(e))
        if os.path.exists(out):
            os.remove(out)
    finally:
        try:
            os.remove(src)
        except OSError:
            pass
