"""A frame-by-frame viewer for a frame-recorder capture (RECOMP_BUGCAP_RING; bugcap\\<date-time>-ring\\ring_*.bmp).

Writes viewer.html into each capture folder: open it in a browser, step with the arrow keys (Shift: 10 frames),
Home / End, or drag the slider; the frame's number (the game's flip) is shown. The frames stay as they are.

  python scripts/ring_viewer.py [capture folder ...]    (default: every *-ring folder in bugcap)
"""
import glob
import json
import os
import re
import sys

PAGE = """<!DOCTYPE html><html><head><meta charset="utf-8"><title>%(title)s</title>
<style>body{background:#111;color:#ddd;font:14px sans-serif;margin:0;padding:12px}img{max-width:100%%;display:block;margin-top:8px;
image-rendering:auto}#bar{display:flex;gap:12px;align-items:center}input[type=range]{flex:1}b{color:#fd4}</style></head><body>
<div id="bar"><span>Frame <b id="n"></b> (<span id="i"></span>)</span><input id="s" type="range" min="0" value="0">
<span>&larr; &rarr; one frame, Shift 10, Home / End</span></div><img id="im">
<script>
const F = %(frames)s; let k = F.length - 1;
const s = document.getElementById('s'), im = document.getElementById('im');
s.max = F.length - 1;
const cache = F.map(f => { const i = new Image(); i.src = f[0]; return i; });
function show(j) { k = Math.max(0, Math.min(F.length - 1, j)); im.src = F[k][0]; s.value = k;
  document.getElementById('n').textContent = F[k][1]; document.getElementById('i').textContent = (k + 1) + ' of ' + F.length; }
s.oninput = () => show(+s.value);
document.onkeydown = e => { const d = e.shiftKey ? 10 : 1;
  if (e.key === 'ArrowRight') show(k + d); else if (e.key === 'ArrowLeft') show(k - d);
  else if (e.key === 'Home') show(0); else if (e.key === 'End') show(F.length - 1); else return; e.preventDefault(); };
show(k);
</script></body></html>
"""


def write(folder):
    fs = sorted(glob.glob(os.path.join(folder, 'ring_*.bmp')))
    if not fs:
        return None
    frames = [[os.path.basename(f), int(re.search(r'_f(\d+)\.bmp$', f).group(1))] for f in fs]
    out = os.path.join(folder, 'viewer.html')
    with open(out, 'w', encoding='utf-8') as fh:
        fh.write(PAGE % dict(title=os.path.basename(folder), frames=json.dumps(frames)))
    return out


if __name__ == '__main__':
    dirs = sys.argv[1:] or sorted(glob.glob(os.path.join(os.environ['LOCALAPPDATA'], 'NHLHitz2003', 'bugcap', '*-ring')))
    for d in dirs:
        r = write(d)
        if r:
            print(r)
