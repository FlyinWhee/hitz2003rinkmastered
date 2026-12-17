"""Make announcer name clips with a Fish Audio voice model the user already has (TTS only).

The tool never creates or trains a voice model: it calls text-to-speech with the `reference_id` of a
model on the user's own account, for each name context the game plays (speechbank.CONTEXTS), and
writes slot-ready clips (22050 Hz mono 16-bit, trimmed, peak-levelled like the game's takes) in the
extractor's layout: <out>/players/<id>_<name>/pNNN.wav, <out>/teams/<id>_<name>/pNNN.wav.

usage:
  python fishgen.py models                                  list your models (id, title, state)
  python fishgen.py player <id> "<First Last>" <out> [--model-id ID] [--dry-run] [--plain]
  python fishgen.py team <id> "<City>" "<Name>" <out> [--model-id ID] [--dry-run]
Key: FISH_API_KEY.  --plain: send the name as written instead of the NHL guide's respelling.
Fish API (docs read 2026-12-12): POST /v1/tts, header `model: s3-pro`, cues like [excited] in the text.
"""
import json
import math
import os
import struct
import sys
import time
import urllib.error
import urllib.request
import wave

API = 'https://api.fish.audio'
TTS_MODEL = os.environ.get('FISH_TTS_MODEL', 's3-pro')
HERE = os.path.dirname(os.path.abspath(__file__))
PRON = os.path.normpath(os.path.join(HERE, '..', 'modstudio', 'data', 'pronunciations.json'))
OUT_RATE, PEAK = 22050, 31000            # the game's takes: 22050 Hz, peaks ~30600..32000

# the line spoken for each context: {L} last name, {F} first name, {C} city, {N} team name
PLAYER_LINES = {     # tuned by ear against the originals with Leo Carlsson (user, 2026-12-12)
    'p003': '[excited] {L}—', 'p090': '[calm] {L}—', 'p598': '[mild excitation] {L}— !',   # the dash: "more is coming"
    'p066': '[excited forceful] {F} {L}!',
    'p078': '[calm] by {L}.', 'p080': '[excited] by {L}!', 'p255': '[calm] to {L}.',
    'p177': '[mild excitation] {L}', 'p178': '[celebrating] {L}!', 'p179': '[waiting] {L}...',
    'p180': '[drawn-out rising calm anticipation] {L}...!', 'p181': 'Now {L}', 'p182': '[calm] Now {L}',
}
TEAM_LINES = {       # tuned by ear against the originals with the Anaheim Ducks (user, 2026-12-12)
    'p008': '[excited] Tonight from {C}!', 'p065': '[excited] Welcome to {C}!',
    'p009': 'The {C} {N}\u2014', 'p011': '[excited] The {C} {N}.',
    'p013': 'For the {N}.', 'p014': '[excited] For your {C} {N}.',
    'p022': 'The {N}!', 'p054': '[excited] The {N}.', 'p093': '[excited] The {N}!',
    'p332': 'The {N}\u2014',
}


API_KEY = None                           # set by the Studio (its own settings); else FISH_API_KEY


def key():
    k = API_KEY or os.environ.get('FISH_API_KEY')
    if not k:
        raise FishError('no Fish Audio API key')
    return k


class FishError(Exception):
    pass


def call(method, path, body=None, headers=None, tries=5):
    h = {'Authorization': 'Bearer ' + key(), **(headers or {})}
    data = None
    if body is not None:
        data, h['Content-Type'] = json.dumps(body).encode(), 'application/json'
    for n in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(API + path, data, h, method=method), timeout=120) as r:
                return r.read()
        except urllib.error.HTTPError as e:
            if e.code == 429 and n + 1 < tries:          # concurrency limit: back off (no Retry-After)
                time.sleep(2 ** n)
                continue
            raise FishError('Fish Audio said %d: %s' % (e.code, e.read()[:300].decode('utf-8', 'replace')))


def models():
    """the caller's own voice models: [{_id, title, state, ...}]"""
    return json.loads(call('GET', '/model?self=true&page_size=100')).get('items', [])


def list_models():
    for m in models():
        print('%s  %-10s %s' % (m['_id'], m.get('state', ''), m.get('title', '')))


def respell(first, last, plain=False):
    """the NHL guide's respelling as a TTS-friendly spelling ("KRAWZ-bee" -> "Krawz-bee")"""
    if plain or not os.path.exists(PRON):
        return first, last
    with open(PRON, encoding='utf-8') as fh:
        rows = json.load(fh)['players']
    for r in rows:
        if r['last'].lower() == last.lower() and r['first'].lower() == first.lower() and not r.get('incomplete'):
            # last name only: first names read fine as written, and their respellings read worse
            return first, ' '.join(readable(w) for w in r['last_say'].split())
    return first, last


# UPI spellings a TTS misreads -> English spellings it reads naturally (order matters)
UPI = (('igh', 'eye'), ('ihng', 'ing'), ('uhl', 'ull'), ('uhr', 'er'), ('ih', 'i'), ('ew', 'yoo'))


def readable(word):
    """"DRIGH-zigh-tuhl" -> "Dreye-zeye-tull": syllables kept, lower case (s3-pro spells capitals out
    letter by letter: "KAHRL-suhn" came back as "K A H R L suhn", 2026-12-12)"""
    out = []
    for syl in word.replace("'", '').split('-'):
        s = syl.lower()
        for a, b in UPI:
            s = s.replace(a, b)
        out.append(s)
    w = '-'.join(out)
    return w[:1].upper() + w[1:]


def tts(text, model_id, speed=1.0):
    """raw 44.1 kHz 16-bit mono PCM; speed: Fish's prosody.speed (0.5..2.0, the model's own pacing)"""
    return call('POST', '/v1/tts', {'text': text, 'reference_id': model_id, 'format': 'pcm',
                                     'sample_rate': 44100, 'latency': 'normal', 'normalize': True,
                                     'prosody': {'speed': max(0.5, min(2.0, round(speed, 2)))}},
                {'model': TTS_MODEL})


def to_slot(pcm44):
    """44.1 kHz 16-bit mono PCM -> 22050 Hz, silence trimmed, peak levelled"""
    x = struct.unpack('<%dh' % (len(pcm44) // 2), pcm44[:len(pcm44) // 2 * 2])
    taps = [0.0] * 31                                   # windowed-sinc low-pass at 10 kHz, then take every 2nd
    for i in range(31):
        t = i - 15
        s = 1.0 if t == 0 else math.sin(math.pi * t * 20000 / 44100) / (math.pi * t * 20000 / 44100)
        taps[i] = s * (0.54 - 0.46 * math.cos(2 * math.pi * i / 30)) * 20000 / 44100
    y = [sum(taps[k] * x[i - 15 + k] for k in range(31) if 0 <= i - 15 + k < len(x)) for i in range(0, len(x), 2)]
    gate = max(map(abs, y), default=0) * 0.03
    a = next((i for i, v in enumerate(y) if abs(v) > gate), 0)
    b = len(y) - next((i for i, v in enumerate(reversed(y)) if abs(v) > gate), 0)
    a, b = max(0, a - int(0.015 * OUT_RATE)), min(len(y), b + int(0.04 * OUT_RATE))   # keep breath edges
    y = y[a:b]
    g = PEAK / max(max(map(abs, y), default=1), 1)
    return struct.pack('<%dh' % len(y), *(max(-32768, min(32767, int(v * g))) for v in y))


def write_wav(path, pcm):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(OUT_RATE), w.writeframes(pcm)


def make(lines, fields, folder, model_id, dry):
    log = {}
    for ctx, tmpl in lines.items():
        text = tmpl.format(**fields)
        log[ctx] = text
        print(ctx, text)
        if not dry:
            write_wav(os.path.join(folder, ctx + '.wav'), to_slot(tts(text, model_id)))
    if not dry:
        with open(os.path.join(folder, 'lines.json'), 'w', encoding='utf-8') as fh:
            json.dump({'tts_model': TTS_MODEL, 'reference_id': model_id, 'lines': log}, fh, indent=1)


def main(a):
    opt = {a[i]: (a[i + 1] if i + 1 < len(a) and not a[i + 1].startswith('--') else True)
           for i in range(len(a)) if a[i].startswith('--')}
    pos = [x for i, x in enumerate(a) if not x.startswith('--') and not (i and a[i - 1] == '--model-id')]
    model_id, dry = opt.get('--model-id') or os.environ.get('FISH_MODEL_ID'), bool(opt.get('--dry-run'))
    if not pos or pos[0] == 'models':
        return list_models()
    if not dry and not model_id:
        sys.exit('give --model-id (python fishgen.py models lists yours)')
    safe = lambda s: ''.join(c if c.isalnum() else '_' for c in s).strip('_')
    if pos[0] == 'player':
        pid, name, out = int(pos[1]), pos[2], pos[3]
        first, _, last = name.partition(' ')
        f, l = respell(first, last, bool(opt.get('--plain')))
        make(PLAYER_LINES, {'F': f, 'L': l}, os.path.join(out, 'players', '%04d_%s' % (pid, safe(name))), model_id, dry)
    elif pos[0] == 'team':
        tid, city, nick, out = int(pos[1]), pos[2], pos[3], pos[4]
        make(TEAM_LINES, {'C': city, 'N': nick}, os.path.join(out, 'teams', '%04d_%s' % (tid, safe(city + ' ' + nick))),
             model_id, dry)


if __name__ == '__main__':
    main(sys.argv[1:])
