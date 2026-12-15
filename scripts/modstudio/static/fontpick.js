// Hitz Mod Studio: the font browser (uniforms' numbers and names, the menus' fonts). Every font in its own
// face, a search box, grouped (bundled, the font library, the mod's own); arrows and Enter pick, Esc closes.
import { h, enc } from './core.js';

const faces = {};
// the CSS that shows font f ({id, wght}) in its own face (loaded once)
export function fontFace(f, mod) {
  const key = (f.id[0] === 'm' ? mod + '/' : '') + f.id;
  if (!faces[key]) {
    const fam = faces[key] = 'uef' + Object.keys(faces).length;
    let st = document.getElementById('ue-fontfaces');
    if (!st) { st = document.createElement('style'); st.id = 'ue-fontfaces'; document.head.appendChild(st); }
    st.textContent += `@font-face { font-family: ${fam}; src: url("/api/uniform/fontfile?mod=${enc(mod)}&id=${enc(f.id)}"); font-weight: 1 1000; font-display: block; }\n`;
  }
  return `font-family:${faces[key]},sans-serif;${f.wght ? `font-variation-settings:'wght' ${f.wght};` : ''}`;
}

// title; cur: the font in use; sample: the text shown (HTML); own: [[id, label, short sample]] choices that are
// not font files; pick(id); add(file): a font file of the user's
export function fontBrowse({ title, cur, sample, own, ttfs, mod, pick, add }) {
  const of = g => ttfs.filter(f => (f.group || (f.id[0] === 'm' ? 'm' : 'b')) === g);
  const groups = [['', 'The game', own.map(([id, label, short]) => ({ id, label, short }))],
    ['b', 'Bundled (free fonts, OFL)', of('b')],
    ['u', 'Font library (every mod: %LOCALAPPDATA%\\NHLHitz2003\\fonts)', of('u')],
    ['m', 'This mod\'s own', of('m')]];
  const card = f => `<button type="button" class="ue-fcard${f.id === cur ? ' on' : ''}" data-v="${h(f.id)}" data-q="${h((f.label + ' ' + f.id).toLowerCase())}">
      <span class="smp" style="${f.short ? 'font-family:inherit;font-weight:700;' : fontFace(f, mod)}">${f.short || sample}</span><small>${h(f.label)}</small></button>`;
  const box = document.createElement('div');
  box.className = 'ue-fpop';
  box.innerHTML = `<div class="ue-fdlg" role="dialog" aria-label="${h(title)}">
      <div class="ue-fhead"><b>${h(title)}</b><input class="ue-in ue-fq" type="search" placeholder="Search fonts… (e.g. carolina, condensed, slab)" spellcheck="false">
        <label class="ue-btn ghost ue-fontadd2">Add a font file…<input type="file" accept=".ttf,.otf" hidden></label><button type="button" class="ue-btn ghost ue-fx" title="close (Esc)">✕</button></div>
      <div class="ue-fbody">${groups.filter(g => g[2].length).map(([k, l, fs]) => `<section data-g="${k}"><h5>${h(l)} <small>${fs.length}</small></h5><div class="ue-fgrid">${fs.map(card).join('')}</div></section>`).join('')}
        <p class="ue-note ue-fnone" hidden>No font matches.</p></div></div>`;
  document.body.appendChild(box);
  const q = box.querySelector('.ue-fq'), cards = [...box.querySelectorAll('.ue-fcard')];
  const close = () => { box.remove(); document.removeEventListener('keydown', key, true); };
  const take = v => { close(); pick(v); };
  const shown = () => cards.filter(c => !c.hidden);
  let at = Math.max(0, cards.findIndex(c => c.classList.contains('on')));
  const focus = i => { const s = shown(); if (!s.length) return; at = (i + s.length) % s.length; s.forEach(c => c.classList.remove('kb')); s[at].classList.add('kb'); s[at].scrollIntoView({ block: 'nearest' }); };
  const filter = () => {
    const words = q.value.toLowerCase().split(/\s+/).filter(Boolean);
    cards.forEach(c => { c.hidden = !words.every(w => c.dataset.q.includes(w)); });
    box.querySelectorAll('section').forEach(s => { s.hidden = !s.querySelector('.ue-fcard:not([hidden])'); });
    box.querySelector('.ue-fnone').hidden = shown().length > 0;
    at = 0; if (words.length) focus(0); else cards.forEach(c => c.classList.remove('kb'));
  };
  const cols = () => { const s = shown(); if (s.length < 2) return 1; const y = s[0].offsetTop; const n = s.findIndex(c => c.offsetTop !== y); return n < 0 ? s.length : n; };
  function key(e) {
    if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); close(); }
    else if (e.key === 'Enter') { const s = shown(); if (s[at]) { e.preventDefault(); take(s[at].dataset.v); } }
    else if (e.key === 'ArrowRight') { e.preventDefault(); focus(at + 1); }
    else if (e.key === 'ArrowLeft') { e.preventDefault(); focus(at - 1); }
    else if (e.key === 'ArrowDown') { e.preventDefault(); focus(at + cols()); }
    else if (e.key === 'ArrowUp') { e.preventDefault(); focus(at - cols()); }
  }
  document.addEventListener('keydown', key, true);
  q.oninput = filter;
  cards.forEach(c => c.onclick = () => take(c.dataset.v));
  box.onclick = e => { if (e.target === box) close(); };
  box.querySelector('.ue-fx').onclick = close;
  const up = box.querySelector('.ue-fontadd2 input');
  up.onchange = () => { close(); if (up.files[0]) add(up.files[0]); };
  q.focus();
  const on = box.querySelector('.ue-fcard.on'); if (on) on.scrollIntoView({ block: 'center' });
}
