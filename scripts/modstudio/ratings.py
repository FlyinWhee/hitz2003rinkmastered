"""Hitz Mod Studio: player ratings from NHL stats and NHL EDGE, in EA SPORTS NHL's terms, on Hitz's scale.

How it works (docs/NHL_IMPORT.md):
  1. learn() (once a season, or when EA's ratings change): EA SPORTS NHL publishes full ratings for its
     top ~300 NHL players. For each of them we have the NHL's stats and EDGE tracking; a ridge regression
     per group (forwards, defencemen, goalies) learns how those numbers predict each EA attribute. The
     weights are saved to data/rating_model.json, so an import needs no EA data at all.
  2. predict(): any player's EA attributes, estimated from his stats.
  3. rate(): each Hitz rating is a recipe of EA attributes (speed: skating, plus some skill as the
     settings say); players are ranked at their position and placed on the original game's own
     spread for that position and rating, so the game's balance is kept.
  4. spread_teams(): the teams' overalls stretched (or pulled together) to the original game's spread.

Settings (the modder's dials) are DEFAULTS, overridden by the mod's studio/import.json.
"""
import concurrent.futures
import datetime
import json
import math
import os
import re
import unicodedata

import numpy as np

import hitzdata
import nhl

HERE = os.path.dirname(os.path.abspath(__file__))
MODEL_PATH = os.path.join(HERE, 'data', 'rating_model.json')

# ------------------------------------------------------------------------------------------- settings
# Hitz rating <- EA attributes (weights add up to 1). Speed is handled apart: skating, plus skill.
DEFAULTS = {
    # who dresses (rosters.py)
    'grit': 0.25,                  # how much hitting and fighting add to a skater's value (0: skill only)
    'heavy_spots': 1,              # each team dresses at least this many real hitters or fighters, if it has them
    'max_D': 3,                    # defencemen dressed at most (a hitter's place can add one; the game: 2 to 4)
    'trust_games': 40,             # games over the two seasons for a player's numbers to count in full
    'form': 0.6,                   # how far this season's numbers alone decide (0: both seasons, by games played)
    'picks': {},                   # lineups the modder changed by hand: {team: [the 11's NHL ids]}
    'off': ['form', 'hits', 'size'],    # rules switched off (their dials keep their place): see NEUTRAL
    # how they are rated
    'speed_skill': 0.75,           # 0: speed is pure skating; 1: half skating, half offensive skill (stars play fast)
    'team_spread': 1.0,            # teams' overalls spread like the original game's (x this); 0.5: closer, 1.5: further
    'recipes': {
        'shooting':  {'wristshotAccuracy': .35, 'wristshotPower': .25, 'slapshotAccuracy': .2, 'slapshotPower': .2},
        'passing':   {'passing': .6, 'offensiveAwareness': .2, 'puckControl': .2},
        'checking':  {'bodyChecking': .65, 'strength': .25, 'aggression': .10},
        'toughness': {'strength': .3, 'balance': .25, 'fightingSkill': .25, 'durability': .2},
        'r78':       {'defensiveAwareness': .5, 'stickChecking': .3, 'shotBlocking': .2},
        'r63':       {'strength': .6, 'durability': .2, 'balance': .2},
    },
    'skating': {'speed': .55, 'acceleration': .30, 'agility': .15},
    'skill': {'offensiveAwareness': .4, 'puckControl': .3, 'deking': .3},
    # goalies: EA's overall carries them (stats predict it far better than any single goalie attribute); each
    # rating then leans toward the EA attributes its name suggests, as much as the stats can predict them
    'goalie': {'ovr': 1},
    'goalie_recipes': {
        'speed':     {'agility': .4, 'speed': .3, 'shotRecover': .3},
        'passing':   {'passing': .5, 'vision': .3, 'puckplayingFrequency': .2},
        'shooting':  {'glovesideHigh': .25, 'glovesideLow': .25, 'sticksideHigh': .25, 'sticksideLow': .25},
        'checking':  {'pokeCheck': .5, 'aggressiveness': .3, 'angles': .2},
        'toughness': {'durability': .4, 'endurance': .4, 'poise': .2},
        'r78':       {'fiveHole': .4, 'breakaway': .3, 'reboundControl': .3},
        'r63':       {'breakaway': .5, 'poise': .5},
    },
    'goalie_variety': 1.0,         # how far goalie ratings lean on those attributes (0: every rating = the overall)
    'character': 1.0,              # 0: no rating near the extremes; 1: the original game's full range; 1.5: beyond it
    'shape': 1.0,                  # how fully profiles take the original game's trade-offs (fast = less physical)
    'shape_skill': 0.7,            # skaters: how far speed, shooting, passing take the game's links among them
                                   # (1: as loose as the game's; 0: as the stats have them, stars good at all three)
    'shape_physical': 0.75,        # skaters: how far checking, toughness, defence, r63 follow the game's links to
                                   # the skill ratings (fast = less physical); the rest is the player's own stats
    'shape_physical_d': 1.0,       # defencemen: how fully (their stats link speed and physical play harder than the
                                   # game: taking the game's links keeps fast defencemen physical)
    'physical_d': 0.25,            # big hits are the game: defencemen's checking and toughness lean up their scale
                                   # (0: the original's spread; 0.25: a typical D sits ~5 points higher)
    'hits': 0.3,                   # the same lean for every skater, defencemen's on top of their own
    'size': 0.5,                   # how much height and weight add to checking and toughness (1: as much as the stats)
}
# what a rule switched off counts as
NEUTRAL = {'grit': 0.0, 'heavy_spots': 0, 'speed_skill': 0.0, 'team_spread': None, 'physical_d': 0.0, 'shape': 0.0,
           'goalie_variety': 0.0, 'form': 0.0, 'hits': 0.0, 'size': 0.0}
HITZ_SKATER = ('speed', 'shooting', 'passing', 'checking', 'toughness', 'r78', 'r63')
SHAPED = ('speed', 'shooting', 'passing', 'checking', 'toughness', 'r78', 'r63')
SKILL = ('speed', 'shooting', 'passing')
HITZ_GOALIE = ('speed', 'passing', 'shooting', 'checking', 'toughness', 'r78', 'r63')


def settings_path(mod):
    return os.path.join(hitzdata.MODS, mod, 'studio', 'import.json')


def load_settings(mod=None, override=None):
    s = json.loads(json.dumps(DEFAULTS))
    for src in ([json.load(open(settings_path(mod)))] if mod and os.path.exists(settings_path(mod)) else []) + [override or {}]:
        for k, v in src.items():
            if k != 'picks' and isinstance(v, dict) and isinstance(s.get(k), dict):     # (picks: as sent, whole)
                for k2, v2 in v.items():
                    if isinstance(v2, dict) and isinstance(s[k].get(k2), dict):
                        s[k][k2] = dict(v2)
                    else:
                        s[k][k2] = v2
            else:
                s[k] = v
    return s


def effective(settings):
    """the settings with the rules that are switched off at their neutral values"""
    return dict(settings, **{k: NEUTRAL[k] for k in settings.get('off') or [] if k in NEUTRAL})


def save_settings(mod, settings):
    """only what differs from the defaults is kept"""
    diff = {}
    for k, v in settings.items():
        if k in DEFAULTS and v != DEFAULTS[k]:
            diff[k] = v
    path = settings_path(mod)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as fh:
        json.dump(diff, fh, indent=1)


# ------------------------------------------------------------------------------------------- seasons
def seasons():
    """(this season, last, the one before), as the NHL's API names them"""
    cur, prev, _ = nhl._season_ids()
    return cur, prev, '%d%d' % (int(prev[:4]) - 1, int(prev[:4]))


SK_REPORTS = ('skater/summary', 'skater/realtime', 'skater/penalties', 'skater/puckPossessions', 'skater/bios')
G_REPORTS = ('goalie/summary', 'goalie/advanced', 'goalie/savesByStrength')


def league(cur, prev, prev2):
    """the NHL's league-wide reports: {(report, season): {playerId: row}}. Skaters over two seasons,
    goalies over three (a goalie's numbers need more shots to settle)."""
    jobs = [(r, s) for r in SK_REPORTS for s in (prev, cur)] + [(r, s) for r in G_REPORTS for s in (prev2, prev, cur)]
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        return dict(zip(jobs, ex.map(lambda j: nhl._bulk(*j), jobs)))


# ------------------------------------------------------------------------------------------- features
SK_FEATURES = ['g60', 'a60', 'p60', 'pts_g', 'ppp_g', 'sog60', 'shpct', 'att60', 'toi', 'pm_g', 'hit60', 'blk60',
               'tk60', 'gv60', 'pim_g', 'maj_g', 'min_g', 'drawn_g', 'fo', 'sat', 'ozs', 'height', 'weight', 'age',
               'draft', 'gp', 'e_mph', 'e_bursts', 'e_dist', 'e_shotmph', 'e_oz', 'e_dz']
G_FEATURES = ['sv', 'gaa', 'gs', 'win', 'qs', 'sa60', 'gf', 'gp', 'so', 'evsv', 'gsax100', 'gsax_s', 'hdsv']
RATE_SUFFIX = ('Pct', 'Per60', 'PerGame', 'Ratio', 'Average')


def _agg(data, pid, report, fields, ss):
    """fields summed over the seasons; rates and percentages averaged by games played"""
    out, n = {}, 0
    for s in ss:
        r = (data.get((report, s)) or {}).get(pid)
        if not r:
            continue
        w = r.get('gamesPlayed') or 0
        n += w
        for f in fields:
            v = r.get(f)
            if v is not None:
                out[f] = out.get(f, 0) + (v * w if f.endswith(RATE_SUFFIX) else v)
    for f in out:
        if f.endswith(RATE_SUFFIX):
            out[f] /= max(1, n)
    return out, n


def skater_edge(pid, ss):
    """NHL EDGE for a skater, from the season with the most games tracked (10 at least): top speed
    (mph), bursts over 20 mph and distance a game, hardest shot (mph), offensive / defensive zone time"""
    best = None
    for s in ss:
        try:
            d = nhl._get('%s/edge/skater-detail/%s/%s/2' % (nhl.API, pid, s), max_age=7 * 86400)
        except Exception:
            continue
        gp = ((d.get('player') or {}).get('gamesPlayed')) or 0
        if gp < 10:
            continue
        sp = d.get('skatingSpeed') or {}
        z = d.get('zoneTimeDetails') or {}
        e = {'mph': (sp.get('speedMax') or {}).get('imperial'),
             'bursts': ((sp.get('burstsOver20') or {}).get('value') or 0) / gp,
             'dist': ((d.get('totalDistanceSkated') or {}).get('imperial') or 0) / gp,
             'shotmph': (d.get('topShotSpeed') or {}).get('imperial'),
             'oz': z.get('offensiveZonePctg'), 'dz': z.get('defensiveZonePctg'), 'gp': gp, 'season': s}
        if best is None or gp > best['gp']:
            best = e
    return best


def goalie_edge(pid, ss):
    """NHL EDGE for a goalie: goals saved above the league average for the shots' locations (high danger,
    mid, long range), per 100 shots and per season; save % on high-danger shots"""
    gsax = shots = hd_s = hd_n = 0.0
    for s in ss:
        try:
            d = nhl._get('%s/edge/goalie-detail/%s/%s/2' % (nhl.API, pid, s), max_age=7 * 86400)
        except Exception:
            continue
        for x in d.get('shotLocationSummary') or []:
            if x.get('locationCode') == 'all':
                continue
            n = (x.get('saves') or 0) + (x.get('goalsAgainst') or 0)
            gsax += n * (1 - (x.get('savePctgLeagueAvg') or 0.9)) - (x.get('goalsAgainst') or 0)
            shots += n
            if x.get('locationCode') == 'high':
                hd_s += x.get('saves') or 0
                hd_n += n
    if not shots:
        return None
    return {'gsax100': 100 * gsax / shots, 'gsax_s': gsax / len(ss), 'hdsv': hd_s / hd_n if hd_n else None}


def _age(bd, season):
    if not bd:
        return 27
    y, m, _ = map(int, bd.split('-'))
    return int(season[4:]) - y - (1 if m >= 10 else 0)


def skater_features(data, pid, cur, prev, edge, ss=None):
    ss = ss or (prev, cur)
    sm, gp = _agg(data, pid, 'skater/summary', ('goals', 'assists', 'points', 'ppPoints', 'shots', 'plusMinus',
                                                'penaltyMinutes', 'timeOnIcePerGame', 'faceoffWinPct', 'shootingPct'), ss)
    if not gp:
        return None
    rt, _ = _agg(data, pid, 'skater/realtime', ('hits', 'blockedShots', 'takeaways', 'giveaways', 'totalShotAttempts'), ss)
    pn, _ = _agg(data, pid, 'skater/penalties', ('majorPenalties', 'minorPenalties', 'penaltiesDrawn'), ss)
    pp, _ = _agg(data, pid, 'skater/puckPossessions', ('satPct', 'offensiveZoneStartPct'), ss)
    bio = (data.get(('skater/bios', cur)) or {}).get(pid) or (data.get(('skater/bios', prev)) or {}).get(pid) or {}
    toi = (sm.get('timeOnIcePerGame') or 900) / 60.0
    per60 = lambda v: 60.0 * v / max(1.0, toi * gp)                     # noqa: E731
    e = edge or {}
    return {
        'g60': per60(sm.get('goals', 0)), 'a60': per60(sm.get('assists', 0)), 'p60': per60(sm.get('points', 0)),
        'pts_g': sm.get('points', 0) / gp, 'ppp_g': sm.get('ppPoints', 0) / gp, 'sog60': per60(sm.get('shots', 0)),
        'shpct': sm.get('shootingPct') or 0, 'att60': per60(rt.get('totalShotAttempts', 0)), 'toi': toi,
        'pm_g': sm.get('plusMinus', 0) / gp, 'hit60': per60(rt.get('hits', 0)), 'blk60': per60(rt.get('blockedShots', 0)),
        'tk60': per60(rt.get('takeaways', 0)), 'gv60': per60(rt.get('giveaways', 0)), 'pim_g': sm.get('penaltyMinutes', 0) / gp,
        'maj_g': pn.get('majorPenalties', 0) / gp, 'min_g': pn.get('minorPenalties', 0) / gp,
        'drawn_g': pn.get('penaltiesDrawn', 0) / gp, 'fo': sm.get('faceoffWinPct') or 0.45,
        'sat': pp.get('satPct') or 0.5, 'ozs': pp.get('offensiveZoneStartPct') or 0.5,
        'height': bio.get('height') or 73, 'weight': bio.get('weight') or 200, 'age': _age(bio.get('birthDate'), prev),
        'draft': math.log(bio.get('draftOverall') or 260), 'gp': min(1.0, gp / 120.0),
        'e_mph': e.get('mph'), 'e_bursts': e.get('bursts'), 'e_dist': e.get('dist'), 'e_shotmph': e.get('shotmph'),
        'e_oz': e.get('oz'), 'e_dz': e.get('dz'), '_games': gp,
    }


def goalie_features(data, pid, ss, edge):
    sm, gp = _agg(data, pid, 'goalie/summary', ('savePct', 'goalsAgainstAverage', 'gamesStarted', 'wins', 'shutouts'), ss)
    if not gp:
        return None
    ad, _ = _agg(data, pid, 'goalie/advanced', ('qualityStartsPct', 'shotsAgainstPer60', 'goalsForAverage'), ss)
    ev, _ = _agg(data, pid, 'goalie/savesByStrength', ('evSaves', 'evShotsAgainst'), ss)
    e = edge or {}
    return {'sv': sm.get('savePct') or .89, 'gaa': sm.get('goalsAgainstAverage') or 3.2,
            'gs': sm.get('gamesStarted', 0) / len(ss), 'win': sm.get('wins', 0) / gp,
            'qs': ad.get('qualityStartsPct') or .5, 'sa60': ad.get('shotsAgainstPer60') or 28,
            'gf': ad.get('goalsForAverage') or 3, 'gp': min(1.0, gp / 150.0), 'so': sm.get('shutouts', 0) / gp,
            'evsv': (ev['evSaves'] / ev['evShotsAgainst']) if ev.get('evShotsAgainst') else None,
            'gsax100': e.get('gsax100'), 'gsax_s': e.get('gsax_s'), 'hdsv': e.get('hdsv'), '_games': gp}


def group_of(position):
    """Hitz position (0 G, 1 C, 2 W, 3 D) -> model group"""
    return 'G' if position == 0 else ('D' if position == 3 else 'F')


def vector(f, grp, is_c=False):
    keys = G_FEATURES if grp == 'G' else SK_FEATURES
    v = [f.get(k) if f and f.get(k) is not None else np.nan for k in keys]
    if grp == 'F':
        v.append(1.0 if is_c else 0.0)
    return np.array(v, float)


# ------------------------------------------------------------------------------------------- EA
def _norm(s):
    return unicodedata.normalize('NFKD', s or '').encode('ascii', 'ignore').decode().lower().replace('.', '').replace('-', ' ').strip()


def ea_ratings():
    """EA SPORTS NHL's published player ratings (its ratings site lists the top ~360, all attributes):
    [{'name', 'goalie', 'ovr', 'st': {attribute: value}, 'team'}]"""
    out, page = [], 1
    while page < 30:
        html = nhl._get('https://www.ea.com/games/nhl/ratings?page=%d' % page, binary=True, max_age=86400).decode('utf-8', 'replace')
        m = re.search(r'<script id="__NEXT_DATA__"[^>]*>(.*?)</script>', html, re.S)
        rd = json.loads(m.group(1))['props']['pageProps'].get('ratingDetails') or {} if m else {}
        items = rd.get('items') or []
        for i in items:
            out.append({'name': '%s %s' % (i['firstName'], i['lastName']), 'goalie': (i.get('position') or {}).get('id') == 'Goalie',
                        'ovr': i['overallRating'], 'st': {k: v['value'] for k, v in (i.get('stats') or {}).items()},
                        'team': (i.get('team') or {}).get('label', '')})
        if not items or len(out) >= (rd.get('totalItems') or 0):
            break
        page += 1
    return out


def ea_by_nhl_id(data, ea):
    """EA's players matched to NHL ids by full name (one NHL player of the same kind with that name)"""
    by = {}
    for (rep, _), rows in data.items():
        if rep in ('skater/summary', 'goalie/summary'):
            for pid, r in rows.items():
                g = rep.startswith('goalie')
                key = (_norm(r.get('goalieFullName') if g else r.get('skaterFullName')), g)
                by.setdefault(key, set()).add(pid)
    out = {}
    for e in ea:
        ids = by.get((_norm(e['name']), e['goalie'])) or set()
        if len(ids) == 1:
            out[next(iter(ids))] = e
    return out


# ------------------------------------------------------------------------------------------- model
LAMBDAS = (1, 5, 20, 60)


def _ridge(Z, y, lam):
    A = Z.T @ Z + lam * np.diag([0.0] + [1.0] * (Z.shape[1] - 1))
    return np.linalg.solve(A, Z.T @ y)


def _spearman(a, b):
    return float(np.corrcoef(np.argsort(np.argsort(a)), np.argsort(np.argsort(b)))[0, 1])


def learn(log=print):
    """learn the model from EA's published ratings; returns it and writes data/rating_model.json"""
    cur, prev, prev2 = seasons()
    log('NHL seasons %s, %s, %s' % (prev2, prev, cur))
    data = league(cur, prev, prev2)
    ea = ea_ratings()
    matched = ea_by_nhl_id(data, ea)
    log('EA ratings: %d players, %d matched to NHL players' % (len(ea), len(matched)))
    pos = {}
    for (rep, _), rows in data.items():
        if rep == 'skater/summary':
            for pid, r in rows.items():
                pos[pid] = r.get('positionCode')

    def edge(pid):
        return goalie_edge(pid, (prev2, prev, cur)) if matched[pid]['goalie'] else skater_edge(pid, (prev, cur))
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        edges = dict(zip(list(matched), ex.map(edge, list(matched))))
    rows = {'F': [], 'D': [], 'G': []}
    for pid, e in matched.items():
        if e['goalie']:
            f = goalie_features(data, pid, (prev2, prev, cur), edges[pid])
            if f and f['_games'] >= 5:
                rows['G'].append((vector(f, 'G'), e))
        else:
            f = skater_features(data, pid, cur, prev, edges[pid])
            grp = 'D' if pos.get(pid) == 'D' else 'F'
            if f and f['_games'] >= 20:
                rows[grp].append((vector(f, grp, pos.get(pid) == 'C'), e))
    model = {'version': 1, 'learned': datetime.date.today().isoformat(), 'seasons': [prev2, prev, cur],
             'source': 'EA SPORTS NHL ratings site, %d players (%d matched)' % (len(ea), len(matched)), 'groups': {}}
    for grp, rs in rows.items():
        X = np.array([r[0] for r in rs])
        mu = np.nanmean(X, 0)
        X = np.where(np.isnan(X), mu, X)
        sd = X.std(0)
        sd[sd < 1e-9] = 1.0
        Z = np.c_[np.ones(len(X)), (X - mu) / sd]
        attrs = sorted({k for _, e in rs for k, v in e['st'].items() if v}) + ['ovr']
        targets = {}
        fold = np.arange(len(rs)) % 5
        for a in attrs:
            y = np.array([float(e['ovr'] if a == 'ovr' else e['st'].get(a) or 0) for _, e in rs])
            best = None
            for lam in LAMBDAS:
                pred = np.zeros(len(y))
                for k in range(5):
                    w = _ridge(Z[fold != k], y[fold != k], lam)
                    pred[fold == k] = Z[fold == k] @ w
                c = _spearman(pred, y) if y.std() > 0 else 0.0
                if best is None or c > best[0]:
                    best = (c, lam)
            w = _ridge(Z, y, best[1])
            targets[a] = {'w': [round(float(x), 5) for x in w], 'lam': best[1], 'cv': round(best[0], 3)}
        model['groups'][grp] = {'features': (G_FEATURES if grp == 'G' else SK_FEATURES + (['is_c'] if grp == 'F' else [])),
                                'mu': [round(float(x), 5) for x in mu], 'sd': [round(float(x), 5) for x in sd],
                                'n': len(rs), 'targets': targets}
        log('%s: %d players; how well stats predict EA (cross-validated): overall %.2f' % (grp, len(rs), targets['ovr']['cv']))
    os.makedirs(os.path.dirname(MODEL_PATH), exist_ok=True)
    with open(MODEL_PATH, 'w') as fh:
        json.dump(model, fh, indent=1)
    return model


def load_model():
    with open(MODEL_PATH) as fh:
        return json.load(fh)


def predict(model, grp, vec):
    """EA attributes estimated from a feature vector: {attribute: value}"""
    g = model['groups'][grp]
    mu, sd = np.array(g['mu']), np.array(g['sd'])
    x = np.where(np.isnan(vec), mu, vec)
    z = np.r_[1.0, (x - mu) / sd]
    return {a: float(z @ np.array(t['w'])) for a, t in g['targets'].items()}


# ------------------------------------------------------------------------------------------- Hitz
def scores(est, goalie, s):
    """EA-scale score behind each Hitz rating"""
    def mix(recipe):
        tot = sum(recipe.values()) or 1.0
        return sum(est.get(a, 0) * w for a, w in recipe.items()) / tot
    if goalie:
        out = {'goalie': mix(s['goalie'])}
        for k, r in s['goalie_recipes'].items():
            out['g_' + k] = mix(r)
        return out
    sk, sl = mix(s['skating']), mix(s['skill'])
    out = {'speed': (1 - 0.5 * s['speed_skill']) * sk + 0.5 * s['speed_skill'] * sl}
    for k, r in s['recipes'].items():
        out[k] = mix(r)
    return out


def _z(v, ref=slice(None)):
    """standardized by the reference players' mean and spread (ref: a mask; all, unless told)"""
    v = np.asarray(v, float)
    m, sd = v[ref].mean(), v[ref].std()
    return (v - m) / sd if sd > 1e-9 else v * 0.0


def _msqrt(c, inverse=False):
    w, v = np.linalg.eigh((c + c.T) / 2)
    w = np.maximum(w, 0.05)                         # a floor: never amplify a direction the data barely has
    return (v * (w ** (-0.5 if inverse else 0.5))) @ v.T


_TARGET = {}


def _shape(Z, T, fixed, ref=slice(None)):
    """give the columns of Z (standardized scores) the correlations T, keeping the `fixed` columns as they are
    (skaters: speed, shooting, passing keep their order, so a slow star keeps the speed his skill gives him).
    The others are rebuilt as what T says they share with the fixed ones, plus their own remaining character
    (whitened), scaled to what T leaves for it. Correlations are measured on the `ref` rows."""
    m, n = Z.shape[1], len(Z[ref])
    fx = list(fixed)
    oth = [i for i in range(m) if i not in fx]
    Y = Z[:, oth]
    if fx:
        X = Z[:, fx]
        Cx = np.corrcoef(X[ref].T) if len(fx) > 1 else np.eye(1)
        Cxi = np.linalg.inv(Cx + 1e-6 * np.eye(len(fx)))
        B = Cxi @ T[np.ix_(fx, oth)]
        E = Y - X @ (Cxi @ (X[ref].T @ Y[ref] / n))
        R = T[np.ix_(oth, oth)] - B.T @ Cx @ B
        base = X @ B
    else:
        E, R, base = Y, T, 0.0
    E = np.array([_z(c, ref) for c in E.T]).T            # correlations, so the whitening floor means the same
    Ew = E @ _msqrt(np.corrcoef(E[ref].T) if len(oth) > 1 else np.eye(1), inverse=True)
    out = Z.copy()
    out[:, oth] = base + Ew @ _msqrt(R)
    return np.array([_z(c, ref) for c in out.T]).T


def game_shape(game, pos, keys):
    """how the original game's ratings go together at a position (their correlations): the trade-offs a
    profile should keep (fast players less physical, ...)"""
    key = (id(game), pos, keys)
    if key not in _TARGET:
        ids = {i for t in game['teams'][:30] for i in t['roster']}
        rows = [[p[k] for k in keys] for p in game['players'] if p['id'] in ids and p['position'] == pos
                and not ('r63' in keys and p['r63'] == 0)]
        _TARGET[key] = np.corrcoef(np.array(rows, float).T) if len(rows) > 3 else np.eye(len(keys))
    return _TARGET[key]


def _reliability(model, recipe):
    """how well stats predict a goalie recipe (the model's cross-validated correlation, 0 when it is noise)"""
    t = model['groups']['G']['targets'] if model else {}
    tot = sum(recipe.values()) or 1.0
    return sum(w * max(0.0, t.get(a, {}).get('cv', 0.0)) for a, w in recipe.items()) / tot


def rate(entries, quant, s, game=None, model=None):
    """entries: dicts with 'position' and 'score' ({Hitz rating or 'goalie': EA-scale score}). Per position:
    1. each rating's score, standardized (goalies: the overall plus a lean toward that rating's attributes);
    2. the profile is given the original game's shape: the scores are decorrelated, then correlated as the
       game's ratings are (so a fast player tends to be less physical, as in the game), by s['shape'];
    3. each rating is ranked and placed on the original game's spread at that rank; s['character'] widens
       the range used (1: the game's own lowest to highest).
    The scale is set by the reference players (those with 'ref', the lineups' own; all when none has it): the
    others are placed among them, so who else is on a roster changes nobody's ratings."""
    model = model or load_model()
    ch = float(s.get('character', 1.0))
    lo, hi = (0.05 * (1 - ch), 1 - 0.03 * (1 - ch)) if ch < 1 else (0.0, 1.0)
    stretch = 1.0 + 0.5 * max(0.0, ch - 1)
    by = {}
    for e in entries:
        by.setdefault(e['position'], []).append(e)
    for pos, es in by.items():
        goalie = pos == 0
        keys = HITZ_GOALIE if goalie else SHAPED
        ref = np.array([e.get('ref', True) for e in es])
        if not ref.any():
            ref[:] = True
        if goalie:
            base = _z([e['score']['goalie'] for e in es], ref)
            var = float(s.get('goalie_variety', 1.0))
            cols = []
            for k in keys:
                rel = _reliability(model, s['goalie_recipes'].get(k, {}))
                att = _z([e['score'].get('g_' + k, 0) for e in es], ref)
                att = _z(att - (att[ref] @ base[ref]) / ref.sum() * base, ref)    # only what the overall doesn't already say
                cols.append(base + var * (0.5 + rel) * att)
            Z = np.array(cols).T
        else:
            Z = np.array([_z([e['score'][k] for e in es], ref) for k in keys]).T
        Z = np.array([_z(c, ref) for c in Z.T]).T if len(es) > 1 else Z
        a = float(s.get('shape', 1.0))
        if game is not None and a > 0 and ref.sum() > len(keys):
            T = game_shape(game, pos, keys)
            if goalie:
                Z = (1 - a) * Z + a * _shape(Z, T, [], ref)
            else:
                # 1. shooting and passing: part of the way to the game's (looser) links with speed; speed itself
                #    keeps its order, so a slow star isn't made slower for scoring a lot
                fx = [keys.index(k) for k in SKILL]
                b = a * float(s.get('shape_skill', 0.7))
                Zs = (1 - b) * Z[:, fx] + b * _shape(Z[:, fx], T[np.ix_(fx, fx)], [0], ref)
                Z[:, fx] = np.array([_z(c, ref) for c in Zs.T]).T
                # 2. the physical side: part of the way to the game's links with those three
                oth = [i for i in range(len(keys)) if i not in fx]
                c = a * float(s.get('shape_physical', 0.75))
                if pos == 3:        # defencemen: the stats tie their speed and physical play harder than the
                    c = a * float(s.get('shape_physical_d', 1.0))   # game does: they take the game's links fully
                cs = np.array([a if keys[i] == 'r63' else c for i in oth])   # r63: unknown, so wholly the game's
                Zp = (1 - cs) * Z[:, oth] + cs * _shape(Z, T, fx, ref)[:, oth]
                Z[:, oth] = np.array([_z(col, ref) for col in Zp.T]).T
        cols = {k: Z[:, i] for i, k in enumerate(keys)}
        n = max(1, int(ref.sum()) - 1)
        own = np.nonzero(ref)[0]
        for k, col in cols.items():
            vals = quant.get((pos, k))
            med = vals[len(vals) // 2] if vals else 50
            lean = 0.0
            if not goalie and k in ('checking', 'toughness'):
                lean = min(0.8, float(s.get('hits', 0.0)) + (float(s.get('physical_d', 0.25)) if pos == 3 else 0.0))
            line = own[np.argsort(col[own], kind='stable')]
            ranks = [(r, i) for r, i in enumerate(line)]
            # the others: between the two reference players around him, no further than the last of them
            ranks += [(min(n, max(0.0, np.searchsorted(col[line], col[i]) - 0.5)), i) for i in np.nonzero(~ref)[0]]
            for r, i in ranks:
                v = nhl._at(vals, lo + (hi - lo) * (r / n) ** (1 - lean))
                es[i]['ratings'][k] = int(round(min(99, max(25, med + stretch * (v - med))))) if stretch != 1 else v
        name = {0: 'goalies', 1: 'centres', 2: 'wingers', 3: 'defencemen'}[pos]
        for place, e in enumerate(sorted(es, key=lambda e: -e['est'].get('ovr', 0))):
            e['rank'] = '%d of %d %s' % (place + 1, len(es), name)


def spread_teams(lineups, base, factor, rosters=None):
    """stretch (or pull together) the teams' overalls so their spread is the original game's x factor;
    each player moves with his team, keeping his profile (`rosters`: {team: everyone on it}, who all move)"""
    _, m0, sd0 = nhl._game_team_stats(base)
    teams = [es for es in lineups.values() if es]
    move = [(rosters or lineups)[ab] for ab, es in lineups.items() if es]

    def team_ovr(es):
        return sum(nhl.game_ovr(dict(e['ratings'], position=e['position'])) for e in es) / len(es)
    ovr = [team_ovr(es) for es in teams]
    m = sum(ovr) / len(ovr)
    sd = (sum((x - m) ** 2 for x in ovr) / len(ovr)) ** 0.5 or 1.0
    if factor is None:                  # the rule is off: teams as their players make them
        return sd, sd
    k = sd0 * factor / sd
    # and no team further from the middle than the original game's best and worst (x factor)
    P = {p['id']: p for p in base['players']}
    g = [sum(nhl.game_ovr(P[i]) for i in t['roster'] if i in P) / max(1, sum(1 for i in t['roster'] if i in P))
         for t in base['teams'][:30]]
    lo, hi = m - factor * (m0 - min(g)), m + factor * (max(g) - m0)
    for es, o in zip(move, ovr):
        delta = min(hi, max(lo, m + (o - m) * k)) - o
        if abs(delta) < 0.3:
            continue
        for e in es:
            p = dict(e['ratings'], position=e['position'])
            nhl._shift_to(p, nhl.game_ovr(p) + delta)
            e['ratings'].update({x: p[x] for x in nhl.RATING_KEYS})
    return sd, sd0 * factor


def _add_size(entries, w):
    """big players hit harder and fall less: height and weight added to the scores behind checking and toughness"""
    for pos in (1, 2, 3):
        es = [e for e in entries if e['position'] == pos]
        if len(es) < 2:
            continue
        ref = np.array([e['ref'] for e in es])
        size = 0.7 * _z([e['weight'] for e in es], ref) + 0.3 * _z([e['height'] for e in es], ref)
        for k in ('checking', 'toughness'):
            sd = np.std([e['score'][k] for e in es if e['ref']])
            for e, z in zip(es, size):
                e['score'][k] += w * sd * z


def rate_all(entries, lineups, quant, game, s, rosters=None):
    """the fast part of an import: EA-scale scores -> Hitz ratings -> the teams' spread. `lineups` set the scale;
    `entries` (and `rosters`, by team) may hold more players, rated on it. Returns the spread of team overalls
    (raw) before and after the team dial."""
    dressed = {id(e) for es in lineups.values() for e in es}
    for e in entries:
        e['ref'] = id(e) in dressed
        e['ratings'] = {}
        e['score'] = scores(e['est'], e['position'] == 0, s)
    if s.get('size'):
        _add_size(entries, float(s['size']))
    rate(entries, quant, s, game)
    out = spread_teams(lineups, game, s['team_spread'], rosters)
    for _ in range(2):                  # the range limit pulls the spread in: stretch again toward the target
        spread_teams(lineups, game, s['team_spread'], rosters)
    if float(s.get('character', 1.0)) <= 1:
        # the team step can push the best past anything the original game has: keep its range per rating,
        # and no overall above the game's best at the position
        best = {}
        for pos, ovrs in nhl._game_team_stats(game)[0].items():
            best[pos] = ovrs[-1]
        for e in entries:
            for k, v in e['ratings'].items():
                q = quant.get((e['position'], k))
                if q:
                    e['ratings'][k] = min(q[-1], max(q[0], v))
            p = dict(e['ratings'], position=e['position'])
            if nhl.game_ovr(p) > best.get(e['position'], 999):
                nhl._shift_to(p, best[e['position']])
                e['ratings'].update({x: p[x] for x in nhl.RATING_KEYS})
    return out


def shown_ovr(e):
    return nhl.shown(nhl.game_ovr(dict(e['ratings'], position=e['position'])))


def ea_view(entries, ea):
    """how our overalls compare with EA's: at each position, EA's order given our values (the best by EA gets
    our best overall among the EA-rated, and so on), so the gap is in the game's own points.
    {nhl_id: what EA's order would give}, {'corr', 'gap', 'within3', 'n'} for skaters and goalies"""
    view, stats = {}, {}
    for lab, keep in (('skaters', lambda e: e['position'] != 0), ('goalies', lambda e: e['position'] == 0)):
        diffs, ours_all, ea_all = [], [], []
        for pos in ((1, 2, 3) if lab == 'skaters' else (0,)):
            es = [e for e in entries if e['position'] == pos and e['nhl_id'] in ea]
            ours = sorted((shown_ovr(e) for e in es), reverse=True)
            for v, e in zip(ours, sorted(es, key=lambda e: -ea[e['nhl_id']])):
                view[e['nhl_id']] = v
                diffs.append(shown_ovr(e) - v)
                ours_all.append(shown_ovr(e))
                ea_all.append(ea[e['nhl_id']])
        if len(ours_all) > 2:
            stats[lab] = {'corr': round(_spearman(np.array(ours_all), np.array(ea_all)), 2),
                          'gap': round(float(np.mean(np.abs(diffs))), 1),
                          'within3': round(100 * float(np.mean(np.abs(np.array(diffs)) <= 3))), 'n': len(diffs)}
    return view, stats


if __name__ == '__main__':
    # python scripts/modstudio/ratings.py learn   -- re-learn data/rating_model.json from EA's ratings site
    import sys
    if sys.argv[1:] == ['learn']:
        learn()
    else:
        print(__doc__)
