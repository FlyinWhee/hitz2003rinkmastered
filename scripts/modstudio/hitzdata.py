"""NHL Hitz 2003 front-end data (Xbox layout): teams, players and rosters, read from the Xbox disc
and written into a recomp mod folder.

Layouts (worked out by comparing in-game screens with the bytes; see gc_db_layout.py too):
  players.db  140-byte records (the count is the file size / 140; the game keeps 372 blank records
              after them for players created in game, so records can be appended)
      0  u16 player id          4  last name (16)       21  first name (16)     38  initial ("M.")
     44  u8  jersey number      45  u8 position (0 G, 1 C, 2 W, 3 D)
     48  u8 height (cm)         50  u8 height (in)      52  u8 weight (kg)      54  u8 weight (lb)
     56  u8 shoots / catches (0 left, 1 right)
     57  u8 hands' skin: the hand texture (sub_00149C00, table 0x2F901C): 1 newhand (the usual), 2 newhand_light,
         3 newhand3 (darker), 4 newhand4 (darkest); anything else 1
     81  u8 visor (the helmet draw, 0x1BA3F5): 0 none, else visor[(v & 3)]: 1 visor2, 2 visor3, 3 visor4,
         4 (368 of the game's players; shows NO visor in game, user-checked 2026-12-19; 496 have 0)
     58, 82, 83  small enums (style?), kept from a template player
     60, 63, 66, 69, 72, 75, 78  u8 ratings: speed, r63, passing, checking, shooting, toughness, r78
     Raw 0..100. The game shows roughly 30 + 0.7 * raw (85 for raw 79), but not exactly (a table
     or a second byte is involved), so the editor works on the exact raw values.
  teams.db    216-byte records
      0  u32 team id   4 city (32)   36 name (32)   68 full name (40)   108 abbreviation (4)
    112 arena (40)    152 location (32)   184 division (0-5: 0-2 one conference, 3-5 the other), then
    185-191 other small values. The season sorts teams by division into two 15-team conferences:
    a 16th in one leaves the other's last slot unset and the season crashes (fixed 2026-12-12).
  rosters.db  110 teams x 40 u16 player ids, 0xFFFF = empty slot (same order as teams.db)
  lines.db    110 teams x 4 u16 player ids: the starting three skaters and the goalie, also the
              team's "star players" (dbLines, sub_00192850). 0xFFFF: the game fills it at load (the
              best skaters by overall, the first goalie). An id no longer on the team is not checked
              at load; at face-off the game takes the first skaters in roster order instead (and the
              better of the first two goalies), so a stale line starts whoever is listed first.
"""
import os
import struct

PLAYER_SIZE, TEAM_SIZE, ROSTER_SLOTS = 140, 216, 40
RATINGS = (('speed', 60), ('r63', 63), ('passing', 66), ('checking', 69), ('shooting', 72), ('toughness', 75), ('r78', 78))
PLAYER_TEXT = (('last', 4, 16), ('first', 21, 16), ('initial', 38, 6))
PLAYER_U8 = (('number', 44), ('position', 45), ('height_cm', 48), ('height', 50), ('weight_kg', 52), ('weight', 54),
             ('shoots', 56), ('hands', 57), ('visor', 81))
POSITIONS = ('G', 'C', 'W', 'D')
TEAM_TEXT = (('city', 4, 32), ('name', 36, 32), ('full', 68, 40), ('abbr', 108, 4), ('arena', 112, 40),
             ('location', 152, 32))
FILES = ('players.db', 'teams.db', 'rosters.db', 'lines.db')
LINE_SLOTS = 4                          # three skaters, then the goalie
LINE_POS = (1, 2, 3, 0)                 # the position each slot prefers: C, W, D, G (most of the game's own)

HERE = os.path.dirname(os.path.abspath(__file__))
XBOX_FE = os.path.join(os.environ.get('NHLHITZ_GAME') or os.path.normpath(os.path.join(HERE, '..', '..', 'extracted')), 'FE')
MODS = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ.get('LOCALAPPDATA', '')), 'NHLHitz2003', 'mods')


def name_key(first, last):
    """the game's key for a player's portrait, head and face ("firstlast"; 0x195860): A-Z lowercased, space ' - .
    become _, then h = h * 33 + c over SIGNED chars, from 0xFFFFFFFF"""
    h = 0xFFFFFFFF
    for ch in (first + last).encode('latin-1', 'replace'):
        if 0x41 <= ch <= 0x5A:
            ch += 0x20
        elif ch in b" '-.":
            ch = 0x5F
        if ch > 127:
            ch -= 256
        h = (h * 33 + ch) & 0xFFFFFFFF
    return h


def shown(raw):
    return int(30 + 0.7 * raw + 0.5)


def raw_from_shown(v):
    return max(0, min(100, int(round((int(v) - 30) / 0.7))))


def _text(rec, off, n):
    return rec[off:off + n].split(b'\0')[0].decode('latin-1')


def _put_text(buf, off, n, s):
    b = s.encode('latin-1', 'replace')[:n - 1]
    buf[off:off + n] = b + b'\0' * (n - len(b))


def mod_fe(mod):
    return os.path.join(MODS, mod, 'FE')


def read_files(mod=None):
    """{file: bytearray}, from the mod where it has the file, else from the Xbox disc"""
    out = {}
    for f in FILES:
        p = os.path.join(mod_fe(mod), f) if mod else None
        if not p or not os.path.exists(p):
            p = os.path.join(XBOX_FE, f)
        out[f] = bytearray(open(p, 'rb').read())
        if f == 'teams.db' and p != os.path.join(XBOX_FE, f):
            fix_team_tail(out[f])
    return out


def fix_team_tail(tb):
    """Bytes 184-191 of a team (division and more) brought back from the Xbox disc where an older Studio
    wrote the location as 40 bytes and zeroed them. The Studio never edits them. Returns the slots fixed."""
    p = os.path.join(XBOX_FE, 'teams.db')
    fixed = []
    if not os.path.exists(p):
        return fixed
    base = open(p, 'rb').read()
    for i in range(min(len(tb), len(base)) // TEAM_SIZE):
        o = i * TEAM_SIZE
        if not any(tb[o + 184:o + 192]) and any(base[o + 184:o + 192]):
            tb[o + 184:o + 192] = base[o + 184:o + 192]
            fixed.append(i)
    return fixed


def decode(files):
    """JSON-friendly teams, players and rosters"""
    pb, tb, rb, lb = files['players.db'], files['teams.db'], files['rosters.db'], files['lines.db']
    players = []
    for i in range(len(pb) // PLAYER_SIZE):
        rec = pb[i * PLAYER_SIZE:(i + 1) * PLAYER_SIZE]
        p = {'index': i, 'id': struct.unpack_from('<H', rec, 0)[0]}
        for k, off, n in PLAYER_TEXT:
            p[k] = _text(rec, off, n)
        for k, off in PLAYER_U8:
            p[k] = rec[off]
        for k, off in RATINGS:
            p[k] = rec[off]
        players.append(p)
    teams = []
    for i in range(len(tb) // TEAM_SIZE):
        rec = tb[i * TEAM_SIZE:(i + 1) * TEAM_SIZE]
        t = {'index': i, 'id': struct.unpack_from('<I', rec, 0)[0]}
        for k, off, n in TEAM_TEXT:
            t[k] = _text(rec, off, n)
        ids = struct.unpack_from('<%dH' % ROSTER_SLOTS, rb, i * ROSTER_SLOTS * 2)
        t['roster'] = [v for v in ids if v != 0xFFFF]
        if (i + 1) * LINE_SLOTS * 2 <= len(lb):
            t['line'] = [None if v == 0xFFFF else v for v in struct.unpack_from('<%dH' % LINE_SLOTS, lb, i * LINE_SLOTS * 2)]
        teams.append(t)
    return {'players': players, 'teams': teams}


def encode(files, data):
    """apply edited JSON data onto copies of the raw files"""
    pb, tb, rb, lb = (bytearray(files[f]) for f in FILES)
    count = len(pb) // PLAYER_SIZE
    for p in sorted(data.get('players', []), key=lambda q: q['index']):
        if p['index'] >= count:            # a new player: appended, starting from a template record
            if p['index'] != count:
                raise ValueError('new players must follow on from the last record (%d)' % count)
            t = int(p.get('template', 0))
            rec = bytearray(pb[t * PLAYER_SIZE:(t + 1) * PLAYER_SIZE])
            for k, off, n in PLAYER_TEXT:
                _put_text(rec, off, n, '')
            struct.pack_into('<H', rec, 0, int(p['id']))
            pb += rec
            count += 1
        base = p['index'] * PLAYER_SIZE
        for k, off, n in PLAYER_TEXT:   # only changed text: bytes after the NUL are kept as they were
            if k in p and p[k] != _text(pb, base + off, n):
                _put_text(pb, base + off, n, p[k])
        for k, off in PLAYER_U8:
            if k in p:
                pb[base + off] = max(0, min(255, int(p[k])))
        for k, off in RATINGS:
            if k in p:
                pb[base + off] = max(0, min(100, int(p[k])))
    for t in data.get('teams', []):
        base = t['index'] * TEAM_SIZE
        for k, off, n in TEAM_TEXT:
            if k in t and t[k] != _text(tb, base + off, n):
                _put_text(tb, base + off, n, t[k])
        old = [v for v in struct.unpack_from('<%dH' % ROSTER_SLOTS, rb, t['index'] * ROSTER_SLOTS * 2) if v != 0xFFFF]
        if 'roster' in t and [int(v) for v in t['roster']] != old:
            ids = [int(v) for v in t['roster']][:ROSTER_SLOTS]
            ids += [0xFFFF] * (ROSTER_SLOTS - len(ids))
            struct.pack_into('<%dH' % ROSTER_SLOTS, rb, t['index'] * ROSTER_SLOTS * 2, *ids)
        if t.get('line') and (t['index'] + 1) * LINE_SLOTS * 2 <= len(lb):
            ids = [0xFFFF if v is None else int(v) for v in (list(t['line']) + [None] * LINE_SLOTS)[:LINE_SLOTS]]
            struct.pack_into('<%dH' % LINE_SLOTS, lb, t['index'] * LINE_SLOTS * 2, *ids)
    return {'players.db': pb, 'teams.db': tb, 'rosters.db': rb, 'lines.db': lb}


def overall(p):
    """the game's overall (0x1958E0, byte 59), raw: skaters speed 4, passing 2, shooting 2, checking 2,
    toughness 1; goalies 3, 3, 3, 3, 1"""
    w = (3, 3, 3, 3, 1) if p['position'] == 0 else (4, 2, 2, 2, 1)
    v = (p['speed'], p['passing'], p['shooting'], p['checking'], p['toughness'])
    return sum(a * b for a, b in zip(v, w)) / float(sum(w))


def dressed(team, by_id):
    """the players the game dresses for a team (sub_0019A1E0): its goalies, and its first 9 skaters in
    roster order (any more are dropped)"""
    ps = [by_id[i] for i in team['roster'] if i in by_id]
    return [p for p in ps if p['position'] == 0], [p for p in ps if p['position'] != 0][:9]


def line_fill(team, by_id, line=None):
    """a team's line with every slot that is empty in `line` (None: all) filled: each slot's preferred
    position (C, W, D, G) by best overall, else the best skater left"""
    goalies, skaters = dressed(team, by_id)
    line = list(line or [None] * LINE_SLOTS)
    used = set(v for v in line if v is not None)
    for k in range(LINE_SLOTS):
        if line[k] is not None:
            continue
        pool = goalies if k == LINE_SLOTS - 1 else skaters
        pick = sorted((p for p in pool if p['id'] not in used), key=overall, reverse=True)
        pref = [p for p in pick if p['position'] == LINE_POS[k]]
        if pref or pick:
            line[k] = (pref or pick)[0]['id']
            used.add(line[k])
    return line


def fix_lines(data):
    """teams whose line lists a player no longer on the team (an import or a roster edit): those slots
    filled again (line_fill). Slots the game left empty stay empty, for the game to fill.
    Returns {team index: the line it had}"""
    by_id = {p['id']: p for p in data['players']}
    fixed = {}
    for t in data['teams']:
        line = t.get('line')
        if not line or not t['roster']:
            continue
        goalies, skaters = dressed(t, by_id)
        ok = [{p['id'] for p in skaters}] * (LINE_SLOTS - 1) + [{p['id'] for p in goalies}]
        stale = [v is not None and v not in ok[k] for k, v in enumerate(line)]
        if any(stale):
            fixed[t['index']] = list(line)
            t['line'] = line_fill(t, by_id, [None if s else v for v, s in zip(line, stale)])
    return fixed


def roster_led(team):
    """the roster with the line's skaters first and its goalie first among the goalies: what the game
    falls back on (roster order) then starts the same players"""
    line = team.get('line') or []
    lead = [v for v in line if v is not None]
    return lead + [v for v in team['roster'] if v not in lead]


TEAMLESS_MAX = 35      # players on no roster: the game's own free agents. Season mode builds its free-agent
                       # pool (every player on no roster) in a 236-record array with no bound check
                       # (sub_0019CA80, sub_0018B930): more overruns the stack into the heap and crashes later


def on_rosters(data):
    """the ids on any team's roster"""
    out = set()
    for t in data['teams']:
        out |= set(t['roster'])
    return out


def drop_cut(files):
    """players.db without the players a mod cut: on no roster now, though the game had them on one (an
    import's replaced players, anyone a roster edit took off a team). The game's own free agents stay, the
    rest keep their order (rosters and lines list ids, portraits go by name). Returns (files, dropped):
    dropped as 'First Last' names. Raises ValueError past TEAMLESS_MAX players on no roster."""
    d = decode(files)
    base = decode(read_files(None))
    on = on_rosters(d)
    free = {p['id'] for p in base['players']} - on_rosters(base)
    pb = files['players.db']
    keep, dropped, teamless = bytearray(), [], 0
    for p in d['players']:
        i = p['index']
        if p['id'] in on or p['id'] in free:
            keep += pb[i * PLAYER_SIZE:(i + 1) * PLAYER_SIZE]
            teamless += p['id'] not in on
        else:
            dropped.append(('%s %s' % (p['first'], p['last'])).strip())
    if teamless > TEAMLESS_MAX:
        raise ValueError('%d players are on no team; the game holds at most %d (its own free agents). '
                         'Put them on a roster or leave them out.' % (teamless, TEAMLESS_MAX))
    if not dropped:
        return files, dropped
    out = dict(files)
    out['players.db'] = bytes(keep)
    return out, dropped


def save(mod, files):
    d = mod_fe(mod)
    os.makedirs(d, exist_ok=True)
    for f, b in files.items():
        with open(os.path.join(d, f), 'wb') as fh:
            fh.write(b)


def diff(base, other):
    """per player / team, the fields that differ (for reviewing an import)"""
    out = {'players': [], 'teams': []}
    for kind in ('players', 'teams'):
        for a, b in zip(base[kind], other[kind]):
            ch = {k: [a.get(k), b[k]] for k in b if k in a and k != 'index' and a[k] != b[k]}
            if ch:
                out[kind].append({'index': b['index'], 'changes': ch})
        for b in other[kind][len(base[kind]):]:   # appended records
            out[kind].append({'index': b['index'], 'new': True,
                              'changes': {k: ['', b[k]] for k in ('first', 'last', 'number', 'position') if k in b}})
    return out
