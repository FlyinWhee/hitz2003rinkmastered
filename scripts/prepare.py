"""Run the Hitz 2003 pipeline with project-local artifacts and checked stages."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def steps(XBE, OUT, GEN, META):
    """The stages: the disc's default.xbe in, the analysis in OUT, the generated C in GEN. The defaults
    are the repo's own folders; the player-side build (the public app) gives its own."""
    D, I, A = (OUT / name for name in ('disasm', 'identified', 'abi'))
    return [
    ('parse', ['tools.xbe_parser', XBE, '--json', str(META)]),
    ('disasm', ['tools.disasm', XBE, '--text-only', '--extra-sections', 'D3D,D3DX,XGRPH,DSOUND,WMADECXM,WMADEC,XPP', '--output', str(D), '--seed-functions', str(ROOT / 'analysis' / 'seeds_manual.json'), '-v']),
    ('identify', ['tools.func_id', XBE, '--functions', str(D / 'functions.json'), '--strings', str(D / 'strings.json'), '--xrefs', str(D / 'xrefs.json'), '--output', str(I)]),
    ('abi', ['tools.abi_analysis', XBE, '--disasm-dir', str(D), '--func-id-dir', str(I), '--output-dir', str(A), '-v']),
    # the recompiler reads the patched copy (scripts/xbe_patches.py: same-size operand changes only,
    # so the analysis of the original stays valid)
    ('recompile', ['tools.recomp', str(OUT / 'patched' / 'default.xbe'), '--all', '--split', '250', '--game-name', 'NHL Hitz 2003', '--disasm-dir', str(D), '--func-id-dir', str(I), '--abi-dir', str(A), '--gen-dir', str(GEN), '--exclude-manual', str(ROOT / 'native/src/recomp_manual.c'), '--output-dir', str(OUT / 'recomp')]),
]
STAGES = ['parse', 'disasm', 'identify', 'abi', 'recompile']


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--from-stage', choices=STAGES, default='parse')
    ap.add_argument('--xbe', default=str(ROOT / 'game_files/default.xbe'), help="the disc's default.xbe")
    ap.add_argument('--work', default=str(ROOT / 'analysis'), help='the analysis folder')
    ap.add_argument('--gen', default=str(ROOT / 'native/src/recomp/gen'), help='the generated C folder')
    args = ap.parse_args()
    XBE, OUT, GEN = args.xbe, Path(args.work), Path(args.gen)
    META = OUT / 'default_analysis.json' if args.work != str(ROOT / 'analysis') else ROOT / 'game_files/default_analysis.json'
    OUT.mkdir(parents=True, exist_ok=True)
    D = OUT / 'disasm'
    STEPS = steps(XBE, OUT, GEN, META)
    SEEDS = ROOT / 'analysis' / 'seeds_manual.json'   # in git: the same for every build
    import capstone
    print(f'Python {sys.version.split()[0]}, Capstone {capstone.__version__}', flush=True)
    seeds = json.loads(SEEDS.read_text())
    if not isinstance(seeds, list) or not seeds:
        raise ValueError('seeds_manual.json must be a nonempty list')
    metadata = json.loads(META.read_text()) if META.exists() else None
    code_ranges = [(int(s['virtual_addr'], 16), int(s['virtual_addr'], 16) + s['raw_size'])
                   for s in metadata['sections'] if s['executable'] and s['name'] != 'DOLBY'] if metadata else []
    for seed in seeds:
        address = int(seed['start'], 16)
        if code_ranges and not any(lo <= address < hi for lo, hi in code_ranges):
            raise ValueError(f"Seed {seed['start']} is outside file-backed Xbox CPU code; do not seed heap callback values")
    for name, argv in STEPS[[n for n, _ in STEPS].index(args.from_stage):]:
        gen = GEN
        unchanged = {}
        if name == 'recompile' and gen.exists():
            for path in gen.iterdir():
                if path.is_file():
                    stat = path.stat()
                    unchanged[path.name] = (hashlib.sha256(path.read_bytes()).digest(), stat.st_atime_ns, stat.st_mtime_ns)
        if name == 'recompile':
            sys.path.insert(0, str(ROOT / 'scripts'))
            import xbe_patches
            n = len(xbe_patches.apply(XBE, str(OUT / 'patched' / 'default.xbe')))
            print(f'xbe patches: {n} applied', flush=True)
        logpath = OUT / f'prepare_{name}.log'
        print(f'{name}: {logpath}', flush=True)
        with logpath.open('w', encoding='utf-8') as log:
            result = subprocess.run([sys.executable, '-u', str(ROOT / 'scripts/tool_runner.py'), *argv], cwd=ROOT / 'tools/xboxrecomp', stdout=log, stderr=subprocess.STDOUT)
        if result.returncode:
            print(logpath.read_text(encoding='utf-8', errors='replace')[-6000:], file=sys.stderr)
            return result.returncode
        if name == 'disasm':
            starts = {int(f['start'], 16) for f in json.loads((D / 'functions.json').read_text())}
            missing = [s['start'] for s in seeds if int(s['start'], 16) not in starts]
            if missing:
                raise RuntimeError(f'Discovery missed required seeds: {missing}')
        if name == 'recompile':
            import gen_patches   # scripts/gen_patches.py: edits to the generated C
            print(f'generated-C patches: {gen_patches.apply(str(GEN))} applied', flush=True)
            # The upstream writer rewrites every chunk. Preserve timestamps
            # only for byte-identical output so an instruction-hook change
            # does not unnecessarily recompile all 80 chunks.
            for filename, (digest, atime, mtime) in unchanged.items():
                path = gen / filename
                if path.is_file() and hashlib.sha256(path.read_bytes()).digest() == digest:
                    os.utime(path, ns=(atime, mtime))
            dispatch = (GEN / 'recomp_dispatch.c').read_text(encoding='utf-8')
            missing = [s['start'] for s in seeds if f"0x{int(s['start'], 16):08X}u" not in dispatch]
            if missing:
                raise RuntimeError(f'Translation lost required dispatch entries: {missing}')
            # Test the emitted bodies too: basic-block lifting bypasses
            # lift_instruction for LOOP, which a standalone hook test misses.
            copy_targets = {0x4BC23, 0x4BC53, 0x4BCE5, 0x4BD09, 0x4BD2D}
            for path in gen.glob('recomp_*.c'):
                body = path.read_text(encoding='utf-8')
                copy_targets = {va for va in copy_targets if
                    f'if ((ecx != 0) && (1)) goto loc_{va:08X};' not in body}
                if not copy_targets:
                    break
            if copy_targets:
                raise RuntimeError(f'MV30 copy loops lost their row-count fix: {sorted(copy_targets)}')
        print(f'{name}: complete', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
