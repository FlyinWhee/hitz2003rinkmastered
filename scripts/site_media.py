"""Make the website's before/after images from same-moment pairs written by the game.

1. Run the game with a throwaway data folder (no mods, settings you do not mind losing) and the
   pair hook, from native/ so it finds game\\default.xbe:
       set NHLHITZ_BASE=<empty folder>
       set RECOMP_SITE_PAIR=<shots folder>\\pair.txt
       set RECOMP_PAD_LIVE=<pad file>        (only to reach the menus: append "start", "a", ...)
       build\\Release\\nhl_hitz_2003.exe
2. Let the title screen run into attract mode (the CPU plays a demo game), and write a name into
   pair.txt whenever the picture is worth keeping. The game writes <name>_orig.bmp with the Original
   preset, switches to Enhanced (16:9) and writes the next six frames <name>_enh_1..6.bmp, then goes back:
   the same moment of play under both looks (backend_d3d11.c, site_pair_frame).
3. python scripts/site_media.py <shots folder>
   A line "clip <name> <frames>" in pair.txt records Enhanced frames instead (every 2nd frame, 30 a second);
   python scripts/site_media.py --clip <shots folder>\<name> turns them into site/media/hero.webp, the home
   page's looping reel (a stand-in until real recorded footage replaces it).

SHOTS below maps each website picture to a pair. The images are game screenshots: they go to
site/media/, which git ignores, and the owner approves them before anything is published.
"""
import os
import sys

from PIL import Image

# website name: (pair name, Enhanced frame to use). Gameplay is already wide on the first Enhanced
# frame (1: the closest moment to the Original one); the menus finish widening a frame later (2).
SHOTS = {
    'faceoff': ('play13', 1),
    'rink':    ('play16', 1),
    'boards':  ('play12', 1),
    'zone':    ('play20', 1),
    'goalie':  ('play03', 1),
    'crowd':   ('play07', 1),
    'intro':   ('play01', 1),
    'menu':    ('menu_main', 2),
    'teams':   ('menu_teams', 2),
}


def main(shots):
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'site', 'media')
    os.makedirs(out, exist_ok=True)
    for name, (pair, k) in SHOTS.items():
        a = Image.open(os.path.join(shots, pair + '_orig.bmp')).convert('RGB')
        b = Image.open(os.path.join(shots, '%s_enh_%d.bmp' % (pair, k))).convert('RGB')
        a.resize((640, 480), Image.NEAREST).save(os.path.join(out, name + '_before.png'))
        if b.size != (1920, 1080):
            b = b.resize((1920, 1080), Image.LANCZOS)
        b.save(os.path.join(out, name + '_after.jpg'), quality=90)
        print(name, pair, a.size, b.size)


def clip(stem, width=1280):
    import glob
    files = sorted(glob.glob(stem + '_[0-9][0-9][0-9][0-9].bmp'))
    if not files:
        sys.exit('no frames ' + stem + '_0000.bmp...')
    h = width * 9 // 16
    fr = [Image.open(f).convert('RGB').resize((width, h), Image.LANCZOS) for f in files]
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'site', 'media', 'hero.webp')
    fr[0].save(out, save_all=True, append_images=fr[1:], duration=33, loop=0, quality=62, method=4)
    print('hero.webp: %d frames, %d KB' % (len(fr), os.path.getsize(out) // 1024))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--clip':
        clip(sys.argv[2])
    elif len(sys.argv) == 2:
        main(sys.argv[1])
    else:
        sys.exit(__doc__)
