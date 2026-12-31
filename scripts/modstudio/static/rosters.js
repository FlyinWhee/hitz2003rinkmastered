// Hitz Mod Studio: NHL Rosters -- today's NHL, fetched once, then shaped here before anything is written.
// Overview: what saving would change in the mod, team by team. A team: its 11 as cards, everyone else on its roster
// below, a swap compared side by side. At the right, the dials: every rating and lineup follows them as they move
// (rosters.py answers /api/nhl/preview for the whole league in about 0.1 s). docs/NHL_IMPORT.md.
import { state, api, h, enc, clone, logoUrl, portraitUrl, playersOf, avg, POS } from './core.js';
import { panes } from './shell.js';
import { saveLeague } from './pages.js';

const RAT = ['Speed', 'Shooting', 'Passing', 'Checking', 'Toughness', 'Defence'], SHORT = ['SPD', 'SHT', 'PAS', 'CHK', 'TGH'];
const KIND = ['Goalie', 'Centre', 'Winger', 'Defence'];
const imgOff = `onerror="this.style.visibility='hidden'"`;
// the mod's logo of a team; a mod without logos built shows the NHL's own
const logo = (ab, slot) => `<img src="${logoUrl(slot)}" alt="" loading="lazy" onerror="this.onerror=null;this.src='https://assets.nhle.com/logos/nhl/svg/${ab}_dark.svg'">`;
const pct = v => Math.round(100 * v) + '%';

// the dials. sw: it can be switched off (ratings.py NEUTRAL)
const DIALS = {
  heavy_spots: { sw: 1, name: 'A tough guy on every team', pick: [[1, 'At least 1'], [2, 'At least 2'], [3, 'At least 3']], hint: 'The team\'s hardest hitter or fighter gets a spot, as nearly every team had in 2003.' },
  grit: { sw: 1, name: 'Hits and fights earn a spot', max: 1, step: 0.05, fmt: pct, hint: 'Physical players move up the depth chart, next to points and ice time.' },
  form: { sw: 1, name: 'Hot right now', max: 1, step: 0.05, fmt: pct, hint: 'This season counts more than last, for lineups and ratings.' },
  hits: { sw: 1, name: 'Bigger hits all around', max: 0.6, step: 0.05, fmt: v => pct(v / 0.6), hint: 'Raises checking and toughness for every skater.' },
  size: { sw: 1, name: 'Big bodies hit harder', max: 1, step: 0.05, fmt: pct, hint: 'Height and weight add to checking and toughness.' },
  speed_skill: { sw: 1, name: 'Stars play fast', max: 1, step: 0.05, fmt: pct, hint: 'Skill adds to speed, so a slower star still feels like one. Off: skating only.' },
  character: { name: 'Extremes', max: 1.5, step: 0.05, fmt: v => v === 1 ? 'like 2003' : v < 1 ? 'tamer' : 'wilder', hint: 'How far the best and worst ratings reach.' },
  max_D: { name: 'Most defencemen', pick: [[2, '2'], [3, '3'], [4, '4']], hint: 'Of the 9 skaters. A tough guy on defence can be one more, up to 4.' },
  trust_games: { name: 'Games to prove himself', min: 10, max: 80, step: 5, fmt: v => v + ' games', hint: 'Over two seasons. With fewer, a player counts for less: lower it to let rookies in.' },
  physical_d: { sw: 1, name: 'Defencemen hit harder', max: 0.6, step: 0.05, fmt: v => pct(v / 0.6), hint: 'Extra checking and toughness on the blue line.' },
  shape: { sw: 1, name: '2003 trade-offs', max: 1, step: 0.05, fmt: pct, hint: 'Fast players are less physical. Off: good players are good at everything.' },
  goalie_variety: { sw: 1, name: 'Goalies have their own style', max: 1.5, step: 0.1, fmt: pct, hint: 'Off: all of a goalie\'s ratings follow his overall.' },
  team_spread: { sw: 1, name: 'Gap between teams', min: 0.5, max: 1.5, step: 0.05, fmt: v => v === 1 ? 'like 2003' : v < 1 ? 'closer' : 'wider', hint: 'Off: teams are only as good as their players.' },
};
const GROUPS = [['Who makes the team', ['heavy_spots', 'grit', 'form']], ['How they play', ['hits', 'size', 'speed_skill', 'character']]];
const MORE = ['max_D', 'trust_games', 'physical_d', 'shape', 'goalie_variety', 'team_spread'];
// starting points: what differs from the defaults
const PRESETS = [
  ['Balanced', 'One tough guy a team, close to the 2003 game', {}],
  ['Old-school', 'More hitters and fighters, bigger hits', { heavy_spots: 2, grit: 0.6, off: ['form'] }],
  ['Pure skill', 'The best players only, no spots for toughness', { off: ['heavy_spots', 'grit', 'form', 'hits', 'size'] }]];

export async function rostersPage(el, app) {
  if (!state.mod) { el.innerHTML = '<div class="tm-empty">Choose or create a mod first (top right).</div>'; return {}; }
  let alive = true, timer = 0, seq = 0, poll = 0, busy = false, P = null;
  const mod = state.mod, q = s => el.querySelector(s), qa = s => [...el.querySelectorAll(s)];
  const N = () => state.nr, V = () => state.nr.view, pl = id => state.nr.players[id], vw = id => state.nr.view.players[id];
  if (!state.nr) {                                       // fetched since the Studio started? then no need to again
    const r = await api('/api/nhl/fetched?mod=' + enc(mod));
    if (r.fetched && state.mod === mod) open(r);
  }
  // team: null for the overview; inn, out: the swap being looked at; before: the league before
  // the last change (the +/- count from it); order: the league the cards are sorted by, so a dial moves no card
  function open(r) { state.nr = { ...r, before: r.view, order: r.view, team: null, inn: null, out: null, q: '', show: 'all', undo: [], more: false }; }

  // ---------------------------------------------------------------- the fetch
  function start() {
    el.innerHTML = `<div class="nr-start"><h2>Bring in today's NHL</h2>
      <p>Get every team's current roster and see how each player would rate in Hitz. Then set the lineups and the style you want. Your mod changes only when you save.</p>
      <button class="ue-btn primary" id="nrf">Get the rosters</button><p class="tm-note" id="nrs">About a minute the first time.</p></div>`;
    q('#nrf').onclick = fetchAll;
  }
  async function fetchAll() {
    if (busy) return;
    lock(true); status('Reading the rosters…');
    poll = setInterval(async () => {
      try { const p = await api('/api/nhl/progress'); if (busy && p.what) status(`${p.what}…${p.total ? ` ${p.done} of ${p.total}` : ''}`); } catch (e) { /* the fetch itself reports */ }
    }, 700);
    try { const r = await api('/api/nhl/import', { mod }); if (state.mod === mod) open(r); clearInterval(poll); lock(false); if (alive) draw(); }
    catch (e) { clearInterval(poll); lock(false); status('Could not get the rosters: ' + e.message); }
  }
  const lock = on => { busy = on; if (alive) qa('#nrf, .nr-save').forEach(b => b.disabled = on); };
  const status = (t, ok) => { const s = alive && q('#nrs'); if (s) { s.className = (N() ? 'ue-status' : 'tm-note') + (ok ? ' ok' : ''); s.textContent = t; s.title = t; } };

  // ---------------------------------------------------------------- the page
  function draw() {
    if (!N()) { start(); return; }
    el.innerHTML = `<div class="tm nr"><aside class="ue-rail">
        <div class="ue-rail-head"><h2>NHL Rosters</h2><input class="ue-search" placeholder="Find a team or player" value="${h(N().q)}"></div>
        <div class="ue-teams"></div></aside>
      <div class="tm-main"><div class="tm-head"><div class="tm-title"></div><div class="tm-save"><span class="ue-status" id="nrs"></span>
            <button class="ue-btn ghost" id="nru" title="undo the last lineup change" hidden>Undo</button>
            <button class="ue-btn ghost" id="nrf" title="from ${h(N().fetched)}">Refresh</button>
            <button class="ue-btn nr-save" id="nr1">Save this team</button>
            <button class="ue-btn primary nr-save" id="nra">Save all teams</button></div></div>
        <div class="tm-body"></div></div></div>`;
    P = panes(q('.tm-body'), { cls: 'nr-ue' });
    P.stage.classList.add('tm-stage', 'nr-stage');
    q('.ue-search').oninput = e => { N().q = e.target.value; rail(); };
    q('#nrf').onclick = fetchAll;
    q('#nr1').onclick = () => save([N().team]);
    q('#nra').onclick = () => save(null);
    q('#nru').onclick = async () => { const u = N().undo.pop(); if (!u) return; setLine(u.ab, u.was); N().inn = N().out = null; await run(); side(); status('Undone'); };
    fresh(); side();
  }
  const fresh = () => { rail(); head(); stage(); };
  const goTeam = (ab, inn = null, out = null) => { Object.assign(N(), { team: ab, inn, out, before: V(), order: V() }); fresh(); side(); P.stage.scrollTop = 0; };

  // what saving would change on a team: {out: the mod's players who go, inn: ids who come in, all: a wholly new team}
  function changes(ab) {
    const slot = N().teams[ab].slot, has = (state.data.nhl || {})[ab] !== undefined, now = has ? playersOf(state.data.teams[slot]) : [];
    const key = p => `${p.first} ${p.last}`.toLowerCase(), line = V().teams[ab].line;
    const same = (p, id) => p.nhl_id ? p.nhl_id === id : key(p) === key(pl(id));
    const inn = line.filter(id => !now.some(p => same(p, id))), out = now.filter(p => !line.some(id => same(p, id)));
    return { inn, out, all: inn.length === line.length, was: now.length ? avg(now) : null };
  }
  const label = ab => { const c = changes(ab); return N().settings.picks[ab] ? 'Your lineup' : c.all ? 'New team' : c.inn.length ? `${c.inn.length} new` : 'Same lineup'; };

  function rail() {
    const s = N().q.trim().toLowerCase(), T = N().teams, hit = t => !s || t.toLowerCase().includes(s);
    const teams = Object.keys(T).filter(ab => hit(ab + ' ' + T[ab].name)).sort((a, b) => T[a].name.localeCompare(T[b].name));
    const ps = s.length < 2 ? [] : Object.values(N().players).filter(p => hit(p.first + ' ' + p.last)).slice(0, 15);
    q('.ue-teams').innerHTML = (s ? '' : `<button class="ue-team nr-over${N().team ? '' : ' on'}" data-ab="" title="All teams"><i>NHL</i><span><b>All teams</b><small>What saving changes</small></span></button>`)
      + teams.map(ab => `<button class="ue-team${ab === N().team ? ' on' : ''}" data-ab="${ab}" title="${h(T[ab].name)}">${logo(ab, T[ab].slot)}
        <span><b>${h(T[ab].name)}</b><small>${label(ab)}</small></span><span class="ue-pill" title="team overall">${V().teams[ab].ovr.toFixed(1)}</span></button>`).join('')
      + (ps.length ? `<h4 class="nr-h">Players</h4>` + ps.map(p => `<button class="ue-team nr-pl" data-id="${p.id}"><img src="${h(p.headshot)}" alt="" loading="lazy" ${imgOff}>
        <span><b>${h(p.first)} ${h(p.last)}</b><small>${p.team} · ${KIND[p.position]}${vw(p.id).why ? '' : ' · on the bench'}</small></span><span class="ue-pill">${vw(p.id).ovr}</span></button>`).join('') : '')
      || '<p class="tm-note" style="padding:12px">Nobody by that name.</p>';
    qa('.ue-team[data-ab]').forEach(b => b.onclick = () => goTeam(b.dataset.ab || null));
    qa('.ue-team[data-id]').forEach(b => b.onclick = () => { const id = +b.dataset.id, on = vw(id).why; goTeam(pl(id).team, on ? null : id, on ? id : partner(id)); });
  }

  const step = (v, b) => { const d = Math.round(10 * (v - b)) / 10; return d ? `<small class="${d > 0 ? 'nr-up' : 'nr-dn'}">${d > 0 ? '+' : '−'}${Math.abs(d)}</small>` : ''; };
  function head() {
    const ab = N().team, t = ab && N().teams[ab], mine = ab && N().settings.picks[ab];
    q('.tm-title').innerHTML = ab ? `${logo(ab, t.slot)}<div><h1>${h(t.name)}</h1><small>Team overall <b>${V().teams[ab].ovr.toFixed(1)}</b> ${step(V().teams[ab].ovr, N().before.teams[ab].ovr)}
      ${mine ? ' · <a href="#" id="nrback" title="let the dials choose this team again">Reset lineup</a>' : ''}</small></div>` : '<div><h1>All teams</h1><small>What saving changes in your mod</small></div>';
    if (mine) q('#nrback').onclick = async ev => { ev.preventDefault(); keep(ab); setLine(ab, null); N().inn = N().out = null; await run(); side(); status('The dials choose this lineup again'); };
    q('#nr1').hidden = !ab; q('#nru').hidden = !N().undo.length;
  }
  function stage() { if (N().team) team(); else overview(); }

  // ---------------------------------------------------------------- overview: every team's comings and goings
  function overview() {
    const rows = Object.keys(N().teams).sort((a, b) => N().teams[a].name.localeCompare(N().teams[b].name)).map(ab => ({ ab, c: changes(ab) }));
    const move = rows.filter(r => r.c.inn.length), same = rows.filter(r => !r.c.inn.length), n = move.reduce((a, r) => a + r.c.inn.length, 0);
    const chip = (img, name, sub) => `<span class="nr-chip"><img src="${h(img)}" alt="" loading="lazy" ${imgOff}><span><b>${h(name)}</b><small>${sub}</small></span></span>`;
    const gone = (p, ab) => { const x = p.nhl_id && pl(p.nhl_id); return chip(x ? x.headshot : portraitUrl(p), `${p.first} ${p.last}`, !x ? (p.nhl_id ? 'off the NHL roster' : 'from the 2003 game') : x.team !== ab ? `now with ${x.team}` : `${POS[x.position]} · ${vw(x.id).ovr}`); };
    const come = id => chip(pl(id).headshot, `${pl(id).first} ${pl(id).last}`, `${POS[pl(id).position]} · ${vw(id).ovr}${vw(id).heavy ? ' · <em>tough guy</em>' : ''}`);
    P.stage.innerHTML = `<p class="nr-lead">${n ? `<b>${n} new player${n > 1 ? 's' : ''}</b> on ${move.length} team${move.length > 1 ? 's' : ''}. Everyone's ratings are brought up to date too.` : 'Your mod already has these lineups. Saving brings the ratings up to date.'}</p>
      ${move.length ? `<div class="nr-ov"><div class="nr-ohd"><span>Team</span><span>Going out</span><span>Coming in</span></div>${move.map(({ ab, c }) => `<button class="nr-row" data-ab="${ab}">
        <span class="nr-tm">${logo(ab, N().teams[ab].slot)}<span><b>${h(N().teams[ab].name)}</b><small>${c.was ? `${c.was} → ` : ''}${V().teams[ab].ovr.toFixed(1)}</small></span></span>
        ${c.all ? `<span class="muted">The whole team</span><span class="muted">Today's 11</span>` : `<span>${c.out.map(p => gone(p, ab)).join('') || '<span class="muted">nobody</span>'}</span><span>${c.inn.map(come).join('')}</span>`}</button>`).join('')}</div>` : ''}
      ${same.length && move.length ? `<p class="tm-note">Same lineup as now: ${same.map(r => r.ab).join(', ')}.</p>` : ''}`;
    qa('.nr-row').forEach(b => b.onclick = () => goTeam(b.dataset.ab));
  }

  // ---------------------------------------------------------------- a team: the 11 as cards, the others below
  const num = (v, b, i) => `<span class="${v >= 85 ? 'hi' : v < 60 ? 'lo' : ''}"><small>${SHORT[i]}</small>${v}${step(v, b)}</span>`;
  const five = id => vw(id).r.slice(0, 5).map((x, i) => num(x, N().before.players[id].r[i], i)).join('');
  const tough = id => vw(id).heavy ? '<em class="nr-tag" title="one of the league\'s real hitters or fighters">Tough guy</em>' : '';
  const ov = id => `<span class="nr-o">${step(vw(id).ovr, N().before.players[id].ovr)}<b>${vw(id).ovr}</b></span>`;
  const fits = (a, b) => (pl(a).position === 0) === (pl(b).position === 0);
  const byOvr = (a, b) => vw(b).ovr - vw(a).ovr, held = (a, b) => N().order.players[b].ovr - N().order.players[a].ovr;
  const SHOW = [['all', 'Everyone', () => true], ['f', 'Forwards', p => p.position === 1 || p.position === 2], ['d', 'Defence', p => p.position === 3], ['g', 'Goalies', p => p.position === 0], ['t', 'Toughest', p => p.position !== 0]];

  function team() {
    const ab = N().team, line = V().teams[ab].line, { inn, out } = N();
    const card = id => { const p = pl(id), can = !inn || fits(id, inn);
      return `<button class="nr-card${id === out ? ' sel' : ''}${can ? '' : ' no'}" data-id="${id}"${can ? '' : ' disabled'}>
        <img src="${h(p.headshot)}" alt="" draggable="false" ${imgOff}><span class="nr-n"><b>${h(p.first)} ${h(p.last)}</b><small>${KIND[p.position]} · #${p.number}</small></span>${ov(id)}
        <span class="nr-five">${five(id)}</span>${id === out && inn ? '<em class="nr-tag out">Goes out</em>' : tough(id)}</button>`; };
    const rows = [['Forwards', [1, 2]], ['Defence', [3]], ['Goalies', [0]]].map(([n, pos]) => { const L = line.filter(id => pos.includes(pl(id).position)).sort(held);
      return L.length ? `<h3>${n}</h3><div class="nr-cards">${L.map(card).join('')}</div>` : ''; }).join('');
    const f = SHOW.find(x => x[0] === N().show), rest = Object.values(N().players).filter(p => p.team === ab && !line.includes(p.id) && f[2](p)).map(p => p.id)
      .sort((a, b) => (N().show === 't' ? vw(b).phys - vw(a).phys : 0) || held(a, b));
    P.stage.innerHTML = `${rows}<div class="nr-bh"><h3>Not in the lineup</h3><div class="ue-seg">${SHOW.map(([k, n]) => `<button data-f="${k}" class="${k === N().show ? 'on' : ''}">${n}</button>`).join('')}</div></div>
      <div class="nr-bench">${rest.map(id => { const p = pl(id); return `<button class="nr-b${id === inn ? ' sel' : ''}" data-id="${id}" draggable="true"><img src="${h(p.headshot)}" alt="" loading="lazy" draggable="false" ${imgOff}>
        <span class="nr-n"><b>${h(p.first)} ${h(p.last)}</b><small>${KIND[p.position]}${p.no_games ? ' · no NHL games yet' : ''}</small></span>${tough(id) || '<i></i>'}<span class="nr-five">${five(id)}</span>${ov(id)}</button>`; }).join('') || '<p class="tm-note">Nobody else.</p>'}</div>`;
    qa('.nr-bh button').forEach(b => b.onclick = () => { N().show = b.dataset.f; team(); });
    qa('.nr-b').forEach(b => { const id = +b.dataset.id;
      b.onclick = () => sel(N().inn === id ? null : id, N().inn === id ? null : N().out && fits(N().out, id) ? N().out : partner(id));
      b.ondragstart = ev => { ev.dataTransfer.setData('text/plain', String(id)); ev.dataTransfer.effectAllowed = 'move'; }; });
    qa('.nr-card').forEach(b => { const id = +b.dataset.id;
      b.onclick = () => N().inn ? sel(N().inn, id) : sel(null, N().out === id ? null : id);
      b.ondragover = ev => { ev.preventDefault(); b.classList.add('drop'); }; b.ondragleave = () => b.classList.remove('drop');
      b.ondrop = ev => { ev.preventDefault(); b.classList.remove('drop'); const x = +ev.dataTransfer.getData('text/plain'); if (pl(x) && pl(x).team === ab && !line.includes(x) && fits(x, id)) sel(x, id); }; });
  }
  function sel(inn, out) { Object.assign(N(), { inn, out, before: V() }); head(); stage(); side(); }
  // who makes way unless told otherwise: the lowest overall at his position (never the team's tough guy, if there is another)
  function partner(id) {
    const g = p => p.position === 0 ? 0 : p.position === 3 ? 3 : 1, L = V().teams[pl(id).team].line.filter(x => fits(x, id)).sort((a, b) => byOvr(b, a));
    const near = L.filter(x => g(pl(x)) === g(pl(id)));
    return near.find(x => !vw(x).heavy) || near[0] || L[0];
  }

  // ---------------------------------------------------------------- lineups set by hand
  const keep = ab => { N().undo.push({ ab, was: N().settings.picks[ab] || null }); };
  const setLine = (ab, ids) => { if (ids) N().settings.picks[ab] = ids; else delete N().settings.picks[ab]; };
  async function swap(inn, out) {
    const ab = pl(inn).team;
    keep(ab); setLine(ab, V().teams[ab].line.map(id => id === out ? inn : id));
    N().inn = N().out = null;
    if (await run()) status(`${pl(inn).last} in, ${pl(out).last} out`, true);
    side();
  }

  // the league again, with the dials and lineups of the moment (the mod keeps them)
  async function run(before = V()) {
    const my = ++seq;
    try {
      const v = await api('/api/nhl/preview', { mod, settings: N().settings });
      if (my !== seq || !alive || state.mod !== mod) return false;
      N().before = before; N().view = v;
      const line = N().team && v.teams[N().team].line;           // a dial may have moved the players being compared
      if (line && ((N().inn && line.includes(N().inn)) || (N().out && !line.includes(N().out)))) N().inn = N().out = null;
      fresh(); facts();
      return true;
    } catch (e) { status(e.message); return false; }
  }

  // ---------------------------------------------------------------- the panel at the right
  function side() {
    if (N().team && (N().inn || N().out)) { (N().inn && N().out ? compare : player)(); } else dials();
    P.insp.scrollTop = 0;
  }
  const closeBtn = '<button class="nr-x" title="close (Esc)" aria-label="Close">×</button>';
  const closing = () => P.insp.querySelector('.nr-x').onclick = () => sel(null, null);
  const seasons = p => { const L = Object.entries(p.lines).filter(([, x]) => x && x.gp); if (!L.length) return '<p>No NHL games yet</p>';
    return L.map(([s, l]) => `<p title="season 20${s}">20${s} · ${l.gp} GP<br>${p.position === 0 ? `${l.sv == null ? '–' : l.sv.toFixed(3).slice(1)} · ${l.gaa == null ? '–' : l.gaa.toFixed(2)} GAA` : `${l.g + l.a} pts · ${l.hits} hits`}</p>`).join(''); };

  function compare() {
    const { inn, out } = N(), a = vw(out), b = vw(inn), ab = pl(inn).team, t = V().teams[ab];
    const after = t.line.reduce((s, id) => s + vw(id === out ? inn : id).ovr, 0) / t.line.length;
    const who = (id, tag, cls) => { const p = pl(id); return `<div class="nr-who ${cls}"><img src="${h(p.headshot)}" alt="" ${imgOff}><em class="nr-tag ${cls}">${tag}</em><b>${h(p.first)}<br>${h(p.last)}</b><small>${KIND[p.position]}</small>${seasons(p)}</div>`; };
    const row = (n, x, y, big) => `<div class="nr-cmp${big ? ' big' : ''}"><b class="${x > y ? 'w' : ''}">${x}</b><i class="l"><u style="width:${Math.max(0, (x - 30) / 0.7)}%"></u></i><span>${n}</span><i><u style="width:${Math.max(0, (y - 30) / 0.7)}%"></u></i><b class="${y > x ? 'w' : ''}">${y}</b></div>`;
    P.insp.innerHTML = `<div class="tm-sec"><div class="nr-sh"><h3>Swap</h3>${closeBtn}</div><div class="nr-vs">${who(out, 'Out', 'out')}${who(inn, 'In', 'in')}</div></div>
      <div class="tm-sec">${row('Overall', a.ovr, b.ovr, true)}${RAT.map((n, i) => row(n, a.r[i], b.r[i])).join('')}</div>
      <div class="tm-sec"><div class="nr-to">Team overall <b>${t.ovr.toFixed(1)}</b> → <b>${after.toFixed(1)}</b> ${step(after, t.ovr)}</div>
        <button class="ue-btn primary nr-go">Swap them</button><p class="tm-note">Or click another player in the lineup to take his spot instead.</p></div>`;
    closing();
    P.insp.querySelector('.nr-go').onclick = () => swap(inn, out);
  }

  function numbers(p) {
    const L = Object.entries(p.lines).filter(([, x]) => x && x.gp); if (!L.length) return '<p class="tm-note">No NHL games in the last two seasons: his ratings are a guess.</p>';
    const dec = (v, n) => v == null ? '–' : v.toFixed(n), R = p.position === 0 ? [['Games', l => l.gp], ['Wins', l => l.w], ['Save %', l => dec(l.sv, 3).replace(/^0/, '')], ['Goals against', l => dec(l.gaa, 2)]]
      : [['Games', l => l.gp], ['Goals', l => l.g], ['Assists', l => l.a], ['Hits', l => l.hits], ['Fights and majors', l => l.maj || 0], ['Penalty minutes', l => l.pim], ['Blocks', l => l.blk], ['Ice time', l => l.toi]];
    const one = (n, v) => `<tr><td>${n}</td><td colspan="${L.length}">${v}</td></tr>`;
    return `<table class="nr-num"><tr><th></th>${L.map(([s]) => `<th>20${s}</th>`).join('')}</tr>${R.map(([n, f]) => `<tr><td>${n}</td>${L.map(([, l]) => `<td>${f(l)}</td>`).join('')}</tr>`).join('')}
      ${p.edge && p.edge.mph ? one('Top speed', p.edge.mph.toFixed(1) + ' mph') : ''}${p.edge && p.edge.shotmph ? one('Hardest shot', p.edge.shotmph.toFixed(0) + ' mph') : ''}
      ${p.ea ? one('EA SPORTS NHL', p.ea) : ''}</table>`;
  }

  // one player: who he is, why he is in, who could take his place
  function player() {
    const id = N().out || N().inn, p = pl(id), v = vw(id), g = p.position === 3 ? 3 : p.position ? 1 : 0;
    const rest = Object.values(N().players).filter(x => x.team === p.team && !vw(x.id).why && fits(x.id, id)).map(x => x.id).sort(byOvr);
    const near = rest.filter(x => (pl(x).position === 3 ? 3 : pl(x).position ? 1 : 0) === g).slice(0, 3), t = rest.filter(x => vw(x).heavy && !near.includes(x)).sort((a, b) => vw(b).phys - vw(a).phys)[0];
    const why = { pick: 'In your lineup', heavy: 'In as the team\'s tough guy', position: `In because the team needs a ${KIND[p.position].toLowerCase()}`, merit: 'In on his play' }[v.why] || 'Not in the lineup';
    P.insp.innerHTML = `<div class="tm-sec"><div class="nr-sh"><h3>${why}</h3>${closeBtn}</div><div class="nr-me"><img src="${h(p.headshot)}" alt="" ${imgOff}><div><h2>${h(p.first)} ${h(p.last)}</h2>
        <div class="muted">#${p.number} · ${KIND[p.position]} · ${p.age}</div><div class="muted">${Math.floor(p.height / 12)}′${p.height % 12}″ · ${p.weight} lb · ${p.position === 0 ? 'catches' : 'shoots'} ${p.shoots === 1 ? 'right' : 'left'}</div></div><strong>${v.ovr}</strong></div></div>
      <div class="tm-sec">${RAT.map((n, i) => `<div class="nr-bar"><span>${n}</span><i><b style="width:${Math.max(0, (v.r[i] - 30) / 0.7)}%"></b></i><em>${v.r[i]}</em></div>`).join('')}</div>
      <div class="tm-sec"><h3>Who could take his spot</h3>${[...near, t].filter(Boolean).map(x => `<button class="nr-b mini" data-in="${x}"><img src="${h(pl(x).headshot)}" alt="" ${imgOff}><span class="nr-n"><b>${h(pl(x).first)} ${h(pl(x).last)}</b><small>${KIND[pl(x).position]}</small></span>${tough(x)}${ov(x)}</button>`).join('') || '<p class="tm-note">Nobody at his position.</p>'}</div>
      <div class="tm-sec"><h3>NHL numbers</h3>${numbers(p)}</div>`;
    closing();
    P.insp.querySelectorAll('[data-in]').forEach(b => b.onclick = () => sel(+b.dataset.in, id));
  }

  // ---------------------------------------------------------------- the dials
  function dials() {
    const S = N().settings, D = N().defaults, off = k => S.off.includes(k), usual = k => S[k] === D[k] && off(k) === D.off.includes(k);
    const keys = Object.keys(DIALS), want = o => ({ ...D, ...o });
    const isOn = o => { const w = want(o); return keys.every(k => off(k) === w.off.includes(k) && (off(k) || S[k] === w[k])); };
    const dial = k => { const r = DIALS[k];
      return `<div class="nr-dial${off(k) ? ' off' : ''}" data-k="${k}"><div class="nr-dh">${r.sw ? `<label><input type="checkbox" role="switch"${off(k) ? '' : ' checked'}><span>${r.name}</span></label>` : `<span class="nm">${r.name}</span>`}
          ${r.pick ? `<select aria-label="${r.name}">${r.pick.map(([v, n]) => `<option value="${v}"${S[k] === v ? ' selected' : ''}>${n}</option>`).join('')}</select>` : '<output></output>'}</div>
        ${r.pick ? '' : `<input type="range" aria-label="${r.name}" min="${r.min || 0}" max="${r.max}" step="${r.step}" value="${S[k]}">`}<p>${r.hint}</p></div>`; };
    P.insp.innerHTML = `<div class="tm-sec"><h3>Style</h3><div class="nr-pre">${PRESETS.map(([n, tip], i) => `<button data-i="${i}" title="${tip}">${n}</button>`).join('')}</div><p class="tm-note nr-pt"></p></div>
      ${GROUPS.map(([n, ks]) => `<div class="tm-sec"><h3>${n}</h3>${ks.map(dial).join('')}</div>`).join('')}
      <div class="tm-sec"><details class="nr-more"${N().more ? ' open' : ''}><summary>More dials</summary>${MORE.map(dial).join('')}</details></div>
      <div class="tm-sec"><h3>The league</h3><div class="nr-facts"></div></div>`;
    const marks = () => { const i = PRESETS.findIndex(([, , o]) => isOn(o));
      P.insp.querySelectorAll('.nr-pre button').forEach((b, j) => b.classList.toggle('on', i === j));
      P.insp.querySelector('.nr-pt').textContent = i < 0 ? 'Your own mix.' : PRESETS[i][1] + '.'; };
    P.insp.querySelectorAll('.nr-pre button').forEach(b => b.onclick = () => { const w = want(PRESETS[+b.dataset.i][2]); keys.forEach(k => S[k] = w[k]); S.off = [...w.off]; run(); dials(); });
    P.insp.querySelector('details').ontoggle = e => { N().more = e.target.open; };
    P.insp.querySelectorAll('.nr-dial').forEach(d => {
      const k = d.dataset.k, r = DIALS[k], i = d.querySelector('input[type=range], select'), c = d.querySelector('input[type=checkbox]');
      let from = null;                                   // the league as this move of the dial found it: the +/- count from there
      const mark = () => { const o = d.querySelector('output'); if (o) o.textContent = off(k) ? 'Off' : r.fmt(S[k]); d.classList.toggle('off', off(k)); d.classList.toggle('mine', !usual(k)); marks(); };
      const later = () => { mark(); from = from || V(); const f = from; clearTimeout(timer); timer = setTimeout(() => run(f), 40); };
      i.oninput = () => { S[k] = +i.value; later(); };
      i.onchange = () => { from = null; };
      if (r.fmt) d.ondblclick = ev => { if (ev.target === i) { S[k] = D[k]; i.value = D[k]; later(); from = null; } };
      if (c) c.onchange = () => { S.off = S.off.filter(x => x !== k).concat(c.checked ? [] : [k]); later(); from = null; };
      mark();
    });
    facts();
  }
  function facts() {
    const f = q('.nr-facts'); if (!f) return;
    const T = Object.entries(V().teams).sort((a, b) => b[1].ovr - a[1].ovr), n = T.reduce((a, [, t]) => a + t.heavy, 0), L = x => x.map(([ab, t]) => `${ab} ${t.ovr.toFixed(1)}`).join(', ');
    f.innerHTML = `<span>Tough guys</span><b>${n} in 32 teams</b><span>Strongest</span><b>${L(T.slice(0, 3))}</b><span>Weakest</span><b>${L(T.slice(-3))}</b>
      ${V().ea.skaters ? `<span title="how far skaters' overalls are from the order EA SPORTS NHL puts them in">Off EA's order by</span><b>${V().ea.skaters.gap} points</b>` : ''}`;
  }

  // ---------------------------------------------------------------- into the mod
  async function save(teams) {
    if (busy) return;
    clearTimeout(timer); lock(true); status('Saving…');
    let msg = '', ok = false;
    try {
      const res = await api('/api/nhl/finish', { mod, settings: N().settings, teams });
      ok = !!await saveLeague(app, res.staged);
      if (ok) msg = (teams ? `${N().teams[teams[0]].name} saved` : 'All teams saved') + '. Restart the game to play them.';
    } catch (e) { msg = 'Not saved: ' + e.message; }
    lock(false);
    if (alive) { fresh(); status(msg, ok); }
  }

  const esc = ev => { if (ev.key === 'Escape' && N() && (N().inn || N().out)) sel(null, null); };
  document.addEventListener('keydown', esc);
  draw();
  return { destroy() { alive = false; clearInterval(poll); clearTimeout(timer); document.removeEventListener('keydown', esc); } };
}
