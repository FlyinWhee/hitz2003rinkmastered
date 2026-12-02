"""NHL Hitz 2003 front-end data (Xbox layout): teams, players and rosters, read from the Xbox disc
and written into a recomp mod folder.

Layouts (worked out by comparing in-game screens with the bytes; see gc_db_layout.py too):
  players.db  140-byte records (the count is the file size / 140; the game keeps 372 blank records
              after them for players created in game, so records can be appended)
      0  u16 player id          4  last name (16)       21  first name (16)     38  initial ("M.")
     44  u8  jersey number      45  u8 position (0 G, 1 C, 2 W, 3 D)
     48  u8 height (cm)         50  u8 height (in)      52  u8 weight (kg)      54  u8 weight (lb)
     56  u8 shoots / catches (0 left, 1 right)
     57, 58, 81, 82, 83  small enums (appearance / style?), kept from a template player
     60, 63, 66, 69, 72, 75, 78  u8 ratings: speed, r63, passing, checking, shooting, toughness, r78
     Raw 0..100. The game shows roughly 30 + 0.7 * raw (85 for raw 79), but not exactly (a table
     or a second byte is involved), so the editor works on the exact raw values.
  teams.db    216-byte records
      0  u32 team id   4 city (32)   36 name (32)   68 full name (40)   108 abbreviation (4)
    112 arena (40)    152 location (40)
  rosters.db  110 teams x 40 u16 player ids, 0xFFFF = empty slot (same order as teams.db)
"""
import os
import struct

PLAYER_SIZE, TEAM_SIZE, ROSTER_SLOTS = 140, 216, 40
RATINGS = (('speed', 60), ('r63', 63), ('passing', 66), ('checking', 69), ('shooting', 72), ('toughness', 75), ('r78', 78))
PLAYER_TEXT = (('last', 4, 16), ('first', 21, 16), ('initial', 38, 6))
PLAYER_U8 = (('number', 44), ('position', 45), ('height_cm', 48), ('height', 50), ('weight_kg', 52), ('weight', 54),
             ('shoots', 56))
POSITIONS = ('G', 'C', 'W', 'D')
TEAM_TEXT = (('city', 4, 32), ('name', 36, 32), ('full', 68, 40), ('abbr', 108, 4), ('arena', 112, 40),
             ('location', 152, 40))
FILES = ('players.db', 'teams.db', 'rosters.db')

HERE = os.path.dirname(os.path.abspath(__file__))
XBOX_FE = os.path.normpath(os.path.join(HERE, '..', '..', 'extracted', 'FE'))
MODS = os.path.join(os.environ.get('LOCALAPPDATA', ''), 'NHLHitz2003', 'mods')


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
    return out


def decode(files):
    """JSON-friendly teams, players and rosters"""
    pb, tb, rb = files['players.db'], files['teams.db'], files['rosters.db']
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
        teams.append(t)
    return {'players': players, 'teams': teams}


def encode(files, data):
    """apply edited JSON data onto copies of the raw files"""
    pb, tb, rb = (bytearray(files[f]) for f in FILES)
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
    return {'players.db': pb, 'teams.db': tb, 'rosters.db': rb}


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
