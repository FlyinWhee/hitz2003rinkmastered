"""Drift check between this fork's code and its docs (docs/ENHANCEMENTS.md, docs/DEVELOPING.md,
CLAUDE.md).

    python scripts/docs_check.py          report gaps (exit 1 if any) and files changed since review
    python scripts/docs_check.py --mark   record HEAD as reviewed (first line of ENHANCEMENTS.md)

Checks:
  * every RECOMP_* name added since upstream (BASE) and read with getenv is documented
  * every settings.ini key read with a literal section/key is in the docs as `[section] key`
  * every sub_XXXXXXXX_enter hook in recomp_manual.c is in the docs
  * every in-game RECOMP SETTINGS row label (gm_label) is in the docs
  * every file named in backticks in the docs exists somewhere in the repo
  * lists the source files changed since the reviewed commit (informational)
See docs/DEVELOPING.md, "Keeping the docs current".
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = '9e8968b'                      # upstream commit this fork starts from
DOCS = ['docs/ENHANCEMENTS.md', 'docs/DEVELOPING.md', 'CLAUDE.md']
MARK_DOC = 'docs/ENHANCEMENTS.md'
MARK_RE = re.compile(r'<!-- docs-reviewed-at: (\S+)')
CODE_DIRS = ['native/src', 'native/overrides', 'scripts', 'native/CMakeLists.txt']
SKIP = ('native/src/recomp/gen/',)
SRC_EXT = ('.c', '.h', '.py', '.bat', '.txt', '.ps1', '.html', '.js')
# names that look like environment variables but are not, or are upstream's and only
# mentioned in comments we added
IGNORE_ENV = {'RECOMP_EVENT', 'RECOMP_FRAME_PROFILE', 'RECOMP_PB_IDLE_WAIT_US', 'RECOMP_PRESENT_HZ'}


def git(*args):
    return subprocess.run(['git', *args], cwd=ROOT, capture_output=True, text=True,
                          encoding='utf-8', errors='replace').stdout


def tracked_and_new():
    out = git('ls-files', '--cached', '--others', '--exclude-standard')
    return [f for f in out.splitlines() if f]


def code_files(files):
    for f in files:
        if f.startswith(SKIP) or not f.endswith(SRC_EXT):
            continue
        if any(f == d or f.startswith(d + '/') for d in CODE_DIRS) or f.endswith('.bat'):
            yield f


def read(path):
    try:
        with open(os.path.join(ROOT, path), encoding='utf-8', errors='replace') as fh:
            return fh.read()
    except OSError:
        return ''


ENV_READ = re.compile(r'getenv\(\s*"(RECOMP_[A-Z0-9_]+)"')


def env_vars_now(files):
    found = {}
    for f in code_files(files):
        for m in ENV_READ.finditer(read(f)):
            found.setdefault(m.group(1), f)
    return found


def env_vars_at_base():
    out = git('grep', '-h', '-o', '-E', r'getenv\(\s*"RECOMP_[A-Z0-9_]+"', BASE, '--',
              'native/src', 'native/overrides', 'scripts')
    return set(re.findall(r'RECOMP_[A-Z0-9_]+', out))


INI_PATTERNS = [
    re.compile(r'cfg_get(?:_s)?\(\s*"(\w+)"\s*,\s*"(\w+)"'),            # cfg_get_s("post", "ssao", ..)
    re.compile(r'GetPrivateProfile\w+\(\s*L?"(\w+)"\s*,\s*L?"(\w+)"'),
    re.compile(r'WritePrivateProfile\w+\(\s*L?"(\w+)"\s*,\s*L?"(\w+)"'),
]
INI_DISPLAY = re.compile(r'\bcfg_(?:get|set)\(\s*"(\w+)"')               # cfg_get("msaa", ..) = [display]


def ini_keys(files):
    keys = {}
    for f in code_files(files):
        if not f.endswith('.c'):
            continue
        s = read(f)
        for pat in INI_PATTERNS:
            for m in pat.finditer(s):
                keys.setdefault((m.group(1), m.group(2)), f)
        for m in INI_DISPLAY.finditer(s):
            keys.setdefault(('display', m.group(1)), f)
    return keys


def hooks():
    s = read('native/src/recomp_manual.c')
    enter = re.findall(r'\bvoid\s+(sub_[0-9A-Fa-f]{8}_enter)\s*\(', s)
    wrapped = re.findall(r'^extern void (sub_[0-9A-Fa-f]{8})_gen\(void\);', s, re.M)   # sub_X wraps sub_X_gen
    return sorted(set(enter) | set(wrapped))


def menu_labels():
    s = read('native/src/backend_d3d11.c')
    m = re.search(r'static const char \*gm_label\(int it\)\s*\{(.*?)\n\}', s, re.S)
    if not m:
        return None
    return sorted({l.rstrip(':') for l in re.findall(r'return "([^"]+)"', m.group(1)) if l})


BACKTICK = re.compile(r'`([^`\s]+)`')
PATHLIKE = re.compile(r'^[\w./\\-]+\.(c|h|py|bat|md|txt|ps1|html|inc|fng|cmn)$', re.I)


def doc_paths(doc_text, files):
    names = {os.path.basename(f).lower() for f in files}
    full = {f.lower() for f in files}
    missing = []
    for tok in BACKTICK.findall(doc_text):
        tok = tok.rstrip('.,;:)')
        if not PATHLIKE.match(tok) or tok.lower().endswith(('.fng', '.cmn')):
            continue                      # .fng/.cmn are disc files, not repo files
        t = tok.replace('\\', '/').lower()
        if '/' in t:
            if t not in full and not any(f.endswith('/' + t) for f in full):
                missing.append(tok)
        elif t not in names:
            missing.append(tok)
    return sorted(set(missing))


def reviewed_at():
    first = read(MARK_DOC).splitlines()[:1]
    m = MARK_RE.match(first[0]) if first else None
    return m.group(1) if m else None


def changed_since(sha, files):
    if not sha or sha == 'HEAD':
        return None
    out = git('diff', '--name-only', sha, '--')       # committed and uncommitted changes
    out += git('ls-files', '--others', '--exclude-standard')
    changed = sorted(set(f for f in out.splitlines() if f))
    return [f for f in changed if f in set(code_files(changed)) or f.endswith('CMakeLists.txt')]


def mark():
    sha = git('rev-parse', '--short', 'HEAD').strip()
    path = os.path.join(ROOT, MARK_DOC)
    with open(path, encoding='utf-8') as fh:
        lines = fh.read().split('\n')
    line = f'<!-- docs-reviewed-at: {sha} (see scripts/docs_check.py --mark) -->'
    if lines and MARK_RE.match(lines[0]):
        lines[0] = line
    else:
        lines.insert(0, line)
    with open(path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'marked {MARK_DOC} as reviewed at {sha}')


def main():
    if '--mark' in sys.argv[1:]:
        mark()
        return 0
    files = tracked_and_new()
    docs = '\n'.join(read(d) for d in DOCS)
    problems = []

    base = env_vars_at_base()
    for name, where in sorted(env_vars_now(files).items()):
        if name in base or name in IGNORE_ENV:
            continue
        if not re.search(re.escape(name) + r'(?![A-Z0-9_])', docs):
            problems.append(f'MISSING env var {name} ({where})')

    for (sec, key), where in sorted(ini_keys(files).items()):
        if f'[{sec}] {key}' not in docs:
            problems.append(f'MISSING settings key [{sec}] {key} ({where})')

    for h in hooks():
        if h not in docs:
            problems.append(f'MISSING hook {h} (native/src/recomp_manual.c)')

    labels = menu_labels()
    if labels is None:
        problems.append('STALE check: gm_label not found in backend_d3d11.c (update docs_check.py)')
    else:
        for l in labels:
            if l not in docs:
                problems.append(f'MISSING menu row "{l}" (gm_label)')

    for d in DOCS:
        for p in doc_paths(read(d), files):
            problems.append(f'STALE path `{p}` in {d}')

    for p in problems:
        print(p)
    sha = reviewed_at()
    changed = changed_since(sha, files)
    if sha in (None, 'HEAD'):
        print(f'note: {MARK_DOC} has no reviewed commit yet; run with --mark after reviewing')
    elif changed:
        print(f'\nchanged since the docs were reviewed at {sha} (reread these, then --mark):')
        for f in changed:
            print('  ' + f)
    else:
        print(f'\nno source changes since the docs were reviewed at {sha}')
    print(f'\n{len(problems)} gap(s)' if problems else '\ndocs cover the code: no gaps')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
