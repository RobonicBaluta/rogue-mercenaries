// Achievements on the server (functions/_shared/achievements.ts): the pure rules, then the database steps against the
// in-memory stand-in (support/fake_db.ts; ach_rarity answered by a handler here). node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  achievementsPart, claimPoints, cleanClaims, closeDays, closeSeasons, eventMissions, type EventRun, giveMissingLooks, missionOpen,
  missionProgress, rankPlayers, rarityOf, recordBoards, serverPoints, storeClaims, streakEnding,
} from "../functions/_shared/achievements.ts";
import { EVENTS, PC, POINTS, SERVER } from "../functions/_shared/achievements_data.ts";
import { CATALOGUE } from "../functions/_shared/season_data.ts";
import { type PlayerRow, seasonAction } from "../functions/_shared/season.ts";
import { FakeDb } from "./support/fake_db.ts";

const T = (iso: string) => Date.parse(iso);
const S = "76561198000000001";
const A = "aaaaaaaa-0000-4000-8000-000000000001"; // the PC (Steam S)
const B = "aaaaaaaa-0000-4000-8000-000000000002"; // the Deck (Steam S)
const C = "aaaaaaaa-0000-4000-8000-000000000003"; // an install not linked
const D = "aaaaaaaa-0000-4000-8000-000000000004"; // the developer
const E = "aaaaaaaa-0000-4000-8000-000000000005"; // blocked
const WS = "s:" + S, WC = "p:" + C, WD = "p:" + D, WE = "p:" + E;
const many = (n: number) => `bbbbbbbb-0000-4000-8000-${String(n).padStart(12, "0")}`;

// ---- the generated data -------------------------------------------------------------------------------------------

test("achievements_data.ts matches configs/achievements.json (run scripts/achievements_sync.py after changing it)", () => {
  const cfg = JSON.parse(readFileSync(new URL("../../../configs/achievements.json", import.meta.url), "utf8"));
  const chars = JSON.parse(readFileSync(new URL("../../../configs/characters.json", import.meta.url), "utf8"));
  assert.deepEqual({ ...POINTS }, cfg.points);
  const server = cfg.achievements.filter((a: any) => a.server).map((a: any) => a.id);
  assert.deepEqual(SERVER.map((a) => a.id), server);
  for (const a of cfg.achievements.filter((a: any) => !a.server)) {
    assert.equal(PC[a.id].length, a.tab === "career" ? 5 : 1, a.id);
  }
  const playable = chars.characters.filter((c: any) => c.enabled !== false && !c.tester_only);
  assert.equal(Object.keys(PC).filter((k) => k.startsWith("mas-")).length, playable.length * cfg.mastery.length);
  for (const s of SERVER) for (const item of [s.title, s.badge]) if (item) assert.ok(CATALOGUE.find((c) => c.item === item)?.hidden, item);
  for (const e of EVENTS) for (const item of [e.title, e.badge]) assert.ok(CATALOGUE.find((c) => c.item === item)?.hidden, item);
  assert.deepEqual(PC["car-kills"], ["bronze", "bronze", "silver", "gold", "platinum"]);
});

// ---- the pure rules -----------------------------------------------------------------------------------------------

test("claims: known ids at a whole tier from 1, more than it has capped at its last; anything else dropped", () => {
  assert.deepEqual(cleanClaims({ "car-kills": 3, "feat-flawless": 1, "car-runs": 9, nope: 1, "feat-chain": 0, "car-arenas": 1.5,
    "car-bosses": "2", toString: 1, __proto__: 1 }), { "car-kills": 3, "feat-flawless": 1, "car-runs": 5 });
  assert.deepEqual(cleanClaims(null), {});
  assert.deepEqual(cleanClaims([1, 2]), {});
  assert.deepEqual(cleanClaims("car-kills"), {});
});

test("points: each tier its metal's, a server achievement once", () => {
  assert.equal(claimPoints("car-kills", 5), 10 + 10 + 25 + 50 + 100);
  assert.equal(claimPoints("car-kills", 2), 20);
  assert.equal(claimPoints("car-kills", 9), 195);
  assert.equal(claimPoints("nope", 1), 0);
  assert.equal(serverPoints("lad-champ"), 100);
  assert.equal(serverPoints("lad-ten"), 25);
  assert.equal(serverPoints("nope"), 0);
});

test("ranking: each player's best, best first, a tie to the earlier run", () => {
  assert.deepEqual(rankPlayers([
    { id: 1, player_id: "a", total: 100 }, { id: 2, player_id: "b", total: 300 }, { id: 3, player_id: "a", total: 300 },
    { id: 4, player_id: "c", total: 300 }, { id: 5, player_id: "d", total: 50 },
  ]), ["b", "a", "c", "d"]);
  assert.deepEqual(rankPlayers([]), []);
});

test("streaks: the days in a row ending on the day", () => {
  const days = new Set(["2026-12-01", "2026-12-02", "2026-12-03", "2026-12-05"]);
  assert.equal(streakEnding(days, "2026-12-03"), 3);
  assert.equal(streakEnding(days, "2026-12-05"), 1);
  assert.equal(streakEnding(days, "2026-12-04"), 0);
  // across a month's end
  assert.equal(streakEnding(new Set(["2026-11-30", "2026-12-01"]), "2026-12-01"), 2);
});

test("missions: each kind from the runs, only cleared arenas counted", () => {
  const runs: EventRun[] = [
    { board: "daily", online: false, kills: 120, total: 5000, arenas: [{ boss: false, hits: 0, cleared: true }, { boss: true, hits: 2, cleared: true }] },
    { board: "runs", online: true, kills: 80, total: 9000, arenas: [{ boss: true, hits: 0, cleared: true }, { boss: true, hits: 0, cleared: false }] },
    { board: "style", online: false, kills: 30, total: 120000, arenas: null },
    { board: "style", online: false, kills: 10, total: 90000, arenas: [] },
  ];
  assert.equal(missionProgress("kills", runs), 240);
  assert.equal(missionProgress("clean_arenas", runs), 2);
  assert.equal(missionProgress("dailies", runs), 1);
  assert.equal(missionProgress("online_arenas", runs), 1);
  assert.equal(missionProgress("bosses", runs), 2);
  assert.equal(missionProgress("style_score", runs), 120000);
  assert.equal(missionProgress("nope", runs), 0);
  assert.equal(missionProgress("kills", []), 0);
});

test("the winter event: open from 20 December to a week after its end (late runs), never after", () => {
  const e = EVENTS[0];
  assert.equal(e.id, "winter-2026");
  assert.equal(missionOpen(e, T("2026-12-19T23:59:59Z")), false);
  assert.equal(missionOpen(e, T("2026-12-20T00:00:00Z")), true);
  assert.equal(missionOpen(e, T("2027-01-13T23:59:59Z")), true);
  assert.equal(missionOpen(e, T("2027-01-14T00:00:00Z")), false);
});

test("rarity: each id's share of the players", () => {
  assert.deepEqual(rarityOf([{ id: "a", n: 1, players: 3 }, { id: "b", n: "3", players: "3" }]), { rarity: { a: 0.3333, b: 1 }, players: 3 });
  assert.deepEqual(rarityOf([]), { rarity: {}, players: 0 });
});

test("looks added after an achievement was earned come with the next state answer, each once (retroactive)", async () => {
  const pc: PlayerRow = { id: A, name: "Robo", steam_id: S, tag: "RM-AAAAA", blocked: false };
  const db = world();
  // Earned before the looks came: the champion's title and badge only, no banner; the podium's nothing.
  db.rows("ach_earned").push({ wallet: WS, id: "lad-champ", times: 2, points: 100, first_at: "2026-12-06T01:00:00Z", last_at: "2026-12-08T01:00:00Z" });
  db.rows("ach_earned").push({ wallet: WS, id: "lad-podium", times: 1, points: 50, first_at: "2026-12-06T01:00:00Z", last_at: "2026-12-06T01:00:00Z" });
  db.rows("owned").push({ wallet: WS, item: "ach-title-champ", season: null, via: "achievement", at: "2026-12-06T01:00:00Z" });
  db.rows("owned").push({ wallet: WS, item: "ach-badge-champ", season: null, via: "achievement", at: "2026-12-06T01:00:00Z" });
  const now = T("2026-12-08T12:00:00Z");
  assert.equal(await giveMissingLooks(db, WS, ["lad-champ", "lad-podium", "car-kills"], now), 3);
  const mine = () => db.rows("owned").filter((o) => o.wallet === WS).map((o) => o.item).sort();
  assert.deepEqual(mine(), ["ach-badge-champ", "ach-banner-champ", "ach-emblem-podium", "ach-title-champ", "ach-title-podium"]);
  assert.equal(await giveMissingLooks(db, WS, ["lad-champ", "lad-podium"], now), 0);
  assert.equal(db.rows("owned").filter((o) => o.wallet === WS).length, 5);
  // Through the state answer: another wallet's earned ones, its looks given there.
  db.rows("ach_earned").push({ wallet: WC, id: "lad-ten", times: 1, points: 25, first_at: "2026-12-06T01:00:00Z", last_at: "2026-12-06T01:00:00Z" });
  await achievementsPart(db, { id: C, steam_id: null }, [C], {}, now);
  assert.deepEqual(db.rows("owned").filter((o) => o.wallet === WC).map((o) => [o.item, o.via]), [["ach-plate-ten", "achievement"]]);
});

// ---- the database -------------------------------------------------------------------------------------------------

function rarityRpc(_a: Record<string, any>, db: FakeDb) {
  const every = new Set<string>();
  for (const r of [...db.rows("ach_claims"), ...db.rows("ach_earned")]) every.add(r.wallet + "|" + r.id);
  const wallets = new Set([...every].map((k) => k.split("|")[0]));
  const n = new Map<string, number>();
  for (const k of every) n.set(k.split("|")[1], (n.get(k.split("|")[1]) ?? 0) + 1);
  return [...n.entries()].map(([id, c]) => ({ id, n: c, players: wallets.size }));
}

let runId = 0;
function run(player: string, over: Record<string, any> = {}) {
  const total = over.total ?? 1000;
  return {
    id: ++runId, player_id: player, board: "daily", day: "2026-12-09", week: "2026-12-07", length: "short", players: 1,
    online: false, total, ranked: total, kills: 10, completed: true, ascension: 0, hidden: false, endless: false,
    arenas_cleared: 3, seconds: 600, em: false,
    created_at: "2026-12-09T10:00:00Z", receipt: { arenas: [] }, ...over,
  };
}

function world(extra: { runs?: any[]; ledger?: any[]; players?: any[]; seasons?: any[]; settings?: any[] } = {}) {
  return new FakeDb({
    tables: {
      players: [
        { id: A, steam_id: S, blocked: false }, { id: B, steam_id: S, blocked: false }, { id: C, steam_id: null, blocked: false },
        { id: D, steam_id: null, blocked: false }, { id: E, steam_id: null, blocked: true }, ...(extra.players ?? []),
      ],
      seasons: extra.seasons ?? [{ id: 1, name: "Winter", year: 2026, starts_at: "2026-12-10T00:00:00Z", ends_at: "2027-03-01T00:00:00Z", test: false }],
      catalogue: CATALOGUE.map((c) => ({ item: c.item, season: c.season, kind: c.kind, hidden: c.hidden })),
      runs: extra.runs ?? [],
      ledger: extra.ledger ?? [],
      ach_settings: extra.settings ?? [],
    },
    rpcs: { ach_rarity: rarityRpc },
  });
}
const earned = (db: FakeDb, wallet: string) =>
  Object.fromEntries(db.rows("ach_earned").filter((r) => r.wallet === wallet).map((r) => [r.id, r.times]));

test("a closed day: the daily's first, top 3 and top 10 (a PC and a Deck one place, blocked left out), once", async () => {
  const runs = [
    run(A, { total: 900 }), run(B, { total: 950 }), run(C, { total: 800 }), run(E, { total: 5000 }), run(D, { total: 700 }),
    run(C, { total: 9999, day: "2026-11-20" }),     // a day too long ago (never worked out)
    run(D, { total: 9999, board: "runs", day: null }),  // another board
    run(D, { total: 9999, hidden: true }),          // hidden
  ];
  for (let i = 0; i < 12; i++) runs.push(run(many(i), { total: 600 - i }));
  const db = world({ runs, players: Array.from({ length: 12 }, (_, i) => ({ id: many(i), steam_id: null, blocked: false })) });
  const now = T("2026-12-10T08:00:00Z");
  await closeDays(db, now);
  assert.deepEqual(earned(db, WS), { "lad-champ": 1, "lad-podium": 1, "lad-ten": 1 });  // 950 (the Deck) for Steam S
  assert.deepEqual(earned(db, WC), { "lad-podium": 1, "lad-ten": 1 });
  assert.deepEqual(earned(db, WD), { "lad-podium": 1, "lad-ten": 1 });
  assert.deepEqual(earned(db, WE), {});
  assert.deepEqual(earned(db, "p:" + many(6)), { "lad-ten": 1 });   // 10th: S, C, D, then many(0..6)
  assert.deepEqual(earned(db, "p:" + many(7)), {});
  // Each one's looks come with it (via achievement): Daily Champion's title, badge and banner, the podium's title and star,
  // the top ten's plate (the Achievement Looks workshop, 2026-12-12).
  assert.deepEqual(db.rows("owned").filter((o) => o.wallet === WS).map((o) => [o.item, o.via]).sort(),
    [["ach-badge-champ", "achievement"], ["ach-banner-champ", "achievement"], ["ach-emblem-podium", "achievement"],
     ["ach-plate-ten", "achievement"], ["ach-title-champ", "achievement"], ["ach-title-podium", "achievement"]]);
  assert.deepEqual(db.rows("owned").filter((o) => o.wallet === WC).map((o) => o.item).sort(),
    ["ach-emblem-podium", "ach-plate-ten", "ach-title-podium"]);
  assert.equal(db.rows("ach_day_top").filter((r) => r.day === "2026-12-09").length, 15);
  // Asked again (the same day, or the next): nothing counted twice; the days before (no runs) are worked out once too.
  await closeDays(db, now);
  await closeDays(db, now + 3600000);
  assert.deepEqual(earned(db, WS), { "lad-champ": 1, "lad-podium": 1, "lad-ten": 1 });
  assert.equal(db.rows("ach_checked").length, 7);
  assert.deepEqual(db.rows("ach_checked").map((r) => r.what).sort().slice(0, 2), ["day:2026-12-03", "day:2026-12-04"]);
});

test("a second champion day counts again (kept forever, counted each time)", async () => {
  const db = world({ runs: [run(A, { day: "2026-12-08" }), run(A, { day: "2026-12-09" })] });
  await closeDays(db, T("2026-12-10T08:00:00Z"));
  assert.equal(earned(db, WS)["lad-champ"], 2);
  assert.equal(db.rows("ach_earned").find((r) => r.id === "lad-champ").points, 100);  // the points once
  assert.equal(db.rows("owned").filter((o) => o.item === "ach-title-champ").length, 1);
});

test("Regular: seven days in a row in the daily's top 100, on the seventh and the fourteenth", async () => {
  const runs = [];
  for (let d = 1; d <= 14; d++) runs.push(run(C, { day: `2026-11-${String(d + 10).padStart(2, "0")}` }));
  const db = world({ runs });
  // Worked out a day at a time, as the asks come (each day the morning after).
  for (let d = 1; d <= 14; d++) await closeDays(db, T(`2026-11-${String(d + 11).padStart(2, "0")}T08:00:00Z`));
  assert.equal(earned(db, WC)["lad-regular"], 2);
  assert.equal(earned(db, WC)["lad-champ"], 14);
});

test("Beat the Developer: a better score on a daily the developer played, once; the developer never", async () => {
  const db = world({
    runs: [run(D, { total: 700 }), run(A, { total: 800 }), run(C, { total: 600 }), run(C, { total: 900, day: "2026-12-08" })],
    settings: [{ key: "developer", value: D }],
  });
  await closeDays(db, T("2026-12-10T08:00:00Z"));
  assert.equal(earned(db, WS)["sec-dev"], 1);
  assert.equal(earned(db, WC)["sec-dev"], undefined);  // 600 under 700; 900 was a day the developer did not play
  assert.equal(earned(db, WD)["sec-dev"], undefined);
  assert.ok(db.rows("owned").some((o) => o.wallet === WS && o.item === "ach-title-dev"));
});

test("a season's end: the BOUNTY top 10 and first (purchases and test seasons left out), once", async () => {
  const ledger = [
    { wallet: WS, season: 1, kind: "run", amount: 5000, status: "paid", ref: "r1" },
    { wallet: WS, season: 1, kind: "purchase", amount: -4000, status: "paid", ref: "r2" },
    { wallet: WC, season: 1, kind: "contract", amount: 4000, status: "paid", ref: "r3" },
    { wallet: WC, season: 1, kind: "run", amount: 2000, status: "held", ref: "r4" },
    { wallet: WE, season: 1, kind: "run", amount: 99999, status: "paid", ref: "r5" },
    { wallet: WD, season: 2, kind: "run", amount: 99999, status: "paid", ref: "r6" },
  ];
  const seasons = [
    { id: 1, name: "Winter", year: 2026, starts_at: "2026-12-10T00:00:00Z", ends_at: "2027-03-01T00:00:00Z", test: false },
    { id: 2, name: "Beta", year: 2026, starts_at: "2026-11-01T00:00:00Z", ends_at: "2026-12-01T00:00:00Z", test: true },
  ];
  const db = world({ ledger, seasons });
  await closeSeasons(db, T("2027-02-28T23:59:59Z"));
  assert.equal(db.rows("ach_earned").length, 0);   // not over yet
  await closeSeasons(db, T("2027-03-01T00:00:00Z"));
  assert.deepEqual(earned(db, WS), { "lad-season": 1, "lad-one": 1 });
  assert.deepEqual(earned(db, WC), { "lad-season": 1 });
  assert.deepEqual(earned(db, WE), {});
  assert.deepEqual(earned(db, WD), {});
  await closeSeasons(db, T("2027-03-02T00:00:00Z"));
  assert.deepEqual(earned(db, WS), { "lad-season": 1, "lad-one": 1 });
  assert.ok(db.rows("owned").some((o) => o.wallet === WS && o.item === "ach-title-one"));
});

test("a season's end past PostgREST's 1,000 rows: every ledger row read (page by page)", async () => {
  const ledger: any[] = [];
  for (let i = 0; i < 1100; i++) {
    ledger.push({ id: i + 1, wallet: "s:7656119900000" + String(i).padStart(4, "0"), season: 1, kind: "run", amount: 10, status: "paid", ref: "f" + i });
  }
  ledger.push({ id: 1101, wallet: WC, season: 1, kind: "run", amount: 5000, status: "paid", ref: "late" });
  const db = world({ ledger });
  await closeSeasons(db, T("2027-03-01T00:00:00Z"));
  assert.deepEqual(earned(db, WC), { "lad-season": 1, "lad-one": 1 });
});

test("a day closes an hour after its end (the receipt still takes its dailies until then), and its work is marked last", async () => {
  const db = world({ runs: [run(A, { total: 900, day: "2026-12-09" }), run(C, { total: 800, day: "2026-12-09" })] });
  await closeDays(db, T("2026-12-10T00:30:00Z"));
  assert.deepEqual(earned(db, WS), {});
  assert.equal(db.rows("ach_checked").some((r) => r.what === "day:2026-12-09"), false);
  // A better daily sent in the grace counts.
  db.rows("runs").push(run(C, { total: 950, day: "2026-12-09" }));
  await closeDays(db, T("2026-12-10T01:00:01Z"));
  assert.equal(earned(db, WC)["lad-champ"], 1);
  assert.equal(earned(db, WS)["lad-champ"], undefined);
  assert.ok(db.rows("ach_checked").some((r) => r.what === "day:2026-12-09"));
});

test("record boards: first on a length, co-op or style board (the game's order), once a wallet; World First one player ever", async () => {
  const db = world({
    runs: [
      run(A, { board: "runs", day: null, length: "short", total: 500, ranked: 900 }),
      run(C, { board: "runs", day: null, length: "short", total: 800, ranked: 800 }),
      run(C, { board: "runs", day: null, length: "long", total: 100 }),
      run(D, { board: "runs", day: null, players: 2, total: 100 }),
      run(D, { board: "style", day: null, total: 50 }),
      run(C, { board: "runs", day: null, length: "long", completed: true, ascension: 15, total: 1 }),
      run(A, { board: "runs", day: null, length: "long", completed: true, ascension: 15, total: 1 }),
      run(E, { board: "runs", day: null, length: "marathon", total: 1 }),
      // The game's order: CO-OP by score too (E's 9 arenas lose to D's 3 that scored more); an endless run is no length's
      // solo board (E's is left out of short).
      run(E, { board: "runs", day: null, players: 2, total: 50, arenas_cleared: 9 }),
      run(E, { board: "runs", day: null, length: "short", endless: true, total: 99999 }),
    ],
  });
  const now = T("2026-12-10T12:00:00Z");
  await recordBoards(db, now);
  assert.deepEqual(earned(db, WS), { "lad-class": 1 });      // short: ranked 900 beats 800
  assert.deepEqual(earned(db, WC), { "lad-class": 1, "lad-first": 1 });
  assert.deepEqual(earned(db, WD), { "lad-team": 1, "lad-show": 1 });
  assert.deepEqual(earned(db, WE), {});
  // Again, and with C's first run gone: World First stays C's alone, nothing counts twice.
  db.rows("runs").find((r) => r.player_id === C && r.ascension === 15).hidden = true;
  await recordBoards(db, now);
  assert.deepEqual(earned(db, WS), { "lad-class": 1 });
  assert.deepEqual(earned(db, WC), { "lad-class": 1, "lad-first": 1 });
});

test("each board its own (WITHOUT EM / WITH EM): a day's first, top 3 and top 10 from each side, a wallet first on both has both", async () => {
  const db = world({
    runs: [
      run(A, { total: 900 }), run(C, { total: 800 }), run(D, { total: 700 }),                 // without
      run(C, { total: 5000, em: true }), run(D, { total: 4000, em: true }),                   // with: C first there
      run(A, { total: 950, em: true, day: "2026-12-08" }), run(A, { total: 100, day: "2026-12-08" }),  // A first on both sides
    ],
  });
  await closeDays(db, T("2026-12-10T08:00:00Z"));
  // 2026-12-09: without A, C, D; with C, D. 2026-12-08: A first on each.
  assert.deepEqual(earned(db, WS), { "lad-champ": 3, "lad-podium": 3, "lad-ten": 3 });
  assert.deepEqual(earned(db, WC), { "lad-champ": 1, "lad-podium": 2, "lad-ten": 2 });
  assert.deepEqual(earned(db, WD), { "lad-podium": 2, "lad-ten": 2 });
  const refs = db.rows("ach_awards").filter((r) => r.wallet === WS && r.id === "lad-champ").map((r) => r.ref).sort();
  assert.deepEqual(refs, ["2026-12-08", "2026-12-08 em", "2026-12-09"]);
  // The streak's day once a wallet, whichever side.
  assert.equal(db.rows("ach_day_top").filter((r) => r.day === "2026-12-09" && r.wallet === WC).length, 1);
});

test("record boards each side their own: the WITH EM firsts under 'once em', World First one player ever on each side", async () => {
  const db = world({
    runs: [
      run(A, { board: "runs", day: null, length: "short", total: 500 }),
      run(C, { board: "runs", day: null, length: "short", total: 9000, em: true }),
      run(C, { board: "runs", day: null, length: "long", completed: true, ascension: 15, total: 1, em: true }),
      run(D, { board: "runs", day: null, length: "long", completed: true, ascension: 15, total: 1 }),
    ],
  });
  const now = T("2026-12-10T12:00:00Z");
  await recordBoards(db, now);
  assert.deepEqual(earned(db, WS), { "lad-class": 1 });                     // short without EM: A (C's 9000 is on the other side)
  assert.deepEqual(earned(db, WC), { "lad-class": 1, "lad-first": 1 });     // first with EM (short and long: once a wallet a side)
  assert.deepEqual(earned(db, WD), { "lad-class": 1, "lad-first": 1 });     // long without EM, World First without EM
  assert.deepEqual(db.rows("ach_awards").filter((r) => r.id === "lad-first").map((r) => [r.wallet, r.ref]).sort(),
    [[WC, "once em"], [WD, "once"]].sort());
  // A later World First on either side: none (one player ever on each).
  db.rows("runs").push(run(A, { board: "runs", day: null, length: "long", completed: true, ascension: 15, total: 1, em: true }));
  await recordBoards(db, now);
  assert.equal(earned(db, WS)["lad-first"], undefined);
});

test("record boards: an online pair is WITH EM when either record says so, its host's record too (CO-OP's Dream Team)", async () => {
  const pair = { board: "runs", day: null, players: 2, online: true, paired: true, run_id: "1766000000" };
  const db = world({
    runs: [
      run(A, { ...pair, total: 9000, em: false }),                          // the host's game without Enhanced Movement
      run(C, { ...pair, total: 9000, em: true }),                           // the guest's with it: the pair is WITH EM
      run(D, { board: "runs", day: null, players: 2, total: 500, run_id: "run_0007" }),  // split screen, without
      run(D, { board: "runs", day: null, players: 2, total: 400, run_id: "1766000000" }), // not an online record: its own side
    ],
  });
  await recordBoards(db, T("2026-12-24T12:00:00Z"));
  const team = (ref: string) => db.rows("ach_awards").filter((r) => r.id === "lad-team" && r.ref === ref).map((r) => r.wallet).sort();
  assert.deepEqual(team("once em"), [WS]);  // the pair's host (the first of the two records), on WITH EM
  assert.deepEqual(team("once"), [WD]);     // WITHOUT EM's first: the split screen run, not the pair's host's record
});

test("the winter event: missions from the event's runs, each BOUNTY once, the title and badge when all are done", async () => {
  const inside = { created_at: "2026-12-22T10:00:00Z", board: "runs", day: null };
  const arenas = (n: number, o: Record<string, any> = {}) => Array.from({ length: n }, () => ({ boss: false, hits: 0, cleared: true, ...o }));
  const db = world({
    runs: [
      run(A, { ...inside, kills: 1500, receipt: { arenas: arenas(20) } }),
      run(B, { ...inside, kills: 600, online: true, receipt: { arenas: arenas(20, { boss: true }) } }),
      run(A, { created_at: "2026-12-19T10:00:00Z", kills: 99999 }),   // before it began
    ],
  });
  const before = await eventMissions(db, WS, A, [A, B], T("2026-12-19T12:00:00Z"));
  assert.deepEqual(before, []);
  const at = T("2026-12-23T12:00:00Z");
  const m = await eventMissions(db, WS, A, [A, B], at);
  const by = Object.fromEntries(m.map((x) => [x.id, x]));
  assert.deepEqual(by["ev-kills"], { id: "ev-kills", progress: 2000, done: true });   // 2,100 capped at its target
  assert.deepEqual(by["ev-clean"], { id: "ev-clean", progress: 25, done: true });
  assert.deepEqual(by["ev-online"], { id: "ev-online", progress: 20, done: true });
  assert.deepEqual(by["ev-boss"], { id: "ev-boss", progress: 10, done: true });
  assert.deepEqual(by["ev-daily"], { id: "ev-daily", progress: 0, done: false });
  const paid = db.rows("ledger").filter((l) => l.kind === "event");
  assert.deepEqual(paid.map((l) => [l.ref, l.amount, l.season, l.status]).sort(), [
    // Four times the first pay (the Season Shop Rework, 2026-12-11: the missions keep their worth on the steep ladder).
    ["event:ev-boss:" + WS, 800000, 1, "paid"], ["event:ev-clean:" + WS, 800000, 1, "paid"],
    ["event:ev-kills:" + WS, 600000, 1, "paid"], ["event:ev-online:" + WS, 800000, 1, "paid"],
  ]);
  assert.equal(db.rows("owned").filter((o) => o.via === "event").length, 0);  // not every mission yet
  // Asked again: nothing paid twice. Then the rest done: the event's title and badge.
  await eventMissions(db, WS, A, [A, B], at);
  assert.equal(db.rows("ledger").filter((l) => l.kind === "event").length, 4);
  for (let d = 0; d < 7; d++) db.rows("runs").push(run(A, { created_at: `2026-12-2${d}T10:00:00Z`, day: `2026-12-2${d}` }));
  db.rows("runs").push(run(A, { ...inside, board: "style", total: 100000 }));
  const all = await eventMissions(db, WS, A, [A, B], at);
  assert.ok(all.every((x) => x.done));
  assert.deepEqual(db.rows("owned").filter((o) => o.via === "event").map((o) => o.item).sort(), ["w26-badge-snow", "w26-title-winter"]);
  assert.equal(db.rows("ledger").filter((l) => l.kind === "event").length, 6);
});

test("a missed event never comes back: a mission finished by runs sent a week after its end is not paid", async () => {
  const db = world({ runs: [run(C, { created_at: "2027-01-05T10:00:00Z", kills: 5000 })] });
  const late = await eventMissions(db, WC, C, [C], T("2027-01-20T00:00:00Z"));
  assert.deepEqual(late.find((x) => x.id === "ev-kills"), { id: "ev-kills", progress: 2000, done: false });
  assert.equal(db.rows("ledger").length, 0);
  const inTime = await eventMissions(db, WC, C, [C], T("2027-01-08T00:00:00Z"));
  assert.equal(inTime.find((x) => x.id === "ev-kills")!.done, true);
});

test("claims: each id at the highest tier either PC sent, with its points", async () => {
  const db = world();
  await storeClaims(db, WS, { "car-kills": 3, "feat-flawless": 1 }, T("2026-12-10T12:00:00Z"));
  await storeClaims(db, WS, { "car-kills": 1, "car-runs": 2 }, T("2026-12-10T12:01:00Z"));  // the Deck, behind
  const rows = Object.fromEntries(db.rows("ach_claims").map((r) => [r.id, [r.tier, r.points]]));
  assert.deepEqual(rows, { "car-kills": [3, 45], "feat-flawless": [1, PC["feat-flawless"][0] === "gold" ? 50 : POINTS[PC["feat-flawless"][0]]], "car-runs": [2, 20] });
});

test("the state answer carries achievements: earned, rarity, missions and points; a failure leaves it null", async () => {
  const pc: PlayerRow = { id: A, name: "Robo", steam_id: S, tag: "RM-AAAAA", blocked: false };
  const db = world({ runs: [run(A, { total: 900 })] });
  db.rows("ach_claims").push({ wallet: WC, id: "car-kills", tier: 1, points: 10 });
  db.rpcs.season_totals = () => [{ balance: 0, earned: 0, lifetime: 0, held: 0, today: 0, today_points: 0 }];
  db.rpcs.season_eur = () => 0;
  db.rpcs.season_current = () => [];
  const now = T("2026-12-10T12:00:00Z");
  const part = await achievementsPart(db, pc, [A, B], { "car-kills": 2 }, now);
  assert.deepEqual(part.earned.map((e) => [e.id, e.times]).sort(), [["lad-champ", 1], ["lad-podium", 1], ["lad-ten", 1]]);
  assert.equal(part.points, 20 + 100 + 50 + 25);
  assert.equal(part.players, 2);
  assert.equal(part.rarity["car-kills"], 1);
  assert.equal(part.rarity["lad-champ"], 0.5);
  assert.deepEqual(part.missions, []);  // the winter event begins on the 20th

  const a = await seasonAction(db, pc, { action: "state", claims: { "car-runs": 1 } }, "https://x", now);
  assert.equal(a.status, 200);
  assert.equal((a.body as any).achievements.points, 20 + 10 + 175);
  delete db.rpcs.ach_rarity;
  const b = await seasonAction(db, pc, { action: "state" }, "https://x", now);
  assert.equal(b.status, 200);
  assert.equal((b.body as any).achievements, null);
});
