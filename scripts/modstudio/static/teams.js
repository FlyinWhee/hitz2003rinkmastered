// Hitz Mod Studio: Teams -- the rail of teams at the left, the team at the right: its head (name, tabs,
// Save) and the tab. Each team saves on its own: its names, starters and players, then its uniforms.
// Edits are kept while moving between teams (a dot on the rail marks a team with unsaved changes).
import { state, api, h, clone, logoUrl, teamOvr, nhlAbbr, teamDirty, dataDirty, uniDirty, dirtyTeams,
  withTeam, markSaved, revertData, loadData, playersOf } from './core.js';
import * as tabs from './teamtabs.js';

const TABS = [['overview', 'Overview'], ['players', 'Players'], ['faces', 'Faces'], ['logo', 'Logo', true], ['uniforms', 'Uniforms', true], ['commentator', 'Commentator']];   // true: NHL teams only
let root = null, cur = null, busy = false;
const q = s => root.querySelector(s);

const nhlSet = () => new Set(Object.values(state.data.nhl || {}));
function teamsIn(f) {
  const nhl = nhlSet();
  return state.data.teams.filter(t => t.abbr && (f === 'nhl') === nhl.has(t.index))
    .sort((a, b) => (a.city + ' ' + a.name).localeCompare(b.city + ' ' + b.name));
}
// where Teams opens: the team in the address (#teams/VGK/uniforms), else the first NHL team
export function pickFromHash(key, tab) {
  if (tab && TABS.some(([k]) => k === tab)) state.tab = tab;
  if (key === undefined || !state.data) return;
  const ab = key.toUpperCase(), slot = (state.data.nhl || {})[ab];
  state.team = slot !== undefined ? slot : /^\d+$/.test(key) ? +key : state.team;
}
export function hash() {
  if (state.team === null) return 'teams';
  return `teams/${nhlAbbr(state.team) || state.team}/${state.tab}`;
}

export async function mount(el) {
  root = el;
  if (state.team === null || !state.data.teams[state.team] || !state.data.teams[state.team].abbr) state.team = (teamsIn('nhl')[0] || teamsIn('other')[0] || {}).index ?? null;
  if (state.team !== null) state.railF = nhlSet().has(state.team) ? 'nhl' : 'other';
  root.innerHTML = `<div class="tm"><aside class="ue-rail">
      <div class="ue-rail-head"><h2>Teams</h2><input class="ue-search" placeholder="Search teams" value="${h(state.railQ)}">
        <div class="ue-filter">${[['nhl', 'NHL'], ['other', 'Others']].map(([k, n]) => `<button data-f="${k}" class="${state.railF === k ? 'on' : ''}" title="${k === 'nhl' ? 'the NHL teams this mod has' : 'the game\'s fictional, national and all-star teams'}">${n}</button>`).join('')}</div></div>
      <div class="ue-teams"></div></aside>
    <div class="tm-main"><div class="tm-head"></div><div class="tm-body"></div></div></div>`;
  q('.ue-search').oninput = e => { state.railQ = e.target.value; rail(); };
  root.querySelectorAll('.ue-filter button').forEach(b => b.onclick = () => {
    state.railF = b.dataset.f; root.querySelectorAll('.ue-filter button').forEach(x => x.classList.toggle('on', x === b)); rail(); });
  rail(); head(); await showTab();
  return { destroy };
}

function destroy() { if (cur && cur.destroy) cur.destroy(); cur = null; root = null; }

// ------------------------------------------------------------------ the rail
function badge(t) {
  if (state.tab === 'uniforms') {
    const ab = nhlAbbr(t.index), c = ab && state.uni.cache[ab];
    const m = c ? c.st.mode : ab && state.uni.meta ? (state.uni.meta.teams.find(x => x.abbr === ab) || {}).mode : null;
    return m ? `<span class="ue-pill${m === 'template' ? ' t' : ''}">${m === 'template' ? 'Template' : "Game's"}</span>` : '';
  }
  return t.roster.length ? `<span class="ue-pill" title="team overall: the average of its players'">${teamOvr(t)}</span>` : '';
}
function rail() {
  const s = state.railQ.toLowerCase();
  const nhl = nhlSet();                                  // the game's own teams have no logo renders (yet)
  const L = teamsIn(state.railF).filter(t => !s || (t.abbr + ' ' + t.city + ' ' + t.name).toLowerCase().includes(s));
  q('.ue-teams').innerHTML = L.map(t => `<button class="ue-team${t.index === state.team ? ' on' : ''}" data-i="${t.index}">
      ${nhl.has(t.index) ? `<img src="${logoUrl(t.index)}" alt="" loading="lazy" onerror="this.style.visibility='hidden'">` : '<span></span>'}
      <span><b title="${h(t.city)} ${h(t.name)}">${h(t.name)}</b><small>${h(t.city)} · ${h(t.abbr)}</small></span>
      <span class="tm-flags"><span class="ue-dirty" title="unsaved changes"${teamDirty(t.index) ? '' : ' hidden'}></span>${badge(t)}</span></button>`).join('') ||
    '<p class="ue-note" style="padding:12px">No team matches.</p>';
  root.querySelectorAll('.ue-team').forEach(b => b.onclick = () => pick(+b.dataset.i));
}

async function pick(i) {
  if (i === state.team || busy) return;
  state.team = i; state.player = null;
  root.querySelectorAll('.ue-team').forEach(b => b.classList.toggle('on', +b.dataset.i === i));
  const nhlOnly = TABS.find(([k]) => k === state.tab)[2];
  head();
  if (cur && cur.team && !(nhlOnly && !nhlAbbr(i))) { await cur.team(i); history.replaceState(null, '', '#' + hash()); }
  else await showTab();
}

// ------------------------------------------------------------------ the team's head: name, tabs, Save
function head() {
  const H = q('.tm-head'), i = state.team;
  if (i === null) { H.innerHTML = ''; return; }
  const t = state.data.teams[i], nhl = !!nhlAbbr(i);
  H.innerHTML = `<div class="tm-title">${nhl ? `<img src="${logoUrl(i)}" alt="" onerror="this.style.visibility='hidden'">` : ''}<div><h1></h1><small></small></div></div>
    <nav class="tm-tabs">${TABS.map(([k, n, only]) => `<button data-k="${k}" class="${k === state.tab ? 'on' : ''}"${only && !nhl ? ' disabled title="the NHL teams only, for now"' : ''}>${n}</button>`).join('')}</nav>
    <div class="tm-save"><span class="ue-status"></span>
      <button class="ue-btn ghost tm-revert" title="undo this team's changes since its last save">Revert</button>
      <button class="ue-btn primary tm-savebtn" title="write this team (names, starters, players, uniforms) into the mod">Save &amp; build</button></div>`;
  H.querySelectorAll('.tm-tabs button').forEach(b => b.onclick = () => { if (b.dataset.k !== state.tab) { state.tab = b.dataset.k; head(); rail(); showTab(); } });
  q('.tm-savebtn').onclick = save;
  q('.tm-revert').onclick = revert;
  marks();
}

// the unsaved marks for one team (the one shown, unless told): its rail dot, the head's status
function marks(i = state.team) {
  if (!root || i === null) return;
  const d = teamDirty(i), b = root.querySelector(`.ue-team[data-i="${i}"] .ue-dirty`);
  if (b) b.hidden = !d;
  if (i !== state.team) return;
  const t = state.data.teams[i];
  q('.tm-title h1').textContent = `${t.city} ${t.name}`;
  q('.tm-title small').textContent = `${t.abbr} · slot ${i}${t.roster.length ? ' · ' + playersOf(t).length + ' players' : ''}`;
  const st = q('.tm-save .ue-status');
  if (!busy) { st.className = 'ue-status'; st.innerHTML = !state.mod ? 'The original game: read only' : d ? '<span class="ue-dirty"></span>Unsaved changes' : 'Saved'; }
  q('.tm-savebtn').disabled = !state.mod || busy;            // a save with no edits still runs the save's fixes
  q('.tm-revert').disabled = !d || busy;
}
function status(msg, ok) { const s = q('.tm-save .ue-status'); if (s) { s.className = 'ue-status' + (ok ? ' ok' : ''); s.innerHTML = msg; } }

async function showTab() {
  if (cur && cur.destroy) cur.destroy();
  cur = null;
  const body = q('.tm-body'), i = state.team, ab = i === null ? null : nhlAbbr(i);
  if (i === null) { body.innerHTML = '<div class="tm-empty">No teams.</div>'; return; }
  if (TABS.find(([k]) => k === state.tab)[2] && !ab) { state.tab = 'overview'; head(); }
  history.replaceState(null, '', '#' + hash());
  const ctx = { team: i, nhl: ab, changed: () => marks() };
  if ((state.tab === 'logo' || state.tab === 'uniforms') && !state.mod) {
    body.innerHTML = '<div class="tm-empty">Choose or create a mod first (top right): logos and uniforms are built into a mod.</div>'; return;
  }
  if (state.tab === 'uniforms') {
    body.innerHTML = '<div class="tm-empty">Loading the uniform editor…</div>';
    const m = await import('./uniforms.js');
    if (q('.tm-body') !== body || state.tab !== 'uniforms') return;
    const ed = await m.mount(body, { api, mod: state.mod, uni: state.uni, changed: () => marks() }, ab);
    cur = { destroy: () => ed.destroy(), team: j => ed.load(nhlAbbr(j)), refresh: () => ed.refresh() };
    rail();                                                // the uniform modes are known now
    return;
  }
  if (state.tab === 'faces') {                             // the players' own heads and faces
    const m = await import('./faces.js');
    if (q('.tm-body') !== body || state.tab !== 'faces') return;
    const tab = m.teamTab(body, ctx);
    cur = { refresh: tab.refresh, destroy: tab.destroy };
    return;
  }
  if (state.tab === 'commentator') {                       // the announcer's calls of the team and its players
    const m = await import('./commentator.js');
    if (q('.tm-body') !== body || state.tab !== 'commentator') return;
    const tab = m.teamTab(body, ctx);
    cur = { refresh: tab.refresh, destroy: tab.destroy };
    return;
  }
  const tab = tabs[state.tab](body, ctx);
  cur = { refresh: tab.refresh };
}

// ------------------------------------------------------------------ save, revert
async function save() {
  const i = state.team, ab = nhlAbbr(i);
  busy = true; marks(); status('Saving the team…');
  try {
    const r = await api('/api/save', { mod: state.mod, data: withTeam(i) });
    markSaved(i);
    let msg = 'Saved';
    if (r.dropped && r.dropped.length) {             // players on no team left out: the records moved, read them again
      await reloadKeeping();
      msg += ` · ${r.dropped.length} player(s) on no team left out (the game holds only its own free agents)`;
    }
    const c = ab && state.uni.cache[ab];
    if (c) {                                         // the uniforms, when they were opened (built as they are saved)
      status('Building the uniforms into the mod…');
      const u = await api('/api/uniform/save', { mod: state.mod, abbr: ab, state: c.st });
      c.st = u.state; c.saved = JSON.stringify(c.st);
      const mt = state.uni.meta && state.uni.meta.teams.find(x => x.abbr === ab); if (mt) mt.mode = c.st.mode;
      msg += ` · ${u.textures} uniform textures`;
    }
    busy = false;
    if (cur && cur.refresh && state.team === i) cur.refresh();
    marks(i); rail();
    status(msg + '. Restart the game to see it.', true);
  } catch (e) { busy = false; marks(i); status('Not saved: ' + h(e.message)); }
}

// the data read again after a save moved records; other teams' unsaved edits are put back by player id
async function reloadKeeping() {
  const keep = dirtyTeams().filter(dataDirty).map(i => ({ i, team: clone(state.data.teams[i]), players: clone(playersOf(state.data.teams[i])) }));
  const uni = state.uni;
  await loadData();
  state.uni = uni;
  for (const k of keep) {
    state.data.teams[k.i] = k.team;
    for (const p of k.players) { const o = state.data.players.find(x => x.id === p.id); if (o) { p.index = o.index; state.data.players[o.index] = p; } }
  }
}

function revert() {
  const i = state.team, ab = nhlAbbr(i), t = state.data.teams[i];
  if (!confirm(`Undo every change to the ${t.city} ${t.name} since its last save?`)) return;
  if (dataDirty(i)) revertData(i);
  const c = ab && state.uni.cache[ab];
  if (c && uniDirty(i)) c.st = JSON.parse(c.saved);
  if (cur && cur.refresh) cur.refresh(); else showTab();
  marks(); rail();
}
