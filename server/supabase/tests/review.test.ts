// Runs held for a look (the Cheaters workshop, 2026-12-17): the ceilings and marks (receipt.ts reviewReason), the new record
// fields' checks, and the review list's steps (review.ts deskReview, noticesOf) against the in-memory stand-in of the admin
// client (support/fake_db.ts). node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { bossCeiling, CEILINGS, refusal, type Receipt, reviewReason } from "../functions/_shared/receipt.ts";
import { noticesOf } from "../functions/_shared/notices.ts";
import { BLOCKED_WHY, deskReview, HELD_WHY, holdPair, PAIR_WHY } from "../functions/_shared/review.ts";
import { FakeDb } from "./support/fake_db.ts";

const NOW = Date.parse("2026-12-17T12:00:00Z");
const ISO = new Date(NOW).toISOString();
const VERSIONS = new Set(["0.3.9b"]);
const A = "aaaaaaaa-0000-4000-8000-000000000001";
const B = "aaaaaaaa-0000-4000-8000-000000000002"; // A's Deck: the same Steam account
const C = "aaaaaaaa-0000-4000-8000-000000000003";

type Arena = { n: number; map: string; boss: boolean; seconds: number; kills: number; hits: number; score: number; cleared: boolean; redo?: boolean };

function record(arenas: Omit<Arena, "n" | "map" | "seconds" | "hits">[], over: Record<string, unknown> = {}): Receipt & Record<string, unknown> {
  const list: Arena[] = arenas.map((a, i) => ({ n: i + 1, map: "Village", seconds: 200, hits: 0, ...a }));
  return {
    schema: 1, board: "runs", day: "", run: "run_0007", seed: "1", character: "chris", skin: "chris_bsaa", length: "short",
    players: 1, online: false, endless: false, perks: [], arenas: list, total: list.reduce((s, a) => s + a.score, 0),
    arenas_cleared: list.filter((a) => a.cleared).length, arena_count: 4, seconds: 800, kills: list.reduce((s, a) => s + a.kills, 0),
    completed: false, end_reason: "died", version: "0.3.9b", unlocked: false, developer: false, ...over,
  } as Receipt & Record<string, unknown>;
}

const plain = { boss: false, kills: 40, score: 40 * 1200, cleared: true };

test("a run under the ceilings goes on the boards; one over them is held, and says why", () => {
  assert.equal(reviewReason(record([plain, plain])), null);
  // God_Wesker's arena 18 of run 274 (2026-12-17): 245,374 points over 81 kills, 3,029 a kill.
  assert.equal(reviewReason(record([plain, { boss: false, kills: 81, score: 245374, cleared: true }])),
    "arena 2: 3,029 points a kill, the most is 3,000");
  // Exactly the ceiling passes; a boss clear over 14,125 is held, an unfinished one is not a clear.
  assert.equal(reviewReason(record([{ boss: false, kills: 20, score: 20 * CEILINGS.pointsPerKill, cleared: true }])), null);
  assert.equal(reviewReason(record([{ boss: true, kills: 1, score: CEILINGS.bossClear, cleared: true }])), null);
  assert.equal(reviewReason(record([{ boss: true, kills: 1, score: 15300, cleared: true }])), "arena 1, a boss: 15,300 points, the most is 14,125");
  assert.equal(reviewReason(record([{ boss: true, kills: 1, score: 15300, cleared: false }])), null);
  // Few kills: no points-a-kill ceiling (a boss arena's adds, a short fall).
  assert.equal(reviewReason(record([{ boss: false, kills: 19, score: 19 * 5000, cleared: true }])), null);
  // Several: the first, and how many more.
  assert.equal(
    reviewReason(record([{ boss: true, kills: 1, score: 20000, cleared: true }, { boss: false, kills: 30, score: 30 * 4000, cleared: true }])),
    "arena 1, a boss: 20,000 points, the most is 14,125 (and 1 more)",
  );
});

test("the game's trainer marks hold a run, in the player's words", () => {
  assert.equal(reviewReason(record([plain], { marks: {} })), null);
  assert.equal(reviewReason(record([plain], { marks: { hit_no_health: 0 } })), null);
  assert.equal(reviewReason(record([plain], { marks: { hit_no_health: 2 } })), "the game noted hits that took no health");
  assert.equal(reviewReason(record([plain], { marks: { endless_magazine: 1, fast_fire: 3 } })),
    "the game noted a magazine that never emptied, shots faster than the gun fires");
});

test("the record's new fields: changed rules and an old save never post; bad ones are refused; old records still pass", () => {
  const r = record([plain]);
  assert.equal(refusal(r, NOW, VERSIONS), null);  // a record from before them
  assert.equal(refusal({ ...r, redos: 2, save_mismatch: false, rules_changed: false, marks: { hit_no_health: 1 } }, NOW, VERSIONS), null);
  assert.match(refusal({ ...r, rules_changed: true }, NOW, VERSIONS)!, /changed rule files/);
  assert.match(refusal({ ...r, save_mismatch: true }, NOW, VERSIONS)!, /older save/);
  assert.match(refusal({ ...r, rules_changed: "yes" }, NOW, VERSIONS)!, /bad flags/);
  assert.match(refusal({ ...r, redos: -1 }, NOW, VERSIONS)!, /bad redos/);
  assert.match(refusal({ ...r, redos: 1.5 }, NOW, VERSIONS)!, /bad redos/);
  assert.match(refusal({ ...r, marks: [] }, NOW, VERSIONS)!, /bad marks/);
  assert.match(refusal({ ...r, marks: { "Bad Kind": 1 } }, NOW, VERSIONS)!, /bad marks/);
  assert.match(refusal({ ...r, marks: { hit_no_health: -1 } }, NOW, VERSIONS)!, /bad marks/);
  const redone = record([{ ...plain, redo: true } as typeof plain]);
  assert.equal(refusal(redone, NOW, VERSIONS), null);
  const badRedo = record([{ ...plain, redo: "yes" } as unknown as typeof plain]);
  assert.match(refusal(badRedo, NOW, VERSIONS)!, /bad arena/);
});

// ---- the review list ------------------------------------------------------------------------------------------------

function totalsRpc(a: Record<string, any>, db: FakeDb) {
  const rows = db.rows("ledger").filter((l) => l.wallet === a.p_wallet);
  const sum = (f: (l: any) => boolean, k = "amount") => rows.filter(f).reduce((s, l) => s + l[k], 0);
  const runToday = (l: any) => l.kind === "run" && (l.status === "paid" || l.status === "held") && l.created_at.slice(0, 10) === a.p_day;
  return [{
    balance: sum((l) => l.season === a.p_season && l.status === "paid"), earned: 0, lifetime: 0,
    held: sum((l) => l.season === a.p_season && l.status === "held"), today: sum(runToday), today_points: sum(runToday, "points"),
  }];
}

let nextId = 3000;
function run(over: Record<string, unknown> = {}) {
  const id = ++nextId;
  return {
    id, player_id: A, run_id: `run_${String(id - 2900).padStart(4, "0")}`, board: "runs", day: null, total: 48000, ranked: 48000,
    online: false, players: 1, created_at: ISO, hidden: false, review: null, review_why: null, reviewed_at: null, version: "0.3.9b",
    receipt: record([plain]), ...over,
  };
}

function world(runs: Record<string, unknown>[], extra: { ledger?: any[]; reports?: any[] } = {}) {
  return new FakeDb({
    tables: {
      versions: [{ version: "0.3.9b", bounty: true }],
      seasons: [{ id: 1, name: "Winter", year: 2026, starts_at: "2026-12-01T00:00:00+00:00", ends_at: "2027-03-01T00:00:00+00:00", test: false }],
      players: [
        { id: A, name: "Robo", steam_id: "76561198000000001", tag: "RM-AAAAA", blocked: false },
        { id: B, name: "Robo Deck", steam_id: "76561198000000001", tag: "RM-BBBBB", blocked: false },
        { id: C, name: "Other", steam_id: null, tag: null, blocked: false },
      ],
      runs,
      ledger: extra.ledger ?? [],
      reports: extra.reports ?? [],
      owned: [],
    },
    rpcs: {
      season_totals: totalsRpc, season_eur: () => 0,
      // One Steam account, one person: Robo and Robo Deck (the rule itself: tests/board_rank_sql.mjs).
      board_people: ({ p_players }, db) => db.rows("players").filter((p) => !p.blocked && p_players.includes(p.id)).map((p) => ({ player: p.id, person: p.id === B ? A : p.id })),
    },
  });
}

test("the review list: held runs with why and who, open reports with their run, the fortnight's decisions", async () => {
  const held = run({ hidden: true, review: "held", review_why: "arena 2: 3,029 points a kill, the most is 3,000" });
  const other = run({ player_id: C });
  const old = run({ hidden: true, review: "hidden", review_why: "x", reviewed_at: "2026-11-01T00:00:00Z" });
  const db = world([held, other, old], { reports: [{ id: 1, run: other.id, reason: "reported from the game", reporter: A, created_at: ISO, closed_at: null }] });
  const a = await deskReview(db, { action: "review_list" }, NOW);
  assert.equal(a!.status, 200);
  const body = a!.body as any;
  assert.deepEqual(body.held.map((r: any) => [r.id, r.name, r.why]), [[held.id, "Robo", held.review_why]]);
  assert.equal(body.reports.length, 1);
  assert.equal(body.reports[0].run.name, "Other");
  assert.equal(body.reports[0].reporter, "Robo");
  assert.equal(body.recent.length, 0);  // decided more than 14 days ago
  assert.equal(await deskReview(db, { action: "queue" }, NOW), null);  // the season's own actions pass through
});

test("approve: a held run goes back on the boards and is paid now; a hidden one gets its BOUNTY back", async () => {
  const held = run({ hidden: true, review: "held", review_why: "why" });
  const hidden = run({ hidden: true, review: "hidden", review_why: "why" });
  const plainRun = run();
  const db = world([held, hidden, plainRun], {
    ledger: [{ id: 1, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 5000, points: 48000, ref: `run:${hidden.id}`,
      run: hidden.id, status: "refused", was: "paid", note: "taken back 2026-12-17: why", created_at: ISO }],
  });
  const a = await deskReview(db, { action: "review_approve", id: held.id }, NOW);
  assert.equal(a!.status, 200);
  const r = db.rows("runs").find((x) => x.id === held.id)!;
  assert.equal(r.hidden, false);
  assert.equal(r.review, "approved");
  const paid = db.rows("ledger").find((l) => l.ref === `run:${held.id}`);
  assert.ok(paid && paid.status === "paid" && paid.amount > 0, "paid on approval");
  const b = await deskReview(db, { action: "review_approve", id: hidden.id }, NOW);
  assert.equal((b!.body as any).bounty, 5000);
  assert.equal(db.rows("ledger").find((l) => l.ref === `run:${hidden.id}`)!.status, "paid");
  assert.equal((await deskReview(db, { action: "review_approve", id: plainRun.id }, NOW))!.status, 409);  // never held
  assert.equal((await deskReview(db, { action: "review_approve", id: 99999 }, NOW))!.status, 404);
  assert.equal((await deskReview(db, { action: "review_approve", id: "x" }, NOW))!.status, 400);
});

test("approve gives back exactly what a hide took: a row the season held goes back to held, one refused for another reason stays", async () => {
  const paidRun = run();
  const seasonHeld = run();
  const refusedRun = run({ hidden: true, review: "hidden", review_why: "why" });
  const ledger = [
    { id: 1, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 7000, points: 1, ref: `run:${paidRun.id}`, run: paidRun.id,
      status: "paid", created_at: ISO },
    { id: 2, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 9000, points: 1, ref: `run:${seasonHeld.id}`,
      run: seasonHeld.id, status: "held", created_at: ISO },
    { id: 3, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 4000, points: 1, ref: `run:${refusedRun.id}`,
      run: refusedRun.id, status: "refused", note: "refused on the desk: a test", created_at: ISO },
  ];
  const db = world([paidRun, seasonHeld, refusedRun], { ledger });
  assert.equal(((await deskReview(db, { action: "review_hide", id: paidRun.id }, NOW))!.body as any).taken, 7000);
  assert.equal(((await deskReview(db, { action: "review_hide", id: seasonHeld.id }, NOW))!.body as any).taken, 0);  // never paid
  const row = (id: number) => db.rows("ledger").find((l) => l.id === id)!;
  assert.deepEqual([row(1).status, row(1).was, row(2).status, row(2).was], ["refused", "paid", "refused", "held"]);
  assert.equal(((await deskReview(db, { action: "review_approve", id: paidRun.id }, NOW))!.body as any).bounty, 7000);
  assert.equal(((await deskReview(db, { action: "review_approve", id: seasonHeld.id }, NOW))!.body as any).bounty, 0);
  assert.equal(((await deskReview(db, { action: "review_approve", id: refusedRun.id }, NOW))!.body as any).bounty, 0);
  assert.deepEqual([row(1).status, row(2).status, row(3).status], ["paid", "held", "refused"]);
  assert.equal(row(1).was, null);
  assert.equal(db.rows("ledger").length, 3);  // nothing paid anew beside them
});

test("approve pays no blocked player, and a run held on arrival is paid as on the day it was played", async () => {
  const theirs = run({ player_id: C, hidden: true, review: "held", review_why: "why" });
  const takenBack = run({ player_id: C, hidden: true, review: "hidden", review_why: "why" });
  const db = world([theirs, takenBack], {
    ledger: [{ id: 1, wallet: "p:" + C, player: C, season: 1, kind: "run", amount: 3000, points: 1, ref: `run:${takenBack.id}`, run: takenBack.id,
      status: "refused", was: "paid", note: "taken back 2026-12-17: why", created_at: ISO }],
  });
  db.rows("players").find((p) => p.id === C)!.blocked = true;
  const a = await deskReview(db, { action: "review_approve", id: theirs.id }, NOW);
  assert.equal((a!.body as any).bounty, 0);
  assert.equal(db.rows("runs").find((x) => x.id === theirs.id)!.review, "approved");  // on the boards, unpaid
  assert.equal(((await deskReview(db, { action: "review_approve", id: takenBack.id }, NOW))!.body as any).bounty, 0);
  assert.equal(db.rows("ledger").find((l) => l.id === 1)!.status, "refused");
  // Played last season, approved this one: paid in its own season, not today's.
  const last = run({ hidden: true, review: "held", review_why: "why", created_at: "2026-11-20T12:00:00Z" });
  const db2 = world([last]);
  db2.rows("seasons").push({ id: 0, name: "Autumn", year: 2026, starts_at: "2026-09-01T00:00:00+00:00", ends_at: "2026-12-01T00:00:00+00:00", test: false });
  await deskReview(db2, { action: "review_approve", id: last.id }, NOW);
  const paid = db2.rows("ledger").find((l) => l.ref === `run:${last.id}`);
  assert.ok(paid, "paid");
  assert.equal(paid.season, 0);
});

test("hide: off the boards, its BOUNTY taken back with a note, its reports closed", async () => {
  const r = run();
  const db = world([r], {
    ledger: [{ id: 1, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 216000, points: 1, ref: `run:${r.id}`,
      run: r.id, status: "paid", created_at: ISO }],
    reports: [{ id: 5, run: r.id, reason: "reported from the game", reporter: C, created_at: ISO, closed_at: null }],
  });
  const a = await deskReview(db, { action: "review_hide", id: r.id, why: "  scores the rules can't give  " }, NOW);
  assert.equal((a!.body as any).taken, 216000);
  const row = db.rows("runs")[0];
  assert.deepEqual([row.hidden, row.review, row.review_why], [true, "hidden", "scores the rules can't give"]);
  const l = db.rows("ledger")[0];
  assert.equal(l.status, "refused");
  assert.match(l.note, /^taken back 2026-12-17: scores the rules can't give/);
  assert.deepEqual([db.rows("reports")[0].outcome, !!db.rows("reports")[0].closed_at], ["hidden", true]);
});

test("block: the player posts no more, their held runs are hidden, the rest stay; unblock undoes the block", async () => {
  const held = run({ player_id: C, hidden: true, review: "held", review_why: "why" });
  const fine = run({ player_id: C });
  const db = world([held, fine]);
  const a = await deskReview(db, { action: "review_block", player: C }, NOW);
  assert.equal((a!.body as any).hidden, 1);
  assert.equal(db.rows("players").find((p) => p.id === C)!.blocked, true);
  assert.equal(db.rows("runs").find((x) => x.id === held.id)!.review_why, BLOCKED_WHY);
  assert.equal(db.rows("runs").find((x) => x.id === fine.id)!.hidden, false);
  await deskReview(db, { action: "review_unblock", player: C }, NOW);
  assert.equal(db.rows("players").find((p) => p.id === C)!.blocked, false);
  assert.equal((await deskReview(db, { action: "review_block", player: "nope" }, NOW))!.status, 400);
});

test("a report closed as fine leaves its run alone", async () => {
  const r = run({ player_id: C });
  const db = world([r], { reports: [{ id: 7, run: r.id, reason: "reported from the game", reporter: A, created_at: ISO, closed_at: null }] });
  assert.equal((await deskReview(db, { action: "report_close", id: 7 }, NOW))!.status, 200);
  assert.equal(db.rows("reports")[0].outcome, "fine");
  assert.equal(db.rows("runs")[0].hidden, false);
  assert.equal((await deskReview(db, { action: "report_close", id: 7, outcome: "maybe" }, NOW))!.status, 400);
  assert.equal((await deskReview(db, { action: "report_close", id: 8 }, NOW))!.status, 404);
});

test("the recheck holds this season's runs over the ceilings, once; their BOUNTY stays until a hide", async () => {
  const over = run({ receipt: record([plain, { boss: false, kills: 81, score: 245374, cleared: true }]) });
  const under = run();
  const lastSeason = run({ created_at: "2026-11-20T00:00:00Z", receipt: record([{ boss: true, kills: 1, score: 30000, cleared: true }]) });
  const hiddenAlready = run({ hidden: true, review: "hidden", receipt: record([{ boss: true, kills: 1, score: 30000, cleared: true }]) });
  const db = world([over, under, lastSeason, hiddenAlready], {
    ledger: [{ id: 1, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 9000, points: 1, ref: `run:${over.id}`,
      run: over.id, status: "paid", created_at: ISO }],
  });
  const a = await deskReview(db, { action: "review_recheck" }, NOW);
  const body = a!.body as any;
  assert.equal(body.checked, 2);
  assert.deepEqual(body.held.map((h: any) => h.id), [over.id]);
  const row = db.rows("runs").find((x) => x.id === over.id)!;
  assert.deepEqual([row.hidden, row.review, row.review_why], [true, "held", "arena 2: 3,029 points a kill, the most is 3,000"]);
  assert.equal(db.rows("ledger")[0].status, "paid");
  assert.equal(((await deskReview(db, { action: "review_recheck" }, NOW))!.body as any).held.length, 0);  // once
});

// ---- the Boards tab (the Interactive Leaderboard workshop, 2026-12-19) -------------------------------------------------

test("a Nightmare's boss arena has its own ceiling, marked in its record; an unmarked one keeps the plain ceiling", () => {
  const nm = { n: 4, map: "Mining Area", boss: true, seconds: 150, kills: 2, hits: 0, score: 15888, cleared: true };
  assert.equal(bossCeiling(nm), CEILINGS.bossClear);  // a record from before the mark: held, as Russosky's 0.3.9d run was
  assert.match(reviewReason(record([{ boss: true, kills: 2, score: 15888, cleared: true }]))!, /a boss: 15,888 points, the most is 14,125/);
  const marked = { ...nm, nightmare: true };
  assert.equal(bossCeiling(marked), 2 * 14125 + 2 * 3000);
  assert.equal(reviewReason(record([{ boss: true, kills: 2, score: 15888, cleared: true, nightmare: true } as typeof plain])), null);
  const crew = record([{ boss: true, kills: 21, score: 2 * 14125 + 21 * 3000 + 1, cleared: true, nightmare: true } as typeof plain]);
  assert.match(reviewReason(crew)!, /the most is 91,250/);
  assert.equal(refusal(record([{ boss: true, kills: 2, score: 15888, cleared: true, nightmare: true } as typeof plain]), NOW, VERSIONS), null);
  assert.match(refusal(record([{ boss: true, kills: 2, score: 9000, cleared: true, nightmare: 1 } as unknown as typeof plain]), NOW, VERSIONS)!, /bad arena/);
});

test("fine: a run on the boards stays there, quiet; the recheck and the notices leave it, its reports close as fine", async () => {
  const over = run({ receipt: record([plain, { boss: false, kills: 81, score: 245374, cleared: true }]) });
  const held = run({ hidden: true, review: "held", review_why: "why" });
  const db = world([over, held], { reports: [{ id: 3, run: over.id, reason: "reported from the game", reporter: C, created_at: ISO, closed_at: null }] });
  const a = await deskReview(db, { action: "review_fine", id: over.id }, NOW);
  assert.deepEqual([a!.status, (a!.body as any).review], [200, "fine"]);
  const row = db.rows("runs").find((x) => x.id === over.id)!;
  assert.deepEqual([row.hidden, row.review, row.review_why], [false, "fine", null]);
  assert.deepEqual([db.rows("reports")[0].outcome, !!db.rows("reports")[0].closed_at], ["fine", true]);
  assert.equal(((await deskReview(db, { action: "review_recheck" }, NOW))!.body as any).held.length, 0);  // over a ceiling, and fine
  assert.equal((await noticesOf(db, { id: A, steam_id: "76561198000000001" }, NOW)).filter((n) => n.state !== "held").length, 0);
  const list = (await deskReview(db, { action: "review_list" }, NOW))!.body as any;
  assert.deepEqual(list.recent.map((r: any) => [r.id, r.review]), [[over.id, "fine"]]);  // a decision, to undo
  assert.equal((await deskReview(db, { action: "review_fine", id: held.id }, NOW))!.status, 409);  // approve it instead
  assert.equal((await deskReview(db, { action: "review_fine", id: 99999 }, NOW))!.status, 404);
  assert.equal((await deskReview(db, { action: "review_fine", id: "x" }, NOW))!.status, 400);
});

test("hold for a look: off the boards with why, its BOUNTY taken back; approve gives it back, hide keeps it taken", async () => {
  const r1 = run();
  const r2 = run();
  const fineRun = run({ review: "fine", reviewed_at: ISO });
  const ledger = [1, 2].map((i) => ({
    id: i, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 5000 * i, points: 1, ref: `run:${i === 1 ? r1.id : r2.id}`,
    run: i === 1 ? r1.id : r2.id, status: "paid", created_at: ISO,
  }));
  const db = world([r1, r2, fineRun], {
    ledger, reports: [{ id: 4, run: r1.id, reason: "reported from the game", reporter: C, created_at: ISO, closed_at: null }],
  });
  const a = await deskReview(db, { action: "review_hold", id: r1.id }, NOW);
  assert.deepEqual([a!.status, (a!.body as any).review, (a!.body as any).taken], [200, "held", 5000]);
  const row = db.rows("runs").find((x) => x.id === r1.id)!;
  assert.deepEqual([row.hidden, row.review, row.review_why], [true, "held", HELD_WHY]);
  assert.equal(db.rows("reports")[0].closed_at, null);  // still being looked at
  const n = await noticesOf(db, { id: A, steam_id: "76561198000000001" }, NOW);
  assert.ok(n.some((x) => x.state === "held" && x.why === HELD_WHY), "the player's game says so");
  assert.equal((await deskReview(db, { action: "review_hold", id: r1.id }, NOW))!.status, 409);  // off the boards already
  assert.equal(((await deskReview(db, { action: "review_approve", id: r1.id }, NOW))!.body as any).bounty, 5000);
  assert.equal(db.rows("ledger").find((l) => l.id === 1)!.status, "paid");
  const b = await deskReview(db, { action: "review_hold", id: r2.id, why: "  points a kill far over everyone's  " }, NOW);
  assert.equal((b!.body as any).taken, 10000);
  assert.equal(db.rows("runs").find((x) => x.id === r2.id)!.review_why, "points a kill far over everyone's");
  assert.equal(((await deskReview(db, { action: "review_hide", id: r2.id }, NOW))!.body as any).taken, 0);  // taken at the hold
  assert.equal(db.rows("runs").find((x) => x.id === r2.id)!.review, "hidden");
  assert.equal(db.rows("ledger").find((l) => l.id === 2)!.status, "refused");
  assert.equal((await deskReview(db, { action: "review_hold", id: fineRun.id }, NOW))!.status, 200);  // a change of mind
});

test("an online run's two records are held together: a held one holds its partner's, one whose partner's is held arrives held", async () => {
  // A hosted, C joined (the CO-OP board's one row for the two, 2026-12-21).
  const pairOf = (host: boolean, partner: string) => record([plain], { players: 2, online: true, run: "online_77", pair: { host, partner } });
  const saved = (over: Record<string, unknown>) => run({ run_id: "online_77", online: true, players: 2, ...over });
  const hostRun = saved({ receipt: pairOf(true, C) });
  const ledger = [{
    id: 1, wallet: "s:76561198000000001", player: A, season: 1, kind: "run", amount: 5000, points: 1, ref: `run:${hostRun.id}`,
    run: hostRun.id, status: "paid", created_at: ISO,
  }];
  // The guest's record arrives held (the game noted something on its PC): the host's goes held with it, its BOUNTY taken back.
  const guestRun = saved({ player_id: C, receipt: pairOf(false, A), hidden: true, review: "held", review_why: "the game noted x" });
  const db = world([hostRun, guestRun], { ledger });
  const why = await holdPair(db, guestRun as any, guestRun.receipt, "the game noted x", NOW);
  assert.equal(why, "the game noted x");
  const host = db.rows("runs").find((x) => x.id === hostRun.id)!;
  assert.deepEqual([host.hidden, host.review, host.review_why], [true, "held", `${PAIR_WHY}: the game noted x`]);
  assert.equal(db.rows("ledger")[0].status, "refused");
  // Approved on the desk: back on the boards, paid again (each record its own approve).
  assert.equal(((await deskReview(db, { action: "review_approve", id: hostRun.id }, NOW))!.body as any).bounty, 5000);

  // The other way: the host's record is held for a look; the guest's arrives held with it, and is not paid.
  const heldHost = saved({ run_id: "online_78", receipt: { ...pairOf(true, ""), run: "online_78" }, hidden: true, review: "held", review_why: HELD_WHY });
  const lateGuest = saved({ run_id: "online_78", player_id: C, receipt: { ...pairOf(false, A), run: "online_78" } });
  const db2 = world([heldHost, lateGuest]);
  const kept = await holdPair(db2, lateGuest as any, lateGuest.receipt, null, NOW);
  assert.equal(kept, `${PAIR_WHY}: ${HELD_WHY}`);
  assert.deepEqual([db2.rows("runs").find((x) => x.id === lateGuest.id)!.review, db2.rows("runs").find((x) => x.id === lateGuest.id)!.hidden], ["held", true]);

  // Not its partner: someone it does not name, the same side, one naming someone else, a season's wipe (hidden, never looked
  // at); one whose partner's record is on the boards stays as it arrived.
  const at = (id: string, over: Record<string, unknown>, host: boolean, partner: string) =>
    saved({ run_id: id, receipt: { ...pairOf(host, partner), run: id }, ...over });
  const mine = at("online_79", {}, false, C);                                                    // A names C
  const notNamed = at("online_79", { player_id: B, hidden: true, review: "held" }, true, "");    // B: not the one A names
  const sameSide = at("online_79", { player_id: C, hidden: true, review: "hidden" }, false, ""); // C: a guest too
  const open = at("online_81", {}, false, "");                                                   // A names no one
  const namesOther = at("online_81", { player_id: C, hidden: true, review: "held" }, true, B);   // C names B
  const wiped = at("online_80", { player_id: C, hidden: true }, true, A);
  const fresh = at("online_80", {}, false, C);
  const db3 = world([mine, notNamed, sameSide, open, namesOther, wiped, fresh]);
  for (const r of [mine, open, fresh]) assert.equal(await holdPair(db3, r as any, r.receipt, null, NOW), null, r.run_id);
  assert.ok([mine, open, fresh].every((r) => db3.rows("runs").find((x) => x.id === r.id)!.review === null));
  // A record that is not online, or has no pair, is left to its own hold.
  assert.equal(await holdPair(db3, mine as any, record([plain]), "why", NOW), "why");
  assert.equal(await holdPair(db3, mine as any, record([plain]), null, NOW), null);
});

test("runs_page: every run, held and hidden too, receipts in, by id; its players without their Steam ids; the seasons", async () => {
  const runs = [run(), run({ hidden: true, review: "held", review_why: "why", player_id: C }), run({ hidden: true }), run({ player_id: B })];
  const db = world(runs);
  db.rows("players").find((p) => p.id === C)!.blocked = true;
  db.rows("seasons").push({ id: 9, name: "Test", year: 2026, starts_at: "2026-01-01T00:00:00+00:00", ends_at: "2026-02-01T00:00:00+00:00", test: true });
  const a = await deskReview(db, { action: "runs_page", limit: 3 }, NOW);
  const body = a!.body as any;
  assert.equal(a!.status, 200);
  assert.deepEqual(body.rows.map((r: any) => r.id), runs.slice(0, 3).map((r) => r.id));
  assert.equal(body.more, true);
  assert.deepEqual([body.rows[1].hidden, body.rows[1].review, body.rows[1].receipt.arenas.length, body.rows[1].version], [true, "held", 1, "0.3.9b"]);
  assert.deepEqual(body.players.map((p: any) => [p.id, p.name, p.blocked, p.verified]).sort(), [[A, "Robo", false, true], [C, "Other", true, false]]);
  assert.ok(body.players.every((p: any) => !("steam_id" in p)));
  assert.deepEqual(body.players.map((p: any) => [p.id, p.person]).sort(), [[A, A], [C, null]]);  // C is blocked: nobody's place
  assert.deepEqual(body.seasons.map((s: any) => s.id), [1]);  // a test season left out
  const next = (await deskReview(db, { action: "runs_page", after: body.rows[2].id }, NOW))!.body as any;
  assert.deepEqual([next.rows.map((r: any) => r.id), next.more], [[runs[3].id], false]);
  assert.deepEqual(next.players.map((p: any) => [p.id, p.person]), [[B, A]]);  // Robo's other id
  assert.equal(((await deskReview(db, { action: "runs_page", limit: 5000 }, NOW))!.body as any).rows.length, 4);  // 1,000 at most
  assert.equal((await deskReview(db, { action: "runs_page", after: -1 }, NOW))!.status, 400);
  assert.equal((await deskReview(db, { action: "runs_page", limit: "x" }, NOW))!.status, 400);
});

test("the notices: every install on the Steam account, newest first, approved without a why, the last 60 days", async () => {
  const db = world([
    run({ hidden: true, review: "held", review_why: "arena 2: 3,029 points a kill, the most is 3,000" }),
    run({ player_id: B, hidden: true, review: "hidden", review_why: null }),
    run({ review: "approved", review_why: "old why" }),
    run({ review: "hidden", hidden: true, created_at: "2026-09-01T00:00:00Z" }),
    run({ player_id: C, hidden: true, review: "hidden" }),
    run(),
  ]);
  const n = await noticesOf(db, { id: A, steam_id: "76561198000000001" }, NOW);
  assert.deepEqual(n.map((x) => [x.state, x.why]), [
    ["approved", ""],
    ["hidden", "taken off after a look at the run"],
    ["held", "arena 2: 3,029 points a kill, the most is 3,000"],
  ]);
  assert.equal((await noticesOf(db, { id: C, steam_id: null }, NOW)).length, 1);
});
