// Hitz Mod Studio: the team's Faces tab -- each player's own head and face, made from his NHL.com headshot
// (facegen.py, docs/MOD_FORMATS.md "Heads and faces"). A row per player: the headshot, his head from the
// front, three-quarter and side (still pictures, head3d.snapshots), the game texture his hair and sides come
// from. The inspector: his head to turn, the picture it is made from (his own one in place of the headshot: a
// smile, glasses), and the closest game textures to take the hair and sides from instead.
// Faces are made in a background job (/api/face/make) and written to the mod right away, like logos.
import { state, api, h, enc, playersOf, POS, portraitV } from './core.js';
import { panes } from './shell.js';

const ANGLES = [0, 40, 90];
const q = p => `mod=${enc(state.mod)}&first=${enc(p.first)}&last=${enc(p.last)}`;
const keyOf = (rec, p) => Object.keys(rec).find(k => rec[k].name === `${p.first} ${p.last}`);

export function teamTab(body, ctx) {
  const P = panes(body);
  P.stage.classList.add('tm-stage', 'fc');
  let info = null, sel = null, view = null, poll = null, alive = true, seenDone = -1;
  const shots = {}, warns = {}, handsSeen = {};   // handsSeen: player -> the face (its time) whose hands he was given       // warns: player id -> what was wrong with his own picture                    // "first last" -> {v (the record's time), urls}
  const team = () => playersOf(state.data.teams[ctx.team]).sort((a, b) => a.position - b.position || a.last.localeCompare(b.last));
  const recOf = p => { const k = keyOf(info.made, p); return k ? { key: k, ...info.made[k] } : null; };
  const running = () => info && info.job.running;
  const own = p => !!(info.photos || {})[`${p.first} ${p.last}`];
  const canMake = p => !!(p.nhl_id || own(p));
  const photoUrl = p => `/api/face/photo.png?nhl_id=${p.nhl_id || 0}&${q(p)}&v=${(info.photos || {})[`${p.first} ${p.last}`] || 0}`;

  const load = async () => {
    info = await api('/api/face/info' + (state.mod ? '?mod=' + enc(state.mod) : ''));
    // a face made since the tab opened gives the player its hands (players.db byte 57: saved with the team)
    let set = false;
    for (const p of team()) {
      const r = recOf(p), id = `${p.first} ${p.last}`, was = handsSeen[id];
      handsSeen[id] = r ? r.made : 0;
      if (was === undefined || !r || !r.hands || r.made <= was) continue;     // (the first look only takes note)
      if (p.hands !== r.hands) { p.hands = r.hands; set = true; }
    }
    if (set && ctx.changed) ctx.changed();
  };

  const make = async (ps, donor) => {
    if (!ps.length) return;
    const players = ps.map(p => ({ first: p.first, last: p.last, nhl_id: p.nhl_id, ...(donor ? { donor } : {}) }));
    try { await api('/api/face/make', { mod: state.mod, players }); } catch (e) { alert(e.message || e); return; }
    await load(); bar(); watch();
  };

  // the job: progress in the bar, rows redrawn as their faces land
  const watch = () => {
    clearInterval(poll);
    poll = setInterval(async () => {
      if (!alive) { clearInterval(poll); return; }
      const job = await api('/api/face/job');
      if (job.done !== seenDone || !job.running) { seenDone = job.done; await load(); rows(); if (sel) insp(); }
      info.job = job; bar();
      if (!job.running) clearInterval(poll);
    }, 1200);
  };

  const bar = () => {
    const ps = team(), made = ps.filter(p => recOf(p)).length, can = ps.filter(canMake), j = info.job;
    const busy = running(), mine = j.mod === state.mod;
    P.stage.querySelector('.fc-bar').innerHTML = info.missing
      ? `<p class="tm-note">${h(info.missing)}. Faces can be looked at, not made, in this copy of the Studio.</p>`
      : `<div class="fc-row1"><b>${made} of ${ps.length}</b>&nbsp;<span class="muted">players have a face made from their headshot</span>
          <span class="fc-sp"></span>
          <button id="fcmiss" ${busy || !can.some(p => !recOf(p)) ? 'disabled' : ''}>Make the missing</button>
          <button id="fcall" ${busy || !can.length ? 'disabled' : ''}>Remake all</button></div>
        ${busy && mine ? `<div class="fc-prog"><i style="width:${Math.round(100 * j.done / Math.max(j.total, 1))}%"></i></div>
          <p class="tm-note">Making ${j.done} / ${j.total}${j.current ? ': ' + h(j.current) : ''}…</p>` : ''}
        ${j.error && mine ? `<p class="tm-note bad">${h(j.error)}</p>` : ''}
        ${!busy && mine && j.log.some(l => /no face|no headshot/.test(l)) ? `<p class="tm-note">${j.log.filter(l => /no face|no headshot/.test(l)).map(h).join('<br>')}</p>` : ''}
        <p class="tm-note">Made from each player's NHL.com headshot (or one of your own: pick the player); hair, ears and neck from the game's closest face. Written to the mod right away (close the game first).</p>`;
    const m = P.stage.querySelector('#fcmiss'), a = P.stage.querySelector('#fcall');
    if (m) m.onclick = () => make(can.filter(p => !recOf(p)));
    if (a) a.onclick = () => { if (confirm(`Remake the faces of ${can.length} players? A hair donor chosen by hand is kept.`)) make(can); };
  };

  // a player's head as still pictures (made or the game's own); none: he wears the shared head
  const pictures = async (p, cell) => {
    const r = recOf(p), v = r ? r.made : 0, id = `${p.first} ${p.last}`;
    if (!shots[id] || shots[id].v !== v) {
      const m = await fetch('/api/head/model?' + q(p));
      if (!m.ok) { shots[id] = { v, urls: null }; }
      else {
        const { snapshots } = await import('/static/head3d.js');
        shots[id] = { v, urls: await snapshots(await m.json(), `/api/head/face.png?${q(p)}&v=${v}`, ANGLES) };
      }
    }
    if (!cell.isConnected) return;
    const u = shots[id].urls;
    cell.innerHTML = u ? u.map(s => `<img src="${s}" alt="">`).join('') : '<span class="muted fc-none">the shared head</span>';
  };

  const rows = () => {
    const box = P.stage.querySelector('.fc-list');
    box.innerHTML = team().map(p => {
      const r = recOf(p), busy = running();
      return `<div class="fc-pl ${sel === p.id ? 'on' : ''}" data-id="${p.id}">
        <div class="fc-nm"><b>${h(p.first)} ${h(p.last)}</b><small class="muted">#${p.number} · ${POS[p.position]}</small>
          ${r ? `<small class="muted" title="the game face the hair, ears and neck come from">hair: ${h(r.donor_name || r.donor)}${r.chosen ? ' (chosen)' : ''}</small>`
              : `<small class="muted">${canMake(p) ? 'no face of his own yet' : 'no headshot: pick him to add a picture'}</small>`}
          ${own(p) ? '<small class="muted">from your own picture</small>' : ''}
          <span class="fc-btns">${canMake(p) && !info.missing ? `<button class="mini" data-make="${p.id}" ${busy ? 'disabled' : ''}>${r ? 'Remake' : 'Make'}</button>` : ''}
            ${r ? `<button class="mini ghost" data-forget="${p.id}" ${busy ? 'disabled' : ''} title="back to the shared head">Remove</button>` : ''}</span></div>
        <div class="fc-photo">${canMake(p) ? `<img loading="lazy" src="${photoUrl(p)}" alt="" onerror="this.style.visibility='hidden'">` : ''}</div>
        <div class="fc-shots"><span class="muted fc-none">…</span></div></div>`;
    }).join('');
    box.querySelectorAll('.fc-pl').forEach(el => {
      const p = team().find(x => x.id === +el.dataset.id);
      pictures(p, el.querySelector('.fc-shots'));
      el.onclick = e => {
        if (e.target.dataset.make) { make([p]); return; }
        if (e.target.dataset.forget) {
          if (!confirm(`${p.first} ${p.last} goes back to the shared head?`)) return;
          api('/api/face/forget', { mod: state.mod, first: p.first, last: p.last }).then(load).then(() => { rows(); bar(); if (sel === p.id) insp(); })
            .catch(err => alert(err.message || err));
          return;
        }
        sel = p.id; box.querySelectorAll('.fc-pl').forEach(x => x.classList.toggle('on', +x.dataset.id === sel)); insp();
      };
    });
  };

  // the inspector: the head to turn; the closest game faces to take the hair and sides from
  const insp = async () => {
    if (view) { view.dispose(); view = null; }
    const p = sel == null ? null : team().find(x => x.id === sel);
    if (!p) { P.insp.innerHTML = '<div class="tm-sec"><p class="tm-note">Pick a player to turn his head and choose where his hair comes from.</p></div>'; return; }
    const r = recOf(p), busy = running();
    P.insp.innerHTML = `<div class="tm-sec"><h3>${h(p.first)} ${h(p.last)} <small class="muted" style="text-transform:none;letter-spacing:0">drag to turn</small></h3>
        <div class="tm-hd3" id="fchead"></div>
        <div class="tm-headbar" id="fcbar">${[['Front', 0], ['Three-quarter', 40], ['Side', 90], ['Back', 180]].map(([l, d]) => `<button class="mini" data-deg="${d}">${l}</button>`).join('')}</div></div>
      ${info.missing ? '' : `<div class="tm-sec"><h3>Made from</h3>
        <div class="fc-src">${canMake(p) ? `<img src="${photoUrl(p)}" alt="">` : '<span class="muted">no picture</span>'}
          <div><p class="tm-note">${own(p) ? 'Your own headshot (his portrait is cut from it too).' : p.nhl_id ? 'His NHL.com headshot.' : 'He has no NHL.com headshot.'}
            A smiling or glasses-wearing headshot makes a weaker face: a picture facing the camera, mouth closed, works best.</p>
            <button class="mini" id="fcpick" ${busy ? 'disabled' : ''}>Change headshot…</button>
            ${own(p) && p.nhl_id ? `<button class="mini ghost" id="fcnhl" ${busy ? 'disabled' : ''}>Back to the NHL headshot</button>` : ''}
            <input type="file" id="fcfile" accept="image/png,image/jpeg,image/webp" hidden></div></div>
        <p class="tm-note bad" id="fcwarn" ${warns[p.id] ? '' : 'hidden'}>${h(warns[p.id] || '')}</p></div>`}
      ${r && r.ranked && r.ranked.length ? `<div class="tm-sec"><h3>Hair and sides from</h3>
        <div class="fc-donors">${r.ranked.map((k, i) => `<button class="fc-dn ${k === r.donor ? 'on' : ''}" data-donor="${k}" ${busy || info.missing ? 'disabled' : ''}
            title="${h((r.ranked_names || [])[i] || k)}"><img src="/api/head/face.png?key=${k}" alt=""><small>${h((r.ranked_names || [])[i] || k)}</small></button>`).join('')}</div>
        <p class="tm-note">The game's faces closest to his skin, hair colour, hairline and beard, closest first; a pick remakes his face with it and is kept on a remake.
          ${r.chosen ? `<a href="#" id="fcauto">Back to the automatic choice</a>` : ''}</p></div>` : ''}`;
    const el = P.insp.querySelector('#fchead');
    const m = await fetch('/api/head/model?' + q(p));
    if (!el.isConnected || sel !== p.id) return;
    if (!m.ok) { el.classList.add('none'); el.textContent = 'No head of his own: in the game he wears the shared head and face.'; P.insp.querySelector('#fcbar').hidden = true; }
    else {
      const { HeadViewer } = await import('/static/head3d.js');
      if (!el.isConnected || sel !== p.id) return;
      view = new HeadViewer(el, await m.json(), `/api/head/face.png?${q(p)}&v=${r ? r.made : 0}`);
      P.insp.querySelectorAll('#fcbar button').forEach(b => b.onclick = () => view.view(+b.dataset.deg));
    }
    P.insp.querySelectorAll('[data-donor]').forEach(b => b.onclick = () => { if (b.dataset.donor !== r.donor || !r.chosen) make([p], b.dataset.donor); });
    const file = P.insp.querySelector('#fcfile'), warnEl = P.insp.querySelector('#fcwarn');
    const setPhoto = async data => {
      let res;
      try { res = await api('/api/face/photo', { mod: state.mod, first: p.first, last: p.last, data, headshot: p.headshot || '' }); portraitV[`${p.first} ${p.last}`] = Date.now(); }
      catch (e) { warns[p.id] = String(e.message || e); warnEl.hidden = false; warnEl.textContent = warns[p.id]; return; }
      warns[p.id] = res.warning ? `Used, but ${res.warning}.` : '';
      await load(); await make([p]);
    };
    if (file) {
      P.insp.querySelector('#fcpick').onclick = () => file.click();
      file.onchange = () => { const f = file.files[0]; if (!f) return; const rd = new FileReader(); rd.onload = () => setPhoto(rd.result); rd.readAsDataURL(f); };
    }
    const nh = P.insp.querySelector('#fcnhl'); if (nh) nh.onclick = () => setPhoto('');
    const au = P.insp.querySelector('#fcauto'); if (au) au.onclick = e => { e.preventDefault(); make([p], 'auto'); };
  };

  const draw = async () => {
    P.stage.innerHTML = '<div class="fc-bar card"></div><div class="fc-list"></div>';
    if (!state.mod) { P.stage.innerHTML = '<div class="tm-empty">Choose or create a mod first (top right): faces are built into a mod.</div>'; return; }
    await load(); if (!alive) return;
    bar(); rows(); insp();
    if (running()) watch();
  };
  draw();
  return { refresh: draw, destroy: () => { alive = false; clearInterval(poll); if (view) view.dispose(); } };
}
