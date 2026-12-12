"""Transcribe extracted SPEECHMAN clips with faster-whisper (CPU) into <bank>/transcripts.tsv.

usage: <venv python> transcribe.py <bank dir> [model=small.en]
Resumable: clips already in transcripts.tsv are skipped. Columns: file, seconds, text.
"""
import os
import sys
import wave

import numpy as np

from faster_whisper import WhisperModel


def main(root, model='small.en'):
    out = os.path.join(root, 'transcripts.tsv')
    done = set()
    if os.path.exists(out):
        with open(out, encoding='utf-8') as fh:
            done = {ln.split('\t', 1)[0] for ln in fh}
    files = []
    for d, _, fs in os.walk(root):
        files += [os.path.relpath(os.path.join(d, f), root).replace('\\', '/') for f in fs if f.endswith('.wav')]
    files = sorted((f for f in files if f not in done), key=lambda f: (f.startswith('generic/'), f))  # names first
    m = WhisperModel(model, device='cpu', compute_type='int8', cpu_threads=os.cpu_count())
    with open(out, 'a', encoding='utf-8') as fh:
        for i, f in enumerate(files):
            p = os.path.join(root, f)
            with wave.open(p) as w:
                rate, raw = w.getframerate(), w.readframes(w.getnframes())
            x = np.frombuffer(raw, '<i2').astype(np.float32) / 32768
            secs = len(x) / rate
            # 16 kHz for Whisper (decoding the file through PyAV breaks on PyAV 15)
            x = np.interp(np.arange(0, len(x), rate / 16000), np.arange(len(x)), x).astype(np.float32)
            segs, _ = m.transcribe(x, language='en', beam_size=5, vad_filter=False,
                                   condition_on_previous_text=False)
            text = ' '.join(s.text.strip() for s in segs).replace('\t', ' ')
            fh.write('%s\t%.2f\t%s\n' % (f, secs, text))
            if i % 50 == 0:
                fh.flush()
                print('%d/%d %s: %s' % (i, len(files), f, text), flush=True)


if __name__ == '__main__':
    main(*sys.argv[1:])
