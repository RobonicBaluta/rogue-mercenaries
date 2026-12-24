// The CO-OP board's online pairs (migration 20261221120000_online_pairs.sql, board_view3; 2026-12-21, the "Online: the same
// run as solo" workshop's L, L1 "pair") on a real Postgres: PGlite, every migration of this folder applied in order on stub
// Supabase roles, the board read as the game reads it (the anon role, under the runs' and players' policies). Optional, as
// season_sql.mjs is:
//   npm install --prefix <somewhere> @electric-sql/pglite
//   PGLITE=<somewhere>/node_modules/@electric-sql/pglite/dist/index.js node --test server/supabase/tests/board_pairs_sql.mjs
// Nothing here touches the live project.
import { before, test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const MIGRATIONS = new URL("../migrations/", import.meta.url);
const H = "bbbbbbbb-0000-4000-8000-000000000001"; // hosts
const G = "bbbbbbbb-0000-4000-8000-000000000002"; // joins
const S = "bbbbbbbb-0000-4000-8000-000000000003"; // split screen
const X = "bbbbbbbb-0000-4000-8000-000000000004"; // someone else
const K = "bbbbbbbb-0000-4000-8000-000000000005"; // blocked
const O = "bbbbbbbb-0000-4000-8000-000000000006"; // an old build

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
      ('${H}', 'x', 'SUPER HOT', '76561198000000001', false), ('${G}', 'x', 'Grindin', null, false), ('${S}', 'x', 'Couch', null, false),
      ('${X}', 'x', 'Stranger', null, false), ('${K}', 'x', 'Blocked', null, true), ('${O}', 'x', 'Old build', null, false);
  `);
});

// A run's row as the submit function saves it; `pair` its record's ("none": an online record from before the pair).
async function addRun(player, runId, over = {}) {
  const r = { online: true, character: "chris", skin: "chris_bsaa", total: 1000, hidden: false, pair: "none", ...over };
  const receipt = { arenas: [{ n: 1, hits: 2 }], ...(r.pair === "none" ? {} : { pair: r.pair }) };
  await q(
    `insert into public.runs (player_id, board, day, week, run_id, character, skin, length, players, online, endless, perks,
       total, arenas_cleared, arena_count, seconds, kills, completed, version, receipt, hidden)
     values ($1, 'runs', null, '2026-12-21', $2, $3, $4, 'short', 2, $5, false, '{}', $6, 4, 4, 600, 100, true, '0.3.9k', $7, $8)`,
    [player, runId, r.character, r.skin, r.online, r.total, JSON.stringify(receipt), r.hidden],
  );
}

async function board(args = "") {
  await db.exec("set role anon");
  try {
    return await q(`select * from public.board_view3('runs', p_players => 2::smallint${args})`);
  } finally {
    await db.exec("reset role");
  }
}

const host = (partner) => ({ pair: { host: true, partner } });
const guest = (partner) => ({ pair: { host: false, partner } });

// Since 20261224234500_online_boards.sql (the Online leaderboards workshop, 2026-12-24) a record whose partner's has not come
// shows at once (board_online_sql.mjs): it was off the boards until then. These versions get it without its partner (they would
// draw "Chris & " for it); board_view5 names the partner.
test("an online pair is one row: the host's record, its guest beside it; the host's alone shows at once", async () => {
  await addRun(H, "online_1", { total: 50000, ...host(G) });
  const alone = await board();
  assert.deepEqual(alone.map((r) => [r.player, r.partner, r.partner_name, r.partner_character]), [[H, null, null, null]],
    "the host's record alone: on the board, as one player's row");
  await addRun(G, "online_1", { total: 50000, character: "sheva", skin: "sheva_bsaa", ...guest(H) });
  await addRun(S, "split_1", { online: false, total: 40000 });  // split screen: one player's row, as before
  const rows = await board();
  assert.equal(rows.length, 2);
  const [pair, couch] = rows;
  assert.deepEqual([Number(pair.place), Number(pair.entries), pair.player, pair.name, pair.verified, Number(pair.total)],
    [1, 2, H, "SUPER HOT", true, 50000]);
  assert.deepEqual([pair.partner, pair.partner_name, pair.partner_verified, pair.partner_character, pair.partner_skin],
    [G, "Grindin", false, "sheva", "sheva_bsaa"]);
  assert.equal(Number(pair.hits), 2);
  assert.deepEqual([couch.player, couch.partner, couch.partner_name], [S, null, null]);
  // Either player finds the pair's row as theirs.
  const mine = await board(`, p_player => '${G}'::uuid, p_limit => 1`);
  assert.deepEqual(mine.map((r) => r.player), [H]);
  // A character filter matches either player's.
  assert.equal((await board(", p_character => 'sheva'")).length, 1);
});

// Since 20261221150000_boards_by_points.sql a row is there when it is either player's best run (board_rank_sql.mjs).
test("each duo's best run counts once, whoever hosted; a player is in the row that is their partner's best", async () => {
  await addRun(G, "online_2", { total: 60000, character: "sheva", ...host(H) });
  await addRun(H, "online_2", { total: 60000, ...guest(G) });
  await addRun(H, "online_3", { total: 45000, ...host(X) });
  await addRun(X, "online_3", { total: 45000, ...guest("") });  // the guest did not know the host's id
  const rows = await board();
  assert.deepEqual(rows.map((r) => [r.player, r.partner, Number(r.total)]),
    [[G, H, 60000], [H, X, 45000], [S, null, 40000]]);
  const mine = await board(`, p_player => '${H}'::uuid, p_limit => 1`);
  assert.deepEqual(mine.map((r) => [r.player, r.partner]), [[G, H], [H, X]]);
});

test("a pair needs both records on the boards, each naming the other where it names one; else one record of it shows", async () => {
  // One record held for a look (hidden): neither shows.
  await addRun(X, "online_6", { total: 97000, ...host("") });
  await addRun(S, "online_6", { total: 97000, ...guest(""), hidden: true });
  // A blocked player's record: neither shows.
  await addRun(K, "online_7", { total: 96000, ...host("") });
  await addRun(S, "online_7", { total: 96000, ...guest(K) });
  const before = await board();
  assert.ok(!before.some((r) => ["online_6", "online_7"].includes(r.run_id)));
  // The host names G; X's guest record is not G's: no pair, the host's record shows (G named on board_view5 only).
  await addRun(H, "online_4", { total: 99000, ...host(G) });
  await addRun(X, "online_4", { total: 99000, ...guest(H) });
  // The guest names someone else: no pair, the host's record shows, nobody named.
  await addRun(S, "online_5", { total: 98000, ...host("") });
  await addRun(X, "online_5", { total: 98000, ...guest(G) });
  // Two hosts, no guest: the first to arrive.
  await addRun(X, "online_8", { total: 95000, ...host("") });
  await addRun(S, "online_8", { total: 95000, ...host("") });
  // An online record from before the pair: one player's row, as before.
  await addRun(O, "online_9", { total: 30000 });
  const rows = await board();
  assert.deepEqual(rows.map((r) => [r.run_id, r.player, r.partner]),
    [["online_4", H, null], ["online_5", S, null], ["online_8", X, null], ["online_2", G, H], ["online_9", O, null]]);
  // online_4 names G without G's record: H's best only, so G's own best (online_2, with H) keeps its row.
  // The runs' columns from the stored record.
  const cols = await q("select run_id, player_id, pair_host, pair_partner, paired from public.runs where run_id in ('online_1', 'online_9') order by id");
  assert.deepEqual(cols.map((c) => [c.run_id, c.pair_host, c.pair_partner, c.paired]),
    [["online_1", true, G, true], ["online_1", false, H, true], ["online_9", false, null, false]]);
});
