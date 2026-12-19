"""Write a release's signed update feed (feed.json), what installed apps read to update themselves.

    UPDATE_SIGNING_KEY=<hex seed> python scripts/make_update_feed.py --version 1.0.1 --tag v1.0.1 \
        --win Rinkmastered.exe --linux Rinkmastered-x86_64.AppImage [--notes "..."] --out feed.json

Run by the Public app workflow (.github/workflows/app-public.yml) for a release with a version: the key is the
repository secret UPDATE_SIGNING_KEY (its public half is tool/rinktool/update.py UPDATE_KEY). The assets' addresses
are the release's own download links, so they work once the release is published; the apps read the feed of the
newest published release (update.FEED_URL).
"""
import argparse
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tool'))
from rinktool import ed25519, update  # noqa: E402

REPO = 'FlyinWhee/hitz2003rinkmastered'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--version', required=True)
    ap.add_argument('--tag', required=True)
    ap.add_argument('--win', required=True)
    ap.add_argument('--linux', required=True)
    ap.add_argument('--notes', default='')
    ap.add_argument('--out', default='feed.json')
    a = ap.parse_args()
    seed = os.environ.get('UPDATE_SIGNING_KEY', '').strip()
    if len(seed) != 64:
        sys.exit('UPDATE_SIGNING_KEY (the 32-byte seed, hex) is not set')
    if ed25519.public_key(bytes.fromhex(seed)).hex() != update.UPDATE_KEY:
        sys.exit('UPDATE_SIGNING_KEY is not the key the apps trust (update.UPDATE_KEY)')
    base = 'https://github.com/%s/releases/download/%s/' % (REPO, a.tag)
    doc = update.make_feed(a.version, a.notes, {'win32': (base + Path(a.win).name, a.win),
                                                'linux': (base + Path(a.linux).name, a.linux)}, seed)
    Path(a.out).write_text(json.dumps(doc, indent=1), encoding='utf-8')
    print('feed for', a.version, '->', a.out)


if __name__ == '__main__':
    main()
