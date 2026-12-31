"""Hitz Mod Studio: a local web app for editing NHL Hitz 2003 recomp mods (teams, players and their art).

    python server.py [--port 8023]

Serves http://127.0.0.1:<port>/ (this machine only) and opens it in the browser. Mods live in
%LOCALAPPDATA%\\NHLHitz2003\\mods\\<name>\\ -- the folder the recomp reads while the mod is active.
"""
import argparse
import configparser
import io
import json
import os
import sys
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import hitzdata  # noqa: E402

_IMPORTING = {'what': '', 'done': 0, 'total': 0}      # how a fetch is getting on
_SETTINGS_LOCK = __import__('threading').Lock()
_IMPORTS = {}        # mod -> the last fetched NHL import (nhl.import_prepare), for re-rating it with other dials
import lineups  # noqa: E402
import nhl  # noqa: E402
import logos  # noqa: E402
import jerseys  # noqa: E402
import modpkg  # noqa: E402
import movie  # noqa: E402
import saving  # noqa: E402
import commentator  # noqa: E402
import faces  # noqa: E402
import menuart  # noqa: E402
import menufonts  # noqa: E402

_WARMED = set()                    # the mods whose teams' logos are being (or were) made ready


def warm(mod):
    """every NHL team's logo renders (palette, crest shape, the NHL's versions) made in the background, so
    opening a team's uniforms does not wait for them; the renders stay on disk (logos.source_logo)"""
    if mod in _WARMED:
        return
    _WARMED.add(mod)

    def run():
        for ab in sorted(nhl.SLOT_OF):
            try:
                jerseys.team_logos(mod, ab)
                jerseys.nhl_list(ab)
            except Exception:      # noqa: BLE001 -- a team without a logo yet: it is made when asked
                pass
    import threading
    threading.Thread(target=run, daemon=True, name='warm-' + mod).start()


# ------------------------------------------------------------------ faces (facegen.py), one job at a time
HEADSHOT = 'https://assets.nhle.com/mugs/nhl/latest/%d.png'
_FACEJOB = {'running': False, 'done': 0, 'total': 0, 'current': '', 'log': [], 'error': None, 'mod': None}


def headshot(nhl_id):
    """the NHL.com headshot of a player (cached a year)"""
    return nhl._get(HEADSHOT % int(nhl_id), binary=True, max_age=365 * 86400)


def face_job(mod, players):
    """make heads and faces for [{first, last, nhl_id, donor?}] in the background (/api/face/job follows it)"""
    import threading
    import time
    if _FACEJOB['running']:
        raise ValueError('faces are being made already')
    _FACEJOB.update(running=True, done=0, total=len(players), current='', log=[], error=None, mod=mod, started=time.time())

    def run():
        import facegen
        try:
            todo = []
            for p in players:
                _FACEJOB['current'] = 'fetching %s %s' % (p['first'], p['last'])
                try:
                    own = facegen.photo_path(mod, hitzdata.name_key(p['first'], p['last']))
                    todo.append(dict(p, photo=own, own=True) if os.path.exists(own) else dict(p, photo=headshot(p['nhl_id'])))
                except (OSError, ValueError, KeyError, TypeError) as e:
                    _FACEJOB['log'].append('%s %s: no headshot (%s)' % (p['first'], p['last'], e))
                    _FACEJOB['done'] += 1
            for i in range(0, len(todo), 4):              # written to the mod four at a time
                part = todo[i:i + 4]
                _FACEJOB['current'] = ', '.join('%s %s' % (p['first'], p['last']) for p in part)
                facegen.make(mod, part, log=_FACEJOB['log'].append, batch=len(part))
                _FACEJOB['done'] += len(part)
        except PermissionError:
            _FACEJOB['error'] = 'the mod\'s head files are in use: close the game, then make them again'
        except Exception as e:      # noqa: BLE001 -- shown to the user
            _FACEJOB['error'] = '%s: %s' % (type(e).__name__, e)
        finally:
            _FACEJOB['running'] = False
            _FACEJOB['current'] = ''
    threading.Thread(target=run, daemon=True, name='faces').start()


def face_info(mod):
    """what the Faces tab needs: can faces be made here, and the mod's made ones"""
    import facegen
    g = None
    recs = facegen.records(mod) if mod else {}
    out = {}
    for k, r in recs.items():
        out[k] = dict(r)
        try:
            if g is None:
                g = facegen.game()
            out[k]['donor_name'] = g.name.get(int(r['donor'], 16), '')
            out[k]['ranked_names'] = [g.name.get(int(x, 16), '') for x in r.get('ranked', [])]
        except Exception:           # noqa: BLE001 -- no game data: names left out
            pass
    return {'missing': facegen.available(), 'made': out, 'photos': facegen.photos(mod) if mod else {}, 'job': dict(_FACEJOB)}


_MODEL = None                      # the skater model as JSON, read once
_GMODEL = None                     # the goalie's


def _gmask(q, cols):
    """the helmet of a goalie picture's query (mask: its design; logo: top / sides; limg: the picture; lout: 1 = outlined; lsz, ldx, ldy: its size and place)"""
    st = dict(goalie_mask=q.get('mask', ''), goalie_mask_logo=q.get('logo', ''), goalie_mask_img=q.get('limg', ''),
              goalie_mask_outline=q.get('lout') == '1', goalie_mask_size=float(q.get('lsz') or 1),
              goalie_mask_dx=float(q.get('ldx') or 0), goalie_mask_dy=float(q.get('ldy') or 0))
    return jerseys.mask_opts(q.get('mod'), q.get('abbr'), st, cols)
SETTINGS = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ.get('LOCALAPPDATA', '')), 'NHLHitz2003', 'settings.ini')


def safe_mod(name):
    if not name or any(c in name for c in '\\/:*?"<>|') or '..' in name:
        raise ValueError('invalid mod name')
    return name


def nhl_page(ctx, settings):
    """the NHL Rosters page's data: the fetched league, the mod's rules, and what they make of it"""
    import ratings
    import rosters
    s = ratings.load_settings(ctx['mod'], settings)
    return dict(rosters.fetched(ctx), settings=s, defaults=ratings.DEFAULTS, view=rosters.view(ctx, s))


def list_mods():
    modpkg.unpack_drops()                       # packages dropped into mods\, as the game does
    cp = configparser.ConfigParser(interpolation=None)
    cp.read(SETTINGS)
    active = cp.get('mods', 'active', fallback='')
    names = sorted(d for d in os.listdir(hitzdata.MODS)) if os.path.isdir(hitzdata.MODS) else []
    names = [n for n in names if os.path.isdir(os.path.join(hitzdata.MODS, n)) and not n.endswith(('.unpack', '.old'))]
    return {'mods': names, 'active': active,
            'titles': {n: modpkg.info(n)['title'] for n in names}}


def set_active(name):
    cp = configparser.ConfigParser(interpolation=None)
    cp.optionxform = str
    cp.read(SETTINGS)
    if not cp.has_section('mods'):
        cp.add_section('mods')
    cp.set('mods', 'active', name)
    with open(SETTINGS, 'w') as fh:
        cp.write(fh, space_around_delimiters=False)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send(self, code, body, ctype='application/json'):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(data)))
        if self.path.startswith('/static/') or self.path == '/':
            self.send_header('Cache-Control', 'no-cache')      # the page's modules: always the current ones
        self.end_headers()
        self.wfile.write(data)

    def _body(self):
        n = int(self.headers.get('Content-Length', 0))
        return json.loads(self.rfile.read(n) or b'{}')

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        try:
            if u.path == '/':
                self._send(200, open(os.path.join(HERE, 'static', 'index.html'), 'rb').read(), 'text/html; charset=utf-8')
            elif u.path.startswith('/static/'):            # the editor's scripts and styles (and static/vendor/)
                rel = u.path[len('/static/'):]
                parts = rel.split('/')
                if len(parts) > 2 or (len(parts) == 2 and parts[0] != 'vendor') or '..' in rel:
                    parts = ['-']
                name = parts[-1]
                f = os.path.join(HERE, 'static', *parts)
                types = {'.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml'}
                ext = os.path.splitext(name)[1]
                if ext in types and os.path.isfile(f):
                    self._send(200, open(f, 'rb').read(), types[ext])
                else:
                    self._send(404, {'error': 'not found'})
            elif u.path == '/api/mods':
                self._send(200, list_mods())
            elif u.path == '/api/portrait.png':
                png = nhl.portrait_png(safe_mod(q['mod']) if q.get('mod') else None, q.get('first', ''), q.get('last', ''))
                if png:
                    self._send(200, png, 'image/png')
                else:
                    self._send(404, {'error': 'no portrait'})
            elif u.path == '/api/head/model':           # the player's own head, for the 3D view (404: he has none)
                m = faces.head_model(safe_mod(q['mod']) if q.get('mod') else None, q.get('first', ''), q.get('last', ''))
                self._send(200 if m else 404, m or {'error': 'no head'})
            elif u.path == '/api/face/info':
                self._send(200, face_info(safe_mod(q['mod']) if q.get('mod') else None))
            elif u.path == '/api/face/job':
                self._send(200, dict(_FACEJOB, log=_FACEJOB['log'][-40:]))
            elif u.path == '/api/face/photo.png':       # the NHL.com headshot the face is made from
                try:
                    own = None
                    if q.get('mod') and q.get('first'):  # his own picture, if the mod has one
                        import facegen
                        own = facegen.photo_path(safe_mod(q['mod']), hitzdata.name_key(q['first'], q.get('last', '')))
                    self._send(200, open(own, 'rb').read() if own and os.path.exists(own) else headshot(q['nhl_id']), 'image/png')
                except (OSError, ValueError, KeyError):
                    self._send(404, {'error': 'no headshot'})
            elif u.path == '/api/head/face.png':
                if q.get('key'):                        # a game player's face by name key (the donors)
                    png = faces.face_png(None, key=int(q['key'], 16))
                else:
                    png = faces.face_png(safe_mod(q['mod']) if q.get('mod') else None, q.get('first', ''), q.get('last', ''))
                if png:
                    self._send(200, png, 'image/png')
                else:
                    self._send(404, {'error': 'no face'})
            elif u.path == '/api/menus':                # the menus' images and screens, and what the mod replaces
                self._send(200, menuart.listing(safe_mod(q['mod']) if q.get('mod') else None))
            elif u.path == '/api/menus/screen':
                self._send(200, menuart.screen(q['id']))
            elif u.path == '/api/menus/fonts':          # the menus' fonts: their glyph tables, the mod's choices
                self._send(200, menufonts.listing(safe_mod(q['mod']) if q.get('mod') else None))
            elif u.path == '/api/menus/font.png':
                b = io.BytesIO()
                menufonts.sheet(safe_mod(q['mod']) if q.get('mod') else None, q['id'], q.get('what', 'now')).save(b, 'PNG')
                self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/menus/img':
                self._send(200, menuart.image(safe_mod(q['mod']) if q.get('mod') else None, q['id'], q.get('what', 'now'),
                                              int(q.get('scale', 1)), int(q.get('thumb', 0))), 'image/png')
            elif u.path == '/api/logos':
                self._send(200, {'teams': logos.listing(safe_mod(q['mod']))})
            elif u.path == '/api/logos/img':
                png = logos.preview(safe_mod(q['mod']), int(q['slot']), q.get('look', 'face'))
                if png:
                    self._send(200, png, 'image/png')
                else:
                    self._send(404, {'error': 'no image'})
            elif u.path == '/api/uniforms':
                self._send(200, jerseys.editor_meta(safe_mod(q['mod'])))
            elif u.path == '/api/uniform/fontfile':     # a number / name font, for the picker's samples
                f = jerseys.ttf_file(q.get('id', ''), safe_mod(q['mod']) if q.get('mod') else None)
                if f:
                    self._send(200, open(f, 'rb').read(), 'font/otf' if f.lower().endswith('.otf') else 'font/ttf')
                else:
                    self._send(404, {'error': 'no font'})
            elif u.path == '/api/uniform':
                mod = safe_mod(q['mod'])
                st = jerseys.team_state(mod, q['abbr'])
                st.update(palette=jerseys.palette(mod, q['abbr']), crest_aspect=jerseys.crest_aspect(mod, q['abbr']),
                          fonts=jerseys.font_list(), ttfs=jerseys.ttf_list(mod), own_font=logos.SLOT_ART[__import__('nhl').SLOT_OF[q['abbr']]][0],
                          art=jerseys.art_list(mod, q['abbr']), nhl=jerseys.nhl_list(q['abbr']),
                          game_alt=jerseys.game_has_alt(logos.SLOT_ART[__import__('nhl').SLOT_OF[q['abbr']]][0]),
                          game_jerseys=jerseys.game_jerseys(logos.SLOT_ART[__import__('nhl').SLOT_OF[q['abbr']]][0]))
                self._send(200, st)
            elif u.path == '/api/uniform/art.png':      # one of the team's own pictures, small
                png = jerseys.art_thumb(safe_mod(q['mod']), q['abbr'], q['name'])
                if png:
                    self._send(200, png, 'image/png')
                else:
                    self._send(404, {'error': 'no picture'})
            elif u.path == '/api/uniform/model':        # the skater model, for the 3D preview
                global _MODEL
                if _MODEL is None:
                    _MODEL = json.dumps(jerseys.figure()).encode()
                self._send(200, _MODEL)
            elif u.path == '/api/uniform/goalie_model':  # the goalie model, for the 3D preview
                global _GMODEL
                if _GMODEL is None:
                    _GMODEL = json.dumps(jerseys.goalie_figure()).encode()
                self._send(200, _GMODEL)
            elif u.path == '/api/uniform/goalie_item.png':   # one piece of a goalie kit (the 3D preview)
                cols = json.loads(q['cols']) if q.get('cols') else None    # the modern kit: {item: {layer: hex}}
                pics = jerseys.goalie_pics(q['kit'], q.get('abbr'), cols, q.get('style', 'baseline'), float(q.get('wear', 1)), _gmask(q, cols))
                from PIL import Image as _Im
                b = io.BytesIO(); _Im.fromarray(pics[q['item']]).save(b, 'PNG')
                self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/uniform/goalie.png':    # a goalie kit's pieces in a row
                cols = json.loads(q['cols']) if q.get('cols') else None    # the modern kit: {item: {layer: hex}}
                b = io.BytesIO(); jerseys.goalie_strip(q['kit'], q.get('abbr'), cols, q.get('style', 'baseline'), float(q.get('wear', 1)), _gmask(q, cols)).save(b, 'PNG')
                self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/uniform/jersey_colours':   # one of the game's jerseys' colours
                self._send(200, jerseys.jersey_colours(logos.SLOT_ART[__import__('nhl').SLOT_OF[q['abbr']]][0], q.get('side', 'h')))
            elif u.path in ('/api/uniform/original.png', '/api/uniform/jersey_thumb.png'):    # one of the game's jerseys; small
                im = jerseys.jersey_thumb(q['abbr'], q.get('side', 'h')) if u.path.endswith('thumb.png') else jerseys.original(q['abbr'], q.get('side', 'h'), q.get('part', ''))
                if im is None:
                    self._send(404, {'error': 'no texture'})
                else:
                    b = io.BytesIO(); im.save(b, 'PNG'); self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/nhl/settings':         # the mod's import settings (the dials), defaults filled in
                import ratings
                self._send(200, ratings.load_settings(safe_mod(q['mod'])))
            elif u.path == '/api/nhl/fetched':          # the league fetched for this mod since the Studio started, if any
                ctx = _IMPORTS.get(safe_mod(q['mod']))
                self._send(200, nhl_page(ctx, None) if ctx else {'fetched': None})
            elif u.path == '/api/nhl/progress':
                self._send(200, _IMPORTING)
            elif u.path == '/api/mod/info':             # mod.ini [mod]: the mod's identity
                self._send(200, modpkg.info(safe_mod(q['mod'])))
            elif u.path == '/api/mod/intro_movie':      # the mod's intro movie and its conversion's progress
                self._send(200, movie.status(safe_mod(q['mod'])))
            elif u.path == '/api/mod/intro_movie.jpg':  # a frame of it
                p = os.path.join(movie._dir(safe_mod(q['mod'])), 'intro.jpg')
                if os.path.exists(p):
                    self._send(200, open(p, 'rb').read(), 'image/jpeg')
                else:
                    self._send(404, {'error': 'no picture'})
            elif u.path == '/api/mod/title_asset':      # the title screen editor's pictures (bg, logo, fire, puck)
                b = modpkg.title_asset(safe_mod(q['mod']), q.get('what', ''), q.get('t', ''))
                if b:
                    self._send(200, b, 'image/png')
                else:
                    self._send(404, {'error': 'no picture'})
            elif u.path == '/api/mod/subtitle.png':
                f = os.path.join(hitzdata.MODS, safe_mod(q['mod']), *modpkg.SUBTITLE_PNG.split('/'))
                if os.path.exists(f):
                    self._send(200, open(f, 'rb').read(), 'image/png')
                else:
                    self._send(404, {'error': 'no picture'})
            elif u.path == '/api/mod/export':           # how the export is getting on (saving.py)
                self._send(200, saving.status())
            elif u.path == '/api/commentator/info':      # the 13 player contexts, who the announcer called, the mod's takes
                mod = q.get('mod')
                self._send(200, commentator.info(safe_mod(mod) if mod else ''))
            elif u.path == '/api/commentator/player':    # one player: spoken name, saved lines, takes
                mod = q.get('mod')
                self._send(200, commentator.player(safe_mod(mod) if mod else '', int(q['id']), q.get('first', ''), q.get('last', '')))
            elif u.path == '/api/commentator/original.wav':   # the announcer's own take, decoded from the bank
                self._send(200, commentator.original_wav(int(q['id']), q['ctx']), 'audio/wav')
            elif u.path == '/api/commentator/take.wav':  # the mod's new take (a player's, or kind=team a team's)
                path = (commentator.team_take_path if q.get('kind') == 'team' else commentator.take_path)(safe_mod(q['mod']), int(q['id']), q['ctx'])
                self._send(200, open(path, 'rb').read(), 'audio/wav')
            elif u.path == '/api/commentator/teams':     # the team contexts and the mod's teams (renamed or new, takes)
                self._send(200, commentator.team_info(safe_mod(q['mod'])))
            elif u.path == '/api/commentator/team':      # one team: spoken city and name, saved lines, takes
                self._send(200, commentator.team(safe_mod(q['mod']), int(q['id'])))
            elif u.path == '/api/commentator/batch':     # the roster job's progress
                self._send(200, commentator.batch_status())
            elif u.path == '/api/commentator/models':    # the user's own Fish Audio voice models
                self._send(200, {'models': commentator.fish_models()})
            elif u.path == '/api/data':
                mod = q.get('mod')
                data = hitzdata.decode(hitzdata.read_files(safe_mod(mod) if mod else None))
                ns = set(nhl.nhl_slots(data['teams']))       # abbreviation -> slot: the NHL teams this mod has
                data['nhl'] = {ab: s for ab, s in nhl.SLOT_OF.items() if s in ns}
                if mod:
                    nhl.attach_notes(safe_mod(mod), data['players'])
                    data['stale_lines'] = hitzdata.fix_lines(data)    # proposed: the page offers them as unsaved
                    warm(safe_mod(mod))
                self._send(200, data)
            else:
                self._send(404, {'error': 'not found'})
        except Exception as e:
            self._send(400, {'error': str(e)})

    def do_POST(self):
        u = urlparse(self.path)
        try:
            if u.path == '/api/mod/import':             # a .hitzmod (the raw file) unpacked into mods/
                q ={k: v[0] for k, v in parse_qs(u.query).items()}
                data = self.rfile.read(int(self.headers.get('Content-Length', 0)))
                try:
                    mid = modpkg.install(data, q.get('name', ''), q.get('replace') == '1')
                except FileExistsError as e:
                    self._send(409, {'error': 'exists', 'id': str(e)})
                    return
                self._send(200, dict(list_mods(), imported=mid))
                return
            if u.path == '/api/mod/intro_movie':        # a video (the raw file, any size): converted in the background
                q = {k: v[0] for k, v in parse_qs(u.query).items()}
                mod = safe_mod(q['mod'])
                n = int(self.headers.get('Content-Length', 0))
                os.makedirs(movie._dir(mod), exist_ok=True)
                tmp = os.path.join(movie._dir(mod), 'upload.tmp')
                with open(tmp, 'wb') as f:
                    while n > 0:
                        b = self.rfile.read(min(n, 1 << 20))
                        if not b:
                            break
                        f.write(b)
                        n -= len(b)
                try:
                    self._send(200, movie.convert(mod, tmp, os.path.basename(q.get('name', 'video')), q.get('size', '720')))
                except ValueError as e:
                    if os.path.exists(tmp):
                        os.remove(tmp)
                    self._send(400, {'error': str(e)})
                return
            if u.path == '/api/commentator/upload':     # a recording of the user's own (raw audio file) as one take
                q = {k: v[0] for k, v in parse_qs(u.query).items()}
                n = int(self.headers.get('Content-Length', 0))
                if n > 64 << 20:
                    self._send(400, {'error': 'that file is too large for a call (64 MB at most)'})
                    return
                data = self.rfile.read(n)
                try:
                    self._send(200, commentator.upload(safe_mod(q['mod']), q.get('kind', ''), int(q['id']), q['ctx'], data,
                                                       q.get('name', ''), q.get('who', '')))
                except (ValueError, KeyError) as e:
                    self._send(400, {'error': str(e)})
                return
            if u.path == '/api/save_file':             # a file the page made (raw), into the Downloads folder
                q = {k: v[0] for k, v in parse_qs(u.query).items()}
                data = self.rfile.read(int(self.headers.get('Content-Length', 0)))
                self._send(200, saving.save(q.get('name', ''), data))
                return
            body = self._body()
            if u.path == '/api/save':
                mod = safe_mod(body['mod'])
                data = body.get('data', {})
                files = hitzdata.encode(hitzdata.read_files(mod), data)
                d = hitzdata.decode(files)
                if hitzdata.fix_lines(d):                   # starters a roster edit took off their team
                    files = hitzdata.encode(files, {'teams': d['teams']})
                files, _ = nhl.franchise_twins(files)       # the tour's stand-ins for the extra NHL teams
                files, dropped = hitzdata.drop_cut(files)   # cut players left out (season mode's free-agent cap)
                hitzdata.save(mod, files)
                nhl.save_notes(mod, data.get('players', []))
                nhl.write_mod_ini(mod, hitzdata.decode(files)['teams'])   # extra NHL slots, team order, arenas, season
                # portraits: headshots of imported players (fetched once, cached), then the mod's bundle
                nhl.fetch_portraits(mod, [p for p in data.get('players', []) if p.get('headshot')])
                commentator.write_map(mod)                  # which game ids use which voice folder (re-imports renumber)
                commentator.write_team_map(mod)             # which team slots have new calls
                added = nhl.build_portrait_bundle(mod)
                self._send(200, {'ok': True, 'portraits': added, 'dropped': dropped})
            elif u.path == '/api/activate':
                set_active(safe_mod(body['mod']) if body.get('mod') else '')
                self._send(200, list_mods())
            elif u.path == '/api/nhl/import':           # fetch the league: every NHL roster, its stats, the ratings
                mod = safe_mod(body['mod'])
                try:
                    ctx = _IMPORTS[mod] = nhl.import_prepare(mod, progress=lambda what, done=0, total=0:      # kept: the dials re-rate it at once
                                                             _IMPORTING.update(what=what, done=done, total=total))
                finally:
                    _IMPORTING.update(what='', done=0, total=0)
                self._send(200, nhl_page(ctx, body.get('settings')))
            elif u.path in ('/api/nhl/preview', '/api/nhl/finish'):    # the fetched league with these rules and picks
                import ratings
                import rosters
                mod = safe_mod(body['mod'])
                ctx = _IMPORTS.get(mod)
                if not ctx:
                    self._send(409, {'error': 'Fetch the NHL rosters first.'})
                    return
                s = ratings.load_settings(mod, body.get('settings') or {})
                if u.path == '/api/nhl/preview':
                    out = rosters.view(ctx, s)
                else:                                   # staged for the mod: every team, or only some
                    out = nhl.import_finish(ctx, s, body.get('teams'))
                with _SETTINGS_LOCK:                    # the mod remembers its rules and picks
                    ratings.save_settings(mod, s)
                self._send(200, out)
            elif u.path == '/api/face/make':           # [{first, last, nhl_id, donor?}] -> a background job
                mod = safe_mod(body['mod'])
                try:
                    face_job(mod, body['players'])
                except ValueError as e:
                    self._send(409, {'error': str(e)})
                    return
                self._send(200, {'ok': True})
            elif u.path == '/api/face/photo':          # {mod, first, last, data}: the face's own reference picture ('': forget it)
                import facegen
                b64 = (body.get('data') or '').partition(',')[2]
                try:
                    if facegen.available():
                        raise ValueError(facegen.available())
                    warn = facegen.set_photo(safe_mod(body['mod']), body['first'], body['last'],
                                             __import__('base64').b64decode(b64) if b64 else None)
                except ValueError as e:
                    self._send(400, {'error': str(e)})
                    return
                self._send(200, {'ok': True, 'warning': warn})
            elif u.path == '/api/portrait/set':        # {mod, first, last, data, nhl_id?}: his portrait ('': NHL.com's)
                import facegen
                if facegen.available():
                    raise ValueError(facegen.available())
                b64 = (body.get('data') or '').partition(',')[2]
                try:
                    url = body.get('headshot') or (HEADSHOT % int(body['nhl_id']) if body.get('nhl_id') else None)
                    facegen.set_portrait(safe_mod(body['mod']), body['first'], body['last'],
                                         __import__('base64').b64decode(b64) if b64 else None, url)
                except ValueError as e:
                    self._send(400, {'error': str(e)})
                    return
                self._send(200, {'ok': True})
            elif u.path == '/api/portrait/own':        # {mod}: the names whose portrait was set by hand
                import facegen
                self._send(200, facegen.portraits_own(safe_mod(body['mod'])))
            elif u.path == '/api/players/hands':       # {mod}: every player with a made face gets its hands (players.db)
                import facegen
                if facegen.available():
                    raise ValueError(facegen.available())
                mod = safe_mod(body['mod'])
                recs, measured, failed = facegen.records(mod), 0, []
                for k, r in recs.items():               # faces made before hands were recorded: measured now
                    if r.get('hands'):
                        continue
                    own = facegen.photo_path(mod, int(k, 16))
                    try:
                        v = facegen.photo_hands(own if os.path.exists(own) else headshot(r['nhl_id']))
                    except (OSError, ValueError, KeyError, TypeError):
                        v = None
                    if v:
                        r['hands'] = v
                        measured += 1
                    else:
                        failed.append(r.get('name', k))
                if measured:
                    facegen.write_records(mod, recs)
                want = {int(k, 16): r['hands'] for k, r in recs.items() if r.get('hands')}
                files = hitzdata.read_files(mod)
                pb, n = files['players.db'], 0
                for i in range(len(pb) // hitzdata.PLAYER_SIZE):
                    o = i * hitzdata.PLAYER_SIZE
                    rec = pb[o:o + hitzdata.PLAYER_SIZE]
                    v = want.get(hitzdata.name_key(hitzdata._text(rec, 21, 16), hitzdata._text(rec, 4, 16)))
                    if v and pb[o + 57] != v:
                        pb[o + 57] = v
                        n += 1
                hitzdata.save(mod, {'players.db': pb})
                self._send(200, {'ok': True, 'faces': len(want), 'measured': measured, 'changed': n, 'failed': failed})
            elif u.path == '/api/players/visor':       # {mod, visor 0-4}: every skater of the mod gets it (players.db)
                mod, v = safe_mod(body['mod']), int(body['visor'])
                if not 0 <= v <= 4:
                    raise ValueError('visor 0..4')
                files = hitzdata.read_files(mod)
                pb, n = files['players.db'], 0
                for i in range(len(pb) // hitzdata.PLAYER_SIZE):
                    o = i * hitzdata.PLAYER_SIZE
                    if pb[o + 4] and pb[o + 45] != 0 and pb[o + 81] != v:       # a named skater (goalies wear a mask)
                        pb[o + 81] = v
                        n += 1
                hitzdata.save(mod, {'players.db': pb})
                self._send(200, {'ok': True, 'changed': n})
            elif u.path == '/api/face/forget':         # back to the shared head
                import facegen
                try:
                    facegen.forget(safe_mod(body['mod']), body['first'], body['last'])
                except PermissionError:
                    self._send(409, {'error': "the mod's head files are in use: close the game first"})
                    return
                self._send(200, {'ok': True})
            elif u.path == '/api/portrait':
                d = nhl.portrait_dir(safe_mod(body['mod']))
                f = os.path.join(d, nhl.portrait_name(body['first'], body['last']))
                self._send(200, {'png': __import__('base64').b64encode(open(f, 'rb').read()).decode() if os.path.exists(f) else ''})
            elif u.path == '/api/logos/build':
                lines = []
                r = logos.build(safe_mod(body['mod']), body.get('slots'), log=lines.append)
                nhl.sync_teams(safe_mod(body['mod']))      # pack/arena lines and twins for the arenas just built
                self._send(200, dict(r, log=lines))
            elif u.path == '/api/logos/custom':          # the user's own logo for one team
                mod, slot = safe_mod(body['mod']), int(body['slot'])
                head, _, b64 = body['data'].partition(',')
                ext = '.svg' if 'svg' in head or body.get('name', '').lower().endswith('.svg') else '.png'
                logos.set_custom(mod, slot, __import__('base64').b64decode(b64), ext)
                lines = []
                self._send(200, dict(logos.build(mod, [slot], log=lines.append), log=lines))
            elif u.path == '/api/logos/reset':           # back to the NHL team's logo
                mod, slot = safe_mod(body['mod']), int(body['slot'])
                logos.clear_custom(mod, slot)
                lines = []
                self._send(200, dict(logos.build(mod, [slot], log=lines.append), log=lines))
            elif u.path == '/api/logos/pennant':         # redraw this team's pennants, or keep the game's
                mod, slot = safe_mod(body['mod']), int(body['slot'])
                logos.set_pennant(mod, slot, bool(body['on']))
                lines = []
                self._send(200, dict(logos.build(mod, [slot], log=lines.append), log=lines))
            elif u.path == '/api/logos/remove':          # the game's own logos again
                logos.remove(safe_mod(body['mod']))
                self._send(200, {'ok': True})
            elif u.path == '/api/uniform/preview':     # a template's sheet and back, side by side
                import io as _io
                import numpy as _np
                from PIL import Image as _Im
                sheet, back = jerseys.render(safe_mod(body['mod']), body['abbr'], body['t'])
                if body.get('names'):                    # the name and number on the back, as in a match
                    import nhl as _nhl
                    back = jerseys.back_with_name(safe_mod(body['mod']), logos.SLOT_ART[_nhl.SLOT_OF[body['abbr']]][0],
                                                  jerseys.side_sd(body.get('side', 'home')), body['t'], back,
                                                  body['names'].get('name', jerseys.SAMPLE_NAME), body['names'].get('number', jerseys.SAMPLE_NUMBER))
                out = _Im.new('RGB', (512 + 8 + 256, 512), (29, 32, 38))
                out.paste(_Im.fromarray((_np.clip(sheet, 0, 1) * 255).astype(_np.uint8)), (0, 0))
                out.paste(_Im.fromarray((_np.clip(back, 0, 1) * 255).astype(_np.uint8)), (520, 0))
                hel = jerseys.paint_helmet(body['t'])     # the helmet below the back (the game's own: empty)
                hel = _Im.fromarray(hel) if hel is not None else jerseys.original(
                    body['abbr'], jerseys.side_sd(body.get('side', 'home')), 'HE')
                if hel is not None:
                    out.paste(hel.convert('RGB'), (520, 264))
                if body.get('names'):                    # the sleeve numbers (RGBA; the viewer keys out the rest)
                    arm = jerseys.arms_with_number(safe_mod(body['mod']), logos.SLOT_ART[_nhl.SLOT_OF[body['abbr']]][0],
                                                   jerseys.side_sd(body.get('side', 'home')), body['t'],
                                                   body['names'].get('number', jerseys.SAMPLE_NUMBER))
                    if arm is not None:
                        out = out.convert('RGBA')
                        out.paste(_Im.new('RGBA', (jerseys.ARM_A, jerseys.ARM_H), (0, 0, 0, 0)), (656, 264))
                        out.paste(_Im.fromarray(arm), (656, 264))
                b = _io.BytesIO(); out.save(b, 'PNG', compress_level=1); self._send(200, b.getvalue(), 'image/png')   # loopback: speed over size
            elif u.path == '/api/uniform/game_preview':     # one of the game's jerseys, its gloves, helmet and numbers the mod's
                import io as _io
                im = jerseys.game_preview(safe_mod(body['mod']), body['abbr'], body['code'], body.get('kit'), body.get('num'), body.get('names'))
                if im is None:
                    self._send(404, {'error': 'no such jersey'})
                else:
                    b = _io.BytesIO(); im.save(b, 'PNG', compress_level=1); self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/uniform/fan':          # the crowd's jersey for a template (t: none = the game's, swapped)
                import io as _io
                from PIL import Image as _Im
                a = jerseys.fan_picture(safe_mod(body['mod']), body['abbr'], body.get('side', 'home'), body.get('t'))
                if a is None:
                    self._send(404, {'error': 'no fan picture'})
                else:
                    b = _io.BytesIO(); _Im.fromarray(a).convert('RGB').save(b, 'PNG'); self._send(200, b.getvalue(), 'image/png')
            elif u.path == '/api/uniform/numbers':      # the digits in the template's number colours
                png = jerseys.numbers_preview(safe_mod(body['mod']), body['abbr'], body.get('side', 'home'), body['t'],
                                              body.get('name', jerseys.SAMPLE_NAME), body.get('number', jerseys.SAMPLE_NUMBER))
                if png:
                    self._send(200, png, 'image/png')
                else:
                    self._send(404, {'error': 'no digits'})
            elif u.path == '/api/uniform/font':        # add a font file to the mod's own (data URL)
                mod = safe_mod(body['mod'])
                try:
                    fid = jerseys.ttf_add(mod, body.get('name', ''), __import__('base64').b64decode(body['data'].partition(',')[2]))
                    self._send(200, dict(id=fid, fonts=jerseys.ttf_list(mod)))
                except Exception as e:      # noqa: BLE001
                    self._send(400, {'error': str(e)})
            elif u.path == '/api/uniform/art':         # add a picture to the team's own (data URL)
                mod = safe_mod(body['mod'])
                b64 = body['data'].partition(',')[2]
                name = jerseys.art_add(mod, body['abbr'], body.get('name', ''), __import__('base64').b64decode(b64))
                self._send(200, dict(name=name, art=jerseys.art_list(mod, body['abbr'])))
            elif u.path == '/api/uniform/art/remove':
                mod = safe_mod(body['mod'])
                jerseys.art_remove(mod, body['abbr'], body['name'])
                self._send(200, dict(art=jerseys.art_list(mod, body['abbr'])))
            elif u.path == '/api/uniform/save':        # a team's uniforms: saved, and built into the mod
                mod = safe_mod(body['mod'])
                if body.get('reset'):
                    st = jerseys.team_state(mod, body['abbr'])
                    import json as _j, os as _o
                    f = jerseys._state_file(mod)
                    if _o.path.exists(f):
                        allst = _j.load(open(f)); allst.pop(body['abbr'], None)
                        _j.dump(allst, open(f, 'w'), indent=1)
                else:
                    jerseys.save_state(mod, body['abbr'], body['state'])
                lines = []
                n = jerseys.build(mod, {body['abbr']}, log=lines.append)
                self._send(200, dict(textures=n, state=jerseys.team_state(mod, body['abbr']), log=lines))
            elif u.path == '/api/uniform/build_all':   # every team's saved uniforms into the mod again
                lines = []
                n = jerseys.build(safe_mod(body['mod']), None, log=lines.append)
                self._send(200, dict(textures=n, log=lines))
            elif u.path == '/api/menus/set':           # pictures for menu images: one by id, or several by file name
                mod = safe_mod(body['mod'])
                if body.get('id'):
                    r = menuart.set_image(mod, body['id'], __import__('base64').b64decode(body['data'].partition(',')[2]))
                    self._send(200, dict(done=[r], failed=[]))
                else:
                    self._send(200, menuart.set_many(mod, body['files']))
            elif u.path == '/api/menus/font':          # redraw menu fonts from a font file, or the game's again
                mod = safe_mod(body['mod'])
                menufonts.save(mod, body['ids'], body.get('set'))
                self._send(200, menufonts.listing(mod))
            elif u.path == '/api/menus/case':          # a font's words' case, or the words kept as written
                mod = safe_mod(body['mod'])
                if 'keep' in body:
                    menufonts.set_keep(mod, body['keep'])
                else:
                    menufonts.set_case(mod, body['id'], body.get('case') or '')
                self._send(200, menufonts.listing(mod))
            elif u.path == '/api/menus/reset':
                self._send(200, menuart.reset(safe_mod(body['mod']), body['ids']))
            elif u.path == '/api/menus/zip':           # the pictures to work from, as a .zip
                self._send(200, menuart.archive(safe_mod(body['mod']) if body.get('mod') else None, body['ids'],
                                                body.get('scale', 1), body.get('what', 'game')), 'application/zip')
            elif u.path == '/api/mod/export':           # the mod as a drop-in package, into the Downloads folder
                self._send(200, saving.start(safe_mod(body['mod'])))
            elif u.path == '/api/mod/export_cancel':
                self._send(200, saving.cancel())
            elif u.path == '/api/mod/export_show':
                self._send(200, saving.show())
            elif u.path == '/api/mod/info':
                modpkg.refresh_teams(safe_mod(body['mod']))
                self._send(200, modpkg.set_info(safe_mod(body['mod']), body.get('fields', {})))
            elif u.path in ('/api/mod/title_image', '/api/mod/title_logo'):   # the screen's picture / the logo (data URL), or none
                b64 = (body.get('data') or '').partition(',')[2]
                fn = modpkg.set_title_image if u.path.endswith('image') else modpkg.set_title_logo
                self._send(200, fn(safe_mod(body['mod']), __import__('base64').b64decode(b64) if b64 else None))
            elif u.path == '/api/mod/intro_movie_volume':   # its sound louder or quieter
                self._send(200, movie.set_volume(safe_mod(body['mod']), body['volume']))
            elif u.path == '/api/mod/intro_movie_remove':   # back to the game's own intro movie
                self._send(200, movie.remove(safe_mod(body['mod'])))
            elif u.path == '/api/mod/title_crop':      # the picture's pan and zoom
                self._send(200, modpkg.set_title_crop(safe_mod(body['mod']), body.get('x', 0), body.get('y', 0), body.get('z', 1)))
            elif u.path == '/api/mod/subtitle_image':   # a picture for the title screen (data URL), or none
                b64 = (body.get('data') or '').partition(',')[2]
                self._send(200, modpkg.set_subtitle_image(safe_mod(body['mod']),
                                                          __import__('base64').b64decode(b64) if b64 else None))
            elif u.path == '/api/commentator/fish':     # the Studio's Fish key / chosen model (never in a mod)
                self._send(200, commentator.set_fish(body.get('key'), body.get('model_id'), body.get('model_title'),
                                                     body.get('pace'), body.get('match')))
            elif u.path == '/api/commentator/generate' and body.get('kind') == 'team':
                self._send(200, commentator.team_generate(safe_mod(body['mod']), int(body['id']), body['ctx'], body['text'],
                                                          body.get('city'), body.get('name')))
            elif u.path == '/api/commentator/spoken' and body.get('kind') == 'team':
                commentator.team_set_spoken(safe_mod(body['mod']), int(body['id']), body['city'], body['name'], body.get('lines'))
                self._send(200, {'ok': True})
            elif u.path == '/api/commentator/delete' and body.get('kind') == 'team':
                commentator.team_delete(safe_mod(body['mod']), int(body['id']), body['ctx'])
                self._send(200, {'ok': True})
            elif u.path == '/api/commentator/context':   # one call across players: lines, takes, lengths
                self._send(200, commentator.context(safe_mod(body['mod']) if body.get('mod') else '', body['ctx'], body.get('players', [])))
            elif u.path == '/api/commentator/generate':  # one take from the user's Fish model, into the mod
                self._send(200, commentator.generate(safe_mod(body['mod']), int(body['id']), body['ctx'], body['text'],
                                                     body.get('spoken'), body.get('ref'), body.get('name')))
            elif u.path == '/api/commentator/batch':     # make every missing take for a list of players
                if body.get('stop'):
                    self._send(200, commentator.batch_stop())
                else:
                    self._send(200, commentator.batch_start(safe_mod(body['mod']), body['players'], body.get('contexts')))
            elif u.path == '/api/commentator/spoken':
                commentator.set_spoken(safe_mod(body['mod']), int(body['id']), body['spoken'], body.get('lines'))
                self._send(200, {'ok': True})
            elif u.path == '/api/commentator/delete':
                commentator.delete(safe_mod(body['mod']), int(body['id']), body['ctx'])
                self._send(200, {'ok': True})
            elif u.path == '/api/lineups/import':      # players and lineups from another roster mod
                mod = safe_mod(body['mod'])
                res = lineups.prepare(mod, body['source'])
                new = [p for p in res['staged']['players'] if p.get('headshot')]
                res['notes'].append('%d portrait(s) downloaded.' % nhl.fetch_portraits(mod, new))
                self._send(200, res)
            else:
                self._send(404, {'error': 'not found'})
        except Exception as e:
            self._send(400, {'error': str(e)})


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--port', type=int, default=8023)
    ap.add_argument('--no-browser', action='store_true')
    a = ap.parse_args()
    # no address reuse: on Windows it lets a second server bind a port another one still answers on
    ThreadingHTTPServer.allow_reuse_address = False
    # a page asks for a dozen files at once: past the default 5 waiting, Windows refuses some and the page stays blank
    ThreadingHTTPServer.request_queue_size = 128
    try:
        srv = ThreadingHTTPServer(('127.0.0.1', a.port), Handler)
    except OSError:
        print('Port %d is taken: another Hitz Mod Studio is already running. Close it (its window, or end its '
              'python.exe) and start this again, or use --port.' % a.port)
        sys.exit(1)
    url = 'http://127.0.0.1:%d/' % a.port
    print('Hitz Mod Studio on', url)
    if not a.no_browser:
        webbrowser.open(url)
    if os.environ.get('HITZ_STUDIO_HOSTED'):          # started by the Rinkmastered app: end when it does
        import threading

        def gone():
            while os.read(0, 1024):
                pass
            os._exit(0)
        threading.Thread(target=gone, daemon=True, name='host').start()
    srv.serve_forever()


if __name__ == '__main__':
    main()
