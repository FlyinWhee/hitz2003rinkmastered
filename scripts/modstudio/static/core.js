// Hitz Mod Studio: what every page shares. The state of the mod being edited, the server's API, the
// game's rating maths, and which teams have unsaved edits (each team saves on its own).
export const $ = s => document.querySelector(s);
export const h = s => String(s ?? '').replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
export const clone = x => JSON.parse(JSON.stringify(x));
export const store = {
  get: (k, d) => { try { const v = localStorage.getItem(k); return v === null ? d : JSON.parse(v); } catch { return d; } },
  set: (k, v) => { try { localStorage.setItem(k, JSON.stringify(v)); } catch { /* private mode */ } },
};

// data: players.db / teams.db as the server decodes them (edited in place); orig: as saved.
// team: the slot shown on Teams; tab: its tab. uni: the uniform editor's meta and each team's
// uniforms as edited ({abbr: {st, saved, extras}}), kept while moving between teams.
export const state = {
  mod: '', active: '', data: null, orig: null, page: 'teams',
  team: null, tab: 'overview', railQ: '', railF: 'nhl', player: null,
  uni: { meta: null, cache: {} },
};

export async function api(path, body) {
  const r = await fetch(path, body ? { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) } : {});
  const j = await r.json(); if (!r.ok) throw new Error(j.error || r.status); return j;
}
export const enc = s => encodeURIComponent(s);
// a file for the user, saved by the server into their Downloads folder (the app's window blocks page downloads)
export async function saveFile(name, blob) {
  const r = await fetch('/api/save_file?name=' + encodeURIComponent(name), { method: 'POST', body: blob });
  const j = await r.json(); if (!r.ok) throw new Error(j.error || r.status); return j;
}
export const logoUrl = (slot, look = 'face') => `/api/logos/img?mod=${enc(state.mod)}&slot=${slot}&look=${look}`;
// (v: bumped when a player's headshot changes, so the browser fetches his portrait again)
export const portraitV = {};
export const portraitUrl = p => `/api/portrait.png?mod=${enc(state.mod)}&first=${enc(p.first)}&last=${enc(p.last)}&v=${portraitV[`${p.first} ${p.last}`] || 0}`;

export const RATINGS = [['speed', 'SPD'], ['shooting', 'SHT'], ['passing', 'PAS'], ['checking', 'CHK'], ['toughness', 'TGH'], ['r63', 'R63'], ['r78', 'R78']];
export const POS = ['G', 'C', 'W', 'D'];
// players.db byte 57 (the hand texture) and 81 (the visor), lightest hands first; docs/MOD_FORMATS.md
export const HANDS = [[2, 'Light'], [1, 'Medium (the usual)'], [3, 'Dark'], [4, 'Darkest']];
// byte 81 picks visor[v & 3]; 4 shows no visor in game (user-checked 2026-12-19), whatever the game meant by it
export const VISORS = [[0, 'None'], [3, 'Visor, plain'], [1, 'Visor, yellow clips'], [2, 'Visor, chequered sides'], [4, 'None (the game\'s value 4)']];
// the game's own overall (0x1958E0): skaters speed 4, passing 2, shooting 2, checking 2, toughness 1;
// goalies 3, 3, 3, 3, 1 -- shown as the game shows ratings (30 + 0.7 x raw)
export function ovr(p) {
  const w = p.position === 0 ? [3, 3, 3, 3, 1] : [4, 2, 2, 2, 1];
  const v = [p.speed, p.passing, p.shooting, p.checking, p.toughness]; let a = 0, n = 0;
  v.forEach((x, i) => { a += x * w[i]; n += w[i]; }); return Math.round(30 + 0.7 * a / n);
}
export const player = id => state.data.players.find(p => p.id === id);
export const playersOf = t => t.roster.map(player).filter(Boolean);
export const avg = ps => ps.length ? (ps.reduce((a, p) => a + ovr(p), 0) / ps.length).toFixed(1) : '-';
export const teamOvr = t => avg(playersOf(t));
export const teamName = t => t.abbr ? `${t.abbr} — ${t.city} ${t.name}` : `#${t.index}`;

// the NHL teams the Studio edits (logos, uniforms): slot -> the NHL abbreviation the server keys them by
export const nhlAbbr = slot => Object.keys(state.data.nhl || {}).find(k => state.data.nhl[k] === slot) || null;
export const nhlSlot = ab => (state.data.nhl || {})[ab];

// ------------------------------------------------------------------ unsaved edits, per team
// a team's own records: the team, and its players (on it now, or when last saved)
function teamPlayerIdx(i) {
  const ids = new Set(state.data.teams[i].roster.concat(state.orig.teams[i].roster));
  return state.data.players.filter(p => ids.has(p.id)).map(p => p.index);
}
export function dataDirty(i) {
  const s = JSON.stringify;
  return s(state.data.teams[i]) !== s(state.orig.teams[i]) ||
    teamPlayerIdx(i).some(k => s(state.data.players[k]) !== s(state.orig.players[k]));
}
export function uniDirty(i) {
  const c = state.uni.cache[nhlAbbr(i)];
  return !!c && JSON.stringify(c.st) !== c.saved;
}
export const teamDirty = i => !!state.data && (dataDirty(i) || uniDirty(i));
export const dirtyTeams = () => state.data ? state.data.teams.map((t, i) => i).filter(teamDirty) : [];

// the saved league with one team's edits in: what that team's Save sends
export function withTeam(i) {
  const out = { teams: clone(state.orig.teams), players: clone(state.orig.players) };
  out.teams[i] = clone(state.data.teams[i]);
  for (const k of teamPlayerIdx(i)) out.players[k] = clone(state.data.players[k]);
  return out;
}
export function markSaved(i) {
  state.orig.teams[i] = clone(state.data.teams[i]);
  for (const k of teamPlayerIdx(i)) state.orig.players[k] = clone(state.data.players[k]);
}
export function revertData(i) {
  const idx = teamPlayerIdx(i);
  state.data.teams[i] = clone(state.orig.teams[i]);
  for (const k of idx) state.data.players[k] = clone(state.orig.players[k]);
}

export async function loadData() {
  state.data = await api('/api/data' + (state.mod ? '?mod=' + enc(state.mod) : ''));
  state.orig = clone(state.data);
  // starters the server re-picked (the line listed players no longer on the team): unsaved until saved
  const stale = state.data.stale_lines || {};
  Object.entries(stale).forEach(([i, line]) => { state.orig.teams[+i].line = line; });
  delete state.data.stale_lines; delete state.orig.stale_lines;
  state.uni = { meta: null, cache: {} };
}
