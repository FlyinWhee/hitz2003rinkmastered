"""SPEECHMAN banks (Sound/BaSpeech, Sound/PlSpeech): read the .hdr tables, extract clips as WAV.

Layout of the .hdr (worked out 2026-12-12, see docs/MOD_FORMATS.md "Speech"):
  0x000  "  SPEECHMAN HDR   Gen:" text, padded to 0x100
  0x100  u32 table: [0] end of tables, then (offset, count, bytes) per section; each section is
         preceded by a 16-byte label ("SENT TABL", "PART IDS", ...)
  SENT TABL  12 bytes per sentence: u32 byte offset into PART IDS, u32 runtime ptr (0xCDCDCDCD),
             u16 flags, u16 part count.  A sentence is a sequence of parts played in order.
  PART IDS   u16 part indices
  PART TABL  8 bytes per part: u32 byte offset into PART ELEM, u16 element count, u16 flags.
             A part is one slot of a sentence; its elements are the takes the game picks between.
             flags 0x4000 bit: the slot is filled at runtime from a lookup (a name); bits 10..12 =
             QLKP table, low bits = slot number.
  PART ELEM  12 bytes per element: u32 offset in .dat (a RIFF/WAVE, Xbox ADPCM 0x69, 22050 Hz mono),
             u32 RIFF size, u16 60 for a clip / 0xCDCD for a runtime cache slot, u16 pad
  QLKP TABL  (u32 byte offset into QLKP ELEM, u32 count) per lookup table
  QLKP ELEM  u16 ids, ascending: which ids have a clip.  Table 0/1 = player id (players.db), 2 = team
             id (teams.db) for "Tonight from <city>", 3/4 = team id (ids up to 228) for the other team calls
  CACH TABL  8 bytes each: u32 byte offset into CACH ELEM, u16 count, u16 key = 0x4000 |
             qlkp << 10 | part index.  Entry j of the table is the clip for the lookup's id j.
  CACH ELEM  12 bytes each, like PART ELEM

usage: python speechbank.py <out dir> [--players ID,ID] [--teams ID,ID] [--no-generic]
"""
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SOUND = os.path.join(os.environ.get('NHLHITZ_GAME') or os.path.normpath(os.path.join(HERE, '..', '..', 'extracted')), 'Sound')
FE = os.path.join(os.environ.get('NHLHITZ_GAME') or os.path.normpath(os.path.join(HERE, '..', '..', 'extracted')), 'FE')
LOOKUP_KIND = {0: 'player', 1: 'player', 2: 'team', 3: 'team', 4: 'team'}
# what each name context sounds like (from the transcripts of BaSpeech, 2026-12-12); all play-by-play
CONTEXTS = {
    'p003': 'player: name alone opening a call, excited ("JAGR!" + phrase)',
    'p090': 'player: name alone opening a call, calm',
    'p598': 'player: name alone opening a call, mildly excited',
    'p066': 'player: first and last name, announced ("Jaromir Jagr!")',
    'p078': 'player: closing a sentence, calm ("...by Jagr.")',
    'p080': 'player: closing a sentence, excited ("...BY JAGR!")',
    'p255': 'player: closing a sentence, calm, a pass ("...to Jagr.")',
    'p177': 'player: name alone, excited',
    'p178': 'player: name alone, big call (goal)',
    'p179': 'player: name alone, rising / surprised',
    'p180': 'player: name alone, drawn-out scream ("JAGRRRR!")',
    'p181': 'player: "Now Jagr!"',
    'p182': 'player: "Now Jagr", calmer',
    'p008': 'team: "Tonight from Detroit!" (city, match intro)',
    'p009': 'team: "The Detroit Red Wings" (city + name)',
    'p011': 'team: "The Detroit Red Wings!" (city + name, ending a sentence)',
    'p013': 'team: "FOR THE RED WINGS!" (a goal for them)',
    'p014': 'team: "For your Detroit Red Wings!" (home crowd)',
    'p022': 'team: "THE RED WINGS!" opening a call',
    'p054': 'team: "THE RED WINGS!" closing a call',
    'p093': 'team: "THE RED WINGS!" opening a call',
    'p332': 'team: "The Red Wings" opening a call, calmer',
    'p065': 'team: "Welcome to Detroit!" (city)',
}


_STEPS = (7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
          107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
          796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
          4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
          20350, 22385, 24623, 27086, 29794, 32767)
_IDX = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)


def decode_clip(dat_path, offset):
    """one bank clip (RIFF, Xbox ADPCM 0x69, mono) -> (rate, 16-bit PCM bytes); the same as xadpcm.c"""
    with open(dat_path, 'rb') as fh:
        fh.seek(offset)
        head = fh.read(8)
        if head[:4] != b'RIFF':
            raise ValueError('no clip at %d' % offset)
        riff = head + fh.read(struct.unpack_from('<I', head, 4)[0])
    p, rate, ba, nfact, data = 12, 22050, 36, 0, b''
    while p + 8 <= len(riff):
        cid, cs = riff[p:p + 4], struct.unpack_from('<I', riff, p + 4)[0]
        c = riff[p + 8:p + 8 + cs]
        if cid == b'fmt ':
            rate, ba = struct.unpack_from('<I', c, 4)[0], struct.unpack_from('<H', c, 12)[0]
        elif cid == b'fact':
            nfact = struct.unpack_from('<I', c)[0]
        elif cid == b'data':
            data = c
        p += 8 + cs + (cs & 1)
    out = []
    for b0 in range(0, len(data) - ba + 1, ba):
        pred, idx = struct.unpack_from('<h', data, b0)[0], min(data[b0 + 2], 88)
        out.append(pred)
        for byte in data[b0 + 4:b0 + ba]:
            for n in (byte & 15, byte >> 4):
                st = _STEPS[idx]
                d = st >> 3
                if n & 4: d += st
                if n & 2: d += st >> 1
                if n & 1: d += st >> 2
                pred = max(-32768, min(32767, pred - d if n & 8 else pred + d))
                idx = max(0, min(88, idx + _IDX[n]))
                out.append(pred)
    if nfact and nfact < len(out):
        out = out[:nfact]
    return rate, struct.pack('<%dh' % len(out), *out)


def label_at(h, name):
    i = h.find(name.encode())
    return -1 if i < 0 else i + 16


def read_hdr(path):
    h = open(path, 'rb').read()
    H = struct.unpack_from('<26I', h, 0x100)
    sents = []
    for i in range(H[2]):
        off, _ptr, fl, n = struct.unpack_from('<IIHH', h, H[1] + 12 * i)
        sents.append({'flags': fl, 'parts': list(struct.unpack_from('<%dH' % n, h, H[4] + off))})
    parts = []
    for i in range(H[7]):
        eo, n, fl = struct.unpack_from('<IHH', h, H[6] + 8 * i)
        parts.append({'elem': eo // 12, 'count': n, 'flags': fl})
    pe, qt, qe = H[9], label_at(h, 'QLKP TABL'), label_at(h, 'QLKP ELEM')
    nelem = (qt - 16 - pe) // 12
    elems = [struct.unpack_from('<IIH', h, pe + 12 * i) for i in range(nelem)]
    lookups = []
    for k in range((qe - 16 - qt) // 8):
        o, n = struct.unpack_from('<II', h, qt + 8 * k)
        if o == 0xCDCDCDCD:
            break
        lookups.append(list(struct.unpack_from('<%dH' % n, h, qe + o)))
    caches = []
    ct, ce = label_at(h, 'CACH TABL'), label_at(h, 'CACH ELEM')
    if ct > 0:
        k = 0
        while True:
            o, n, key = struct.unpack_from('<IHH', h, ct + 8 * k)
            if o == 0xCDCDCDCD or ct + 8 * k >= ce - 16:
                break
            q = (key >> 10) & 7
            caches.append({'part': key & 0x3FF, 'qlkp': q, 'kind': LOOKUP_KIND.get(q, 'q%d' % q),
                           'clips': [struct.unpack_from('<II', h, ce + o + 12 * j) for j in range(n)]})
            k += 1
    return {'sentences': sents, 'parts': parts, 'elems': elems, 'lookups': lookups, 'caches': caches}


def fe_names():
    pb, tb = open(os.path.join(FE, 'players.db'), 'rb').read(), open(os.path.join(FE, 'teams.db'), 'rb').read()
    txt = lambda r, o, n: r[o:o + n].split(b'\0')[0].decode('latin-1').replace('\xae', '').replace('\x99', '').strip()
    players = {}
    for i in range(len(pb) // 140):
        r = pb[i * 140:(i + 1) * 140]
        players[struct.unpack_from('<H', r, 0)[0]] = (txt(r, 21, 16) + ' ' + txt(r, 4, 16)).strip()
    teams = {}
    for i in range(len(tb) // 216):
        r = tb[i * 216:(i + 1) * 216]
        teams[struct.unpack_from('<I', r, 0)[0]] = (txt(r, 4, 32) + ' ' + txt(r, 36, 32)).strip()
    return players, teams


def safe(s):
    return ''.join(c if c.isalnum() else '_' for c in s).strip('_')


def ids(arg):
    return [int(x) for x in arg.split(',') if x.strip()] if arg else []


def main(argv):
    out = argv[0]
    opt = {argv[i]: argv[i + 1] if i + 1 < len(argv) and not argv[i + 1].startswith('--') else True
           for i in range(1, len(argv)) if argv[i].startswith('--')}
    exe = opt.get('--decoder', os.path.join(out, 'xadpcm.exe'))
    bank = opt.get('--bank', 'BaSpeech')
    b = read_hdr(os.path.join(SOUND, bank + '.hdr'))
    pnames, tnames = fe_names()
    root = os.path.join(out, bank)
    jobs, manifest = [], {'bank': bank, 'generic': [], 'lookup': [], 'sentences': b['sentences'],
                          'cache_contexts': [{'context': 'p%03d' % c['part'], 'kind': c['kind'], 'ids': len(c['clips']),
                                              'sounds_like': CONTEXTS.get('p%03d' % c['part'], '')}
                                             for c in b['caches']]}
    used_in = {}
    for si, s in enumerate(b['sentences']):
        for p in s['parts']:
            used_in.setdefault(p, []).append(si)
    if not opt.get('--no-generic'):
        for pi, p in enumerate(b['parts']):
            if p['flags'] & 0x4000:
                continue                        # a name slot: its clips come from the caches
            d = os.path.join(root, 'generic', 'p%03d' % pi)
            os.makedirs(d, exist_ok=True)
            for v in range(p['count']):
                off, size, tag = b['elems'][p['elem'] + v]
                if tag != 60:
                    continue
                f = os.path.join(d, 'v%02d.wav' % v)
                jobs.append((off, f))
                manifest['generic'].append({'file': os.path.relpath(f, root).replace('\\', '/'), 'part': pi,
                                            'take': v, 'sentences': used_in.get(pi, [])})
    want = {'player': ids(opt.get('--players')), 'team': ids(opt.get('--teams')), }
    for c in b['caches']:
        keys = b['lookups'][c['qlkp']]
        for j, key in enumerate(keys):
            if key not in want.get(c['kind'], []):
                continue
            name = pnames.get(key) if c['kind'] == 'player' else tnames.get(key)
            d = os.path.join(root, c['kind'] + 's', '%04d_%s' % (key, safe(name or 'unknown')))
            os.makedirs(d, exist_ok=True)
            f = os.path.join(d, 'p%03d.wav' % c['part'])
            jobs.append((c['clips'][j][0], f))
            manifest['lookup'].append({'file': os.path.relpath(f, root).replace('\\', '/'), 'kind': c['kind'],
                                       'id': key, 'name': name, 'context': 'p%03d' % c['part'],
                                       'sounds_like': CONTEXTS.get('p%03d' % c['part'], ''), 'sentences': used_in.get(c['part'], [])})
    os.makedirs(root, exist_ok=True)
    old = os.path.join(root, 'manifest.json')
    if opt.get('--no-generic') and os.path.exists(old):    # a names-only run keeps the generic list
        manifest['generic'] = json.load(open(old, encoding='utf-8')).get('generic', [])
    jl = os.path.join(root, 'jobs.txt')
    with open(jl, 'w', encoding='utf-8') as fh:
        fh.writelines('%d %s\n' % j for j in jobs)
    subprocess.run([exe, os.path.join(SOUND, bank + '.dat'), jl], check=True)
    os.remove(jl)
    with open(os.path.join(root, 'manifest.json'), 'w', encoding='utf-8') as fh:
        json.dump(manifest, fh, indent=1)
    print('%d generic, %d lookup clips -> %s' % (len(manifest['generic']), len(manifest['lookup']), root))


if __name__ == '__main__':
    main(sys.argv[1:])
