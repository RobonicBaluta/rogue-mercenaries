// Enhanced Movement on the boards (migration 20261224100000_em_boards.sql, board_view4; 2026-12-24, desk enhanced-movement, the
// Enhanced Movement in runs workshop's "A board of their own": WITH EM / WITHOUT EM, each side ranked on its own) on a real
// Postgres: PGlite, every migration of this folder applied in order on stub Supabase roles, the board read as the game reads it
// (the anon role). Optional, as board_pairs_sql.mjs is:
//   npm install --prefix <somewhere> @electric-sql/pglite
//   PGLITE=<somewhere>/node_modules/@electric-sql/pglite/dist/index.js node --test server/supabase/tests/board_em_sql.mjs
// Nothing here touches the live project.
import { before, test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const MIGRATIONS = new URL("../migrations/", import.meta.url);
const A = "eeeeeeee-0000-4000-8000-000000000001"; // plays with EM and without
const B = "eeeeeeee-0000-4000-8000-000000000002"; // without
const C = "eeeeeeee-0000-4000-8000-000000000003"; // with
const H = "eeeeeeee-0000-4000-8000-000000000004"; // hosts online, no EM
const G = "eeeeeeee-0000-4000-8000-000000000005"; // joins, EM in the game
const O = "eeeeeeee-0000-4000-8000-000000000006"; // an old build, a record that never says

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
      ('${A}', 'x', 'Both Ways', null, false), ('${B}', 'x', 'Plain', null, false), ('${C}', 'x', 'Mover', null, false),
      ('${H}', 'x', 'Host', null, false), ('${G}', 'x', 'Guest', null, false), ('${O}', 'x', 'Old build', null, false);
  `);
});

// A run's row as the submit function saves it. `em`: the record's enhanced_movement (undefined: a record without it).
async function addRun(player, runId, over = {}) {
  const r = { board: "runs", players: 1, online: false, total: 1000, pair: null, em: undefined, ...over };
  const receipt = { arenas: [{ n: 1, hits: 0 }] };
  if (r.em !== undefined) receipt.enhanced_movement = r.em;
  if (r.pair) receipt.pair = r.pair;
  await q(
    `insert into public.runs (player_id, board, day, week, run_id, character, skin, length, players, online, endless, perks,
       total, arenas_cleared, arena_count, seconds, kills, completed, version, receipt, hidden)
     values ($1, $2, $8, '2026-12-21', $3, 'chris', 'chris_bsaa', 'short', $4, $5, false, '{}', $6, 4, 4, 600, 100, true,
       '0.3.9p', $7, false)`,
    [player, r.board, runId, r.players, r.online, r.total, JSON.stringify(receipt), r.board === "daily" ? "2026-12-24" : null],
  );
}

async function board(args = "") {
  await db.exec("set role anon");
  try {
    return await q(`select * from public.board_view4('runs', p_players => 1::smallint${args})`);
  } finally {
    await db.exec("reset role");
  }
}
const names = (rows) => rows.map((r) => [Number(r.place), r.name, Number(r.total), r.em]);

test("the record says it: runs.em from the stored record; a record without it, or with something else, is without", async () => {
  await addRun(A, "a_em", { total: 9000, em: true });
  await addRun(A, "a_plain", { total: 5000, em: false });
  await addRun(B, "b_plain", { total: 7000, em: false });
  await addRun(C, "c_em", { total: 6000, em: true });
  await addRun(O, "o_old", { total: 4000 });
  await addRun(O, "o_odd", { total: 3000, em: "yes" });
  const em = await q(`select run_id, em from public.runs where player_id in ($1, $2, $3, $4) order by run_id`, [A, B, C, O]);
  assert.deepEqual(em.map((r) => [r.run_id, r.em]),
    [["a_em", true], ["a_plain", false], ["b_plain", false], ["c_em", true], ["o_odd", false], ["o_old", false]]);
});

test("ALL is every run as board_view3 gives it; each side ranks on its own with a person's best run on that side", async () => {
  // ALL: Both Ways' best is the EM run (as board_view3, the same rows).
  assert.deepEqual(names(await board()), [[1, "Both Ways", 9000, true], [2, "Plain", 7000, false], [3, "Mover", 6000, true],
    [4, "Old build", 4000, false]]);
  await db.exec("set role anon");
  const three = await q(`select run, place from public.board_view3('runs', p_players => 1::smallint)`);
  await db.exec("reset role");
  assert.deepEqual(three.map((r) => [Number(r.run), Number(r.place)]),
    (await board()).map((r) => [Number(r.run), Number(r.place)]));
  // WITHOUT EM: Both Ways' run without it, second behind Plain; the old build's record is here.
  const without = await board(", p_em => false");
  assert.deepEqual(names(without), [[1, "Plain", 7000, false], [2, "Both Ways", 5000, false], [3, "Old build", 4000, false]]);
  assert.ok(without.every((r) => Number(r.entries) === 3));
  // WITH EM: its own first.
  assert.deepEqual(names(await board(", p_em => true")), [[1, "Both Ways", 9000, true], [2, "Mover", 6000, true]]);
  // A player's place asked on a side is that side's.
  const mine = await board(`, p_em => true, p_player => '${C}'::uuid, p_limit => 1`);
  assert.deepEqual(names(mine), [[1, "Both Ways", 9000, true], [2, "Mover", 6000, true]]);
});

test("an online pair is WITH EM when either record says so", async () => {
  await addRun(H, "online_9", { players: 2, online: true, total: 20000, em: false, pair: { host: true, partner: G } });
  await addRun(G, "online_9", { players: 2, online: true, total: 20000, em: true, pair: { host: false, partner: H } });
  await db.exec("set role anon");
  const coop = async (em) => q(`select name, partner_name, em from public.board_view4('runs', p_players => 2::smallint, p_em => ${em})`);
  try {
    assert.deepEqual((await coop("true")).map((r) => [r.name, r.partner_name, r.em]), [["Host", "Guest", true]]);
    assert.deepEqual(await coop("false"), []);
    assert.equal((await coop("null")).length, 1);
  } finally {
    await db.exec("reset role");
  }
});
