// Hitz Mod Studio: Menus -- every picture of the game's menus, replaced one by one or many at once (menuart.py).
// Two ways in: Screens draws a menu from its layout, and a click picks the picture under the pointer; Images
// lists them all by kind. Changes are written to the mod at once (there is nothing to save).
import { state, api, h, enc, store } from './core.js';

const W = 640, H = 480;                        // the game's screen units
const LINES = 1080 / H;                        // what a menu unit is at Render Scale Auto's most (1080 lines)
const BACKDROP = 'bg.fng';

export async function menusPage(el) {
  const data = await api('/api/menus' + (state.mod ? '?mod=' + enc(state.mod) : ''));
  const S = state.menus = state.menus || { mode: 'screens', screen: 'mainmenu.fng', group: 'back', img: null, q: '', back: true, orig: false };
  const byId = {}; let groups = data.groups;
  let movie = true;                             // the moving picture in the backdrop's arc (mod.ini menu_movie)
  const take = d => { movie = d.movie; d.images.forEach(i => byId[i.id] = i); groups = d.groups; };
  take(data);
  let dead = false;

  el.innerHTML = `<div class="mn"><aside class="ue-rail"><div class="ue-rail-head">
      <div class="ue-filter mn-mode"><button data-m="screens">Screens</button><button data-m="images">Images</button></div>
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
    const a = document.createElement('a'); a.href = URL.createObjectURL(await r.blob()); a.download = name + '.zip'; a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 10000);
    say(`${ids.length} picture(s) in ${name}.zip. Edit them, keep their names, then use Load pictures….`);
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
    $('.mn-q').placeholder = S.mode === 'screens' ? 'Find a screen' : 'Find an image';
    if (S.mode === 'screens') {
      const has = new Set(changed().flatMap(i => i.screens));
      $('.mn-list').innerHTML = data.screens.filter(s => !q || s.name.toLowerCase().includes(q)).map(s =>
        `<button class="mn-it${s.id === S.screen ? ' on' : ''}" data-s="${h(s.id)}"><span>${h(s.name)}</span>${has.has(s.id) ? dot : ''}<small>${s.n}</small></button>`).join('')
        || '<p class="tm-note">No screen has that name.</p>';
    } else {
      const n = {}, c = {};
      Object.values(byId).forEach(i => { n[i.group] = (n[i.group] || 0) + 1; if (i.size) c[i.group] = 1; });
      $('.mn-list').innerHTML = [['*', 'Replaced in this mod', changed().length], ...groups.map(([g, t]) => [g, t, n[g]])].map(([g, t, m]) =>
        `<button class="mn-it${g === S.group && !q ? ' on' : ''}" data-g="${g}"><span>${h(t)}</span>${c[g] ? dot : ''}<small>${m || 0}</small></button>`).join('');
    }
    el.querySelectorAll('[data-s]').forEach(b => b.onclick = () => { S.screen = b.dataset.s; S.img = null; draw(); });
    el.querySelectorAll('[data-g]').forEach(b => b.onclick = () => { S.group = b.dataset.g; S.q = $('.mn-q').value = ''; draw(); });
  }
  el.querySelectorAll('.mn-mode button').forEach(b => b.onclick = () => { S.mode = b.dataset.m; S.q = $('.mn-q').value = ''; draw(); el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' }); });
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
  const layout = async id => layouts[id] = layouts[id] || await api('/api/menus/screen?id=' + enc(id));
  let items = [], imgs = {}, hover = null, seq = 0, pickAt = null;

  async function screenView() {
    const my = ++seq, s = data.screens.find(s => s.id === S.screen) || data.screens[0], over = /^(In game|Pop-up)/.test(s.name);
    const bare = over || s.id === BACKDROP || s.id === 'title.fng';
    $('.mn-bar').innerHTML = `<b>${h(s.name)}</b><span class="spacer"></span>
      ${bare ? '' : `<label title="the backdrop most screens are drawn over"><input type="checkbox" class="mn-back"${S.back ? ' checked' : ''}> Backdrop</label>`}
      ${over || s.id === 'title.fng' ? '' : movieBox()}
      <div class="ue-seg"><button data-o="0" class="${S.orig ? '' : 'on'}">This mod</button><button data-o="1" class="${S.orig ? 'on' : ''}">Original</button></div>`;
    if (!$('.mn-screen')) $('.mn-body').innerHTML = `<div class="mn-screen"><canvas></canvas></div>
      <p class="mn-hint">Click a picture to change it; click again for the one behind it. 3D models, movies and what the game fills in while playing are not drawn.</p><div class="mn-strip"></div>`;
    wireMovie($('.mn-bar'));
    if ($('.mn-back')) $('.mn-back').onchange = e => { S.back = e.target.checked; screenView(); };
    el.querySelectorAll('[data-o]').forEach(b => b.onclick = () => { S.orig = b.dataset.o === '1'; screenView(); });
    const lay = await layout(s.id);
    let L = lay.items;
    if (S.back && !bare)
      L = (await layout(BACKDROP)).items.filter(t => t.img === 'background' || (t.img === 'polygon_black' && t.w >= W) || t.img === 'd_slider').concat(L);
    const ids = [...new Set(L.map(t => t.img).filter(Boolean))], got = await Promise.all(ids.map(pic));
    if (my !== seq || dead) return;
    items = L; imgs = Object.fromEntries(ids.map((i, k) => [i, got[k]]));
    paint();
    $('.mn-strip').innerHTML = [...new Set(L.filter(t => t.img && !t.locked).map(t => t.img))].map(i =>
      `<button class="mn-c${i === S.img ? ' on' : ''}${byId[i]?.size ? ' chg' : ''}" data-i="${h(i)}" title="${h(label(i))}"><span class="mn-p">${thumb(i, 96)}</span></button>`).join('');
    el.querySelectorAll('.mn-strip .mn-c').forEach(b => {
      b.onclick = () => select(b.dataset.i);
      b.onmouseenter = () => { hover = b.dataset.i; paint(); }; b.onmouseleave = () => { hover = null; paint(); };
      dropOn(b, b.dataset.i);
    });
  }
  function select(i) { S.img = i; el.querySelectorAll('.mn-strip .mn-c').forEach(c => c.classList.toggle('on', c.dataset.i === i)); paint(); insp(); }

  // an image in its menu colour (the game multiplies them)
  function tinted(m, col) {
    if (col.every(c => c > 250)) return m;
    const k = m.src + col; if (tints.has(k)) return tints.get(k);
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
        g.font = `italic ${t.big ? 800 : 700} ${(t.big ? 22 : 15) * Math.abs(t.k)}px "Segoe UI", system-ui, sans-serif`;
        g.textAlign = t.just & 1 ? 'center' : t.just & 2 ? 'right' : 'left'; g.textBaseline = t.just & 4 ? 'middle' : 'top';
        g.fillStyle = `rgb(${t.col})`; g.fillText(t.text, t.x, t.y); continue;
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
      items.forEach(t => { if (t.img !== i || t.a < .03) return;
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
    if (!i) {
      box.innerHTML = `<div class="tm-sec"><h3>Menu pictures</h3>
        <p class="tm-note" style="margin-top:0">Pick a picture to replace it. A replacement may be larger than the game's: at two or four times its size it shows sharper, in the same place and at the same size on screen.</p>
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
        ${d && i.group !== 'frames' && Math.abs(Math.log((d[0] / d[1]) / (i.w / i.h))) > .04 ? `<p class="tm-note">The game stretches this one. A picture of ${fit.join(' × ')} keeps its shape on screen.</p>` : ''}
        <div class="mn-dl">The original, to work from: ${[1, 2, 4].map(n => `<a href="${url(i.id, { what: 'game', scale: n })}" download="${h(i.id)}${n > 1 ? '@' + n + 'x' : ''}.png">${i.w * n} × ${i.h * n}</a>`).join(' ')}</div></div>
      <div class="tm-sec"><h3>Used on</h3>${scr.length ? `<div class="mn-on">${scr.slice(0, 24).map(s => `<button data-go="${h(s.id)}">${h(s.name)}</button>`).join('')}${scr.length > 24 ? `<span class="muted">and ${scr.length - 24} more</span>` : ''}</div>`
    : '<p class="tm-note" style="margin-top:0">No layout names it: the game shows it when it needs it.</p>'}
        ${i.also.length ? `<p class="tm-note">The game has the same picture for ${i.also.map(a => h(label(a))).join(', ')}: they change together.</p>` : ''}</div>`;
    $('.mn-rep').onclick = () => choose(i.id);
    wireMovie(box);
    if ($('.mn-undo')) $('.mn-undo').onclick = () => reset([i.id]);
    if (!lock) dropOn(box, i.id);
    el.querySelectorAll('[data-go]').forEach(b => b.onclick = () => {
      S.mode = 'screens'; S.screen = b.dataset.go; S.q = $('.mn-q').value = ''; draw();
      el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' });
    });
  }

  function draw() {
    rail();
    if (S.mode === 'screens') screenView().catch(e => { if (!dead) $('.mn-body').innerHTML = `<div class="tm-empty">${h(e.message)}</div>`; });
    else { seq++; grid(); }
    insp();
  }
  draw();
  el.querySelector('.mn-it.on')?.scrollIntoView({ block: 'center' });
  return { destroy() { dead = true; ro.disconnect(); } };
}
