"""The Steam library artwork the app puts beside its shortcut (tool/rinktool/steam.py), into tool/art/steam/.

    .venv/Scripts/python scripts/make_steam_art.py

Made from the locked lockup (rinkmastered_logo_v1.png next to the repo's folder) and the website's game captures
(site/media). Like those it is never in git (tool/.gitignore); tool/build.py bundles the folder when it is there.
  capsule.png 600x900, header.png 920x430, hero.png 1920x620 (no logo: Steam lays logo.png over it), logo.png, icon.png
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
MEDIA = ROOT / 'site' / 'media'
OUT = ROOT / 'tool' / 'art' / 'steam'
NAVY = (6, 12, 24)


def lockup():
    """the lockup without the faint specks around it"""
    im = Image.open(ROOT.parent / 'rinkmastered_logo_v1.png').convert('RGBA')
    a = np.asarray(im).copy()
    solid = Image.fromarray(((a[..., 3] > 128) * 255).astype(np.uint8))
    near = solid.filter(ImageFilter.MinFilter(5)).filter(ImageFilter.MaxFilter(9))     # specks go, the edge stays
    a[..., 3] = np.where(np.asarray(near) > 0, a[..., 3], 0)
    im = Image.fromarray(a)
    return im.crop(im.getbbox())


def shot(name, box, size):
    return Image.open(MEDIA / name).convert('RGB').crop(box).resize(size, Image.LANCZOS)


def shade(im, mask):
    """darken towards navy by mask (0..1, the picture's shape)"""
    a = np.asarray(im).astype(np.float32)
    m = np.clip(mask, 0, 1)[..., None]
    return Image.fromarray((a * (1 - m) + np.array(NAVY, np.float32) * m + 0.5).astype(np.uint8))


def grid(size):
    w, h = size
    return np.meshgrid(np.linspace(0, 1, w), np.linspace(0, 1, h))


def put(im, logo, width, centre):
    l = logo.resize((width, round(width * logo.height / logo.width)), Image.LANCZOS)
    x, y = round(centre[0] - l.width / 2), round(centre[1] - l.height / 2)
    sh = Image.new('RGBA', im.size, (0, 0, 0, 0))
    sh.paste((0, 0, 0, 170), (x, y + 6), l.getchannel('A'))
    im = Image.alpha_composite(im.convert('RGBA'), sh.filter(ImageFilter.GaussianBlur(12)))
    im.alpha_composite(l, (x, y))
    return im.convert('RGB')


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    logo = lockup()
    # capsule: the goalie, the lockup over the dark foot
    s = (600, 900)
    x, y = grid(s)
    im = shade(shot('goalie_after.jpg', (640, 190, 1233, 1080), s), np.clip((y - .42) / .33, 0, 1) * .93)
    put(im, logo, 548, (300, 735)).save(OUT / 'capsule.png', optimize=True)
    # header: the goalie on the left, the lockup on the right
    s = (920, 430)
    x, y = grid(s)
    im = shade(shot('goalie_after.jpg', (647, 190, 1920, 785), s), np.clip((x - .3) / .2, 0, 1) * .95)
    put(im, logo, 490, (655, 215)).save(OUT / 'header.png', optimize=True)
    # hero: the rink; the logo goes bottom left, so that side is calm
    s = (1920, 620)
    x, y = grid(s)
    m = np.maximum(np.clip(1 - x / .6, 0, 1) * .85, np.clip((y - .6) / .4, 0, 1) * .45)
    shade(shot('rink_after.jpg', (0, 190, 1843, 785), s), m + .08).save(OUT / 'hero.png', optimize=True)
    logo.resize((1000, round(1000 * logo.height / logo.width)), Image.LANCZOS).save(OUT / 'logo.png', optimize=True)
    ico = Image.open(ROOT / 'native' / 'resources' / 'nhl_hitz_2003.ico')
    ico.size = max(ico.ico.sizes())
    ico.convert('RGBA').save(OUT / 'icon.png')
    for f in sorted(OUT.glob('*.png')):
        print(f.name, Image.open(f).size, '%d KB' % (f.stat().st_size >> 10))


if __name__ == '__main__':
    main()
