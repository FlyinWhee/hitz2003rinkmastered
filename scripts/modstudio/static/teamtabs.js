// Hitz Mod Studio: the team tabs besides Uniforms -- Overview, Players, Logo. Each is
// tab(body, ctx) -> { refresh() }, in the shell's panes (a stage, an inspector at the right).
// ctx: { team (the slot), changed() (the team page's unsaved marks), nhl (the team's NHL abbreviation or null) }.
import { state, api, h, enc, logoUrl, portraitUrl, portraitV, ovr, avg, player, playersOf, RATINGS, POS, HANDS, VISORS } from './core.js';
import { panes } from './shell.js';

const imgOff = `onerror="this.style.visibility='hidden'"`;
const ftIn = inch => inch ? `${Math.floor(inch / 12)}′${inch % 12}″` : '';
const hand = p => p.shoots === 1 ? 'R' : 'L';

// ------------------------------------------------------------------ Overview
// the team card (how the game shows the team, its strength, the starting line), the team's details at the right
export function overview(body, ctx) {
  const P = panes(body);
  P.stage.classList.add('tm-stage');
  const t = () => state.data.teams[ctx.team];

  const card = () => {
    const tm = t(), ps = playersOf(tm), by = k => ps.filter(p => p.position === k);
    const stat = (v, l, tip = '') => `<div class="tm-stat" title="${tip}"><b>${v}</b><small>${l}</small></div>`;
    const line = tm.line || [];
    P.stage.innerHTML = `<div class="tm-card"><img src="${logoUrl(tm.index)}" alt="" ${imgOff}>
        <div><h2>${h(tm.city)} ${h(tm.name)}</h2><div class="sub">${h(tm.full)}${tm.arena ? ' · ' + h(tm.arena) : ''}${tm.location ? ', ' + h(tm.location) : ''}</div>
          <div class="tm-stats">${stat(avg(ps), 'Team OVR', 'the average overall of the players the game dresses')}${stat(ps.length, 'Players')}
            ${[1, 2, 3, 0].map(k => stat(avg(by(k)), POS[k] + ' · ' + by(k).length, 'average overall of the ' + POS[k] + 's')).join('')}</div></div></div>
      ${line.length ? `<div class="tm-line">${line.map((id, k) => { const p = id == null ? null : player(id);
        return `<figure>${p ? `<img src="${portraitUrl(p)}" alt="" ${imgOff}>` : '<img alt="" style="visibility:hidden">'}
          <figcaption>${p ? `${h(p.first)} ${h(p.last)}<small>${POS[p.position]} · OVR ${ovr(p)}</small>` : `<span class="muted">the game picks</span><small>${k < 3 ? 'skater' : 'goalie'}</small>`}</figcaption></figure>`; }).join('')}</div>
        <p class="tm-note" style="text-align:center">The starting line: on the ice at the opening face-off.</p>` : ''}`;
  };

  // the starters (lines.db): three skaters and a goalie from the players the game dresses (its goalies, its
  // first 9 skaters); empty = the game picks (best overall)
  const starters = () => {
    const tm = t();
    if (!tm.line || !tm.roster.length) return '<p class="tm-note">This team has no starting line in the game data.</p>';
    const ps = playersOf(tm), gs = ps.filter(p => p.position === 0), ss = ps.filter(p => p.position !== 0).slice(0, 9);
    return `<div class="tm-fields">${tm.line.map((v, k) => `<label>${k < 3 ? 'Skater ' + (k + 1) : 'Goalie'}</label><select data-line="${k}">
      <option value="">(the game picks)</option>${(k < 3 ? ss : gs).map(p => `<option value="${p.id}"${p.id === v ? ' selected' : ''}>${POS[p.position]} ${h(p.first)} ${h(p.last)} · ${ovr(p)}</option>`).join('')}</select>`).join('')}</div>
      <p class="tm-note">On the ice at the opening face-off (the team's stars); a player can change them on Choose Players.</p>`;
  };

  const insp = () => {
    const tm = t();
    const fld = (k, l, tip) => `<label title="${tip || ''}">${l}</label><input data-k="${k}" value="${h(tm[k])}"${k === 'abbr' ? ' maxlength="3"' : k === 'location' ? ' maxlength="31"' : ''}>`;
    P.insp.innerHTML = `<div class="tm-sec"><h3>Team</h3><div class="tm-fields">
        ${fld('city', 'City')}${fld('name', 'Name')}${fld('full', 'Full name', 'the long name some menus show')}${fld('abbr', 'Abbreviation', '3 letters, in menus and the HUD')}
        ${fld('arena', 'Arena')}${fld('location', 'Location', 'the arena\'s city, as the game shows it')}</div>
        <p class="tm-note">Names show in menus and the HUD.</p></div>
      <div class="tm-sec"><h3>Starting line</h3>${starters()}</div>`;
    P.insp.querySelectorAll('input[data-k]').forEach(i => i.oninput = () => { t()[i.dataset.k] = i.value; card(); ctx.changed(); });
    P.insp.querySelectorAll('select[data-line]').forEach(s => s.onchange = () => {
      const tm = t(), k = +s.dataset.line, v = s.value === '' ? null : +s.value;
      const line = (tm.line || [null, null, null, null]).slice();
      const j = line.indexOf(v); if (v !== null && j >= 0 && j !== k) line[j] = line[k];   // picked from another slot: swap
      line[k] = v; tm.line = line; insp(); card(); ctx.changed(); });
  };

  const draw = () => { card(); insp(); };
  draw();
  return { refresh: draw };
}

// ------------------------------------------------------------------ Players
// the roster as the game dresses it (and as the import made it), one player in the inspector:
// his ratings, and the NHL data they were computed from
export function players(body, ctx) {
  const P = panes(body);
  P.stage.classList.add('tm-stage');
  const t = () => state.data.teams[ctx.team];

  const table = () => {
    const tm = t(), ps = playersOf(tm);
    if (!ps.some(p => p.id === state.player)) state.player = ps.length ? ps[0].id : null;
    const groups = [[0, 'Goalies'], [1, 'Centres'], [2, 'Wingers'], [3, 'Defence']];
    const chg = p => JSON.stringify(p) !== JSON.stringify(state.orig.players[p.index]);
    const row = p => `<tr class="pl${p.id === state.player ? ' on' : ''}${chg(p) ? ' chg' : ''}" data-id="${p.id}">
        <td><img class="pt" loading="lazy" src="${portraitUrl(p)}" alt="" ${imgOff}></td><td class="n">${p.number}</td>
        <td><b>${h(p.first)} ${h(p.last)}</b></td><td>${POS[p.position]}</td><td>${hand(p)}</td><td>${ftIn(p.height)}</td><td class="n">${p.weight || ''}</td>
        <td class="n"><b>${ovr(p)}</b></td><td class="n muted">${p.ref_ovr || ''}</td>${RATINGS.slice(0, 5).map(([k]) => `<td class="n">${p[k]}</td>`).join('')}</tr>`;
    P.stage.innerHTML = `<table class="tm-roster"><thead><tr><th></th><th>#</th><th>Name</th><th>Pos</th><th title="shoots / catches">Hand</th><th>Ht</th><th>Wt</th>
        <th title="the game's overall, from speed, passing, shooting, checking and toughness">OVR</th><th title="EA SPORTS NHL 27, for reference">NHL 27</th>
        ${RATINGS.slice(0, 5).map(r => `<th title="raw rating (0-100); the game shows about 30 + 0.7 x raw">${r[1]}</th>`).join('')}</tr></thead>
      <tbody>${groups.map(([k, n]) => { const g = ps.filter(p => p.position === k);
        return g.length ? `<tr class="grp"><td colspan="14">${n} · ${g.length}</td></tr>` + g.map(row).join('') : ''; }).join('')}</tbody></table>
      ${ps.length ? '' : '<p class="tm-note">No players on this team.</p>'}`;
    P.stage.querySelectorAll('tr.pl').forEach(r => r.onclick = () => { state.player = +r.dataset.id; table(); insp(); });
  };

  const nhlData = p => {
    const n = p.nhl; if (!n) return '<p class="tm-note">Not from the NHL import: the game\'s own player, or entered by hand.</p>';
    const g = p.position === 0, pc = v => v == null ? '?' : Math.round(v * 100) + 'th';
    const ln = (s, l) => !l ? `<b>${s}</b> —` : g ? `<b>${s}</b> ${l.gp} GP, ${l.gs} GS, ${l.sv != null ? l.sv.toFixed(3) : '-'} SV%, ${l.gaa != null ? l.gaa.toFixed(2) : '-'} GAA, ${l.w} W`
      : `<b>${s}</b> ${l.gp} GP, ${l.g}-${l.a}-${l.p}, ${l.pm > 0 ? '+' : ''}${l.pm}, ${l.pim} PIM, ${l.sog} SOG, ${l.hits} hits, ${l.blk} blk, ${l.tk} tk, ${l.toi} TOI`;
    return `<div class="tm-nhl">${Object.entries(n.seasons || {}).map(([s, l]) => ln(s, l)).join('<br>')}
      ${!g && n.edge && n.edge.mph ? `<br>EDGE: top speed ${n.edge.mph.toFixed(1)} mph, ${n.edge.bursts.toFixed(1)} bursts over 20 mph a game${n.edge.shotmph ? `, hardest shot ${n.edge.shotmph.toFixed(0)} mph` : ''}`
        : !g && n.edge ? `<br>EDGE: top speed ${pc(n.edge.speed)} pct, bursts ${pc(n.edge.bursts)}, shot speed ${pc(n.edge.shot)}` : ''}
      ${g && n.edge && n.edge.gsax100 != null ? `<br>EDGE: ${n.edge.gsax100 >= 0 ? '+' : ''}${n.edge.gsax100.toFixed(2)} goals saved per 100 shots over the league (for where the shots came from)${n.edge.hdsv ? `, high-danger SV% ${n.edge.hdsv.toFixed(3)}` : ''}` : ''}
      ${n.ea_est != null ? `<br>EA SPORTS NHL overall: estimated ${n.ea_est}${p.ref_ovr ? `, EA's own ${p.ref_ovr}` : ''}` : ''}
      <br>Age ${n.age ?? '?'}${n.rank ? ' · ' + h(n.rank) : ''}${p.basis ? '<br><span class="muted">Rated from: ' + h(p.basis) + '</span>' : ''}</div>`;
  };

  // the player's own head and face in 3D (a made or borrowed one, or the game's); none: the shared head
  let headView = null, headOf = null;
  const head = async p => {
    const q = `mod=${enc(state.mod)}&first=${enc(p.first)}&last=${enc(p.last)}`, el = P.insp.querySelector('#tmhead');
    if (headView) { headView.dispose(); headView = null; }
    headOf = q;
    const r = await fetch('/api/head/model?' + q);
    if (headOf !== q || !el.isConnected) return;
    if (!r.ok) { el.classList.add('none'); el.textContent = 'No head of his own: in the game he wears the shared head and face.'; return; }
    const model = await r.json(), { HeadViewer } = await import('/static/head3d.js');
    if (headOf !== q || !el.isConnected) return;
    headView = new HeadViewer(el, model, '/api/head/face.png?' + q);
    const bar = P.insp.querySelector('#tmheadbar'); bar.hidden = false;
    bar.querySelectorAll('button').forEach(b => b.onclick = () => headView.view(+b.dataset.deg));
  };

  // the player's headshot: his portrait is cut from it, his face (Faces tab) made from it
  const headshot = async p => {
    const btn = P.insp.querySelector('#tmshot'), back = P.insp.querySelector('#tmshotnhl'), f = P.insp.querySelector('#tmshotf'), w = P.insp.querySelector('#tmshotw');
    if (!btn || !state.mod) { if (btn) btn.hidden = true; return; }
    const say = t => { w.hidden = !t; w.textContent = t || ''; };
    const id = `${p.first} ${p.last}`;
    const set = async data => {
      btn.disabled = back.disabled = true; say(data ? 'Reading the picture…' : '');
      let res, made = false;
      try { const i = await api('/api/face/info?mod=' + enc(state.mod)); made = Object.values(i.made).some(r => r.name === id); } catch (e) { /* no faces here */ }
      try { res = await api('/api/face/photo', { mod: state.mod, first: p.first, last: p.last, data, headshot: p.headshot || '' }); }
      catch (e) { say(String(e.message || e)); btn.disabled = back.disabled = false; return; }
      portraitV[id] = Date.now();
      if (made) { try { await api('/api/face/make', { mod: state.mod, players: [{ first: p.first, last: p.last, nhl_id: p.nhl_id }] }); } catch (e) { /* a job is running: remade later from the Faces tab */ } }
      table(); insp();
      const w2 = P.insp.querySelector('#tmshotw');
      if (w2) { const t = (res.warning ? `Used, but ${res.warning}. ` : '') + (made ? 'His face is being remade from it.' : '') + ' The game gets the portrait at the next Save & build.'; w2.hidden = false; w2.classList.remove('bad'); w2.textContent = t.trim(); }
    };
    btn.onclick = () => f.click();
    f.onchange = () => { const x = f.files[0]; if (!x) return; const rd = new FileReader(); rd.onload = () => set(rd.result); rd.readAsDataURL(x); };
    back.onclick = () => set('');
    try {                              // what can be done here (looked up after the buttons work)
      const info = await api('/api/face/info?mod=' + enc(state.mod));
      if (!btn.isConnected) return;
      if (info.missing) { btn.disabled = true; btn.title = info.missing; }
      back.hidden = !(info.photos || {})[id] || !p.headshot;
    } catch (e) { /* left as is */ }
  };

  const insp = () => {
    const p = state.player == null ? null : player(state.player);
    if (!p) { P.insp.innerHTML = '<div class="tm-sec"><p class="tm-note">Pick a player.</p></div>'; return; }
    const txt = (k, l) => `<label>${l}</label><input data-k="${k}" value="${h(p[k])}">`;
    P.insp.innerHTML = `<div class="tm-sec"><div class="tm-pl"><img src="${portraitUrl(p)}" alt="" ${imgOff}>
        <div><h3 style="margin:0;text-transform:none;letter-spacing:0;color:var(--ue-text);font-size:17px">${h(p.first)} ${h(p.last)}</h3>
          <div class="muted">#${p.number} · ${POS[p.position]} · ${p.position === 0 ? 'catches' : 'shoots'} ${hand(p)} · ${ftIn(p.height)}, ${p.weight} lb</div>
          <div style="margin-top:8px;font-size:22px;font-weight:700">${ovr(p)} <small class="muted" style="font-size:12px;font-weight:400">OVR${p.ref_ovr ? ` · NHL 27: ${p.ref_ovr}` : ''}</small></div>
          <div class="tm-shotbtns"><button class="mini" id="tmshot">Change headshot…</button>
            <button class="mini ghost" id="tmshotnhl" hidden>Back to the NHL headshot</button>
            <input type="file" id="tmshotf" accept="image/png,image/jpeg,image/webp" hidden></div></div></div>
        <p class="tm-note bad" id="tmshotw" hidden></p></div>
      <div class="tm-sec"><h3>Head <small class="muted" style="text-transform:none;letter-spacing:0">drag to turn</small></h3>
        <div class="tm-hd3" id="tmhead"></div>
        <div class="tm-headbar" id="tmheadbar" hidden>${[['Front', 0], ['Three-quarter', 40], ['Side', 90], ['Back', 180]].map(([l, d]) => `<button class="mini" data-deg="${d}">${l}</button>`).join('')}</div></div>
      <div class="tm-sec"><h3>NHL data</h3>${nhlData(p)}</div>
      <div class="tm-sec"><h3>Ratings <small class="muted" style="text-transform:none;letter-spacing:0">raw 0–100</small></h3>
        <div class="tm-rt">${RATINGS.map(([k, l]) => `<label>${l}<input type="number" min="0" max="100" data-k="${k}" value="${p[k]}"></label>`).join('')}</div>
        <p class="tm-note">A tweak here is saved with the team. A new import replaces it (locks come with the tunable import).</p></div>
      <div class="tm-sec"><h3>Player</h3><div class="tm-fields">${txt('first', 'First')}${txt('last', 'Last')}
        <label>Number</label><input type="number" min="0" max="99" data-k="number" value="${p.number}">
        <label>Position</label><select data-k="position">${POS.map((n, i) => `<option value="${i}"${p.position === i ? ' selected' : ''}>${n}</option>`).join('')}</select>
        <label>Hand</label><select data-k="shoots"><option value="0"${p.shoots !== 1 ? ' selected' : ''}>Left</option><option value="1"${p.shoots === 1 ? ' selected' : ''}>Right</option></select>
        <label title="the hands' skin, seen in a fight">Skin (hands)</label><select data-k="hands">${HANDS.map(([v, n]) => `<option value="${v}"${(p.hands >= 1 && p.hands <= 4 ? p.hands : 1) === v ? ' selected' : ''}>${n}</option>`).join('')}</select>
        ${p.position === 0 ? '' : `<label>Visor</label><select data-k="visor">${VISORS.map(([v, n]) => `<option value="${v}"${(p.visor || 0) === v ? ' selected' : ''}>${n}</option>`).join('')}</select>`}</div>
        <p class="tm-note">Skin: the hands' texture (a face made for him on the Faces tab sets it). Visor: on his helmet.</p></div>`;
    head(p);
    headshot(p);
    P.insp.querySelectorAll('[data-k]').forEach(i => i.oninput = i.onchange = () => {
      const num = i.type === 'number' || i.tagName === 'SELECT';
      p[i.dataset.k] = num ? +i.value : i.value;
      table(); ctx.changed();
    });
  };

  const draw = () => { table(); insp(); };
  draw();
  return { refresh: draw };
}

// ------------------------------------------------------------------ Logo
// the team's logo as the game uses it (spinning 3D logo, menus, centre ice, pennant); its source at the right.
// Logo changes are builds: they are written to the mod right away.
export function logo(body, ctx) {
  const P = panes(body);
  P.stage.classList.add('tm-stage');
  let v = Date.now();

  const draw = async () => {
    const L = (await api('/api/logos?mod=' + enc(state.mod))).teams, me = L.find(x => x.slot === ctx.team);
    if (!body.isConnected) return;
    const looks = [['face', '3D logo (spinning, menus)'], ['icon', 'Menus and records'], ['ice', 'Centre ice'], ['pen', 'Pennant']];
    const src = look => `/api/logos/img?mod=${enc(state.mod)}&slot=${ctx.team}&look=${look}&v=${v}`;
    P.stage.innerHTML = me && me.built
      ? `<div class="tm-logos">${looks.map(([k, n]) => `<figure><img src="${src(k)}" alt="" ${imgOff}><figcaption>${n}</figcaption></figure>`).join('')}</div>`
      : `<div class="tm-empty">The logos are not built into this mod yet. Build them for every team once (Tools, or the button at the right); after that each team can take its own.</div>`;
    P.insp.innerHTML = `<div class="tm-sec"><h3>Source</h3>
        <p style="margin:0 0 10px">${me && me.custom ? '<span class="ue-pill t">Your own logo</span>' : '<span class="ue-pill">NHL.com</span> the team\'s current logo'}</p>
        <div style="display:flex;gap:8px;flex-wrap:wrap"><button class="ue-btn lown">Use my own…</button>${me && me.custom ? '<button class="ue-btn lnhl">Back to NHL.com</button>' : ''}</div>
        <p class="tm-note">A PNG or SVG with a transparent background, drawn in the game's style at the game's sizes.</p></div>
      ${me && me.built ? `<div class="tm-sec"><h3>Pennants</h3><label><input type="checkbox" class="lpen"${me.pennant ? ' checked' : ''}> New pennants</label>
        <p class="tm-note">The six division-champion pennants: redrawn plain (logo, lettering in the team's colour), or the game's own hand-made ones.</p></div>`
        : `<div class="tm-sec"><button class="ue-btn primary lall">Build every team's logos</button><p class="tm-note">About a minute.</p></div>`}
      <div class="tm-sec"><p class="tm-note" style="margin:0">Logo changes are written to the mod right away (no Save needed). Restart the game to see them.</p><div class="ue-status lst" style="margin-top:8px"></div></div>
      <input type="file" class="lfile" accept=".png,.svg,image/png,image/svg+xml" hidden>`;
    const st = P.insp.querySelector('.lst');
    const run = async (msg, fn) => {
      st.textContent = msg; P.insp.querySelectorAll('button, input').forEach(b => b.disabled = true);
      try { const r = await fn(); v = Date.now(); await draw();
        const s2 = P.insp.querySelector('.lst');
        if (s2 && r && r.textures !== undefined) { s2.className = 'ue-status ok lst'; s2.textContent = `${r.textures} texture(s), ${r.models} 3D model(s) written.`; }
      } catch (e) { st.textContent = e.message; P.insp.querySelectorAll('button, input').forEach(b => b.disabled = false); }
    };
    const q = s => P.insp.querySelector(s);
    if (q('.lall')) q('.lall').onclick = () => run('Building… (about a minute)', () => api('/api/logos/build', { mod: state.mod }));
    if (q('.lpen')) q('.lpen').onchange = e => run('Building…', () => api('/api/logos/pennant', { mod: state.mod, slot: ctx.team, on: e.target.checked }));
    if (q('.lnhl')) q('.lnhl').onclick = () => run('Building…', () => api('/api/logos/reset', { mod: state.mod, slot: ctx.team }));
    q('.lown').onclick = () => { const f = q('.lfile'); f.value = '';
      f.onchange = () => { const rd = new FileReader();
        rd.onload = () => run('Building…', () => api('/api/logos/custom', { mod: state.mod, slot: ctx.team, data: rd.result, name: f.files[0].name }));
        rd.readAsDataURL(f.files[0]); };
      f.click(); };
  };
  draw();
  return { refresh: draw };
}
