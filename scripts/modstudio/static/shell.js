// Hitz Mod Studio: the workspace every team tab sits in -- a stage (what the tab shows) and an
// inspector at the right (what it edits); the uniform editor's inspector can be widened (gutter).
import { store } from './core.js';

const INSP_W = 'ue-insp-w', INSP_WIDE = 'ue-insp-wide';
export const WIDE = 640;                // from here an inspector can show two columns (uniforms.css @container)
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// a stage and an inspector in root: {ue, stage, insp (its scrolling body), foot}. The inspector keeps the
// normal width here: only the uniform editor's can be widened (its two-column sections need it; elsewhere a
// wide panel only takes room from the stage), and the width kept for it is left alone.
export function panes(root, { foot = false, cls = '' } = {}) {
  root.innerHTML = `<div class="ue ${cls}"><section class="ue-stage"></section>
    <aside class="ue-insp"><div class="ue-insp-body"></div>${foot ? '<div class="ue-foot"></div>' : ''}</aside></div>`;
  const ue = root.querySelector('.ue');
  return { ue, stage: ue.querySelector('.ue-stage'), insp: ue.querySelector('.ue-insp-body'), foot: ue.querySelector('.ue-foot') };
}

// the uniform editor's inspector width: dragged at its left edge, kept for next time
export function gutter(ue) {
  const g = ue.querySelector('.ue-gutter'), ins = ue.querySelector('.ue-insp'), wb = ue.querySelector('.ue-widebtn');
  const mark = () => { const wide = ins.getBoundingClientRect().width >= WIDE - 1;
    wb.textContent = wide ? '»' : '«'; wb.title = wide ? 'narrow the panel' : 'widen the panel (two columns); or drag its left edge'; };
  const setW = w => {                                  // null: the normal width
    if (w) ue.style.setProperty('--ue-insp-w', Math.round(w) + 'px'); else ue.style.removeProperty('--ue-insp-w');
    store.set(INSP_W, w ? Math.round(w) : null);
  };
  const w0 = store.get(INSP_W, 0);
  if (w0 > 0) ue.style.setProperty('--ue-insp-w', w0 + 'px');
  new ResizeObserver(mark).observe(ins);               // the arrow follows the width, however it changed
  wb.onclick = () => setW(ins.getBoundingClientRect().width >= WIDE - 1 ? null : Math.min(Math.max(store.get(INSP_WIDE, 760), WIDE), window.innerWidth * 0.62));
  g.onmousedown = e => {
    e.preventDefault();
    const x0 = e.clientX, start = ins.getBoundingClientRect().width;
    g.classList.add('drag'); document.body.style.cursor = 'col-resize';
    const move = ev => ue.style.setProperty('--ue-insp-w', Math.round(clamp(start - (ev.clientX - x0), 300, window.innerWidth * 0.62)) + 'px');
    const up = () => { window.removeEventListener('mousemove', move); window.removeEventListener('mouseup', up);
      g.classList.remove('drag'); document.body.style.cursor = '';
      const w = ins.getBoundingClientRect().width;
      if (w >= WIDE - 1) store.set(INSP_WIDE, Math.round(w));        // the wide toggle comes back to it
      setW(w); };
    window.addEventListener('mousemove', move); window.addEventListener('mouseup', up);
  };
  g.ondblclick = () => setW(null);
}
