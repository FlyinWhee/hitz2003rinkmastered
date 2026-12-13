// Hitz Mod Studio: the pages besides Teams -- Import (league-wide, saved as a whole), Tools (builds for
// every team, finding a player) and Mod (identity, title screen, package).
// Each is page(el, app) -> { destroy? }; app: { go(page, team, tab), reload(), loadMods(select) }.
import { state, api, h, enc, clone, ovr, avg, portraitUrl, teamName, dirtyTeams, loadData, POS, RATINGS } from './core.js';

const needMod = el => { el.innerHTML = '<div class="card">Choose or create a mod first (top right).</div>'; };

// ------------------------------------------------------------------ Import
// league-wide: the result is written to the mod as a whole (every team's unsaved edits give way)
async function saveLeague(app, data) {
  const n = dirtyTeams().length;
  if (n && !confirm(`${n} team(s) have unsaved changes; applying the import replaces them. Go on?`)) return false;
  const r = await api('/api/save', { mod: state.mod, data: { players: data.players, teams: data.teams } });
  await app.reload();
  return r;
}

export function importPage(el, app) {
  if (state.mod && state.impSetMod !== state.mod) {            // the mod's own dials, once per mod
    state.impSetMod = state.mod;
    api('/api/nhl/settings?mod=' + enc(state.mod)).then(s => { state.impSet = s; draw(); }).catch(() => {});
  }
  const draw = () => {
    const imp = state.imp;
    let review = '';
    if (imp && imp.source === 'nhl') {
      const byId = {}; imp.staged.players.forEach(p => byId[p.id] = p);
      const teams = imp.diff.teams.map(d => imp.staged.teams[d.index]);
      const set = state.impSet || {};
      review = `<div class="card"><b>Review — today's NHL</b><ul>${imp.notes.map(n => `<li>${n}</li>`).join('')}</ul>
        Applied as a whole: the ${teams.length} NHL teams get their current names, arenas and an 11-player lineup like the game's own
        (2 goalies, 9 skaters); the players are added as new players (the game's own stay, for the legends and international teams).</div>
      <div class="card"><b>Tune</b> — move the dials: the comparison and the players you watch update at once (nothing is fetched again).
        Apply uses the dials as they are.
        <div class="bar" style="margin-top:8px"><label title="0: speed is skating only (EDGE top speed, bursts); 1: half skating, half offensive skill, so stars play fast">Speed: skating
        <input type="range" id="tspd" min="0" max="1" step="0.05" value="${set.speed_skill ?? 0.75}"> + skill <b id="tspdv"></b></label>
        <label title="How far ratings reach: 0 keeps everyone away from the extremes; the middle is the original game's own range (its 30s and 99s); the right goes past it, for more dramatic players">Character: tame
        <input type="range" id="tchr" min="0" max="1.5" step="0.05" value="${set.character ?? 1}"> dramatic <b id="tchrv"></b></label>
        <label title="How far apart the teams are: 1 is the original game's spread">Teams
        <select id="tspr">${[[0.5, 'Closer'], [0.75, 'A bit closer'], [1, 'As the original game'], [1.25, 'Further apart'], [1.5, 'Much further apart']].map(([v, n]) => `<option value="${v}" ${(set.team_spread ?? 1) == v ? 'selected' : ''}>${n}</option>`).join('')}</select></label></div>
        <div id="tstat" class="tune-stat"></div>
        <div class="bar" style="margin-top:8px"><input id="tq" list="tl" size="34" placeholder="Watch a player: type a name"><datalist id="tl">${(imp.roster || []).map(r => `<option value="${h(r.name)} · ${r.team} ${POS[r.position]}">`).join('')}</datalist>
          <span class="muted">or click a name in the teams below</span></div>
        <div id="twatch"></div>
        <div class="bar" style="margin-top:8px"><button class="primary" id="napply">Apply and save to this mod</button><span class="status" id="nast"></span></div></div>
        ${teams.map(t => { const ps = t.roster.map(id => byId[id]);
          return `<details><summary><b>${h(t.abbr)}</b> ${h(t.city)} ${h(t.name)} · team OVR <b>${avg(ps)}</b> · ${h(t.arena)}</summary>
          <div class="roster">${ps.map(p => `<span class="rp"><img class="pt" loading="lazy" src="${portraitUrl(p)}" onerror="this.style.visibility='hidden'"><a href="#" class="watch" data-nid="${p.nhl_id}" title="${h(p.basis)} (click to watch)">${p.number} ${h(p.first)} ${h(p.last)}</a> <span class="muted">${POS[p.position]} · OVR <b>${ovr(p)}</b> · EA est. ${p.nhl?.ea_est ?? '-'}${p.ref_ovr ? ` (EA ${p.ref_ovr})` : ''}</span></span>`).join('')}</div></details>`; }).join('')}`;
    } else if (imp) {
      const tag = { nhl: '', other: 'now on ', none: 'not found on NHL.com' };
      review = `<div class="card"><b>Review — ${h(imp.label)}</b><ul>${imp.notes.map(n => `<li>${h(n)}</li>`).join('')}</ul>
        <div class="bar" style="margin-top:8px"><button class="primary" id="mapply">Apply and save to this mod</button><span class="status" id="mast"></span></div></div>
        ${imp.teams.map(t => `<details><summary><b>${h(t.abbr)}</b> ${h(t.name)} · team OVR <b>${t.ovr}</b>
          <span class="muted">· from the mod's ${h(t.from)}${t.players.some(p => p.match !== 'nhl') ? ` · <span class="warn">${t.players.filter(p => p.match !== 'nhl').length} to check</span>` : ''}</span></summary>
          <div class="roster">${t.players.map(p => `<span class="rp"><img class="pt" loading="lazy" src="${portraitUrl(p)}" onerror="this.style.visibility='hidden'">
            ${p.number} ${h(p.name)}${p.src !== p.name ? ` <span class="muted">(${h(p.src)})</span>` : ''}
            <span class="muted">${POS[p.position]} · OVR <b>${p.ovr}</b></span>${p.match !== 'nhl' ? ` <span class="warn">${tag[p.match]}${h(p.now)}</span>` : ''}</span>`).join('')}</div></details>`).join('')}`;
    }
    el.innerHTML = `<div class="card"><b>Today's NHL</b> — each team's best 11 (2 goalies, 9 skaters) by the last two seasons, with numbers, positions, sizes and NHL.com portraits;
        ratings from their stats and NHL EDGE tracking, read the way EA SPORTS NHL rates players, then placed on the game's own rating spread (docs/NHL_IMPORT.md).
        <div class="bar" style="margin-top:8px"><button id="nhl">Fetch current NHL rosters</button><span class="status" id="nst"></span></div></div>
      <div class="card"><b>Players and lineups from another mod</b> — a GameCube roster mod (e.g. NHL Hitz Legacy's “Root” zip) or another mod of
        this game: its teams, its 11 players each, their positions, starters and ratings, kept as the mod has them. Each player is matched to today's NHL
        for his NHL.com portrait, name, number, handedness, height and weight; the teams get their NHL names and arenas. Nothing is written until you apply.
        <div class="bar" style="margin-top:8px"><input id="src" size="70" placeholder="The mod's .zip or extracted folder, or the name of one of your mods" value="${h(state.src || '')}"><button id="go">Read it</button><span class="status" id="ist"></span></div></div>${review}`;
    const $ = s => el.querySelector(s);
    $('#go').onclick = async () => {
      if (!state.mod) { alert('Choose or create a mod first (top right).'); return; }
      state.src = $('#src').value; $('#ist').textContent = 'Reading the mod and matching its players to NHL.com…';
      try { state.imp = await api('/api/lineups/import', { mod: state.mod, source: state.src }); draw(); }
      catch (e) { $('#ist').textContent = e.message; }
    };
    $('#nhl').onclick = async () => {
      if (!state.mod) { alert('Choose or create a mod first (top right).'); return; }
      $('#nst').textContent = 'Fetching rosters, stats and headshots… (the first time takes a minute)';
      try { state.imp = await api('/api/nhl/import', { mod: state.mod, settings: state.impSet || {} }); state.imp.source = 'nhl'; state.impBase = null; draw(); } catch (e) { $('#nst').textContent = e.message; }
    };
    if (!imp) return;
    if (imp.source === 'nhl') { tune(el, app); return; }
    $('#mapply').onclick = async () => {
      $('#mast').textContent = 'Saving, with the portraits…'; $('#mapply').disabled = true;
      try { if (await saveLeague(app, imp.staged)) { state.imp = null; app.go('teams'); } else $('#mapply').disabled = false; }
      catch (e) { $('#mast').textContent = 'Not saved: ' + e.message; $('#mapply').disabled = false; }
    };
  };
  draw();
  return {};
}

// the Tune card: the dials re-rate the fetched import at once (/api/nhl/preview); watched players, the EA comparison
const RAT6 = [['speed', 'SPD'], ['shooting', 'SHT'], ['passing', 'PAS'], ['checking', 'CHK'], ['toughness', 'TGH'], ['r78', 'DEF']];
function tune(el, app) {
  const $ = s => el.querySelector(s);
  state.watch = state.watch || [];
  const dials = () => ({ ...(state.impSet || {}), speed_skill: +$('#tspd').value, team_spread: +$('#tspr').value, character: +$('#tchr').value });
  const d = (v, b) => b == null || v === b ? '' : `<small class="${v > b ? 'up' : 'down'}">${v > b ? '+' : ''}${v - b}</small>`;
  let seq = 0, timer = 0;
  const run = async () => {
    const my = ++seq;
    $('#tspdv').textContent = Math.round(50 * $('#tspd').value) + '% skill';
    const c = +$('#tchr').value;
    $('#tchrv').textContent = c == 1 ? 'as the original' : c < 1 ? 'tamer' : 'beyond the original';
    let r;
    try { r = await api('/api/nhl/preview', { mod: state.mod, settings: dials(), watch: state.watch }); }
    catch (e) { $('#tstat').textContent = e.message; return; }
    if (my !== seq) return;
    if (!state.impBase) state.impBase = {};
    r.players.forEach(p => { if (!state.impBase[p.nhl_id]) state.impBase[p.nhl_id] = { ovr: p.ovr, ...p.ratings }; });
    const sk = r.ea.skaters || {}, g = r.ea.goalies || {};
    $('#tstat').innerHTML = `<span title="Each EA-rated player against the overall he would get if our overalls at his position were handed out in EA's order">Against EA SPORTS NHL (${sk.n} skaters it rates):
      order agreement <b>${sk.corr}</b> · <b>${sk.gap}</b> pts from EA's order on average · <b>${sk.within3}%</b> within 3 pts.
      Goalies (${g.n}): <b>${g.gap}</b> pts.</span><br>Teams: spread <b>${r.teams.sd}</b> (the original game 3.1) ·
      top ${r.teams.top.map(([a, v]) => `${a} ${v}`).join(', ')} · bottom ${r.teams.bottom.map(([a, v]) => `${a} ${v}`).join(', ')}`;
    $('#twatch').innerHTML = !r.players.length ? '' : `<table class="watch-t"><thead><tr><th>Player</th>${RAT6.map(([, n]) => `<th class="n">${n}</th>`).join('')}<th class="n">OVR</th>
      <th class="n" title="the overall EA's order would give him (at his position, among the players EA rates)">EA order</th><th class="n" title="EA SPORTS NHL's own overall">EA</th><th></th></tr></thead><tbody>
      ${r.players.map(p => { const b = state.impBase[p.nhl_id] || {};
        return `<tr><td>${h(p.name)} <span class="muted">${p.team} ${POS[p.position]}${p.rank ? ' · ' + h(p.rank) : ''}</span></td>
        ${RAT6.map(([k]) => `<td class="n">${p.ratings[k]} ${d(p.ratings[k], b[k])}</td>`).join('')}<td class="n"><b>${p.ovr}</b> ${d(p.ovr, b.ovr)}</td>
        <td class="n">${p.ea_view ?? '-'}</td><td class="n muted">${p.ea ?? '-'}</td><td><a href="#" data-unwatch="${p.nhl_id}" title="stop watching">×</a></td></tr>`; }).join('')}</tbody></table>
      <p class="muted" style="margin:4px 0 0">Small numbers: the change since the rosters were fetched.</p>`;
    el.querySelectorAll('[data-unwatch]').forEach(a => a.onclick = ev => { ev.preventDefault(); state.watch = state.watch.filter(i => i !== +a.dataset.unwatch); run(); });
  };
  const later = () => { clearTimeout(timer); timer = setTimeout(run, 80); };
  $('#tspd').oninput = later; $('#tchr').oninput = later; $('#tspr').onchange = later;
  const add = id => { if (id && !state.watch.includes(id)) { state.watch.push(id); run(); } };
  $('#tq').onchange = () => { const v = $('#tq').value, r = (state.imp.roster || []).find(r => `${r.name} · ${r.team} ${POS[r.position]}` === v); if (r) add(r.nhl_id); $('#tq').value = ''; };
  el.querySelectorAll('a.watch').forEach(a => a.onclick = ev => { ev.preventDefault(); add(+a.dataset.nid); $('#twatch').scrollIntoView({ block: 'nearest' }); });
  $('#napply').onclick = async () => {
    $('#nast').textContent = 'Saving, with the portraits…'; $('#napply').disabled = true;
    try {
      state.impSet = dials();
      const res = await api('/api/nhl/finish', { mod: state.mod, settings: state.impSet });
      if (await saveLeague(app, res.staged)) { state.imp = null; app.go('teams'); } else $('#napply').disabled = false;
    } catch (e) { $('#nast').textContent = 'Not saved: ' + e.message; $('#napply').disabled = false; }
  };
  run();
}

// ------------------------------------------------------------------ Tools
const TOOLS = [['builds', 'Builds'], ['find', 'Find a player']];
export function toolsPage(el, app) {
  state.tool = state.tool || 'builds';
  el.innerHTML = `<div class="tools-nav">${TOOLS.map(([k, n]) => `<button data-k="${k}">${n}</button>`).join('')}</div><div id="tool"></div>`;
  const box = el.querySelector('#tool');
  const show = () => { el.querySelectorAll('.tools-nav button').forEach(b => b.classList.toggle('on', b.dataset.k === state.tool));
    ({ builds, find: findPlayer }[state.tool] || builds)(box, app); };
  el.querySelectorAll('.tools-nav button').forEach(b => b.onclick = () => { state.tool = b.dataset.k; show(); });
  show();
  return {};
}

function builds(el) {
  if (!state.mod) return needMod(el);
  el.innerHTML = `<div class="card"><b>Uniforms</b> — every team's saved uniforms built into the mod again (after a change that touches them all, such as the cloth blend).
      Unsaved changes are not included: a team's own Save builds them.
      <div class="bar" style="margin-top:8px"><button id="ub">Rebuild every team's uniforms</button><span class="status" id="ubs"></span></div></div>
    <div class="card"><b>Logos</b> — each NHL team's current logo from NHL.com (or the team's own, set on its Logo tab), drawn in the game's style at the game's sizes:
      the spinning 3D logo, the menu tiles, records and schedule art, centre ice and pennants.
      <div class="bar" style="margin-top:8px"><button id="lb">Build every team's logos</button><button id="lr">Remove (the game's logos)</button><span class="status" id="lbs"></span></div></div>`;
  const $ = s => el.querySelector(s);
  const run = async (b, st, msg, fn, done) => { $(st).textContent = msg; el.querySelectorAll('button').forEach(x => x.disabled = true);
    try { $(st).textContent = done(await fn()); } catch (e) { $(st).textContent = e.message; }
    el.querySelectorAll('button').forEach(x => x.disabled = false); };
  $('#ub').onclick = () => run('#ub', '#ubs', 'Rebuilding (a minute or two)…', () => api('/api/uniform/build_all', { mod: state.mod }), r => `Rebuilt · ${r.textures} textures. Restart the game to see them.`);
  $('#lb').onclick = () => run('#lb', '#lbs', 'Building (about a minute)…', () => api('/api/logos/build', { mod: state.mod }), r => `${r.textures} texture(s), ${r.models} 3D model(s) written.`);
  $('#lr').onclick = () => confirm('Take the logos out of this mod?') && run('#lr', '#lbs', 'Removing…', () => api('/api/logos/remove', { mod: state.mod }), () => 'Removed: the game\'s own logos again.');
}

// every player in the mod, searchable; a click opens him on his team's Players tab
function findPlayer(el, app) {
  const teamOf = id => state.data.teams.find(t => t.roster.includes(id));
  el.innerHTML = `<div class="bar"><input id="fq" placeholder="Search a name" value="${h(state.findQ || '')}" autofocus><span class="muted" id="fn"></span></div><div id="fl"></div>`;
  const list = () => {
    const s = (state.findQ || '').toLowerCase();
    const L = state.data.players.filter(p => !s || (p.first + ' ' + p.last).toLowerCase().includes(s));
    el.querySelector('#fn').textContent = `${L.length > 200 ? 'first 200 of ' : ''}${L.length} · click one to open his team`;
    el.querySelector('#fl').innerHTML = `<table><thead><tr><th></th><th>Name</th><th>#</th><th>Pos</th><th>OVR</th>${RATINGS.slice(0, 5).map(r => `<th>${r[1]}</th>`).join('')}<th>Team</th></tr></thead><tbody>
      ${L.slice(0, 200).map(p => { const t = teamOf(p.id);
        return `<tr data-id="${p.id}" data-t="${t ? t.index : ''}" style="${t ? 'cursor:pointer' : ''}"><td><img class="pt" loading="lazy" src="${portraitUrl(p)}" onerror="this.style.visibility='hidden'"></td>
          <td>${h(p.first)} ${h(p.last)}</td><td>${p.number}</td><td>${POS[p.position]}</td><td>${ovr(p)}</td>${RATINGS.slice(0, 5).map(([k]) => `<td>${p[k]}</td>`).join('')}
          <td>${t ? h(teamName(t)) : '<span class="muted">no team</span>'}</td></tr>`; }).join('')}</tbody></table>`;
    el.querySelectorAll('tr[data-t]').forEach(r => r.onclick = () => { if (r.dataset.t === '') return;
      state.player = +r.dataset.id; app.go('teams', +r.dataset.t, 'players'); });
  };
  el.querySelector('#fq').oninput = e => { state.findQ = e.target.value; clearTimeout(window._fq); window._fq = setTimeout(list, 200); };
  list();
}

// ------------------------------------------------------------------ Mod
// the mod's identity (mod.ini [mod]), its title-screen line, and its package (.hitzmod)
export async function modPage(el, app) {
  if (!state.mod) { el.innerHTML = `<div class="card"><b>No mod chosen.</b> Pick one at the top, make one with <b>+ New</b>,
      or open a package (.hitzmod) someone shared: <button id="mimp2">Open a package…</button></div>`; el.querySelector('#mimp2').onclick = () => importPkg(app); return {}; }
  const m = await api('/api/mod/info?mod=' + enc(state.mod)), e = enc(state.mod);
  const fld = (k, label, hint, w) => `<label class="mf"><span>${label}</span><input id="mf_${k}" value="${h(m[k] || '')}" placeholder="${hint}"${w ? ` style="width:${w}"` : ''}></label>`;
  el.innerHTML = `<div class="mod-page">
    <div class="card"><b>Identity</b> <span class="muted">— shown in the game's RINKMASTERED OPTIONS &gt; MODS... page and here. Saved as you type.</span>
      <div class="mfs">${fld('title', 'Title', state.mod)}${fld('author', 'Author', 'who made it')}${fld('version', 'Version', '1.0', '90px')}</div>
      <label class="mf"><span>Description</span><textarea id="mf_description" rows="2" placeholder="what it changes">${h(m.description || '')}</textarea></label></div>
    <div class="card"><b>Title screen</b> <span class="muted">— a line under the logo, after the intro movie (the fire stays). Text in the game's font, or your own picture (a PNG with a transparent background; it takes the line's place).</span>
      <div class="mfs">${fld('subtitle', m.has_image ? 'Subtitle (the picture shows instead)' : 'Subtitle', 'e.g. 2026-27 SEASON', '320px')}
        <div class="mf"><span>Picture</span><div class="bar" style="margin:0">${m.has_image ? `<img class="msub" src="/api/mod/subtitle.png?mod=${e}&v=${Date.now()}">` : '<span class="muted">none</span>'}
          <button id="mpic">${m.has_image ? 'Replace…' : 'Choose…'}</button>${m.has_image ? '<button id="mpicx">Remove</button>' : ''}</div></div></div>
      <img id="mprev" class="mprev" src="/api/mod/title.png?mod=${e}&v=${Date.now()}"></div>
    <div class="card"><b>Package</b> <span class="muted">— the whole mod as one file (.hitzmod): rosters, logos, uniforms, art, this page, and the Studio's sources,
      so whoever gets it can play it and keep editing it here. To install one, drop it in the game's mods folder (the game unpacks it at start-up) or open it here.
      Unsaved team changes are not in it.</span>
      <div class="bar" style="margin-top:8px"><a class="btn primary" href="/api/mod/export?mod=${e}" download="${h(state.mod)}.hitzmod">Export ${h(state.mod)}.hitzmod</a>
        <button id="mimp">Open a package…</button>${m.from_package ? '<span class="tag">installed from a package</span>' : ''}<span class="status" id="mst"></span></div></div>
    <input type="file" id="mfile" accept="image/png" style="display:none"></div>`;
  const $ = s => el.querySelector(s);
  const prev = () => { clearTimeout(window._mp); window._mp = setTimeout(() => {
    $('#mprev').src = `/api/mod/title.png?mod=${e}&subtitle=${enc($('#mf_subtitle').value)}&v=${Date.now()}`; }, 250); };
  const save = () => { clearTimeout(window._ms); window._ms = setTimeout(async () => {
    const fields = {}; ['title', 'author', 'version', 'subtitle', 'description'].forEach(k => fields[k] = $('#mf_' + k).value);
    try { await api('/api/mod/info', { mod: state.mod, fields }); $('#mst').textContent = 'Saved.';
      if (fields.title) app.retitle(fields.title); }
    catch (x) { $('#mst').textContent = x.message; } }, 500); };
  el.querySelectorAll('.mf input, .mf textarea').forEach(i => i.oninput = () => { save(); if (i.id === 'mf_subtitle') prev(); });
  $('#mpic').onclick = () => { const f = $('#mfile'); f.value = '';
    f.onchange = () => { const rd = new FileReader(); rd.onload = async () => {
      try { await api('/api/mod/subtitle_image', { mod: state.mod, data: rd.result }); modPage(el, app); } catch (x) { alert(x.message); } };
      rd.readAsDataURL(f.files[0]); }; f.click(); };
  if ($('#mpicx')) $('#mpicx').onclick = async () => { await api('/api/mod/subtitle_image', { mod: state.mod, data: '' }); modPage(el, app); };
  $('#mimp').onclick = () => importPkg(app);
  return {};
}

// open a .hitzmod: unpacked into the mods folder (a mod of the same name made here is only replaced on request)
export function importPkg(app) {
  const f = document.createElement('input'); f.type = 'file'; f.accept = '.hitzmod,.zip';
  f.onchange = async () => {
    const file = f.files[0]; if (!file) return;
    const send = async replace => {
      const r = await fetch(`/api/mod/import?name=${enc(file.name)}${replace ? '&replace=1' : ''}`, { method: 'POST', body: file });
      const j = await r.json();
      if (r.status === 409) return confirm(`A mod named "${j.id}" was made in this Studio. Replace it with the package?`) ? send(true) : null;
      if (!r.ok) throw new Error(j.error || r.status);
      return j;
    };
    try { const j = await send(false); if (!j) return;
      if (dirtyTeams().length && !confirm('Discard the unsaved team changes?')) return;
      await app.switchMod(j.imported, 'mod'); }
    catch (e) { alert('Could not open the package: ' + e.message); }
  };
  f.click();
}
