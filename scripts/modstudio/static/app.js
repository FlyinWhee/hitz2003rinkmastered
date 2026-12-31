// Hitz Mod Studio: the page -- the top bar (sections, the mod being edited) and the pages it shows.
// Teams is the workspace (teams.js), NHL Rosters today's league (rosters.js), Menus the menus' pictures (menus.js); Import, Tools and Mod are pages.js; Commentator is commentator.js.
import { $, state, api, h, loadData, dirtyTeams } from './core.js';
import * as teams from './teams.js';
import { importPage, toolsPage, modPage, importPkg } from './pages.js';
import { commentatorPage } from './commentator.js';
import { menusPage } from './menus.js';
import { rostersPage } from './rosters.js';
import { resumeExport, startExport } from './exporting.js';

const PAGES = { teams: teams.mount, rosters: rostersPage, import: importPage, menus: menusPage, commentator: commentatorPage, tools: toolsPage, mod: modPage };
let cur = null;

async function render() {
  document.querySelectorAll('header nav button').forEach(b => b.classList.toggle('on', b.dataset.tab === state.page));
  document.querySelector('main').classList.toggle('ue-full', ['teams', 'rosters', 'menus'].includes(state.page));     // the workspace fills the window
  document.documentElement.style.setProperty('--hdr', document.querySelector('header').offsetHeight + 'px');
  if (cur && cur.destroy) cur.destroy();
  cur = null;
  if (state.page !== 'teams' && !location.hash.startsWith('#' + state.page)) history.replaceState(null, '', '#' + state.page);
  // a page that fails says so (a Studio server older than this page answers its newer routes "not found")
  try { cur = await PAGES[state.page]($('#view'), app); }
  catch (e) { $('#view').innerHTML = `<div class="card"><b>This page could not load:</b> ${h(e.message)}` +
      (/not found/i.test(e.message) ? '<br>The Studio server is older than this page: close its window and start <code>modstudio.bat</code> again.' : '') + '</div>'; }
}

// what the pages may ask of the shell
const app = {
  go(page, team, tab) { state.page = page; if (team !== undefined) state.team = team; if (tab) state.tab = tab; render(); },
  async reload() { await loadData(); },
  retitle(t) { const o = [...$('#mod').options].find(o => o.value === state.mod); if (o) o.textContent = t; },
  async switchMod(id, page) { await loadMods(id); await openMod(); if (page) state.page = page; render(); },
};

async function loadMods(select) {
  const m = await api('/api/mods');
  $('#mod').innerHTML = '<option value="">(original game — read only)</option>' + m.mods.map(n => `<option value="${h(n)}">${h((m.titles || {})[n] || n)}</option>`).join('');
  if (select !== undefined) $('#mod').value = select; else if (m.active) $('#mod').value = m.active;
  state.active = m.active || '';
  liveUi();
}
// whether the mod being edited is the one the game loads
function liveUi() {
  const sel = $('#mod').value, on = !!sel && sel === state.active;
  $('#active').className = 'live' + (on ? ' on' : '');
  const at = state.active && ([...$('#mod').options].find(o => o.value === state.active) || {}).textContent;
  $('#active').textContent = on ? 'In game' : state.active ? 'Game: ' + (at || state.active) : 'Game: original';
  $('#active').title = state.active ? 'the game loads ' + state.active : 'the game runs without a mod';
  $('#activate').style.display = sel && !on ? '' : 'none';
  $('#exportpkg').style.display = sel ? '' : 'none';         // the original game is not a mod
}
async function openMod() {
  state.mod = $('#mod').value;
  await loadData();
  state.art = null; state.imp = null; state.nr = null; state.player = null;
}

const discardOk = () => { const n = dirtyTeams().length; return !n || confirm(`${n} team(s) have unsaved changes. Discard them?`); };

document.querySelectorAll('header nav button').forEach(b => b.onclick = () => { if (state.page !== b.dataset.tab) { state.page = b.dataset.tab; render(); } });
$('#mod').onchange = async () => {
  if (!discardOk()) { $('#mod').value = state.mod; return; }
  liveUi(); await openMod(); render();
};
$('#newmod').onclick = async () => {
  const n = prompt('New mod name (letters, numbers, dashes):'); if (!n) return;
  if (!/^[A-Za-z0-9_-]+$/.test(n)) { alert('Use letters, numbers, - and _ only.'); return; }
  if (!discardOk()) return;
  await api('/api/save', { mod: n, data: {} }); await app.switchMod(n);
};
$('#openpkg').onclick = () => importPkg(app);
$('#exportpkg').onclick = () => {          // as the Mod page's Export: unsaved team changes are not in the file
  const n = dirtyTeams().length;
  if (n && !confirm(`${n} team(s) have unsaved changes, which will not be in the package. Export anyway?`)) return;
  startExport(state.mod);
};
$('#activate').onclick = async () => { await api('/api/activate', { mod: state.mod }); await loadMods(state.mod); };
window.onbeforeunload = e => { if (state.data && dirtyTeams().length) { e.preventDefault(); e.returnValue = ''; } };

// #teams/VGK/uniforms opens that team's tab; #tools, #import, #mod a page; the old #uniforms:VGK still works
const [where, a, b] = location.hash.slice(1).split(/[/:]/);
(async () => {
  await loadMods(); await openMod();
  if (where === 'uniforms') { state.page = 'teams'; teams.pickFromHash(a, 'uniforms'); }
  else if (where && PAGES[where]) { state.page = where; if (where === 'teams') teams.pickFromHash(a, b); }
  render(); resumeExport();
})();
