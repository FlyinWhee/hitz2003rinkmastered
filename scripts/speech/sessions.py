"""Recording sessions: the announcer's clips joined into a few long listen-and-repeat WAVs, and the
recorded takes cut back into clips.

  build: python sessions.py build <bank dir> <out dir> [--minutes 60] [--speaker pbp]
  split: python sessions.py split <out dir>/session_01.json <your take.wav> <clips dir> [--offset S]

A session plays, for each clip: a short soft tick, the original take, then a silent window
(take length x 1.3 + 0.8 s) to say the line in.  Record your voice on its own track while the
session plays (any DAW, from the session's first sample), export the take, and `split` cuts each
window out by the timeline in session_NN.json, trimmed of silence, into the bank's own layout
(generic/pNNN/vNN.wav), at your take's sample rate.  --offset shifts the cut (seconds; positive if
your recording started late).  session_NN.labels.txt is an Audacity label track of the windows
(File > Import > Labels) with the original's words; session_NN.csv has the same for other tools.

Clips come from <bank>/manifest.json; only parts that speakers.py labelled as the play-by-play
announcer (part_label, --speaker) are used, ordered by part so related lines sit together.  The
names (players/, teams/) go in a last session of their own.
"""
import csv
import json
import math
import os
import struct
import sys
import wave

RATE = 22050
TICK, PRE, POST = 0.12, 0.30, 0.40          # tick length, gap before the take, gap after it
WINDOW = (1.3, 0.8)                          # repeat window = take * 1.3 + 0.8 s


def read(path):
    with wave.open(path) as w:
        return w.getframerate(), w.getnchannels(), w.readframes(w.getnframes())


def tick():
    n = int(TICK * RATE)
    return struct.pack('<%dh' % n, *(int(2500 * math.sin(2 * math.pi * 880 * i / RATE) * (1 - i / n)) for i in range(n)))


def silence(sec):
    return b'\0\0' * int(sec * RATE)


def transcripts(root):
    t = {}
    p = os.path.join(root, 'transcripts.tsv')
    if os.path.exists(p):
        with open(p, encoding='utf-8') as fh:
            for ln in fh:
                f, _, text = ln.rstrip('\n').split('\t', 2)
                t[f] = text
    return t


def build(root, out, minutes=60, speaker='pbp'):
    man = json.load(open(os.path.join(root, 'manifest.json'), encoding='utf-8'))
    spk = {}
    sp = os.path.join(root, 'speakers.tsv')
    if not os.path.exists(sp):
        sys.exit('run speakers.py first: sessions only take the play-by-play announcer')
    with open(sp, encoding='utf-8') as fh:
        for r in csv.DictReader(fh, delimiter='\t'):
            spk[r['file']] = r['part_label']
    words = transcripts(root)
    gen = [g['file'] for g in man['generic'] if spk.get(g['file']) == speaker]
    names = sorted(x['file'] for x in man['lookup'])
    os.makedirs(out, exist_ok=True)
    groups, cur, cur_len = [], [], 0.0
    for f in gen:
        r, _, raw = read(os.path.join(root, f))
        secs = len(raw) / 2 / r
        need = TICK + PRE + secs + POST + secs * WINDOW[0] + WINDOW[1]
        if cur and cur_len + need > minutes * 60:
            groups.append(cur)
            cur, cur_len = [], 0.0
        cur.append(f)
        cur_len += need
    if cur:
        groups.append(cur)
    if names:
        groups.append(names)
    tk = tick()
    for gi, files in enumerate(groups, 1):
        stem = os.path.join(out, 'session_%02d' % gi)
        timeline, t = [], 0.0
        with wave.open(stem + '.wav', 'wb') as w:
            w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
            for f in files:
                r, ch, raw = read(os.path.join(root, f))
                assert r == RATE and ch == 1, f
                secs = len(raw) / 2 / RATE
                win = secs * WINDOW[0] + WINDOW[1]
                ref0 = t + TICK + PRE
                rec0 = ref0 + secs + POST
                for chunk in (tk, silence(PRE), raw, silence(POST), silence(win)):
                    w.writeframes(chunk)
                t = rec0 + win
                timeline.append({'clip': f, 'ref_start': round(ref0, 3), 'ref_end': round(ref0 + secs, 3),
                                 'rec_start': round(rec0, 3), 'rec_end': round(rec0 + win, 3),
                                 'words': words.get(f, '')})
        json.dump({'rate': RATE, 'clips': timeline}, open(stem + '.json', 'w', encoding='utf-8'), indent=1)
        with open(stem + '.labels.txt', 'w', encoding='utf-8') as fh:
            for c in timeline:
                fh.write('%.3f\t%.3f\t%s | %s\n' % (c['rec_start'], c['rec_end'], c['clip'], c['words']))
        with open(stem + '.csv', 'w', newline='', encoding='utf-8') as fh:
            wr = csv.DictWriter(fh, fieldnames=list(timeline[0]))
            wr.writeheader(), wr.writerows(timeline)
        print('%s: %d clips, %.1f min' % (os.path.basename(stem), len(files), t / 60))


def split(session_json, take, dest, offset=0.0):
    s = json.load(open(session_json, encoding='utf-8'))
    r, ch, raw = read(take)
    x = struct.unpack('<%dh' % (len(raw) // 2), raw)
    if ch == 2:
        x = [(a + b) // 2 for a, b in zip(x[0::2], x[1::2])]
    n_ok = 0
    for c in s['clips']:
        a, b = int((c['rec_start'] + offset) * r), int((c['rec_end'] + offset) * r)
        seg = x[max(0, a):max(0, b)]
        if not seg:
            continue
        gate = max(map(abs, seg)) * 0.05
        i = next((k for k, v in enumerate(seg) if abs(v) > gate), 0)
        j = len(seg) - next((k for k, v in enumerate(reversed(seg)) if abs(v) > gate), 0)
        seg = seg[max(0, i - int(0.03 * r)):min(len(seg), j + int(0.06 * r))]
        p = os.path.join(dest, c['clip'])
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with wave.open(p, 'wb') as w:
            w.setnchannels(1), w.setsampwidth(2), w.setframerate(r)
            w.writeframes(struct.pack('<%dh' % len(seg), *seg))
        n_ok += 1
    print('%d clips -> %s' % (n_ok, dest))


def main(a):
    opt = {a[i]: a[i + 1] for i in range(len(a) - 1) if a[i].startswith('--')}
    pos = [x for i, x in enumerate(a) if not x.startswith('--') and not (i and a[i - 1].startswith('--'))]
    if pos[0] == 'build':
        build(pos[1], pos[2], float(opt.get('--minutes', 60)), opt.get('--speaker', 'pbp'))
    elif pos[0] == 'split':
        split(pos[1], pos[2], pos[3], float(opt.get('--offset', 0)))


if __name__ == '__main__':
    main(sys.argv[1:])
