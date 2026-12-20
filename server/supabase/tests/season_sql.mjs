// The Season Shop's SQL (migrations 20261210140000_season.sql and 20261210150000_season_catalogue.sql) on a real Postgres:
// PGlite (Postgres 17 in WebAssembly), every migration of this folder applied in order on stub Supabase roles. Optional,
// because it needs PGlite, which the repo does not carry:
//   npm install --prefix <somewhere> @electric-sql/pglite
//   PGLITE=<somewhere>/node_modules/@electric-sql/pglite/dist/index.js node --test server/supabase/tests/season_sql.mjs
// (node --test server/supabase/tests/*.ts does not run it.) Nothing here touches the live project.
import { before, test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const MIGRATIONS = new URL("../migrations/", import.meta.url);
const S = "76561198000000001", X = "76561198000000002", D = "76561198000000004";
const A = "aaaaaaaa-0000-4000-8000-000000000001"; // the PC (Steam S)
const B = "aaaaaaaa-0000-4000-8000-000000000002"; // the Deck (Steam S)
const C = "aaaaaaaa-0000-4000-8000-000000000003"; // holding, links to X in the link test
const P = "aaaaaaaa-0000-4000-8000-000000000004"; // someone else (Steam D)
const E = "aaaaaaaa-0000-4000-8000-000000000005"; // holding, links to S (whose wallet has a look already)

let db;
const q = async (sql, params = []) => (await db.query(sql, params)).rows;
const one = async (sql, params = []) => (await q(sql, params))[0];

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
    insert into public.versions (version, bounty) values ('0.3.8', true);
    insert into public.players (id, secret_hash, name, steam_id, tag, updated_at) values
      ('${A}', 'x', 'Robo', '${S}', 'RM-AAAAA', '2026-12-09'),
      ('${B}', 'x', 'Robo Deck', '${S}', 'RM-BBBBB', '2026-12-10'),
      ('${C}', 'x', 'Newbie', null, 'RM-CCCCC', '2026-12-08'),
      ('${P}', 'x', 'Other', '${D}', 'RM-DDDDD', '2026-12-07'),
      ('${E}', 'x', 'Second PC', null, 'RM-EEEEE', '2026-12-06');
  `);
});

let runN = 0;
async function addRun(player, over = {}) {
  const r = {
    board: "runs", day: null, week: "2026-12-07", character: "chris", online: false, total: 1000, arenas_cleared: 1,
    created_at: new Date().toISOString(), hidden: false, ...over,
  };
  const row = await one(
    `insert into public.runs (player_id, board, day, week, run_id, character, skin, length, players, online, endless, perks,
       total, arenas_cleared, arena_count, seconds, kills, completed, version, receipt, hidden, created_at)
     values ($1, $2, $3, $4, $5, $6, 'x', 'short', 1, $7, false, '{}', $8, $9, 4, 60, 10, false, '0.3.8',
       jsonb_build_object('arenas', '[]'::jsonb), $10, $11) returning id`,
    [player, r.board, r.day, r.week, `run_${++runN}`, r.character, r.online, r.total, r.arenas_cleared, r.hidden, r.created_at],
  );
  return row.id;
}

let refN = 0;
async function pay(wallet, amount, over = {}) {
  const r = { kind: "run", status: "paid", season: 1, points: amount, player: null, run: null, created_at: null, ...over };
  return (await one(
    `insert into public.ledger (wallet, player, season, kind, amount, points, ref, run, status, created_at)
     values ($1, $2, $3, $4, $5, $6, $7, $8, $9, coalesce($10::timestamptz, now())) returning id`,
    [wallet, r.player, r.season, r.kind, amount, r.points, r.ref ?? `adjust:test-${++refN}`, r.run, r.status, r.created_at],
  )).id;
}

test("the tables: bounty off by default, tags checked, a Steam id shared by two installs, season 1 a test season", async () => {
  assert.equal((await one(`select bounty from public.versions where version = '0.3.8'`)).bounty, true);
  await db.exec(`insert into public.versions (version) values ('0.3.7e')`);
  assert.equal((await one(`select bounty from public.versions where version = '0.3.7e'`)).bounty, false);
  await assert.rejects(q(`update public.players set tag = 'RM-ILOU1' where id = '${C}'`), /check/);
  await assert.rejects(q(`update public.players set tag = 'RM-AAAAA' where id = '${C}'`), /unique|duplicate/);
  assert.equal((await one(`select count(*)::int n from public.players where steam_id = '${S}'`)).n, 2);
  const s = await one(`select id, name, year, test, ends_at = '2027-03-01T00:00:00Z' as ends, starts_at <= now() as started from public.seasons`);
  assert.deepEqual(s, { id: 1, name: "Winter", year: 2026, test: true, ends: true, started: true });
  assert.equal((await one(`select id from public.season_current()`)).id, 1);
  assert.equal((await one(`select count(*)::int n from public.catalogue`)).n, 60);
  assert.equal((await one(`select count(*)::int n from public.catalogue where hidden`)).n, 25);  // the summit's 3, achievements' 8, the Uroboros M92F, the Achievement Looks' 13
  assert.deepEqual((await one(`select grants from public.catalogue where item = 'w1-summit'`)).grants, ["w1-plate-sun", "w1-badge-crown", "w1-title-summit"]);
});

test("the catalogue migration again: never moves a season's start or test mark", async () => {
  await db.exec(`update public.seasons set starts_at = '2026-12-01T00:00:00Z' where id = 1`);
  await db.exec(readFileSync(new URL("20261211100100_season_catalogue.sql", MIGRATIONS), "utf8"));
  const s = await one(`select starts_at = '2026-12-01T00:00:00Z' as kept, test from public.seasons where id = 1`);
  assert.deepEqual(s, { kept: true, test: true });
  assert.equal((await one(`select count(*)::int n from public.season_tiers`)).n, 5);
});

test("wallets and totals: balance, earned, lifetime, held, today, today's points", async () => {
  assert.equal((await one(`select public.season_wallet_of('${A}') w`)).w, "s:" + S);
  assert.equal((await one(`select public.season_wallet_of('${C}') w`)).w, "p:" + C);
  assert.deepEqual((await q(`select public.season_wallet_players('s:${S}') id order by 1`)).map((r) => r.id), [A, B]);
  assert.deepEqual((await q(`select public.season_wallet_players('p:${C}') id`)).map((r) => r.id), [C]);
  assert.deepEqual((await q(`select public.season_wallet_players('p:${A}') id`)).map((r) => r.id), []); // linked: no holding wallet
  const w = "s:" + S;
  await pay(w, 100000);
  await pay(w, 50000, { status: "held" });
  await pay(w, 30000, { kind: "contract", points: 0 });
  await pay(w, 7000, { created_at: "2026-12-01T10:00:00Z" });
  await pay(w, -20000, { kind: "purchase", points: 0 });
  await pay(w, 5000, { status: "refused" });
  const t = await one(`select * from public.season_totals($1, 1, (now() at time zone 'utc')::date)`, [w]);
  assert.deepEqual(t, { balance: 117000, earned: 137000, lifetime: 137000, held: 50000, today: 150000, today_points: 150000 });
  const none = await one(`select * from public.season_totals($1, null)`, [w]);
  assert.equal(none.balance, 0);
  assert.equal(none.lifetime, 137000);
  const empty = await one(`select * from public.season_totals('p:${C}', 1)`);
  assert.deepEqual(empty, { balance: 0, earned: 0, lifetime: 0, held: 0, today: 0, today_points: 0 });
});

test("season_buy: no item, not on sale, owned, poor; a set gives its grants", async () => {
  const w = "s:" + S; // balance 117,000 from the test before
  const buy = async (item) => (await one(`select public.season_buy($1, $2, $3, 1) r`, [w, A, item])).r;
  assert.equal((await buy("w1-nope")).code, "no_item");
  assert.equal((await buy("w1-plate-sun")).code, "not_on_sale");
  assert.deepEqual(await buy("w1-badge-wolf"), { code: "poor", balance: 117000 });
  await pay(w, 15000000, { kind: "adjust", points: 0 });
  assert.deepEqual(await buy("w1-badge-wolf"), { code: "ok", balance: 14517000 }); // 600,000 (the steep ladder)
  assert.equal((await buy("w1-badge-wolf")).code, "owned");
  assert.deepEqual(await buy("w1-summit"), { code: "poor", balance: 14517000 });
  await pay(w, 85550000, { kind: "adjust", points: 0 });
  assert.deepEqual(await buy("w1-summit"), { code: "ok", balance: 67000 }); // 100,000,000
  const owned = await q(`select item, via from public.owned where wallet = $1 order by item`, [w]);
  assert.deepEqual(owned, [
    { item: "w1-badge-crown", via: "set" }, { item: "w1-badge-wolf", via: "buy" }, { item: "w1-plate-sun", via: "set" },
    { item: "w1-summit", via: "buy" }, { item: "w1-title-summit", via: "set" },
  ]);
  assert.equal((await one(`select amount, note from public.ledger where ref = $1`, [`buy:${w}:w1-summit`])).amount, -100000000);
  await db.exec(`update public.catalogue set season = 1 where item = 'w1-badge-star'`);
  assert.equal((await one(`select public.season_buy($1, $2, 'w1-badge-star', 2) r`, [w, A])).r.code, "not_on_sale"); // another season's
});

test("season_gift: to another wallet; set, self, owned, the day's limit, poor", async () => {
  const from = "s:" + S, to = "s:" + D;
  await pay(from, 3000000, { kind: "adjust", points: 0 });
  const g = async (item, target = to) => (await one(`select public.season_gift($1, $2, $3, $4, 1, 3) r`, [from, A, target, item])).r;
  assert.equal((await g("w1-summit")).code, "set");
  assert.equal((await g("w1-badge-star", from)).code, "self");
  assert.equal((await g("w1-plate-sun")).code, "not_on_sale");
  assert.equal((await g("w1-badge-star")).code, "ok");
  assert.equal((await g("w1-badge-star")).code, "owned");
  assert.equal((await g("w1-badge-flag")).code, "ok");
  assert.equal((await g("w1-badge-reaper")).code, "ok");
  assert.equal((await g("w1-colour-ice")).code, "limit");
  const row = await one(`select wallet, item, via, from_wallet from public.owned where wallet = $1 and item = 'w1-badge-star'`, [to]);
  assert.deepEqual(row, { wallet: to, item: "w1-badge-star", via: "gift", from_wallet: from });
  assert.equal((await one(`select count(*)::int n from public.ledger where ref like 'gift:%'`)).n, 3);
  const poor = await one(`select public.season_gift('p:${C}', '${C}', $1, 'w1-plate-night', 1, 3) r`, [to]);
  assert.equal(poor.r.code, "poor");
});

test("season_link: the holding wallet's rows, items, look and payments move; a contract is not paid twice", async () => {
  const hold = "p:" + C, steam = "s:" + X;
  const run = await addRun(C);
  await pay(hold, 4000, { ref: `run:${run}`, run, player: C });
  await pay(hold, 500000, { kind: "contract", points: 0, ref: `contract:2026-W50:3:${hold}` });
  await pay(hold, 500000, { kind: "contract", points: 0, ref: `contract:2026-W50:1:${hold}` });
  await pay(steam, 500000, { kind: "contract", points: 0, ref: `contract:2026-W50:1:${steam}` }); // both met slot 1
  await db.exec(`
    insert into public.owned (wallet, item, season, via, from_wallet) values ('${hold}', 'w1-colour-ice', 1, 'gift', 's:${S}');
    insert into public.looks (wallet, colour) values ('${hold}', 'w1-colour-ice');
    insert into public.payments (id, at, amount, status, wallet, tag) values ('kofi-1', now(), 5, 'assigned', '${hold}', 'RM-CCCCC');
    insert into public.link_codes (code, player_id, expires_at) values ('ABCD2345', '${C}', now() + interval '5 minutes');
  `);
  const r = (await one(`select public.season_link('${C}', '${X}') r`)).r;
  assert.deepEqual(r, { code: "ok", wallet: steam, moved: 3 });
  assert.equal((await one(`select steam_id from public.players where id = '${C}'`)).steam_id, X);
  assert.equal((await one(`select count(*)::int n from public.ledger where wallet = '${hold}'`)).n, 0);
  const refs = (await q(`select ref from public.ledger where wallet = $1 and kind = 'contract' order by ref`, [steam])).map((x) => x.ref);
  assert.deepEqual(refs, [`contract:2026-W50:1:${hold}`, `contract:2026-W50:1:${steam}`, `contract:2026-W50:3:${steam}`]);
  assert.equal((await one(`select wallet from public.owned where item = 'w1-colour-ice' and from_wallet = 's:${S}'`)).wallet, steam);
  assert.equal((await one(`select colour from public.looks where wallet = $1`, [steam])).colour, "w1-colour-ice");
  assert.equal((await one(`select wallet from public.payments where id = 'kofi-1'`)).wallet, steam);
  assert.equal((await one(`select count(*)::int n from public.link_codes where player_id = '${C}'`)).n, 0);
  assert.equal((await one(`select public.season_link('${C}', '${X}') r`)).r.code, "ok"); // again: nothing to move
  assert.equal((await one(`select public.season_link('${C}', '${D}') r`)).r.code, "other");
  assert.equal((await one(`select public.season_link('${C}', '123') r`)).r.code, "bad_steam");
});

test("season_link: a look already on the Steam wallet wins; an item both own stays the Steam wallet's", async () => {
  const hold = "p:" + E, steam = "s:" + S;
  await db.exec(`
    insert into public.looks (wallet, badge) values ('${steam}', 'w1-badge-wolf') on conflict (wallet) do update set badge = 'w1-badge-wolf';
    insert into public.looks (wallet, badge) values ('${hold}', 'w1-badge-flag');
    insert into public.owned (wallet, item, season, via, from_wallet) values ('${hold}', 'w1-badge-wolf', 1, 'gift', 's:${D}');
    insert into public.owned (wallet, item, season, via, from_wallet) values ('${hold}', 'w1-badge-flag', 1, 'gift', 's:${D}');
  `);
  assert.equal((await one(`select public.season_link('${E}', '${S}') r`)).r.code, "ok");
  assert.equal((await one(`select badge from public.looks where wallet = $1`, [steam])).badge, "w1-badge-wolf");
  assert.equal((await one(`select count(*)::int n from public.looks where wallet = $1`, [hold])).n, 0);
  assert.equal((await one(`select via from public.owned where wallet = $1 and item = 'w1-badge-wolf'`, [steam])).via, "buy");
  assert.equal((await one(`select via from public.owned where wallet = $1 and item = 'w1-badge-flag'`, [steam])).via, "gift");
  assert.deepEqual((await q(`select public.season_wallet_players('s:${S}') id order by 1`)).map((r) => r.id), [A, B, E]);
});

test("public reads as anon: looks (wiped as none), board, profile, supporters; nothing else", async () => {
  const w = "s:" + S;
  await pay("s:" + D, 1000); // P's wallet earns a little: it is on the board, far down
  await db.exec(`
    update public.looks set plate = 'w1-plate-sun', title = 'w1-title-bane' where wallet = '${w}';
    insert into public.payments (id, at, amount, status, wallet, public) values ('kofi-2', now(), 12, 'assigned', '${w}', true);
    insert into public.payments (id, at, amount, status, wallet, public) values ('kofi-3', now(), 30, 'refunded', 's:${D}', true);
    insert into public.payments (id, at, amount, status, wallet, public) values ('kofi-4', now(), 6, 'assigned', 's:${D}', true);
    insert into public.payments (id, at, amount, status, wallet, public) values ('kofi-5', now(), 50, 'assigned', 's:${X}', false);
  `);
  await db.exec(`set role anon`);
  try {
    const looks = await q(`select * from public.season_looks(array['${A}', '${C}', '${P}']::uuid[]) order by player`);
    assert.equal(looks.length, 3);
    const a = looks.find((l) => l.player === A);
    assert.deepEqual([a.plate, a.title, a.badge, a.tier], ["w1-plate-sun", null, "w1-badge-wolf", "silver"]); // bane is not owned
    assert.deepEqual([a.seasons, a.summits], [[1], [1]]);
    assert.equal(looks.find((l) => l.player === P).tier, "bronze"); // the refund does not count
    assert.equal(looks.find((l) => l.player === C).tier, "diamond");
    const board = await q(`select * from public.season_board('season', '${P}', 1)`);
    assert.equal(board[0].place, 1);
    assert.equal(board[0].player, E); // the wallet's most recently updated row (linking E updated it)
    assert.equal(board[0].name, "Second PC");
    assert.equal(board.length, 2);
    assert.deepEqual([board[1].player, board[1].amount, board[1].mine, board[0].mine], [P, 1000, true, false]);
    assert.ok(board[1].place > 1);
    const life = await q(`select * from public.season_board('lifetime', null, 100)`);
    assert.ok(life.every((r, i) => i === 0 || life[i - 1].amount >= r.amount));
    const prof = await one(`select * from public.season_profile('${A}')`);
    assert.equal(prof.name, "Robo");
    assert.equal(prof.tag_shown, false);
    assert.equal(prof.tier, "silver");
    assert.deepEqual(prof.seasons, [{ id: 1, name: "Winter", year: 2026, earned: Number(prof.earned), summit: true }]);
    const sup = await q(`select * from public.season_supporters()`);
    assert.deepEqual(sup, [{ name: "Second PC", tier: "silver" }, { name: "Other", tier: "bronze" }]); // X's payment is private
    await assert.rejects(q(`select * from public.ledger`), /permission denied/);
    await assert.rejects(q(`select tag from public.players`), /permission denied/);
    await assert.rejects(q(`select * from public.catalogue`), /permission denied/);
    await assert.rejects(q(`select public.season_buy('s:${S}', '${A}', 'w1-badge-flag', 1)`), /permission denied/);
    await assert.rejects(q(`select * from public.season_totals('s:${S}', 1)`), /permission denied/);
    await assert.rejects(q(`select public.season_start(1, now())`), /permission denied/);
  } finally {
    await db.exec(`reset role`);
  }
});

test("the desk's reads: the held queue with its run, players by name or tag, supporters, Discord tiers", async () => {
  const run = await addRun(P, { total: 1200000 });
  await pay("s:" + D, 1200000, { status: "held", ref: `run:${run}`, run, player: P });
  const queue = await q(`select * from public.season_desk_queue()`);
  const held = queue.find((r) => r.id && r.player === P);
  assert.deepEqual([held.name, held.board, held.total, held.character, held.version], ["Other", "runs", 1200000, "chris", "0.3.8"]);
  const byName = await q(`select * from public.season_desk_players('robo')`);
  assert.equal(byName.length, 1);
  assert.deepEqual([byName[0].wallet, byName[0].steam_id, byName[0].tier], ["s:" + S, S, "silver"]);
  assert.deepEqual(byName[0].names, ["Second PC", "Robo Deck", "Robo"]);
  const byTag = await q(`select * from public.season_desk_players('rm-dddd')`);
  assert.equal(byTag[0].wallet, "s:" + D);
  assert.equal((await q(`select * from public.season_desk_players('%')`)).length, 0); // a wildcard is a character
  await db.exec(`insert into public.discord_links (tag, discord_user) values ('RM-DDDDD', '123456789012345678')`);
  const sup = await q(`select * from public.season_desk_supporters()`);
  assert.deepEqual(sup.map((r) => [r.wallet, r.tier]), [["s:" + X, "diamond"], ["s:" + S, "silver"], ["s:" + D, "bronze"]]);
  assert.equal(sup.find((r) => r.wallet === "s:" + D).discord_user, "123456789012345678");
  assert.deepEqual(await q(`select * from public.season_discord_tiers()`), [{ discord_user: "123456789012345678", tier: "bronze" }]);
});

test("season_wipe and its undo: rows, items and runs of the season, and only the runs it hid", async () => {
  const w = "s:" + D;
  const shown = await addRun(P);
  const hiddenBefore = await addRun(P, { hidden: true });
  const n = (await one(`select public.season_wipe($1, false) n`, [w])).n;
  assert.ok(n >= 1);
  assert.equal((await one(`select count(*)::int n from public.ledger where wallet = $1 and status <> 'wiped'`, [w])).n, 0);
  assert.deepEqual(await q(`select was from public.ledger where wallet = $1 order by was`, [w]), [{ was: "held" }, { was: "paid" }]);
  assert.equal((await one(`select bool_and(wiped) b from public.owned where wallet = $1`, [w])).b, true);
  assert.equal((await one(`select hidden from public.runs where id = $1`, [shown])).hidden, true);
  const looks = await one(`select badge from public.season_looks(array['${P}']::uuid[])`);
  assert.equal(looks.badge, null);
  assert.equal((await one(`select public.season_wipe($1, true) n`, [w])).n, n);
  assert.deepEqual(await q(`select status, was from public.ledger where wallet = $1 order by status`, [w]),
    [{ status: "held", was: null }, { status: "paid", was: null }]);
  assert.equal((await one(`select hidden from public.runs where id = $1`, [shown])).hidden, false);
  assert.equal((await one(`select hidden from public.runs where id = $1`, [hiddenBefore])).hidden, true);
  assert.equal((await one(`select count(*)::int n from public.wiped_runs`)).n, 0);
});

test("the rework (20261211100000): finishes per gun shown when owned, the drops answer soon, earned items, the link", async () => {
  const w = "s:" + S;
  // A finish has its gun and look; nothing else has them.
  await assert.rejects(q(`insert into public.catalogue (item, season, kind, name, price) values ('w1-fin-x', 1, 'finish', 'X', 5)`), /check/);
  await assert.rejects(
    q(`insert into public.catalogue (item, season, kind, name, price, gun, finish) values ('w1-x', 1, 'badge', 'X', 5, 'm92f', 'gold')`),
    /check/,
  );
  // The second drop answers soon until 1 February (buying and giving), then it is on sale; the first drop is.
  await pay(w, 45000000, { kind: "adjust", points: 0 });
  const buy = async (item) => (await one(`select public.season_buy($1, $2, $3, 1) r`, [w, A, item])).r;
  const soon = await buy("w1-fin-ak74-gold");
  assert.equal(soon.code, "soon");
  assert.equal(soon.from.slice(0, 10), "2027-02-01");
  assert.equal((await one(`select public.season_gift($1, $2, $3, 'w1-fin-ak74-chrome', 1, 99) r`, [w, A, "s:" + D])).r.code, "soon");
  await db.exec(`update public.catalogue set available_from = now() - interval '1 minute' where item = 'w1-fin-ak74-gold'`);
  assert.equal((await buy("w1-fin-ak74-gold")).code, "ok");
  assert.equal((await buy("w1-fin-m92f-chrome")).code, "ok");
  assert.equal((await one(`select amount from public.ledger where ref = $1`, [`buy:${w}:w1-fin-ak74-gold`])).amount, -32000000);
  // Earned only: never sold, a run gives it (via earned).
  assert.equal((await buy("w1-fin-m92f-uroboros")).code, "not_on_sale");
  await db.exec(`insert into public.owned (wallet, item, season, via) values ('${w}', 'w1-fin-m92f-uroboros', 1, 'earned')`);
  // Worn per gun; season_looks (anon) shows the owned ones only.
  await db.exec(`update public.looks set finishes = '{"m92f": "w1-fin-m92f-chrome", "ak74": "w1-fin-ak74-gold", "knife": "w1-fin-knife-gold"}'
                 where wallet = '${w}'`);
  await db.exec(`set role anon`);
  try {
    const a = await one(`select finishes from public.season_looks(array['${A}']::uuid[])`);
    assert.deepEqual(a.finishes, { m92f: "w1-fin-m92f-chrome", ak74: "w1-fin-ak74-gold" });
    assert.deepEqual((await one(`select finishes from public.season_looks(array['${P}']::uuid[])`)).finishes, {});
    await assert.rejects(q(`select public.season_clear(1)`), /permission denied/);
  } finally {
    await db.exec(`reset role`);
  }
  // The link moves a holding wallet's finishes with its look.
  const F = "aaaaaaaa-0000-4000-8000-000000000016", Y = "76561198000000016";
  await db.exec(`
    insert into public.players (id, secret_hash, name, steam_id, tag) values ('${F}', 'x', 'Third', null, 'RM-GGGGG');
    insert into public.owned (wallet, item, season, via, from_wallet) values ('p:${F}', 'w1-fin-knife-arctic', 1, 'gift', '${w}');
    insert into public.looks (wallet, finishes) values ('p:${F}', '{"knife": "w1-fin-knife-arctic"}');
  `);
  assert.equal((await one(`select public.season_link('${F}', '${Y}') r`)).r.code, "ok");
  assert.deepEqual((await one(`select finishes from public.looks where wallet = 's:${Y}'`)).finishes, { knife: "w1-fin-knife-arctic" });
  // No reset of the test season (the user, 2026-12-12: "do not make anyone go back to 0"): only season_start clears.
  assert.equal((await one(`select to_regprocedure('public.season_restart_test(integer)') f`)).f, null);
});

test("season_start: clears the test season's rows, items and looks of its items, then starts it; never twice", async () => {
  await db.exec(`insert into public.looks (wallet, plate, colour) values ('s:${D}', 'w1-plate-night', 'not-a-season-item') on conflict (wallet) do update set plate = excluded.plate, colour = excluded.colour`);
  const r = (await one(`select public.season_start(1, '2026-12-20T00:00:00Z') r`)).r;
  assert.ok(r.ledger_deleted > 0 && r.owned_deleted > 0);
  assert.equal((await one(`select count(*)::int n from public.ledger where season = 1`)).n, 0);
  assert.equal((await one(`select count(*)::int n from public.owned`)).n, 0);
  const look = await one(`select plate, colour from public.looks where wallet = 's:${D}'`);
  assert.deepEqual(look, { plate: null, colour: "not-a-season-item" });
  // The finishes worn in the rework's test came off with their items.
  assert.equal((await one(`select count(*)::int n from public.looks where finishes <> '{}'::jsonb`)).n, 0);
  const s = await one(`select test, starts_at = '2026-12-20T00:00:00Z' as moved from public.seasons where id = 1`);
  assert.deepEqual(s, { test: false, moved: true });
  // season_current() answers it from its start on the 20th to its end (2027-03-01), whatever day the test runs.
  const running = Date.parse("2026-12-20T00:00:00Z") <= Date.now() && Date.now() < Date.parse("2027-03-01T00:00:00Z");
  assert.equal((await q(`select * from public.season_current()`)).length, running ? 1 : 0);
  await assert.rejects(q(`select public.season_start(1, now())`), /not a test season/);
  await assert.rejects(q(`select public.season_start(9, now())`), /no season/);
  // The catalogue migration again keeps the start and the cleared test mark.
  await db.exec(readFileSync(new URL("20261211100100_season_catalogue.sql", MIGRATIONS), "utf8"));
  assert.deepEqual(await one(`select test, starts_at = '2026-12-20T00:00:00Z' as moved from public.seasons where id = 1`), { test: false, moved: true });
});

test("achievements (20261210160000): event BOUNTY and achievement looks allowed; rarity; the ACHIEVEMENTS board (server-checked only) as anon", async () => {
  const ws = "s:" + S, wd = "s:" + D;
  await db.exec(`
    insert into public.ledger (wallet, season, kind, amount, ref, status, note) values ('${ws}', 1, 'event', 150000, 'event:ev-kills:${ws}', 'paid', 'winter-2026');
    insert into public.owned (wallet, item, season, via) values ('${ws}', 'ach-title-champ', 1, 'achievement'), ('${ws}', 'w26-title-winter', 1, 'event');
    insert into public.ach_claims (wallet, id, tier, points) values ('${ws}', 'car-kills', 3, 45), ('${wd}', 'car-kills', 1, 10), ('${wd}', 'feat-chain', 1, 25);
    insert into public.ach_earned (wallet, id, times, points) values ('${ws}', 'lad-champ', 2, 100), ('${wd}', 'lad-ten', 1, 25);
  `);
  await assert.rejects(q(`insert into public.ledger (wallet, season, kind, amount, ref, status) values ('${ws}', 1, 'gift', 1, 'x:1', 'paid')`), /check/);
  await assert.rejects(q(`insert into public.owned (wallet, item, season, via) values ('${wd}', 'ach-title-one', 1, 'found')`), /check/);
  await assert.rejects(q(`insert into public.ach_claims (wallet, id, tier, points) values ('${ws}', 'car-kills', 4, 95)`), /duplicate|unique/);
  const rarity = await q(`select id, n::int n, players::int players from public.ach_rarity() order by id`);
  assert.deepEqual(rarity, [
    { id: "car-kills", n: 2, players: 2 }, { id: "feat-chain", n: 1, players: 2 }, { id: "lad-champ", n: 1, players: 2 },
    { id: "lad-ten", n: 1, players: 2 },
  ]);
  await db.exec(`set role anon`);
  try {
    const board = await q(`select place, player, amount::int amount, mine from public.season_board('achievements', '${P}', 10)`);
    // The server-checked points alone: the PC's claims (45, and 10 + 25) never reach the board or the card others see.
    assert.deepEqual(board.map((r) => [r.place, r.amount, r.mine]), [[1, 100, false], [2, 25, true]]);
    assert.equal(board[1].player, P);
    assert.equal(Number((await one(`select points from public.season_profile('${A}')`)).points), 100);
    assert.equal(Number((await one(`select points from public.season_profile('${C}')`)).points), 0);
    await assert.rejects(q(`select * from public.ach_claims`), /permission denied/);
    await assert.rejects(q(`select * from public.ach_earned`), /permission denied/);
    await assert.rejects(q(`select * from public.ach_rarity()`), /permission denied/);
  } finally {
    await db.exec(`reset role`);
  }
  // The season kinds never count points, the achievements kind never BOUNTY.
  const life = await q(`select amount::int amount from public.season_board('lifetime', null, 100)`);
  assert.ok(!life.some((r) => r.amount === 100 || r.amount === 25));

  // A Steam link moves the holding wallet's achievements: claims at the higher tier, awards once, the times again.
  const F = "aaaaaaaa-0000-4000-8000-000000000009", Y = "76561198000000009";
  const wf = "p:" + F, wy = "s:" + Y;
  await db.exec(`
    insert into public.players (id, secret_hash, name, steam_id, tag, updated_at) values ('${F}', 'x', 'Linker', null, 'RM-FFFFF', '2026-12-10');
    insert into public.ach_claims (wallet, id, tier, points) values ('${wf}', 'car-kills', 2, 20);
    insert into public.ach_awards (wallet, id, ref) values ('${wf}', 'lad-champ', '2026-12-01'), ('${wf}', 'lad-champ', '2026-12-02');
    insert into public.ach_earned (wallet, id, times, points) values ('${wf}', 'lad-champ', 2, 100);
    insert into public.ach_day_top (day, wallet) values ('2026-12-01', '${wf}');
    insert into public.event_done (wallet, mission) values ('${wf}', 'ev-kills');
  `);
  assert.equal((await one(`select public.season_link('${F}', '${Y}') r`)).r.code, "ok");
  for (const table of ["ach_claims", "ach_awards", "ach_earned", "ach_day_top", "event_done"]) {
    assert.equal(Number((await one(`select count(*) n from public.${table} where wallet = '${wf}'`)).n), 0, table);
  }
  assert.deepEqual(await one(`select tier, points from public.ach_claims where wallet = '${wy}'`), { tier: 2, points: 20 });
  assert.equal(Number((await one(`select times from public.ach_earned where wallet = '${wy}' and id = 'lad-champ'`)).times), 2);
  assert.equal(Number((await one(`select count(*) n from public.ach_awards where wallet = '${wy}'`)).n), 2);
  assert.equal(Number((await one(`select count(*) n from public.event_done where wallet = '${wy}' and mission = 'ev-kills'`)).n), 1);
  // The first season's start clears its test time's achievements with its items; the claims and the worked-out days stay.
  await db.exec(`
    insert into public.ach_checked (what) values ('day:2026-12-09');
    update public.seasons set test = true where id = 1;
  `);
  const started = (await one(`select public.season_start(1, '2026-12-20T00:00:00Z') r`)).r;
  assert.ok(Number(started.achievements_deleted) >= 2);
  for (const table of ["ach_awards", "ach_earned", "ach_day_top", "event_done"]) {
    assert.equal(Number((await one(`select count(*) n from public.${table}`)).n), 0, table);
  }
  assert.ok(Number((await one(`select count(*) n from public.ach_claims`)).n) > 0);
  assert.equal(Number((await one(`select count(*) n from public.ach_checked`)).n), 1);
});

// The live rollout (2026-12-12): the server had every migration before 20261210160000 and the testers' BOUNTY, items and
// looks; the achievements, the rework and the new catalogue go on top and nobody's balance, item or look changes (the
// user: "roll it out but do not make anyone go back to 0"). Its own database, as the live one was.
test("the rollout on the live season: the three new migrations keep every balance, item, look and the season's start", async () => {
  const ROLLOUT = ["20261210160000_achievements.sql", "20261211100000_season_rework.sql", "20261211100100_season_catalogue.sql"];
  const { PGlite } = await import(pathToFileURL(process.env.PGLITE).href);
  const live = new PGlite();
  const lq = async (sql, params = []) => (await live.query(sql, params)).rows;
  const run = async (f) => live.exec(readFileSync(new URL(f, MIGRATIONS), "utf8"));
  try {
    await live.exec(`
      create role anon nologin; create role authenticated nologin; create role service_role nologin bypassrls;
      create schema storage;
      create table storage.buckets (id text primary key, name text, public boolean, file_size_limit bigint, allowed_mime_types text[]);
    `);
    const files = readdirSync(MIGRATIONS).filter((f) => f.endsWith(".sql")).sort();
    for (const f of ROLLOUT) assert.ok(files.includes(f), f);
    for (const f of files.filter((f) => f < ROLLOUT[0])) await run(f);
    // Wallets as the live server has them: Steam wallets and a holding one, runs, a purchase, items and looks.
    const wallets = ["s:76561198000000101", "s:76561198000000102", "p:aaaaaaaa-0000-4000-8000-000000000101"];
    let n = 0;
    const credit = (wallet, kind, amount) => lq(
      `insert into public.ledger (wallet, season, kind, amount, points, ref, status) values ($1, 1, $2, $3, $4, $5, 'paid')`,
      [wallet, kind, amount, Math.max(amount, 0), `rollout:${++n}`],
    );
    await credit(wallets[0], "run", 5239403);
    await credit(wallets[0], "daily_bonus", 250000);
    await credit(wallets[0], "purchase", -400000);
    await credit(wallets[1], "run", 858376);
    await credit(wallets[1], "contract", 100000);
    await credit(wallets[2], "run", 560063);
    await live.exec(`
      insert into public.owned (wallet, item, season, via) values
        ('${wallets[0]}', 'w1-badge-star', 1, 'buy'), ('${wallets[0]}', 'w1-plate-night', 1, 'buy'),
        ('${wallets[1]}', 'w1-colour-ice', 1, 'gift');
      insert into public.looks (wallet, plate, badge) values ('${wallets[0]}', 'w1-plate-night', 'w1-badge-star');
      insert into public.looks (wallet, colour) values ('${wallets[1]}', 'w1-colour-ice');
    `);
    const state = async () => ({
      totals: await lq(
        `select w.wallet, t.balance, t.earned, t.lifetime from unnest($1::text[]) w(wallet)
         cross join lateral public.season_totals(w.wallet, 1) t order by 1`,
        [wallets],
      ),
      ledger: await lq(`select wallet, season, kind, amount, points, ref, status from public.ledger order by id`),
      owned: await lq(`select wallet, item, season, via, wiped from public.owned order by wallet, item`),
      looks: await lq(`select wallet, plate, title, badge, colour from public.looks order by wallet`),
      season: await lq(`select id, starts_at::text s, ends_at::text e, test from public.seasons order by id`),
    });
    const before = await state();
    assert.equal(before.totals.find((t) => t.wallet === wallets[0]).balance, 5089403);
    for (const f of ROLLOUT) await run(f);
    assert.deepEqual(await state(), before);
    assert.deepEqual(await lq(`select wallet, finishes from public.looks order by wallet`), before.looks.map((l) => ({ wallet: l.wallet, finishes: {} })));
    // The new catalogue went in: the steep prices on the old items, the finishes with their guns, February's drop.
    assert.equal((await lq(`select price from public.catalogue where item = 'w1-badge-star'`))[0].price, 600000);
    assert.equal(Number((await lq(`select count(*) n from public.catalogue`))[0].n), 60);
    const ak = (await lq(`select gun, finish, available_from::date::text d from public.catalogue where item = 'w1-fin-ak74-gold'`))[0];
    assert.deepEqual(ak, { gun: "ak74", finish: "gold", d: "2027-02-01" });
    assert.equal((await lq(`select to_regprocedure('public.season_restart_test(integer)') f`))[0].f, null);
  } finally {
    await live.close();
  }
});

test("the WARDROBE on the boards (20261214120000): the PC's looks over the season's, slot by slot; moved by the link; again is a no-op", async () => {
  const w = "s:" + S;
  const F = "aaaaaaaa-0000-4000-8000-000000000026", Y = "76561198000000026";
  await db.exec(`
    insert into public.owned (wallet, item, season, via) values ('${w}', 'w1-plate-sun', 1, 'buy'), ('${w}', 'w1-badge-wolf', 1, 'buy')
      on conflict (wallet, item) do update set wiped = false;
    update public.looks set plate = 'w1-plate-sun', badge = 'w1-badge-wolf',
      pc = '{"title": "ach-car-kills-title", "plate": "ach-feat-perfect-banner", "colour": 7}'::jsonb where wallet = '${w}';
    insert into public.players (id, secret_hash, name, steam_id, tag, updated_at) values ('${F}', 'x', 'Third PC', null, 'RM-WWWWW', '2026-12-05');
    insert into public.looks (wallet, pc) values ('p:${F}', '{"badge": "ach-mas-chris-emblem"}');
  `);
  const shown = async () => {
    await db.exec(`set role anon`);
    try {
      return await one(`select plate, title, badge, colour from public.season_looks(array['${A}']::uuid[])`);
    } finally {
      await db.exec(`reset role`);
    }
  };
  // The PC's title and banner over the season's plate; the season's badge where the PC wears none; a number is no look.
  assert.deepEqual(await shown(), { plate: "ach-feat-perfect-banner", title: "ach-car-kills-title", badge: "w1-badge-wolf", colour: null });
  await db.exec(`update public.looks set pc = '{"plate": "BAD ID"}' where wallet = '${w}'`);
  assert.equal((await shown()).plate, "w1-plate-sun"); // a bad id: the season's shows
  await db.exec(`update public.looks set pc = '{}' where wallet = '${w}'`);
  assert.deepEqual(await shown(), { plate: "w1-plate-sun", title: null, badge: "w1-badge-wolf", colour: null }); // as before
  // The link moves them with the rest of the look.
  assert.equal((await one(`select public.season_link('${F}', '${Y}') r`)).r.code, "ok");
  assert.deepEqual((await one(`select pc from public.looks where wallet = 's:${Y}'`)).pc, { badge: "ach-mas-chris-emblem" });
  await db.exec(`set role anon`);
  try {
    assert.equal((await one(`select badge from public.season_looks(array['${F}']::uuid[])`)).badge, "ach-mas-chris-emblem");
  } finally {
    await db.exec(`reset role`);
  }
  // Only the function's owner reads the stored looks' helper (a call refused inside PGlite ends its process with 100 later).
  assert.equal((await one(`select has_function_privilege('anon', 'public.season_pc_shown(jsonb, text)', 'execute') x`)).x, false);
  assert.equal((await one(`select has_function_privilege('anon', 'public.season_looks(uuid[])', 'execute') x`)).x, true);
  // Linking into a Steam wallet whose row has only the PC's looks: the linking install's season look and finishes fill it.
  const G = "aaaaaaaa-0000-4000-8000-000000000027";
  await db.exec(`
    insert into public.players (id, secret_hash, name, steam_id, tag, updated_at) values ('${G}', 'x', 'Fourth PC', null, 'RM-VVVVV', '2026-12-05');
    insert into public.owned (wallet, item, season, via) values ('p:${G}', 'w1-colour-ice', 1, 'gift');
    insert into public.looks (wallet, colour, finishes, pc) values ('p:${G}', 'w1-colour-ice', '{"knife": "w1-fin-knife-gold"}', '{"title": "ach-car-runs-title"}');
  `);
  assert.equal((await one(`select public.season_link('${G}', '${Y}') r`)).r.code, "ok");
  const merged = await one(`select colour, finishes, pc from public.looks where wallet = 's:${Y}'`);
  assert.deepEqual(merged, { colour: "w1-colour-ice", finishes: { knife: "w1-fin-knife-gold" }, pc: { badge: "ach-mas-chris-emblem" } });
  assert.equal((await one(`select count(*)::int n from public.looks where wallet = 'p:${G}'`)).n, 0);
  // Applied again: nothing changes.
  const before = await q(`select wallet, plate, title, badge, colour, finishes, pc from public.looks order by wallet`);
  await db.exec(readFileSync(new URL("20261214120000_wardrobe_boards.sql", MIGRATIONS), "utf8"));
  assert.deepEqual(await q(`select wallet, plate, title, badge, colour, finishes, pc from public.looks order by wallet`), before);
});
