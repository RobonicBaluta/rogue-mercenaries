// The leaderboards on a web page: GET /boards on Rogue Launcher's server (the Online leaderboards workshop's quick pick "the
// boards on a web page", Do, 2026-12-24, https://claude.ai/artifact/6nfPgj38P1dpLfbMhnbTUn: every board, ONLINE included, for
// players without the game open). The same tabs and questions as the game's LEADERBOARDS (core/runs/leaderboard.cpp Tabs and
// ViewBody): the page asks board_view5 with the game's publishable key, the server keeps each answer a few minutes (one read of a
// board for everyone who looks), and draws plain HTML (no script: the page's CSP has none).
//
//   /boards?tab=online&period=week&length=short

export const HOST = 'https://thnvcpqrmradrzxktisc.supabase.co';
export const KEY = 'sb_publishable_Tp2ztiU1plAOgEWhaDN7zw_gYAch2Rf';  // the game's publishable key (rm/leaderboard.h kPublishableKey)
export const VIEW = '/rest/v1/rpc/board_view5';
// Only what the page shows: a row's arenas and perks are most of its bytes (the project's egress, 2026-12-21).
export const COLUMNS = 'place,entries,name,verified,character,partner,partner_name,partner_character,total,ranked,ascension,' +
    'arenas_cleared,arena_count,endless,seconds,kills,version,em,online,pair_state';
export const LIMIT = 50;
export const TTL = 5 * 60 * 1000;

// The game's tabs, in its order (Tabs(): the economy's daily, ladder lengths, endless and style are all on).
export const TABS = [
    { id: 'daily', title: 'DAILY', board: 'daily', today: true, about: "Today's daily run: the same for everyone, one try." },
    { id: 'online', title: 'ONLINE', board: 'runs', players: 2, online: true, lengths: true, about: 'Online runs for two, by score.' },
    { id: 'daily2', title: 'DAILY FOR TWO', board: 'runs', today: true, players: 2, online: true, coopDaily: true,
      about: "Today's DAILY FOR TWO: the same pair for everyone, one try a pair." },
    { id: 'short', title: 'SHORT', board: 'runs', length: 'short', players: 1, endless: false, about: 'Solo runs of 4 arenas, by score.' },
    { id: 'long', title: 'LONG', board: 'runs', length: 'long', players: 1, endless: false, about: 'Solo runs of 8 arenas, by score.' },
    { id: 'marathon', title: 'MARATHON', board: 'runs', length: 'marathon', players: 1, endless: false, about: 'Solo runs of 12 arenas, by score.' },
    { id: 'endless', title: 'ENDLESS', board: 'runs', players: 1, endless: true, about: 'Solo endless runs, by score.' },
    { id: 'split', title: 'SPLIT SCREEN', board: 'runs', players: 2, online: false, lengths: true, about: 'Split-screen runs for two, by score.' },
    { id: 'style', title: 'STYLE', board: 'style', players: 1, about: 'Style runs, by style points.' },
];
// RT's length chips on the two-player boards (LengthChips()).
export const LENGTHS = [
    { id: 'all', title: 'ALL LENGTHS' },
    { id: 'short', title: 'SHORT', length: 'short', endless: false },
    { id: 'long', title: 'LONG', length: 'long', endless: false },
    { id: 'marathon', title: 'MARATHON', length: 'marathon', endless: false },
    { id: 'endless', title: 'ENDLESS', endless: true },
];
export const PERIODS = [
    { id: 'today', title: 'TODAY' },
    { id: 'week', title: 'THIS WEEK' },
    { id: 'all', title: 'ALL TIME' },
];
const NAMES = {
    chris: 'Chris Redfield', sheva: 'Sheva Alomar', jill: 'Jill Valentine', josh: 'Josh Stone', barry: 'Barry Burton',
    rebecca: 'Rebecca Chambers', excella: 'Excella Gionne', wesker: 'Albert Wesker', leon: 'Leon S. Kennedy', ada: 'Ada Wong',
    hunk: 'HUNK', ladyhunk: 'Lady HUNK', claire: 'Claire Redfield', krauser: 'Jack Krauser', piers: 'Piers Nivans', sherry: 'Sherry Birkin',
};

/** The page asked for: a known tab, period and length, else the defaults (a day board on TODAY, the others on ALL TIME). */
export function pick(params) {
    const tab = TABS.find((t) => t.id === params.get('tab')) || TABS[1];
    const period = PERIODS.find((p) => p.id === params.get('period')) || (tab.today ? PERIODS[0] : PERIODS[2]);
    const length = (tab.lengths && LENGTHS.find((l) => l.id === params.get('length'))) || LENGTHS[0];
    return { tab, period, length };
}

/** board_view5's arguments, as the game's ViewBody asks them. `day`: today's UTC date. */
export function viewBody({ tab, period, length }, day, limit = LIMIT) {
    const j = { p_board: tab.board, p_period: period.id, p_limit: limit, p_day: day };
    if (tab.length) j.p_length = tab.length;
    if (tab.players) j.p_players = tab.players;
    if (tab.endless !== undefined) j.p_endless = tab.endless;
    if (tab.lengths && length) {
        if (length.length) j.p_length = length.length;
        if (length.endless !== undefined) j.p_endless = length.endless;
    }
    if (tab.online !== undefined) j.p_online = tab.online;
    if (tab.coopDaily) j.p_coop_day = day;
    return j;
}

const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);
export const points = (n) => Math.round(Number(n) || 0).toString().replace(/\B(?=(\d{3})+(?!\d))/g, ',');
export function clock(seconds) {  // the game's Clock: "4m 05s", "1h 02m 03s"
    const s = Math.max(0, Math.round(Number(seconds) || 0));
    const two = (n) => String(n).padStart(2, '0');
    return s >= 3600 ? `${Math.floor(s / 3600)}h ${two(Math.floor(s / 60) % 60)}m ${two(s % 60)}s` : `${Math.floor(s / 60)}m ${two(s % 60)}s`;
}
export function character(id) {
    if (!id) return '';
    return NAMES[id] || String(id).split('_').map((w) => w.charAt(0).toUpperCase() + w.slice(1)).join(' ');
}

/** A row's player cell and who played: an online pair's two, a record whose partner's has not come, one player in both seats. */
export function who(r) {
    if (r.pair_state === 'both') return { name: esc(r.name), note: 'BOTH SEATS', chars: character(r.character) };
    if (r.pair_state === 'lone') {
        return { name: esc(r.name), note: r.partner_name ? `${esc(r.partner_name)}'s record to come` : 'partner\'s record to come',
                 chars: character(r.character) };
    }
    if (r.partner && r.partner_name) {
        return { name: `${esc(r.name)} &amp; ${esc(r.partner_name)}`, note: '',
                 chars: r.partner_character ? `${character(r.character)} &amp; ${character(r.partner_character)}` : character(r.character) };
    }
    return { name: esc(r.name), note: '', chars: character(r.character) };
}

const STYLE = `*{box-sizing:border-box}body{margin:0;background:#120d0a;color:#efe6da;font:15px/1.45 "Segoe UI",system-ui,sans-serif}
main{max-width:1100px;margin:0 auto;padding:28px 18px 40px}
.kick{font:700 12px/1 "Segoe UI",sans-serif;letter-spacing:.32em;color:#c9a227;text-transform:uppercase}
h1{font:700 40px/1.05 Impact,"Arial Narrow",sans-serif;letter-spacing:.03em;margin:8px 0 18px;text-transform:uppercase}
h1 span{color:#f08a24}
nav{display:flex;flex-wrap:wrap;gap:6px;margin:0 0 10px}
nav a{padding:7px 12px;background:#1b1410;border:1px solid #3a2a1c;color:#cdbfae;text-decoration:none;font-weight:700;font-size:13px;letter-spacing:.06em;clip-path:polygon(8px 0,100% 0,calc(100% - 8px) 100%,0 100%)}
nav a.on{background:#f08a24;border-color:#f08a24;color:#120d0a}
nav.small a{padding:5px 10px;font-size:12px}nav.small a.on{background:#c9a227;border-color:#c9a227}
.about{color:#a99a88;margin:6px 0 14px}
table{width:100%;border-collapse:collapse;background:#1b1410;border:1px solid #3a2a1c}
th{font-size:11px;letter-spacing:.14em;color:#c9a227;text-align:left;padding:9px 10px;border-bottom:1px solid #3a2a1c;text-transform:uppercase}
td{padding:8px 10px;border-bottom:1px solid #2a1f16;vertical-align:top}
tr.top td.place{color:#c9a227;font-weight:700}
td.place{width:48px;font-weight:700;color:#8d7f70}td.num{text-align:right;white-space:nowrap;font-variant-numeric:tabular-nums}
.name{font-weight:700}.chars{color:#a99a88;font-size:13px}
.tag{display:inline-block;margin-left:6px;padding:1px 6px;font-size:10px;font-weight:700;letter-spacing:.08em;background:#2a3a1c;color:#a9c26a;vertical-align:1px}
.tag.rust{background:#3a1f16;color:#e08a5a}.note{color:#e08a5a;font-size:12px}
.empty{padding:28px;text-align:center;color:#a99a88}
footer{margin-top:16px;color:#8d7f70;font-size:13px}footer a{color:#f08a24}
@media (max-width:720px){.wide{display:none}h1{font-size:30px}}`;

/** The page: the tabs, the period and length, the board (`rows` null: it could not be read). */
export function render(q, rows, { day, error = '' } = {}) {
    const link = (o) => {
        const t = o.tab || q.tab, p = o.period || q.period, l = o.length || q.length;
        const s = new URLSearchParams({ tab: t.id, period: p.id });
        if (t.lengths && l && l.id !== 'all') s.set('length', l.id);
        return esc(`/boards?${s}`);
    };
    const tabs = TABS.map((t) => `<a href="${link({ tab: t, period: t.today ? PERIODS[0] : q.tab.today ? PERIODS[2] : q.period })}"${t === q.tab ? ' class="on"' : ''}>${t.title}</a>`).join('');
    const periods = PERIODS.map((p) => `<a href="${link({ period: p })}"${p === q.period ? ' class="on"' : ''}>${p.title}</a>`).join('');
    const lengths = q.tab.lengths
        ? `<nav class="small">${LENGTHS.map((l) => `<a href="${link({ length: l })}"${l === q.length ? ' class="on"' : ''}>${l.title}</a>`).join('')}</nav>` : '';
    let body;
    if (!rows) {
        body = `<div class="empty">${esc(error || 'The boards could not be read just now. Try again in a minute.')}</div>`;
    } else if (!rows.length) {
        body = `<div class="empty">${q.tab.coopDaily && q.period.id === 'today' ? "No pair has posted today's DAILY FOR TWO yet."
            : q.tab.today && q.period.id === 'today' ? "No one has posted today's daily yet." : 'No runs here yet.'}</div>`;
    } else {
        const lines = rows.map((r) => {
            const w = who(r);
            const tags = (r.em ? '<span class="tag" title="Played with Enhanced Movement">EM</span>' : '') +
                (w.note === 'BOTH SEATS' ? '<span class="tag rust" title="One player in both seats">BOTH SEATS</span>' : '') +
                (r.ascension > 0 ? `<span class="tag rust" title="Ascension ${Number(r.ascension)}">A${Number(r.ascension)}</span>` : '');
            const arenas = r.endless ? `${Number(r.arenas_cleared) || 0}` : `${Number(r.arenas_cleared) || 0}/${Number(r.arena_count) || 0}`;
            return `<tr${r.place <= 3 ? ' class="top"' : ''}><td class="place">${Number(r.place)}</td>` +
                `<td><span class="name">${w.name}</span>${tags}<div class="chars">${w.chars}</div>` +
                `${w.note && w.note !== 'BOTH SEATS' ? `<div class="note">${w.note}</div>` : ''}</td>` +
                `<td class="num">${points(r.ranked)}</td><td class="num wide">${arenas}</td><td class="num wide">${clock(r.seconds)}</td>` +
                `<td class="num wide">${points(r.kills)}</td><td class="wide">${esc(r.version)}</td></tr>`;
        }).join('');
        const entries = Number(rows[0].entries) || rows.length;
        body = `<table><thead><tr><th>#</th><th>${q.tab.players === 2 ? 'Players' : 'Player'}</th><th class="num">Score</th>` +
            `<th class="num wide">Arenas</th><th class="num wide">Time</th><th class="num wide">Kills</th><th class="wide">Version</th></tr></thead>` +
            `<tbody>${lines}</tbody></table><footer>${points(entries)} ${q.tab.players === 2 ? (entries === 1 ? 'pair' : 'pairs') : (entries === 1 ? 'player' : 'players')}` +
            ` on this board${entries > rows.length ? `, the top ${rows.length} shown` : ''}. ${q.tab.players === 2 ? "A pair's" : "A player's"} best run counts once.</footer>`;
    }
    const daySay = q.tab.today ? ` ${esc(day)} (UTC).` : '';
    return `<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">` +
        `<title>${q.tab.title} - Rogue Mercenaries leaderboards</title><style>${STYLE}</style></head><body><main>` +
        `<div class="kick">Rogue Mercenaries &middot; Resident Evil 5</div><h1>Leader<span>boards</span></h1>` +
        `<nav>${tabs}</nav><nav class="small">${periods}</nav>${lengths}<div class="about">${esc(q.tab.about)}${daySay}</div>${body}` +
        `<footer>The same boards as the game's LEADERBOARDS, read again every few minutes. ` +
        `Get the mod on <a href="https://www.nexusmods.com/residentevil5goldedition/mods/1274">Nexus Mods</a> or with <a href="/">Rogue Launcher</a>.</footer>` +
        `</main></body></html>`;
}

/** The boards as the page reads them: board_view5 through `fetchFn`, each answer kept `ttl` ms. One read of a board at a time
 *  (visitors asking meanwhile wait for it); a failed read keeps the last good answer, or none, for `retry` ms before the next
 *  try, so a slow or down database is asked once a minute, not once a visit. */
export function makeBoards({ fetchFn = fetch, ttl = TTL, retry = 60 * 1000, now = () => Date.now(), log = () => {} } = {}) {
    const kept = new Map();      // key -> {at, rows} (rows null: never read)
    const reading = new Map();   // key -> the read under way
    async function fetchRows(body) {
        const r = await fetchFn(`${HOST}${VIEW}?select=${COLUMNS}`, {
            method: 'POST',
            headers: { apikey: KEY, Authorization: `Bearer ${KEY}`, 'Content-Type': 'application/json' },
            body: JSON.stringify(body),
            signal: AbortSignal.timeout(15000),
        });
        if (!r.ok) throw new Error(`board_view5 ${r.status}`);
        const rows = await r.json();
        if (!Array.isArray(rows)) throw new Error('board_view5: not a list');
        return rows;
    }
    async function read(q, day) {
        const body = viewBody(q, day);
        const key = JSON.stringify(body);
        const k = kept.get(key);
        if (k && now() - k.at < (k.failed ? retry : ttl)) return { rows: k.rows };
        if (!reading.has(key)) {
            reading.set(key, fetchRows(body).then(
                (rows) => { kept.set(key, { at: now(), rows }); },
                (e) => { log('boards', e.message); kept.set(key, { at: now(), rows: k ? k.rows : null, failed: true }); },
            ).finally(() => {
                reading.delete(key);
                if (kept.size > 200) kept.delete(kept.keys().next().value);
            }));
        }
        await reading.get(key);
        return { rows: kept.get(key)?.rows ?? null };
    }
    return {
        async page(params) {
            const q = pick(params);
            const day = new Date(now()).toISOString().slice(0, 10);
            const { rows, error } = await read(q, day);
            return render(q, rows, { day, error });
        },
    };
}
