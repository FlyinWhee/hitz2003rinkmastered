"""Rinkmastered: set up NHL Hitz 2003 from your own disc, play it, manage mods, add it to Steam, open the Studio.

    Rinkmastered                 the window
    Rinkmastered --play          start the game and wait for it (what the Steam shortcut runs)
    Rinkmastered --studio        the Mod Studio on its own
    Rinkmastered --studio --serve [--port N]   the Studio without a window (open the address in a browser)
    Rinkmastered --setup <install folder> <disc>   set up without the window
    Rinkmastered --after-update  (internal) finish an update
"""
import argparse
import sys

from . import install as inst, paths, play, update


def main(argv=None):
    ap = argparse.ArgumentParser(prog='Rinkmastered', description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--play', action='store_true')
    ap.add_argument('--studio', action='store_true')
    ap.add_argument('--serve', action='store_true')
    ap.add_argument('--port', type=int, default=0)
    ap.add_argument('--setup', nargs='+', metavar='PATH')
    ap.add_argument('--after-update', action='store_true')
    ap.add_argument('--debug', action='store_true', help='web inspector in the window')
    a = ap.parse_args(argv)
    if a.after_update:
        update.after_update()
    if a.setup:
        job = inst.Job()
        rec = inst.setup(a.setup[0], a.setup[1] if len(a.setup) > 1 else None, job)
        print('Set up in', a.setup[0], rec.get('version'))
        return 0
    if a.play:
        i = paths.current_install()
        if i and paths.player(i).is_file():
            return play.play_and_wait(i)
        # nothing to play yet: fall through to the window, which opens on setup
    if a.studio and a.serve:
        from . import studio      # noqa: PLC0415
        i = paths.current_install()
        if not i:
            print('Set up the game first.')
            return 1
        url = studio.start(i, a.port)
        print('Rinkmastered Studio on', url, flush=True)
        studio.wait()
        return 0
    from . import app       # noqa: PLC0415 -- the window's library only when a window is wanted
    app.run(studio_only=a.studio, debug=a.debug)
    return 0


if __name__ == '__main__':
    sys.exit(main())
