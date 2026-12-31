"""Hitz Mod Studio: who dresses in the NHL import -- the lineup rules, the modder's own picks, and the
whole league as the NHL Rosters page shows it (docs/NHL_IMPORT.md "Lineups").

A Hitz team is 11 players: 2 goalies, 9 skaters. NHL rosters hold about 25, so something has to choose. Skill
decides first (points and ice time over two seasons, nhl.lineup_value); then two rules make room for the physical game
Hitz is about:
  grit         adds to a skater's value for his hitting and fighting (0: skill only; 1: a top hitter gains
               about what separates a first-liner from a depth player). Nobody loses value for being soft.
  heavy_spots  each team dresses at least this many real hitters or fighters, if it has them. The original game
               does: 27 of its 30 NHL teams dress one (1.1 on average).
A team the modder changed by hand (settings 'picks': {team: [the 11's NHL ids]}) keeps that lineup, whatever the rules.

Every rostered player is rated, dressed or not, on one scale: the one the rules' own lineups set. A pick
therefore never changes anybody's ratings, and a player off the bench plays exactly as the page showed him.
"""
import nhl
import ratings

GOALIES, SKATERS = nhl.LINEUP['G'], nhl.LINEUP['skaters']
MIN_D, MIN_C = nhl.LINEUP['min_D'], nhl.LINEUP['min_C']
MOST_D = 4                      # the most any of the game's own NHL teams dresses
HEAVY = 1.0                     # a "real hitter or fighter": this far above his position's average (standard deviations)
# how physical a player is, from the model's EA attributes (what his hits, fights, penalties and size say)
PHYSICAL = {'bodyChecking': .45, 'fightingSkill': .30, 'strength': .15, 'aggression': .10}
GRIT_FROM = 0.5                 # a slightly physical player gains nothing: no star makes way for a hair more hitting
GRIT_FULL = 1.5                 # grit 1: one deviation of physical play is worth this many of skill


def measure(players, s):
    """each player's value for the lineup: 'value' (skill), 'phys' (deviations above the average skater of his
    group, held back for few games), 'score' (both, by the grit dial)"""
    full = max(1.0, float(s['trust_games']))
    for e in players:
        e['value'], e['phys'] = nhl.lineup_value(e, full), 0.0
        if e['form']:                                   # this season's numbers alone, as far as the form dial says
            e['value'] += e['form'] * (nhl.lineup_value(dict(e, st=e['st1']), full / 2) - e['value'])
        e['score'] = e['value']
    for grp in 'FD':
        es = [e for e in players if ratings.group_of(e['position']) == grp]
        known = [e for e in es if e.get('f') and e['f']['_games'] >= 20]
        if len(known) < 3:
            continue

        def raw(e):
            return sum(e['est'].get(k, 0) * w for k, w in PHYSICAL.items())
        m, sd = _mean_sd([raw(e) for e in known])
        _, sv = _mean_sd([e['value'] for e in known])
        for e in es:
            e['phys'] = min(1.0, e['st']['gp'] / full) * (raw(e) - m) / sd if e.get('f') else 0.0
            e['score'] = e['value'] + float(s['grit']) * GRIT_FULL * sv * min(3.0, max(0.0, e['phys'] - GRIT_FROM))


def _mean_sd(v):
    m = sum(v) / len(v)
    return m, (sum((x - m) ** 2 for x in v) / len(v)) ** 0.5 or 1.0


def pick_lineup(es, s, picks=()):
    """one team's lineup from its roster: (the 11, skaters first, best first; {NHL id: why}). Why: 'pick' (the modder's
    own lineup), 'position' (a centre or defenceman the lineup needs), 'merit' (value), 'heavy' (a hitter's place).
    `picks`: the modder's 11 (NHL ids); a place they leave open (a player traded away since) goes by the rules."""
    want, why, pick = set(picks), {}, []

    def best(pool):
        return sorted(pool, key=lambda e: e['score'], reverse=True)

    def take(e, reason):
        pick.append(e)
        why[e['nhl_id']] = reason
    pool = best(e for e in es if e['position'] == 0)
    for e in [e for e in pool if e['nhl_id'] in want] + [e for e in pool if e['nhl_id'] not in want]:
        if len(pick) < GOALIES:
            take(e, 'pick' if e['nhl_id'] in want else 'merit')
    goalies, pick = pick, []

    skaters = best(e for e in es if e['position'] != 0)
    for e in skaters:
        if e['nhl_id'] in want and len(pick) < SKATERS:
            take(e, 'pick')
    free = [e for e in skaters if e['nhl_id'] not in want]

    def count(pos):
        return sum(1 for e in pick if e['position'] == pos)
    for pos, need in ((3, MIN_D), (1, MIN_C)):
        for e in [e for e in free if e['position'] == pos]:
            if count(pos) < need and len(pick) < SKATERS:
                take(e, 'merit' if skaters.index(e) < SKATERS else 'position')
    for cap in (max(MIN_D, min(MOST_D, int(s['max_D']))), SKATERS):     # (the second round only fills a short roster)
        for e in free:
            if len(pick) < SKATERS and e not in pick and not (e['position'] == 3 and count(3) >= cap):
                take(e, 'merit')

    heavies = [] if want else sorted((e for e in free if e['phys'] >= HEAVY and e not in pick), key=lambda e: -e['phys'])
    for e in heavies:
        if sum(1 for x in pick if x['phys'] >= HEAVY) >= int(s['heavy_spots']):
            break
        # the lowest-valued skater makes way: never another hitter, or a position's last needed man; a hitter on
        # defence may be the team's fourth defenceman

        def spare(x):
            d = count(3) + (e['position'] == 3) - (x['position'] == 3)
            c = count(1) + (e['position'] == 1) - (x['position'] == 1)
            return x['phys'] < HEAVY and MIN_D <= d <= MOST_D and c >= MIN_C
        out = [x for x in best(pick) if spare(x)]
        if out:
            pick.remove(out[-1])
            del why[out[-1]['nhl_id']]
            take(e, 'heavy')
    return best(pick) + best(goalies), why


def resolve(ctx, settings):
    """a fetched import (nhl.import_prepare) with these settings: every rostered player rated, and the lineups.
    Works on copies, so requests don't disturb each other. {'s', 'teams' (whole rosters), 'lineups', 'why', 'sd'}"""
    s = ratings.effective(settings)
    teams = {ab: [dict(e, ratings={}) for e in es] for ab, es in ctx['rosters'].items()}
    players = [e for es in teams.values() for e in es]
    for e in players:                                   # form: the EA estimate leans to this season's alone (20 games: in full)
        e['form'] = float(s['form']) * min(1.0, e['st1']['gp'] / 20.0) if e.get('est1') else 0.0
        if e['form']:
            e['est'] = {k: v + e['form'] * (e['est1'][k] - v) for k, v in e['est'].items()}
    measure(players, s)
    ref, lineups, why = {}, {}, {}
    for ab, es in teams.items():
        ref[ab], w = pick_lineup(es, s)
        mine = s['picks'].get(ab)
        lineups[ab], why[ab] = pick_lineup(es, s, mine) if mine else (ref[ab], w)
    sd = ratings.rate_all(players, ref, ctx['quant'], ctx['game'], s, teams)
    return {'s': s, 'teams': teams, 'lineups': lineups, 'why': why, 'sd': sd}


# ------------------------------------------------------------------------------------------- the page
def fetched(ctx):
    """what the page needs once per fetch: every rostered player's own details, by NHL id"""
    out = {}
    for ab, es in ctx['rosters'].items():
        for e in es:
            out[e['nhl_id']] = {'id': e['nhl_id'], 'team': ab, 'first': e['first'], 'last': e['last'], 'number': e['number'],
                                'position': e['position'], 'shoots': e['shoots'], 'height': e['height'], 'weight': e['weight'],
                                'age': e['age'], 'headshot': e['headshot'], 'lines': e['lines'], 'edge': e.get('edge'),
                                'no_games': not e.get('f'), 'ea': ctx['ea'].get(e['nhl_id']), 'ea_est': round(e['est'].get('ovr', 0))}
    return {'players': out, 'teams': {ab: {'slot': nhl.SLOT_OF[ab], 'name': ' '.join(ctx['names'].get(ab, (ab, '')))} for ab in nhl.TEAMS},
            'seasons': [ctx['cur'], ctx['prev']], 'fetched': ctx.get('fetched')}


RATED = ('speed', 'shooting', 'passing', 'checking', 'toughness', 'r78')


def view(ctx, settings):
    """the league with these settings, as the page shows it: per player his ratings and overall (the game's
    shown points), whether he dresses and why; per team its overall; the league's comparison with EA"""
    r = resolve(ctx, settings)
    players, teams = {}, {}
    for ab, es in r['teams'].items():
        why = r['why'][ab]
        for e in es:
            players[e['nhl_id']] = {'r': [nhl.shown(e['ratings'][k]) for k in RATED], 'ovr': ratings.shown_ovr(e),
                                    'why': why.get(e['nhl_id']), 'rank': e.get('rank'),
                                    'phys': round(e['phys'], 2), 'heavy': e['phys'] >= HEAVY}
        line = r['lineups'][ab]
        teams[ab] = {'ovr': round(sum(ratings.shown_ovr(e) for e in line) / max(1, len(line)), 1),
                     'line': [e['nhl_id'] for e in line], 'heavy': sum(1 for e in line if e['phys'] >= HEAVY)}
    dressed = [e for es in r['lineups'].values() for e in es]
    _, ea = ratings.ea_view(dressed, ctx['ea'])
    _, sd = _mean_sd([t['ovr'] for t in teams.values()])
    return {'players': players, 'teams': teams, 'ea': ea, 'sd': round(sd, 1)}
