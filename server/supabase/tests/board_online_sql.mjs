// Online runs on boards of their own (migration 20261224234500_online_boards.sql, board_view5; 2026-12-24, desk
// online-leaderboards, the "Online leaderboards" workshop: ONLINE and SPLIT SCREEN apart, a record whose partner's never came
// shown at once with the partner named, one player in both seats one row, DAILY FOR TWO's own day board) on a real Postgres:
// PGlite, every migration of this folder applied in order on stub Supabase roles, the board read as the game reads it (the
// anon role). Optional, as board_pairs_sql.mjs is:
//   npm install --prefix <somewhere> @electric-sql/pglite
//   PGLITE=<somewhere>/node_modules/@electric-sql/pglite/dist/index.js node --test server/supabase/tests/board_online_sql.mjs
// Nothing here touches the live project.
import { before, test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const MIGRATIONS = new URL("../migrations/", import.meta.url);
const H = "cccccccc-0000-4000-8000-000000000001"; // hosts
const G = "cccccccc-0000-4000-8000-000000000002"; // joins
const S = "cccccccc-0000-4000-8000-000000000003"; // split screen
const D = "cccccccc-0000-4000-8000-000000000004"; // the partner whose record never came
const K = "cccccccc-0000-4000-8000-000000000005"; // blocked
const B = "cccccccc-0000-4000-8000-000000000006"; // both seats on one id
const P = "cccccccc-0000-4000-8000-000000000007"; // a PC id of the same Steam account as Q
const Q = "cccccccc-0000-4000-8000-000000000008"; // a Deck id of it
const X = "cccccccc-0000-4000-8000-000000000009"; // hosts a run nobody pairs
const Y = "cccccccc-0000-4000-8000-00000000000a"; // another host of that run

let db;
const q = async (sql, params = []) => (await db.query(sql, params)).rows;

before(async () => {
  if (!process.env.PGLITE) throw new Error("set PGLITE to PGlite's dist/index.js (see the top of this file)");
  const { PGlite } = await import(pathToFileURL(process.env.PGLITE).href);
  db = new PGlite();
  await db.exec(`
    create role anon nologin; create role authenticated nologin; create role service_role nologin bypassrls;
    create schema storage;
    create table storage.buckets (id text primary key, name text, public boolean, file_size_limit bigint, allowed_mime_types text[]);
  `);
  for (const f of readdirSync(MIGRATIONS).filter((f) => f.endsWith(".sql")).sort()) {
    await db.exec(readFileSync(new URL(f, MIGRATIONS), "utf8"));
  }
  await db.exec(`
    insert into public.players (id, secret_hash, name, steam_id, blocked) values
      ('${H}', 'x', 'Host', null, false), ('${G}', 'x', 'Guest', null, false), ('${S}', 'x', 'Couch', null, false),
      ('${D}', 'x', 'Doro', null, false), ('${K}', 'x', 'Blocked', null, true), ('${B}', 'x', 'OsoLibertoso', null, false),
      ('${P}', 'x', 'Two Ids', '76561198000000077', false), ('${Q}', 'x', 'Two Ids', '76561198000000077', false),
      ('${X}', 'x', 'Lonely', null, false), ('${Y}', 'x', 'Other', null, false);
  `);
});

// A run's row as the submit function saves it. `pair`: the record's ("none": not an online pair's record); `coop`: DAILY FOR
// TWO's day.
async function addRun(player, runId, over = {}) {
  const r = { online: true, players: 2, total: 1000, hidden: false, pair: "none", coop: undefined, character: "chris", ...over };
  const receipt = { arenas: [{ n: 1, hits: 1 }], ...(r.pair === "none" ? {} : { pair: r.pair }), ...(r.coop ? { coop_day: r.coop } : {}) };
  await q(
    `insert into public.runs (player_id, board, day, week, run_id, character, skin, length, players, online, endless, perks,
       total, arenas_cleared, arena_count, seconds, kills, completed, version, receipt, hidden)
     values ($1, 'runs', null, '2026-12-21', $2, $3, 'x_skin', 'short', $4, $5, false, '{}', $6, 4, 4, 600, 100, true, '0.4.0a', $7, $8)`,
    [player, runId, r.character, r.players, r.online, r.total, JSON.stringify(receipt), r.hidden],
  );
}

async function view(fn, args = "") {
  await db.exec("set role anon");
  try {
    return await q(`select * from public.${fn}('runs', p_players => 2::smallint${args})`);
  } finally {
    await db.exec("reset role");
  }
}
const online = (args = "") => view("board_view5", `, p_online => true${args}`);
const rowsOf = (rows) => rows.map((r) => [r.name, r.partner_name, Number(r.total), r.pair_state]);
const host = (partner) => ({ pair: { host: true, partner } });
const guest = (partner) => ({ pair: { host: false, partner } });

test("a record whose partner's has not come shows at once, its partner named; the two are one row when it comes", async () => {
  await addRun(H, "online_1", { total: 50000, ...host(G) });
  assert.deepEqual(rowsOf(await online()), [["Host", "Guest", 50000, "lone"]]);
  const [lone] = await online();
  assert.deepEqual([lone.player, lone.partner, lone.partner_character, lone.online], [H, G, null, true]);
  // The guest's record arrives: one row, both records.
  await addRun(G, "online_1", { total: 50000, character: "sheva", ...guest(H) });
  const pair = await online();
  assert.deepEqual(rowsOf(pair), [["Host", "Guest", 50000, "pair"]]);
  assert.equal(pair[0].partner_character, "sheva");
});

test("a guest's record whose host's never came shows as the guest's, the host named; one row a run", async () => {
  await addRun(K, "online_2", { total: 42000, ...host(D) });    // the host is blocked: the run stays off with them
  await addRun(D, "online_2", { total: 42000, ...guest(K) });
  await addRun(D, "online_3", { total: 41000, ...guest(X) });   // the host's record never came
  await addRun(Y, "online_4", { total: 30000, ...host("") });   // two hosts' records, no guest: one row, the first's
  await addRun(S, "online_4", { total: 30000, ...host("") });
  const rows = await online();
  assert.deepEqual(rowsOf(rows), [["Host", "Guest", 50000, "pair"], ["Doro", "Lonely", 41000, "lone"], ["Other", null, 30000, "lone"]]);
});

test("a run one of whose records is hidden or held stays off, its other record too", async () => {
  const before = (await online()).length;
  await addRun(S, "online_5", { total: 99000, ...host(G) });
  await addRun(G, "online_5", { total: 99000, ...guest(S), hidden: true });
  await addRun(S, "online_6", { total: 98000, ...host(D), hidden: true });
  assert.equal((await online()).length, before);
});

test("one player in both seats is one row with the name once", async () => {
  // The record names its own player as the partner (both PCs with one leaderboards file).
  await addRun(B, "online_7", { total: 66839, ...host(B) });
  // Two ids of one Steam account, one in each seat.
  await addRun(P, "online_8", { total: 20000, ...host(Q) });
  await addRun(Q, "online_8", { total: 20000, ...guest(P) });
  const rows = await online();
  const both = rows.filter((r) => r.pair_state === "both");
  assert.deepEqual(both.map((r) => [r.name, r.partner, r.partner_name, Number(r.total)]),
    [["OsoLibertoso", null, null, 66839], ["Two Ids", null, null, 20000]]);
  // Either of the two ids finds that row as theirs.
  const mine = await online(`, p_player => '${Q}'::uuid, p_limit => 0`);
  assert.deepEqual(mine.filter((r) => Number(r.total) === 20000).map((r) => r.player), [Q]);
});

test("ONLINE and SPLIT SCREEN apart; every run when asked for none (the versions before)", async () => {
  await addRun(S, "split_1", { online: false, total: 70000 });
  await addRun(S, "online_old", { total: 10000 });  // an online record from before the pair: online, one player's row
  const on = await online();
  const off = await view("board_view5", ", p_online => false");
  assert.deepEqual(rowsOf(off), [["Couch", null, 70000, null]]);
  assert.ok(on.every((r) => r.online === true));
  assert.ok(on.some((r) => r.name === "Couch" && Number(r.total) === 10000 && r.pair_state === null));
  const all = await view("board_view5");
  assert.ok(all.some((r) => r.name === "Couch" && Number(r.total) === 70000 && r.online === false));
  // board_view4 (0.4.0, 0.4.0a) and board_view3 (0.3.9k to 0.3.9p) get every run, the lone ones included.
  const strip = (rows) => rows.map((r) => [Number(r.place), Number(r.run), r.pair_state === "lone" ? null : r.partner]);
  assert.deepEqual(strip(await view("board_view4")), strip(all));
  assert.deepEqual(strip(await view("board_view3")), strip(all));
  // ... a lone record there without its partner (those versions would draw "Chris & " for it).
  const old = (await view("board_view4")).find((r) => r.name === "Doro" && Number(r.total) === 41000);
  assert.deepEqual([old.partner, old.partner_name, old.partner_character], [null, null, null]);
});

test("DAILY FOR TWO's day board: its own day's runs, one a player a day", async () => {
  await addRun(H, "online_d1", { total: 12000, coop: "2026-12-25", ...host(G) });
  await addRun(G, "online_d1", { total: 12000, coop: "2026-12-25", ...guest(H) });
  await addRun(X, "online_d2", { total: 15000, coop: "2026-12-25", ...host("") });
  await addRun(Y, "online_d3", { total: 9000, coop: "2026-12-24", ...host("") });
  // Its day's (TODAY with that day), as DAILY's; every co-op daily for the other periods.
  const day = await online(", p_coop_day => '2026-12-25'::date, p_period => 'today', p_day => '2026-12-25'::date");
  assert.deepEqual(rowsOf(day), [["Lonely", null, 15000, "lone"], ["Host", "Guest", 12000, "pair"]]);
  const all = await online(", p_coop_day => '2026-12-25'::date");
  assert.deepEqual(rowsOf(all), [["Lonely", null, 15000, "lone"], ["Host", "Guest", 12000, "pair"], ["Other", null, 9000, "lone"]]);
  // A second co-op daily that day from a player: refused (the submit function answers "posted already").
  await assert.rejects(addRun(H, "online_d4", { total: 13000, coop: "2026-12-25", ...host("") }), /runs_one_coop_daily/);
  // A record whose day is not a date has none.
  await addRun(Y, "online_d5", { total: 1, coop: "tomorrow", ...host("") });
  const days = await q("select run_id, coop_day from public.runs where run_id in ('online_d1', 'online_d5') order by id");
  assert.deepEqual(days.map((r) => [r.run_id, r.coop_day]), [["online_d1", "2026-12-25"], ["online_d1", "2026-12-25"], ["online_d5", null]]);
});

test("a record naming someone does not take their place; a day that is no date stops no board; one person's lone pair", async () => {
  // A record naming Named, Named's own lower run still on the board (Named is named, not credited: a record could name anyone).
  const N = "cccccccc-0000-4000-8000-00000000000b";
  await q(`insert into public.players (id, secret_hash, name, steam_id, blocked) values ('${N}', 'x', 'Named', null, false)`);
  await addRun(N, "online_n0", { total: 31000, ...host("") });
  await addRun(S, "online_n1", { total: 95000, ...host(N) });
  const rows = await online();
  assert.ok(rows.some((r) => r.name === "Couch" && r.partner_name === "Named" && Number(r.total) === 95000 && r.pair_state === "lone"));
  assert.ok(rows.some((r) => r.name === "Named" && Number(r.total) === 31000), "the named player's own best keeps its row");
  // The row naming them stays its player's when they ask.
  const named = await online(`, p_player => '${N}'::uuid, p_limit => 0`);
  assert.deepEqual(named.filter((r) => r.player === N).map((r) => Number(r.total)), [31000]);
  assert.ok(named.filter((r) => Number(r.total) === 95000).every((r) => r.player === S && r.partner === N));
  // A co-op day shaped like a date that is none ("2026-02-30"): stored, and TODAY's boards still answer.
  await addRun(X, "online_n2", { total: 3, coop: "2026-02-30", ...host("") });
  await online(", p_period => 'today', p_day => '2026-12-25'::date");
  await online(", p_coop_day => '2026-12-25'::date, p_period => 'today', p_day => '2026-12-25'::date");
  await view("board_view4", ", p_period => 'today'");
  // The two ids of one person, the second's record never came: one row, both seats.
  await addRun(P, "online_n3", { total: 25000, ...host(Q) });
  const one = (await online()).filter((r) => r.name === "Two Ids");
  assert.deepEqual(one.map((r) => [Number(r.total), r.pair_state, r.partner, r.partner_name]), [[25000, "both", null, null]]);
});
