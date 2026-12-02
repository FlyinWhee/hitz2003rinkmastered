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
NOT_PLACED = ['VGK', 'SEA']           # no league slot for them yet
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
    name = url.split('://', 1)[1].replace('/', '_').replace('?', '_')
    path = os.path.join(CACHE, name)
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


def _stats(abbr, season):
    try:
        d = _get('%s/club-stats/%s/%s/2' % (API, abbr, season))
    except Exception:
        return {}
    out = {}
    for p in d.get('skaters', []) + d.get('goalies', []):
        out[p['playerId']] = p
    return out


def _quantiles(players, teams):
    """per position, the sorted raw values of each rating on the game's own NHL rosters"""
    nhl = {pid for t in teams[:30] for pid in t['roster']}
    q = {}
    for p in players:
        if p['id'] in nhl:
            for k in RATING_KEYS:
                q.setdefault((p['position'], k), []).append(p[k])
    return {key: sorted(v) for key, v in q.items()}


def _at(sorted_vals, r):
    if not sorted_vals:
        return 50
    i = min(len(sorted_vals) - 1, max(0, int(round(r * (len(sorted_vals) - 1)))))
    return sorted_vals[i]


def _ranks(vals):
    """0..1 rank of each value within its list (ties share)"""
    order = sorted(vals)
    n = max(1, len(order) - 1)
    return [order.index(v) / n for v in vals]


def _rate(entries, quant):
    """ratings for every imported player: stats ranked within the position, placed on the game's spread"""
    groups = {}
    for e in entries:
        groups.setdefault(e['position'], []).append(e)
    for pos, es in groups.items():
        def feat(e, f):
            return f(e['st']) if e['st']['gp'] else None
        if pos == 0:
            sv = [e['st']['sv'] if e['st']['gp'] >= 5 else None for e in es]
            base = [v if v is not None else 0.88 for v in sv]
            rk = _ranks(base)
            for e, r in zip(es, rk):
                r = r if e['st']['gp'] >= 5 else 0.3
                for k in RATING_KEYS:
                    e['ratings'][k] = _at(quant.get((0, k)), 0.15 + 0.8 * r)
            continue
        ppg = [e['st']['pts'] / e['st']['gp'] if e['st']['gp'] else 0 for e in es]
        gpg = [(e['st']['g'] + 0.04 * e['st']['shots']) / e['st']['gp'] if e['st']['gp'] else 0 for e in es]
        apg = [e['st']['a'] / e['st']['gp'] if e['st']['gp'] else 0 for e in es]
        pim = [e['st']['pim'] / e['st']['gp'] if e['st']['gp'] else 0 for e in es]
        wt = [e['weight'] for e in es]
        age = [-e['age'] for e in es]
        r_ppg, r_g, r_a, r_pim, r_wt, r_age = (_ranks(x) for x in (ppg, gpg, apg, pim, wt, age))
        for i, e in enumerate(es):
            trust = min(1.0, e['st']['gp'] / 20.0)            # few games: closer to a depth player
            def mix(r):
                return trust * r + (1 - trust) * 0.3
            ranks = {'shooting': mix(r_g[i]), 'passing': mix(r_a[i]),
                     'toughness': mix(0.6 * r_pim[i] + 0.4 * r_wt[i]),
                     'checking': mix(0.6 * r_wt[i] + 0.4 * r_pim[i]),
                     'speed': mix(0.5 * r_ppg[i] + 0.25 * (1 - r_wt[i]) + 0.25 * r_age[i]),
                     'r63': mix(r_ppg[i]), 'r78': mix(r_ppg[i])}
            for k in RATING_KEYS:
                e['ratings'][k] = _at(quant.get((pos, k)), 0.1 + 0.85 * ranks[k])


def _merge_stats(pid, cur, prev):
    st = {'gp': 0, 'g': 0, 'a': 0, 'pts': 0, 'pim': 0, 'shots': 0, 'sv_n': 0.0, 'sv': 0.0}
    for src in (cur, prev):
        s = src.get(pid)
        if not s:
            continue
        gp = s.get('gamesPlayed', 0) or 0
        st['gp'] += gp
        st['g'] += s.get('goals', 0) or 0
        st['a'] += s.get('assists', 0) or 0
        st['pts'] += s.get('points', 0) or 0
        st['pim'] += s.get('penaltyMinutes', 0) or 0
        st['shots'] += s.get('shots', 0) or 0
        if s.get('savePercentage') is not None:
            st['sv_n'] += gp
            st['sv'] += gp * s['savePercentage']
    if st['sv_n']:
        st['sv'] /= st['sv_n']
    return st


def import_current(mod, log=print):
    """the current league, staged on top of the mod's (or the game's) data: {'staged', 'diff', 'notes'}"""
    base = hitzdata.decode(hitzdata.read_files(mod))
    staged = json.loads(json.dumps(base))
    players, teams = staged['players'], staged['teams']
    quant = _quantiles(base['players'], base['teams'])
    cur, prev, standings = _season_ids()
    names = _team_names(standings)
    log('NHL seasons %s / %s' % (cur, prev))
    entries, by_team = [], {}

    def fetch(ab):
        return ab, _get('%s/roster/%s/current' % (API, ab)), _stats(ab, cur), _stats(ab, prev)

    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        rosters = list(ex.map(fetch, SLOTS))
    year = int(cur[:4])
    for ab, ro, sc, sp in rosters:
        for group in ('forwards', 'defensemen', 'goalies'):
            for p in ro.get(group, []):
                birth = int((p.get('birthDate') or '%d' % (year - 27))[:4])
                e = {'team': ab, 'nhl_id': p['id'], 'headshot': p.get('headshot', ''),
                     'first': ascii_text(p['firstName']['default']), 'last': ascii_text(p['lastName']['default']),
                     'number': p.get('sweaterNumber') or 0, 'position': POS.get(p.get('positionCode'), 2),
                     'shoots': 1 if p.get('shootsCatches') == 'R' else 0,
                     'height': p.get('heightInInches') or 72, 'height_cm': p.get('heightInCentimeters') or 183,
                     'weight': min(255, p.get('weightInPounds') or 200),
                     'weight_kg': min(255, p.get('weightInKilograms') or 91), 'age': year - birth,
                     'st': _merge_stats(p['id'], sc, sp), 'ratings': {}}
                entries.append(e)
                by_team.setdefault(ab, []).append(e)
    _rate(entries, quant)
    # templates for the bytes the NHL cannot give (appearance / style): a game player of the same position
    tmpl = {}
    for p in base['players']:
        tmpl.setdefault(p['position'], []).append(p['index'])
    next_index, next_id = len(players), max(FIRST_NEW_ID, max(p['id'] for p in players) + 1)
    orig_count = len(hitzdata.decode(hitzdata.read_files(None))['players'])
    added_before = {}                                  # a re-import updates these (same names: in order)
    for p in players[orig_count:]:
        added_before.setdefault((p['first'], p['last']), []).append(p)
    for e in entries:
        pool = tmpl.get(e['position']) or [0]
        same = added_before.get((e['first'], e['last']))
        old = same.pop(0) if same else None
        p = {'index': old['index'] if old else next_index, 'id': old['id'] if old else next_id,
             'template': pool[e['nhl_id'] % len(pool)],
             'first': e['first'], 'last': e['last'], 'initial': (e['first'][:1] + '.') if e['first'] else '',
             'number': e['number'], 'position': e['position'], 'shoots': e['shoots'], 'height': e['height'],
             'height_cm': e['height_cm'], 'weight': e['weight'], 'weight_kg': e['weight_kg'],
             'nhl_id': e['nhl_id'], 'headshot': e['headshot'], 'nhl_team': e['team']}
        p.update(e['ratings'])
        e['index'], e['id'] = p['index'], p['id']
        if old:
            players[p['index']] = p
        else:
            players.append(p)
            next_index += 1
            next_id += 1
    for slot, ab in enumerate(SLOTS):
        t = teams[slot]
        es = sorted(by_team.get(ab, []), key=lambda e: ({1: 0, 2: 1, 3: 2, 0: 3}[e['position']],
                                                         -sum(e['ratings'].values())))
        t['roster'] = [e['id'] for e in es][:hitzdata.ROSTER_SLOTS]
        tm = t['name'][-1] if t['name'][-1:] in ('\xae', '\x99') else '\xae'   # the slot's (R) / TM mark
        place, common = names.get(ab, ('', ''))
        if ab in ('WPG', 'UTA') and place and common:      # a different team in this slot now
            t['city'], t['name'] = ascii_text(place, 31), ascii_text(common, 30) + tm
            t['full'] = ascii_text('%s %s' % (place, common), 38) + tm
        t['abbr'] = ab
        t['arena'], t['location'] = VENUES[ab]
    notes = ['%d players from %d teams (seasons %s and %s).' % (len(entries), len(SLOTS), cur, prev),
             'Not placed yet (the game has 30 NHL slots): %s.' % ', '.join(NOT_PLACED),
             'Ratings are suggestions from stats; check them in the Players tab.']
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
