"""Make the website's before/after images from two renderer frame-dump runs.

Run the game twice with RECOMP_FB_DUMP (once with the Original preset, once with
Enhanced; see docs/DEVELOPING.md), then:

    python scripts/site_media.py <original dump dir> <enhanced dump dir>

The attract mode plays the same camera path in both runs, so frame N of one run
matches frame N of the other (the teams it picks can differ). The images are game
screenshots: they go to site/media/, which git ignores. The owner approves them
before anything is published.
"""
import os
import sys

from PIL import Image

# name: frame index in both runs
PAIRS = {'title': 50, 'arena': 57, 'rink': 61, 'goalie': 67}

def main(orig, enh):
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'site', 'media')
    os.makedirs(out, exist_ok=True)
    for name, i in PAIRS.items():
        a = Image.open(os.path.join(orig, 'fd3d_%05d.bmp' % i)).convert('RGB')
        b = Image.open(os.path.join(enh, 'fd3d_%05d.bmp' % i)).convert('RGB')
        a.resize((640, 480), Image.NEAREST).save(os.path.join(out, name + '_before.png'))
        b.resize((1920, 1080), Image.LANCZOS).save(os.path.join(out, name + '_after.jpg'), quality=90)
        print(name, a.size, b.size)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
