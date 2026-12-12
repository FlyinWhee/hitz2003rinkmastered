"""Hitz Mod Studio: players and lineups from another roster mod.

The source is a GameCube mod (its zip or extracted folder: FE/players.db, teams.db, rosters.db, lines.db)
or another mod of this game. What it decided is kept: which NHL team each of its team slots holds, the 11
players on it, their positions, their starters and every rating. Each player is then matched to today's
NHL (current rosters first, then the NHL's player search) for what a roster mod cannot carry: the NHL.com
portrait, the name as the NHL spells it, his number, handedness, height and weight. Teams take their NHL
names, abbreviations and arenas, in the slots the NHL import uses (Vegas and Seattle in their own slots).
Teams the source does not have stay as the mod has them.
"""
import concurrent.futures
import json
import os
import re
import sys
import urllib.parse

import hitzdata
import nhl

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
SEARCH = 'https://search.d3.nhle.com/api/v1/search/player?culture=en-us&limit=20&q=%s'
NICK = [('alex', 'alexander', 'alexandre', 'aleksander', 'sasha'), ('matt', 'matthew', 'mathew', 'matthias'),
        ('mike', 'michael'), ('mitch', 'mitchell'), ('nick', 'nicholas', 'nicolas', 'nikolai', 'nikolaj'),
        ('josh', 'joshua'), ('zach', 'zachary', 'zack', 'zac'), ('will', 'william', 'bill', 'billy'),
        ('jake', 'jacob', 'jakob'), ('sam', 'samuel'), ('tony', 'anthony'), ('chris', 'christopher'),
        ('dan', 'daniel', 'danny'), ('tom', 'thomas', 'tommy'), ('jon', 'jonathan', 'jonny'),
        ('ben', 'benjamin'), ('pat', 'patrick'), ('fred', 'frederick', 'frederik', 'freddie'),
        ('vince', 'vincent'), ('joe', 'joseph', 'joey'), ('jt', 'jt'), ('cam', 'cameron'), ('max', 'maxim', 'maxime'),
        ('dave', 'david'), ('ed', 'edward', 'eddie'), ('jim', 'james', 'jimmy'), ('rob', 'robert', 'bobby', 'bob'),
        ('evgeny', 'evgenii', 'yevgeni'), ('ilya', 'ilia'), ('artemi', 'artemiy')]
_NICK = {n: i for i, grp in enumerate(NICK) for n in grp}


def _norm(s):
    return re.sub('[^a-z]', '', nhl.ascii_text(s or '', 99).lower())


def _first_ok(a, b):
    """two first names for the same person: equal, one the start of the other (a cut-off name), the same
    nickname group, or the same initial when one is only an initial"""
    a0, b0 = a or '', b or ''
    a, b = _norm(a), _norm(b)
    if not a or not b:
        return True
    if a == b or a.startswith(b) or b.startswith(a):
        return True
    if a in _NICK and _NICK.get(a) == _NICK.get(b):
        return True
    ia, ib = (''.join(w[:1] for w in re.split('[- ]+', x.lower()) if w) for x in (a0, b0))
    if (len(ia) > 1 and _norm(ia) == b) or (len(ib) > 1 and _norm(ib) == a):     # John-Jason / JJ
        return True
    return (len(a) == 1 or len(b) == 1) and a[0] == b[0]


def read_source(source):
    """the source mod, decoded: a GameCube mod's zip or folder (converted), or the name of a mod of this game"""
    source = (source or '').strip().strip('"')
    if source and os.sep not in source and '/' not in source and os.path.isdir(os.path.join(hitzdata.MODS, source)):
        return hitzdata.decode(hitzdata.read_files(source)), source
    import gc_import
    found = gc_import.find_root_files(source)
    if 'players.db' not in found:
        raise ValueError('no FE/players.db in %s' % source)
    base = hitzdata.read_files(None)
    files = dict(base)
    for name in hitzdata.FILES:
        if name in found and len(found[name]) == len(base[name]):
            files[name] = bytearray(gc_import.convert(name, found[name]) if name in gc_import.SWAP16 else found[name])
    return hitzdata.decode(files), os.path.basename(source.rstrip('\\/'))


def _nhl_rosters():
    """today's NHL players, {nhl team: [player]}, in the NHL import's own shape"""
    def roster(ab):
        return ab, nhl._get('%s/roster/%s/current' % (nhl.API, ab))
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        rosters = dict(ex.map(roster, nhl.TEAMS))
    out = {}
    for ab, ro in rosters.items():
        for group in ('forwards', 'defensemen', 'goalies'):
            for p in ro.get(group, []):
                out.setdefault(ab, []).append(_person(p, ab))
    return out


def _person(p, ab):
    """an NHL player record (roster or landing page) -> what we take from it"""
    def name(v):
        return v.get('default', '') if isinstance(v, dict) else (v or '')
    return {'nhl_id': int(p.get('id') or p.get('playerId')), 'team': ab, 'headshot': p.get('headshot', ''),
            'first': nhl.ascii_text(name(p.get('firstName'))), 'last': nhl.ascii_text(name(p.get('lastName'))),
            'number': p.get('sweaterNumber') or 0, 'pos': nhl.POS.get(p.get('positionCode') or p.get('position'), 2),
            'shoots': 1 if p.get('shootsCatches') == 'R' else 0,
            'height': p.get('heightInInches') or 72, 'height_cm': p.get('heightInCentimeters') or 183,
            'weight': min(255, p.get('weightInPounds') or 200), 'weight_kg': min(255, p.get('weightInKilograms') or 91)}


def _search(first, last, goalie):
    """a player on no NHL roster today (a free agent, in the minors, retired): the NHL's player search,
    then his page for the portrait and the rest"""
    try:
        hits = nhl._get(SEARCH % urllib.parse.quote('%s %s' % (first, last)), max_age=7 * 24 * 3600)
    except Exception:
        return None
    ok = [h for h in hits if _norm(h.get('name', '').split(' ', 1)[-1]) == _norm(last)
          and _first_ok(first, h.get('name', '').split(' ', 1)[0])
          and (h.get('positionCode') == 'G') == goalie]
    if not ok:
        return None
    ok.sort(key=lambda h: (not h.get('active'), -(int(h.get('lastSeasonId') or 0))))
    try:
        page = nhl._get('%s/player/%s/landing' % (nhl.API, ok[0]['playerId']), max_age=7 * 24 * 3600)
    except Exception:
        return None
    page.setdefault('id', ok[0]['playerId'])
    return _person(page, ok[0].get('teamAbbrev') or '')


def _match(p, pool, prefer):
    """the NHL player a source player is: last name and position kind equal, first names compatible;
    on the NHL team `prefer` if several"""
    goalie = p['position'] == 0
    c = [q for q in pool if _norm(q['last']) == _norm(p['last']) and (q['pos'] == 0) == goalie
         and _first_ok(p['first'], q['first'])]
    if len(c) > 1:
        c = [q for q in c if q['team'] == prefer] or c
        exact = [q for q in c if _norm(q['first']) == _norm(p['first'])]
        c = exact or c
    return c[0] if c else None


def prepare(mod, source, log=print):
    """the import, staged on top of the mod: {'staged', 'diff', 'notes', 'teams': review}"""
    src, label = read_source(source)
    base = hitzdata.decode(hitzdata.read_files(mod))
    standings = nhl._get(nhl.API + '/standings/now')
    names = nhl._team_names(standings)
    rosters = _nhl_rosters()
    pool = [q for qs in rosters.values() for q in qs]
    by_src = {p['id']: p for p in src['players']}

    # which NHL team each source slot holds: the current team most of its players are on
    found = {}
    for t in src['teams']:
        ps = [by_src[i] for i in t['roster'] if i in by_src]
        if not ps:
            continue
        votes = {}
        for p in ps:
            q = _match(p, pool, None)
            if q:
                votes[q['team']] = votes.get(q['team'], 0) + 1
        if not votes:
            continue
        ab, n = max(votes.items(), key=lambda kv: (kv[1], kv[0] == t['abbr']))
        if n >= 3 and (ab not in found or n > found[ab][1]):
            found[ab] = (t, n)

    # each found team's 11 players, matched; the unmatched looked up once each, in parallel
    plan = {}
    for ab, (t, _) in found.items():
        ps = [by_src[i] for i in t['roster'] if i in by_src]
        plan[ab] = [(p, _match(p, pool, ab)) for p in ps]
    missing = {(p['first'], p['last'], p['position'] == 0) for rows in plan.values() for p, q in rows if not q}
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        looked = dict(zip(missing, ex.map(lambda k: _search(*k), missing)))
    for ab, rows in plan.items():
        plan[ab] = [(p, q or looked.get((p['first'], p['last'], p['position'] == 0))) for p, q in rows]

    staged = json.loads(json.dumps(base))
    players, teams = staged['players'], staged['teams']
    tmpl = {}                                          # bytes no roster mod gives here (appearance / style)
    for p in base['players']:
        tmpl.setdefault(p['position'], []).append(p['index'])
    next_index, next_id = len(players), max(nhl.FIRST_NEW_ID, max(p['id'] for p in players) + 1)
    added_before = {}                                  # a re-import updates these (same names: in order)
    for p in players:
        if p['id'] >= nhl.FIRST_NEW_ID:
            added_before.setdefault((p['first'], p['last']), []).append(p)
    review, counts = [], {'nhl': 0, 'other': 0, 'none': 0}
    for ab in nhl.TEAMS:
        if ab not in plan:
            continue
        t_src = found[ab][0]
        ids, rows, new_of = [], [], {}
        for sp, q in plan[ab]:
            first, last = (q['first'], q['last']) if q else (sp['first'], sp['last'])
            same = added_before.get((first, last))
            old = same.pop(0) if same else None
            pool_t = tmpl.get(sp['position']) or [0]
            p = {'index': old['index'] if old else next_index, 'id': old['id'] if old else next_id,
                 'template': pool_t[(q['nhl_id'] if q else sp['id']) % len(pool_t)],
                 'first': first, 'last': last, 'initial': (first[:1] + '.') if first else '',
                 'number': sp['number'], 'position': sp['position'], 'shoots': sp['shoots'],
                 'height': sp['height'], 'height_cm': sp['height_cm'], 'weight': sp['weight'], 'weight_kg': sp['weight_kg'],
                 'basis': 'ratings from %s' % label}
            for k in nhl.RATING_KEYS:
                p[k] = sp[k]
            if q:
                p.update({k: q[k] for k in ('number', 'shoots', 'height', 'height_cm', 'weight', 'weight_kg')})
                p.update({'nhl_id': q['nhl_id'], 'headshot': q['headshot'], 'nhl_team': q['team']})
                if not p['number']:
                    p['number'] = sp['number']
            how = 'none' if not q else 'nhl' if q['team'] == ab else 'other'
            counts[how] += 1
            if old:
                players[p['index']] = p
            else:
                players.append(p)
                next_index += 1
                next_id += 1
            new_of[sp['id']] = p['id']
            ids.append(p['id'])
            rows.append({'id': p['id'], 'first': first, 'last': last, 'name': '%s %s' % (first, last), 'src': '%s %s' % (sp['first'], sp['last']),
                         'match': how, 'now': q['team'] if q else '', 'position': p['position'],
                         'number': p['number'], 'ovr': round(nhl.shown(hitzdata.overall(p))),
                         'headshot': bool(q and q['headshot'])})
        by_id = {p['id']: p for p in players}
        line = [new_of.get(v) if v is not None else None for v in (t_src.get('line') or [])]
        line = (line + [None] * hitzdata.LINE_SLOTS)[:hitzdata.LINE_SLOTS]
        t = teams[nhl.SLOT_OF[ab]]
        t['roster'] = ids
        goalies, skaters = hitzdata.dressed(t, by_id)      # the source's starters, where they still dress
        ok = [{p['id'] for p in skaters}] * (hitzdata.LINE_SLOTS - 1) + [{p['id'] for p in goalies}]
        line = [v if v in ok[k] else None for k, v in enumerate(line)]
        nhl.apply_team(t, ab, ids, names, by_id, line)
        review.append({'abbr': ab, 'slot': nhl.SLOT_OF[ab], 'from': '%s %s' % (t_src['city'], t_src['name'].rstrip('\xae\x99')),
                       'name': '%s %s' % (t['city'], t['name'].rstrip('\xae\x99')), 'players': rows,
                       'ovr': round(sum(r['ovr'] for r in rows) / max(1, len(rows)))})
    absent = [ab for ab in nhl.TEAMS if ab not in plan]
    notes = ['%d NHL teams found in %s, %d players: ratings, positions and lineups as the mod has them.'
             % (len(plan), label, sum(counts.values())),
             'Matched to today\'s NHL: %d on that team now, %d elsewhere (traded, in the minors or retired: found by the '
             'NHL\'s player search), %d not found (they keep the mod\'s own details and no portrait).'
             % (counts['nhl'], counts['other'], counts['none']),
             'From the NHL: the portrait, the name\'s spelling, number, handedness, height and weight; the team\'s name, '
             'abbreviation and arena.']
    if absent:
        notes.append('Not in %s, left as this mod has them: %s.' % (label, ', '.join(absent)))
    return {'staged': staged, 'diff': hitzdata.diff(base, staged), 'notes': notes, 'teams': review, 'label': label}
