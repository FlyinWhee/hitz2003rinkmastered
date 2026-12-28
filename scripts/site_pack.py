"""Pack the website's media for the GitHub Pages deploy.

The site's pictures and video come from the game, so they stay out of git: they travel as one zip attached to a
GitHub Release (tag `site-media`), and .github/workflows/site.yml unpacks it into site/media at each deploy.

    python scripts/site_pack.py            # list what the pages use, what is missing, what is unused
    python scripts/site_pack.py --zip      # write build/site-media.zip with exactly the files the pages use
    python scripts/site_pack.py --prune    # delete files in site/media that no page uses (the tuner's logos stay)

Then upload the zip to the release, replacing the old one:
    gh release upload site-media build/site-media.zip --clobber     (first time: gh release create site-media --latest=false ...)
"""
import argparse, os, re, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SITE = os.path.join(ROOT, 'site')
MEDIA = os.path.join(SITE, 'media')
THEME = 'frost'
# named by site.js or the theme's style sheet, so not in the pages' markup: the lockup pictures (hero V1, mark V2),
# the trailer's still, the tiles' background
SCRIPTED = ['lockup_v1_%s.webp' % THEME, 'lockup_v2_%s.webp' % THEME, 'hero_poster.webp', 'rink_after.webp']
# used only by tune-lockup.html (a design tool, not deployed): kept by --prune, not packed
TOOL_ONLY = ['hitz_logo.webp', 'hitz_logo_small.webp']


def used():
    names = set(SCRIPTED)
    for f in sorted(os.listdir(SITE)):
        if not f.endswith('.html') or f == 'tune-lockup.html':
            continue
        s = open(os.path.join(SITE, f), encoding='utf-8').read()
        names.update(re.findall(r'media/([A-Za-z0-9_.-]+\.(?:jpg|png|webp|webm|mp4))', s))
        for shot in re.findall(r'data-shot="([a-z0-9_]+)"', s):        # slider thumbnails (site.js)
            names.update([shot + '_after.webp', shot + '_before.webp'])
    return names


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--zip', action='store_true', help='write build/site-media.zip')
    ap.add_argument('--prune', action='store_true', help='delete unused files in site/media')
    a = ap.parse_args()
    want = used()
    have = set(os.listdir(MEDIA)) if os.path.isdir(MEDIA) else set()
    present = sorted(want & have)
    missing = sorted(want - have)
    unused = sorted(have - want - set(TOOL_ONLY))
    size = sum(os.path.getsize(os.path.join(MEDIA, n)) for n in present)
    print('used by the pages: %d files, %.1f MB' % (len(present), size / 1e6))
    if missing:
        print('MISSING (the pages would show a gap):', ', '.join(missing))
    if unused:
        print('unused:', ', '.join(unused))
    if a.prune:
        for n in unused:
            os.remove(os.path.join(MEDIA, n))
        print('deleted %d unused files' % len(unused))
    if a.zip:
        out = os.path.join(ROOT, 'build', 'site-media.zip')
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
            for n in present:
                z.write(os.path.join(MEDIA, n), n)
        print('wrote', out, '(%.1f MB)' % (os.path.getsize(out) / 1e6))
    return 0


if __name__ == '__main__':
    sys.exit(main())
