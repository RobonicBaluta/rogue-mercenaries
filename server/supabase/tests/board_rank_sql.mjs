// The boards by points, one place a person (migration 20261221150000_boards_by_points.sql; 2026-12-21, the user: "the
// leaderboards should be 1 by points ... 2, it should show best run so someone can't flood the leaderboards", "to show, of
// course we keep them all") on a real Postgres, as board_pairs_sql.mjs is:
//   npm install --prefix <somewhere> @electric-sql/pglite
//   PGLITE=<somewhere>/node_modules/@electric-sql/pglite/dist/index.js node --test server/supabase/tests/board_rank_sql.mjs
// Nothing here touches the live project.
import { before, beforeEach, test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const MIGRATIONS = new URL("../migrations/", import.meta.url);
const id = (n) => `cccccccc-0000-4000-8000-${String(n).padStart(12, "0")}`;
const [TORDIK, RUSSO, PIZZA, PIZZA2, BEE1, BEE2, BEE3, DEF1, DEF2, DESK, DECK, LEON1, LEON2, LEON3, BLOCKED, ALEX1, ALEX2] =
  Array.from({ length: 17 }, (_, i) => id(i + 1));
// A day of December 2026: when a player joined, when a run was posted.
const day = (n) => `2026-12-${String(n).padStart(2, "0")}T12:00:00Z`;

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
  const people = [
    [TORDIK, "Tordik", null], [RUSSO, "Russosky", null],
    [PIZZA, "The_FallenPizza", "76561198000000001"], [PIZZA2, "the_fallenpizza", null, 10],  // linked, then a reinstall
    [BEE1, "Beenus", null], [BEE2, "Beenus", null, 5], [BEE3, "Beenus", null, 10],           // a new id each run
    [ALEX1, "Alex", null], [ALEX2, "alex", null, 5],                                         // the same name, two ids
    [DEF1, "MERCENARY_15A1", null], [DEF2, "MERCENARY_15A1", null],                      // the game's own first name
    [DESK, "On The Desk", "76561198000000002"], [DECK, "On The Deck", "76561198000000002"], // one Steam account, two names
    [LEON1, "Leon", "76561198000000003"], [LEON2, "Leon", "76561198000000004"], [LEON3, "Leon", null], // two accounts, one name
    [BLOCKED, "Tordik", null],
  ];
  for (const [player, name, steam, joined = 1] of people) {
    await q("insert into public.players (id, secret_hash, name, steam_id, blocked, created_at) values ($1, 'x', $2, $3, $4, $5)",
      [player, name, steam, player === BLOCKED, day(joined)]);
  }
});
beforeEach(() => db.exec("delete from public.runs"));

let made = 0;
async function addRun(player, over = {}) {
  const r = { total: 1000, arenas: 4, ascension: 0, players: 1, endless: true, online: false, run: `run_${++made}`, pair: null, hidden: false, at: 2, ...over };
  const receipt = { ascension: r.ascension, arenas: [{ n: 1, hits: 2 }], ...(r.pair ? { pair: r.pair } : {}) };
  await q(
    `insert into public.runs (player_id, board, day, week, run_id, character, skin, length, players, online, endless, perks,
       total, arenas_cleared, arena_count, seconds, kills, completed, version, receipt, hidden, created_at)
     values ($1, 'runs', null, '2026-12-21', $2, 'chris', 'chris_bsaa', $3, $4, $5, $6, '{}', $7, $8, $8, 600, 100, false, '0.3.9b', $9, $10, $11)`,
    [player, r.run, r.endless ? "endless" : "short", r.players, r.online, r.endless, r.total, r.arenas, JSON.stringify(receipt), r.hidden, day(r.at)],
  );
}

// The board as the game asks for it: the public key, p_by_arenas true as every version out there sends it for these boards.
async function board(view = "board_view3", args = "") {
  await db.exec("set role anon");
  try {
    return await q(`select * from public.${view}('runs', p_by_arenas => true${args})`);
  } finally {
    await db.exec("reset role");
  }
}
const brief = (rows, score = "ranked") => rows.map((r) => [Number(r.place), r.name, Number(r[score])]);

test("ranked by the points shown: more arenas no longer put a run above a higher score", async () => {
  await addRun(TORDIK, { total: 1674267, arenas: 52 });
  await addRun(RUSSO, { total: 1840607, arenas: 42, ascension: 15 });
  await addRun(PIZZA, { total: 1066442, arenas: 41 });
  const want = [[1, "Russosky", 4601518], [2, "Tordik", 1674267], [3, "The_FallenPizza", 1066442]];
  assert.deepEqual(brief(await board("board_view3")), want);
  assert.deepEqual(brief(await board("board_view2")), want);
  // The versions before Ascension show the total, and rank by it.
  await addRun(TORDIK, { total: 1900000, arenas: 10 });
  assert.deepEqual(brief(await board("board_view"), "total"),
    [[1, "Tordik", 1900000], [2, "Russosky", 1840607], [3, "The_FallenPizza", 1066442]]);
});

test("a person has one place, their best run's, under all their ids; every run stays stored", async () => {
  for (const total of [100, 900, 500]) await addRun(TORDIK, { total });
  await addRun(PIZZA, { total: 800 });
  await addRun(PIZZA2, { total: 700, at: 11 });  // the reinstall's, not linked: the same name, after the first one's last run
  await addRun(BEE1, { total: 300 });
  await addRun(BEE2, { total: 600, at: 6 });
  await addRun(BEE3, { total: 400, at: 11 });
  await addRun(DESK, { total: 200 });
  await addRun(DECK, { total: 250 });         // the same Steam account under another name
  const want = [[1, "Tordik", 900], [2, "The_FallenPizza", 800], [3, "Beenus", 600], [4, "On The Deck", 250]];
  for (const view of ["board_view3", "board_view2", "board_view"]) {
    const rows = await board(view);
    assert.deepEqual(brief(rows, "total"), want, view);
    assert.equal(Number(rows[0].entries), 4, view);
  }
  assert.equal((await q("select count(*)::int as n from public.runs"))[0].n, 10);
});

test("different people keep their places: the game's first name, and a name two Steam accounts have", async () => {
  await addRun(DEF1, { total: 900 });
  await addRun(DEF2, { total: 800 });
  await addRun(LEON1, { total: 700 });
  await addRun(LEON2, { total: 600 });
  await addRun(LEON3, { total: 500 });
  assert.equal((await board()).length, 5);
});

test("two people with one name, playing over the same time, each keep their place", async () => {
  await addRun(ALEX1, { total: 900, at: 2 });
  await addRun(ALEX2, { total: 800, at: 6 });
  assert.equal((await board()).length, 1);  // so far a reinstall: the second joined on the 5th, after the first one's last run
  await addRun(ALEX1, { total: 100, at: 7 });
  for (const view of ["board_view3", "board_view2", "board_view"]) {
    assert.deepEqual((await board(view)).map((r) => [Number(r.place), r.player, Number(r.total)]), [[1, ALEX1, 900], [2, ALEX2, 800]], view);
  }
});

test("a stranger who takes a playing player's name never takes their place, Steam or not", async () => {
  await addRun(PIZZA, { total: 4000, at: 2 });
  await addRun(PIZZA, { total: 500, at: 12 });
  await addRun(PIZZA2, { total: 9000, at: 11 });
  const rows = await board("board_view3", `, p_player => '${PIZZA}'::uuid`);
  assert.deepEqual(rows.map((r) => [r.player, Number(r.total)]), [[PIZZA2, 9000], [PIZZA, 4000]]);
});

test("a held or hidden run still says its player was playing", async () => {
  await addRun(ALEX1, { total: 900, at: 2 });
  await addRun(ALEX1, { total: 100, at: 7, hidden: true });
  await addRun(ALEX2, { total: 800, at: 6 });
  assert.equal((await board()).length, 2);
});

test("equal scores: more arenas, then the shorter time, then the same place", async () => {
  await addRun(TORDIK, { total: 1000, arenas: 5 });
  await addRun(RUSSO, { total: 1000, arenas: 9 });
  await addRun(DEF1, { total: 1000, arenas: 5 });
  assert.deepEqual((await board()).map((r) => [Number(r.place), Number(r.arenas_cleared)]), [[1, 9], [2, 5], [2, 5]]);
});

test("a blocked player's id says nothing about the others, and stays off the boards", async () => {
  await addRun(BLOCKED, { total: 9000 });
  await addRun(TORDIK, { total: 100 });
  assert.deepEqual(brief(await board()), [[1, "Tordik", 100]]);
  assert.equal((await q("select * from private.board_people()")).some((r) => r.player === BLOCKED), false);
});

test("who shares a Steam account is not the public key's to list; the service key reads it", async () => {
  const as = async (role, sql) => {
    await db.exec(`set role ${role}`);
    try {
      return await q(sql);
    } finally {
      await db.exec("reset role");
    }
  };
  for (const role of ["anon", "authenticated"]) {
    await assert.rejects(as(role, `select * from public.board_people(array['${DESK}']::uuid[])`), /permission denied/);
    await assert.rejects(as(role, "select steam_id from public.players"), /permission denied/);
  }
  const ids = [DESK, DECK, DEF1, DEF2];
  const rows = await as("service_role", `select * from public.board_people(array['${ids.join("','")}']::uuid[])`);
  assert.deepEqual(rows.map((r) => r.player).sort(), ids.sort());
  const people = new Map(rows.map((r) => [r.player, r.person]));
  assert.equal(people.get(DESK), people.get(DECK));
  assert.notEqual(people.get(DEF1), people.get(DEF2));
});

test("the asker finds their row under any of their ids, the rows around it too", async () => {
  await addRun(TORDIK, { total: 900 });
  await addRun(RUSSO, { total: 850 });
  await addRun(PIZZA, { total: 800 });
  await addRun(PIZZA2, { total: 700, at: 11 });
  await addRun(BEE1, { total: 300 });
  for (const view of ["board_view3", "board_view2", "board_view"]) {
    const rows = await board(view, `, p_player => '${PIZZA2}'::uuid, p_limit => 1, p_around => 1`);
    assert.deepEqual(rows.map((r) => [Number(r.place), r.player]), [[1, TORDIK], [2, RUSSO], [3, PIZZA2], [4, BEE1]], view);
  }
  // A player with no run asks: nobody's row is theirs.
  const none = await board("board_view3", `, p_player => '${DEF1}'::uuid, p_limit => 1`);
  assert.deepEqual(none.map((r) => r.player), [TORDIK]);
});

test("CO-OP: a pair's row shows when it is either one's best run; neither one's other runs take a place", async () => {
  const pair = async (host, guest, run, total, at = 2) => {
    await addRun(host, { run, total, at, players: 2, online: true, endless: false, pair: { host: true, partner: guest } });
    await addRun(guest, { run, total, at, players: 2, online: true, endless: false, pair: { host: false, partner: host } });
  };
  await pair(TORDIK, RUSSO, "online_1", 5000);
  await pair(RUSSO, TORDIK, "online_2", 4000);
  await addRun(TORDIK, { total: 3000, players: 2, endless: false });  // split screen, below their best
  await pair(TORDIK, BEE1, "online_3", 2000);                         // Beenus's best: it shows
  await pair(TORDIK, BEE2, "online_4", 1000, 6);                       // Beenus again, under another id: it does not
  const rows = await board("board_view3", ", p_players => 2::smallint");
  assert.deepEqual(rows.map((r) => [Number(r.place), r.player, r.partner, Number(r.ranked)]),
    [[1, TORDIK, RUSSO, 5000], [2, TORDIK, BEE1, 2000]]);
  // The guest asks from their other id: the row is theirs.
  const mine = await board("board_view3", `, p_players => 2::smallint, p_player => '${BEE2}'::uuid, p_limit => 1`);
  assert.deepEqual(mine.map((r) => [r.player, r.partner]), [[TORDIK, RUSSO], [TORDIK, BEE2]]);
});
