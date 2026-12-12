"""A short, clean, representative set of one speaker's clips (a recording script / voice reference).

usage: <venv python> refset.py <bank dir> <out dir> [--seconds 210] [--speaker pbp]
Picks from speakers.tsv (part_label == speaker) and the name clips:
  - clean: no clipping run, voiceprint close to the speaker's (sim_to_pbp), 2-9 s long
  - representative: energy spread (calm / lively / shout by loudness thirds, about 45/35/20 % of the
    time), one take per phrase (part), parts spread over the bank, plus a few name calls
Writes reference_N.wav (a few files of ~50 s, clips back to back, no added pauses) and reference.txt
(file, start s, length s, energy, clip, words).
"""
import csv
import os
import shutil
import struct
import sys
import wave

import numpy as np

SHARE = {'calm': 0.45, 'lively': 0.35, 'shout': 0.20}
NAMES_SECONDS = 15


def load(path):
    with wave.open(path) as w:
        return w.getframerate(), np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(np.float32)


def main(root, out, seconds=210.0, speaker='pbp'):
    rows = list(csv.DictReader(open(os.path.join(root, 'speakers.tsv'), encoding='utf-8'), delimiter='\t'))
    words = {}
    tp = os.path.join(root, 'transcripts.tsv')
    if os.path.exists(tp):
        for ln in open(tp, encoding='utf-8'):
            f, _, t = ln.rstrip('\n').split('\t', 2)
            words[f] = t
    cand = []
    for r in rows:
        if r['part_label'] != speaker:
            continue
        rate, x = load(os.path.join(root, r['file']))
        secs = len(x) / rate
        if not 2.0 <= secs <= 9.0:
            continue
        clip = np.abs(x) >= 32600
        if np.any(clip[:-2] & clip[1:-1] & clip[2:]):          # 3+ samples pinned: clipped
            continue
        voiced = x[np.abs(x) > 0.02 * 32768]
        rms = float(np.sqrt(np.mean(voiced ** 2))) if len(voiced) else 0
        cand.append({'file': r['file'], 'part': r['part'], 'secs': secs, 'sim': float(r['sim_to_pbp']), 'rms': rms})
    rms = np.array([c['rms'] for c in cand])
    lo, hi = np.percentile(rms, [33, 67])
    for c in cand:
        c['energy'] = 'calm' if c['rms'] < lo else 'shout' if c['rms'] > hi else 'lively'
    # shouts are allowed a lower voiceprint score (screaming moves it), others must be typical
    sims = np.array([c['sim'] for c in cand])
    floor = {'calm': np.percentile(sims, 50), 'lively': np.percentile(sims, 50), 'shout': np.percentile(sims, 25)}
    body = seconds - NAMES_SECONDS
    picked, used_parts = [], set()
    for energy, share in SHARE.items():
        pool = sorted((c for c in cand if c['energy'] == energy and c['sim'] >= floor[energy]),
                      key=lambda c: -c['sim'])
        # spread over the bank: walk parts in order, best take per part, every k-th part
        best = {}
        for c in pool:
            best.setdefault(c['part'], c)
        parts = sorted(best)
        budget, t = body * share, 0.0
        step = max(1, len(parts) // max(1, int(budget / 4.0)))
        for p in parts[::step] + parts:
            c = best[p]
            if p in used_parts or t + c['secs'] > budget:
                continue
            picked.append(c)
            used_parts.add(p)
            t += c['secs']
    # a few name calls, only from the contexts whose voiceprint matches the speaker: the team intros
    # do (0.7+); the full-name call p066 does not (0.4-0.55: another voice or a very different
    # delivery; Fish flagged it as a second speaker, 2026-12-12)
    names = sorted(f for f in words if f.startswith('teams/') and f.endswith(('p008.wav', 'p014.wav', 'p009.wav')))
    t = 0.0
    for f in names:
        rate, x = load(os.path.join(root, f))
        if t + len(x) / rate > NAMES_SECONDS:
            continue
        picked.append({'file': f, 'part': f.split('/')[-1][:-4], 'secs': len(x) / rate, 'energy': 'name'})
        t += len(x) / rate
    picked.sort(key=lambda c: c['file'])
    # a few files, clips back to back (no added pauses), each about the same length
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)
    total = sum(c['secs'] for c in picked)
    nfiles = max(1, round(total / 50))
    groups, t = [[] for _ in range(nfiles)], 0.0
    for c in picked:
        groups[min(nfiles - 1, int(t / (total / nfiles)))].append(c)
        t += c['secs']
    with open(os.path.join(out, 'reference.txt'), 'w', encoding='utf-8') as fh:
        for gi, g in enumerate(groups, 1):
            name, pos = 'reference_%d.wav' % gi, 0.0
            with wave.open(os.path.join(out, name), 'wb') as w:
                w.setnchannels(1), w.setsampwidth(2), w.setframerate(22050)
                for c in g:
                    w.writeframes(load(os.path.join(root, c['file']))[1].astype(np.int16).tobytes())
                    fh.write('%s\t%.2f\t%.2f\t%s\t%s\t%s\n' % (name, pos, c['secs'], c['energy'], c['file'],
                                                             words.get(c['file'], '')))
                    pos += c['secs']
    total = sum(c['secs'] for c in picked)
    by = {}
    for c in picked:
        by[c['energy']] = by.get(c['energy'], 0) + c['secs']
    print('%d clips, %.1f s %s, %d from bank parts' % (len(picked), total, {k: round(v) for k, v in by.items()},
                                                       len(used_parts)))
    return [c['file'] for c in picked if c['file'] not in words]


if __name__ == '__main__':
    a = sys.argv[1:]
    opt = {a[i]: a[i + 1] for i in range(len(a) - 1) if a[i].startswith('--')}
    pos = [x for i, x in enumerate(a) if not x.startswith('--') and not (i and a[i - 1].startswith('--'))]
    missing = main(pos[0], pos[1], float(opt.get('--seconds', 210)), opt.get('--speaker', 'pbp'))
    print('no words yet:', len(missing))
    with open(os.path.join(pos[1], 'missing.txt'), 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(missing))
