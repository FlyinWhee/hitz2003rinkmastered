"""Print one CHANGELOG.md section: the notes of a release.

    python scripts/release_notes.py 1.0.1            # the full notes (the GitHub release's text), Markdown
    python scripts/release_notes.py --short 1.0.1    # summary + highlights, plain text (the app's update notice)
    python scripts/release_notes.py --release 1.0.1  # the same as the first, but fails unless the section is dated

CHANGELOG.md is the single source: the website's Releases page is built from the same file (site/_page.py),
and the Public app workflow (.github/workflows/app-public.yml) runs this for the release and its feed.json.
docs/RELEASING.md has the whole routine.
"""
import os, sys

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'CHANGELOG.md')
UNDATED = ('in development', 'unreleased', '')

def parse(version, path=PATH):
    """(date, summary, highlights, body lines) of one section, or None"""
    found, fence = None, False
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('```'):
            fence = not fence
            continue
        if fence:
            continue
        if line.startswith('## '):
            if found:
                break
            ver, _, date = line[3:].partition('|')
            if ver.strip() == version:
                found = [date.strip(), '', [], []]
            continue
        if not found:
            continue
        if line.startswith('> '):
            found[1] = line[2:].strip()
        elif line.startswith('Highlights:'):
            found[2] = [h.strip() for h in line[11:].split('·') if h.strip()]
        else:
            found[3].append(line)
    return found

def full(sec):
    date, summary, hl, body = sec
    out = [summary, ''] if summary else []
    if hl:
        out += ['**Highlights:** ' + ' · '.join(hl), '']
    out.append('\n'.join(body).strip())
    text = '\n'.join(out).strip()
    while '\n\n\n' in text:
        text = text.replace('\n\n\n', '\n\n')
    return text + '\n'

def short(sec):
    date, summary, hl, body = sec
    return (summary + (' New: ' + ', '.join(hl) + '.' if hl else '')).strip()

if __name__ == '__main__':
    args = sys.argv[1:]
    mode = args.pop(0) if args and args[0].startswith('--') else ''
    if len(args) != 1 or mode not in ('', '--short', '--release'):
        sys.exit(__doc__)
    sec = parse(args[0])
    if not sec:
        sys.exit('no section "## %s | ..." in CHANGELOG.md' % args[0])
    if mode == '--release' and sec[0].lower() in UNDATED:
        sys.exit('CHANGELOG.md: section %s is still "%s"; put the release date there first' % (args[0], sec[0]))
    sys.stdout.reconfigure(encoding='utf-8')
    sys.stdout.write(short(sec) + '\n' if mode == '--short' else full(sec))
