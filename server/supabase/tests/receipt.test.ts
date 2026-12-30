// The server's checks on a run's record (functions/_shared/receipt.ts): node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { ascensionOf, cleanName, LIMITS, refusal, refusedRun, utcDay, weekOf } from "../functions/_shared/receipt.ts";

const NOW = Date.parse("2026-12-02T10:00:00Z");
const VERSIONS = new Set(["0.3.5"]);

// A record as the mod writes it (rm::SerializeReceipt's fields): one arena cleared, a fall in the second.
function record(over: Record<string, unknown> = {}) {
  return {
    schema: 1, board: "runs", day: "", run: "run_0007", seed: "18446744073709551615", character: "chris", skin: "chris_bsaa",
    length: "short", players: 1, online: false, endless: false, perks: ["chris_pocket_grenades"],
    arenas: [
      { n: 1, map: "Village", boss: false, seconds: 120, kills: 40, hits: 2, score: 9000, cleared: true },
      { n: 2, map: "The Mines", boss: false, seconds: 30, kills: 5, hits: 6, score: 1200, cleared: false },
    ],
    total: 10200, arenas_cleared: 1, arena_count: 4, seconds: 150, kills: 45, completed: false, end_reason: "died",
    version: "0.3.5", unlocked: false, developer: false, ...over,
  };
}

test("a plausible record passes", () => {
  assert.equal(refusal(record(), NOW, VERSIONS), null);
});

test("a run's Ascension level: 0 to 30 on the run boards, none on the daily or style boards", () => {
  assert.equal(refusal(record({ ascension: 7 }), NOW, VERSIONS), null);
  assert.equal(refusal(record({ ascension: 0 }), NOW, VERSIONS), null);
  assert.equal(ascensionOf(record()), 0);  // a record before 0.3.7: level 0
  assert.equal(ascensionOf(record({ ascension: 15 })), 15);
  assert.match(refusal(record({ ascension: -1 }), NOW, VERSIONS)!, /bad ascension/);
  assert.match(refusal(record({ ascension: 31 }), NOW, VERSIONS)!, /bad ascension/);
  assert.match(refusal(record({ ascension: 2.5 }), NOW, VERSIONS)!, /bad ascension/);
  assert.match(refusal(record({ board: "style", ascension: 3 }), NOW, VERSIONS)!, /without levels/);
});

test("an unknown version, the unlocked package and developer settings never post", () => {
  assert.match(refusal(record({ version: "0.3.4" }), NOW, VERSIONS)!, /version/);
  assert.match(refusal(record({ unlocked: true }), NOW, VERSIONS)!, /unlocked/);
  assert.match(refusal(record({ developer: true }), NOW, VERSIONS)!, /developer/);
  assert.match(refusal(record({ schema: 2 }), NOW, VERSIONS)!, /schema/);
  assert.match(refusal("text", NOW, VERSIONS)!, /not a record/);
});

test("a run with Enhanced Movement posts as any run; its flag is a yes or no (the Enhanced Movement in runs workshop)", () => {
  assert.equal(refusal(record({ enhanced_movement: true }), NOW, VERSIONS), null);
  assert.equal(refusal(record({ enhanced_movement: false }), NOW, VERSIONS), null);
  assert.equal(refusal(record(), NOW, VERSIONS), null);  // a record from before it
  assert.match(refusal(record({ enhanced_movement: "yes" }), NOW, VERSIONS)!, /bad flags/);
  assert.match(refusal(record({ enhanced_movement: 1 }), NOW, VERSIONS)!, /bad flags/);
});

test("an online run's pair: its side and its partner's id, on an online record for two only", () => {
  const P = "0f8fad5b-d9cb-469f-a165-70867728950e";
  const online = { players: 2, online: true };
  assert.equal(refusal(record({ ...online, pair: { host: true, partner: P } }), NOW, VERSIONS), null);
  assert.equal(refusal(record({ ...online, pair: { host: false, partner: "" } }), NOW, VERSIONS), null);  // the partner not known
  assert.equal(refusal(record({ ...online }), NOW, VERSIONS), null);  // an online record from before the pair
  assert.match(refusal(record({ ...online, pair: { host: "yes", partner: P } }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ ...online, pair: { host: true, partner: P.toUpperCase() } }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ ...online, pair: { host: true, partner: "Grindin" } }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ ...online, pair: { host: true } }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ ...online, pair: [true, P] }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ ...online, pair: null }), NOW, VERSIONS)!, /bad pair/);
  assert.match(refusal(record({ players: 2, pair: { host: true, partner: P } }), NOW, VERSIONS)!, /not online/);  // split screen
  assert.match(refusal(record({ online: true, pair: { host: true, partner: P } }), NOW, VERSIONS)!, /not online/);  // one player
});

test("DAILY FOR TWO's day: an online record for two on the runs board, of today or a day before (a late record)", () => {
  const online = { players: 2, online: true, pair: { host: true, partner: "" } };
  assert.equal(refusal(record({ ...online, coop_day: "2026-12-02" }), NOW, VERSIONS), null);
  assert.equal(refusal(record({ ...online, coop_day: "2026-12-01" }), NOW, VERSIONS), null);  // sent late: its own day's board
  assert.match(refusal(record({ ...online, coop_day: "2026-12-03" }), NOW, VERSIONS)!, /a day to come/);
  assert.match(refusal(record({ ...online, coop_day: "today" }), NOW, VERSIONS)!, /bad co-op daily/);
  assert.match(refusal(record({ ...online, coop_day: 20261202 }), NOW, VERSIONS)!, /bad co-op daily/);
  assert.match(refusal(record({ ...online, coop_day: "2026-02-30" }), NOW, VERSIONS)!, /bad co-op daily/);  // no such day
  assert.match(refusal(record({ ...online, coop_day: "0000-00-00" }), NOW, VERSIONS)!, /bad co-op daily/);
  assert.match(refusal(record({ coop_day: "2026-12-02" }), NOW, VERSIONS)!, /not online/);  // solo
  assert.match(refusal(record({ players: 2, coop_day: "2026-12-02" }), NOW, VERSIONS)!, /not online/);  // split screen
});

test("a total that is not its arenas', or counts that don't add up, are refused", () => {
  assert.match(refusal(record({ total: 99999 }), NOW, VERSIONS)!, /total/);
  assert.match(refusal(record({ arenas_cleared: 2 }), NOW, VERSIONS)!, /cleared/);
  assert.match(refusal(record({ kills: 10 }), NOW, VERSIONS)!, /kills do not add up/);
  const early = record();
  early.arenas = [{ ...early.arenas[0], cleared: false }, { ...early.arenas[1], cleared: true }];
  assert.match(refusal(early, NOW, VERSIONS)!, /unfinished arena before the last/);
});

// An Endless run that fell in its last arena.
function endless(arenas: number) {
  const list = Array.from({ length: arenas }, (_, i) => ({
    n: i + 1, map: "Public Assembly", boss: (i + 1) % 4 === 0, seconds: 300, kills: 200, hits: 0, score: 90000, cleared: i + 1 < arenas,
  }));
  return record({
    endless: true, length: "endless", ascension: 15, arenas: list, total: 90000 * arenas, arenas_cleared: arenas - 1,
    arena_count: Math.ceil(arenas / 4) * 4, seconds: 300 * arenas, kills: 200 * arenas,
  });
}

test("a long Endless run posts: 80 arenas cleared and the fall in the 81st (Discord 'my record in the clouds')", () => {
  assert.equal(refusal(endless(81), NOW, VERSIONS), null);
  assert.equal(refusal(endless(LIMITS.arenas), NOW, VERSIONS), null);
  assert.match(refusal(endless(LIMITS.arenas + 1), NOW, VERSIONS)!, /bad arenas/);
  assert.match(refusal(record({ arenas: [] }), NOW, VERSIONS)!, /bad arenas/);
});

test("every perk and curse a long run ends with fits", () => {
  const perks = (n: number) => Array.from({ length: n }, (_, i) => `perk_${i}`);
  assert.equal(refusal(record({ perks: perks(13) }), NOW, VERSIONS), null);
  assert.equal(refusal(record({ perks: perks(LIMITS.perks) }), NOW, VERSIONS), null);
  assert.match(refusal(record({ perks: perks(LIMITS.perks + 1) }), NOW, VERSIONS)!, /bad perks/);
});

test("the log's line of a refused run names it, and takes any input", () => {
  assert.deepEqual(JSON.parse(refusedRun(endless(501))), { run: "run_0007", version: "0.3.5", board: "runs", arenas: 501, perks: 1, total: 45090000 });
  const none = { run: null, version: null, board: null, arenas: null, perks: null, total: null };
  assert.deepEqual(JSON.parse(refusedRun({ run: { toString: 1 }, total: { valueOf: 1 }, arenas: "x" })), none);
  assert.deepEqual(JSON.parse(refusedRun(null)), none);
  assert.deepEqual(JSON.parse(refusedRun("text")), none);
});

test("more points than the kills can give, or kills faster than possible, are refused", () => {
  const rich = record();
  rich.arenas[0] = { ...rich.arenas[0], score: 40 * LIMITS.pointsPerKill + LIMITS.bonusPerArena + 1 };
  rich.total = rich.arenas[0].score + rich.arenas[1].score;
  assert.match(refusal(rich, NOW, VERSIONS)!, /more points/);
  const quick = record();
  quick.arenas[0] = { ...quick.arenas[0], seconds: 2 };
  assert.match(refusal(quick, NOW, VERSIONS)!, /faster/);
});

test("a daily counts on its own day, with an hour's grace after midnight UTC", () => {
  const daily = (day: string) => record({ board: "daily", day });
  assert.equal(refusal(daily("2026-12-02"), NOW, VERSIONS), null);
  assert.match(refusal(daily("2026-12-01"), NOW, VERSIONS)!, /today/);
  const justAfter = Date.parse("2026-12-02T00:40:00Z");
  assert.equal(refusal(daily("2026-12-01"), justAfter, VERSIONS), null);
  assert.match(refusal(daily("2026-12-03"), NOW, VERSIONS)!, /today/);
  assert.match(refusal(record({ board: "daily", day: "2026-12-02", players: 2 }), NOW, VERSIONS)!, /daily/);
  assert.match(refusal(record({ day: "2026-12-02" }), NOW, VERSIONS)!, /without days/);
});

test("the weekly boards start on Monday, UTC", () => {
  assert.equal(utcDay(NOW), "2026-12-02");
  assert.equal(weekOf("2026-12-02"), "2026-11-30");
  assert.equal(weekOf("2026-11-30"), "2026-11-30");
  assert.equal(weekOf("2026-12-06"), "2026-11-30");
  assert.equal(weekOf("2026-12-07"), "2026-12-07");
});

test("names are 2 to 24 letters, digits, spaces, dots, dashes or underscores", () => {
  assert.equal(cleanName("  Kijuju   Runner "), "Kijuju Runner");
  assert.equal(cleanName("Señor_Ñ-9"), "Señor_Ñ-9");
  assert.equal(cleanName("x"), null);
  assert.equal(cleanName("<script>"), null);
  assert.equal(cleanName("a".repeat(25)), null);
  assert.equal(cleanName(7), null);
});

test("the record the mod's core writes passes the checks (receipt_from_core.json; tests/test_leaderboard.cpp reads it too)", () => {
  const shared = JSON.parse(readFileSync(new URL("./receipt_from_core.json", import.meta.url), "utf8"));
  assert.equal(refusal(shared, Date.parse("2026-12-02T10:00:00Z"), new Set(["0.3.4b"])), null);
  // Its version must be listed, as every release's is (server/supabase/README.md).
  assert.match(refusal(shared, Date.parse("2026-12-02T10:00:00Z"), new Set(["0.3.4a"]))!, /version/);
});

test("a group record represents one seated player and cannot claim a partner", () => {
  for (const players of [3, 4]) {
    const base = { players, online: true, group_seat: players - 1 };
    assert.equal(refusal(record(base), NOW, VERSIONS), null);
    for (const wrong of [{online:false},{group_seat:players},{group_seat:-1},{group_seat:1.5},{pair:{host:true,partner:""}}]) {
      assert.match(refusal(record({...base,...wrong}), NOW, VERSIONS)!, /group/);
    }
  }
});
