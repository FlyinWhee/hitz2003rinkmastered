"""Who speaks each extracted clip: the play-by-play announcer or someone else (colour man, ...).

usage: <venv python> speakers.py <bank dir> [k=3]
1. ECAPA speaker embedding per clip (speechbrain/spkrec-ecapa-voxceleb, CPU), cached in embeddings.npz
2. the play-by-play reference = the mean embedding of the name clips (players/, teams/: names are his)
3. k-means (cosine) over the generic clips; each cluster's similarity to the reference is reported
4. every part takes its takes' majority (one part = one phrase, one speaker), smoothed over the bank's
   speaker blocks; mixed parts are listed
Writes <bank>/speakers.tsv: file, part, sim_to_pbp, cluster, clip_label, part_label, part_agree.
"""
import collections
import os
import sys
import wave

import numpy as np
import torch
from speechbrain.inference.speaker import EncoderClassifier
from speechbrain.utils.fetching import LocalStrategy


def load16k(path):
    with wave.open(path) as w:
        rate, raw = w.getframerate(), w.readframes(w.getnframes())
    x = np.frombuffer(raw, '<i2').astype(np.float32) / 32768
    y = np.interp(np.arange(0, len(x), rate / 16000), np.arange(len(x)), x).astype(np.float32)
    return np.pad(y, (0, max(0, 8000 - len(y))))     # tiny clips: pad to 0.5 s (the encoder needs frames)


def embed_all(root, files):
    cache = os.path.join(root, 'embeddings.npz')
    have = {}
    if os.path.exists(cache):
        z = np.load(cache, allow_pickle=True)
        have = dict(zip(z['files'], z['emb']))
    todo = [f for f in files if f not in have]
    if todo:
        enc = EncoderClassifier.from_hparams('speechbrain/spkrec-ecapa-voxceleb',
                                             savedir=os.path.join(root, '..', '.models', 'ecapa'),
                                             local_strategy=LocalStrategy.COPY)  # Windows: no symlinks
        for i, f in enumerate(todo):
            with torch.no_grad():
                e = enc.encode_batch(torch.from_numpy(load16k(os.path.join(root, f)))[None])
            have[f] = e.squeeze().numpy()
            if i % 500 == 0:
                print('embedded %d/%d' % (i, len(todo)), flush=True)
                np.savez(cache, files=np.array(list(have)), emb=np.stack(list(have.values())))
        np.savez(cache, files=np.array(list(have)), emb=np.stack(list(have.values())))
    E = np.stack([have[f] for f in files])
    return E / np.linalg.norm(E, axis=1, keepdims=True)


def kmeans(X, k, iters=50, seed=0):
    rng = np.random.default_rng(seed)
    C = X[rng.choice(len(X), k, replace=False)]
    for _ in range(iters):
        lab = np.argmax(X @ C.T, axis=1)
        C = np.stack([X[lab == j].mean(0) if np.any(lab == j) else C[j] for j in range(k)])
        C /= np.linalg.norm(C, axis=1, keepdims=True)
    return lab, C


def main(root, k='3'):
    k = int(k)
    files = []
    for d, _, fs in os.walk(root):
        files += [os.path.relpath(os.path.join(d, f), root).replace('\\', '/') for f in fs if f.endswith('.wav')]
    files.sort()
    E = embed_all(root, files)
    names = np.array([f.startswith(('players/', 'teams/')) for f in files])
    gen = np.array([f.startswith('generic/') for f in files])
    ref = E[names].mean(0)
    ref /= np.linalg.norm(ref)
    sim = E @ ref
    print('name clips sim to their own mean: min %.2f median %.2f' % (sim[names].min(), np.median(sim[names])))
    lab, C = kmeans(E[gen], k)
    order = np.argsort(-(C @ ref))                      # cluster 0 = closest to play-by-play
    rank = {c: i for i, c in enumerate(order)}
    for c in order:
        n = int((lab == c).sum())
        print('cluster %d: %d clips, centroid sim to pbp %.2f' % (rank[c], n, C[c] @ ref))
    gfiles = [f for f, g in zip(files, gen) if g]
    clust = [rank[c] for c in lab]
    part = [f.split('/')[1] for f in gfiles]
    votes = collections.defaultdict(collections.Counter)
    for p, c in zip(part, clust):
        votes[p][c] += 1
    # a part takes its takes' majority, then runs of 1-2 parts against both neighbours follow them:
    # the bank stores one speaker's session after another, and shouted takes ("SCORES!", "GO!")
    # pull a voiceprint off its speaker, so a lone flip is a misfiled shout, not a speaker change
    plist = sorted(votes)
    plab = ['pbp' if votes[p][0] * 2 >= sum(votes[p].values()) else 'other' for p in plist]
    i = 0
    while i < len(plab):
        j = i
        while j < len(plab) and plab[j] == plab[i]:
            j += 1
        if j - i <= 2 and i > 0 and j < len(plab) and plab[i - 1] == plab[j]:
            plab[i:j] = [plab[j]] * (j - i)
        i = j
    block = dict(zip(plist, plab))
    runs = [(plist[0], plab[0])] + [(p, l) for p, l, k in zip(plist[1:], plab[1:], plab) if l != k]
    print('speaker blocks (first part, label):', runs)
    out = os.path.join(root, 'speakers.tsv')
    gsim = sim[gen]
    with open(out, 'w', encoding='utf-8') as fh:
        fh.write('file\tpart\tsim_to_pbp\tcluster\tclip_label\tpart_label\tpart_agree\n')
        for f, p, s, c in zip(gfiles, part, gsim, clust):
            top, n = votes[p].most_common(1)[0]
            agree = n / sum(votes[p].values())
            fh.write('%s\t%s\t%.3f\t%d\t%s\t%s\t%.2f\n' % (f, p, s, c, 'pbp' if c == 0 else 'other',
                                                         block[p], agree))
    mixed = sorted((p for p, v in votes.items() if v.most_common(1)[0][1] / sum(v.values()) < 0.8 and sum(v.values()) > 1))
    print('parts with mixed clusters (<80%% agree): %d %s' % (len(mixed), mixed[:40]))
    print('->', out)


if __name__ == '__main__':
    main(*sys.argv[1:])
