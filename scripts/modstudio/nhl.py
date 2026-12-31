"""Hitz Mod Studio: current NHL rosters and portraits from the NHL's public web API (api-web.nhle.com).

What an import does (nothing is written until the Studio saves):
  * the 30 NHL team slots get today's teams: Atlanta's slot is Winnipeg, Phoenix's is Utah (their art
    is still the old team's until the logo / jersey tools replace it); names, abbreviations, arenas and
    locations are brought up to date. Vegas and Seattle take slots 50 and 54 (docs/MOD_FORMATS.md).
  * every current player becomes a NEW player record, appended after the game's own (the game sizes
    its player table from the file), so the originals stay as they are for the legends, international
    and all-star teams that use them; the NHL rosters then list the new players.
  * height, weight, number, position and handedness come from the NHL; ratings come from the rating
    model (ratings.py, docs/NHL_IMPORT.md): EA SPORTS NHL-style attributes estimated from NHL stats and
    NHL EDGE, placed on the game's own rating spread per position.
  * portraits: the NHL's headshot of each player, cropped and scaled to the game's 64x128 portrait.

Art lookups (logos, jerseys, centre ice) come from tables in the game's code indexed by team slot,
so renaming a team in teams.db does not disturb them.
"""
import concurrent.futures
import io
import json
import os
import re
import struct
import time
import unicodedata
import urllib.request

import numpy as np
from PIL import Image

import hitzdata

API = 'https://api-web.nhle.com/v1'
CACHE = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ.get('LOCALAPPDATA', '.')), 'NHLHitz2003', 'modstudio', 'cache')
UA = 'HitzModStudio/1.0'

# the game's 30 NHL slots, in teams.db order, and the NHL team that takes each one today
SLOTS = ['ANA', 'WPG', 'BOS', 'BUF', 'CGY', 'CAR', 'CHI', 'COL', 'CBJ', 'DAL', 'DET', 'EDM', 'FLA', 'LAK', 'MIN',
         'MTL', 'NSH', 'NJD', 'NYI', 'NYR', 'OTT', 'PHI', 'UTA', 'PIT', 'SJS', 'STL', 'TBL', 'TOR', 'VAN', 'WSH']
# the teams beyond the game's 30 NHL slots, in slots the developers first built as Las Vegas and Seattle
# (the fictional Monte Carlo High Rollers and Hong Kong Silicon: arenas Stadium/j_lv.xtp, j_seat.xtp, 3D logos
# JLV, JSEA); the mod's mod.ini lists them so Choose Teams shows them with the league (hitz_teams.c)
EXTRA_SLOTS = {'VGK': 50, 'SEA': 54}
TEAMS = SLOTS + list(EXTRA_SLOTS)      # every NHL team
SLOT_OF = dict({ab: i for i, ab in enumerate(SLOTS)}, **EXTRA_SLOTS)
# arena and location (the API has neither); as of the 2025-26 season
VENUES = {
    'ANA': ('Honda Center', 'Anaheim, California'), 'WPG': ('Canada Life Centre', 'Winnipeg, Manitoba'),
    'BOS': ('TD Garden', 'Boston, Massachusetts'), 'BUF': ('KeyBank Center', 'Buffalo, New York'),
    'CGY': ('Scotiabank Saddledome', 'Calgary, Alberta'), 'CAR': ('Lenovo Center', 'Raleigh, North Carolina'),
    'CHI': ('United Center', 'Chicago, Illinois'), 'COL': ('Ball Arena', 'Denver, Colorado'),
    'CBJ': ('Nationwide Arena', 'Columbus, Ohio'), 'DAL': ('American Airlines Center', 'Dallas, Texas'),
    'DET': ('Little Caesars Arena', 'Detroit, Michigan'), 'EDM': ('Rogers Place', 'Edmonton, Alberta'),
    'FLA': ('Amerant Bank Arena', 'Sunrise, Florida'), 'LAK': ('Crypto.com Arena', 'Los Angeles, California'),
    'MIN': ('Xcel Energy Center', 'St. Paul, Minnesota'), 'MTL': ('Bell Centre', 'Montreal, Quebec'),
    'NSH': ('Bridgestone Arena', 'Nashville, Tennessee'), 'NJD': ('Prudential Center', 'Newark, New Jersey'),
    'NYI': ('UBS Arena', 'Elmont, New York'), 'NYR': ('Madison Square Garden', 'New York, New York'),
    'OTT': ('Canadian Tire Centre', 'Ottawa, Ontario'), 'PHI': ('Xfinity Mobile Arena', 'Philadelphia, Pennsylvania'),
    'UTA': ('Delta Center', 'Salt Lake City, Utah'), 'PIT': ('PPG Paints Arena', 'Pittsburgh, Pennsylvania'),
    'SJS': ('SAP Center', 'San Jose, California'), 'STL': ('Enterprise Center', 'St. Louis, Missouri'),
    'TBL': ('Benchmark International Arena', 'Tampa, Florida'), 'TOR': ('Scotiabank Arena', 'Toronto, Ontario'),
    'VAN': ('Rogers Arena', 'Vancouver, British Columbia'), 'WSH': ('Capital One Arena', 'Washington, D.C.'),
    'VGK': ('T-Mobile Arena', 'Paradise, Nevada'), 'SEA': ('Climate Pledge Arena', 'Seattle, Washington'),
}
POS = {'G': 0, 'C': 1, 'L': 2, 'R': 2, 'D': 3}
RATING_KEYS = [k for k, _ in hitzdata.RATINGS]
FIRST_NEW_ID = 4000                    # the game's own ids stop at 3876


def ascii_text(s, n=15):
    """the game's fonts are plain ASCII: accents dropped (Lafrenière -> Lafreniere)"""
    s = unicodedata.normalize('NFKD', s or '').encode('ascii', 'ignore').decode()
    return s[:n]


def _get(url, binary=False, max_age=6 * 3600):
    """GET with a disk cache (rosters change rarely; headshots almost never)"""
    os.makedirs(CACHE, exist_ok=True)
    import hashlib
    path = os.path.join(CACHE, hashlib.sha1(url.encode()).hexdigest()[:24] + ('.bin' if binary else '.json'))
    if os.path.exists(path) and time.time() - os.path.getmtime(path) < max_age:
        data = open(path, 'rb').read()
    else:
        try:
            req = urllib.request.Request(url, headers={'User-Agent': UA})
            with urllib.request.urlopen(req, timeout=30) as r:
                data = r.read()
        except OSError:
            if not os.path.exists(path):
                raise
            data = open(path, 'rb').read()      # offline: the copy we have, however old
        else:                                   # written whole, then put in place (the Studio reads from threads)
            import threading
            tmp = '%s.%d.%d.tmp' % (path, os.getpid(), threading.get_ident())
            with open(tmp, 'wb') as fh:
                fh.write(data)
            os.replace(tmp, path)
    return data if binary else json.loads(data)


def _season_ids():
    """this season and the one before, as the API names them ("20262027", "20252026")"""
    s = _get(API + '/standings/now')
    cur = None
    for t in s.get('standings', []):
        cur = cur or t.get('seasonId')
    if not cur:
        y = time.gmtime().tm_year - (1 if time.gmtime().tm_mon < 9 else 0)
        cur = int('%d%d' % (y, y + 1))
    cur = str(cur)
    prev = '%d%d' % (int(cur[:4]) - 1, int(cur[:4]))
    return cur, prev, s


def _team_names(standings):
    out = {}
    for t in standings.get('standings', []):
        ab = t['teamAbbrev']['default']
        out[ab] = (t.get('placeName', {}).get('default', ''), t.get('teamCommonName', {}).get('default', ''))
    return out


STATS = 'https://api.nhle.com/stats/rest/en'
LINEUP = {'G': 2, 'skaters': 9, 'min_D': 2, 'min_C': 1}   # the game's NHL lineups: 11 (2-4 D, 2.5 on average); rosters.py picks them


def _bulk(report, season):
    """one league-wide stats report for a regular season: {playerId: row}"""
    out, start = {}, 0
    sort = '%5B%7B%22property%22:%22playerId%22,%22direction%22:%22ASC%22%7D%5D'   # stable pages
    while True:                                    # the service answers 100 rows at a time
        try:
            d = _get('%s/%s?start=%d&limit=100&sort=%s&cayenneExp=seasonId=%s%%20and%%20gameTypeId=2'
                     % (STATS, report, start, sort, season))
        except Exception:
            break
        rows = d.get('data', [])
        out.update((r['playerId'], r) for r in rows)
        start += len(rows)
        if not rows or start >= d.get('total', 0):
            break
    return out


def _blend(pid, seasons):
    """this season and last, as one set of per-game rates weighted by games played (a player traded
    in the summer keeps last season's numbers from his old team)"""
    st = {'gp': 0, 'g': 0, 'a': 0, 'pts': 0, 'pim': 0, 'shots': 0, 'pm': 0, 'hits': 0, 'blk': 0, 'tk': 0,
          'toi': 0.0, 'fo_n': 0.0, 'fo': 0.0, 'sv_n': 0, 'sv': 0.0, 'gs': 0, 'gaa': 0.0}
    for summary, realtime, goalie in seasons:
        s, r, g = summary.get(pid), realtime.get(pid), goalie.get(pid)
        if s:
            gp = s.get('gamesPlayed') or 0
            st['gp'] += gp
            for k, src in (('g', 'goals'), ('a', 'assists'), ('pts', 'points'), ('pim', 'penaltyMinutes'),
                           ('shots', 'shots'), ('pm', 'plusMinus')):
                st[k] += s.get(src) or 0
            st['toi'] += gp * (s.get('timeOnIcePerGame') or 0)
            if s.get('faceoffWinPct') is not None:
                st['fo_n'] += gp
                st['fo'] += gp * s['faceoffWinPct']
        if r:
            st['hits'] += r.get('hits') or 0
            st['blk'] += r.get('blockedShots') or 0
            st['tk'] += r.get('takeaways') or 0
        if g:
            gp = g.get('gamesPlayed') or 0
            st['gp'] += gp
            st['gs'] += g.get('gamesStarted') or 0
            if g.get('savePct') is not None:
                st['sv_n'] += gp
                st['sv'] += gp * g['savePct']
                st['gaa'] += gp * (g.get('goalsAgainstAverage') or 3.0)
    gp = max(1, st['gp'])
    per = {k: st[k] / gp for k in ('g', 'a', 'pts', 'pim', 'shots', 'pm', 'hits', 'blk', 'tk', 'toi')}
    per['fo'] = st['fo'] / st['fo_n'] if st['fo_n'] else None
    per['sv'] = st['sv'] / st['sv_n'] if st['sv_n'] else None
    per['gaa'] = st['gaa'] / st['sv_n'] if st['sv_n'] else None
    per['gp'], per['gs'] = st['gp'], st['gs']
    return per


def _season_line(pid, season):
    """one season's NHL line for the Studio's review (what the ratings are computed from)"""
    summary, realtime, goalie = season
    g = goalie.get(pid)
    if g:
        return {'gp': g.get('gamesPlayed') or 0, 'gs': g.get('gamesStarted') or 0, 'w': g.get('wins') or 0,
                'sv': round(g['savePct'], 3) if g.get('savePct') is not None else None,
                'gaa': round(g['goalsAgainstAverage'], 2) if g.get('goalsAgainstAverage') is not None else None}
    a, r = summary.get(pid), realtime.get(pid) or {}
    if not a:
        return None
    toi = int(a.get('timeOnIcePerGame') or 0)
    return {'gp': a.get('gamesPlayed') or 0, 'g': a.get('goals') or 0, 'a': a.get('assists') or 0,
            'p': a.get('points') or 0, 'pm': a.get('plusMinus') or 0, 'pim': a.get('penaltyMinutes') or 0,
            'sog': a.get('shots') or 0, 'hits': r.get('hits') or 0, 'blk': r.get('blockedShots') or 0,
            'tk': r.get('takeaways') or 0, 'toi': '%d:%02d' % (toi // 60, toi % 60)}


def _quantiles(players, teams):
    """per position, the sorted raw values of each rating in the game's own NHL lineups"""
    nhl = {pid for t in teams[:30] for pid in t['roster']}
    q = {}
    for p in players:
        if p['id'] in nhl:
            for k in RATING_KEYS:
                if k == 'r63' and p[k] == 0:
                    continue                                    # unset in the game's data
                q.setdefault((p['position'], k), []).append(p[k])
    return {key: sorted(v) for key, v in q.items()}


def _at(sorted_vals, r):
    if not sorted_vals:
        return 50
    i = min(len(sorted_vals) - 1, max(0, int(round(r * (len(sorted_vals) - 1)))))
    return sorted_vals[i]


def lineup_value(e, full=40.0):
    """how good a player is, for picking the lineup (rosters.py): points and ice time, defencemen's blocks,
    goalies' saves; numbers from fewer than `full` games count for less"""
    s = e['st']
    trust = min(1.0, s['gp'] / float(full))
    if e['position'] == 0:
        if s['sv'] is None:
            return 0.0
        return trust * (s['gs'] / max(1, s['gp'])) * 0.3 + trust * (s['sv'] - 0.85) * 10
    toi = s['toi'] / 60.0
    if e['position'] == 3:
        return trust * (0.5 * s['pts'] + 0.06 * toi + 0.02 * s['blk'])
    return trust * (s['pts'] + 0.02 * toi)


# The game's own overall (0x1958E0, computed at load into byte 59): a weighted mean of five ratings.
# Skaters: speed 4, passing 2, shooting 2, checking 2, toughness 1; goalies 3, 3, 3, 3, 1.
OVR_W = {False: {'speed': 4, 'passing': 2, 'shooting': 2, 'checking': 2, 'toughness': 1},
         True: {'speed': 3, 'passing': 3, 'shooting': 3, 'checking': 3, 'toughness': 1}}
FLOOR, CEIL = 30, 97                    # where shifted ratings stop (the game's own sit within ~30..99)


def game_ovr(p):
    w = OVR_W[p['position'] == 0]
    return sum(p[k] * c for k, c in w.items()) / float(sum(w.values()))


def shown(v):
    return int(30 + 0.7 * v + 0.5)


def _game_team_stats(base):
    """the original game's NHL lineups: per position the sorted overalls; the teams' mean and spread"""
    P = {p['id']: p for p in base['players']}
    pos, means = {}, []
    for t in base['teams'][:30]:
        ps = [P[i] for i in t['roster'] if i in P]
        for p in ps:
            pos.setdefault(p['position'], []).append(game_ovr(p))
        means.append(sum(game_ovr(p) for p in ps) / len(ps))
    m = sum(means) / len(means)
    sd = (sum((x - m) ** 2 for x in means) / len(means)) ** 0.5
    return {k: sorted(v) for k, v in pos.items()}, m, sd


def _shift_to(p, target, keep_speed=True):
    """move a player's overall to `target` keeping his profile: going up, his strengths take most of it
    (as far as their room allows: a sniper gets more shooting before he gets checking); going down, his
    weaknesses do. A skater's measured skating speed takes only a small share."""
    w = OVR_W[p['position'] == 0]
    keys = list(w)
    for _ in range(6):
        need = (target - game_ovr(p)) * sum(w.values())        # weighted rating points to add (or remove)
        if abs(need) < 0.5:
            break
        up = need > 0

        def share(k):
            v = p[k] / 100.0
            s = max(0, (CEIL - p[k]) if up else (p[k] - FLOOR)) * ((v * v) if up else (1 - v) ** 2 + 0.05)
            return s * (0.3 if keep_speed and p['position'] != 0 and k == 'speed' else 1.0)
        room = {k: share(k) for k in keys}
        total = sum(w[k] * room[k] for k in keys)
        if total <= 0:
            break
        c = min(1.0, abs(need) / total)
        for k in keys:
            step = c * max(0, room[k])
            p[k] = max(min(p[k], FLOOR), min(max(p[k], CEIL), int(round(p[k] + (step if up else -step)))))


def _game_lineups(base):
    P = {p['id']: p for p in base['players']}
    return [[P[i] for i in t['roster'] if i in P] for t in base['teams'][:30]]


def import_current(mod, log=print, settings=None):
    """today's league, staged on top of the mod's (or the game's) data: {'staged', 'diff', 'notes', 'settings'}.
    Each NHL team gets the game's lineup (2 goalies, 9 skaters) by the lineup rules (rosters.py); ratings
    from the rating model (ratings.py, docs/NHL_IMPORT.md) with the mod's import settings (+ `settings`)."""
    return import_finish(import_prepare(mod, log), settings)


def import_prepare(mod, log=print, progress=lambda what, done=0, total=0: None):
    """the slow half of an import: every NHL team's whole roster, NHL stats and EDGE, the model's EA estimates.
    rosters.resolve (fast) picks the lineups and rates everyone with the dials of the moment; import_finish
    makes the staged league of it."""
    import ratings
    model = ratings.load_model()
    progress('Reading the rosters')
    cur, prev, prev2 = ratings.seasons()
    standings = _get(API + '/standings/now')
    names = _team_names(standings)
    log('NHL seasons %s / %s' % (cur, prev))

    def roster(ab):
        return ab, _get('%s/roster/%s/current' % (API, ab))
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        rosters = dict(ex.map(roster, TEAMS))
    progress('Reading the league\'s stats')
    data = ratings.league(cur, prev, prev2)
    got = {('roster', ab): r for ab, r in rosters.items()}
    for (rep, sn), rows in data.items():
        got[(rep, sn)] = rows
    seasons = [(got[('skater/summary', x)], got[('skater/realtime', x)], got[('goalie/summary', x)]) for x in (cur, prev)]
    year = int(cur[:4])
    labels = ['%s-%s' % (x[2:4], x[6:]) for x in (cur, prev)]
    by_team = {}
    for ab in TEAMS:
        ro = got[('roster', ab)]
        for group in ('forwards', 'defensemen', 'goalies'):
            for p in ro.get(group, []):
                birth = int((p.get('birthDate') or '%d' % (year - 27))[:4])
                by_team.setdefault(ab, []).append({
                    'team': ab, 'nhl_id': p['id'], 'headshot': p.get('headshot', ''),
                    'first': ascii_text(p['firstName']['default']), 'last': ascii_text(p['lastName']['default']),
                    'number': p.get('sweaterNumber') or 0, 'position': POS.get(p.get('positionCode'), 2),
                    'shoots': 1 if p.get('shootsCatches') == 'R' else 0,
                    'height': p.get('heightInInches') or 72, 'height_cm': p.get('heightInCentimeters') or 183,
                    'weight': min(255, p.get('weightInPounds') or 200),
                    'weight_kg': min(255, p.get('weightInKilograms') or 91), 'age': year - birth,
                    'st': _blend(p['id'], seasons), 'st1': _blend(p['id'], seasons[:1]), 'ratings': {},
                    'lines': {label: _season_line(p['id'], sn) for label, sn in zip(labels, seasons)}})
                for label, x in zip(labels, (cur, prev)):              # majors: fights, nearly always
                    line = by_team[ab][-1]['lines'][label]
                    if line and 'pim' in line:
                        line['maj'] = (got[('skater/penalties', x)].get(p['id']) or {}).get('majorPenalties') or 0
    entries = [e for ab in TEAMS for e in by_team.get(ab, [])]
    done = []

    def features(e):                                   # NHL EDGE tracking + the league reports -> the model's inputs
        if e['position'] == 0:
            e['edge'] = ratings.goalie_edge(e['nhl_id'], (prev2, prev, cur))
            e['f'] = ratings.goalie_features(data, e['nhl_id'], (prev2, prev, cur), e['edge'])
        else:
            e['edge'] = ratings.skater_edge(e['nhl_id'], (prev, cur))
            e['f'] = ratings.skater_features(data, e['nhl_id'], cur, prev, e['edge'])
        done.append(1)
        progress('Reading NHL EDGE tracking', len(done), len(entries))
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        list(ex.map(features, entries))
    for e in entries:
        grp = ratings.group_of(e['position'])
        e['est'] = ratings.predict(model, grp, ratings.vector(e['f'], grp, e['position'] == 1))
        if e['f'] and e['st1']['gp']:                  # the same from this season alone, for the form dial
            f1 = (ratings.goalie_features(data, e['nhl_id'], (cur,), e['edge']) if grp == 'G' else
                  ratings.skater_features(data, e['nhl_id'], cur, prev, e['edge'], (cur,)))
            if f1:                                     # (how much he plays over the years is not form)
                f1.update({k: e['f'][k] for k in ('gp', 'gs') if k in e['f']})
                e['est1'] = ratings.predict(model, grp, ratings.vector(f1, grp, e['position'] == 1))
    progress('Reading EA SPORTS NHL\'s ratings')
    try:
        ea = ratings.ea_by_nhl_id(data, ratings.ea_ratings())
    except Exception:
        ea = {}
    # ratings land on the ORIGINAL game's spread, never the mod's own (a re-import would otherwise
    # measure itself against its last import and flatten a little more each time)
    game = hitzdata.decode(hitzdata.read_files(None))
    return {'mod': mod, 'quant': _quantiles(game['players'], game['teams']), 'game': game, 'rosters': by_team,
            'fetched': time.strftime('%Y-%m-%d %H:%M'), 'ea': {pid: e['ovr'] for pid, e in ea.items()}, 'names': names, 'cur': cur, 'prev': prev, 'model': model}


def import_finish(ctx, settings=None, only=None):
    """lineups and ratings with the given dials, and the staged league (fast: no fetching). `only`: the teams
    (NHL abbreviations) to bring up to date, the others staying as the mod has them; none: all"""
    import ratings
    import rosters
    st_ = ratings.load_settings(ctx['mod'], settings)
    res = rosters.resolve(ctx, st_)
    want = [ab for ab in TEAMS if not only or ab in only]
    lineups, ea, names = res['lineups'], ctx['ea'], ctx['names']
    entries = [e for ab in want for e in lineups.get(ab, [])]
    cur, prev, model = ctx['cur'], ctx['prev'], ctx['model']
    base = hitzdata.decode(hitzdata.read_files(ctx['mod']))         # as saved now: teams may have been edited since the fetch
    staged = json.loads(json.dumps(base))
    players, teams = staged['players'], staged['teams']
    sd_before, sd_after = res['sd']
    tmpl = {}                                          # bytes the NHL cannot give (appearance / style)
    for p in base['players']:
        tmpl.setdefault(p['position'], []).append(p['index'])
    next_index, next_id = len(players), max(FIRST_NEW_ID, max(p['id'] for p in players) + 1)
    added_before = {}                                  # a re-import updates these (same names: in order)
    try:                                               # hands from the faces made in the Studio (facegen)
        made_hands = {int(k, 16): r['hands'] for k, r in json.load(open(os.path.join(hitzdata.MODS, ctx['mod'] or '', 'studio', 'faces.json'))).items() if r.get('hands')}
    except (OSError, ValueError):
        made_hands = {}
    for p in players:
        if p['id'] < FIRST_NEW_ID:                     # the game's own (the mod may have left cut ones out)
            continue
        added_before.setdefault((p['first'], p['last']), []).append(p)
    for e in entries:
        pool = tmpl.get(e['position']) or [0]
        same = added_before.get((e['first'], e['last']))
        old = same.pop(0) if same else None
        s = e['st']
        p = {'index': old['index'] if old else next_index, 'id': old['id'] if old else next_id,
             'template': pool[e['nhl_id'] % len(pool)],
             # the template's hands and visor are not his: the hands of the face made for him (the usual ones
             # without), and for a skater the plain visor (goalies wear a mask; the game's 4 shows none)
             'hands': made_hands.get(hitzdata.name_key(e['first'], e['last']), 1),
             'visor': 0 if e['position'] == 0 else 3,
             'first': e['first'], 'last': e['last'], 'initial': (e['first'][:1] + '.') if e['first'] else '',
             'number': e['number'], 'position': e['position'], 'shoots': e['shoots'], 'height': e['height'],
             'height_cm': e['height_cm'], 'weight': e['weight'], 'weight_kg': e['weight_kg'],
             'nhl_id': e['nhl_id'], 'headshot': e['headshot'], 'nhl_team': e['team'],
             'ref_ovr': ea.get(e['nhl_id']),
             'nhl': {'seasons': e['lines'], 'edge': e.get('edge'), 'rank': e.get('rank'),
                     'age': e['age'], 'ea_est': round(e['est'].get('ovr', 0)),
                     'scores': {k: round(v, 1) for k, v in e['score'].items()},
                     'no_games': not e.get('f')},
             'basis': ('%d GP, sv %.3f, GAA %.2f' % (s['gp'], s['sv'] or 0, s['gaa'] or 0)) if e['position'] == 0 else
                      ('%d GP, %.2f G/GP, %.2f A/GP, %.1f hits/GP, %.1f PIM/GP%s' % (
                          s['gp'], s['g'], s['a'], s['hits'], s['pim'],
                          ', top speed %.1f mph' % e['edge']['mph'] if e.get('edge') and e['edge'].get('mph') else ''))}
        p.update(e['ratings'])
        e['index'], e['id'] = p['index'], p['id']
        if old:
            players[p['index']] = p
        else:
            players.append(p)
            next_index += 1
            next_id += 1
    by_id = {p['id']: p for p in players}
    for ab in want:
        apply_team(teams[SLOT_OF[ab]], ab, [e['id'] for e in lineups.get(ab, [])], names, by_id)
    edged = sum(1 for e in entries if e['position'] and e.get('edge'))
    eff, why = res['s'], [w for ab in want for w in res['why'].get(ab, {}).values()]
    notes = ['%d players: each team\'s 2 goalies and 9 skaters by the lineup rules, over seasons %s and %s '
             '(physical play %d%%, at least %d hitter(s) or fighter(s) a team: %d dressed for it; %d in lineups set by hand).'
             % (len(entries), cur, prev, round(100 * eff['grit']), eff['heavy_spots'], why.count('heavy'), why.count('pick')),
             'Ratings: the rating model (learned %s from %s) estimates each player\'s EA SPORTS NHL attributes from his '
             'NHL stats and NHL EDGE tracking (%d of the skaters have it); each Hitz rating is a mix of them, ranked at '
             'its position and placed on the original game\'s own spread, keeping its trade-offs (fast players less '
             'physical). Speed: skating%s. Character: %s.'
             % (model.get('learned', '?'), model.get('source', 'EA'), edged,
                '' if not eff['speed_skill'] else ' plus %d%% offensive skill' % round(50 * eff['speed_skill']),
                'the original game\'s range' if st_.get('character', 1) == 1 else
                ('tamer (%.2f)' if st_['character'] < 1 else 'beyond the original (%.2f)') % st_['character']),
             'Team overalls as their players make them.' if eff['team_spread'] is None else
             'Teams spread like the original game\'s%s: the spread of team overalls (as the game shows them) %.1f -> %.1f.'
             % ('' if eff['team_spread'] == 1 else ' x %.2f' % eff['team_spread'], 0.7 * sd_before, 0.7 * sd_after),
             'EA SPORTS NHL overalls (for comparison) found for %d players.' % sum(1 for e in entries if e['nhl_id'] in ea),
             'Vegas and Seattle take slots %d and %d (the game\'s fictional Monte Carlo High Rollers and Hong Kong '
             'Silicon, first built as Las Vegas and Seattle); Choose Teams lists all %d teams by city.'
             % (EXTRA_SLOTS['VGK'], EXTRA_SLOTS['SEA'], len(TEAMS))]
    return {'staged': staged, 'diff': hitzdata.diff(base, staged), 'notes': notes, 'settings': st_}



def apply_team(t, ab, roster, names, by_id, line=None):
    """an NHL team in its slot: the roster (player ids), its starters (best C, W, D, G) first, today's
    name where the slot holds another team now or the team was renamed, its abbreviation and arena"""
    moved = ab in ('WPG', 'UTA') or ab in EXTRA_SLOTS        # a different team in this slot now
    t['roster'] = list(roster)
    t['line'] = hitzdata.line_fill(t, by_id, line)           # starters: `line`'s, the rest best C, W, D, G
    t['roster'] = hitzdata.roster_led(t)
    tm = t['name'][-1] if t['name'][-1:] in ('\xae', '\x99') else '\xae'   # the slot's (R) / TM mark
    place, common = names.get(ab, ('', ''))
    if ab in EXTRA_SLOTS:
        tm = '\xae'
    if place and common and (moved or t['name'].rstrip('\xae\x99') != ascii_text(common, 30)):
        # a different team in this slot now (WPG, UTA, VGK, SEA), or a renamed one (Mighty Ducks ->
        # Ducks); the city stays the game's otherwise (its "N.Y." style)
        if not moved:
            place = t['city']
        t['city'], t['name'] = ascii_text(place, 31), ascii_text(common, 30) + tm
        t['full'] = ascii_text('%s %s' % (place, common), 38) + tm
    t['abbr'] = ab
    t['arena'], t['location'] = VENUES[ab]

# ---------------------------------------------------------------------------------------- portraits
PW, PH = 64, 128
# the true shape (width for the height) of the picture a 64 x 128 portrait holds: the game's own portraits measure
# 0.77 on their faces, so the Studio cuts its pictures to it, and the exe draws every portrait box at that shape
# (hitz_fe_patch.c HITZ_PORTRAIT_SHAPE). Until 2026-12-20 the Studio cut 0.707 (133 x 188 of a headshot).
PORTRAIT_SHAPE = 0.77


def headshot_to_portrait(png):
    """an NHL headshot (336x336, transparent, head and shoulders on a fixed framing) -> the game's
    64x128 portrait: the hair's top near the top edge, the face filling the width, the collar at the
    bottom, as the original portraits are cropped (they are shown squeezed, so the crop is wider than
    1:2 and squeezed the same way)"""
    im = Image.open(io.BytesIO(png)).convert('RGBA')
    a = np.array(im)[..., 3]
    W, H = im.size
    rows = np.nonzero((a > 40).any(1))[0]
    top = int(rows[0]) if len(rows) else int(H * 0.21)
    band = a[top:top + int(H * 0.25)] > 40
    cols = np.nonzero(band.any(0))[0]
    cx = (cols[0] + cols[-1]) / 2.0 if len(cols) else W / 2.0
    ch = H * 188 / 336.0
    cw = ch * PORTRAIT_SHAPE
    x0, y0 = cx - cw / 2, top - 0.04 * ch
    crop = im.crop((int(round(x0)), int(round(y0)), int(round(x0 + cw)), int(round(y0 + ch))))
    out = crop.resize((PW, PH), Image.LANCZOS)
    arr = np.array(out)
    arr[..., 3] = np.where(arr[..., 3] >= 128, 255, 0)
    return Image.fromarray(arr, 'RGBA')


def portrait_dir(mod):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'portraits')


def portrait_name(first, last):
    return '%s+%s.png' % (first, last)


def fetch_portraits(mod, players, log=print):
    """download and convert the headshots of the given players (dicts with first, last, headshot)"""
    d = portrait_dir(mod)
    os.makedirs(d, exist_ok=True)
    todo = [p for p in players if p.get('headshot') and not os.path.exists(os.path.join(d, portrait_name(p['first'], p['last'])))]

    def one(p):
        try:
            img = headshot_to_portrait(_get(p['headshot'], binary=True, max_age=365 * 86400))
            img.save(os.path.join(d, portrait_name(p['first'], p['last'])))
            return 1
        except Exception:
            return 0
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        n = sum(ex.map(one, todo))
    log('portraits: %d new, %d failed' % (n, len(todo) - n))
    return n


def recut_portraits(mod, log=print):
    """cut a mod's NHL portraits again at PORTRAIT_SHAPE from their headshots (cached a year), once: a mod made before
    2026-12-20 has them at 0.707. A player's NHL id comes from the import's notes, else the NHL's name search.
    Hand-set portraits (own.json) are kept as they are. Returns (re-cut, kept)."""
    import glob
    import lineups
    d = portrait_dir(mod)
    mark = os.path.join(d, 'shape.txt')
    if not os.path.isdir(d) or (os.path.exists(mark) and open(mark).read().strip() == str(PORTRAIT_SHAPE)):
        return 0, 0
    own = json.load(open(os.path.join(d, 'own.json'))) if os.path.exists(os.path.join(d, 'own.json')) else {}
    notes = json.load(open(_notes_path(mod))) if os.path.exists(_notes_path(mod)) else {}
    ids = {}
    for p in hitzdata.decode(hitzdata.read_files(mod))['players']:
        n = notes.get(str(p['id']), {}).get('nhl_id')
        if n:
            ids[portrait_name(p['first'], p['last'])] = n
    HEADSHOT = 'https://assets.nhle.com/mugs/nhl/latest/%d.png'

    def one(f):
        name = os.path.basename(f)
        if name in own or name[:-4] in own:
            return 0
        first, last = name[:-4].split('+', 1)
        url = HEADSHOT % ids[name] if name in ids else None
        if not url:
            q = lineups._search(first, last, False) or lineups._search(first, last, True)
            url = q and q.get('headshot')
        if not url:
            return 0
        try:
            headshot_to_portrait(_get(url, binary=True, max_age=365 * 86400)).save(f)
            return 1
        except Exception:
            return 0
    fs = sorted(glob.glob(os.path.join(d, '*+*.png')))
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        n = sum(ex.map(one, fs))
    with open(mark, 'w') as fh:
        fh.write(str(PORTRAIT_SHAPE))
    log('portraits: %d cut again at their true shape, %d kept as they were' % (n, len(fs) - n))
    return n, len(fs) - n


def build_portrait_bundle(mod):
    """FE/portrait.cmn for the mod: the game's portraits plus studio/portraits/*.png (a picture for a name
    the game already has replaces it). Returns the number of portraits added or replaced."""
    import texcodec
    recut_portraits(mod)
    src = os.path.join(hitzdata.mod_fe(mod), 'portrait.cmn.orig')
    if not os.path.exists(src):
        src = os.path.join(hitzdata.XBOX_FE, 'portrait.cmn')
    b = open(src, 'rb').read()
    n = struct.unpack_from('<I', b, 8)[0]
    entries = {}
    for k in range(n):
        h, off, un, pk = struct.unpack_from('<4I', b, 0x20 + 16 * k)
        if pk:
            continue                                         # (none are compressed on the disc)
        entries[h] = b[off:off + un]
    added = 0
    d = portrait_dir(mod)
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if not f.endswith('.png') or '+' not in f:
            continue
        first, last = f[:-4].split('+', 1)
        img = Image.open(os.path.join(d, f)).convert('RGBA')
        if img.size != (PW, PH):
            img = img.resize((PW, PH), Image.LANCZOS)
        arr = np.array(img)
        name = ('%s%s.tga' % (first, last)).lower().replace(' ', '')
        entries[hitzdata.name_key(first, last)] = texcodec.xb_chunk(name, 0, PW, PH, '1555', 1, texcodec.rgba_to_xb1555(arr))
        added += 1
    if not added:
        return 0
    out = texcodec.build_bundle(list(entries.items()))
    os.makedirs(hitzdata.mod_fe(mod), exist_ok=True)
    with open(os.path.join(hitzdata.mod_fe(mod), 'portrait.cmn'), 'wb') as fh:
        fh.write(out)
    return added


_orig_index = None


def portrait_png(mod, first, last):
    """PNG bytes of a player's portrait: the mod's own (studio/portraits), else the game's, else None"""
    global _orig_index
    if mod:
        f = os.path.join(portrait_dir(mod), portrait_name(first, last))
        if os.path.exists(f):
            return open(f, 'rb').read()
    import img_chunks
    import texcodec
    if _orig_index is None:
        b = open(os.path.join(hitzdata.XBOX_FE, 'portrait.cmn'), 'rb').read()
        n = struct.unpack_from('<I', b, 8)[0]
        _orig_index = (b, {struct.unpack_from('<I', b, 0x20 + 16 * k)[0]: struct.unpack_from('<II', b, 0x24 + 16 * k)
                           for k in range(n)})
    b, idx = _orig_index
    hit = idx.get(hitzdata.name_key(first, last))
    if not hit:
        return None
    d = b[hit[0]:hit[0] + hit[1]]
    c = next(img_chunks.chunks(d))
    out = io.BytesIO()
    Image.fromarray(texcodec.xb_decode(d, c), 'RGBA').save(out, 'PNG')
    return out.getvalue()


# ---------------------------------------------------------------------------------------- notes
NOTE_KEYS = ('ref_ovr', 'basis', 'nhl_id', 'nhl_team', 'nhl')


def _notes_path(mod):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'players.json')


def save_notes(mod, players):
    """what the Studio knows about imported players beyond the game's records (the NHL 27 reference, the
    stats behind the ratings), kept beside the mod by player id"""
    notes = {}
    path = _notes_path(mod)
    if os.path.exists(path):
        notes = json.load(open(path))
    for p in players:
        n = {k: p[k] for k in NOTE_KEYS if p.get(k) is not None}
        if n:
            notes[str(p['id'])] = n
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as fh:
        json.dump(notes, fh)


def attach_notes(mod, players):
    path = _notes_path(mod)
    if not os.path.exists(path):
        return
    notes = json.load(open(path))
    for p in players:
        p.update(notes.get(str(p['id']), {}))


def nhl_slots(teams):
    """the game slots holding NHL teams in this data: 0-29 and the extra slots that took an NHL team"""
    return list(range(len(SLOTS))) + [s for ab, s in EXTRA_SLOTS.items() if s < len(teams) and teams[s].get('abbr') == ab]


def franchise_twins(files):
    """the data files with the franchise twins of the extra NHL teams made ready: the fictional North
    American teams exist twice, slots 48-55 weak (the franchise tour's first rounds) and 102-109 strong
    (unlocked for exhibition); with an NHL team in one of 48-55 the tour plays its twin (slot + 54,
    hitz_teams.c), which takes the weak roster the slot had in the game (its players are still in the
    mod's players.db: an import adds players, it replaces none). Returns (files, the twins changed)"""
    d = hitzdata.decode(files)
    base = hitzdata.decode(hitzdata.read_files(None))
    have = {p['id'] for p in d['players']}
    todo = []
    for s in nhl_slots(d['teams']):
        if 48 <= s <= 55 and s + 54 < len(d['teams']):
            want = base['teams'][s]['roster']
            if d['teams'][s + 54]['roster'] != want and all(i in have for i in want):
                todo.append(dict(index=s + 54, roster=list(want)))
    return (hitzdata.encode(files, dict(teams=todo)) if todo else files), [t['index'] for t in todo]


def sync_teams(mod):
    """the team set-up the game reads besides the data the user edits: the franchise twins' rosters and
    mod.ini [teams] (extra slots, order, arena names, arena packs). Run by the logos build too (it makes
    the arena packs), so a Teams save with nothing changed is never needed. Returns the twins changed"""
    files = hitzdata.read_files(mod)
    files, twins = franchise_twins(files)
    d = hitzdata.decode(files)
    lines = hitzdata.fix_lines(d)                          # starters no longer on their team
    if lines:
        files = hitzdata.encode(files, {'teams': d['teams']})
    if twins or lines:
        hitzdata.save(mod, files)
    write_mod_ini(mod, hitzdata.decode(files)['teams'])
    return twins


def _imported_season(mod):
    """the year the season of the mod's last NHL import starts in ("26-27" in its players' notes: 2026), or None"""
    try:
        with open(_notes_path(mod)) as fh:
            notes = json.load(fh)
    except (OSError, ValueError):
        return None
    got = [int(k[:2]) for n in notes.values() for k in ((n.get('nhl') or {}).get('seasons') or {}) if re.match(r'\d\d-\d\d$', k)]
    return 2000 + max(got) if got else None


def write_mod_ini(mod, teams):
    """mod.ini [teams]: the extra NHL slots, and the NHL teams' order for Choose Teams (by city, as the
    game's own list was in 2003), and for the stadium list the arena name of each extra team and of each team
    whose city is not the game's (Winnipeg in Atlanta's slot, Utah in Phoenix's): its city, in capitals;
    and the season's year, the one of the players' import (the game's dates are 2002-03's)
    -- read by the game (hitz_teams.c)"""
    import configparser
    import logos
    path = os.path.join(hitzdata.MODS, mod, 'mod.ini')
    cp = configparser.ConfigParser(interpolation=None)      # [mod] is free text (modpkg.py)
    cp.optionxform = str
    cp.read(path, encoding='utf-8-sig')
    slots = nhl_slots(teams)
    extra = [s for s in slots if s >= len(SLOTS)]
    order = sorted(slots, key=lambda s: (teams[s].get('city', '').replace('.', '').lower(), teams[s].get('name', '').lower()))
    if not cp.has_section('teams'):
        cp.add_section('teams')
    cp.set('teams', 'nhl', ','.join(str(s) for s in extra))
    cp.set('teams', 'order', ','.join(str(s) for s in order))
    for k in [k for k in cp.options('teams') if k.startswith('arena') or k.startswith('pack')]:
        cp.remove_option('teams', k)
    base = hitzdata.decode(hitzdata.read_files(None))['teams']
    moved = [s for s in slots if s not in extra and teams[s].get('city') != base[s].get('city')]
    year = _imported_season(mod)
    if year:
        cp.set('teams', 'season', str(year))
    for s in moved + extra:                                # the stadium list's names (the game's own table has the 2003 cities)
        city = re.sub(r"[^A-Z0-9 .'-]", '', teams[s].get('city', '').upper())[:31].strip()
        if city:
            cp.set('teams', 'arena%d' % s, city)
        if s in logos.NHL_ARENA:                           # its NHL arena (built with the logos)
            cp.set('teams', 'pack%d' % s, logos.arena_pack_name(s))
    with open(path, 'w', encoding='utf-8') as fh:
        cp.write(fh, space_around_delimiters=False)
    return order
