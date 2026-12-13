"""Print one CHANGELOG.md section as GitHub release notes.

    python scripts/release_notes.py 1.0            # to the screen
    python scripts/release_notes.py 1.0 > notes.md # then: gh release create v1.0 ... --notes-file notes.md

CHANGELOG.md is the single source: the website's Releases page is built from the same file (site/_page.py).
"""
import os, sys

def section(version, path=os.path.join(os.path.dirname(__file__), '..', 'CHANGELOG.md')):
    out, keep, fence = [], False, False
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('```'):
            fence = not fence
            continue
        if fence:
            continue
        if line.startswith('## '):
            if keep:
                break
            keep = line[3:].split('|', 1)[0].strip() == version
            continue
        if keep:
            if line.startswith('> '):
                line = line[2:]
            elif line.startswith('Highlights:'):
                line = '**Highlights:** ' + line[11:].strip()
            out.append(line)
    if not keep:
        sys.exit('no section "%s" in CHANGELOG.md' % version)
    return '\n'.join(out).strip() + '\n'

if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stdout.write(section(sys.argv[1]))
