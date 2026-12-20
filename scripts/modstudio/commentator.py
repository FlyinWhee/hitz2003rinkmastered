"""The Studio's Commentator page: a player's announcer calls, the game's own take next to a new one.

The game calls a player in 13 contexts (speechbank.CONTEXTS, BaSpeech cache tables keyed by player id).
For each, the page plays the original take (the player's own if the announcer recorded him, else a
reference player's) and the mod's new take, made with the user's own Fish Audio voice model (TTS only:
nothing here creates or trains a voice) or added by hand.

New takes live in the mod's voice library, keyed by who the player is rather than by his game id
(which a re-import or another mod may change): speech/voice/<key>/pNNN.wav (22050 Hz mono 16-bit, the
slot format) and speech/voice/<key>/voice.json (his name, the spoken name, each take's line and speed,
the Fish model). <key> is nhl<NHL player id> for imported players (studio/players.json), else
id<game id>. A folder can be copied into another mod as it is. speech/players.txt ("<game id> <key>"
per line) says which game ids use which folder: the Studio rewrites it (write_map) whenever it saves
and the game reads it at start-up to build its copy of the speech bank (native/src/hitz_speech_patch.c).
The first layout (speech/players/<id>/, lines.json) is moved into the library on first use (migrate). The Fish key and the chosen model are the Studio's own
settings (%LOCALAPPDATA%\\NHLHitz2003\\studio\\fish.json), never written into a mod.
"""
import io
import struct
import json
import os
import sys
import threading
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'speech'))
import fishgen  # noqa: E402
import hitzdata  # noqa: E402
import speechbank  # noqa: E402

# the 13 player contexts, in the order the page lists them: calm, closing, opening, alone, "now", full name
ORDER = ('p078', 'p255', 'p080', 'p003', 'p090', 'p598', 'p177', 'p179', 'p178', 'p180', 'p181', 'p182', 'p066')
NOTES = {'p066': 'May be a different voice (an arena announcer?): its voiceprint does not match the play-by-play man.'}
REFERENCE = 333                    # Jaromir Jagr: the stand-in reference for players the announcer never called
PACE, MATCH_TOL = 1.1, 0.10        # default Fish speed (its 1.0 reads slower than the announcer); length tolerance
CFG = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ.get('LOCALAPPDATA', '')), 'NHLHitz2003', 'studio', 'fish.json')
_BANK, _LOCK, _REFLEN = None, threading.Lock(), {}


def bank():
    """the BaSpeech name tables, read once: {ctx: {player or team id: dat offset}} (the player and team
    contexts are different parts, so one dict holds both)"""
    global _BANK
    with _LOCK:
        if _BANK is None:
            b = speechbank.read_hdr(os.path.join(speechbank.SOUND, 'BaSpeech.hdr'))
            t = {}
            for c in b['caches']:
                if c['kind'] in ('player', 'team'):
                    ids = b['lookups'][c['qlkp']]
                    t['p%03d' % c['part']] = {pid: c['clips'][j][0] for j, pid in enumerate(ids)}
            _BANK = t
    return _BANK


def _wav(rate, pcm):
    buf = io.BytesIO()
    with wave.open(buf, 'wb') as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(rate), w.writeframes(pcm)
    return buf.getvalue()


def voiced_secs(pcm, rate):
    """a take's length with its edge silence trimmed the way fishgen.to_slot trims new takes"""
    n = len(pcm) // 2
    y = struct.unpack('<%dh' % n, pcm[:n * 2])
    gate = max(map(abs, y), default=0) * 0.03
    a = next((i for i, v in enumerate(y) if abs(v) > gate), 0)
    b = n - next((i for i, v in enumerate(reversed(y)) if abs(v) > gate), 0)
    a, b = max(0, a - int(0.015 * rate)), min(n, b + int(0.04 * rate))
    return round(max(0, b - a) / rate, 2)


def original_secs(pid, ctx):
    """the announcer's take length for that player and context (None if he has none), cached"""
    k = (int(pid), ctx)
    if k not in _REFLEN:
        off = bank().get(ctx, {}).get(int(pid))
        _REFLEN[k] = None if off is None else voiced_secs(
            *reversed(speechbank.decode_clip(os.path.join(speechbank.SOUND, 'BaSpeech.dat'), off)))
    return _REFLEN[k]


def original_wav(pid, ctx):
    off = bank()[ctx].get(int(pid))
    if off is None:
        raise ValueError('the announcer has no %s take for player %s' % (ctx, pid))
    return _wav(*speechbank.decode_clip(os.path.join(speechbank.SOUND, 'BaSpeech.dat'), off))


# ------------------------------------------------------------------ the Fish settings (the Studio's, not a mod's)
def _cfg():
    try:
        return json.load(open(CFG, encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def fish_status():
    c = _cfg()
    k = c.get('key', '')
    return {'connected': bool(k), 'key_hint': ('…' + k[-4:]) if len(k) > 4 else '', 'model_id': c.get('model_id', ''),
            'model_title': c.get('model_title', ''), 'tts_model': fishgen.TTS_MODEL,
            'pace': c.get('pace', PACE), 'match': c.get('match', True)}


def set_fish(key=None, model_id=None, model_title=None, pace=None, match=None):
    c = _cfg()
    if pace is not None:
        c['pace'] = max(0.5, min(2.0, float(pace)))
    if match is not None:
        c['match'] = bool(match)
    if key is not None:
        c['key'] = key.strip()
    if model_id is not None:
        c['model_id'], c['model_title'] = model_id, model_title or ''
    os.makedirs(os.path.dirname(CFG), exist_ok=True)
    with open(CFG, 'w', encoding='utf-8') as fh:
        json.dump(c, fh)
    return fish_status()


def _use_key():
    fishgen.API_KEY = _cfg().get('key') or None


def fish_models():
    _use_key()
    return [{'id': m['_id'], 'title': m.get('title', ''), 'state': m.get('state', '')} for m in fishgen.models()]


# ------------------------------------------------------------------ the mod's voice library
_NOTES, _MAPLOCK = {}, threading.Lock()


def _notes(mod):
    """{game id: NHL id} from the import's notes (studio/players.json), re-read when it changes"""
    p = os.path.join(hitzdata.MODS, mod, 'studio', 'players.json')
    try:
        t = os.path.getmtime(p)
    except OSError:
        return {}
    if _NOTES.get(mod, (None,))[0] != t:
        try:
            d = json.load(open(p, encoding='utf-8'))
        except (OSError, ValueError):
            d = {}
        _NOTES[mod] = (t, {int(k): v['nhl_id'] for k, v in d.items() if k.isdigit() and v.get('nhl_id')})
    return _NOTES[mod][1]


def _key(mod, pid):
    n = _notes(mod).get(int(pid))
    return 'nhl%d' % n if n else 'id%d' % int(pid)


def _voice(mod):
    return os.path.join(hitzdata.MODS, mod, 'speech', 'voice')


def _dir(mod, pid):
    return os.path.join(_voice(mod), _key(mod, pid))


def _lines(mod, pid):
    try:
        return json.load(open(os.path.join(_dir(mod, pid), 'voice.json'), encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def _save_lines(mod, pid, d):
    os.makedirs(_dir(mod, pid), exist_ok=True)
    with open(os.path.join(_dir(mod, pid), 'voice.json'), 'w', encoding='utf-8') as fh:
        json.dump(d, fh, indent=1, ensure_ascii=False)


def migrate(mod):
    """the first layout (speech/players/<id>/pNNN.wav + lines.json) into the library; a take already in
    the library is kept when it is the newer one"""
    old = os.path.join(hitzdata.MODS, mod, 'speech', 'players')
    if not os.path.isdir(old):
        return 0
    moved = 0
    for d in os.listdir(old):
        src = os.path.join(old, d)
        if not d.isdigit() or not os.path.isdir(src):
            continue
        dst = _dir(mod, int(d))
        os.makedirs(dst, exist_ok=True)
        for f in os.listdir(src):
            a, b = os.path.join(src, f), os.path.join(dst, 'voice.json' if f == 'lines.json' else f)
            if os.path.exists(b) and os.path.getmtime(b) >= os.path.getmtime(a):
                os.remove(a)
            else:
                os.replace(a, b)
                moved += f.endswith('.wav')
        os.rmdir(src)
    try:
        os.rmdir(old)
    except OSError:
        pass
    write_map(mod)
    return moved


def write_map(mod):
    """speech/players.txt: each game id with a voice folder ("<id> <key>"), for the game; from the
    import's notes, so a re-import that renumbers players keeps their voices"""
    root = _voice(mod)
    keys = set(os.listdir(root)) if os.path.isdir(root) else set()
    by_nhl = {}
    for pid, n in _notes(mod).items():
        by_nhl.setdefault('nhl%d' % n, []).append(pid)
    rows = []
    for k in sorted(keys):
        if not any(f.endswith('.wav') for f in os.listdir(os.path.join(root, k))):
            continue
        ids = by_nhl.get(k, []) if k.startswith('nhl') else [int(k[2:])] if k[2:].isdigit() else []
        rows += ['%d %s' % (i, k) for i in sorted(ids)]
    p = os.path.join(hitzdata.MODS, mod, 'speech', 'players.txt')
    with _MAPLOCK:
        if not rows:
            if os.path.exists(p):
                os.remove(p)
            return 0
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p + '.tmp', 'w', encoding='ascii', newline='\n') as fh:
            fh.write('\n'.join(rows) + '\n')
        os.replace(p + '.tmp', p)
    return len(rows)


def takes(mod):
    """{player id: [contexts with a new take]} for the mod (from the map)"""
    p = os.path.join(hitzdata.MODS, mod, 'speech', 'players.txt')
    out = {}
    try:
        rows = [r.split() for r in open(p, encoding='ascii').read().splitlines() if r.strip()]
    except OSError:
        rows = []
    for pid, k in rows:
        have = [c for c in ORDER if os.path.exists(os.path.join(_voice(mod), k, c + '.wav'))]
        if have:
            out[int(pid)] = have
    return out


def info(mod):
    b = bank()
    return {'contexts': [{'ctx': c, 'sounds_like': speechbank.CONTEXTS.get(c, ''), 'line': fishgen.PLAYER_LINES[c],
                          'note': NOTES.get(c, '')} for c in ORDER],
            'original_ids': sorted(b['p078']), 'reference': REFERENCE,
            'takes': _takes_fresh(mod) if mod else {}, 'fish': fish_status()}


def _takes_fresh(mod):
    migrate(mod)
    write_map(mod)
    return takes(mod)


def player(mod, pid, first, last):
    """one player's page: the spoken name (saved, else his name as written: Fish reads most names well,
    the NHL guide's respelling is a button away) and the saved lines"""
    d = _lines(mod, pid) if mod else {}
    spoken = d.get('spoken') or last
    orig = int(pid) in bank()['p078']
    ref = int(pid) if orig else REFERENCE
    have = [c for c in ORDER if mod and os.path.exists(os.path.join(_dir(mod, pid), c + '.wav'))]
    return {'spoken': spoken, 'guide_say': fishgen.respell(first, last)[1], 'guide': fishgen.respell(first, last)[1] != last,
            'lines': d.get('lines', {}), 'speeds': d.get('speeds', {}), 'uploads': d.get('uploads', {}), 'have': have,
            'original': orig, 'ref': ref,
            'orig_secs': {c: original_secs(ref, c) for c in ORDER},
            'new_secs': {c: _secs(take_path(mod, pid, c)) for c in have}}


def context(mod, ctx, players):
    """one call across players (the one-call view): for each {id, first, last}, the spoken name, the saved
    line (None: the default applies), whether a take exists, its length and speed, the original's player"""
    if ctx not in ORDER:
        raise ValueError('unknown context')
    called = bank()['p078']
    out = []
    for p in players:
        pid = int(p['id'])
        d = _lines(mod, pid) if mod else {}
        ref = pid if pid in called else REFERENCE
        tp = os.path.join(_dir(mod, pid), ctx + '.wav') if mod else ''
        has = bool(mod) and os.path.exists(tp)
        out.append({'id': pid, 'spoken': d.get('spoken') or p.get('last', ''), 'line': d.get('lines', {}).get(ctx),
                    'has': has, 'secs': _secs(tp) if has else None, 'speed': d.get('speeds', {}).get(ctx),
                    'upload': d.get('uploads', {}).get(ctx),
                    'ref': ref, 'orig_secs': original_secs(ref, ctx)})
    return {'ctx': ctx, 'players': out}


def _secs(path):
    try:
        with wave.open(path, 'rb') as w:
            return round(w.getnframes() / w.getframerate(), 2)
    except (OSError, wave.Error):
        return None


def take_path(mod, pid, ctx):
    if ctx not in ORDER:
        raise ValueError('unknown context')
    return os.path.join(_dir(mod, pid), ctx + '.wav')


def _speak(text, ctx, ref):
    """one take from the user's Fish model at the chosen pace, levelled for the slot: (pcm, seconds,
    the reference take's seconds, speed). With 'match' on, a take more than MATCH_TOL longer or shorter
    than the reference (ref's take of ctx) is made once more at a speed scaled by the ratio; the closer
    one wins."""
    c = _cfg()
    if not c.get('model_id'):
        raise ValueError('choose one of your Fish Audio voice models first')
    _use_key()
    speed = c.get('pace', PACE)
    pcm = fishgen.to_slot(fishgen.tts(text, c['model_id'], speed))
    want = original_secs(ref, ctx)
    got = len(pcm) / 2 / fishgen.OUT_RATE
    if c.get('match', True) and want and got and abs(got / want - 1) > MATCH_TOL:
        s2 = max(0.5, min(2.0, speed * got / want, speed * 1.6), speed / 1.6)
        pcm2 = fishgen.to_slot(fishgen.tts(text, c['model_id'], s2))
        got2 = len(pcm2) / 2 / fishgen.OUT_RATE
        if abs(got2 - want) < abs(got - want):
            pcm, got, speed = pcm2, got2, s2
    return pcm, got, want, speed


def generate(mod, pid, ctx, text, spoken=None, ref=None, name=None):
    """one take from the user's Fish model at the chosen pace, levelled for the slot, saved in the mod.
    With 'match' on, a take more than MATCH_TOL longer or shorter than the reference take (ref: the
    player the original plays from) is made once more at a speed scaled by the ratio; the closer one wins."""
    c = _cfg()
    pcm, got, want, speed = _speak(text, ctx, ref if ref is not None else (pid if int(pid) in bank()['p078'] else REFERENCE))
    p = take_path(mod, pid, ctx)
    fishgen.write_wav(p, pcm)
    d = _lines(mod, pid)
    d.setdefault('lines', {})[ctx] = text
    d.setdefault('speeds', {})[ctx] = round(speed, 2)
    d.get('uploads', {}).pop(ctx, None)
    if spoken:
        d['spoken'] = spoken
    d.update(reference_id=c['model_id'], tts_model=fishgen.TTS_MODEL)
    if name:
        d['name'] = name
    _save_lines(mod, pid, d)
    write_map(mod)
    return {'ctx': ctx, 'seconds': round(got, 2), 'want': want, 'speed': round(speed, 2)}


def set_spoken(mod, pid, spoken, lines=None):
    """the spoken name; lines: the rewritten lines (the old name replaced in saved ones too)"""
    d = _lines(mod, pid)
    d['spoken'] = spoken
    if lines is not None:
        d['lines'] = {k: v for k, v in lines.items() if k in ORDER and k in d.get('lines', {})}
    _save_lines(mod, pid, d)


def delete(mod, pid, ctx):
    p = take_path(mod, pid, ctx)
    if os.path.exists(p):
        os.remove(p)
    d = _lines(mod, pid)
    d.get('lines', {}).pop(ctx, None)
    d.get('speeds', {}).pop(ctx, None)
    d.get('uploads', {}).pop(ctx, None)
    _save_lines(mod, pid, d)
    write_map(mod)


# ------------------------------------------------------------------ the whole roster in one go (a background job)
_JOB = {'running': False}


def batch_status():
    return {k: v for k, v in _JOB.items() if k != 'stop'}


def batch_stop():
    _JOB['stop'] = True
    return batch_status()


def _player_lines(mod, pid, first, last):
    """the lines a player's takes are made from: the ones saved on his page (walk a few players first:
    the spoken name and any hand edits carry over), else the context templates with his spoken name"""
    d = _lines(mod, pid)
    spoken = d.get('spoken') or last
    saved = d.get('lines', {})
    return {c: saved.get(c) or fishgen.PLAYER_LINES[c].replace('{L}', spoken).replace('{F}', first) for c in ORDER}, spoken


def batch_start(mod, players, contexts=None, workers=3):
    """players: [{id, first, last}]; makes every missing take (contexts: a subset of ORDER) with up to
    `workers` calls at once (Fish allows 5 on pay-as-you-go). One failure is logged and skipped; an
    auth or credit error stops the job."""
    if _JOB.get('running'):
        raise ValueError('a roster job is already running')
    if not _cfg().get('model_id'):
        raise ValueError('choose one of your Fish Audio voice models first')
    def want(p):
        if p.get('kind') == 'team':
            return [(p, c) for c in TEAM_ORDER if not os.path.exists(team_take_path(mod, p['id'], c))]
        return [(p, c) for c in ORDER if (not contexts or c in contexts) and not os.path.exists(take_path(mod, p['id'], c))]
    todo = [x for p in players for x in want(p)]
    _JOB.clear()
    _JOB.update(running=True, stop=False, mod=mod, total=len(todo), done=0, failed=0, players=len(players),
                current='', errors=[], finished=False)
    lock = threading.Lock()
    queue = list(todo)

    def work():
        while True:
            with lock:
                if not queue or _JOB['stop']:
                    return
                p, c = queue.pop(0)
                _JOB['current'] = '%s %s (%s)' % (p.get('first', ''), p.get('last', ''), c)
            try:
                if p.get('kind') == 'team':
                    team_generate(mod, p['id'], c, team_lines(mod, p['id'])[c])
                else:
                    lines, spoken = _player_lines(mod, p['id'], p.get('first', ''), p.get('last', ''))
                    generate(mod, p['id'], c, lines[c], spoken, name=('%s %s' % (p.get('first', ''), p.get('last', ''))).strip())
                with lock:
                    _JOB['done'] += 1
            except Exception as e:  # noqa: BLE001 -- the job reports, it does not die on one take
                msg = str(e)
                with lock:
                    _JOB['failed'] += 1
                    _JOB['errors'] = (_JOB['errors'] + ['%s %s: %s' % (p.get('last', ''), c, msg)])[-20:]
                    if any(w in msg.lower() for w in ('401', '402', 'unauthor', 'credit', 'balance', 'invalid api key')):
                        _JOB['stop'] = True

    def run():
        ts = [threading.Thread(target=work, daemon=True) for _ in range(max(1, min(5, workers)))]
        for t in ts:
            t.start()
        for t in ts:
            t.join()
        _JOB.update(running=False, finished=True, current='')

    threading.Thread(target=run, daemon=True).start()
    return batch_status()


# ------------------------------------------------------------------ team calls
# 10 contexts keyed by the team's slot (teams.db id): its city ("Tonight from Detroit!"), its full name
# ("The Detroit Red Wings"), its nickname ("FOR THE RED WINGS!"). The announcer has no arena calls.
# Every slot of the game has its takes, so a mod's new or renamed team means new takes for its slot:
# speech/voice/team<ABBR>/pNNN.wav + voice.json (spoken city and name, lines), speech/teams.txt
# ("<team id> <key>") for the game (hitz_speech_patch.c repoints the slot's entries).
TEAM_ORDER = ('p008', 'p065', 'p009', 'p011', 'p014', 'p013', 'p022', 'p054', 'p093', 'p332')
TEAM_REFERENCE = 10                # Detroit: the stand-in reference for a slot the announcer has no take for
SPOKEN_CITY = {'N.Y.': 'New York', 'NY': 'New York', 'L.A.': 'Los Angeles', 'T.B.': 'Tampa Bay', 'S.J.': 'San Jose', 'N.J.': 'New Jersey'}
_TEAMS = {}


def _clean(s):
    return ''.join(ch for ch in (s or '') if ch not in '\u00ae\u2122\ufffd\x99').strip()


def teams(mod):
    """[{id, index, abbr, city, name, orig_city, orig_name, changed}] for the mod (re-read when its
    teams.db changes)"""
    p = os.path.join(hitzdata.MODS, mod, 'FE', 'teams.db')
    try:
        t = os.path.getmtime(p)
    except OSError:
        t = 0
    if _TEAMS.get(mod, (None,))[0] != t:
        d = hitzdata.decode(hitzdata.read_files(mod))['teams']
        b = hitzdata.decode(hitzdata.read_files(None))['teams']
        out = []
        for x in d:
            o = b[x['index']] if x['index'] < len(b) else {}
            out.append({'id': x['id'], 'index': x['index'], 'abbr': x.get('abbr', ''), 'city': _clean(x['city']), 'name': _clean(x['name']),
                        'orig_city': _clean(o.get('city')), 'orig_name': _clean(o.get('name')),
                        'changed': (_clean(x['city']), _clean(x['name'])) != (_clean(o.get('city')), _clean(o.get('name')))})
        _TEAMS[mod] = (t, out)
    return _TEAMS[mod][1]


def _team(mod, tid):
    t = next((x for x in teams(mod) if x['id'] == int(tid)), None)
    if not t:
        raise ValueError('no team %s in this mod' % tid)
    return t


def _tdir(mod, tid):
    t = _team(mod, tid)
    return os.path.join(_voice(mod), 'team' + (t['abbr'] if t['abbr'].isalnum() else 'slot%d' % t['id']))


def _tlines(mod, tid):
    try:
        return json.load(open(os.path.join(_tdir(mod, tid), 'voice.json'), encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def _tsave(mod, tid, d):
    os.makedirs(_tdir(mod, tid), exist_ok=True)
    with open(os.path.join(_tdir(mod, tid), 'voice.json'), 'w', encoding='utf-8') as fh:
        json.dump(d, fh, indent=1, ensure_ascii=False)


def team_take_path(mod, tid, ctx):
    if ctx not in TEAM_ORDER:
        raise ValueError('unknown context')
    return os.path.join(_tdir(mod, tid), ctx + '.wav')


def write_team_map(mod):
    """speech/teams.txt: each team slot with a voice folder ("<id> <key>")"""
    rows = []
    for t in teams(mod):
        try:
            d = _tdir(mod, t['id'])
        except ValueError:
            continue
        if os.path.isdir(d) and any(f.endswith('.wav') for f in os.listdir(d)):
            rows.append('%d %s' % (t['id'], os.path.basename(d)))
    p = os.path.join(hitzdata.MODS, mod, 'speech', 'teams.txt')
    with _MAPLOCK:
        if not rows:
            if os.path.exists(p):
                os.remove(p)
            return 0
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p + '.tmp', 'w', encoding='ascii', newline='\n') as fh:
            fh.write('\n'.join(rows) + '\n')
        os.replace(p + '.tmp', p)
    return len(rows)


def team_takes(mod):
    out = {}
    for t in teams(mod):
        try:
            d = _tdir(mod, t['id'])
        except ValueError:
            continue
        have = [c for c in TEAM_ORDER if os.path.exists(os.path.join(d, c + '.wav'))]
        if have:
            out[t['id']] = have
    return out


def team_info(mod):
    write_team_map(mod)
    tk = team_takes(mod)
    return {'contexts': [{'ctx': c, 'sounds_like': speechbank.CONTEXTS.get(c, '').replace('team: ', ''), 'line': fishgen.TEAM_LINES[c]}
                         for c in TEAM_ORDER],
            'teams': [dict(t, takes=tk.get(t['id'], [])) for t in teams(mod) if t['abbr']]}


def _spoken_team(mod, tid):
    t, d = _team(mod, tid), _tlines(mod, tid)
    return d.get('city') or spoken_city(t['city'], t['name']), d.get('name') or t['name']


def spoken_city(city, name):
    """the game's city as said: "N.Y. Rangers" (the game repeats the nickname) becomes New York"""
    if name and city.endswith(' ' + name):
        city = city[:-len(name) - 1]
    for k, v in SPOKEN_CITY.items():
        if city == k or city.startswith(k + ' '):
            city = v + city[len(k):]
    return city


def team_lines(mod, tid):
    city, name = _spoken_team(mod, tid)
    saved = _tlines(mod, tid).get('lines', {})
    return {c: saved.get(c) or fishgen.TEAM_LINES[c].replace('{C}', city).replace('{N}', name) for c in TEAM_ORDER}


def team(mod, tid):
    t, d = _team(mod, tid), _tlines(mod, tid)
    city, name = _spoken_team(mod, tid)
    ref = int(tid) if int(tid) in bank()['p008'] or int(tid) in bank()['p009'] else TEAM_REFERENCE
    have = [c for c in TEAM_ORDER if os.path.exists(team_take_path(mod, tid, c))]
    return dict(t, spoken_city=city, spoken_name=name, lines=d.get('lines', {}), speeds=d.get('speeds', {}),
                uploads=d.get('uploads', {}), have=have, ref=ref,
                orig_secs={c: original_secs(ref if int(ref) in bank()[c] else TEAM_REFERENCE, c) for c in TEAM_ORDER},
                orig_ref={c: ref if int(ref) in bank()[c] else TEAM_REFERENCE for c in TEAM_ORDER},
                new_secs={c: _secs(team_take_path(mod, tid, c)) for c in have})


def team_generate(mod, tid, ctx, text, city=None, name=None):
    ref = int(tid) if int(tid) in bank()[ctx] else TEAM_REFERENCE
    pcm, got, want, speed = _speak(text, ctx, ref)
    fishgen.write_wav(team_take_path(mod, tid, ctx), pcm)
    d = _tlines(mod, tid)
    d.setdefault('lines', {})[ctx] = text
    d.setdefault('speeds', {})[ctx] = round(speed, 2)
    d.get('uploads', {}).pop(ctx, None)
    if city:
        d['city'] = city
    if name:
        d['name'] = name
    t = _team(mod, tid)
    d.update(team='%s %s' % (t['city'], t['name']), reference_id=_cfg().get('model_id'), tts_model=fishgen.TTS_MODEL)
    _tsave(mod, tid, d)
    write_team_map(mod)
    return {'ctx': ctx, 'seconds': round(got, 2), 'want': want, 'speed': round(speed, 2)}


def team_set_spoken(mod, tid, city, name, lines=None):
    d = _tlines(mod, tid)
    d['city'], d['name'] = city, name
    if lines is not None:
        d['lines'] = {k: v for k, v in lines.items() if k in TEAM_ORDER and k in d.get('lines', {})}
    _tsave(mod, tid, d)


def team_delete(mod, tid, ctx):
    p = team_take_path(mod, tid, ctx)
    if os.path.exists(p):
        os.remove(p)
    d = _tlines(mod, tid)
    d.get('lines', {}).pop(ctx, None)
    d.get('speeds', {}).pop(ctx, None)
    d.get('uploads', {}).pop(ctx, None)
    _tsave(mod, tid, d)
    write_team_map(mod)


# ------------------------------------------------------------------ a recording of the user's own (no Fish Audio needed)
UPLOAD_MAX = 10.0                  # seconds after trimming: the game's calls are a second or two


def _ffmpeg():
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:              # noqa: BLE001 -- an older Studio download: WAV files still work
        return None


def _slot_pcm(path):
    """any audio file -> the slot's PCM (22050 Hz mono 16-bit, silence trimmed with the breath edges kept,
    peak levelled like the Fish takes)"""
    import subprocess
    import numpy as np
    ff = _ffmpeg()
    if ff:
        r = subprocess.run([ff, '-hide_banner', '-loglevel', 'error', '-i', path, '-vn', '-ac', '1', '-ar', str(fishgen.OUT_RATE),
                            '-t', '60', '-f', 's16le', '-'], capture_output=True,
                           creationflags=0x08000000 if os.name == 'nt' else 0)
        if r.returncode or not r.stdout:
            raise ValueError('that file is not a sound the converter can read')
        x = np.frombuffer(r.stdout, '<i2').astype(np.float32)
    else:
        try:
            with wave.open(path, 'rb') as w:
                ch, sw, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
                raw = w.readframes(n)
        except (wave.Error, EOFError):
            raise ValueError('this Studio download reads WAV files only (update it for MP3, M4A, OGG...)') from None
        if sw != 2:
            raise ValueError('a 16-bit WAV file, please')
        x = np.frombuffer(raw, '<i2').astype(np.float32).reshape(-1, ch).mean(1)
        if rate != fishgen.OUT_RATE:
            t = np.arange(0, len(x) / rate, 1 / fishgen.OUT_RATE)
            x = np.interp(t, np.arange(len(x)) / rate, x).astype(np.float32)
    if not len(x) or not np.abs(x).max():
        raise ValueError('that recording is silent')
    gate = np.abs(x).max() * 0.03
    loud = np.nonzero(np.abs(x) > gate)[0]
    a = max(0, loud[0] - int(0.015 * fishgen.OUT_RATE))
    b = min(len(x), loud[-1] + 1 + int(0.04 * fishgen.OUT_RATE))
    x = x[a:b]
    if len(x) / fishgen.OUT_RATE > UPLOAD_MAX:
        raise ValueError('%.1f s long: a call is a second or two (at most %d s)' % (len(x) / fishgen.OUT_RATE, UPLOAD_MAX))
    x = x * (fishgen.PEAK / np.abs(x).max())
    return np.clip(np.round(x), -32768, 32767).astype('<i2').tobytes()


def upload(mod, kind, tid, ctx, data, name='', who=''):
    """a recording the user made (any audio file) as the take of a player's or a team's call"""
    import tempfile
    team = kind == 'team'
    path = team_take_path(mod, tid, ctx) if team else take_path(mod, tid, ctx)
    fd, tmp = tempfile.mkstemp(suffix=os.path.splitext(name)[1] or '.wav')
    try:
        with os.fdopen(fd, 'wb') as fh:
            fh.write(data)
        pcm = _slot_pcm(tmp)
    finally:
        os.remove(tmp)
    fishgen.write_wav(path, pcm)
    d = _tlines(mod, tid) if team else _lines(mod, tid)
    d.get('speeds', {}).pop(ctx, None)
    d.setdefault('uploads', {})[ctx] = os.path.basename(name)[:120]
    if team:
        _tsave(mod, tid, d)
        write_team_map(mod)
        ref = int(tid) if int(tid) in bank()[ctx] else TEAM_REFERENCE
    else:
        if who:
            d['name'] = who
        _save_lines(mod, tid, d)
        write_map(mod)
        ref = int(tid) if int(tid) in bank()['p078'] else REFERENCE
    return {'ctx': ctx, 'seconds': round(len(pcm) / 2 / fishgen.OUT_RATE, 2), 'want': original_secs(ref, ctx)}
