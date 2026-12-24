'use strict';
// The Boards tab (boards.py is the server's side; the Interactive Leaderboard workshop, desk interactive-leaderboard, answered
// 2026-12-19, https://claude.ai/artifact/6yuPBU8QJw6NMkjqt8Zbmu): the game's leaderboards with the desk's filters, the runs
// worth a look (a sum of signs, each written out, 50 or more over the line) with Fair play's held runs and reports, and the
// players. The board and the opened run side by side; on a phone the run opens over the board. Fine, Hold for a look, Hide
// run, Approve and Block player go through the Season tab's actions (seasonAct, /api/season/review_*).
// Loaded after the page's own script: el, button, api, busy, toast, fill, clock, ago, $, plural, fmtN, hms, snCur, runNo,
// sEmpty, sFairRun, sReport, snConfirm, snAsk, seasonAct, SN and S are the page's.
const BD = {
  view: 'boards', tab: '', length: '', period: 'all', day: '', character: '', version: '', em: '', every: false, greyed: true, severy: false, q: '',
  data: { boards: null, suspicious: null, players: null }, open: null, item: null, loading: false, at: 0, head: null,
};
const BD_VIEWS = ['boards', 'suspicious', 'players'];
try {
  const v = JSON.parse(localStorage.getItem('rm.boards') || '{}');
  if (BD_VIEWS.includes(v.view)) BD.view = v.view;
  for (const k of ['tab', 'length', 'period', 'character', 'version', 'em']) if (typeof v[k] === 'string') BD[k] = v[k];
  for (const k of ['every', 'greyed', 'severy']) if (typeof v[k] === 'boolean') BD[k] = v[k];
} catch { /* per browser only */ }
const bdSave = () => { try { localStorage.setItem('rm.boards', JSON.stringify({ view: BD.view, tab: BD.tab, length: BD.length, period: BD.period, character: BD.character, version: BD.version, em: BD.em, every: BD.every, greyed: BD.greyed, severy: BD.severy })); } catch { /* per browser only */ } };

document.head.append(el('style', {}, `
.sec.boards { grid-template-rows: auto minmax(0, 1fr); }
.bdmain { display: grid; grid-template-columns: minmax(0, 1fr); min-height: 0; }
.bdmain.open { grid-template-columns: minmax(0, 1fr) minmax(380px, 46%); }
.bdlist { overflow-y: auto; padding: 12px 18px 40px; min-width: 0; }
.bdside { overflow-y: auto; padding: 12px 18px 40px; min-width: 0; border-left: 1px solid var(--line); background: #18140f; }
.bdside[hidden] { display: none; }
.bdfilters { display: flex; flex-wrap: wrap; gap: 8px 12px; align-items: center; margin: 0 0 10px; }
.bdfilters select { background: var(--bg); color: var(--text); border: 1px solid var(--line); border-radius: 4px; padding: 5px 8px; font: 13px "Segoe UI", system-ui, sans-serif; }
.bdfilters label { display: inline-flex; gap: 6px; align-items: center; font-size: 13px; color: var(--dim); }
.bdfilters input[type=checkbox] { accent-color: var(--gold); width: 15px; height: 15px; }
.bdtabs { display: flex; flex-wrap: wrap; gap: 0; border: 1px solid var(--line); border-radius: 4px; overflow: hidden; }
.bdtabs button { border: 0; background: transparent; color: var(--dim); padding: 5px 11px; font: 600 12.5px Bahnschrift, sans-serif; letter-spacing: .06em; }
.bdtabs button[aria-pressed="true"] { background: var(--gold); color: var(--gold-ink); }
.bdabout { color: var(--dim); font-size: 13px; margin: 0 0 8px; }
.bdtable { border: 1px solid var(--line); border-radius: 6px; overflow: hidden; max-width: 1200px; }
.bdrow { display: grid; grid-template-columns: 46px minmax(120px, 1.6fr) 1.1fr 52px 62px 70px 58px 74px 82px 68px 58px; gap: 0 8px; align-items: center;
  width: 100%; text-align: left; border: 0; border-bottom: 1px solid var(--line); background: var(--panel); color: inherit; padding: 7px 10px; font: 13px "Segoe UI", system-ui, sans-serif; }
.bdrow:last-child { border-bottom: 0; }
.bdrow:hover { background: var(--raised); }
.bdrow[aria-current="true"] { background: var(--raised); box-shadow: inset 3px 0 0 var(--gold); }
.bdrow.hd { background: #110e0b; color: var(--faint); font: 600 11px Bahnschrift, sans-serif; letter-spacing: .08em; text-transform: uppercase; }
.bdrow.hd:hover { background: #110e0b; }
.bdrow .pl { font: 600 15px Bahnschrift, sans-serif; color: var(--gold); }
.bdrow .nm { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-weight: 600; }
.bdrow .sc { font: 600 14px Bahnschrift, sans-serif; text-align: right; }
.bdrow .n { text-align: right; color: var(--dim); white-space: nowrap; }
.bdrow .v { color: var(--faint); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.bdrow.pv { grid-template-columns: 0 minmax(130px, 1.6fr) 1fr 56px 56px 76px minmax(90px, 1fr) 90px 58px; }
.narrow .bdrow { grid-template-columns: 34px minmax(100px, 1.5fr) 1fr 44px 52px 60px 70px 50px; }
.narrow .bdrow.pv { grid-template-columns: 0 minmax(110px, 1.6fr) 1fr 50px 50px 70px 50px; }
.narrow .bdrow .wide { display: none; }
.bdrow.off { opacity: .55; background: repeating-linear-gradient(135deg, var(--panel) 0 8px, #201b15 8px 16px); }
.bdrow.off .pl { color: var(--faint); }
.sus { display: inline-block; min-width: 34px; text-align: center; border-radius: 3px; padding: 1px 6px; font: 700 12.5px Bahnschrift, sans-serif; color: var(--faint); border: 1px solid var(--line); }
.sus.hi { background: var(--red); color: #1b0f08; border-color: var(--red); }
.sus.mid { color: var(--gold); border-color: #5c4718; }
.sus.quiet { color: var(--olive); border-color: #3f4a23; background: transparent; }
.bdsrc { border: 1px solid #5c4718; background: #241c10; border-radius: 6px; padding: 8px 12px; margin: 0 0 12px; font-size: 13px; color: var(--dim); max-width: 1200px; }
.bdsrc b { color: var(--gold); }
.bdmore { color: var(--faint); font-size: 12.5px; margin: 8px 2px; }
.bdhead { display: flex; gap: 10px; align-items: flex-start; }
.bdhead h2 { margin: 0; flex: 1; font: 600 19px Bahnschrift, sans-serif; letter-spacing: .02em; overflow-wrap: anywhere; }
.bdhead .x { flex: none; }
.bdsum { display: flex; gap: 14px; align-items: center; margin: 12px 0 6px; }
.bdsum .big { font: 700 34px Bahnschrift, sans-serif; color: var(--text); min-width: 64px; }
.bdsum .big.hi { color: var(--red); }
.bdsum .big.mid { color: var(--gold); }
.bdsum .big.quiet { color: var(--olive); }
.bdsum .what { color: var(--dim); font-size: 13px; }
.bdparts { list-style: none; margin: 6px 0 10px; padding: 0; }
.bdparts li { display: grid; grid-template-columns: 46px 1fr; gap: 2px 10px; padding: 7px 0; border-top: 1px dashed var(--line); }
.bdparts li:first-child { border-top: 0; }
.bdparts .pts { font: 700 15px Bahnschrift, sans-serif; color: var(--gold); text-align: right; }
.bdparts .k { font: 600 12px Bahnschrift, sans-serif; letter-spacing: .08em; text-transform: uppercase; color: var(--dim); }
.bdparts .t { color: var(--text); font-size: 13.5px; }
.bdparts .c { grid-column: 2; color: var(--dim); font: 12.5px Consolas, "Cascadia Mono", monospace; overflow-wrap: anywhere; }
.bdarenas { width: 100%; border-collapse: collapse; font-size: 12.5px; margin-top: 6px; }
.bdarenas th { text-align: right; color: var(--faint); font: 600 10.5px Bahnschrift, sans-serif; letter-spacing: .06em; text-transform: uppercase; padding: 4px 6px; border-bottom: 1px solid var(--line); }
.bdarenas td { text-align: right; padding: 4px 6px; border-bottom: 1px solid #2c251d; white-space: nowrap; }
.bdarenas th:nth-child(2), .bdarenas td:nth-child(2) { text-align: left; white-space: normal; }
.bdarenas tr.flag td { background: #2c1712; }
.bdarenas .x2 { color: var(--red); font-weight: 700; }
.bdarenas .x1 { color: var(--gold); }
.bdarenas .tag { color: var(--faint); font-size: 11px; margin-left: 4px; }
.bdfacts { display: grid; grid-template-columns: repeat(auto-fill, minmax(130px, 1fr)); gap: 6px 14px; margin: 10px 0; font-size: 13px; }
.bdfacts div { color: var(--dim); }
.bdfacts b { display: block; color: var(--text); font-weight: 600; }
.bdcard .bdparts { margin: 6px 0 0; }
.bdcard .bdparts li { padding: 4px 0; }
.bdchart { display: block; width: 100%; max-width: 620px; height: 110px; margin: 8px 0 4px; background: #110e0b; border: 1px solid var(--line); border-radius: 6px; }
.bdrules { max-width: 1100px; margin: 0 0 16px; }
.bdrules summary { cursor: pointer; color: var(--gold); font: 600 12px Bahnschrift, sans-serif; letter-spacing: .12em; text-transform: uppercase; }
.bdrules ul { margin: 8px 0 0; padding-left: 18px; color: var(--dim); font-size: 13px; }
.bdrules li { margin: 3px 0; }
.bdplayer { cursor: pointer; }
@media (max-width: 820px), (max-height: 520px) and (pointer: coarse) {
  .bdmain.open { grid-template-columns: minmax(0, 1fr); }
  .bdlist, .bdside { padding: 10px 12px 30px; }
  .bdside { border-left: 0; background: transparent; }
  body.m-detail #bdlist { display: none; }
  body:not(.m-detail) #bdside { display: none; }
  .bdtabs { flex-wrap: nowrap; overflow-x: auto; scrollbar-width: none; max-width: 100%; }
  .bdtabs button { flex: 0 0 auto; padding: 8px 12px; }
  .bdfilters select { min-height: 40px; flex: 1 1 40%; }
  .bdrow, .narrow .bdrow, .bdrow.pv, .narrow .bdrow.pv { grid-template-columns: 38px minmax(0, 1fr) auto auto; grid-template-areas: "pl nm sc su" "pl d d d"; gap: 2px 8px; padding: 9px 10px; }
  .bdrow.pv, .narrow .bdrow.pv { grid-template-columns: 0 minmax(0, 1fr) auto auto; }
  .bdrow.hd { display: none; }
  .bdrow > .pl { grid-area: pl; } .bdrow > .nm { grid-area: nm; } .bdrow > .sc { grid-area: sc; } .bdrow > .su { grid-area: su; }
  .bdrow > .n, .bdrow > .v { display: none; }
  .bdrow > .d { grid-area: d; display: block; color: var(--faint); font-size: 12.5px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .bdarenas { font-size: 12px; }
  .bdarenas .wide { display: none; }
}
@media (min-width: 821px) { .bdrow > .d { display: none; } }
`));

const bdState = { held: 'held', hidden: 'hidden', fine: 'fine', approved: 'approved', blocked: 'blocked' };
const susCls = (n, state) => state === 'fine' || state === 'approved' ? 'quiet' : n >= ((BD.head && BD.head.line) || 50) ? 'hi' : n >= 30 ? 'mid' : '';
const susChip = (n, state) => n ? el('span', { class: `sus ${susCls(n, state)}`, title: `The sum of its signs: ${n}${state === 'fine' ? ' (called fine)' : ''}`, text: String(n) })
  : el('span', { class: 'sus', style: 'border-color:transparent', title: 'No signs', text: '·' });
const bdName = (r) => `${r.name || '?'} · run ${runNo(r)}`;
const lenWord = (r) => r.endless ? 'endless' : r.length || '';
const xFmt = (x) => x == null ? '' : `×${x.toFixed(2)}`;
// An online row's state (board_view5's pair_state): one player in both seats, or a record whose partner's has not come yet.
const bdPair = (r) => r.pair_state === 'both' ? el('span', { class: 'chip', style: 'margin-left:6px', title: 'One player in both seats: one row, counted once', text: 'BOTH SEATS' })
  : r.pair_state === 'lone' ? el('span', { class: 'chip', style: 'margin-left:6px', title: `Only ${r.name || 'this player'}'s record of the run has come; when ${r.partner_name || 'the partner'}'s comes the two are this one row`, text: 'partner\'s record to come' }) : null;
const bdTwo = (r) => r.players === 2 ? (r.online ? ' online' : ' split screen') : '';

async function loadBoards(force) {
  const q = force ? 'refresh=1' : '';
  const v = BD.view;
  const path = v === 'boards'
    ? `/api/boards?${new URLSearchParams({ tab: BD.length ? `${BD.tab}:${BD.length}` : BD.tab, period: BD.period, day: BD.day, character: BD.character, version: BD.version, em: BD.em, every: BD.every ? '1' : '0', greyed: BD.greyed ? '1' : '0' })}${q ? '&' + q : ''}`
    : v === 'suspicious' ? `/api/boards/suspicious?every=${BD.severy ? 1 : 0}${q ? '&' + q : ''}` : `/api/boards/players?q=${encodeURIComponent(BD.q)}${q ? '&' + q : ''}`;
  BD.loading = true;
  try {
    const j = await api(path);
    BD.data[v] = j;
    bdHead(j);
    if (v === 'boards') { BD.tab = j.tab; BD.period = j.period; BD.day = j.day || ''; if (j.lengths && j.lengths.length) BD.length = j.length || ''; }
    if (BD.open) await bdLoadItem(false);
  } catch (e) {
    if (force) toast(e.message, 'err');
    BD.error = e.message;
  } finally {
    BD.loading = false;
  }
  if (S.sec === 'boards') renderBoards();
}

function bdHead(j) {
  BD.head = j;
  BD.at = Date.now();
  const n = j.waiting || 0;
  $('#boardcount').textContent = n ? String(n) : '';
}

async function loadBoardsHead() {
  try { bdHead(await api('/api/boards/head')); } catch { /* the badge waits for the next try */ }
}

async function bdLoadItem(show) {
  const o = BD.open;
  if (!o) return;
  try {
    BD.item = o.kind === 'run' ? await api(`/api/boards/run?id=${o.id}`) : await api(`/api/boards/player?id=${encodeURIComponent(o.id)}`);
    BD.item.kind = o.kind;
  } catch (e) {
    BD.item = { kind: o.kind, error: e.message };
  }
  if (show && S.sec === 'boards') renderBoards();
}

// #boards/<view>, #boards/<view>/run/<id>, #boards/<view>/player/<id>
function openBoards(rest) {
  const [view, kind, id] = (rest || '').split('/');
  if (BD_VIEWS.includes(view)) BD.view = view;
  const want = kind === 'run' && /^\d+$/.test(id || '') ? { kind: 'run', id: Number(id) } : kind === 'player' && id ? { kind: 'player', id } : null;
  const changed = JSON.stringify(want) !== JSON.stringify(BD.open);
  BD.open = want;
  if (changed) BD.item = null;
  bdSave();
  showSection('boards');
  renderBoards();
  if (!BD.data[BD.view] || Date.now() - BD.at > 60000) loadBoards(false);
  if (want && changed) bdLoadItem(true);
}
const bdHash = (kind, id) => `boards/${BD.view}${kind ? `/${kind}/${kind === 'player' ? encodeURIComponent(id) : id}` : ''}`;
const bdGo = (kind, id) => { const h = bdHash(kind, id); if (location.hash.slice(1) === h) route(); else location.hash = h; };
function boardsListHash() { return `boards/${BD.view}`; }

function bdView(v) {
  BD.view = BD_VIEWS.includes(v) ? v : 'boards';
  SN.confirm = null;
  bdGo(BD.open ? BD.open.kind : null, BD.open ? BD.open.id : null);
  if (!BD.data[BD.view]) loadBoards(false);
}

function bdSet(k, v) {
  BD[k] = v;
  if (k === 'tab') BD.day = '';
  bdSave();
  loadBoards(false);
}

// ------------------------------------------------------------------------------------------------ the board
function bdRowLine(r, opts) {
  const o = opts || {};
  const off = r.state && r.state !== 'fine' && r.state !== 'approved';
  const cur = BD.open && BD.open.kind === 'run' && BD.open.id === r.id;
  const unt = r.unt && r.unt[1] ? `${r.unt[0]}/${r.unt[1]}` : '–';
  const detail = [o.mixed ? `${r.board}${lenWord(r) ? ' ' + lenWord(r) : ''}` : null, `A${r.asc}`, `${fmtN(r.arenas)} arenas`, hms(r.seconds), r.em ? 'with EM' : null, r.version, ago(r.at)].filter(Boolean).join(' · ');
  return el('button', { type: 'button', class: `bdrow${off ? ' off' : ''}`, 'aria-current': cur ? 'true' : 'false', onclick: () => bdGo('run', r.id),
    title: off ? `${bdState[r.state] || r.state}${r.why ? ': ' + r.why : ''}` : '' },
  el('span', { class: 'pl', text: r.place != null ? String(r.place) : o.board ? '' : '—' }),
  el('span', { class: 'nm' }, o.board ? `${r.board === 'runs' ? lenWord(r) || 'runs' : r.board}${bdTwo(r)} · ${new Date(r.at).toLocaleDateString([], { day: 'numeric', month: 'short' })}` : (r.name || '?') + (r.partner_name ? ` & ${r.partner_name}` : ''), o.board ? null : bdPair(r), off ? el('span', { class: 'chip flagbad', style: 'margin-left:6px', text: bdState[r.state] || r.state }) : null,
    r.state === 'fine' ? el('span', { class: 'chip', style: 'margin-left:6px', text: 'fine' }) : null),
  el('span', { class: 'sc', text: fmtN(o.board ? r.total : r.ranked) }),
  el('span', { class: 'n', text: `A${r.asc}` }),
  el('span', { class: 'n', text: fmtN(r.arenas) }),
  el('span', { class: 'n', text: hms(r.seconds) }),
  el('span', { class: 'n wide', text: fmtN(r.kills) }),
  el('span', { class: 'n', title: 'Fights untouched: no hit taken', text: unt }),
  el('span', { class: 'v wide', text: r.character || '' }),
  el('span', { class: 'v wide', text: r.version || '' }),
  el('span', { class: 'su' }, susChip(r.sus, r.state)),
  el('span', { class: 'd', text: detail }));
}
const BD_WIDE = ['Kills', 'Character', 'Version'];
const bdHeader = (score, who) => el('div', { class: 'bdrow hd' }, ['#', who || 'Player', score, 'Asc', 'Arenas', 'Time', 'Kills', 'Untouched', 'Character', 'Version', 'Sum']
  .map((t, i) => el('span', { class: `${i === 1 || t === 'Character' || t === 'Version' ? '' : 'n'}${BD_WIDE.includes(t) ? ' wide' : ''}`, text: i === 0 && who ? '' : t })));

function bdSource(j) {
  if (j.problem) return el('div', { class: 'box stuckbox', role: 'status' }, el('div', { class: 'body', text: j.problem }));
  if (j.source === 'public') return el('div', { class: 'bdsrc' }, el('b', { text: 'The public boards only. ' }), j.source_why || '');
  return null;
}

function bdBoards(j) {
  if (!j) return el('div', { class: 'empty spin', text: 'Reading the boards…' });
  const sel = (k, label, opts, val) => el('select', { 'aria-label': label, onchange: (e) => bdSet(k, e.target.value) },
    opts.map(([v, t]) => el('option', { value: v, selected: v === val ? true : null, text: t })));
  const periodWord = { all: 'All time', season: j.season ? `This season (${j.season.name})` : 'This season', week: 'This week', today: 'Today' };
  const filters = el('div', { class: 'bdfilters' },
    el('div', { class: 'bdtabs', role: 'group', 'aria-label': 'Board' }, j.tabs.map((t) => el('button', { type: 'button', 'aria-pressed': String(t.id === j.tab), onclick: () => bdSet('tab', t.id), text: t.title }))),
    j.period === 'day' ? sel('day', 'Day', (j.days.includes(j.day) ? j.days : [j.day].concat(j.days)).map((d) => [d, d === j.today ? `Today (${d})` : d]), j.day)
      : sel('period', 'When', j.periods.map((p) => [p, periodWord[p] || p]), j.period),
    sel('character', 'Character', [['', 'Every character']].concat(j.characters.map((c) => [c, c])), j.character),
    j.lengths && j.lengths.length ? sel('length', 'Length', j.lengths.map((c) => [c.id, c.title.charAt(0) + c.title.slice(1).toLowerCase()]), j.length || '') : null,
    sel('version', 'Version', [['', 'Every version']].concat(j.versions.map((v) => [v, v])), j.version),
    sel('em', 'Enhanced Movement', [['', 'With and without EM'], ['without', 'Without EM'], ['with', 'With EM']], j.em || ''),
    el('label', { title: 'Every run, not only each player\'s best' }, el('input', { type: 'checkbox', checked: j.every ? true : null, onchange: (e) => bdSet('every', e.target.checked) }), 'Every run'),
    el('label', { title: 'Held and hidden runs, and blocked players\', greyed where they would be' }, el('input', { type: 'checkbox', checked: j.greyed ? true : null, onchange: (e) => bdSet('greyed', e.target.checked) }), 'Held and hidden'));
  return [bdSource(j), filters,
    el('p', { class: 'bdabout' }, j.about, ` · ${plural(j.entries, j.every || (j.lengths && j.lengths.length) || j.tab === 'coop_daily' ? 'run' : 'player')}`, j.off && j.greyed ? ` · ${j.off} off the boards, greyed` : ''),
    j.rows.length ? el('div', { class: 'bdtable', role: 'list' }, bdHeader('Ranked'), j.rows.map((r) => bdRowLine(r)))
      : sEmpty('Nobody on this board', j.period === 'day' ? `No ${j.tab === 'coop_daily' ? 'DAILY FOR TWO' : 'daily'} run that day.` : 'No run matches these filters.'),
    j.more ? el('p', { class: 'bdmore', text: `And ${fmtN(j.more)} more (the list shows ${j.rows.length}).` }) : null];
}

// ------------------------------------------------------------------------------------------------ a run, a player
function bdParts(parts, compact) {
  if (!parts || !parts.length) return null;
  return el('ul', { class: 'bdparts' }, parts.map((p) => el('li', {},
    el('span', { class: 'pts', text: `+${p.pts}` }),
    el('span', {}, el('span', { class: 'k', text: p.name }), ' ', el('span', { class: 't', text: p.text })),
    compact ? null : el('span', { class: 'c', text: p.calc }))));
}

function bdActs(r, where, extra) {
  const who = r.name || 'The player';
  const k = `${where}:${r.id}`;
  const st = r.state || '';
  const whyIn = (id) => el('input', { type: 'text', class: 'whyin', maxlength: '300', placeholder: 'Why, for their card in the game (optional)', 'data-k': `why:${id}`,
    value: SN.whys[id] || '', oninput: (e) => { SN.whys[id] = e.target.value; } });
  const holdBox = SN.confirm !== `bhold:${k}` ? null : el('div', { class: 'confirm' },
    el('p', { text: `Hold run ${runNo(r)} for a look? It goes off the boards, its ${snCur()} is taken back until you approve it, and ${who}'s game says it is held.` }), whyIn(r.id),
    el('div', { class: 'row' }, button('Hold for a look', (e) => seasonAct(e.currentTarget, 'Holding…', 'review_hold', { id: r.id, why: (SN.whys[r.id] || '').trim() },
      (j) => { delete SN.whys[r.id]; toast(`Held: run ${runNo(r)} of ${who}${j.taken ? `, ${fmtN(j.taken)} ${snCur()} taken back` : ''}.`); }), 'danger'),
    button('Cancel', () => { SN.confirm = null; reRender(); }, 'ghost')));
  const hideBox = SN.confirm !== `bhide:${k}` ? null : el('div', { class: 'confirm' },
    el('p', { text: `Take run ${runNo(r)} off the boards for good? Its ${snCur()} is taken back, and ${who} sees why in the game.` }), whyIn(r.id),
    el('div', { class: 'row' }, button('Hide run', (e) => seasonAct(e.currentTarget, 'Hiding…', 'review_hide', { id: r.id, why: (SN.whys[r.id] || '').trim() },
      (j) => { delete SN.whys[r.id]; toast(`Hidden: run ${runNo(r)} of ${who}${j.taken ? `, ${fmtN(j.taken)} ${snCur()} taken back` : ''}.`); }), 'danger'),
    button('Cancel', () => { SN.confirm = null; reRender(); }, 'ghost')));
  return [el('div', { class: 'tacts' },
    st === '' ? button('Fine', (e) => seasonAct(e.currentTarget, 'Saving…', 'review_fine', { id: r.id }, () => toast(`Fine: run ${runNo(r)} of ${who} stays on the boards, quiet.`, 'good')), 'primary') : null,
    st === '' || st === 'fine' || st === 'approved' ? button('Hold for a look…', () => snAsk(`bhold:${k}`), 'ghost') : null,
    st === 'held' || st === 'hidden' ? button(st === 'held' ? 'Approve' : 'Approve after all', (e) => seasonAct(e.currentTarget, 'Approving…', 'review_approve', { id: r.id },
      (j) => toast(`Approved: run ${runNo(r)} of ${who} is back on the boards${j.bounty ? `, ${fmtN(j.bounty)} ${snCur()} paid` : ''}.`, 'good')), st === 'held' ? 'primary' : 'ghost') : null,
    st !== 'hidden' ? button('Hide run…', () => snAsk(`bhide:${k}`), 'ghost') : null,
    r.player && !r.blocked ? button('Block player…', () => snAsk(`bblock:${k}`), 'ghost') : null,
    r.player && r.blocked ? button('Unblock…', () => snAsk(`bunblock:${k}`), 'ghost') : null,
    r.player ? button('Their runs', () => bdGo('player', r.player), 'ghost') : null, extra || null),
  holdBox, hideBox,
  snConfirm(`bblock:${k}`, `Block ${who}? They post no more runs; their held runs are hidden. Their other runs stay as they are.`,
    'Block player', (e) => seasonAct(e.currentTarget, 'Blocking…', 'review_block', { player: r.player }, (j) => toast(`Blocked: ${who}${j.hidden ? ` (${plural(j.hidden, 'held run')} hidden)` : ''}.`))),
  snConfirm(`bunblock:${k}`, `Unblock ${who}? They post again. Runs hidden by the block stay hidden (Approve after all puts one back).`,
    'Unblock', (e) => seasonAct(e.currentTarget, 'Unblocking…', 'review_unblock', { player: r.player }, () => toast(`Unblocked: ${who}.`)))];
}

function bdRun(d) {
  const fact = (k, v) => v === '' || v == null ? null : el('div', {}, k, el('b', { text: String(v) }));
  const line = d.line || 50;
  const words = d.state === 'fine' ? 'Called fine: it stays quiet.' : d.state === 'approved' ? 'Approved after a look.'
    : d.sus >= line ? `Over the line (${line}): worth a look.` : d.sus ? `Under the line (${line}).` : 'No signs.';
  const arenas = (d.arena_list || []).map((a) => {
    const x1 = a.pack && a.pack.x_ppk, x2 = a.pack && a.pack.x_kpm;
    const few = !a.pack && a.cleared && !a.boss && a.kills >= 20 ? el('span', { class: 'tag', title: `Too few of the other players' arenas here at ${d.band} to compare (30 from 5 players)`, text: 'few' }) : null;
    const hot = a.over_ceiling || (x1 && x1 > 1.2) || (x2 && x2 > 1.2);
    const cls = (x) => x == null ? '' : x > 1.2 ? 'x2' : x > 1 ? 'x1' : '';
    return el('tr', { class: hot ? 'flag' : '' },
      el('td', { text: String(a.n) }),
      el('td', {}, a.map || '?', a.boss ? el('span', { class: 'tag', text: a.nightmare ? 'NIGHTMARE' : 'boss' }) : null, a.redo ? el('span', { class: 'tag', text: 'played again' }) : null,
        !a.cleared ? el('span', { class: 'tag', text: 'ended here' }) : null),
      el('td', { text: fmtN(a.kills) }), el('td', { text: String(a.hits) + (a.untouched ? ' ✓' : '') }), el('td', { class: 'wide', text: hms(a.seconds) }),
      el('td', { class: a.over_ceiling ? 'x2' : '', title: a.ceiling ? `The most: ${fmtN(a.ceiling)}` : '', text: fmtN(a.score) }),
      el('td', {}, a.ppk == null ? '' : fmtN(Math.round(a.ppk)), a.pack ? el('span', { class: `tag ${cls(x1)}`, title: `The other players' top 1% there: ${fmtN(Math.round(a.pack.ppk))} (${a.pack.arenas} arenas, ${a.pack.players} players)`, text: xFmt(x1) }) : few),
      el('td', {}, a.kpm == null ? '' : String(Math.round(a.kpm)), a.pack ? el('span', { class: `tag ${cls(x2)}`, title: `The other players' top 1% there: ${Math.round(a.pack.kpm)} a minute`, text: xFmt(x2) }) : few ? few.cloneNode(true) : null));
  });
  const marks = Object.entries(d.marks || {}).filter(([, n]) => n > 0).map(([k, n]) => `${k.replace(/_/g, ' ')} ×${n}`).join(', ');
  return [el('div', { class: 'bdhead' }, el('h2', { text: bdName(d) }), el('button', { type: 'button', class: 'x', 'aria-label': 'Close', onclick: () => bdGo(null), text: '✕' })),
    el('div', { class: 'tchips' },
      d.state ? el('span', { class: 'chip' + (d.state === 'fine' || d.state === 'approved' ? '' : ' flagbad'), text: bdState[d.state] || d.state }) : el('span', { class: 'chip', text: 'on the boards' }),
      d.tag ? el('span', { class: 'chip code', text: d.tag }) : null, d.blocked ? el('span', { class: 'chip flagbad', text: 'blocked' }) : null,
      d.tab_title ? el('span', { class: 'chip', text: d.place ? `${d.tab_title} #${d.place}` : d.best_place ? `${d.tab_title}: not their best (#${d.best_place})` : d.tab_title }) : null),
    d.why ? el('p', { class: 'swhy' }, el('b', { text: 'Why: ' }), d.why) : null,
    el('div', { class: 'bdsum' }, el('div', { class: `big ${susCls(d.sus, d.state)}`, text: String(d.sus || 0) }), el('div', { class: 'what' }, el('b', { text: 'The sum of its signs. ' }), words)),
    bdParts(d.parts),
    bdActs(d, 'run'),
    el('div', { class: 'bdfacts' },
      fact('Score', fmtN(d.total)), fact('Ranked', fmtN(d.ranked)), fact('Ascension', `${d.asc} (${d.band})`), fact('Board', `${d.board}${lenWord(d) ? ' · ' + lenWord(d) : ''}`),
      fact('Arenas', `${fmtN(d.arenas)} of ${fmtN(d.arena_count)}`), fact('Time', hms(d.seconds)), fact('Kills', fmtN(d.kills)),
      fact('Untouched', d.unt && d.unt[1] ? `${d.unt[0]} of ${d.unt[1]} fights` : ''), fact('Character', `${d.character}${d.skin ? ' · ' + d.skin : ''}`),
      fact('Players', d.players === 2 ? (d.online ? 'two, online' : 'two, split screen') : 'solo'), fact('Version', d.version), fact('Played', clock(d.at)),
      fact('Ended', d.completed ? 'completed' : d.end_reason), fact('Perks', d.perks && d.perks.length ? String(d.perks.length) : ''),
      fact('Played again', d.redos ? plural(d.redos, 'arena') : ''), fact('Trainer marks', marks), fact('Their runs', `${fmtN(d.their_runs)}${d.their_flagged ? `, ${d.their_flagged} over the line` : ''}`)),
    !d.record ? sEmpty('No record', 'The public boards do not give a held or hidden run\'s record: the season-desk function\'s runs_page does, once it is deployed.')
      : el('div', { style: 'overflow-x:auto' }, el('table', { class: 'bdarenas' },
        el('thead', {}, el('tr', {}, ['#', 'Arena', 'Kills', 'Hits', 'Time', 'Score', 'A kill', 'A minute'].map((t, i) => el('th', { class: i === 4 ? 'wide' : '', text: t })))),
        el('tbody', {}, arenas))),
    d.record ? el('p', { class: 'hint', text: `A kill and a minute: against the other players' top 1% on that map at ${d.band} (×1.2 or more counts); “few” where too few have played it.` }) : null,
    d.perks && d.perks.length ? el('p', { class: 'hint', text: `Perks: ${d.perks.join(', ')}` }) : null];
}

function bdChart(runs, line) {
  const W = 620, H = 110, pad = 8;
  const pts = runs.filter((r) => r.ranked > 0);
  if (pts.length < 2) return null;
  const ys = pts.map((r) => Math.log10(r.ranked));
  const lo = Math.min(...ys), hi = Math.max(...ys);
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
  svg.setAttribute('class', 'bdchart');
  svg.setAttribute('role', 'img');
  svg.setAttribute('aria-label', `Their ${pts.length} runs by score, oldest first; red ones are over the line`);
  pts.forEach((r, i) => {
    const c = document.createElementNS(ns, 'circle');
    const x = pad + (W - 2 * pad) * (pts.length === 1 ? 0.5 : i / (pts.length - 1));
    const y = H - pad - (H - 2 * pad) * (hi === lo ? 0.5 : (Math.log10(r.ranked) - lo) / (hi - lo));
    c.setAttribute('cx', x.toFixed(1)); c.setAttribute('cy', y.toFixed(1)); c.setAttribute('r', r.sus >= line ? '4.5' : '3');
    const off = r.state && r.state !== 'fine' && r.state !== 'approved';
    const col = r.state === 'fine' || r.state === 'approved' ? '#8a9b4c' : r.sus >= line ? '#d0573f' : r.sus >= 30 ? '#d4a23c' : '#a39684';
    c.setAttribute('fill', off ? 'none' : col); c.setAttribute('stroke', col); c.setAttribute('stroke-width', '1.5');
    const t = document.createElementNS(ns, 'title');
    t.textContent = `Run ${runNo(r)}: ${fmtN(r.ranked)} (${r.board} ${lenWord(r)}), sum ${r.sus}${r.state ? ', ' + r.state : ''}`;
    c.append(t);
    c.addEventListener('click', () => bdGo('run', r.id));
    svg.append(c);
  });
  return svg;
}

function bdPlayer(d) {
  const line = d.line || 50;
  const share = (u, n) => n ? `${Math.round((100 * u) / n)}%` : '–';
  const flagged = d.runs.filter((r) => r.sus >= line && !r.state);
  const wallet = button(`Their ${snCur()} wallet`, () => { SN.q = d.tag || d.name; SN.view = 'players'; location.hash = 'season'; setTimeout(() => { if (typeof searchPlayers === 'function') searchPlayers(); }, 50); }, 'ghost');
  return [el('div', { class: 'bdhead' }, el('h2', { text: d.name }), el('button', { type: 'button', class: 'x', 'aria-label': 'Close', onclick: () => bdGo(null), text: '✕' })),
    el('div', { class: 'tchips' }, d.tag ? el('span', { class: 'chip code', text: d.tag }) : null, d.blocked ? el('span', { class: 'chip flagbad', text: 'blocked' }) : null,
      el('span', { class: 'chip', text: d.verified ? 'Steam linked' : 'not linked to Steam' }),
      flagged.length ? el('span', { class: 'chip flagbad', text: `${flagged.length} over the line` }) : null),
    el('div', { class: 'bdfacts' },
      el('div', {}, 'Runs', el('b', { text: fmtN(d.count) })),
      el('div', { title: `Most players: ${share(d.mid || 0, 1)} of their fights; the top tenth ${share(d.top10 || 0, 1)}` }, 'Untouched', el('b', { text: `${share(d.untouched[0], d.untouched[1])} of ${fmtN(d.untouched[1])} fights` })),
      el('div', {}, 'Most players', el('b', { text: d.mid != null ? `${share(d.mid, 1)}, the top tenth ${share(d.top10, 1)}` : '–' })),
      el('div', {}, 'Versions', el('b', { text: d.versions.map((v) => `${v.version} (${v.runs})`).join(', ') || '–' }))),
    d.places.length ? el('div', { class: 'tchips' }, d.places.map((p) => el('span', { class: 'chip', title: `Best ranked: ${fmtN(p.ranked)}`, text: `${p.title} ${p.place ? '#' + p.place : '–'} of ${p.entries}` }))) : null,
    bdChart(d.runs, line),
    bdPlayerActs(d, wallet),
    el('div', { class: 'bdtable', role: 'list', style: 'margin-top:10px' }, bdHeader('Score', 'Run'), d.runs.slice().reverse().map((r) => bdRowLine(r, { board: true })))];
}

function bdPlayerActs(d, wallet) {
  const who = d.name || 'The player';
  const k = `bdp:${d.id}`;
  return [el('div', { class: 'tacts' },
    !d.blocked ? button('Block player…', () => snAsk(`bblock:${k}`), 'ghost') : button('Unblock…', () => snAsk(`bunblock:${k}`), 'ghost'), wallet),
  snConfirm(`bblock:${k}`, `Block ${who}? They post no more runs; their held runs are hidden. Their other runs stay as they are.`,
    'Block player', (e) => seasonAct(e.currentTarget, 'Blocking…', 'review_block', { player: d.id }, (j) => toast(`Blocked: ${who}${j.hidden ? ` (${plural(j.hidden, 'held run')} hidden)` : ''}.`))),
  snConfirm(`bunblock:${k}`, `Unblock ${who}? They post again. Runs hidden by the block stay hidden (Approve after all puts one back).`,
    'Unblock', (e) => seasonAct(e.currentTarget, 'Unblocking…', 'review_unblock', { player: d.id }, () => toast(`Unblocked: ${who}.`)))];
}

function bdSide() {
  const d = BD.item;
  if (!d) return el('div', { class: 'empty spin', text: 'Reading…' });
  if (d.error) return [el('div', { class: 'bdhead' }, el('h2', { text: 'Not found' }), el('button', { type: 'button', class: 'x', 'aria-label': 'Close', onclick: () => bdGo(null), text: '✕' })), sEmpty('Could not open it', d.error)];
  return d.kind === 'run' ? bdRun(d) : bdPlayer(d);
}

// ------------------------------------------------------------------------------------------------ suspicious
function bdCard(r) {
  const off = r.state && r.state !== 'fine' && r.state !== 'approved';
  return el('article', { class: `trow bdcard ${off ? 't-wiped' : r.state === 'fine' ? 't-done' : 't-held'}`, 'data-key': `bd:${r.id}` },
    el('div', { class: 'thead' }, el('h3', {}, susChip(r.sus, r.state), ' ', bdName(r)),
      el('span', { class: 'when', title: r.at ? new Date(r.at).toLocaleString() : '', text: `${clock(r.at)} · ${ago(r.at)}` })),
    el('div', { class: 'sfacts' }, el('span', {}, 'Board ', el('b', { text: `${r.board}${lenWord(r) ? ' ' + lenWord(r) : ''}` })), el('span', {}, 'Ranked ', el('b', { text: fmtN(r.ranked) })),
      el('span', {}, 'Ascension ', el('b', { text: String(r.asc) })), el('span', {}, 'Version ', el('b', { text: r.version || '?' })),
      r.state ? el('span', { class: 'chip' + (off ? ' flagbad' : ''), text: bdState[r.state] || r.state }) : null),
    bdParts(r.parts, true),
    bdActs(r, 'card', button('Open', () => bdGo('run', r.id), 'ghost')));
}

function bdWithSums(card, r) {
  if (!r || !r.sums) return card;
  const box = el('div', {}, el('div', { class: 'sfacts' }, r.sums.record ? (r.sums.sus ? el('span', {}, 'The sum ', susChip(r.sums.sus, r.review || '')) : el('span', { class: 'hint', text: 'No signs in its sum' }))
    : el('span', { class: 'hint', text: 'No record to sum (the public boards do not give a held run\'s record)' }), button('Open', () => bdGo('run', r.id), 'ghost')), bdParts(r.sums.parts, true));
  card.insertBefore(box, card.querySelector('.tacts'));
  return card;
}

function bdSuspicious(j) {
  if (!j) return el('div', { class: 'empty spin', text: 'Reading the runs…' });
  const recheck = button('Check the season again', (e) => seasonAct(e.currentTarget, 'Checking…', 'review_recheck', {},
    (x) => toast(`Checked ${plural(x.checked, 'run')} of this season: ${x.held ? `${plural(x.held, 'more run')} held for a look` : 'nothing more to hold'}.`, x.held ? '' : 'good')), 'ghost');
  return [bdSource(j),
    el('details', { class: 'bdrules' }, el('summary', { text: 'How the sum works' }), el('ul', {}, j.rules.map((t) => el('li', { text: t })))),
    j.review_problem ? el('div', { class: 'box stuckbox', role: 'status' }, el('div', { class: 'body', text: j.review_problem })) : null,
    el('section', { class: 'spart' },
      el('h3', {}, 'Held for a look', el('span', { class: 'c', text: j.held.length ? String(j.held.length) : '' })),
      el('p', { class: 'hint', text: `Off the boards, no ${snCur()}: over the rules' ceilings, with the game's trainer marks, or held from here. Approve puts it on the boards and pays it; Hide run takes it off for good.` }),
      j.held.length ? el('div', { class: 'tlist' }, j.held.map((r) => bdWithSums(sFairRun(r), r))) : sEmpty('Nothing held', 'Every run of late is under the ceilings and has no marks.')),
    el('section', { class: 'spart' },
      el('h3', {}, 'Reports', el('span', { class: 'c', text: j.reports.length ? String(j.reports.length) : '' })),
      j.reports.length ? el('div', { class: 'tlist' }, j.reports.map((rep) => bdWithSums(sReport(rep), rep.run))) : sEmpty('No open reports', 'A report from the game\'s run card shows here.')),
    el('section', { class: 'spart' },
      el('h3', {}, 'Over the line', el('span', { class: 'c', text: j.over.length ? `${j.over.length} at ${j.line} or more` : '' })),
      el('p', { class: 'hint', text: `On the boards and paid as usual until you decide: Fine keeps it there and quiet, Hold for a look takes it off until you approve it.` }),
      j.over.length ? el('div', { class: 'tlist' }, j.over.map(bdCard)) : sEmpty('Nothing over the line', `No run on the boards sums ${j.line} or more.`),
      el('label', { class: 'hint', style: 'display:flex;gap:6px;align-items:center;margin-top:10px' },
        el('input', { type: 'checkbox', checked: j.every ? true : null, onchange: (e) => { BD.severy = e.target.checked; bdSave(); loadBoards(false); } }), 'Show the runs under the line too')),
    j.under.length ? el('section', { class: 'spart' }, el('h3', {}, 'Under the line', el('span', { class: 'c', text: String(j.under.length) })),
      el('div', { class: 'bdtable', role: 'list' }, bdHeader('Ranked'), j.under.map((r) => bdRowLine(r, { mixed: true })))) : null,
    j.quiet.length ? el('section', { class: 'spart' }, el('h3', {}, 'Called fine', el('span', { class: 'c', text: String(j.quiet.length) })),
      el('div', { class: 'bdtable', role: 'list' }, bdHeader('Ranked'), j.quiet.map((r) => bdRowLine(r, { mixed: true })))) : null,
    j.recent.length ? el('section', { class: 'spart' }, el('h3', { text: 'Decided in the last two weeks' }), el('div', { class: 'tlist' }, j.recent.map((r) => bdWithSums(sFairRun(r), r)))) : null,
    el('div', { class: 'tacts' }, recheck)];
}

// ------------------------------------------------------------------------------------------------ players
function bdPlayers(j) {
  const search = el('input', { type: 'search', placeholder: 'A name or a tag (RM-XXXXX)', 'aria-label': 'Search players', 'data-k': 'bdq', value: BD.q,
    oninput: (e) => { BD.q = e.target.value; }, onkeydown: (e) => { if (e.key === 'Enter') loadBoards(false); } });
  const top = el('div', { class: 'ssearch' }, search, button('Search', () => loadBoards(false), 'primary'));
  if (!j) return [top, el('div', { class: 'empty spin', text: 'Reading the players…' })];
  const share = (u, n) => n ? `${Math.round((100 * u) / n)}%` : '–';
  return [bdSource(j), top,
    el('p', { class: 'bdabout', text: `${plural(j.count, 'player')}${j.q ? ` matching “${j.q}”` : ''}, the ones with runs over the line first.` }),
    j.rows.length ? el('div', { class: 'bdtable', role: 'list' },
      el('div', { class: 'bdrow hd pv' }, ['', 'Player', 'Best ranked', 'Runs', 'Over', 'Untouched', 'Versions', 'Last', 'Top sum'].map((t, i) => el('span', { class: `${i === 1 || t === 'Versions' || t === 'Last' ? '' : 'n'}${t === 'Versions' || t === 'Last' ? ' wide' : ''}`, text: t }))),
      j.rows.map((p) => el('button', { type: 'button', class: `bdrow pv${p.blocked ? ' off' : ''}`, 'aria-current': String(!!(BD.open && BD.open.kind === 'player' && BD.open.id === p.id)), onclick: () => bdGo('player', p.id) },
        el('span', { class: 'pl', text: '' }),
        el('span', { class: 'nm' }, p.name, p.tag ? el('span', { class: 'chip code', style: 'margin-left:6px', text: p.tag }) : null, p.blocked ? el('span', { class: 'chip flagbad', style: 'margin-left:6px', text: 'blocked' }) : null),
        el('span', { class: 'sc', text: fmtN(p.best) }), el('span', { class: 'n', text: fmtN(p.runs) }), el('span', { class: 'n', text: p.flagged ? String(p.flagged) : '' }),
        el('span', { class: 'n', text: share(p.untouched[0], p.untouched[1]) }),
        el('span', { class: 'v wide', text: p.versions.join(', ') }), el('span', { class: 'v wide', text: ago(p.last) }), el('span', { class: 'su' }, susChip(p.top, '')),
        el('span', { class: 'd', text: `${plural(p.runs, 'run')} · best ${fmtN(p.best)} · untouched ${share(p.untouched[0], p.untouched[1])} · ${p.versions.slice(-2).join(', ')}` }))))
      : sEmpty('No player matches', j.q ? `Nothing for “${j.q}”.` : 'No runs read yet.')];
}

// ------------------------------------------------------------------------------------------------ the tab
function renderBoards() {
  const list = $('#bdlist'), side = $('#bdside'), main = $('#bdmain');
  if (!list) return;
  const act = document.activeElement;
  const focus = act && list.contains(act) && act.dataset ? act.dataset.k : null;
  for (const b of document.querySelectorAll('[data-bv]')) b.setAttribute('aria-pressed', String(b.dataset.bv === BD.view));
  const c = $('[data-bv="suspicious"] .c');
  if (c) c.textContent = BD.head && BD.head.waiting ? String(BD.head.waiting) : '';
  $('[data-bv="suspicious"]')?.classList.toggle('hot', !!(BD.head && BD.head.waiting));
  $('#bdread').textContent = BD.head && BD.head.read ? `read ${ago(BD.head.read)}` : '';
  const keep = list.scrollTop, keepSide = side.scrollTop;
  const j = BD.data[BD.view];
  fill(list, ...[BD.view === 'boards' ? bdBoards(j) : BD.view === 'suspicious' ? bdSuspicious(j) : bdPlayers(j)].flat());
  main.classList.toggle('open', !!BD.open);
  list.classList.toggle('narrow', !!BD.open);
  side.classList.add('narrow');
  side.hidden = !BD.open;
  if (BD.open) fill(side, ...[bdSide()].flat());
  list.scrollTop = keep;
  side.scrollTop = keepSide;
  if (focus) { const f = list.querySelector(`[data-k="${focus}"]`); if (f) f.focus(); }
  syncPhone();
}

for (const b of document.querySelectorAll('[data-bv]')) b.addEventListener('click', () => bdView(b.dataset.bv));
setInterval(() => { if (!document.hidden && S.sec === 'boards' && !BD.loading) loadBoards(false); }, 60000);  // the tab open: every minute
setInterval(() => { if (!document.hidden && S.sec !== 'boards') loadBoardsHead(); }, 600000);  // elsewhere: the badge, every 10 minutes
if (/^boards(\/|$)/.test(location.hash.slice(1))) route();
else loadBoardsHead();
