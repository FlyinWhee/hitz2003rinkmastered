"""The NHL import, as a readable report: what each team's lineup would be and why.

    python scripts/modstudio/nhl_report.py MTL EDM          (teams by NHL abbreviation; none = all)
        [--speed-skill 0.75] [--team-spread 1.0] [--grit 0.25] [--tough 1] [--league]   (--league: team table and top
        players; --grit, --tough: how much physical play counts for the lineup, tough guys a team at least)

Prints Markdown tables: each player's NHL lines (this season and last), NHL EDGE (top speed, shot
speed), his rank at his position, the ratings the import derives (as the game shows them), the game's
overall, the model's estimate of his EA SPORTS NHL overall and EA's own where it publishes one. Nothing is written: this is the same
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
    if not e or not e.get('mph'):
        return '-'
    return '%.1f / %s mph' % (e['mph'], '%.0f' % e['shotmph'] if e.get('shotmph') else '?')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('teams', nargs='*')
    ap.add_argument('--speed-skill', type=float)
    ap.add_argument('--team-spread', type=float)
    ap.add_argument('--grit', type=float)
    ap.add_argument('--tough', type=int)
    ap.add_argument('--league', action='store_true')
    a = ap.parse_args()
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    over = {k: v for k, v in (('speed_skill', a.speed_skill), ('team_spread', a.team_spread),
                             ('grit', a.grit), ('heavy_spots', a.tough)) if v is not None}
    res = nhl.import_current(None, log=lambda *x: None, settings=over)
    st = res['staged']
    P = {p['id']: p for p in st['players']}
    teams = [st['teams'][s] for s in nhl.nhl_slots(st['teams'])]
    sh = nhl.shown
    if a.league:
        rows = sorted(((t['abbr'], statistics.mean(sh(nhl.game_ovr(P[i])) for i in t['roster'])) for t in teams),
                      key=lambda x: -x[1])
        print('| Team | OVR |\n|---|---|')
        for ab, v in rows:
            print('| %s | %.1f |' % (ab, v))
        top = sorted((P[i] for t in teams for i in t['roster'] if P[i]['position']), key=lambda p: -nhl.game_ovr(p))[:20]
        print('\nTop skaters: ' + ', '.join('%s %s %d (%s)' % (p['last'], p['nhl_team'], sh(nhl.game_ovr(p)), p.get('ref_ovr') or '-')
                                           for p in top))
    want = [x.upper() for x in a.teams] or ([] if a.league else [t['abbr'] for t in teams])
    for t in teams:
        if t['abbr'] not in want:
            continue
        ps = [P[i] for i in t['roster']]
        print('\n### %s %s (team OVR %.1f)\n' % (t['city'], t['name'].rstrip('\xae\x99'),
                                               statistics.mean(sh(nhl.game_ovr(p)) for p in ps)))
        seasons = list((ps[0].get('nhl') or {}).get('seasons', {}).keys())
        print('| Player | Pos | %s | EDGE top speed / shot | Rank | SPD | SHT | PAS | CHK | TGH | DEF | OVR | EA est. | EA |' % ' | '.join(seasons))
        print('|' + '---|' * (13 + len(seasons)))
        for p in ps:
            n = p.get('nhl') or {}
            g = p['position'] == 0
            print('| %s %s | %s | %s | %s | %s | %d | %d | %d | %d | %d | %d | **%d** | %s | %s |' % (
                p['first'], p['last'], POS[p['position']],
                ' | '.join(line(n.get('seasons', {}).get(s), g) for s in seasons),
                '-' if g else edge(n.get('edge')), n.get('rank', '-'),
                sh(p['speed']), sh(p['shooting']), sh(p['passing']), sh(p['checking']), sh(p['toughness']), sh(p['r78']),
                sh(nhl.game_ovr(p)), n.get('ea_est', '-'), p.get('ref_ovr') or '-'))
    print()
    for n in res['notes']:
        print('- ' + n)


if __name__ == '__main__':
    main()
