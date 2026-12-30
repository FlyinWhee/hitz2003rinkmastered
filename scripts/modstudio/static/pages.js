// Hitz Mod Studio: the pages besides Teams -- Import (league-wide, saved as a whole), Tools (builds for
// every team, finding a player) and Mod (identity, title screen, package).
// Each is page(el, app) -> { destroy? }; app: { go(page, team, tab), reload(), loadMods(select) }.
import { state, api, h, enc, clone, ovr, avg, portraitUrl, teamName, dirtyTeams, loadData, POS, RATINGS, VISORS } from './core.js';
import { startExport } from './exporting.js';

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
      <div class="bar" style="margin-top:8px"><button id="lb">Build every team's logos</button><button id="lr">Remove (the game's logos)</button><span class="status" id="lbs"></span></div></div>
    <div class="card"><b>Visors</b> — every skater in the mod gets the same visor on his helmet (goalies keep their mask). One player's own: his team's Players tab.
      <div class="bar" style="margin-top:8px"><select id="vv">${VISORS.map(([v, n]) => `<option value="${v}"${v === 3 ? ' selected' : ''}>${n}</option>`).join('')}</select>
        <button id="vb">Give every skater this visor</button><span class="status" id="vbs"></span></div></div>
    <div class="card"><b>Hands</b> — every player with a face made on the Faces tab gets hands of his skin tone (faces made before the Studio recorded it are measured from their headshot: no face is made again).
      <div class="bar" style="margin-top:8px"><button id="hb">Set hands from the faces</button><span class="status" id="hbs"></span></div></div>`;
  const $ = s => el.querySelector(s);
  const run = async (b, st, msg, fn, done) => { $(st).textContent = msg; el.querySelectorAll('button').forEach(x => x.disabled = true);
    try { $(st).textContent = done(await fn()); } catch (e) { $(st).textContent = e.message; }
    el.querySelectorAll('button').forEach(x => x.disabled = false); };
  $('#ub').onclick = () => run('#ub', '#ubs', 'Rebuilding (a minute or two)…', () => api('/api/uniform/build_all', { mod: state.mod }), r => `Rebuilt · ${r.textures} textures. Restart the game to see them.`);
  $('#lb').onclick = () => run('#lb', '#lbs', 'Building (about a minute)…', () => api('/api/logos/build', { mod: state.mod }), r => `${r.textures} texture(s), ${r.models} 3D model(s) written.`);
  $('#vb').onclick = () => {
    if (dirtyTeams().length) { $('#vbs').textContent = 'Save or revert the teams with unsaved changes first.'; return; }
    run('#vb', '#vbs', 'Writing…', async () => { const r = await api('/api/players/visor', { mod: state.mod, visor: +$('#vv').value }); await loadData(); return r; },
      r => `${r.changed} skater(s) changed. Restart the game to see it.`);
  };
  $('#hb').onclick = () => {
    if (dirtyTeams().length) { $('#hbs').textContent = 'Save or revert the teams with unsaved changes first.'; return; }
    run('#hb', '#hbs', 'Measuring (about a second a face the first time)…', async () => { const r = await api('/api/players/hands', { mod: state.mod }); await loadData(); return r; },
      r => `${r.faces} face(s): ${r.measured} measured, ${r.changed} player(s) changed${r.failed.length ? `; no face found for ${r.failed.join(', ')}` : ''}. Restart the game to see it.`);
  };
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
// the package's file name, as modpkg.package_name makes it: <id>-v<version>.hitzmod, or <id>.hitzmod without a version
const pkgName = (mod, ver) => { const v = (ver || '').trim().replace(/[^A-Za-z0-9._-]/g, '_').replace(/^[._-]+|[._-]+$/g, '').replace(/^[vV](?=\d)/, '');
  return v ? `${mod}-v${v}.hitzmod` : `${mod}.hitzmod`; };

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
    <div class="card" id="imv"><b>Intro movie</b> <span class="muted">— plays before the title screen in place of the game's own.
      Any video file, up to 5:55 long: converted for the game, shown whole on any screen (black bars where the shapes differ), with its sound.
      A button press skips it, as with the game's. Players can switch it off in MODS....</span>
      <div class="imv-body"></div></div>
    <div class="card"><b>Title screen</b> <span class="muted">— what shows after the intro movie. Drag the picture to frame it (the wheel zooms),
      drag the logo and the line under it anywhere: the fire and the puck follow the logo. Sizes and text are measured from the game; the dashed lines are where narrower screens end
      (a 16:10 screen shows the middle of the picture). The fire is a marker: the game makes its flames as it runs.</span>
      <div class="bar" style="margin:4px 0"><span class="muted">Screen</span><button id="ta169" class="on">16:9</button><button id="ta1610">16:10</button><span style="flex:1"></span><button id="trs" title="put the logo and the line back where the game has them">Reset positions</button></div>
      <div class="tse-wrap"><canvas id="tse" width="960" height="540"></canvas></div>
      <div class="mfs">
        <div class="mf"><span>Picture (16:9, fills the screen)</span><div class="bar" style="margin:0"><button id="tbg">${m.has_title_image ? 'Replace…' : 'Choose…'}</button>${m.has_title_image ? '<button id="tbgx">Remove</button>' : '<span class="muted">none: black</span>'}</div></div>
        <div class="mf"><span>Logo</span><div class="bar" style="margin:0"><button id="tlg">${m.has_logo_image ? 'Replace…' : 'Your own…'}</button>${m.has_logo_image ? '<button id="tlgx">The game\'s logo</button>' : '<span class="muted">the game\'s</span>'}</div></div>
        <label class="mf"><span>Logo size <b id="tscv"></b></span><input id="tsc" type="range" min="0.3" max="2" step="0.01" style="width:160px"></label>
        <div class="mf"><span>Show on the title screen</span><div class="ts-show">
          <label><input type="checkbox" id="tsl"> Logo</label><label><input type="checkbox" id="tsp"> Puck</label><label><input type="checkbox" id="tsf"> Fire</label><label title="the line (or picture) under the logo; without it, nothing shows there"><input type="checkbox" id="tsu"> Line under the logo</label></div></div>
      </div>
      <div class="mfs">${fld('subtitle', m.has_image ? 'Line under the logo (the picture shows instead)' : 'Line under the logo', m.has_title_image ? 'none' : 'RINKMASTERED', '320px')}
        <div class="mf"><span>Line as a picture</span><div class="bar" style="margin:0">${m.has_image ? `<img class="msub" src="/api/mod/subtitle.png?mod=${e}&v=${Date.now()}">` : '<span class="muted">none</span>'}
          <button id="mpic">${m.has_image ? 'Replace…' : 'Choose…'}</button>${m.has_image ? '<button id="mpicx">Remove</button>' : ''}</div></div></div></div>
    <div class="card"><b>Package</b> <span class="muted">— the whole mod as one file (.hitzmod): rosters, logos, uniforms, art, this page, and the Studio's sources,
      so whoever gets it can play it and keep editing it here. To install one, drop it in the game's mods folder (the game unpacks it at start-up) or open it here.
      Unsaved team changes are not in it.</span>
      <div class="bar" style="margin-top:8px"><button class="primary" id="mexp">Export ${h(pkgName(state.mod, m.version))}</button>
        <button id="mimp">Open a package…</button>${m.from_package ? '<span class="tag">installed from a package</span>' : ''}<span class="status" id="mst"></span></div></div>
    <input type="file" id="mfile" accept="image/png" style="display:none"></div>`;
  const $ = s => el.querySelector(s);
  const prev = titleEditor(el, m, app);
  introMovie($('#imv .imv-body'));
  const save = () => { clearTimeout(window._ms); window._ms = setTimeout(async () => {
    const fields = {}; ['title', 'author', 'version', 'subtitle', 'description'].forEach(k => fields[k] = $('#mf_' + k).value);
    try { await api('/api/mod/info', { mod: state.mod, fields }); $('#mst').textContent = 'Saved.';
      if (fields.title) app.retitle(fields.title); }
    catch (x) { $('#mst').textContent = x.message; } }, 500); };
  el.querySelectorAll('.mf input[id^="mf_"], .mf textarea').forEach(i => i.oninput = () => { save(); if (i.id === 'mf_subtitle') prev();
    if (i.id === 'mf_version') $('#mexp').textContent = 'Export ' + pkgName(state.mod, i.value); });
  $('#mpic').onclick = () => { const f = $('#mfile'); f.value = '';
    f.onchange = () => { const rd = new FileReader(); rd.onload = async () => {
      try { await api('/api/mod/subtitle_image', { mod: state.mod, data: rd.result }); modPage(el, app); } catch (x) { alert(x.message); } };
      rd.readAsDataURL(f.files[0]); }; f.click(); };
  if ($('#mpicx')) $('#mpicx').onclick = async () => { await api('/api/mod/subtitle_image', { mod: state.mod, data: '' }); modPage(el, app); };
  const upload = (url, accept) => { const f = $('#mfile'); f.value = ''; f.accept = accept;
    f.onchange = () => { const rd = new FileReader(); rd.onload = async () => {
      try { await api(url, { mod: state.mod, data: rd.result }); modPage(el, app); } catch (x) { alert(x.message); } };
      rd.readAsDataURL(f.files[0]); }; f.click(); };
  $('#tbg').onclick = () => upload('/api/mod/title_image', 'image/png,image/jpeg');
  if ($('#tbgx')) $('#tbgx').onclick = async () => { await api('/api/mod/title_image', { mod: state.mod, data: '' }); modPage(el, app); };
  $('#tlg').onclick = () => upload('/api/mod/title_logo', 'image/png');
  if ($('#tlgx')) $('#tlgx').onclick = async () => { await api('/api/mod/title_logo', { mod: state.mod, data: '' }); modPage(el, app); };
  $('#mimp').onclick = () => importPkg(app);
  $('#mexp').onclick = () => startExport(state.mod);
  return {};
}

// The title screen editor: a 16:9 canvas in the game's screen units (480 high, 0 at the centre; a 16:9
// screen is 853 wide). What it places, and how the game reads it (hitz_fe_patch.c patch_title):
//   the picture: title/source.png panned (title_crop x y, in 1920x1080 pixels) and zoomed (1: covers), cut by
//     the Studio into title/title.png (title_image);
//   the logo: title_logo_x / _y move the logo group (FIRE GROUP, pivot -1, 32.5) and title_logo_scale scales
//     it there; the logo quad is 420 x 245 at (4, 0), the puck 104 at (-3, 39), the fire 250 at (-2, 52),
//     all seen at 0.82 (the game's capture);
//   the line: subtitle_x / _y, its centre (0, 112); PRESS START stays at (0, 140).
function titleEditor(el, m, app) {
  // Every size here is measured from the game (F12 captures, 2026-12-12): the logo fills its 420 x 245 quad,
  // the title text is MED_ITAL_15 (PRESS START BUTTON at scale 1, the line at 0.8, at most 520 wide) with
  // its cell centred 1.5 units below the object's y; the flames rise from 8 to 98 units above the fire object.
  const cv = el.querySelector('#tse'), g = cv.getContext('2d'), e = enc(state.mod), $ = s => el.querySelector(s);
  const H = cv.height, U = H / 480, PAD = 8;
  let A = 16 / 9, W = cv.width;
  const num = (v, d) => (v === '' || v == null || isNaN(+v)) ? d : +v;
  const L = { x: num(m.title_logo_x, 0), y: num(m.title_logo_y, 0), s: num(m.title_logo_scale, 1), sx: num(m.subtitle_x, 0), sy: num(m.subtitle_y, 112),
    logo: m.title_logo !== '0', puck: m.title_puck !== '0', fire: m.title_fire !== '0', line: m.subtitle_show !== '0' };
  let crop = (m.title_crop || '0 0 1').split(' ').map(Number); if (crop.length < 3 || crop.some(isNaN)) crop = [0, 0, 1];
  const img = src => { const i = new Image(); i.onload = draw; i.src = src; return i; };
  const v = Date.now(), I = { logo: img(`/api/mod/title_asset?mod=${e}&what=logo&v=${v}`),
    puck: img(`/api/mod/title_asset?mod=${e}&what=puck`), bg: m.has_title_image ? img(`/api/mod/title_asset?mod=${e}&what=bg&v=${v}`) : null,
    sub: m.has_image ? img(`/api/mod/subtitle.png?mod=${e}&v=${v}`) : null,
    press: img(`/api/mod/title_asset?mod=${e}&what=text&t=PRESS%20START%20BUTTON`) };
  const texts = {};
  const textImg = t => texts[t] || (texts[t] = img(`/api/mod/title_asset?mod=${e}&what=text&t=${encodeURIComponent(t)}`));
  const X = x => (x + 240 * A) * U, Y = y => (y + 240) * U;
  const grp = () => ({ x: -1 + L.x, y: 32.5 + L.y });
  const at = (rx, ry) => { const G = grp(); return { x: G.x + rx * L.s, y: G.y + ry * L.s }; };
  const logoBox = () => { const c = at(5, -32.5), w = 420 * L.s, h = 245 * L.s; return { x: c.x - w / 2, y: c.y - h / 2, w, h }; };
  const lineText = () => ($('#mf_subtitle').value.trim() || (m.has_title_image ? '' : 'RINKMASTERED')).toUpperCase();
  const lineBox = () => {
    if (!L.line) return null;
    if (I.sub && I.sub.naturalWidth) { let h = 34, w = h * I.sub.naturalWidth / I.sub.naturalHeight; if (w > 420) { h *= 420 / w; w = 420; } return { x: L.sx - w / 2, y: L.sy - h / 2, w, h, pic: 1 }; }
    const t = lineText(); if (!t) return null;
    const ti = textImg(t); if (!ti.naturalWidth) return null;
    const tw = ti.naturalWidth - 2 * PAD, sc = Math.min(0.8, 520 / tw), w = ti.naturalWidth * sc, h = ti.naturalHeight * sc;
    return { x: L.sx - w / 2, y: L.sy + 1.5 * sc - h / 2, w, h, ti };
  };
  // the font's pixels times a colour (a left to right gradient when c2 is given)
  const tinted = (im, c1, c2) => { const o = document.createElement('canvas'); o.width = im.naturalWidth; o.height = im.naturalHeight;
    const q = o.getContext('2d'); q.drawImage(im, 0, 0); q.globalCompositeOperation = 'multiply';
    if (c2) { const gr = q.createLinearGradient(0, 0, o.width, 0); gr.addColorStop(0, c1); gr.addColorStop(1, c2); q.fillStyle = gr; } else q.fillStyle = c1;
    q.fillRect(0, 0, o.width, o.height); q.globalCompositeOperation = 'destination-in'; q.drawImage(im, 0, 0); return o; };
  function draw() {
    g.fillStyle = '#000'; g.fillRect(0, 0, W, H);
    if (I.bg && I.bg.naturalWidth) {      // the picture is 1920 x 1080 (16:9): narrower screens show its middle
      const cover = Math.max(1920 / I.bg.naturalWidth, 1080 / I.bg.naturalHeight) * crop[2], k = H / 1080, ox = (W - 1920 * k) / 2;
      const w = I.bg.naturalWidth * cover, h = I.bg.naturalHeight * cover;
      g.drawImage(I.bg, ox + ((1920 - w) / 2 + crop[0]) * k, ((1080 - h) / 2 + crop[1]) * k, w * k, h * k);
    }
    if (L.puck && I.puck.naturalWidth) { const c = at(-2, 6.5), sz = 104 * L.s; g.drawImage(I.puck, X(c.x - sz / 2), Y(c.y - sz / 2), sz * U, sz * U); }
    if (L.logo && I.logo.naturalWidth) { const b = logoBox(); g.drawImage(I.logo, X(b.x), Y(b.y), b.w * U, b.h * U); }
    if (L.fire) {                         // a marker where the flames rise
      const c = at(-1, 19.5), cx = X(c.x + 2 * L.s), top = Y(c.y - 98 * L.s), bot = Y(c.y - 8 * L.s), rw = 28 * L.s * U;
      const gr = g.createLinearGradient(0, bot, 0, top); gr.addColorStop(0, 'rgba(255,190,40,.85)'); gr.addColorStop(.6, 'rgba(255,120,20,.5)'); gr.addColorStop(1, 'rgba(255,60,0,0)');
      g.save(); g.fillStyle = gr; g.beginPath(); g.ellipse(cx, (top + bot) / 2, rw, (bot - top) / 2, 0, 0, Math.PI * 2); g.fill(); g.restore();
    }
    const lb = lineBox();
    if (lb && lb.pic) g.drawImage(I.sub, X(lb.x), Y(lb.y), lb.w * U, lb.h * U);
    else if (lb) g.drawImage(tinted(lb.ti, '#e1e1e1'), X(lb.x), Y(lb.y), lb.w * U, lb.h * U);
    if (I.press.naturalWidth) { const w = I.press.naturalWidth, h = I.press.naturalHeight;
      g.save(); g.globalAlpha = 0.8; g.drawImage(tinted(I.press, '#ff3030', '#5060ff'), X(-w / 2), Y(141.5 - h / 2), w * U, h * U); g.restore(); }
    g.save(); g.setLineDash([6, 5]); g.strokeStyle = 'rgba(255,255,255,.35)';
    [A > 1.7 ? 384 : 0, 320].filter(Boolean).forEach(hw => g.strokeRect(X(-hw), 1, hw * 2 * U, H - 2)); g.restore();
    if (drag && drag.what !== 'bg') { const b = drag.what === 'logo' ? logoBox() : lineBox(); if (b) { g.strokeStyle = '#ffd400'; g.strokeRect(X(b.x), Y(b.y), b.w * U, b.h * U); } }
  }
  const aspect = (a, btn) => { A = a; W = cv.width = Math.round(H * a); el.querySelectorAll('#ta169,#ta1610').forEach(b => b.classList.toggle('on', b === btn)); draw(); };
  $('#ta169').onclick = ev => aspect(16 / 9, ev.target); $('#ta1610').onclick = ev => aspect(16 / 10, ev.target);
  const save = () => { clearTimeout(window._tsl); window._tsl = setTimeout(() => {
    const r = n => String(Math.round(n * 10) / 10);
    api('/api/mod/info', { mod: state.mod, fields: {
      title_logo_x: L.x ? r(L.x) : '', title_logo_y: L.y ? r(L.y) : '', title_logo_scale: L.s !== 1 ? String(Math.round(L.s * 100) / 100) : '',
      subtitle_x: L.sx ? r(L.sx) : '', subtitle_y: L.sy !== 112 ? r(L.sy) : '',
      title_logo: L.logo ? '' : '0', title_puck: L.puck ? '' : '0', title_fire: L.fire ? '' : '0', subtitle_show: L.line ? '' : '0' } }).catch(x => alert(x.message)); }, 300); };
  const saveCrop = () => { clearTimeout(window._tsc); window._tsc = setTimeout(() =>
    api('/api/mod/title_crop', { mod: state.mod, x: crop[0], y: crop[1], z: crop[2] }).catch(x => alert(x.message)), 400); };
  let drag = null;
  const pt = ev => { const r = cv.getBoundingClientRect(); return { x: (ev.clientX - r.left) * W / r.width / U - 240 * A, y: (ev.clientY - r.top) * H / r.height / U - 240 }; };
  const inside = (p, b) => b && p.x >= b.x && p.x <= b.x + b.w && p.y >= b.y && p.y <= b.y + b.h;
  cv.onpointerdown = ev => { const p = pt(ev);
    drag = inside(p, lineBox()) ? { what: 'line', p, o: { x: L.sx, y: L.sy } } : L.logo && inside(p, logoBox()) ? { what: 'logo', p, o: { x: L.x, y: L.y } }
      : I.bg ? { what: 'bg', p, o: { x: crop[0], y: crop[1] } } : null;
    if (drag) { cv.setPointerCapture(ev.pointerId); draw(); } };
  cv.onpointermove = ev => { if (!drag) { const p = pt(ev); cv.style.cursor = inside(p, lineBox()) || (L.logo && inside(p, logoBox())) ? 'move' : I.bg ? 'grab' : 'default'; return; }
    const p = pt(ev), dx = p.x - drag.p.x, dy = p.y - drag.p.y;
    if (drag.what === 'line') { L.sx = drag.o.x + dx; L.sy = drag.o.y + dy; }
    else if (drag.what === 'logo') { L.x = drag.o.x + dx; L.y = drag.o.y + dy; }
    else { crop[0] = drag.o.x + dx * 2.25; crop[1] = drag.o.y + dy * 2.25; }
    draw(); };
  cv.onpointerup = () => { if (!drag) return; const w = drag.what; drag = null; draw(); if (w === 'bg') saveCrop(); else save(); };
  cv.onwheel = ev => { if (!I.bg) return; ev.preventDefault(); crop[2] = Math.max(1, Math.min(6, crop[2] * (ev.deltaY < 0 ? 1.06 : 1 / 1.06))); draw(); saveCrop(); };
  const sc = $('#tsc'); sc.value = L.s; $('#tscv').textContent = Math.round(L.s * 100) + '%';
  sc.oninput = () => { L.s = +sc.value; $('#tscv').textContent = Math.round(L.s * 100) + '%'; draw(); save(); };
  [['#tsl', 'logo'], ['#tsp', 'puck'], ['#tsf', 'fire'], ['#tsu', 'line']].forEach(([id, k]) => { const c = $(id); c.checked = L[k]; c.onchange = () => { L[k] = c.checked; draw(); save(); }; });
  $('#trs').onclick = () => { Object.assign(L, { x: 0, y: 0, s: 1, sx: 0, sy: 112 }); sc.value = 1; $('#tscv').textContent = '100%'; draw(); save(); };
  draw();
  return draw;     // the line's text changed: redraw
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

// the Mod page's intro movie card: a video converted by the Studio (movie.py) into movies/intro.mpg
function introMovie(box) {
  const mod = state.mod, e = enc(mod);
  let timer = 0;
  const clock = t => `${Math.floor(t / 60)}:${String(Math.round(t % 60)).padStart(2, '0')}`;
  const pick = () => {
    const f = document.createElement('input'); f.type = 'file'; f.accept = 'video/*,.mkv,.avi,.mov,.mp4,.webm,.mpg,.m4v,.wmv';
    f.onchange = async () => {
      const file = f.files[0]; if (!file) return;
      const size = box.querySelector('.imv-size') ? box.querySelector('.imv-size').value : '720';
      box.innerHTML = `<div class="muted" style="margin-top:8px">Sending ${h(file.name)} to the Studio…</div>`;
      try {
        const r = await fetch(`/api/mod/intro_movie?mod=${e}&size=${size}&name=${enc(file.name)}`, { method: 'POST', body: file });
        const j = await r.json(); if (!r.ok) throw new Error(j.error || r.statusText);
        show(j);
      } catch (x) { show(null, x.message); }
    };
    f.click();
  };
  const sizeSel = cur => `<label class="mf" style="margin:0"><span>Size</span><select class="imv-size" title="the biggest it is made: never enlarged">
      <option value="720"${cur !== '1080' ? ' selected' : ''}>Up to 1280 x 720</option><option value="1080"${cur === '1080' ? ' selected' : ''}>Up to 1920 x 1080 (larger file)</option></select></label>`;
  const show = (st, err) => {
    clearTimeout(timer);
    const job = (st && st.job) || {}, mv = st && st.movie;
    if (job.state === 'running') {
      box.innerHTML = `<div class="imv-row"><div class="imv-prog"><div style="width:${job.pct || 0}%"></div></div>
        <span class="muted">Converting ${h(job.name || '')}: ${job.pct || 0}%</span></div>`;
      timer = setTimeout(() => api('/api/mod/intro_movie?mod=' + e).then(s2 => show(s2), x => show(null, x.message)), 700);
      return;
    }
    const fail = err || (job.state === 'error' ? job.msg : '');
    if (mv) {
      const mb = (mv.bytes / 1048576).toFixed(0);
      box.innerHTML = `<div class="imv-row">${mv.has_thumb ? `<img class="imv-thumb" src="/api/mod/intro_movie.jpg?mod=${e}&v=${Date.now()}">` : ''}
        <div><div><b>${h(mv.source || 'intro.mpg')}</b></div>
        <div class="muted">${mv.seconds ? clock(mv.seconds) : ''}${mv.w ? ` · ${mv.w} x ${mv.h}` : ''}${mv.fps ? ` · ${mv.fps} fps` : ''} · ${mv.sound ? 'with sound' : 'no sound'} · ${mb} MB</div>
        ${mv.sound ? `<div class="bar" style="margin:8px 0 0"><label class="mf" style="margin:0"><span>Volume</span>
          <input type="range" class="imv-vol" min="${mv.volume_range[0]}" max="${mv.volume_range[1]}" step="1" value="${mv.volume || 0}" title="0 is as loud as the game's own intro movie"></label>
          <span class="muted imv-db"></span><button class="imv-setvol">Apply</button></div>
          ${mv.over > 1 ? `<div class="muted imv-over">Its sound is ${Math.round(mv.over)} dB louder than the game's own intro movie. Apply at 0 dB matches it.</div>` : ''}` : ''}
        <div class="bar" style="margin:8px 0 0">${sizeSel(mv.size)}<button class="imv-pick">Replace…</button><button class="imv-x">The game's movie</button></div></div></div>`;
    } else {
      box.innerHTML = `<div class="bar" style="margin:8px 0 0"><span class="muted">None: the game's own intro movie plays.</span>${sizeSel('720')}<button class="imv-pick">Choose a video…</button></div>`;
    }
    if (fail) box.insertAdjacentHTML('beforeend', `<div class="imv-err">${h(fail)}</div>`);
    box.querySelector('.imv-pick').onclick = pick;
    const vol = box.querySelector('.imv-vol');
    if (vol) {
      const go = box.querySelector('.imv-setvol'), db = box.querySelector('.imv-db');
      const say = () => { const v = +vol.value;
        db.textContent = v ? `${v > 0 ? '+' : ''}${v} dB` : '0 dB (as the game)'; go.disabled = v === mv.volume; };
      vol.oninput = say; say();
      go.onclick = async () => {
        go.disabled = vol.disabled = true; go.textContent = 'Applying…';
        try { show(await api('/api/mod/intro_movie_volume', { mod, volume: +vol.value })); }
        catch (x2) { show(st, x2.message); }
      };
    }
    const x = box.querySelector('.imv-x');
    if (x) x.onclick = async () => show(await api('/api/mod/intro_movie_remove', { mod }));
  };
  api('/api/mod/intro_movie?mod=' + e).then(s2 => show(s2), x => show(null, x.message));
}
