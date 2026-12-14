// The Season Shop's database steps (functions/_shared/season.ts) against an in-memory stand-in of the admin client
// (support/fake_db.ts). The SQL functions they call (season_buy, season_gift, season_link, season_wipe, ...) are answered
// here by small handlers; the SQL itself is checked on Postgres by tests/season_sql.mjs. node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  buy, deskAction, equip, finishLink, gift, openSteam, payRun, type PlayerRow, type RunRow, seasonAction, startLink, stateOf,
  storeKofi, TAG, wearPc,
} from "../functions/_shared/season.ts";
import { CATALOGUE } from "../functions/_shared/season_data.ts";
import { FakeDb } from "./support/fake_db.ts";
import { BASE, KOFI, kofiBody, STEAM_ID, steamBack } from "./support/season_fixtures.ts";

const NOW = Date.parse("2026-12-10T12:00:00Z"); // ISO week 2026-W50: 6 arenas online (easy), Jill (medium), Uroboros Wesker (hard)
const ISO = new Date(NOW).toISOString();
const S = "76561198000000001";
const A = "aaaaaaaa-0000-4000-8000-000000000001"; // the PC, linked
const B = "aaaaaaaa-0000-4000-8000-000000000002"; // the Deck, the same Steam account
const C = "aaaaaaaa-0000-4000-8000-000000000003"; // an install not linked yet
const D = "aaaaaaaa-0000-4000-8000-000000000004"; // someone else
const pc: PlayerRow = { id: A, name: "Robo", steam_id: S, tag: "RM-AAAAA", blocked: false };
const deck: PlayerRow = { id: B, name: "Robo Deck", steam_id: S, tag: "RM-BBBBB", blocked: false };
const fresh: PlayerRow = { id: C, name: "Newbie", steam_id: null, tag: null, blocked: false };

function totalsRpc(a: Record<string, any>, db: FakeDb) {
  const rows = db.rows("ledger").filter((l) => l.wallet === a.p_wallet);
  const sum = (f: (l: any) => boolean, k = "amount") => rows.filter(f).reduce((s, l) => s + l[k], 0);
  const runToday = (l: any) => l.kind === "run" && (l.status === "paid" || l.status === "held") && l.created_at.slice(0, 10) === a.p_day;
  return [{
    balance: sum((l) => l.season === a.p_season && l.status === "paid"),
    earned: sum((l) => l.season === a.p_season && l.status === "paid" && l.kind !== "purchase"),
    lifetime: sum((l) => l.status === "paid" && l.kind !== "purchase"),
    held: sum((l) => l.season === a.p_season && l.status === "held"),
    today: sum(runToday),
    today_points: sum(runToday, "points"),
  }];
}

function world(extra: { ledger?: any[]; runs?: any[]; owned?: any[]; looks?: any[]; seasons?: any[] } = {}) {
  return new FakeDb({
    tables: {
      versions: [{ version: "0.3.8", bounty: true }, { version: "0.3.7e", bounty: false }],
      seasons: extra.seasons ?? [
        { id: 1, name: "Winter", year: 2026, starts_at: "2026-12-01T00:00:00+00:00", ends_at: "2027-03-01T00:00:00+00:00", test: true },
      ],
      players: [
        { ...pc, updated_at: "2026-12-09T00:00:00Z" },
        { ...deck, updated_at: "2026-12-10T00:00:00Z" },
        { ...fresh, updated_at: "2026-12-08T00:00:00Z" },
        { id: D, name: "Other", steam_id: "76561198000000004", tag: "RM-DDDDD", blocked: false },
      ],
      runs: extra.runs ?? [],
      ledger: extra.ledger ?? [],
      owned: extra.owned ?? [],
      looks: extra.looks ?? [],
      // As the catalogue migration stores them: `from` in available_from, `earn` only in season_data.ts.
      catalogue: CATALOGUE.map(({ from, earn: _earn, ...c }) => ({ ...c, available_from: from })),
      link_codes: [],
      payments: [],
      discord_links: [],
    },
    rpcs: { season_totals: totalsRpc, season_eur: () => 0 },
  });
}

let nextRun = 100;
function runRow(over: Partial<RunRow> & { player_id?: string } = {}): RunRow & Record<string, any> {
  return {
    id: ++nextRun, board: "runs", day: null, total: 50000, ranked: 55000, online: false, players: 1, created_at: ISO,
    player_id: A, character: "chris", length: "short", completed: false, arenas_cleared: 2, hidden: false,
    receipt: { arenas: [] }, ...over,
  };
}

/** The run is on the board (as submit's insert left it), then paid. */
async function post(db: FakeDb, player: PlayerRow, over: Partial<RunRow> & Record<string, any> = {}, version = "0.3.8") {
  const r = runRow({ player_id: player.id, ...over });
  db.rows("runs").push(r);
  return { run: r, bounty: await payRun(db, player, r, { version, ...(r.receipt ?? {}) }, NOW) };
}

// ---- payRun -------------------------------------------------------------------------------------------------------

test("payRun: nothing for a version without bounty, outside a season, or for a blocked player", async () => {
  let db = world();
  assert.equal((await post(db, pc, {}, "0.3.7e")).bounty.status, "none");
  assert.match((await post(db, pc, {}, "9.9.9")).bounty.why, /does not pay/);
  db = world({ seasons: [{ id: 1, name: "Winter", year: 2026, starts_at: "2026-12-11T00:00:00Z", ends_at: "2027-03-01T00:00:00Z", test: true }] });
  assert.deepEqual((await post(db, pc)).bounty, { amount: 0, status: "none", why: "no season is on", contracts: [] });
  db = world();
  assert.equal((await post(db, { ...pc, blocked: true })).bounty.why, "blocked");
  assert.equal(db.rows("ledger").length, 0);
});

test("payRun: a run pays its raised score into the Steam wallet, one ledger row by its run", async () => {
  const db = world();
  const { run, bounty } = await post(db, pc, { total: 50000, ranked: 55000 });
  assert.deepEqual(bounty, { amount: 55000, status: "paid", why: "", contracts: [], earned: [] });
  const [row] = db.rows("ledger");
  assert.equal(row.wallet, "s:" + S);
  assert.equal(row.ref, `run:${run.id}`);
  assert.equal(row.run, run.id);
  assert.equal(row.points, 55000);
  assert.equal(row.kind, "run");
  assert.equal(row.season, 1);
  assert.equal(row.player, A);
  // The same run again (a retried call) never pays twice.
  const again = await payRun(db, pc, run, { version: "0.3.8" }, NOW);
  assert.equal(again.why, "paid already");
  assert.equal(db.rows("ledger").length, 1);
});

test("payRun: the wallet's first daily of the day doubles; the Deck's daily that day does not", async () => {
  const db = world();
  const first = await post(db, pc, { board: "daily", day: "2026-12-10", total: 40000, ranked: 40000 });
  assert.equal(first.bounty.amount, 80000);
  assert.match(db.rows("ledger")[0].note, /first daily x2/);
  const second = await post(db, deck, { board: "daily", day: "2026-12-10", total: 40000, ranked: 40000 });
  assert.equal(second.bounty.amount, 40000);
  assert.equal(db.rows("ledger")[1].wallet, "s:" + S);
  // A holding wallet is its own: its first daily doubles too.
  assert.equal((await post(db, fresh, { board: "daily", day: "2026-12-10", total: 1000, ranked: 1000 })).bounty.amount, 2000);
});

test("payRun: an online two-player run x1.10; the day's limit splits at 2,000,000", async () => {
  const db = world({
    ledger: [{ id: 1, wallet: "s:" + S, season: 1, kind: "run", amount: 1950000, points: 1950000, ref: "run:1", status: "paid", created_at: "2026-12-10T08:00:00Z" },
      { id: 2, wallet: "s:" + S, season: 1, kind: "run", amount: 999999, points: 999999, ref: "run:2", status: "paid", created_at: "2026-12-09T08:00:00Z" }],
  });
  const r = await post(db, pc, { total: 100000, ranked: 100000, online: true, players: 2 });
  // 110,000: 50,000 fits under the limit, 60,000 at 25% = 15,000.
  assert.equal(r.bounty.amount, 65000);
  assert.match(r.bounty.why, /online x1\.1, past the day's 2,000,000 at 25%/);
});

test("payRun: held over 1,000,000 points, or past 3,000,000 points in the day", async () => {
  let db = world();
  const big = await post(db, pc, { total: 900000, ranked: 1000001 });
  assert.equal(big.bounty.status, "held");
  assert.equal(db.rows("ledger")[0].status, "held");
  db = world({
    ledger: [{ id: 1, wallet: "s:" + S, season: 1, kind: "run", amount: 2000000, points: 2600000, ref: "run:1", status: "held", created_at: "2026-12-10T01:00:00Z" }],
  });
  assert.equal((await post(db, deck, { total: 400000, ranked: 400000 })).bounty.status, "paid"); // 3,000,000: not over
  db = world({
    ledger: [{ id: 1, wallet: "s:" + S, season: 1, kind: "run", amount: 2000000, points: 2600000, ref: "run:1", status: "held", created_at: "2026-12-10T01:00:00Z" }],
  });
  assert.equal((await post(db, deck, { total: 400001, ranked: 400001 })).bounty.status, "held");
});

test("payRun: contracts met by this run pay once, listed in the answer (easy 250,000, medium 750,000, hard 2,000,000)", async () => {
  const db = world({
    runs: [
      // This week's: 4 arenas online already (the Deck's count: one wallet); last week's and a hidden one do not count.
      runRow({ player_id: B, online: true, players: 2, arenas_cleared: 4, created_at: "2026-12-08T10:00:00Z" }),
      runRow({ player_id: A, online: true, arenas_cleared: 10, created_at: "2026-12-06T23:59:59Z" }),
      runRow({ player_id: A, online: true, arenas_cleared: 9, created_at: "2026-12-09T00:00:00Z", hidden: true }),
    ],
  });
  const r1 = await post(db, pc, { online: true, players: 2, arenas_cleared: 2, character: "chris" });
  assert.deepEqual(r1.bounty.contracts, [{ slot: 1, text: "Clear 6 arenas online", reward: 250000 }]);
  const c = db.rows("ledger").find((l) => l.kind === "contract")!;
  assert.equal(c.ref, "contract:2026-W50:1:s:" + S);
  assert.equal(c.amount, 250000);
  assert.equal(c.status, "paid");
  const boss = (map: string, n = 8) => ({ arenas: [{ n, map, boss: true, cleared: true }] });
  const r2 = await post(db, deck, { arenas_cleared: 8, receipt: boss("Monarch Room") });
  assert.deepEqual(r2.bounty.contracts, [{ slot: 2, text: "Beat Jill", reward: 750000 }]);
  const r3 = await post(db, pc, { arenas_cleared: 12, receipt: boss("Volcano", 12) });
  assert.deepEqual(r3.bounty.contracts, [{ slot: 3, text: "Beat Uroboros Wesker", reward: 2000000 }]);
  assert.equal(db.rows("ledger").filter((l) => l.kind === "contract").length, 3);
  assert.deepEqual((await post(db, pc, { online: true, players: 2, arenas_cleared: 5, receipt: boss("Volcano", 12) })).bounty.contracts, []);
});

test("payRun: Uroboros Wesker beaten at Ascension 10 gives the Uroboros M92F once (owned via earned)", async () => {
  const db = world();
  const volcano = (ascension: number) => ({ ascension, arenas: [{ n: 12, map: "Volcano", boss: true, cleared: true }] });
  assert.deepEqual((await post(db, pc, { receipt: volcano(9) })).bounty.earned, []);
  assert.equal(db.rows("owned").length, 0);
  const won = await post(db, deck, { total: 900000, ranked: 1800000, receipt: volcano(10) });
  assert.equal(won.bounty.status, "held"); // over 1,000,000 points: held for review, the look given all the same
  assert.deepEqual(won.bounty.earned, [{ item: "w1-fin-m92f-uroboros", name: "Uroboros M92F" }]);
  assert.deepEqual(db.rows("owned").map((o) => [o.wallet, o.item, o.season, o.via]), [["s:" + S, "w1-fin-m92f-uroboros", 1, "earned"]]);
  assert.deepEqual((await post(db, pc, { receipt: volcano(12) })).bounty.earned, []);
  assert.equal(db.rows("owned").length, 1);
});

test("payRun never throws: a database error answers none and the submit goes on", async () => {
  const db = world();
  delete db.rpcs.season_totals;
  const errors: unknown[] = [];
  const log = console.error;
  console.error = (...a: unknown[]) => void errors.push(a);
  try {
    const r = await post(db, pc);
    assert.deepEqual(r.bounty, { amount: 0, status: "none", why: "the season is not answering", contracts: [] });
  } finally {
    console.error = log;
  }
  assert.equal(errors.length, 1);
});

// ---- state, buy, equip, gift --------------------------------------------------------------------------------------

test("state: a new tag, the wallet, the shop by sort without hidden items, the look without wiped items", async () => {
  const db = world({
    ledger: [
      { id: 1, wallet: "p:" + C, season: 1, kind: "run", amount: 70000, points: 70000, ref: "run:1", status: "paid", created_at: "2026-12-10T08:00:00Z" },
      { id: 2, wallet: "p:" + C, season: 1, kind: "run", amount: 1100000, points: 1100000, ref: "run:2", status: "held", created_at: "2026-12-10T09:00:00Z" },
    ],
    owned: [
      { wallet: "p:" + C, item: "w1-badge-wolf", season: 1, via: "gift", wiped: false, at: "2026-12-09T00:00:00Z" },
      { wallet: "p:" + C, item: "w1-title-bane", season: 1, via: "gift", wiped: true, at: "2026-12-09T01:00:00Z" },
      { wallet: "p:" + C, item: "w1-fin-knife-gold", season: 1, via: "gift", wiped: false, at: "2026-12-09T02:00:00Z" },
    ],
    looks: [{
      wallet: "p:" + C, plate: null, title: "w1-title-bane", badge: "w1-badge-wolf", colour: "w1-colour-ice",
      finishes: { knife: "w1-fin-knife-gold", m92f: "w1-fin-m92f-gold" }, // the M92F's is not owned: none
    }],
  });
  const a = await stateOf(db, fresh, NOW, () => new Uint8Array([1, 2, 3, 4, 5]));
  assert.equal(a.status, 200);
  const b = a.body as any;
  assert.equal(b.tag, "RM-12345");
  assert.match(b.tag, TAG);
  assert.equal(db.rows("players").find((p) => p.id === C)!.tag, "RM-12345");
  assert.deepEqual(b.season, { id: 1, name: "Winter", year: 2026, starts_at: "2026-12-01T00:00:00+00:00", ends_at: "2027-03-01T00:00:00+00:00", test: true });
  assert.equal(b.linked, false);
  assert.deepEqual(b.wallet, { balance: 70000, earned: 70000, lifetime: 70000, held: 1100000, today: 1170000, day_full: 2000000 });
  assert.equal(b.tier, null);
  assert.deepEqual(b.look, { plate: null, title: null, badge: "w1-badge-wolf", colour: null, finishes: { knife: "w1-fin-knife-gold" } });
  assert.deepEqual(b.owned, [{ item: "w1-badge-wolf", season: 1, via: "gift" }, { item: "w1-fin-knife-gold", season: 1, via: "gift" }]);
  assert.equal(b.shop.length, 35);
  assert.ok(b.shop.every((s: any) => !s.item.startsWith("w1-plate-sun") && s.price > 0));
  assert.deepEqual(b.shop.map((s: any) => s.sort), [...b.shop.map((s: any) => s.sort)].sort((x: number, y: number) => x - y));
  assert.deepEqual(Object.keys(b.shop[0]).sort(), ["item", "kind", "name", "price", "season", "sort"]);
  // A finish: its gun and look; the second drop's: on sale from 1 February.
  const gold = b.shop.find((s: any) => s.item === "w1-fin-m92f-gold");
  assert.deepEqual(gold, {
    item: "w1-fin-m92f-gold", kind: "finish", name: "Gold M92F", price: 32000000, season: 1, sort: gold.sort, gun: "m92f", finish: "gold",
    from: "2026-12-11T00:00:00.000Z",
  });
  assert.equal(b.shop.find((s: any) => s.item === "w1-fin-ak74-chrome").from, "2027-02-01T00:00:00.000Z");
  assert.equal(b.shop.find((s: any) => s.item === "w1-fin-m92f-uroboros"), undefined); // earned only
  assert.equal(b.contracts.week, "2026-W50");
  assert.equal(b.contracts.ends_at, "2026-12-14T00:00:00.000Z");
  assert.deepEqual(b.contracts.goals.map((g: any) => [g.slot, g.tier, g.target, g.progress, g.done, g.reward]),
    [[1, "easy", 6, 0, false, 250000], [2, "medium", 1, 0, false, 750000], [3, "hard", 1, 0, false, 2000000]]);
  assert.equal(b.gifts_left, 3);
  // The second call keeps the tag.
  assert.equal(((await stateOf(db, { ...fresh, tag: "RM-12345" }, NOW)).body as any).tag, "RM-12345");
});

test("state: answers without a season (season null, no shop); a tag clash is retried", async () => {
  const db = world({ seasons: [] });
  const a = await stateOf(db, fresh, NOW);
  assert.equal(a.status, 200);
  assert.equal((a.body as any).season, null);
  assert.deepEqual((a.body as any).shop, []);
  const db2 = world();
  db2.rows("players").find((p) => p.id === D)!.tag = "RM-00000"; // the first draw clashes
  let k = 0;
  const b = await stateOf(db2, fresh, NOW, () => new Uint8Array(5).fill(k++ === 0 ? 0 : 1));
  assert.equal((b.body as any).tag, "RM-11111");
});

test("buy: Steam link first; the SQL's answers become 200/404/410/409/402; 503 without a season", async () => {
  const calls: any[] = [];
  let code = "ok";
  const db = world();
  db.rpcs.season_buy = (a) => {
    calls.push(a);
    if (code === "ok") db.rows("owned").push({ wallet: a.p_wallet, item: a.p_item, season: 1, via: "buy", wiped: false, at: ISO });
    return { code, balance: 12345 };
  };
  const linkFirst = await buy(db, fresh, "w1-badge-wolf", NOW);
  assert.deepEqual([linkFirst.status, linkFirst.body.why], [403, "link"]);
  assert.equal(calls.length, 0);
  const okBuy = await buy(db, pc, "w1-badge-wolf", NOW);
  assert.equal(okBuy.status, 200);
  assert.deepEqual(okBuy.body, { ok: true, balance: 12345, owned: [{ item: "w1-badge-wolf", season: 1, via: "buy" }] });
  assert.deepEqual(calls[0], { p_wallet: "s:" + S, p_player: A, p_item: "w1-badge-wolf", p_season: 1 });
  for (const [c, status] of [["no_item", 404], ["not_on_sale", 410], ["soon", 425], ["owned", 409], ["poor", 402]] as const) {
    code = c;
    assert.equal((await buy(db, pc, "w1-badge-star", NOW)).status, status, c);
  }
  code = "soon";
  assert.equal((await buy(db, pc, "w1-fin-ak74-gold", NOW)).body.why, "soon");
  assert.equal((await buy(db, pc, "Bad Item!", NOW)).status, 400);
  assert.equal((await buy(world({ seasons: [] }), pc, "w1-badge-wolf", NOW)).status, 503);
});

test("equip: only an owned, unwiped item of the slot's kind; null takes it off; no link needed", async () => {
  const db = world({
    owned: [
      { wallet: "p:" + C, item: "w1-badge-wolf", season: 1, via: "gift", wiped: false, at: ISO },
      { wallet: "p:" + C, item: "w1-title-bane", season: 1, via: "gift", wiped: true, at: ISO },
    ],
  });
  assert.equal((await equip(db, fresh, "badge", "w1-badge-star", NOW)).status, 403);
  assert.equal((await equip(db, fresh, "title", "w1-title-bane", NOW)).status, 403);
  assert.equal((await equip(db, fresh, "plate", "w1-badge-wolf", NOW)).status, 400);
  assert.equal((await equip(db, fresh, "hat", "w1-badge-wolf", NOW)).status, 400);
  const on = await equip(db, fresh, "badge", "w1-badge-wolf", NOW);
  assert.equal(on.status, 200);
  assert.deepEqual(on.body.look, { plate: null, title: null, badge: "w1-badge-wolf", colour: null, finishes: {} });
  const off = await equip(db, fresh, "badge", null, NOW);
  assert.deepEqual(off.body.look, { plate: null, title: null, badge: null, colour: null, finishes: {} });
  assert.equal(db.rows("looks").length, 1);
});

// The desk card wardrobe (2026-12-14, the user: "the wardrobe should be applied to the leaderboards too").
test("wear_pc: the achievements' looks the PC wears, kept when the wallet's claims have them; the state answers them", async () => {
  const db = world({
    looks: [{ wallet: "s:" + S, plate: null, title: null, badge: "w1-badge-wolf", colour: null, finishes: {} }],
  });
  db.rows("ach_claims").push({ wallet: "s:" + S, id: "car-kills", tier: 3, points: 45, updated_at: ISO });
  // Before any: the state says none (so the game sends what it wears).
  assert.deepEqual(((await stateOf(db, pc, NOW)).body as any).pc, {});
  const a = await seasonAction(db, pc, {
    action: "wear_pc",
    look: {
      title: "ach-car-kills-title", // CAREER III: had
      badge: "ach-car-kills-badge-5", // V: not had
      plate: "ach-feat-perfect-banner", // a feat the claims lack
      colour: "w1-colour-ice", // the season's: never through wear_pc
    },
    claims: { "feat-perfect": 1, "nonsense": 4 }, // stored first, as a state ask's (an unknown id dropped)
  }, BASE, NOW);
  assert.equal(a.status, 200);
  assert.deepEqual((a.body as any).pc, { plate: "ach-feat-perfect-banner", title: "ach-car-kills-title" });
  assert.deepEqual((a.body as any).refused, ["ach-car-kills-badge-5", "w1-colour-ice"]);
  const row = db.rows("looks").find((l) => l.wallet === "s:" + S)!;
  assert.deepEqual(row.pc, { plate: "ach-feat-perfect-banner", title: "ach-car-kills-title" });
  assert.equal(row.badge, "w1-badge-wolf"); // the season's slots stay
  assert.ok(db.rows("ach_claims").some((c) => c.id === "feat-perfect" && c.wallet === "s:" + S));
  assert.ok(!db.rows("ach_claims").some((c) => c.id === "nonsense"));
  // The Deck shares the wallet: its state answers the same; a look in another slot's place is refused.
  assert.deepEqual(((await stateOf(db, deck, NOW)).body as any).pc, { plate: "ach-feat-perfect-banner", title: "ach-car-kills-title" });
  const wrong = await wearPc(db, deck, { title: "ach-car-kills-banner" }, null, NOW);
  assert.deepEqual([(wrong.body as any).pc, (wrong.body as any).refused], [{}, ["ach-car-kills-banner"]]);
  // A master title needs all five of the character's; null takes everything off; between seasons too.
  for (const k of ["runs", "kills", "splus", "boss"]) db.rows("ach_claims").push({ wallet: "p:" + C, id: `mas-chris-${k}`, tier: 1, points: 10, updated_at: ISO });
  assert.deepEqual(((await wearPc(db, fresh, { title: "ach-mas-chris-master", plate: "ach-mas-chris-plate" }, null, NOW)).body as any).pc,
    { plate: "ach-mas-chris-plate" });
  assert.deepEqual(((await wearPc(db, fresh, { title: "ach-mas-chris-master" }, { "mas-chris-marathon": 1 }, NOW)).body as any).pc,
    { title: "ach-mas-chris-master" });
  const off = await wearPc(world({ seasons: [] }), pc, null, null, NOW);
  assert.deepEqual([off.status, (off.body as any).pc], [200, {}]);
  assert.equal((await wearPc(db, pc, ["ach-car-kills-title"], null, NOW)).status, 400);
  assert.equal((await wearPc(db, pc, "ach-car-kills-title", null, NOW)).status, 400);
});

test("state: no pc when the database has no looks.pc yet (the game then never sends them)", async () => {
  const db = world();
  const real = db.from.bind(db);
  (db as any).from = (t: string) => {
    const b = real(t);
    if (t !== "looks") return b;
    const select = b.select.bind(b);
    (b as any).select = (cols: string) => (cols === "pc" ? { eq: () => ({ maybeSingle: async () => ({ data: null, error: { message: "column looks.pc does not exist" } }) }) } : select(cols));
    return b;
  };
  const a = await stateOf(db, pc, NOW);
  assert.equal(a.status, 200);
  assert.equal("pc" in (a.body as any), false);
});

test("equip a finish: one per gun, only an owned finish of that gun; null takes it off; the slots stay", async () => {
  const db = world({
    owned: [
      { wallet: "s:" + S, item: "w1-badge-wolf", season: 1, via: "buy", wiped: false, at: ISO },
      { wallet: "s:" + S, item: "w1-fin-m92f-gold", season: 1, via: "buy", wiped: false, at: ISO },
      { wallet: "s:" + S, item: "w1-fin-m92f-chrome", season: 1, via: "buy", wiped: false, at: ISO },
      { wallet: "s:" + S, item: "w1-fin-knife-arctic", season: 1, via: "gift", wiped: false, at: ISO },
      { wallet: "s:" + S, item: "w1-fin-knife-gold", season: 1, via: "gift", wiped: true, at: ISO },
    ],
    looks: [{ wallet: "s:" + S, plate: null, title: null, badge: "w1-badge-wolf", colour: null, finishes: {} }],
  });
  const put = (gun: unknown, item: unknown) => equip(db, pc, "finish", item, NOW, gun);
  assert.equal((await put(null, "w1-fin-m92f-gold")).status, 400);
  assert.equal((await put("M92F", "w1-fin-m92f-gold")).status, 400);
  assert.equal((await put("m92f", "w1-fin-m92f-nightops")).status, 403); // not owned
  assert.equal((await put("knife", "w1-fin-knife-gold")).status, 403); // wiped
  assert.equal((await put("knife", "w1-fin-m92f-gold")).status, 400); // another gun's
  assert.equal((await put("m92f", "w1-badge-wolf")).status, 400); // not a finish
  assert.deepEqual((await put("m92f", "w1-fin-m92f-gold")).body.look.finishes, { m92f: "w1-fin-m92f-gold" });
  assert.deepEqual((await put("knife", "w1-fin-knife-arctic")).body.look.finishes, { m92f: "w1-fin-m92f-gold", knife: "w1-fin-knife-arctic" });
  // Another finish of the same gun takes its place; the deck (the same wallet) sees it.
  const swap = await seasonAction(db, deck, { action: "equip", slot: "finish", gun: "m92f", item: "w1-fin-m92f-chrome" }, BASE, NOW);
  assert.deepEqual(swap.body.look, {
    plate: null, title: null, badge: "w1-badge-wolf", colour: null, finishes: { m92f: "w1-fin-m92f-chrome", knife: "w1-fin-knife-arctic" },
  });
  assert.deepEqual((await put("knife", null)).body.look.finishes, { m92f: "w1-fin-m92f-chrome" });
  assert.equal(db.rows("looks").length, 1);
});

test("gift: to a tag's wallet; 404 no tag, 422 your own wallet (the Deck is), the SQL's answers mapped", async () => {
  let code = "ok";
  const seen: any[] = [];
  const db = world();
  db.rpcs.season_gift = (a) => (seen.push(a), { code, balance: 999 });
  assert.deepEqual([(await gift(db, fresh, "w1-badge-wolf", "RM-DDDDD", NOW)).body.why], ["link"]);
  assert.equal((await gift(db, pc, "w1-badge-wolf", "RM-ZZZZZ", NOW)).status, 404);
  assert.equal((await gift(db, pc, "w1-badge-wolf", "RM-BBBBB", NOW)).status, 422);
  assert.equal((await gift(db, pc, "w1-badge-wolf", "not a tag", NOW)).status, 400);
  const g = await gift(db, pc, "w1-badge-wolf", "rm-ddddd", NOW);
  assert.deepEqual([g.status, g.body.balance], [200, 999]);
  assert.deepEqual(seen[0], { p_from: "s:" + S, p_player: A, p_to: "s:76561198000000004", p_item: "w1-badge-wolf", p_season: 1, p_per_day: 3 });
  for (const [c, status] of [["no_item", 404], ["set", 422], ["self", 422], ["not_on_sale", 410], ["owned", 409], ["limit", 429], ["poor", 402]] as const) {
    code = c;
    assert.equal((await gift(db, pc, "w1-badge-wolf", "RM-DDDDD", NOW)).status, status, c);
  }
});

test("gift: to a board player id (the game's lobby carries the id, never the tag)", async () => {
  const seen: any[] = [];
  const db = world();
  db.rpcs.season_gift = (a) => (seen.push(a), { code: "ok", balance: 5 });
  const g = await gift(db, pc, "w1-badge-wolf", D, NOW);
  assert.deepEqual([g.status, g.body.balance], [200, 5]);
  assert.equal(seen[0].p_to, "s:76561198000000004");
  assert.equal((await gift(db, pc, "w1-badge-wolf", "aaaaaaaa-0000-4000-8000-00000000ffff", NOW)).status, 404);
  assert.equal((await gift(db, pc, "w1-badge-wolf", "AAAAAAAA-0000-4000-8000-000000000004", NOW)).status, 400);
  const via = await seasonAction(db, pc, { action: "gift", item: "w1-badge-wolf", to_player: D }, BASE, NOW);
  assert.equal(via.status, 200);
});

test("seasonAction: unknown actions are 400; link works without a season", async () => {
  assert.equal((await seasonAction(world(), pc, { action: "dance" }, BASE, NOW)).status, 400);
  const a = await seasonAction(world({ seasons: [] }), pc, { action: "link" }, BASE, NOW);
  assert.equal(a.status, 200);
});

// ---- the Steam link -----------------------------------------------------------------------------------------------

test("link: a fresh 8-character code for 10 minutes, the player's older codes gone, the URL on the public host", async () => {
  const db = world();
  db.rows("link_codes").push({ code: "OLDCODE2", player_id: C, expires_at: "2026-12-10T12:05:00Z" });
  const a = await startLink(db, fresh, BASE, NOW, () => new Uint8Array([0, 1, 2, 3, 4, 5, 6, 7]));
  assert.equal(a.status, 200);
  assert.deepEqual(a.body, {
    ok: true, code: "ABCDEFGH", url: "https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/steam-link?c=ABCDEFGH",
    expires_at: "2026-12-10T12:10:00.000Z",
  });
  assert.deepEqual(db.rows("link_codes").map((r) => r.code), ["ABCDEFGH"]);
});

function linkWorld(expires = "2026-12-10T12:05:00Z") {
  const db = world();
  db.rows("link_codes").push({ code: "ABCD2345", player_id: C, expires_at: expires });
  const linked: any[] = [];
  db.rpcs.season_link = (a) => (linked.push(a), { code: "ok", wallet: "s:" + a.p_steam, moved: 2 });
  return { db, linked };
}

test("steam-link ?c=: 302 to Steam's sign-in for a live code; 410 for an unknown or expired one", async () => {
  const { db } = linkWorld();
  const go = await openSteam(db, "ABCD2345", BASE, NOW);
  assert.equal(go.status, 302);
  const u = new URL(go.location!);
  assert.equal(u.searchParams.get("openid.return_to"), "https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/steam-link?c=ABCD2345&back=1");
  assert.equal((await openSteam(db, "ZZZZ2345", BASE, NOW)).status, 410);
  assert.equal((await openSteam(db, "<script>", BASE, NOW)).status, 410);
  assert.equal((await openSteam(db, null, BASE, NOW)).status, 410);
  assert.equal((await openSteam(linkWorld("2026-12-10T11:59:59Z").db, "ABCD2345", BASE, NOW)).status, 410);
});

test("steam-link back: checked here, then with Steam, then linked (the wallet moves in season_link)", async () => {
  const { db, linked } = linkWorld();
  const forms: string[] = [];
  const steam = (body: string) => (forms.push(body), Promise.resolve("ns:http://specs.openid.net/auth/2.0\nis_valid:true\n"));
  const r = await finishLink(db, steamBack("ABCD2345"), BASE, steam, NOW);
  assert.deepEqual(r, { status: 200, text: "Steam linked. Go back to the game." });
  assert.deepEqual(linked, [{ p_player: C, p_steam: STEAM_ID }]);
  assert.equal(new URLSearchParams(forms[0]).get("openid.mode"), "check_authentication");
});

test("steam-link back: a forged endpoint never reaches Steam; Steam's no, an expired code, another account", async () => {
  let asked = 0;
  const yes = () => (asked++, Promise.resolve("is_valid:true"));
  let w = linkWorld();
  const forged = await finishLink(w.db, steamBack("ABCD2345", { "openid.op_endpoint": "https://evil.example/openid/login" }), BASE, yes, NOW);
  assert.equal(forged.status, 400);
  assert.equal(asked, 0);
  assert.equal(w.linked.length, 0);
  w = linkWorld();
  assert.equal((await finishLink(w.db, steamBack("ABCD2345"), BASE, () => Promise.resolve("is_valid:false"), NOW)).status, 403);
  assert.equal(w.linked.length, 0);
  assert.equal((await finishLink(w.db, steamBack("ABCD2345"), BASE, () => Promise.reject(new Error("down")), NOW)).status, 502);
  w = linkWorld("2026-12-10T11:00:00Z");
  assert.equal((await finishLink(w.db, steamBack("ABCD2345"), BASE, yes, NOW)).status, 410);
  w = linkWorld();
  w.db.rpcs.season_link = () => ({ code: "other", wallet: "s:76561198000000009" });
  assert.equal((await finishLink(w.db, steamBack("ABCD2345"), BASE, yes, NOW)).status, 409);
});

// ---- Ko-fi --------------------------------------------------------------------------------------------------------

test("Ko-fi: 503 without the secret, 401 with a wrong token (nothing stored either way)", async () => {
  const db = world();
  assert.equal((await storeKofi(db, kofiBody(), undefined)).status, 503);
  assert.equal((await storeKofi(db, kofiBody(), "another-token")).status, 401);
  assert.equal((await storeKofi(db, "nonsense", KOFI.verification_token)).status, 400);
  assert.equal(db.rows("payments").length, 0);
});

test("Ko-fi: stored once, assigned to the tag's wallet (case ignored), the email never kept", async () => {
  const db = world();
  db.rows("players").find((p) => p.id === C)!.tag = "RM-7K2QX";
  const a = await storeKofi(db, kofiBody(), KOFI.verification_token);
  assert.deepEqual([a.status, a.body.status], [200, "assigned"]);
  const [p] = db.rows("payments");
  assert.equal(p.id, KOFI.kofi_transaction_id);
  assert.equal(p.wallet, "p:" + C);
  assert.equal(p.tag, "RM-7K2QX");
  assert.equal(p.amount, "5.00");
  assert.equal(p.public, true);
  assert.ok(!JSON.stringify(p).includes("jo.example@example.com"));
  const again = await storeKofi(db, kofiBody(), KOFI.verification_token);
  assert.deepEqual([again.status, again.body.repeat], [200, true]);
  assert.equal(db.rows("payments").length, 1);
  const lost = await storeKofi(db, kofiBody({ kofi_transaction_id: "tx-2", message: "no tag here" }), KOFI.verification_token);
  assert.equal(lost.body.status, "unassigned");
  const unknown = await storeKofi(db, kofiBody({ kofi_transaction_id: "tx-3", message: "RM-ZZZZZ" }), KOFI.verification_token);
  assert.equal(unknown.body.status, "unassigned");
  assert.equal(db.rows("payments").find((x) => x.id === "tx-3")!.tag, "RM-ZZZZZ");
});

// ---- the desk -----------------------------------------------------------------------------------------------------

test("desk: decide moves held to paid or refused, once", async () => {
  const db = world({ ledger: [{ id: 7, wallet: "s:" + S, season: 1, kind: "run", amount: 5, points: 5, ref: "run:7", status: "held", created_at: ISO }] });
  assert.deepEqual((await deskAction(db, { action: "decide", id: 7, ok: true }, NOW)).body, { ok: true, status: "paid" });
  assert.equal(db.rows("ledger")[0].status, "paid");
  assert.equal(db.rows("ledger")[0].decided_at, ISO);
  const again = await deskAction(db, { action: "decide", id: 7, ok: false }, NOW);
  assert.deepEqual([again.status, again.body.status], [409, "paid"]);
  assert.equal((await deskAction(db, { action: "decide", id: 8, ok: false }, NOW)).status, 404);
  assert.equal((await deskAction(db, { action: "decide", id: "7", ok: false }, NOW)).status, 400);
});

test("desk: payments (unassigned first), assign by tag, refund, ignore", async () => {
  const db = world();
  db.rows("payments").push(
    { id: "p1", at: "2026-12-10T10:00:00Z", status: "assigned", wallet: "s:" + S, tag: "RM-AAAAA" },
    { id: "p2", at: "2026-12-09T10:00:00Z", status: "unassigned", wallet: null, tag: null },
    { id: "p3", at: "2026-12-10T11:00:00Z", status: "refunded", wallet: null, tag: null },
  );
  const list = await deskAction(db, { action: "payments" }, NOW);
  assert.deepEqual((list.body.rows as any[]).map((r) => r.id), ["p2", "p3", "p1"]);
  const a = await deskAction(db, { action: "assign", id: "p2", tag: "rm-ddddd" }, NOW);
  assert.equal(a.status, 200);
  assert.deepEqual([a.body.id, a.body.wallet, a.body.status, a.body.tag], ["p2", "s:76561198000000004", "assigned", "RM-DDDDD"]);
  assert.equal((await deskAction(db, { action: "assign", id: "p2", tag: "RM-ZZZZZ" }, NOW)).status, 404);
  assert.equal((await deskAction(db, { action: "refund", id: "p1" }, NOW)).body.status, "refunded");
  assert.equal((await deskAction(db, { action: "ignore", id: "p3" }, NOW)).body.status, "ignored");
  assert.equal((await deskAction(db, { action: "ignore", id: "nope" }, NOW)).status, 404);
});

test("desk: Discord claims (404 no tag, 409 another user's, a user's new claim replaces their old one)", async () => {
  const db = world();
  db.rpcs.season_eur = (a) => (a.p_wallet === "s:" + S ? 12 : 0);
  assert.equal((await deskAction(db, { action: "discord_claim", tag: "RM-ZZZZZ", discord_user: "123456789012345678" }, NOW)).status, 404);
  const c = await deskAction(db, { action: "discord_claim", tag: "RM-AAAAA", discord_user: "123456789012345678" }, NOW);
  assert.deepEqual([c.status, c.body.tier], [200, "silver"]);
  assert.equal((await deskAction(db, { action: "discord_claim", tag: "RM-AAAAA", discord_user: "999999999999999999" }, NOW)).status, 409);
  await deskAction(db, { action: "discord_claim", tag: "RM-DDDDD", discord_user: "123456789012345678" }, NOW);
  assert.deepEqual(db.rows("discord_links").map((d) => d.tag), ["RM-DDDDD"]);
  await deskAction(db, { action: "discord_unclaim", tag: "rm-ddddd" }, NOW);
  assert.equal(db.rows("discord_links").length, 0);
});

test("desk: wipe checks the wallet; the reads pass the SQL's rows through; unknown actions are 400", async () => {
  const db = world();
  const wiped: any[] = [];
  db.rpcs.season_wipe = (a) => (wiped.push(a), 4);
  db.rpcs.season_desk_queue = () => [{ id: 1 }];
  db.rpcs.season_desk_players = (a) => [{ wallet: "s:" + S, q: a.p_q }];
  assert.equal((await deskAction(db, { action: "wipe", wallet: "x:1" }, NOW)).status, 400);
  assert.deepEqual((await deskAction(db, { action: "wipe", wallet: "s:" + S, undo: true }, NOW)).body, { ok: true, wallet: "s:" + S, rows: 4 });
  assert.deepEqual(wiped, [{ p_wallet: "s:" + S, p_undo: true }]);
  assert.deepEqual((await deskAction(db, { action: "queue" }, NOW)).body.rows, [{ id: 1 }]);
  assert.deepEqual((await deskAction(db, { action: "players", q: "  Robo " }, NOW)).body.rows, [{ wallet: "s:" + S, q: "Robo" }]);
  assert.deepEqual((await deskAction(db, { action: "players", q: "rm7k2qx" }, NOW)).body.rows, [{ wallet: "s:" + S, q: "RM-7K2QX" }]);
  assert.equal((await deskAction(db, { action: "drop_tables" }, NOW)).status, 400);
});
