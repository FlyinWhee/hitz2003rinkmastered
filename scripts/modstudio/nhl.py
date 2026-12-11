"""Hitz Mod Studio: current NHL rosters and portraits from the NHL's public web API (api-web.nhle.com).

What an import does (nothing is written until the Studio saves):
  * the 30 NHL team slots get today's teams: Atlanta's slot is Winnipeg, Phoenix's is Utah (their art
    is still the old team's until the logo / jersey tools replace it); names, abbreviations, arenas and
    locations are brought up to date. Vegas and Seattle need two more league slots (not yet possible).
  * every current player becomes a NEW player record, appended after the game's own (the game sizes
    its player table from the file), so the originals stay as they are for the legends, international
    and all-star teams that use them; the NHL rosters then list the new players.
  * height, weight, number, position and handedness come from the NHL; ratings are suggested from
    this season's and last season's stats, mapped onto the game's own rating spread per position.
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
CACHE = os.path.join(os.environ.get('LOCALAPPDATA', '.'), 'NHLHitz2003', 'modstudio', 'cache')
UA = 'HitzModStudio/1.0'

# the game's 30 NHL slots, in teams.db order, and the NHL team that takes each one today
SLOTS = ['ANA', 'WPG', 'BOS', 'BUF', 'CGY', 'CAR', 'CHI', 'COL', 'CBJ', 'DAL', 'DET', 'EDM', 'FLA', 'LAK', 'MIN',
         'MTL', 'NSH', 'NJD', 'NYI', 'NYR', 'OTT', 'PHI', 'UTA', 'PIT', 'SJS', 'STL', 'TBL', 'TOR', 'VAN', 'WSH']
# the teams beyond the game's 30 NHL slots, in slots the developers first built as Las Vegas and Seattle
# (the fictional Monte Carlo High Rollers and Hong Kong Silicon: arenas Stadium/j_lv.xtp, j_seat.xtp, 3D logos
# JLV, JSEA); the mod's mod.ini lists them so Choose Teams shows them with the league (hitz_teams.c)
EXTRA_SLOTS = {'VGK': 50, 'SEA': 54}
TEAMS = SLOTS + list(EXTRA_SLOTS)      # every NHL team, in EA_TEAMS order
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
        req = urllib.request.Request(url, headers={'User-Agent': UA})
        with urllib.request.urlopen(req, timeout=30) as r:
            data = r.read()
        with open(path, 'wb') as fh:
            fh.write(data)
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
LINEUP = {'G': 2, 'skaters': 9, 'min_D': 2, 'max_D': 3, 'min_C': 1}   # the game's NHL lineups: 11 (2-4 D, 2.5 on average)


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


def _edge(pid, season):
    """NHL EDGE tracking for a skater: league percentiles of top speed, bursts over 20 mph, shot speed"""
    try:
        d = _get('%s/edge/skater-detail/%s/%s/2' % (API, pid, season), max_age=7 * 86400)
    except Exception:
        return None
    sp = d.get('skatingSpeed') or {}

    def pct(x):
        return x.get('percentile') if isinstance(x, dict) else None
    out = {'speed': pct(sp.get('speedMax')), 'bursts': pct(sp.get('burstsOver20')), 'shot': pct(d.get('topShotSpeed'))}
    return out if any(v is not None for v in out.values()) else None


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


def _rank(vals):
    """0..1 rank of each value (None ranks at the bottom third)"""
    known = sorted(v for v in vals if v is not None)
    n = max(1, len(known) - 1)
    out = []
    for v in vals:
        if v is None:
            out.append(0.3)
        else:
            lo = known.index(v)
            hi = len(known) - 1 - known[::-1].index(v)
            out.append((lo + hi) / 2.0 / n)
    return out


def _value(e):
    """how good a player is, for picking the lineup (ranked within the position later)"""
    s = e['st']
    trust = min(1.0, s['gp'] / 40.0)
    if e['position'] == 0:
        if s['sv'] is None:
            return 0.0
        return trust * (s['gs'] / max(1, s['gp'])) * 0.3 + trust * (s['sv'] - 0.85) * 10
    toi = s['toi'] / 60.0
    if e['position'] == 3:
        return trust * (0.5 * s['pts'] + 0.06 * toi + 0.02 * s['blk'])
    return trust * (s['pts'] + 0.02 * toi)


def _pick_lineup(es):
    """the game's lineup: 2 goalies, 9 skaters (2-3 defencemen, at least one centre), best first"""
    g = sorted([e for e in es if e['position'] == 0], key=_value, reverse=True)[:LINEUP['G']]
    sk = sorted([e for e in es if e['position'] != 0], key=_value, reverse=True)
    pick = []
    for pos, need in ((3, LINEUP['min_D']), (1, LINEUP['min_C'])):
        pick += [e for e in sk if e['position'] == pos and e not in pick][:need]
    for e in sk:
        if len(pick) >= LINEUP['skaters']:
            break
        if e in pick or (e['position'] == 3 and sum(1 for x in pick if x['position'] == 3) >= LINEUP['max_D']):
            continue
        pick.append(e)
    return sorted(pick, key=_value, reverse=True) + g


def _rate(entries, quant):
    """ratings: each from the stats that say the most about it, ranked among the imported players of the
    same position, then placed on the game's own spread for that position and rating (the best NHL
    shooter gets what the game's best shooters have). Few games played: pulled toward a depth player."""
    groups = {}
    for e in entries:
        groups.setdefault(e['position'], []).append(e)
    for pos, es in groups.items():
        if pos == 0:
            sv = _rank([e['st']['sv'] for e in es])
            gaa = _rank([-e['st']['gaa'] if e['st']['gaa'] is not None else None for e in es])
            work = _rank([e['st']['gs'] for e in es])
            for i, e in enumerate(es):
                trust = min(1.0, e['st']['gp'] / 25.0)
                base = trust * (0.55 * sv[i] + 0.25 * gaa[i] + 0.2 * work[i]) + (1 - trust) * 0.3
                for k in RATING_KEYS:
                    e['ratings'][k] = _at(quant.get((0, k)), 0.08 + 0.9 * base)
            continue

        def col(f):
            return _rank([f(e) for e in es])
        S = lambda e: e['st']                                                     # noqa: E731
        E = lambda e, k: (e.get('edge') or {}).get(k)                             # noqa: E731
        r = {
            'goals': col(lambda e: S(e)['g']), 'shots': col(lambda e: S(e)['shots']),
            'assists': col(lambda e: S(e)['a']), 'points': col(lambda e: S(e)['pts']),
            'hits': col(lambda e: S(e)['hits']), 'pim': col(lambda e: S(e)['pim']),
            'blocks': col(lambda e: S(e)['blk']), 'takeaways': col(lambda e: S(e)['tk']),
            'pm': col(lambda e: S(e)['pm']), 'toi': col(lambda e: S(e)['toi']),
            'weight': col(lambda e: e['weight']), 'age': col(lambda e: -e['age']),
            'speed': col(lambda e: E(e, 'speed')), 'bursts': col(lambda e: E(e, 'bursts')),
            'shotspeed': col(lambda e: E(e, 'shot')),
        }
        for i, e in enumerate(es):
            v = {k: r[k][i] for k in r}
            has_edge = bool(e.get('edge'))
            speed = (0.6 * v['speed'] + 0.4 * v['bursts']) if has_edge else (0.6 * v['points'] + 0.4 * v['age'])
            defense = (0.4 * v['toi'] + 0.35 * v['blocks'] + 0.25 * v['pm']) if pos == 3 else \
                      (0.4 * v['takeaways'] + 0.35 * v['pm'] + 0.25 * v['toi'])
            want = {'speed': speed,
                    'shooting': 0.6 * v['goals'] + 0.2 * v['shots'] + 0.2 * (v['shotspeed'] if has_edge else v['goals']),
                    'passing': 0.8 * v['assists'] + 0.2 * v['points'],
                    'checking': 0.6 * v['hits'] + 0.4 * v['weight'],
                    'toughness': 0.5 * v['pim'] + 0.3 * v['hits'] + 0.2 * v['weight'],
                    'r63': 0.5 * (v['shotspeed'] if has_edge else v['shots']) + 0.5 * v['weight'],
                    'r78': defense}
            trust = min(1.0, e['st']['gp'] / 25.0)
            for k in RATING_KEYS:
                e['ratings'][k] = _at(quant.get((pos, k)), 0.05 + 0.92 * (trust * want[k] + (1 - trust) * 0.3))


# The game's own overall (0x1958E0, computed at load into byte 59): a weighted mean of five ratings.
# Skaters: speed 4, passing 2, shooting 2, checking 2, toughness 1; goalies 3, 3, 3, 3, 1.
OVR_W = {False: {'speed': 4, 'passing': 2, 'shooting': 2, 'checking': 2, 'toughness': 1},
         True: {'speed': 3, 'passing': 3, 'shooting': 3, 'checking': 3, 'toughness': 1}}
FLOOR, CEIL = 30, 97                    # where shifted ratings stop (the game's own sit within ~30..99)
STAR_HOLD = 0.7                         # how much a team's leaders resist its results (0..1)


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


def team_strength(prev):
    """how good each team is by its results: last season's points % (40%), its playoff run (40%: rounds won,
    the Cup a round more) and this season's points % so far (20%, growing to 50% by the end of a season).
    {abbr: (score 0..1, 'how')}"""
    seasons = _get(API + '/standings-season').get('seasons', [])
    end = next((x.get('standingsEnd') for x in seasons if str(x.get('id')) == prev), None)
    last = {t['teamAbbrev']['default']: t for t in (_get(API + '/standings/' + end).get('standings', []) if end else [])}
    now = {t['teamAbbrev']['default']: t for t in _get(API + '/standings/now').get('standings', [])}
    rounds = {}
    try:
        for r in _get('%s/playoff-series/carousel/%s/' % (API, prev)).get('rounds', []):
            for sr in r.get('series', []):
                for a, b in (('topSeed', 'bottomSeed'), ('bottomSeed', 'topSeed')):
                    if (sr.get(a) or {}).get('wins', 0) == 4:
                        ab = sr[a]['abbrev']
                        rounds[ab] = rounds.get(ab, 0) + 1
                    rounds.setdefault((sr.get(a) or {}).get('abbrev'), rounds.get((sr.get(a) or {}).get('abbrev'), 0))
    except Exception:
        pass
    gp_now = max([t.get('gamesPlayed', 0) for t in now.values()] or [0])
    w_now = 0.2 + 0.3 * min(1.0, gp_now / 82.0)
    out = {}
    for ab in set(last) | set(now):
        lp = (last.get(ab) or {}).get('pointPctg', 0.5)
        np_ = (now.get(ab) or {}).get('pointPctg', 0.5) if gp_now else lp
        po = rounds.get(ab)
        run = 0.0 if po is None else (0.25 + 0.75 * min(po, 4) / 4.0 + (0.15 if po == 4 else 0))   # in: 0.25 .. Cup 1.15
        score = (1 - w_now) * (0.5 * lp + 0.5 * min(1.0, run)) + w_now * np_
        how = '%.3f last season%s, %.3f this season' % (
            lp, '' if po is None else (', playoffs: ' + ('won the Cup' if po == 4 else 'out in round %d' % (po + 1))), np_)
        out[ab] = (score, how)
    return out


def _value_ranks(es, pos):
    """a player's standing at his position, for the ladder: production per game and per 60 minutes, NHL
    EDGE skating (speed counts four times in the game's overall), and what else makes him useful in Hitz:
    hits for forwards, ice time and blocks for defencemen; goalies by save %, GAA and workload"""
    if pos == 0:
        trust = [min(1.0, e['st']['gp'] / 30.0) for e in es]
        sv = _rank([e['st']['sv'] for e in es])
        gaa = _rank([-e['st']['gaa'] if e['st']['gaa'] is not None else None for e in es])
        gs = _rank([e['st']['gs'] for e in es])
        return [t * (0.55 * a + 0.25 * b + 0.2 * c) + (1 - t) * 0.3 for t, a, b, c in zip(trust, sv, gaa, gs)]
    S = [e['st'] for e in es]
    ppg = _rank([s['pts'] for s in S])
    p60 = _rank([s['pts'] / max(1.0, s['toi'] / 60.0) * 60 if s['toi'] else None for s in S])
    spd = _rank([((e.get('edge') or {}).get('speed') or 0) * 0.6 + ((e.get('edge') or {}).get('bursts') or 0) * 0.4
                 if e.get('edge') else None for e in es])
    hits = _rank([s['hits'] for s in S])
    toi = _rank([s['toi'] for s in S])
    blk = _rank([s['blk'] for s in S])
    out = []
    for i, s in enumerate(S):
        trust = min(1.0, s['gp'] / 30.0)
        if pos == 3:
            v = 0.35 * ppg[i] + 0.15 * p60[i] + 0.25 * toi[i] + 0.15 * spd[i] + 0.1 * blk[i]
        else:
            v = 0.5 * ppg[i] + 0.25 * p60[i] + 0.15 * spd[i] + 0.1 * hits[i]
        out.append(trust * v + (1 - trust) * 0.3)
    return out


def _calibrate(entries, lineups, base, balance=1.0, strength=None):
    """the team ladder. Each team's overall comes from its results (team_strength): the best team gets the
    original game's best team overall, and so on down its 30 teams (balance < 1 pulls them toward the
    middle). Inside a team, players keep the spacing their standing in the league gives them (their
    position's overalls in the game's own lineups, at their rank), centred on the team's overall. Then
    each player's ratings are moved to his overall, keeping his profile."""
    pos_ovr, m0, sd0 = _game_team_stats(base)
    groups = {}
    for e in entries:
        groups.setdefault(e['position'], []).append(e)
    for pos, es in groups.items():
        ranks = _rank_list = _value_ranks(es, pos)
        order = sorted(range(len(es)), key=lambda i: -ranks[i])
        name = {0: 'goalies', 1: 'centres', 2: 'wingers', 3: 'defencemen'}[pos]
        r01 = [0.0] * len(es)
        for place, i in enumerate(order):
            es[i]['rank'] = '%d of %d %s' % (place + 1, len(es), name)
            r01[i] = 1.0 - place / max(1, len(es) - 1)
        d = pos_ovr.get(pos) or [60]
        for e, r in zip(es, r01):
            e['target'] = _at(d, 0.03 + 0.97 * r)
            e['r01'] = r
    team_ovr = sorted((sum(game_ovr(p) for p in ps) / len(ps)) for ps in _game_lineups(base))
    abs_ = [ab for ab in lineups if lineups[ab]]
    if strength:
        abs_.sort(key=lambda ab: strength.get(ab, (0.5,))[0])
    else:
        abs_.sort(key=lambda ab: sum(e['target'] for e in lineups[ab]))
    for k, ab in enumerate(abs_):
        es = lineups[ab]
        want = team_ovr[min(len(team_ovr) - 1, int(round(k * (len(team_ovr) - 1) / max(1, len(abs_) - 1))))]
        want = m0 + (want - m0) * balance
        # results move a team's depth more than its stars (a league-best player moves 30% of the
        # team's shift, the weakest 100%), and the team's average still lands on its target
        mean = sum(e['target'] for e in es) / len(es)
        # stars keep their place: the league's top 10% at a position do not move at all, and neither do
        # a team's two best skaters and its best goalie (moving at most 30%); depth takes the rest
        lead = set(id(e) for e in sorted([e for e in es if e['position']], key=lambda e: -e.get('r01', 0))[:2])
        lead |= set(id(e) for e in sorted([e for e in es if not e['position']], key=lambda e: -e.get('r01', 0))[:1])
        wts = []
        for e in es:
            w = min(1.0, max(0.0, (0.9 - e.get('r01', 0.5)) / 0.3))
            wts.append(min(w, 1.0 - STAR_HOLD) if id(e) in lead else w)
        step = (want - mean) / (sum(wts) / len(wts))
        for e, w in zip(es, wts):
            e['target'] += step * w
        if strength and ab in strength:
            for e in es:
                e['team_how'] = strength[ab][1]
    for e in entries:
        p = dict(e['ratings'], position=e['position'])
        _shift_to(p, e['target'])
        e['ratings'].update({k: p[k] for k in RATING_KEYS})


def _game_lineups(base):
    P = {p['id']: p for p in base['players']}
    return [[P[i] for i in t['roster'] if i in P] for t in base['teams'][:30]]


# ---------------------------------------------------------------------------------------- reference
EA_TEAMS = ['anaheim-ducks', 'winnipeg-jets', 'boston-bruins', 'buffalo-sabres', 'calgary-flames',
            'carolina-hurricanes', 'chicago-blackhawks', 'colorado-avalanche', 'columbus-blue-jackets', 'dallas-stars',
            'detroit-red-wings', 'edmonton-oilers', 'florida-panthers', 'los-angeles-kings', 'minnesota-wild',
            'montreal-canadiens', 'nashville-predators', 'new-jersey-devils', 'new-york-islanders', 'new-york-rangers',
            'ottawa-senators', 'philadelphia-flyers', 'utah-mammoth', 'pittsburgh-penguins', 'san-jose-sharks',
            'st-louis-blues', 'tampa-bay-lightning', 'toronto-maple-leafs', 'vancouver-canucks', 'washington-capitals',
            'vegas-golden-knights', 'seattle-kraken']   # EA's team ids are this order: 0..31


def ea_reference():
    """EA SPORTS NHL's published ratings (each team's page lists its top players), for comparison only:
    {(first, last) in plain lowercase: {'ovr', 'team', 'pos'}}. Nothing of it goes into the mod."""
    import re

    def one(i):
        try:
            html = _get('https://www.ea.com/games/nhl/ratings/teams-ratings/%s/%d' % (EA_TEAMS[i], i), binary=True,
                        max_age=86400).decode('utf-8', 'replace')
            m = re.search(r'<script id="__NEXT_DATA__"[^>]*>(.*?)</script>', html, re.S)
            items = json.loads(m.group(1))['props']['pageProps']['ratingsEntries']['items'] if m else []
        except Exception:
            items = []
        return [((ascii_text(x['firstName'], 40).lower(), ascii_text(x['lastName'], 40).lower()),
                 {'ovr': x.get('overallRating'), 'team': EA_TEAMS[i],
                  'pos': (x.get('position') or {}).get('shortLabel', '') if isinstance(x.get('position'), dict) else ''})
                for x in items]
    out = {}
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        for rows in ex.map(one, range(len(EA_TEAMS))):
            out.update(rows)
            for (first, last), v in rows:                   # "Mike" here may be "Michael" there
                out.setdefault((last, v['team']), v)
    return out


def ref_for(ref, first, last, slot):
    """the reference entry for a player: by name, else by last name on the same team"""
    hit = ref.get((first.lower(), last.lower()))
    if not hit and 0 <= slot < len(EA_TEAMS):
        hit = ref.get((last.lower(), EA_TEAMS[slot]))
    return hit or {}


def import_current(mod, log=print, balance=1.0):
    """today's league, staged on top of the mod's (or the game's) data: {'staged', 'diff', 'notes'}.
    Each NHL team gets the game's lineup (2 goalies, 9 skaters), its best by the last two seasons."""
    base = hitzdata.decode(hitzdata.read_files(mod))
    staged = json.loads(json.dumps(base))
    players, teams = staged['players'], staged['teams']
    quant = _quantiles(base['players'], base['teams'])
    cur, prev, standings = _season_ids()
    names = _team_names(standings)
    log('NHL seasons %s / %s' % (cur, prev))
    jobs = [('roster', ab) for ab in TEAMS] + [(rep, s) for s in (cur, prev)
                                                for rep in ('skater/summary', 'skater/realtime', 'goalie/summary')]

    def fetch(job):
        kind, arg = job
        if kind == 'roster':
            return job, _get('%s/roster/%s/current' % (API, arg))
        return job, _bulk(kind, arg)
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        got = dict(ex.map(fetch, jobs))
    seasons = [(got[('skater/summary', s)], got[('skater/realtime', s)], got[('goalie/summary', s)]) for s in (cur, prev)]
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
                    'st': _blend(p['id'], seasons), 'ratings': {},
                    'lines': {label: _season_line(p['id'], sn) for label, sn in zip(labels, seasons)}})
    lineups = {ab: _pick_lineup(es) for ab, es in by_team.items()}
    entries = [e for ab in TEAMS for e in lineups.get(ab, [])]

    def edge(e):                                       # this season's tracking once it means something
        if e['position'] != 0:
            e['edge'] = _edge(e['nhl_id'], cur if (got[('skater/summary', cur)].get(e['nhl_id']) or {}).get('gamesPlayed', 0) >= 15 else prev)
        return 0
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        list(ex.map(edge, entries))
    _rate(entries, quant)
    try:
        strength = team_strength(prev)
    except Exception:
        strength = None
    _calibrate(entries, lineups, hitzdata.decode(hitzdata.read_files(None)), balance, strength)
    try:
        ref = ea_reference()
    except Exception:
        ref = {}
    tmpl = {}                                          # bytes the NHL cannot give (appearance / style)
    for p in base['players']:
        tmpl.setdefault(p['position'], []).append(p['index'])
    next_index, next_id = len(players), max(FIRST_NEW_ID, max(p['id'] for p in players) + 1)
    added_before = {}                                  # a re-import updates these (same names: in order)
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
             'first': e['first'], 'last': e['last'], 'initial': (e['first'][:1] + '.') if e['first'] else '',
             'number': e['number'], 'position': e['position'], 'shoots': e['shoots'], 'height': e['height'],
             'height_cm': e['height_cm'], 'weight': e['weight'], 'weight_kg': e['weight_kg'],
             'nhl_id': e['nhl_id'], 'headshot': e['headshot'], 'nhl_team': e['team'],
             'ref_ovr': ref_for(ref, e['first'], e['last'], TEAMS.index(e['team'])).get('ovr'),
             'nhl': {'seasons': e['lines'], 'edge': e.get('edge'), 'rank': e.get('rank'),
                     'age': e['age']},
             'basis': ('%d GP, sv %.3f, GAA %.2f' % (s['gp'], s['sv'] or 0, s['gaa'] or 0)) if e['position'] == 0 else
                      ('%d GP, %.2f G/GP, %.2f A/GP, %.1f hits/GP, %.1f PIM/GP%s' % (
                          s['gp'], s['g'], s['a'], s['hits'], s['pim'],
                          ', EDGE speed %d%%' % round(100 * e['edge']['speed']) if e.get('edge') and e['edge'].get('speed') is not None else ''))}
        p.update(e['ratings'])
        e['index'], e['id'] = p['index'], p['id']
        if old:
            players[p['index']] = p
        else:
            players.append(p)
            next_index += 1
            next_id += 1
    for ab in TEAMS:
        slot = SLOT_OF[ab]
        t = teams[slot]
        moved = ab in ('WPG', 'UTA') or ab in EXTRA_SLOTS        # a different team in this slot now
        t['roster'] = [e['id'] for e in lineups.get(ab, [])]
        t['line'] = hitzdata.line_fill(t, {p['id']: p for p in players})     # starters: best C, W, D, G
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
        if strength and ab in strength:
            t['how'] = strength[ab][1]
    edged = sum(1 for e in entries if e.get('edge'))
    notes = ['%d players: each team\'s best 2 goalies and 9 skaters (2-3 defencemen) over seasons %s and %s.'
             % (len(entries), cur, prev),
             'Ratings: each from its own stats (goals and shot speed for shooting, assists for passing, hits and weight '
             'for checking, PIM for toughness, NHL EDGE skating speed for %d of the skaters), ranked among the imported '
             'players and placed on the game\'s own spread per position; then each player\'s overall is set from his '
             'rank (the league\'s best get the game\'s star overalls) and the teams are spread like the original game\'s '
             '(balance %.1f), keeping every player\'s profile and measured speed.' % (edged, balance),
             'NHL 27 overalls (EA SPORTS, for comparison only) found for %d players.'
             % sum(1 for e in entries if ref_for(ref, e['first'], e['last'], TEAMS.index(e['team']))),
             'Vegas and Seattle take slots %d and %d (the game\'s fictional Monte Carlo High Rollers and Hong Kong '
             'Silicon, first built as Las Vegas and Seattle); Choose Teams lists all %d teams by city.'
             % (EXTRA_SLOTS['VGK'], EXTRA_SLOTS['SEA'], len(TEAMS))]
    return {'staged': staged, 'diff': hitzdata.diff(base, staged), 'notes': notes}


# ---------------------------------------------------------------------------------------- portraits
PW, PH = 64, 128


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
    cw, ch = W * 133 / 336.0, H * 188 / 336.0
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


def build_portrait_bundle(mod):
    """FE/portrait.cmn for the mod: the game's portraits plus studio/portraits/*.png (a picture for a name
    the game already has replaces it). Returns the number of portraits added or replaced."""
    import texcodec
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


def write_mod_ini(mod, teams):
    """mod.ini [teams]: the extra NHL slots, and the NHL teams' order for Choose Teams (by city, as the
    game's own list was in 2003), and each extra team's arena name for the stadium list (its city, in
    capitals) -- read by the game (hitz_teams.c)"""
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
    for s in extra:                                        # the stadium list's name for each extra team's arena
        city = re.sub(r"[^A-Z0-9 .'-]", '', teams[s].get('city', '').upper())[:31].strip()
        if city:
            cp.set('teams', 'arena%d' % s, city)
        if s in logos.NHL_ARENA:                           # its NHL arena (built with the logos)
            cp.set('teams', 'pack%d' % s, logos.arena_pack_name(s))
    with open(path, 'w', encoding='utf-8') as fh:
        cp.write(fh, space_around_delimiters=False)
    return order
