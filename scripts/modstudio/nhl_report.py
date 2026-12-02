"""The NHL import, as a readable report: what each team's lineup would be and why.

    python scripts/modstudio/nhl_report.py MTL EDM          (teams by NHL abbreviation; none = all)
        [--balance 1.0] [--league]                          (--league: team table and top players)

Prints Markdown tables: each player's NHL lines (this season and last), NHL EDGE percentiles, his
rank in the league at his position, the ratings the import derives (as the game shows them), the
game's overall and the EA SPORTS NHL 27 overall for reference. Nothing is written: this is the same
deterministic import the Studio runs, for tuning it.
"""
import argparse
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import nhl  # noqa: E402

POS = 'GCWD'


def line(l, goalie):
    if not l:
        return '-'
    if goalie:
        return '%d GP %d GS .%03d %.2f' % (l['gp'], l['gs'], round((l['sv'] or 0) * 1000), l['gaa'] or 0)
    return '%d GP %d-%d-%d %+d, %d hits %d blk, %s' % (l['gp'], l['g'], l['a'], l['p'], l['pm'], l['hits'], l['blk'], l['toi'])


def edge(e):
    if not e:
        return '-'
    pct = lambda k: '%d' % round(100 * e[k]) if e.get(k) is not None else '?'   # noqa: E731
    return 'spd %s / shot %s' % (pct('speed'), pct('shot'))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('teams', nargs='*')
    ap.add_argument('--balance', type=float, default=1.0)
    ap.add_argument('--league', action='store_true')
    a = ap.parse_args()
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    res = nhl.import_current(None, log=lambda *x: None, balance=a.balance)
    st = res['staged']
    P = {p['id']: p for p in st['players']}
    teams = [st['teams'][s] for s in nhl.nhl_slots(st['teams'])]
    sh = nhl.shown
    if a.league:
        rows = sorted(((t['abbr'], statistics.mean(sh(nhl.game_ovr(P[i])) for i in t['roster'])) for t in teams),
                      key=lambda x: -x[1])
        how = {t['abbr']: t.get('how', '') for t in teams}
        print('| Team | OVR | Results |\n|---|---|---|')
        for ab, v in rows:
            print('| %s | %.1f | %s |' % (ab, v, how.get(ab, '')))
        top = sorted((P[i] for t in teams for i in t['roster'] if P[i]['position']), key=lambda p: -nhl.game_ovr(p))[:20]
        print('\nTop skaters: ' + ', '.join('%s %s %d (%s)' % (p['last'], p['nhl_team'], sh(nhl.game_ovr(p)), p.get('ref_ovr') or '-')
                                           for p in top))
    want = [x.upper() for x in a.teams] or ([] if a.league else [t['abbr'] for t in teams])
    for t in teams:
        if t['abbr'] not in want:
            continue
        ps = [P[i] for i in t['roster']]
        print('\n### %s %s (team OVR %.1f; %s)\n' % (t['city'], t['name'].rstrip('\xae\x99'),
                                                    statistics.mean(sh(nhl.game_ovr(p)) for p in ps), t.get('how', '')))
        seasons = list((ps[0].get('nhl') or {}).get('seasons', {}).keys())
        print('| Player | Pos | %s | EDGE pct | Rank | SPD | SHT | PAS | CHK | TGH | DEF | OVR | NHL 27 |' % ' | '.join(seasons))
        print('|' + '---|' * (12 + len(seasons)))
        for p in ps:
            n = p.get('nhl') or {}
            g = p['position'] == 0
            print('| %s %s | %s | %s | %s | %s | %d | %d | %d | %d | %d | %d | **%d** | %s |' % (
                p['first'], p['last'], POS[p['position']],
                ' | '.join(line(n.get('seasons', {}).get(s), g) for s in seasons),
                '-' if g else edge(n.get('edge')), n.get('rank', '-'),
                sh(p['speed']), sh(p['shooting']), sh(p['passing']), sh(p['checking']), sh(p['toughness']), sh(p['r78']),
                sh(nhl.game_ovr(p)), p.get('ref_ovr') or '-'))
    print()
    for n in res['notes']:
        print('- ' + n)


if __name__ == '__main__':
    main()
