"""The project's own half of the Steam library artwork, into tool/art/steamart/ (in git, shipped in the app).

    .venv/Scripts/python scripts/make_steam_art.py [tab] [rink]

Nothing here comes from the game: the backgrounds are cut from the owner's own generated arena picture
(tool/art/steam_bg.jpg; without it a plain sheet of ice is drawn below) and the RINKMASTERED tab is our own lettering (site/assets/lockup.css, drawn by headless
Edge). The HITZ logo is not shipped: the app takes it from the player's own disc files, puts the tab on it and
the two over these pictures when it adds the shortcut (tool/rinktool/steamart.py).

  tab_back.png, tab_front.png   the tab of lockup V1 on the LOCKUP canvas: the plate behind the logo, the letters
                    before it (they cross the puck)
  hero.png          1920x620, finished (Steam lays the logo over it)
  capsule_bg.png    600x900     header_bg.png  920x430: the logo goes on these
  icon.png          the game program's icon
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tool' / 'art' / 'steamart'
sys.path.insert(0, str(ROOT / 'tool'))
from rinktool.steamart import LOCKUP  # noqa: E402

EDGE = r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'


# ---------------------------------------------------------------- the tab
def tab():
    """lockup V1's tab in its two layers, placed as site.js does it (the split in the word under the logo's puck)"""
    w, h = LOCKUP
    word = '<span><span class="ed-word"><span class="ed-rink">Rink</span><span class="ed-gap"></span><span class="ed-mastered">mastered</span></span></span>'
    css = (ROOT / 'site' / 'assets' / 'lockup.css').as_uri(), (ROOT / 'site' / 'assets' / 'theme-frost.css').as_uri()
    for name, hide in (('tab_back.png', '.ed-front'), ('tab_front.png', '.ed-tab:not(.ed-front)')):
        page = '''<!DOCTYPE html><html data-theme="frost"><head>
<link href="https://fonts.googleapis.com/css2?family=Archivo:ital,wdth,wght@1,100..125,900&display=block" rel="stylesheet">
<link rel="stylesheet" href="%s"><link rel="stylesheet" href="%s">
<style>html, body { margin: 0; background: transparent !important; overflow: hidden } body::before, body::after { display: none !important }
.lockup { --lw: 470px !important; --outline: 1.12 !important; position: absolute !important; left: 0; top: 0; filter: none !important }
.lockup-logo { height: %fpx !important } %s { opacity: 0 }</style></head>
<body><div class="lockup"><div class="lockup-logo"></div><span class="ed-tab">%s</span><span class="ed-tab ed-front">%s</span></div>
<script>document.fonts.load('italic 900 40px Archivo', 'Rinkmastered').then(function () {
  var lock = document.querySelector('.lockup'), tabs = lock.querySelectorAll('.ed-tab'), tab = tabs[0], gap = tab.querySelector('.ed-gap'), w = 470,
      cs = getComputedStyle(lock), v = function (n) { return parseFloat(cs.getPropertyValue(n)) || 0; };
  tabs.forEach(function (t) { t.style.setProperty('--gap', w * v('--split-w') + 'px'); });
  for (var i = 0; i < 2; i++) { var g = gap.getBoundingClientRect(); tab.style.left = tab.offsetLeft + w * v('--split-x') - (g.left + g.width / 2) + 'px'; }
  tab.style.left = tab.offsetLeft + v('--tab-x') * w + 'px';
  tabs[1].style.left = tab.style.left;
});</script></body></html>''' % (*css, 475 * 470 / w, hide, word, word)
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
            (Path(d) / 't.html').write_text(page, encoding='utf-8')
            subprocess.run([EDGE, '--headless=new', '--disable-gpu', '--user-data-dir=' + d + '/p', '--hide-scrollbars',
                            '--window-size=940,600', '--force-device-scale-factor=4', '--virtual-time-budget=8000',
                            '--default-background-color=00000000', '--screenshot=' + d + '/t.png', (Path(d) / 't.html').as_uri()],
                           check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=90)
            im = Image.open(d + '/t.png').convert('RGBA')
            im.load()
        im.crop((0, 0, 1880, round(1880 * h / w))).resize(LOCKUP, Image.LANCZOS).save(OUT / name, optimize=True)


# ---------------------------------------------------------------- the rink (feet; x along the rink, y across, z up)
HX, HY, RC = 100.0, 42.5, 28.0
RED, BLUE = np.array([.62, .035, .06]), np.array([.03, .10, .42])
ICE = np.array([.40, .58, .84])
TILE, TPX = 40.0, 4096          # the skate marks' texture: feet, pixels


def marks(seed=7):
    """skate marks (long faint arcs, short stops) as a tileable height-like texture, and its blurred levels"""
    rng = np.random.default_rng(seed)
    im = Image.new('L', (TPX, TPX), 0)
    acc = np.zeros((TPX, TPX), np.float32)
    for layer, (n, wmax, lo, hi, rr) in enumerate([(500, 1, 25, 80, (8, 90)), (110, 2, 60, 150, (6, 60)), (22, 3, 90, 190, (5, 40))]):
        im = Image.new('L', (TPX, TPX), 0)
        dr = ImageDraw.Draw(im)
        for _ in range(n):
            r = rng.uniform(*rr) * TPX / TILE
            cx, cy = rng.uniform(0, TPX, 2)
            a = rng.uniform(0, 2 * np.pi)
            span = min(rng.uniform(2, 14) * TPX / TILE / r, 2.5)
            t = np.linspace(a, a + span, 40)
            p = np.stack([cx + r * np.cos(t) - r * np.cos(a), cy + r * np.sin(t) - r * np.sin(a)], 1)
            c = int(rng.uniform(lo, hi))
            for ox in (-TPX, 0, TPX):
                for oy in (-TPX, 0, TPX):
                    q = p + (ox, oy)
                    if q[:, 0].max() > 0 and q[:, 0].min() < TPX and q[:, 1].max() > 0 and q[:, 1].min() < TPX:
                        dr.line([tuple(v) for v in q], fill=c, width=int(rng.integers(1, wmax + 1)))
        acc = np.maximum(acc, np.asarray(im, np.float32))
    base = Image.fromarray(acc.astype(np.uint8))
    out = []
    for k in range(7):
        s = TPX >> k
        out.append(np.asarray(base.resize((s, s), Image.BOX), np.float32) / 255)
    return out


def noise(x, y, seed, scale):
    """smooth value noise"""
    rng = np.random.default_rng(seed)
    g = rng.random((256, 256)).astype(np.float32)
    u, v = x / scale, y / scale
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    fu, fv = u - i, v - j
    fu, fv = fu * fu * (3 - 2 * fu), fv * fv * (3 - 2 * fv)
    a = g[j & 255, i & 255] * (1 - fu) + g[j & 255, (i + 1) & 255] * fu
    b = g[(j + 1) & 255, i & 255] * (1 - fu) + g[(j + 1) & 255, (i + 1) & 255] * fu
    return a * (1 - fv) + b * fv


def sample(levels, x, y, foot):
    """the marks at (x, y), from the level whose pixel is about as wide as the screen's (foot, feet)"""
    lv = np.clip(np.round(np.log2(np.maximum(foot * TPX / TILE, 1e-6))), 0, len(levels) - 1).astype(int)
    out = np.zeros_like(x, np.float32)
    for k, t in enumerate(levels):
        m = lv == k
        if m.any():
            s = t.shape[0]
            out[m] = t[(y[m] * s / TILE).astype(int) % s, (x[m] * s / TILE).astype(int) % s]
    return out


def band(d, half, soft):
    return np.clip((half - np.abs(d)) / soft + .5, 0, 1)


def paint(x, y, s):
    """the lines under the ice: (colour, cover)"""
    c = np.tile(ICE, (len(x), 1))

    def lay(m, col):
        nonlocal c
        c = c * (1 - m[:, None] * .93) + col * m[:, None] * .93
    r = np.hypot(x, y)
    for b in (-25, 25):
        lay(band(x - b, .5, s), BLUE)
    dash = band((y % 2) - 1, .42, s) * band(x, .13, s)                    # the centre line's white dashes
    lay(band(x, .5, s), RED)
    lay(dash * .75, ICE)
    lay(band(r - 15, .085, s), BLUE)
    lay(np.clip((.5 - r) / s + .5, 0, 1), BLUE)
    for cx in (-69, 69):
        for cy in (-22, 22):
            q = np.hypot(x - cx, y - cy)
            lay(band(q - 15, .085, s), RED)
            lay(np.clip((1 - q) / s + .5, 0, 1), RED)
    for cx in (-20, 20):
        for cy in (-22, 22):
            lay(np.clip((1 - np.hypot(x - cx, y - cy)) / s + .5, 0, 1), RED)
    for g in (-89, 89):
        lay(band(x - g, .085, s), RED)
    return c


def blur(a, r):
    """a gaussian, by rows then by columns, the edges held"""
    n = int(3 * r) + 1
    k = np.exp(-.5 * (np.arange(-n, n + 1) / r) ** 2)
    k /= k.sum()
    for ax in (0, 1):
        pad = [(0, 0)] * 3
        pad[ax] = (n, n)
        a = np.apply_along_axis(np.convolve, ax, np.pad(a, pad, 'edge'), k, 'valid')
    return a


def grade(lin, exposure=1.0, bloom=.10, shade=None):
    """bloom, a filmic curve, a cool tint, the vignette `shade` (0..1: how much light stays)"""
    h, w = lin.shape[:2]
    hot = np.clip(lin - .8, 0, 6)
    glow = np.zeros_like(lin)
    for r in (6, 22, 60):
        glow += blur(hot, r * h / 620)
    x = (lin + glow * bloom * 3) * exposure
    if shade is not None:
        x = x * shade[..., None]
    x = np.clip((x * (2.51 * x + .03)) / (x * (2.43 * x + .59) + .14), 0, 1)
    s = np.where(x <= .0031308, x * 12.92, 1.055 * x ** (1 / 2.4) - .055)
    s = np.clip(s + np.random.default_rng(2).normal(0, .004, (h, w, 1)), 0, 1)        # no banding in the dark
    return Image.fromarray((s * 255 + .5).astype(np.uint8))


def grid(size):
    return np.meshgrid(np.linspace(0, 1, size[0]), np.linspace(0, 1, size[1]))


def flat(size, origin, ftpp, rot, ss=2):
    """centre ice from straight above (linear light): `origin` is where the centre dot lies in the picture (px),
    ftpp the feet per pixel, rot the turn in degrees"""
    w, h = size[0] * ss, size[1] * ss
    k = ftpp / ss
    yy, xx = np.mgrid[0:h, 0:w]
    dx, dy = ((xx.ravel() + .5) - origin[0] * ss) * k, ((yy.ravel() + .5) - origin[1] * ss) * k
    c, sn = np.cos(np.radians(rot)), np.sin(np.radians(rot))
    x, y = dx * c - dy * sn, dx * sn + dy * c
    snow = noise(x, y, 3, 6.0) * .5 + noise(x, y, 4, 1.7) * .3 + noise(x, y, 5, .5) * .2
    light = .50 + .22 * noise(x, y, 9, 30.0) + .10 * noise(x, y, 10, 9.0)          # the lights' uneven pools
    col = paint(x, y, max(k, .015)) * (light * (.84 + .26 * snow))[:, None]
    col += (sample(marks(), x, y, np.full_like(x, k)) * (.3 + light))[:, None] * np.array([.50, .58, .66]) * 1.5
    return col.reshape(h, w, 3).reshape(size[1], ss, size[0], ss, 3).mean((1, 3))


def rink():
    # hero: the centre circle at the right; Steam lays the logo bottom left, so that side is darker
    s = (1920, 620)
    x, y = grid(s)
    v = 1 - .55 * np.clip(1 - x / .55, 0, 1) ** 1.3 - .9 * np.clip(np.hypot((x - .5) * 1.2, y - .5) - .30, 0, 1)
    grade(flat(s, (1230, 300), .057, -9), 1.0, shade=v).save(OUT / 'hero.png', optimize=True)
    # capsule: the logo at the top, the circle below it
    s = (600, 900)
    x, y = grid(s)
    v = 1 - 1.5 * np.clip(np.hypot(x - .5, (y - .5) * 1.1) - .22, 0, 1)
    grade(flat(s, (300, 610), .062, 7), .95, shade=v).save(OUT / 'capsule_bg.png', optimize=True)
    # header: the logo in the middle of the circle
    s = (920, 430)
    x, y = grid(s)
    v = 1 - 1.5 * np.clip(np.hypot((x - .5) * 1.3, y - .5) - .22, 0, 1)
    grade(flat(s, (460, 215), .085, -7), .95, shade=v).save(OUT / 'header_bg.png', optimize=True)


SOURCE = ROOT / 'tool' / 'art' / 'steam_bg.jpg'      # the owner's generated arena picture (2720x1530), ours


def picture():
    """the three backgrounds cut from SOURCE, darkened a little where the logo goes"""
    src = Image.open(SOURCE).convert('RGB')

    def cut(box, size, shade):
        a = np.asarray(src.crop(box).resize(size, Image.LANCZOS), np.float32)
        return Image.fromarray((a * np.clip(shade, 0, 1)[..., None] + .5).astype(np.uint8))
    s = (1920, 620)                     # Steam lays the logo bottom left
    x, y = grid(s)
    cut((0, 380, 2720, 1258), s, 1 - .45 * np.clip(1 - x / .5, 0, 1) * np.clip(y / .5, 0, 1)).save(OUT / 'hero.png', optimize=True)
    s = (600, 900)                      # the logo over the stands, the ice below
    x, y = grid(s)
    cut((850, 0, 1870, 1530), s, .92 - .5 * np.clip(np.hypot(x - .5, y - .5) - .45, 0, 1)).save(OUT / 'capsule_bg.png', optimize=True)
    s = (920, 430)
    x, y = grid(s)
    cut((0, 130, 2720, 1401), s, .85 - .5 * np.clip(np.hypot(x - .5, y - .5) - .40, 0, 1)).save(OUT / 'header_bg.png', optimize=True)


def icon():
    ico = Image.open(ROOT / 'native' / 'resources' / 'nhl_hitz_2003.ico')
    ico.size = max(ico.ico.sizes())
    ico.convert('RGBA').save(OUT / 'icon.png')


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    args = sys.argv[1:]
    if not args or 'tab' in args:
        tab()
        icon()
    if not args or 'rink' in args:
        picture() if SOURCE.is_file() else rink()
    for f in sorted(OUT.glob('*.png')):
        print(f.name, Image.open(f).size, '%d KB' % (f.stat().st_size >> 10))
