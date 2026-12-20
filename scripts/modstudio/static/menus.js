// Hitz Mod Studio: Menus -- every picture of the game's menus, replaced one by one or many at once (menuart.py).
// Two ways in: Screens draws a menu from its layout, and a click picks the picture under the pointer; Images
// lists them all by kind. The words are drawn with the game's own fonts (menufonts.py): Fonts, or a click on a
// word, redraws one of them from a font file. Changes are written to the mod at once (nothing to save).
import { state, api, h, enc, store, saveFile } from './core.js';
import { fontBrowse, fontFace } from './fontpick.js';

const W = 640, H = 480;                        // the game's screen units
const LINES = 1080 / H;                        // what a menu unit is at Render Scale Auto's most (1080 lines)
const BACKDROP = 'bg.fng';

export async function menusPage(el) {
  const modQ = state.mod ? '?mod=' + enc(state.mod) : '';
  const [data, fd] = await Promise.all([api('/api/menus' + modQ), api('/api/menus/fonts' + modQ)]);
  const S = state.menus = state.menus || { mode: 'screens', screen: 'mainmenu.fng', group: 'back', img: null, font: 'title_18', q: '', back: true, orig: false };
  const byId = {}; let groups = data.groups;
  let movie = true;                             // the moving picture in the backdrop's arc (mod.ini menu_movie)
  const take = d => { movie = d.movie; d.images.forEach(i => byId[i.id] = i); groups = d.groups; };
  take(data);
  let dead = false;
  let FN = fd, fonts = {};                      // the menus' fonts: their tables and the mod's choices
  const takeFonts = d => { FN = d; fonts = Object.fromEntries(d.fonts.map(f => [f.id, f])); sheets.clear(); };
  const sheets = new Map();                     // font (the game's or the mod's) -> its picture
  takeFonts(fd);
  const isFont = i => !!i && i.startsWith('font:');

  el.innerHTML = `<div class="mn"><aside class="ue-rail"><div class="ue-rail-head">
      <div class="ue-filter mn-mode"><button data-m="screens">Screens</button><button data-m="images">Images</button><button data-m="fonts">Fonts</button></div>
      <input class="ue-search mn-q" style="margin-top:8px"></div><div class="ue-teams mn-list"></div></aside>
    <section class="mn-stage"><div class="mn-bar"></div><div class="mn-body"></div></section>
    <aside class="mn-insp"></aside><input type="file" class="mn-file" accept="image/*,.tga" multiple hidden></div>`;
  const $ = s => el.querySelector(s);
  const url = (i, o = {}) => `/api/menus/img?mod=${enc(state.mod)}&id=${enc(i)}&what=${o.what || 'now'}&scale=${o.scale || 1}&thumb=${o.thumb || 0}&v=${byId[i]?.v || 0}`;
  const thumb = (i, n = 160) => `<img loading="lazy" src="${url(i, { thumb: n })}" alt="">`;
  const label = i => i.replace(/_/g, ' ');
  const changed = () => Object.values(byId).filter(i => i.size);
  const say = (m, bad) => { const s = $('.mn-say'); if (s) { s.textContent = m; s.classList.toggle('bad', !!bad); } };

  // ---------------------------------------------------------------- changing pictures
  const read = f => new Promise((ok, no) => {
    const r = new FileReader();
    r.onload = () => ok({ name: f.name, data: r.result }); r.onerror = () => no(new Error('could not read ' + f.name));
    r.readAsDataURL(f);
  });
  // one picture for image id; or several, matched by their file names
  async function put(files, id) {
    if (!state.mod) { alert('Choose or create a mod first (top right).'); return; }
    files = [...files]; if (!files.length) return;
    say('Writing…');
    const done = [], failed = [];
    try {
      if (id && files.length === 1) {
        const r = await api('/api/menus/set', { mod: state.mod, id, data: (await read(files[0])).data });
        done.push(...r.done);
      } else for (let k = 0; k < files.length; k += 8) {      // a few at a time: pictures are large
        const r = await api('/api/menus/set', { mod: state.mod, files: await Promise.all(files.slice(k, k + 8).map(read)) });
        done.push(...r.done); failed.push(...r.failed);
        say(`Writing… ${Math.min(k + 8, files.length)} of ${files.length}`);
      }
    } catch (e) { failed.push(e.message); }
    await refresh();
    const notes = done.filter(d => d.notes.length).map(d => `${label(d.id)}: ${d.notes.join('; ')}`);
    say([done.length ? `${done.length === 1 ? label(done[0].id) : done.length + ' images'} replaced. Restart the game to see it.` : '', ...notes, ...failed].filter(Boolean).join(' · '), failed.length > 0);
  }
  async function reset(ids) {
    try { await api('/api/menus/reset', { mod: state.mod, ids }); } catch (e) { say(e.message, true); return; }
    await refresh(); say(`${ids.length === 1 ? label(ids[0]) : ids.length + ' images'}: the game's own again.`);
  }
  async function refresh() {
    const d = await api('/api/menus?mod=' + enc(state.mod));
    if (dead) return;
    take(d); pics.clear(); tints.clear(); draw();
  }
  async function zip(ids, scale, what, name) {
    say('Preparing the .zip…');
    const r = await fetch('/api/menus/zip', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ mod: state.mod, ids, scale, what }) });
    if (!r.ok) { say('The .zip could not be made.', true); return; }
    let f; try { f = await saveFile(name + '.zip', await r.blob()); } catch (e) { say(e.message, true); return; }
    say(`${ids.length} picture(s) saved in ${f.path}. Edit them, keep their names, then use Load pictures….`);
  }
  let target = null;
  const choose = id => { target = id; const f = $('.mn-file'); f.value = ''; f.multiple = !id; f.click(); };
  $('.mn-file').onchange = e => put(e.target.files, target);

  // the game's video inside the arc, on or off in this mod: off, the arc's own picture has that place to itself
  const movieBox = () => `<label title="the moving blue picture inside the arc at the right. Off: what you paint inside the arc (d slider) shows instead"><input type="checkbox" class="mn-movie"${movie ? ' checked' : ''}${state.mod ? '' : ' disabled'}> Menu video</label>`;
  const wireMovie = box => { const c = box.querySelector('.mn-movie'); if (c) c.onchange = async () => {
    try { await api('/api/mod/info', { mod: state.mod, fields: { menu_movie: c.checked ? '' : '0' } }); }
    catch (e) { c.checked = !c.checked; say(e.message, true); return; }
    await refresh(); say(`The menu video is ${movie ? 'on' : 'off'} in this mod. Restart the game to see it.`);
  }; };

  // ---------------------------------------------------------------- the rail
  function rail() {
    el.querySelectorAll('.mn-mode button').forEach(b => b.classList.toggle('on', b.dataset.m === S.mode));
    const q = S.q.trim().toLowerCase(), dot = '<i title="has replaced pictures"></i>';
    $('.mn-q').hidden = S.mode === 'fonts';
    $('.mn-q').placeholder = S.mode === 'screens' ? 'Find a screen' : 'Find an image';
    if (S.mode === 'screens') {
      const has = new Set(changed().flatMap(i => i.screens));
      $('.mn-list').innerHTML = data.screens.filter(s => !q || s.name.toLowerCase().includes(q)).map(s =>
        `<button class="mn-it${s.id === S.screen ? ' on' : ''}" data-s="${h(s.id)}"><span>${h(s.name)}</span>${has.has(s.id) ? dot : ''}<small>${s.n}</small></button>`).join('')
        || '<p class="tm-note">No screen has that name.</p>';
    } else if (S.mode === 'fonts') {
      $('.mn-list').innerHTML = FN.fonts.map(f => `<button class="mn-it${f.id === S.font ? ' on' : ''}" data-f="${f.id}" title="${h(f.what)}"><span>${h(f.label)}</span>${f.set || f.case ? '<i title="changed in this mod"></i>' : ''}<small>${f.screens.length}</small></button>`).join('');
      el.querySelectorAll('[data-f]').forEach(b => b.onclick = () => { S.font = b.dataset.f; S.img = 'font:' + S.font; draw(); });
    } else {
      const n = {}, c = {};
      Object.values(byId).forEach(i => { n[i.group] = (n[i.group] || 0) + 1; if (i.size) c[i.group] = 1; });
      $('.mn-list').innerHTML = [['*', 'Replaced in this mod', changed().length], ...groups.map(([g, t]) => [g, t, n[g]])].map(([g, t, m]) =>
        `<button class="mn-it${g === S.group && !q ? ' on' : ''}" data-g="${g}"><span>${h(t)}</span>${c[g] ? dot : ''}<small>${m || 0}</small></button>`).join('');
    }
    el.querySelectorAll('[data-s]').forEach(b => b.onclick = () => { S.screen = b.dataset.s; S.img = null; draw(); });
    el.querySelectorAll('[data-g]').forEach(b => b.onclick = () => { S.group = b.dataset.g; S.q = $('.mn-q').value = ''; draw(); });
  }
  el.querySelectorAll('.mn-mode button').forEach(b => b.onclick = () => { S.mode = b.dataset.m; S.q = $('.mn-q').value = ''; if (S.mode === 'fonts') { if (isFont(S.img)) S.font = S.img.slice(5); S.img = 'font:' + S.font; } else if (S.mode === 'images' && isFont(S.img)) S.img = null; draw(); el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' }); });
  $('.mn-q').value = S.q;
  $('.mn-q').oninput = e => { S.q = e.target.value; rail(); if (S.mode === 'images') grid(); };

  // ---------------------------------------------------------------- Images: the grid
  function shown() {
    const q = S.q.trim().toLowerCase(), all = Object.values(byId);
    return q ? all.filter(i => label(i.id).toLowerCase().includes(q) || i.id.toLowerCase().includes(q)) : S.group === '*' ? changed() : all.filter(i => i.group === S.group);
  }
  function grid() {
    const L = shown(), q = S.q.trim(), mine = S.group === '*' && !q;
    const t = q ? 'Search' : mine ? 'Replaced in this mod' : (groups.find(g => g[0] === S.group) || [0, ''])[1];
    const x = store.get('mn-scale', 2);
    $('.mn-bar').innerHTML = `<b>${h(t)}</b><span class="muted">${L.length}</span><span class="spacer"></span>
      <select class="mn-x" title="the size of the pictures to work from">${[1, 2, 4].map(n => `<option value="${n}"${n === x ? ' selected' : ''}>${n === 1 ? 'Game size' : n + '× size'}</option>`).join('')}</select>
      <button class="ue-btn mn-zip" ${L.length ? '' : 'disabled'} title="these pictures as PNG files, to edit">Download all</button>
      <button class="ue-btn mn-load" title="PNG files named after the images they replace">Load pictures…</button>
      ${mine && L.length ? '<button class="ue-btn mn-allx">Put all back</button>' : ''}`;
    $('.mn-body').innerHTML = L.length ? `<div class="mn-grid">${L.map(i => `<button class="mn-c${i.id === S.img ? ' on' : ''}${i.size ? ' chg' : ''}" data-i="${h(i.id)}">
      <span class="mn-p">${thumb(i.id)}</span><b>${h(label(i.id))}</b><small>${i.by === 'logos' ? 'Logo tab' : i.by ? 'from the mod' : (i.size || [i.w, i.h]).join(' × ')}</small></button>`).join('')}</div>`
      : `<div class="tm-empty">${mine ? 'No menu picture is replaced yet. Pick a screen or a kind of image at the left.' : 'Nothing has that name.'}</div>`;
    $('.mn-x').onchange = e => store.set('mn-scale', +e.target.value);
    $('.mn-zip').onclick = () => zip(L.map(i => i.id), +$('.mn-x').value, mine ? 'now' : 'game', 'menus_' + (q ? 'search' : mine ? 'replaced' : S.group));
    $('.mn-load').onclick = () => choose(null);
    if ($('.mn-allx')) $('.mn-allx').onclick = () => confirm(`Put all ${L.length} images back to the game's own?`) && reset(L.map(i => i.id));
    el.querySelectorAll('.mn-grid .mn-c').forEach(b => {
      b.onclick = () => { S.img = b.dataset.i; el.querySelectorAll('.mn-grid .mn-c').forEach(c => c.classList.toggle('on', c === b)); insp(); };
      dropOn(b, b.dataset.i);
    });
  }
  // files dropped on an image: one replaces it, several go by their names
  function dropOn(n, id) {
    n.ondragover = e => { e.preventDefault(); e.stopPropagation(); n.classList.add('drop'); };
    n.ondragleave = () => n.classList.remove('drop');
    n.ondrop = e => { e.preventDefault(); e.stopPropagation(); n.classList.remove('drop'); const f = [...e.dataTransfer.files]; if (f.length === 1) S.img = id; put(f, f.length === 1 ? id : null); };
  }

  // ---------------------------------------------------------------- Screens: the menu drawn from its layout
  const pics = new Map(), tints = new Map(), layouts = {};
  const pic = id => {
    const k = (S.orig ? 'g:' : 'n:') + id;
    if (!pics.has(k)) pics.set(k, new Promise(ok => { const m = new Image(); m.onload = () => ok(m); m.onerror = () => ok(null); m.src = url(id, { what: S.orig ? 'game' : 'now' }); }));
    return pics.get(k);
  };
  // ---------------------------------------------------------------- the game's fonts
  const which = (f, orig) => orig || !(fonts[f].set || /^(upper|lower)$/.test(fonts[f].case)) ? 'game' : 'now';
  const sheet = (f, orig = S.orig) => {
    const w = which(f, orig), k = w + ':' + f;
    if (!sheets.has(k)) sheets.set(k, new Promise(ok => { const m = new Image(); m.onload = () => { m.k = k + ':' + FN.v; ok(m); }; m.onerror = () => ok(null);
      m.src = `/api/menus/font.png?mod=${enc(state.mod)}&id=${f}&what=${w}&v=${FN.v}`; }));
    return sheets.get(k);
  };
  // a line laid out as the game does (menufonts.py): its glyphs at their places, its width
  function lay(tab, s) {
    const G = tab.glyphs, out = []; let pen = 0, prev = null, w = 0;
    for (const ch of s) {
      let c = ch.codePointAt(0); if (!G[c]) c = 32;
      const q = G[c]; if (!q) continue;
      pen += (tab.kern[c] || {})[prev] || 0;
      out.push([pen + q[5], q]); w = pen + q[5] + q[2]; pen += q[4]; prev = c;
    }
    return { out, w };
  }
  // a layout's words in a font's case, as the exe writes them (hitz_fe_patch.c case_text): kept words as listed,
  // printf codes as they are, Title leaves small words small (not the first)
  const SMALL = new Set('a an and at by for in of on or the to vs'.split(' '));
  function caseText(s, mode) {
    if (!mode) return s;
    // a sentence, not a label (6 words or more, 3 or more on one line): sentence case in a Title Case font (hitz_fe_patch.c case_long)
    const wc = t => (t.match(/[A-Za-z0-9']+/g) || []).length;
    if (mode === 'title' && wc(s) >= 6 && Math.max(...s.split('\n').map(wc)) >= 3) mode = 'sentence';
    const kept = new Map([...FN.keep_builtin.split(/[ ,]+/), ...(FN.keep || '').split(/[ ,]+/)].filter(Boolean).reverse().map(w => [w.toLowerCase(), w]));
    let start = true, first = true;
    const out = s.replace(/%[-+#0-9.]*[lhL]*[diouxXscfeEgGp%]|[A-Za-z0-9']+|[^A-Za-z0-9']/g, (w, at) => {
      if (w.length > 1 && w[0] === '%') return w;
      if (!/^[A-Za-z0-9']/.test(w)) { if (/[.!?:]/.test(w)) start = true; if (w.includes('\n')) { first = true; if (/^\n[ \r]*\n/.test(s.slice(at))) start = true; } return w; }
      const k = kept.get(w.toLowerCase()), lo = w.toLowerCase(), cap = lo.charAt(0).toUpperCase() + lo.slice(1);
      const out = k && k.length === w.length ? k : mode === 'upper' ? w.toUpperCase() : mode === 'lower' ? lo
        : mode === 'title' ? (first || !SMALL.has(lo) ? cap : lo) : start ? cap : lo;
      start = first = false; return out;
    });
    // sentence case: proper names the game writes keep their capitals (hitz_fe_patch.c case_text)
    return mode !== 'sentence' ? out : ['National Hockey League', 'Stanley Cup', "Players' Association", 'Hitz', 'Midway']
      .reduce((t, n) => t.replace(new RegExp(`(?<![A-Za-z0-9'])${n}(?![A-Za-z0-9'])`, 'gi'), n), out);
  }
  // where a text stands: its lines and box, in the game's units
  function textBox(t, orig = S.orig) {
    const f = fonts[t.font] || fonts.med_ital_15, tab = f[which(f.id, orig)], k = Math.abs(t.k), txt = orig || t.raw ? t.text : t.hole || caseText(t.text, f.case);
    const lines = txt.split(/\r?\n/).map(s => lay(tab, s)), X = t.x + (orig ? 0 : t.dx || 0);
    const hh = tab.line * lines.length * k, w = Math.max(...lines.map(l => l.w)) * k;
    return { f, tab, k, lines, w, hh, X, x: t.just & 1 ? X - w / 2 : t.just & 2 ? X - w : X, y: t.just & 4 ? t.y - hh / 2 : t.y };
  }
  // lists of centred words keep their left edge in another font or case, as the exe moves them (hitz_fe_patch.c
  // patch_text): 3 or more of one parent, font and size whose left edges were within 4 units in the game's font, and the
  // words of another parent that start at a list's left edge within 40 units above or below it (franchise's edit player)
  function lineUp(L) {
    // a word with a hole for a picture (3+ spaces, the A button in "PRESS     TO CONTINUE"): the hole keeps its width
    // and its middle stays on the picture (hitz_fe_patch.c patch_text)
    const pen = (tab, s, n) => { const l = lay(tab, s.slice(0, n) + '\u0001'); return l.out.length ? l.out[l.out.length - 1][0] - l.out[l.out.length - 1][1][5] : 0; };
    for (const t of L) {
      t.hole = null; t.dx = 0;
      const f = fonts[t.font]; if (!t.text || !f) continue;
      const now = caseText(t.text, f.case), line = now.split(/\r?\n/)[0], m = /^([^ ].*?)( {3,})(\S)/.exec(line); if (!m) continue;
      const a = m[1].length, b = a + m[2].length, g = f.game, tab = f[which(f.id, false)], k = Math.abs(t.k);
      const gap = pen(g, t.text, b) - pen(g, t.text, a), sp = (tab.glyphs[32] || [0, 0, 0, 0, 8])[4] || 8, n = Math.max(1, Math.round(gap / sp));
      const hole = now.slice(0, a) + ' '.repeat(n) + now.slice(b), w0 = lay(g, t.text.split(/\r?\n/)[0]).w, w1 = lay(tab, hole.split(/\r?\n/)[0]).w;
      const off = w => t.just & 1 ? -w / 2 : t.just & 2 ? -w : 0;
      t.hole = hole; t.dx = (off(w0) + pen(g, t.text, a) + gap / 2 - off(w1) - pen(tab, hole, a) - n * sp / 2) * k;
    }
    const T = L.filter(t => t.text && !t.hole && t.just & 1 && fonts[t.font]).map(t => {
      const f = fonts[t.font], k = Math.abs(t.k), a = lay(f.game, t.text.split(/\r?\n/)[0]), b = lay(f[which(f.id, false)], caseText(t.text, f.case).split(/\r?\n/)[0]);
      const x0 = a.out.length ? a.out[0][1][5] : 0, x1 = b.out.length ? b.out[0][1][5] : 0;
      return { t, k, left: t.x - a.w * k / 2 + x0 * k, dx: ((b.w - a.w) / 2 - (x1 - x0)) * k };
    });
    const like = (o, q) => o.t.font === q.t.font && Math.abs(o.k - q.k) < .01 && Math.abs(o.left - q.left) <= 4;
    for (const q of T) {
      // a list's words start together but their centres differ; like-width words sharing one centre are a centred column
      const G = T.filter(o => o.t.parent === q.t.parent && like(o, q)), xs = G.map(o => o.t.x);
      q.in = G.length >= 3 && Math.max(...xs) - Math.min(...xs) > 4;
    }
    for (let more = true; more;) {
      more = false;
      for (const q of T) if (!q.in && T.some(o => o.in && like(o, q) && Math.abs(o.t.y - q.t.y) <= 40)) q.in = more = true;
    }
    for (const q of T) q.t.dx = q.in ? q.dx : 0;
  }
  function drawText(g, t, m, orig = S.orig) {
    const b = textBox(t, orig), src = tinted(m, t.col), kx = src.width / b.tab.w, ky = src.height / b.tab.h;
    b.lines.forEach((l, i) => {
      const x0 = t.just & 1 ? b.X - l.w * b.k / 2 : t.just & 2 ? b.X - l.w * b.k : b.X, y0 = b.y + i * b.tab.line * b.k;
      l.out.forEach(([x, q]) => { if (q[2] > 0) g.drawImage(src, q[0] * kx, q[1] * ky, q[2] * kx, q[3] * ky, x0 + x * b.k, y0, q[2] * b.k, q[3] * b.k); });
    });
  }
  const layout = async id => layouts[id] = layouts[id] || await api('/api/menus/screen?id=' + enc(id));
  let items = [], imgs = {}, inks = {}, hover = null, seq = 0, pickAt = null;

  async function screenView() {
    const my = ++seq, s = data.screens.find(s => s.id === S.screen) || data.screens[0], over = /^(In game|Pop-up)/.test(s.name);
    const bare = over || s.id === BACKDROP || s.id === 'title.fng';
    $('.mn-bar').innerHTML = `<b>${h(s.name)}</b><span class="spacer"></span>
      ${bare ? '' : `<label title="the backdrop most screens are drawn over"><input type="checkbox" class="mn-back"${S.back ? ' checked' : ''}> Backdrop</label>`}
      ${over || s.id === 'title.fng' ? '' : movieBox()}
      <div class="ue-seg"><button data-o="0" class="${S.orig ? '' : 'on'}">This mod</button><button data-o="1" class="${S.orig ? 'on' : ''}">Original</button></div>`;
    if (!$('.mn-screen')) $('.mn-body').innerHTML = `<div class="mn-screen"><canvas></canvas></div>
      <p class="mn-hint">Click a picture or a word to change it or its font; click again for the one behind it. 3D models, movies and what the game fills in while playing are not drawn.</p><div class="mn-strip"></div>`;
    wireMovie($('.mn-bar'));
    if ($('.mn-back')) $('.mn-back').onchange = e => { S.back = e.target.checked; screenView(); };
    el.querySelectorAll('[data-o]').forEach(b => b.onclick = () => { S.orig = b.dataset.o === '1'; screenView(); });
    const lay = await layout(s.id);
    let L = lay.items;
    if (S.back && !bare)
      L = (await layout(BACKDROP)).items.filter(t => t.img === 'background' || (t.img === 'polygon_black' && t.w >= W) || t.img === 'd_slider').concat(L);
    const ids = [...new Set(L.map(t => t.img).filter(Boolean))], got = await Promise.all(ids.map(pic));
    const fs = [...new Set(L.filter(t => t.text).map(t => fonts[t.font] ? t.font : 'med_ital_15'))], fgot = await Promise.all(fs.map(f => sheet(f)));
    if (my !== seq || dead) return;
    lineUp(L); items = L; imgs = Object.fromEntries(ids.map((i, k) => [i, got[k]]));
    inks = Object.fromEntries(fs.map((f, k) => [f, fgot[k]]));
    paint();
    $('.mn-strip').innerHTML = fs.filter(f => L.some(t => t.text && t.font === f && t.a >= .03)).map(f => `<button class="mn-fc${'font:' + f === S.img ? ' on' : ''}${fonts[f].set || fonts[f].case ? ' chg' : ''}" data-i="font:${f}" title="${h(fonts[f].what)}">Aa <small>${h(fonts[f].label)}</small></button>`).join('') + '<span class="mn-br"></span>' + [...new Set(L.filter(t => t.img && !t.locked).map(t => t.img))].map(i =>
      `<button class="mn-c${i === S.img ? ' on' : ''}${byId[i]?.size ? ' chg' : ''}" data-i="${h(i)}" title="${h(label(i))}"><span class="mn-p">${thumb(i, 96)}</span></button>`).join('');
    el.querySelectorAll('.mn-strip [data-i]').forEach(b => {
      b.onclick = () => select(b.dataset.i);
      b.onmouseenter = () => { hover = b.dataset.i; paint(); }; b.onmouseleave = () => { hover = null; paint(); };
      if (!isFont(b.dataset.i)) dropOn(b, b.dataset.i);
    });
  }
  function select(i) { S.img = i; el.querySelectorAll('.mn-strip [data-i]').forEach(c => c.classList.toggle('on', c.dataset.i === i)); paint(); insp(); }

  // an image in its menu colour (the game multiplies them)
  function tinted(m, col) {
    if (col.every(c => c > 250)) return m;
    const k = (m.k || m.src) + col; if (tints.has(k)) return tints.get(k);
    const c = document.createElement('canvas'); c.width = m.naturalWidth; c.height = m.naturalHeight;
    const g = c.getContext('2d'); g.drawImage(m, 0, 0); g.globalCompositeOperation = 'multiply'; g.fillStyle = `rgb(${col})`; g.fillRect(0, 0, c.width, c.height);
    g.globalCompositeOperation = 'destination-in'; g.drawImage(m, 0, 0);
    tints.set(k, c); return c;
  }
  function paint() {
    const cv = $('.mn-screen canvas'); if (!cv) return;
    const px = Math.round(cv.clientWidth * Math.min(2, window.devicePixelRatio || 1)) || 960, k = px / W;
    cv.width = px; cv.height = Math.round(px * H / W);
    const g = cv.getContext('2d');
    g.fillStyle = '#0b0d10'; g.fillRect(0, 0, cv.width, cv.height);
    g.setTransform(k, 0, 0, k, px / 2, cv.height / 2);
    g.imageSmoothingQuality = 'high';
    for (const t of items) {
      if (t.a < .03) continue;
      g.globalAlpha = t.a;
      if (t.text) {
        const m = inks[fonts[t.font] ? t.font : 'med_ital_15']; if (m) drawText(g, t, m); continue;
      }
      const m = imgs[t.img]; if (!m) continue;
      const [u0, v0, u1, v1] = t.uv, du = u1 - u0, dv = v1 - v0; if (!du || !dv) continue;
      const src = tinted(m, t.col), iw = src.width, ih = src.height, w = Math.abs(t.w), hh = Math.abs(t.h);
      const ua = Math.min(u0, u1), va = Math.min(v0, v1), ub = ua + Math.abs(du), vb = va + Math.abs(dv);
      g.save(); g.translate(t.x, t.y); g.rotate(t.turn); g.scale(t.w < 0 !== du < 0 ? -1 : 1, t.h < 0 !== dv < 0 ? -1 : 1);
      for (let a = Math.floor(ua); a < ub - 1e-4 && a < ua + 64; a++) for (let b = Math.floor(va); b < vb - 1e-4 && b < va + 64; b++) {   // repeats
        const p0 = Math.max(ua, a), p1 = Math.min(ub, a + 1), q0 = Math.max(va, b), q1 = Math.min(vb, b + 1);
        g.drawImage(src, (p0 - a) * iw, (q0 - b) * ih, (p1 - p0) * iw, (q1 - q0) * ih,
          -w / 2 + (p0 - ua) / (ub - ua) * w, -hh / 2 + (q0 - va) / (vb - va) * hh, (p1 - p0) / (ub - ua) * w, (q1 - q0) / (vb - va) * hh);
      }
      g.restore();
    }
    g.globalAlpha = 1;
    const arc = items.find(t => t.img === 'd_slider');
    if (arc && movie) { g.font = 'italic 600 11px "Segoe UI", system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillStyle = '#7f95b8'; g.fillText('menu video', 285, -225); }
    const mark = (i, c) => { g.strokeStyle = c; g.lineWidth = 1.5;
      items.forEach(t => {
        if (isFont(i) && t.text && t.a >= .03 && 'font:' + t.font === i) { const b = textBox(t); g.strokeRect(b.x - 2, b.y, b.w + 4, b.hh); }
        if (t.img !== i || t.a < .03) return;
        g.save(); g.translate(t.x, t.y); g.rotate(t.turn); g.strokeRect(-Math.abs(t.w) / 2, -Math.abs(t.h) / 2, Math.abs(t.w), Math.abs(t.h)); g.restore(); }); };
    if (S.img) mark(S.img, '#e8b53c');
    if (hover && hover !== S.img) mark(hover, '#8fc7ff');
  }
  // the pictures under the pointer, the nearest first; see-through parts let it through
  const probe = document.createElement('canvas'); probe.width = probe.height = 1;
  const pg = probe.getContext('2d', { willReadFrequently: true });
  function under(e) {
    const r = $('.mn-screen canvas').getBoundingClientRect(), x = (e.clientX - r.left) / r.width * W - W / 2, y = (e.clientY - r.top) / r.height * H - H / 2, out = [];
    for (let n = items.length - 1; n >= 0; n--) {
      if (items[n].text) {                            // a word: its font
        const t = items[n], id = 'font:' + t.font; if (t.a < .03 || out.includes(id) || !fonts[t.font]) continue;
        const b = textBox(t); if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.hh) out.push(id);
        continue;
      }
      const t = items[n], w = Math.abs(t.w), hh = Math.abs(t.h), m = t.img && imgs[t.img];
      if (!m || t.locked || t.a < .03 || out.includes(t.img)) continue;
      const c = Math.cos(t.turn), s = Math.sin(t.turn), dx = (x - t.x) * c + (y - t.y) * s, dy = (y - t.y) * c - (x - t.x) * s;
      if (Math.abs(dx) > w / 2 || Math.abs(dy) > hh / 2) continue;
      let p = dx / w + .5, q = dy / hh + .5; if (t.w < 0) p = 1 - p; if (t.h < 0) q = 1 - q;
      const u = t.uv[0] + (t.uv[2] - t.uv[0]) * p, v = t.uv[1] + (t.uv[3] - t.uv[1]) * q;
      pg.clearRect(0, 0, 1, 1); pg.drawImage(m, Math.floor((u - Math.floor(u)) * m.naturalWidth), Math.floor((v - Math.floor(v)) * m.naturalHeight), 1, 1, 0, 0, 1, 1);
      if (pg.getImageData(0, 0, 1, 1).data[3] > 20) out.push(t.img);
    }
    return out;
  }
  const body = $('.mn-body'), onCanvas = e => e.target.tagName === 'CANVAS';
  body.addEventListener('mousemove', e => { if (!onCanvas(e)) return; const u = under(e)[0] || null; e.target.style.cursor = u ? 'pointer' : ''; if (u !== hover) { hover = u; paint(); } });
  body.addEventListener('mouseout', e => { if (onCanvas(e) && hover) { hover = null; paint(); } });
  body.addEventListener('click', e => {
    if (!onCanvas(e)) return;
    const u = under(e); if (!u.length) return;
    const same = pickAt && Math.hypot(pickAt[0] - e.clientX, pickAt[1] - e.clientY) < 6, k = u.indexOf(S.img);
    pickAt = [e.clientX, e.clientY];
    select(same && k >= 0 ? u[(k + 1) % u.length] : u[0]);
  });
  const ro = new ResizeObserver(() => { if (S.mode === 'screens') paint(); }); ro.observe(body);

  // ---------------------------------------------------------------- the inspector: one image
  function insp() {
    const i = byId[S.img], box = $('.mn-insp');
    box.ondrop = box.ondragover = null;
    if (isFont(S.img)) { fontInsp(box, fonts[S.img.slice(5)]); return; }
    if (!i) {
      box.innerHTML = `<div class="tm-sec"><h3>Menu pictures</h3>
        <p class="tm-note" style="margin-top:0">Pick a picture to replace it, or a word to change its font. A replacement may be larger than the game's: at two or four times its size it shows sharper, in the same place and at the same size on screen.</p>
        <p class="tm-note">Not here: the button prompts (the game draws them for the controller in use), and the title screen's logo, line and full picture (Mod page).</p>
        ${state.mod ? '' : '<p class="tm-note warn">Choose or create a mod first (top right).</p>'}<p class="tm-note mn-say"></p></div>`;
      return;
    }
    const d = i.drawn, fit = d && d.map(v => Math.round(v * LINES)), lock = i.by || !state.mod, two = i.size || i.by;
    const scr = i.screens.map(s => data.screens.find(x => x.id === s)).filter(Boolean);
    box.innerHTML = `<div class="tm-sec"><h3>${h(label(i.id))}</h3>
        <div class="mn-ab${two ? ' two' : ''}"><figure><span class="mn-p"><img src="${url(i.id, { what: 'game' })}"></span><figcaption>Original · ${i.w} × ${i.h}</figcaption></figure>
        ${two ? `<figure><span class="mn-p"><img src="${url(i.id)}"></span><figcaption>This mod${i.size ? ' · ' + i.size.join(' × ') : ''}</figcaption></figure>` : ''}</div>
        ${i.by === 'logos' ? '<p class="tm-note">This is a team logo the mod has already. It is changed on the team\'s Logo tab.</p>' : i.by ? '<p class="tm-note">A picture in the mod\'s textures folder already replaces this one.</p>' : ''}
        <div class="mn-acts"><button class="ue-btn primary mn-rep"${lock ? ' disabled' : ''}>${i.size ? 'Replace…' : 'Choose a picture…'}</button>
          ${i.size ? '<button class="ue-btn mn-undo">Back to the original</button>' : ''}</div>
        ${i.id === 'd_slider' ? `<p class="tm-note">The game plays a video inside this arc. Turn it off and whatever you paint inside the arc shows in its place; parts left see-through are black.</p><div class="mn-mv">${movieBox()}</div>` : ''}
        <p class="tm-note mn-say"></p></div>
      <div class="tm-sec"><h3>Size</h3>
        <p class="tm-note" style="margin-top:0">${d ? `Shown at ${d.join(' × ')} on the game's 640 × 480 screen: <b>${fit.join(' × ')}</b> pixels at 1080 lines. Larger only shows at a higher Render Scale.`
    : `Twice the original's size, <b>${i.w * 2} × ${i.h * 2}</b>, shows sharper.`}</p>
        ${d && d[0] >= 630 && d[1] >= 470 ? `<p class="tm-note">It fills the screen. A 16:9 picture (1920 × 1080, or 2048 × 1152) covers a wide screen; on the screens that keep 4:3 (the franchise globe's, ...) the menus stay in the middle over it.</p>`
    : d && i.group !== 'frames' && Math.abs(Math.log((d[0] / d[1]) / (i.w / i.h))) > .04 ? `<p class="tm-note">The game stretches this one. A picture of ${fit.join(' × ')} keeps its shape on screen.</p>` : ''}
        <div class="mn-dl">The original, to work from: ${[1, 2, 4].map(n => `<a href="${url(i.id, { what: 'game', scale: n })}" download="${h(i.id)}${n > 1 ? '@' + n + 'x' : ''}.png">${i.w * n} × ${i.h * n}</a>`).join(' ')}</div></div>
      <div class="tm-sec"><h3>Used on</h3>${scr.length ? `<div class="mn-on">${scr.slice(0, 24).map(s => `<button data-go="${h(s.id)}">${h(s.name)}</button>`).join('')}${scr.length > 24 ? `<span class="muted">and ${scr.length - 24} more</span>` : ''}</div>`
    : '<p class="tm-note" style="margin-top:0">No layout names it: the game shows it when it needs it.</p>'}
        ${i.also.length ? `<p class="tm-note">The game has the same picture for ${i.also.map(a => h(label(a))).join(', ')}: they change together.</p>` : ''}</div>`;
    $('.mn-rep').onclick = () => choose(i.id);
    box.querySelectorAll('.mn-dl a').forEach(a => a.onclick = async ev => {
      ev.preventDefault();
      try { say('Saved ' + (await saveFile(a.download, await (await fetch(a.href)).blob())).path); } catch (e) { say(e.message, true); }
    });
    wireMovie(box);
    if ($('.mn-undo')) $('.mn-undo').onclick = () => reset([i.id]);
    if (!lock) dropOn(box, i.id);
    goOn(box);
  }

  // ---------------------------------------------------------------- a font: its samples, its choices
  const SAMPLE = { title_18: ['main menu', 'choose teams', 'award winners'], med_bold_16: ['exhibition', 'franchise', 'Season 2026', 'HOCKEY SCHOOL'], help_text: ['HOLD DOWN \u0090 OR \u0091 AND PRESS \u008C', 'TO ACTIVATE QUICK START'],
    med_ital_15: ['SELECT   BACK   HELP', 'Toronto Maple Leafs\u00AE', 'RINKMASTERED'], med_black_16: ['Colorado Avalanche', 'October 2026'] };
  async function fontView() {
    const my = ++seq, f = fonts[S.font];
    $('.mn-bar').innerHTML = `<b>${h(f.label)}</b><span class="muted">${h(f.what)}</span>`;
    const [a, b] = await Promise.all([sheet(f.id, true), sheet(f.id, false)]);
    if (my !== seq || dead) return;
    const sam = SAMPLE[f.id] || ['PLEASE WAIT 2026'], nsam = sam.length, rows = [...sam, 'ABCDEFGHIJKLM', 'NOPQRSTUVWXYZ', ...(f.game.glyphs[97] ? ['abcdefghijklm', 'nopqrstuvwxyz'] : []), '0123456789 !?&%#()'];
    const show = f.set || f.case ? [['This mod', b, false], ['The game', a, true]] : [['The game', a, true]];
    $('.mn-body').innerHTML = show.map(([n], k) => `<figure class="mn-fs"><figcaption>${n}</figcaption><canvas data-k="${k}"></canvas></figure>`).join('');
    show.forEach(([, m, orig], k) => {
      const cv = $(`.mn-fs canvas[data-k="${k}"]`), tab = f[orig ? 'game' : 'now'], lh = tab.line + 5;
      const w = Math.max(...rows.map(r => lay(tab, r).w)) + 24, s = 2 * Math.min(1.6, 900 / w);
      cv.width = Math.round(w * s); cv.height = Math.round((rows.length * lh + 14) * s); cv.style.width = Math.round(w * s / 2 * 1.25) + 'px';
      const g = cv.getContext('2d'); g.fillStyle = '#16335e'; g.fillRect(0, 0, cv.width, cv.height); g.scale(s, s); g.imageSmoothingQuality = 'high';
      rows.forEach((r, i) => drawText(g, { text: r, font: f.id, x: 12, y: 8 + i * lh, k: 1, just: 0, col: [255, 255, 255], raw: i >= nsam }, m, orig));
    });
  }
  let due = 0, busy = null, next = null;
  // write these fonts' choices (null: the game's font): the sheets are redrawn, then the view
  async function putFont(ids, set, whole) {
    if (busy) { next = [ids, set, whole || (next && next[2])]; return; }
    say('Drawing the font…');
    try {
      busy = api('/api/menus/font', { mod: state.mod, ids, set }); const d = await busy; busy = null;
      if (dead) return;
      takeFonts(d); tints.clear();
      if (!next) say(set ? 'Written. Restart the game to see it.' : 'The game\'s own font again.');
    } catch (e) { busy = null; if (dead) return; say(e.message, true); if (!next) return; }
    if (next) { const n = next; next = null; return putFont(...n); }
    rail(); if (S.mode === 'fonts') fontView(); else if (S.mode === 'screens') screenView();
    if (whole) { const m = $('.mn-say')?.textContent; insp(); say(m); }
  }
  const CASES = [['', 'As written', 'as the game\'s layouts have them'], ['upper', 'UPPER', 'every letter a capital'], ['lower', 'lower', 'no capitals'],
    ['title', 'Title', 'Each Word Capitalised (not of, the, and...)'], ['sentence', 'Sentence', 'Only the first word capitalised']];
  async function putCase(body) {
    say('Writing…');
    try {
      const d = await api('/api/menus/case', { mod: state.mod, ...body }); if (dead) return;
      takeFonts(d); tints.clear(); say('Written. Restart the game to see it.');
    } catch (e) { if (!dead) say(e.message, true); return; }
    const m = $('.mn-say')?.textContent; rail(); if (S.mode === 'fonts') fontView(); else if (S.mode === 'screens') screenView(); insp(); say(m);
  }
  const DIALS = [['size', 'Size', 50, 160, 1, '%'], ['width', 'Width', 40, 200, 1, '%'], ['weight', 'Bolder', 0, 3, .25, ''], ['slant', 'Lean', 0, 25, 1, '°'],
    ['outline', 'Outline', 0, 4, .25, ''], ['space', 'Spacing', -4, 8, .25, ''], ['dy', 'Up / down', -8, 8, .5, '']];
  function fontInsp(box, f) {
    const st = f.set, cur = st && FN.ttfs.find(t => t.id === st.font), any = FN.fonts.some(x => x.set);
    const val = k => k === 'slant' ? (st.slant ?? st.deg) : st[k];
    box.innerHTML = `<div class="tm-sec"><h3>${h(f.label)}</h3><p class="tm-note" style="margin-top:0">${h(f.what)}.</p>
        <div class="ue-fpick"><button type="button" class="ue-fcur mn-fpick" ${state.mod ? '' : 'disabled'} title="choose a font (search, browse)">${cur ? `<span class="smp" style="${fontFace(cur, state.mod)}">Hitz 2026</span><small>${h(cur.label)}</small>` : `<span>${st ? h(st.font.slice(2)) + ' (not found)' : 'The game\'s font'}</span>`}<i>▾</i></button></div>
        ${st ? `<div class="mn-dials">${DIALS.map(([k, n, lo, hi, step, u]) => `<label><span>${n}</span><input type="range" data-d="${k}" min="${lo}" max="${hi}" step="${step}" value="${val(k)}"><output>${val(k)}${u}</output></label>`).join('')}
          <label class="mn-ck" title="narrowed, or widened and spaced out, until words are about as long as in the game's font: the menus are laid out for that"><input type="checkbox" data-d="fit"${st.fit ? ' checked' : ''}> Words as long as the game's</label>
          <div class="mn-cols"><label>Letters <input type="color" data-d="fill" value="${st.fill || f.fill}"></label><label>Outline <input type="color" data-d="line" value="${st.line || f.line}"></label></div></div>
        <p class="tm-note">The game colours the letters too (yellow for the one picked): light letters take its colours best.</p>` : ''}
        ${f.caseable ? `<div class="mn-case"><span>Case</span><div class="ue-filter">${CASES.map(([v, n, tip]) => `<button data-case="${v}" title="${tip}"${(f.case || '') === v ? ' class="on"' : ''}${state.mod ? '' : ' disabled'}>${n}</button>`).join('')}</div></div>
          <p class="tm-note">The words of the menus' layouts in this font. ${f.case === 'upper' || f.case === 'lower' ? 'The names and words the game fills in follow too.' : f.case ? 'The names and words the game fills in stay as they are.' : ''}</p>
          <label class="mn-keep"><span>Keep as written</span><input type="text" class="mn-keepw" placeholder="words, e.g. NHL CPU" value="${h(FN.keep || '')}"${state.mod ? '' : ' disabled'} title="kept with this spelling whatever the case (every font); ${h(FN.keep_builtin)} are kept anyway"></label>` : ''}
        <div class="mn-acts">${st ? '<button class="ue-btn mn-fall" title="the same font file for all seven, each in its own style">Use for every menu font</button><button class="ue-btn mn-fx">Back to the game\'s</button>' : ''}${any ? '<button class="ue-btn mn-fxa">All back to the game\'s</button>' : ''}</div>
        ${state.mod ? '' : '<p class="tm-note warn">Choose or create a mod first (top right).</p>'}<p class="tm-note mn-say"></p></div>
      <div class="tm-sec"><h3>Used on</h3><div class="mn-on">${f.screens.slice(0, 24).map(s => `<button data-go="${h(s)}">${h((data.screens.find(x => x.id === s) || {}).name || s)}</button>`).join('') || '<span class="muted">Only while playing.</span>'}${f.screens.length > 24 ? `<span class="muted">and ${f.screens.length - 24} more</span>` : ''}</div>
        <p class="tm-note">The ™ © ® marks and the pad's buttons stay the game's.</p></div>`;
    const choice = () => { const { deg, ...c } = st; return c; };
    $('.mn-fpick').onclick = () => fontBrowse({ title: f.label + ': font', cur: st ? st.font : '', sample: 'Hitz 2026', own: [['', 'The game\'s font', '2003']], ttfs: FN.ttfs, mod: state.mod,
      pick: v => putFont([f.id], v ? { ...(st ? choice() : FN.default), slant: null, font: v } : null, true),
      add: async file => { try { const r = await api('/api/uniform/font', { mod: state.mod, name: file.name, data: (await read(file)).data }); putFont([f.id], { ...(st ? choice() : FN.default), slant: null, font: r.id }, true); } catch (e) { say(e.message, true); } } });
    box.querySelectorAll('[data-d]').forEach(n => n.oninput = () => {
      const k = n.dataset.d, v = n.type === 'checkbox' ? n.checked : n.type === 'color' ? n.value : +n.value;
      st[k] = v; if (n.type === 'range') n.nextElementSibling.textContent = v + DIALS.find(d => d[0] === k)[5];
      clearTimeout(due); due = setTimeout(() => putFont([f.id], choice()), 250);
    });
    box.querySelectorAll('[data-case]').forEach(b => b.onclick = () => putCase({ id: f.id, case: b.dataset.case }));
    if ($('.mn-keepw')) $('.mn-keepw').onchange = e => putCase({ keep: e.target.value });
    if ($('.mn-fall')) $('.mn-fall').onclick = () => putFont(FN.fonts.map(x => x.id), { font: st.font }, true);
    if ($('.mn-fx')) $('.mn-fx').onclick = () => putFont([f.id], null, true);
    if ($('.mn-fxa')) $('.mn-fxa').onclick = () => confirm('Every menu font back to the game\'s own?') && putFont(FN.fonts.map(x => x.id), null, true);
    goOn(box);
  }
  const goOn = box => box.querySelectorAll('[data-go]').forEach(b => b.onclick = () => {
    S.mode = 'screens'; S.screen = b.dataset.go; S.q = $('.mn-q').value = ''; draw();
    el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' });
  });

  function draw() {
    rail();
    if (S.mode === 'screens') screenView().catch(e => { if (!dead) $('.mn-body').innerHTML = `<div class="tm-empty">${h(e.message)}</div>`; });
    else if (S.mode === 'fonts') fontView().catch(e => say(e.message, true));
    else { seq++; grid(); }
    insp();
  }
  draw();
  el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' });
  return { destroy() { dead = true; ro.disconnect(); } };
}
