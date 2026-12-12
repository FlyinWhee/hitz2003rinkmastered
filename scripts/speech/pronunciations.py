"""NHL pronunciation guide (the league's yearly PDF, UPI phonetic style) -> JSON for the Studio.

usage: <python with pypdf> pronunciations.py <guide.pdf> <out.json>
Output: {"season": ..., "players": [{"last", "first", "last_say", "first_say"}], "coaches": [...],
"referees": [...], "linespersons": [...]}.  Columns are split by their x position on the page
(names can have several words: "van Riemsdyk", "Oscar Fisker").  Rows the PDF cut short
(no closing parenthesis) keep what is there and get "incomplete": true.
"""
import json
import re
import sys

import pypdf

SECTIONS = {'PLAYERS': 'players', 'HEAD COACHES': 'coaches', 'REFEREES': 'referees', 'LINESPERSONS': 'linespersons'}


def fix(s):
    return s.replace('�', "'").replace('’', "'").replace('‘', "'").strip()


def rows(page):
    """layout-mode lines split on runs of 2+ spaces: [last, first, pronunciation]"""
    for ln in page.extract_text(extraction_mode='layout').splitlines():
        if ln.strip():
            yield [fix(c) for c in re.split(r'\s{2,}', ln.strip())]


def main(pdf, out):
    r = pypdf.PdfReader(pdf)
    head = r.pages[0].extract_text()
    m = re.search(r'(\d{4}-\d{2})', head)
    data = {'season': m.group(1) if m else '', 'source': 'NHL pronunciation guide (UPI phonetic style)'}
    section = None
    for page in r.pages[1:]:
        for cells in rows(page):
            text = ' '.join(cells)
            if text in SECTIONS:
                section = SECTIONS[text]
                data.setdefault(section, [])
                continue
            if section is None or text.startswith('Last Name') or text.startswith('#'):
                continue
            if len(cells) == 2 and '(' in cells[1]:     # "MillerK-'Andre (...)": a name ran into the next
                m = re.match(r"(.*?)\s*(\(.*)", cells[1])
                cells = [cells[0], m.group(1), m.group(2)]
            if len(cells) == 2 and '(' in cells[0]:     # "Locmelis Dans(...)"
                m = re.match(r"(\S+)\s+(\S+?)\s*(\(.*)", cells[0] + ' ' + cells[1])
                cells = list(m.groups()) if m else cells
            if len(cells) < 3:
                cells = (cells + ['', ''])[:3]
            last, first, say = cells[0], cells[1], ' '.join(cells[2:])
            if not say.startswith('('):
                say = '(' + say                        # "Leinonen Topias LAYN-oh-nehn, ...)"
            rec = {'last': last, 'first': first}
            inner = say.strip('() ')
            parts = [p.strip() for p in inner.split(',')]
            rec['last_say'] = parts[0] if parts else ''
            rec['first_say'] = parts[1] if len(parts) > 1 else ''
            if not say.endswith(')') or len(parts) < 2:
                rec['incomplete'] = True
            data[section].append(rec)
    with open(out, 'w', encoding='utf-8') as fh:
        json.dump(data, fh, indent=1, ensure_ascii=False)
    print({k: len(v) for k, v in data.items() if isinstance(v, list)})


if __name__ == '__main__':
    main(*sys.argv[1:])
