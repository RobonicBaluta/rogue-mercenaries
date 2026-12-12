// The Season Shop's rules (functions/_shared/season.ts): node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  checkAuthBody, contractRef, CROCKFORD, currentSeason, drawContracts, earnedBy, findTag, fnv1a32, functionUrl, type Goal, grouped,
  isFirstDaily, isoWeek, makeLinkCode, makeTag, normalTag, parseKofi, payFor, pointsOf, progressOf, returnTo, sameSecret,
  type Season, shownFinishes, STEAM_OPENID, steamLoginUrl, steamReturn, steamSaysValid, TAG, tierOf, walletOf, weekBounds,
  type WeekRun,
} from "../functions/_shared/season.ts";
import { CATALOGUE, CONTRACTS, RULES, TIERS } from "../functions/_shared/season_data.ts";
import { BASE, KOFI, kofiBody, LINK, STEAM_ID, steamBack } from "./support/season_fixtures.ts";

const T = (iso: string) => Date.parse(iso);

// ---- the generated data -------------------------------------------------------------------------------------------

test("season_data.ts matches configs/season.json (run scripts/season_sync.py after changing it)", () => {
  const cfg = JSON.parse(readFileSync(new URL("../../../configs/season.json", import.meta.url), "utf8"));
  assert.deepEqual({ ...RULES }, cfg.rules);
  assert.deepEqual(TIERS.map((t) => [t.id, t.eur]), cfg.tiers.map((t: any) => [t.id, t.eur]));
  assert.deepEqual(CATALOGUE.map((c) => c.item), cfg.items.map((i: any) => i.id));
  assert.deepEqual(CONTRACTS.tiers.map((t) => [t.slot, t.id, t.reward, t.goals.length]),
    cfg.contracts.tiers.map((t: any) => [t.slot, t.id, t.reward, t.goals.length]));
  const summit = CATALOGUE.find((c) => c.kind === "set")!;
  assert.equal(summit.price, 100000000);
  for (const g of summit.grants) assert.equal(CATALOGUE.find((c) => c.item === g)!.hidden, true);
  for (const c of CATALOGUE) assert.equal(c.hidden, c.price === null);
  for (const c of CATALOGUE) assert.equal(c.kind === "finish", c.gun !== null && c.finish !== null);
});

test("the steep ladder (the Season Shop Rework, 2026-12-11)", () => {
  const price = (kind: string) => [...new Set(CATALOGUE.filter((c) => c.kind === kind && !c.hidden && c.item !== "w1-plate-shimmer").map((c) => c.price))];
  assert.deepEqual(price("badge"), [600000]);
  assert.deepEqual(price("colour"), [1200000]);
  assert.deepEqual(price("title"), [2500000]);
  assert.deepEqual(price("plate"), [6000000]);
  assert.equal(CATALOGUE.find((c) => c.item === "w1-plate-shimmer")!.price, 25000000);
  for (const c of CATALOGUE.filter((c) => c.kind === "finish" && !c.hidden)) assert.equal(c.price, c.finish === "gold" ? 32000000 : 8000000);
  // The two drops: the M92F and the knife on day one, the L.Hawk and the AK-74 from 1 February.
  const from = (gun: string) => [...new Set(CATALOGUE.filter((c) => c.gun === gun && !c.hidden).map((c) => c.from))];
  assert.deepEqual(from("m92f"), ["2026-12-11T00:00:00Z"]);
  assert.deepEqual(from("knife"), ["2026-12-11T00:00:00Z"]);
  assert.deepEqual(from("lhawk"), ["2027-02-01T00:00:00Z"]);
  assert.deepEqual(from("ak74"), ["2027-02-01T00:00:00Z"]);
  const uro = CATALOGUE.find((c) => c.item === "w1-fin-m92f-uroboros")!;
  assert.equal(uro.hidden, true);
  assert.deepEqual(uro.earn, { boss: "Volcano", ascension: 10 });
});

// ---- tags and wallets ---------------------------------------------------------------------------------------------

test("tags: RM- and five Crockford characters, every byte a valid one", () => {
  assert.equal(CROCKFORD.length, 32);
  for (const c of "ILOU") assert.ok(!CROCKFORD.includes(c));
  assert.equal(makeTag(new Uint8Array([0, 1, 10, 31, 32])), "RM-01AZ0");
  for (let i = 0; i < 256; i++) assert.match(makeTag(new Uint8Array([i, 255 - i, i ^ 0x55, i >> 1, (i * 7) & 255])), TAG);
  const seen = new Set<string>();
  for (let i = 0; i < 256; i++) seen.add(makeTag(new Uint8Array([i, 0, 0, 0, 0]))[3]);
  assert.equal(seen.size, 32);
});

test("a typed tag: case ignored, dash optional, look-alikes read as digits, U refused", () => {
  assert.equal(normalTag("RM-7K2QX"), "RM-7K2QX");
  assert.equal(normalTag(" rm-7k2qx "), "RM-7K2QX");
  assert.equal(normalTag("rm7k2qx"), "RM-7K2QX");
  assert.equal(normalTag("RM-IL0O1"), "RM-11001");
  assert.equal(normalTag("RM-7K2QU"), null);
  assert.equal(normalTag("RM-7K2Q"), null);
  assert.equal(normalTag("RM-7K2QXX"), null);
  assert.equal(normalTag(42), null);
});

test("the tag in a Ko-fi message: the first one, not inside a longer word", () => {
  assert.equal(findTag("Keep it up! My tag: rm-7k2qx, cheers"), "RM-7K2QX");
  assert.equal(findTag("RM7K2QX"), "RM-7K2QX");
  assert.equal(findTag("first RM-AAAAA then RM-BBBBB"), "RM-AAAAA");
  assert.equal(findTag("WARM-12345 is not a tag"), null);
  assert.equal(findTag("RM-123456 is too long"), null);
  assert.equal(findTag("RM-UUUUU no, RM-22222 yes"), "RM-22222");
  assert.equal(findTag("(RM-ABCDE)"), "RM-ABCDE");
  assert.equal(findTag(""), null);
  assert.equal(findTag(null), null);
});

test("wallets: s:<steam> once linked, else p:<player>", () => {
  assert.equal(walletOf({ id: "3f2b8c1e-9a4d-4e7f-b1c2-0d9e8f7a6b5c", steam_id: null }), "p:3f2b8c1e-9a4d-4e7f-b1c2-0d9e8f7a6b5c");
  assert.equal(walletOf({ id: "3f2b8c1e-9a4d-4e7f-b1c2-0d9e8f7a6b5c", steam_id: "76561198000000001" }), "s:76561198000000001");
});

test("the current season: from its start, up to (not at) its end", () => {
  const s: Season[] = [
    { id: 1, name: "Winter", year: 2026, starts_at: "2026-12-10T00:00:00Z", ends_at: "2027-03-01T00:00:00Z", test: true },
    { id: 2, name: "Spring", year: 2027, starts_at: "2027-03-01T00:00:00Z", ends_at: "2027-06-01T00:00:00Z", test: true },
  ];
  assert.equal(currentSeason(s, T("2026-12-09T23:59:59Z")), null);
  assert.equal(currentSeason(s, T("2026-12-10T00:00:00Z"))!.id, 1);
  assert.equal(currentSeason(s, T("2027-02-28T23:59:59.999Z"))!.id, 1);
  assert.equal(currentSeason(s, T("2027-03-01T00:00:00Z"))!.id, 2);
  assert.equal(currentSeason(s, T("2027-06-01T00:00:00Z")), null);
  assert.equal(currentSeason([], T("2026-12-10T00:00:00Z")), null);
});

// ---- pay ----------------------------------------------------------------------------------------------------------

const base = { points: 100000, board: "runs", online: false, players: 1, firstDaily: false, paidToday: 0, pointsToday: 0 };

test("points: the Ascension-raised score on the runs board, the total on daily and style", () => {
  assert.equal(pointsOf({ board: "runs", total: 50000, ranked: 85000 }), 85000);
  assert.equal(pointsOf({ board: "runs", total: 50000, ranked: null }), 50000);
  assert.equal(pointsOf({ board: "daily", total: 50000, ranked: 50000 }), 50000);
  assert.equal(pointsOf({ board: "style", total: 21000, ranked: 99999 }), 21000);
  assert.equal(pointsOf({ board: "runs", total: -5, ranked: -5 }), 0);
});

test("pay: points 1 to 1; a first daily x2; an online two-player run x1.10, rounded down", () => {
  assert.deepEqual(payFor(base), { amount: 100000, status: "paid", note: "", why: "" });
  assert.equal(payFor({ ...base, board: "daily", firstDaily: true }).amount, 200000);
  assert.match(payFor({ ...base, board: "daily", firstDaily: true }).note, /first daily x2/);
  assert.equal(payFor({ ...base, board: "daily", firstDaily: false }).amount, 100000);
  assert.equal(payFor({ ...base, board: "runs", firstDaily: true }).amount, 100000); // only a daily doubles
  assert.equal(payFor({ ...base, points: 123457, online: true, players: 2 }).amount, 135802); // 135,802.7
  assert.equal(payFor({ ...base, points: 10, online: true, players: 2 }).amount, 11);
  assert.equal(payFor({ ...base, points: 9, online: true, players: 2 }).amount, 9); // 9.9
  assert.equal(payFor({ ...base, online: true, players: 1 }).amount, 100000); // online alone is not two players
  assert.match(payFor({ ...base, online: true, players: 2 }).note, /online x1\.1/);
  assert.equal(payFor({ ...base, points: 0 }).amount, 0);
});

test("the day's limit: what fits under 2,000,000 in full, the rest at 25%, exactly at the edge", () => {
  assert.equal(payFor({ ...base, paidToday: 1900000, points: 100000 }).amount, 100000); // exactly reaches the limit
  assert.equal(payFor({ ...base, paidToday: 1900000, points: 100000 }).note, "");
  assert.equal(payFor({ ...base, paidToday: 1900000, points: 100001 }).amount, 100000); // 1 over: 0.25 rounds down
  assert.equal(payFor({ ...base, paidToday: 1900000, points: 100004 }).amount, 100001);
  assert.match(payFor({ ...base, paidToday: 1900000, points: 100004 }).note, /past the day's 2,000,000 at 25%/);
  assert.equal(payFor({ ...base, paidToday: 2000000, points: 100000 }).amount, 25000);
  assert.equal(payFor({ ...base, paidToday: 2500000, points: 100000 }).amount, 25000);
  assert.equal(payFor({ ...base, paidToday: 0, points: 2000000 }).amount, 2000000);
  // The bonus counts before the cut: a first daily of 1,200,000 pays 2,400,000 = 2,000,000 + 400,000 x 25%.
  assert.equal(payFor({ ...base, board: "daily", firstDaily: true, points: 1200000 }).amount, 2100000);
});

test("review: held over 1,000,000 points in a run or 3,000,000 in the day (this run's included), never at", () => {
  assert.equal(payFor({ ...base, points: 1000000 }).status, "paid");
  const big = payFor({ ...base, points: 1000001 });
  assert.equal(big.status, "held");
  assert.equal(big.amount, 1000001); // the amount still waits in the row
  assert.match(big.why, /a run over 1,000,000 points/);
  assert.equal(payFor({ ...base, points: 500000, pointsToday: 2500000 }).status, "paid"); // exactly 3,000,000
  const day = payFor({ ...base, points: 500001, pointsToday: 2500000 });
  assert.equal(day.status, "held");
  assert.match(day.why, /over 3,000,000 points today/);
  // The review reads points, not pay: a doubled daily of 600,000 pays 1,200,000 but is not held.
  assert.equal(payFor({ ...base, board: "daily", firstDaily: true, points: 600000 }).status, "paid");
});

test("the first daily of a day: none of the wallet's dailies of that day came before it", () => {
  assert.equal(isFirstDaily(10, "2026-12-10", []), true);
  assert.equal(isFirstDaily(10, "2026-12-10", [{ id: 7, day: "2026-12-10" }]), false);
  assert.equal(isFirstDaily(10, "2026-12-10", [{ id: 7, day: "2026-12-09" }]), true);
  assert.equal(isFirstDaily(10, "2026-12-10", [{ id: 12, day: "2026-12-10" }]), true);
});

// ---- contracts ----------------------------------------------------------------------------------------------------

test("ISO weeks (UTC), around the new year", () => {
  const cases: [string, string][] = [
    ["2026-12-10T12:00:00Z", "2026-W50"], ["2026-12-28T00:00:00Z", "2026-W53"], ["2026-12-31T23:59:59Z", "2026-W53"],
    ["2027-01-01T00:00:00Z", "2026-W53"], ["2027-01-03T23:59:59.999Z", "2026-W53"], ["2027-01-04T00:00:00Z", "2027-W01"],
    ["2024-12-30T00:00:00Z", "2025-W01"], ["2021-01-03T12:00:00Z", "2020-W53"], ["2020-12-31T00:00:00Z", "2020-W53"],
    ["2026-01-01T00:00:00Z", "2026-W01"], ["2025-12-29T00:00:00Z", "2026-W01"],
  ];
  for (const [at, week] of cases) assert.equal(isoWeek(T(at)), week, at);
});

test("a week's bounds: Monday 00:00 UTC to the next Monday; weeks that do not exist", () => {
  assert.deepEqual(weekBounds("2026-W50"), { start: T("2026-12-07T00:00:00Z"), end: T("2026-12-14T00:00:00Z") });
  assert.deepEqual(weekBounds("2026-W53"), { start: T("2026-12-28T00:00:00Z"), end: T("2027-01-04T00:00:00Z") });
  assert.deepEqual(weekBounds("2025-W01"), { start: T("2024-12-30T00:00:00Z"), end: T("2025-01-06T00:00:00Z") });
  assert.equal(weekBounds("2025-W53"), null); // 2025 has 52 weeks
  assert.equal(weekBounds("2026-W00"), null);
  assert.equal(weekBounds("2026-50"), null);
  for (const w of ["2026-W01", "2026-W50", "2026-W53", "2027-W01", "2020-W53"]) assert.equal(isoWeek(weekBounds(w)!.start), w);
});

test("FNV-1a 32: the reference values", () => {
  assert.equal(fnv1a32(""), 0x811c9dc5);
  assert.equal(fnv1a32("a"), 0xe40c292c);
  assert.equal(fnv1a32("foobar"), 0xbf9cf968);
  assert.equal(fnv1a32("1:2026-W50"), 619578589);
  assert.equal(fnv1a32("2:2026-W50"), 847286090);
  assert.equal(fnv1a32("3:2026-W50"), 548045259);
});

test("the week's draw is pinned (every server and test agrees): easy 250,000, medium 750,000, hard 2,000,000", () => {
  const ids = (w: string) => drawContracts(w).map((g) => `${g.tier}:${g.kind}:${g.id}`);
  assert.deepEqual(ids("2026-W50"), ["easy:online:online", "medium:boss:Monarch Room", "hard:boss:Volcano"]);
  assert.deepEqual(ids("2026-W51"), ["easy:daily:daily", "medium:boss:Bridge Deck", "hard:finish:marathon"]);
  assert.deepEqual(ids("2026-W53"), ["easy:arenas_as:barry", "medium:finish:long", "hard:online:online"]);
  assert.deepEqual(ids("2027-W09"), ["easy:arenas_as:piers", "medium:finish:long", "hard:finish:marathon"]);
  assert.deepEqual(drawContracts("2026-W51").map((g) => [g.slot, g.text, g.target, g.reward, g.ascension]), [
    [1, "Score 50,000 in a daily", 50000, 250000, 0],
    [2, "Beat Uroboros Aheri", 1, 750000, 0],
    [3, "Finish a Marathon at Ascension 5", 1, 2000000, 5],
  ]);
  assert.equal(drawContracts("2026-W53")[0].text, "Clear 12 arenas as Barry");
  assert.equal(drawContracts("2026-W53")[2].text, "Clear 20 arenas online");
  // No goal a Short run meets by itself: the arena-4 bosses and the Short length are in no pool.
  for (const tier of CONTRACTS.tiers) {
    for (const g of tier.goals) {
      assert.notEqual(g.map, "Furnace Facility");
      assert.notEqual(g.map, "Mining Area");
      assert.notEqual(g.map, "Experimental Facility (Campaign)");
      assert.notEqual(g.length, "short");
    }
  }
  assert.equal(contractRef("2026-W50", 2, "s:76561198000000001"), "contract:2026-W50:2:s:76561198000000001");
});

function run(over: Partial<WeekRun> = {}): WeekRun {
  return {
    board: "runs", character: "chris", length: "short", online: false, completed: false, arenas_cleared: 0, total: 0, ascension: 0,
    arenas: [], ...over,
  };
}

test("contract progress from the week's runs", () => {
  const goal = (kind: any, id: string, target: number, ascension = 0): Goal => ({ slot: 1, tier: "easy", kind, id, text: "", target, reward: 250000, ascension });
  const arenas = goal("arenas_as", "barry", 12);
  assert.equal(progressOf(arenas, [run({ character: "barry", arenas_cleared: 5 }), run({ character: "chris", arenas_cleared: 9 })]), 5);
  assert.equal(progressOf(arenas, [run({ character: "barry", arenas_cleared: 8 }), run({ character: "barry", arenas_cleared: 8 })]), 12);
  const online = goal("online", "online", 6);
  assert.equal(progressOf(online, [run({ online: true, arenas_cleared: 4 }), run({ online: false, arenas_cleared: 9 })]), 4);
  const boss = goal("boss", "Furnace Facility", 1);
  const arena = (map: string, isBoss: boolean, cleared: boolean) => ({ n: 1, map, boss: isBoss, cleared });
  assert.equal(progressOf(boss, [run({ arenas: [arena("Furnace Facility", true, false)] })]), 0); // died to it
  assert.equal(progressOf(boss, [run({ arenas: [arena("Furnace Facility", false, true)] })]), 0); // not a boss arena
  assert.equal(progressOf(boss, [run({ arenas: [arena("Volcano", true, true)] })]), 0);
  assert.equal(progressOf(boss, [run({ arenas: null }), run({ arenas: [arena("Village", false, true), arena("Furnace Facility", true, true)] })]), 1);
  const finish = goal("finish", "marathon", 1);
  assert.equal(progressOf(finish, [run({ length: "marathon", completed: false }), run({ length: "long", completed: true })]), 0);
  assert.equal(progressOf(finish, [run({ length: "marathon", completed: true })]), 1);
  const hard = goal("finish", "marathon", 1, 5);
  assert.equal(progressOf(hard, [run({ length: "marathon", completed: true, ascension: 4 })]), 0);
  assert.equal(progressOf(hard, [run({ length: "marathon", completed: true, ascension: null })]), 0);
  assert.equal(progressOf(hard, [run({ length: "marathon", completed: true, ascension: 5 })]), 1);
  assert.equal(progressOf(hard, [run({ length: "marathon", completed: false, ascension: 9 })]), 0);
  const daily = goal("daily", "daily", 50000);
  assert.equal(progressOf(daily, [run({ board: "daily", total: 49999 }), run({ board: "runs", total: 90000 })]), 49999);
  assert.equal(progressOf(daily, [run({ board: "daily", total: 50000 })]), 50000);
  const style = goal("style", "style", 20000);
  assert.equal(progressOf(style, [run({ board: "style", total: 25000 })]), 20000);
});

test("a run earns the Uroboros M92F: Uroboros Wesker's arena cleared at Ascension 10 or higher", () => {
  const volcano = (cleared: boolean, boss = true) => ({ n: 12, map: "Volcano", boss, cleared });
  const ids = (r: { arenas?: unknown; ascension?: unknown }) => earnedBy(r, 1).map((c) => c.item);
  assert.deepEqual(ids({ arenas: [volcano(true)], ascension: 10 }), ["w1-fin-m92f-uroboros"]);
  assert.deepEqual(ids({ arenas: [volcano(true)], ascension: 15 }), ["w1-fin-m92f-uroboros"]);
  assert.deepEqual(ids({ arenas: [volcano(true)], ascension: 9 }), []);
  assert.deepEqual(ids({ arenas: [volcano(true)] }), []);
  assert.deepEqual(ids({ arenas: [volcano(false)], ascension: 12 }), []);
  assert.deepEqual(ids({ arenas: [volcano(true, false)], ascension: 12 }), []);
  assert.deepEqual(ids({ arenas: "no", ascension: 12 }), []);
  assert.deepEqual(earnedBy({ arenas: [volcano(true)], ascension: 10 }, 2), []); // another season's item
});

test("a look's finishes as shown: owned items on known-looking guns only", () => {
  const have = new Set(["w1-fin-m92f-gold", "w1-fin-knife-chrome"]);
  assert.deepEqual(shownFinishes({ m92f: "w1-fin-m92f-gold", knife: "w1-fin-knife-chrome", ak74: "w1-fin-ak74-gold" }, have),
    { m92f: "w1-fin-m92f-gold", knife: "w1-fin-knife-chrome" });
  assert.deepEqual(shownFinishes({ "M92F!": "w1-fin-m92f-gold" }, have), {});
  assert.deepEqual(shownFinishes(null, have), {});
  assert.deepEqual(shownFinishes(["w1-fin-m92f-gold"], have), {});
  assert.deepEqual(shownFinishes({ m92f: 7 }, have), {});
});

// ---- supporters ---------------------------------------------------------------------------------------------------

test("tiers from EUR totals: the highest reached and the next", () => {
  assert.equal(tierOf(0), null);
  assert.deepEqual(tierOf(4.99), { id: null, name: null, eur: 4.99, next_id: "bronze", next_eur: 5 });
  assert.deepEqual(tierOf(5), { id: "bronze", name: "Bronze", eur: 5, next_id: "silver", next_eur: 10 });
  assert.deepEqual(tierOf(12.5), { id: "silver", name: "Silver", eur: 12.5, next_id: "gold", next_eur: 15 });
  assert.deepEqual(tierOf(25), { id: "diamond", name: "Diamond", eur: 25, next_id: null, next_eur: null });
  assert.equal(tierOf(300)!.id, "diamond");
});

test("Ko-fi: the form's data field parsed, the email never kept", () => {
  const p = parseKofi(kofiBody());
  assert.ok(typeof p === "object");
  if (typeof p !== "object") return;
  assert.equal(p.id, "00000000-1111-2222-3333-444444444444");
  assert.equal(p.at, "2026-12-10T16:10:46.000Z");
  assert.equal(p.amount, "5.00");
  assert.equal(p.currency, "EUR");
  assert.equal(p.kind, "Donation");
  assert.equal(p.monthly, false);
  assert.equal(p.public, true);
  assert.equal(p.from_name, "Jo Example");
  assert.equal(p.token, KOFI.verification_token);
  assert.equal(findTag(p.message), "RM-7K2QX");
  assert.ok(!("email" in p.raw) && !("verification_token" in p.raw) && !("shipping" in p.raw));
  assert.ok(!JSON.stringify(p.raw).includes("jo.example"));
  assert.equal(p.raw.message_id, KOFI.message_id);
});

test("Ko-fi: percent-encoded bodies, a monthly payment, a shop order's address dropped", () => {
  const body = "data=" + encodeURIComponent(JSON.stringify({ ...KOFI, type: "Subscription", is_subscription_payment: true, amount: "3", tier_name: "Bronze" }));
  const p = parseKofi(body);
  assert.ok(typeof p === "object" && p.monthly && p.amount === "3.00" && p.kind === "Subscription");
  const shop = parseKofi(kofiBody({ type: "Shop Order", shipping: { full_name: "Jo", street_address: "1 Road" } }));
  assert.ok(typeof shop === "object" && !("shipping" in shop.raw));
  const nullMessage = parseKofi(kofiBody({ message: null, from_name: null }));
  assert.ok(typeof nullMessage === "object" && nullMessage.message === "" && nullMessage.from_name === "");
});

test("Ko-fi: refusals", () => {
  assert.equal(parseKofi(""), "no data field");
  assert.equal(parseKofi("data=%7Bnot"), "data is not JSON");
  assert.equal(parseKofi("data=" + encodeURIComponent("[1]")), "data is not an object");
  assert.equal(parseKofi(kofiBody({ kofi_transaction_id: "" })), "no kofi_transaction_id");
  assert.equal(parseKofi(kofiBody({ verification_token: undefined })), "no verification_token");
  assert.equal(parseKofi(kofiBody({ amount: "five" })), "bad amount");
  assert.equal(parseKofi(kofiBody({ amount: "-5.00" })), "bad amount");
  assert.equal(parseKofi(kofiBody({ timestamp: "yesterday" })), "bad timestamp");
  assert.ok(sameSecret("abc", "abc") && !sameSecret("abc", "abd") && !sameSecret("abc", "abcd"));
});

// ---- Steam OpenID -------------------------------------------------------------------------------------------------

test("the Steam sign-in URL: OpenID 2.0 checkid_setup, identifier_select, our return_to and realm", () => {
  assert.equal(LINK, "https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/steam-link");
  assert.equal(functionUrl(BASE + "/", "steam-link"), LINK);
  const u = new URL(steamLoginUrl(LINK, "ABCD2345"));
  assert.equal(u.origin + u.pathname, STEAM_OPENID);
  assert.equal(u.searchParams.get("openid.ns"), "http://specs.openid.net/auth/2.0");
  assert.equal(u.searchParams.get("openid.mode"), "checkid_setup");
  assert.equal(u.searchParams.get("openid.claimed_id"), "http://specs.openid.net/auth/2.0/identifier_select");
  assert.equal(u.searchParams.get("openid.identity"), "http://specs.openid.net/auth/2.0/identifier_select");
  assert.equal(u.searchParams.get("openid.return_to"), LINK + "?c=ABCD2345&back=1");
  assert.equal(u.searchParams.get("openid.realm"), BASE);
});

test("Steam's answer: accepted only from Steam's endpoint, for our page, with a signed 17-digit id", () => {
  const expected = returnTo(LINK, "ABCD2345");
  assert.deepEqual(steamReturn(steamBack("ABCD2345"), expected), { steamId: STEAM_ID });
  const bad = (over: Record<string, string | null>) => {
    const r = steamReturn(steamBack("ABCD2345", over), expected);
    return "error" in r ? r.error : "accepted";
  };
  assert.equal(bad({ "openid.op_endpoint": "https://evil.example/openid/login" }), "not Steam's answer");
  assert.equal(bad({ "openid.op_endpoint": "https://steamcommunity.com.evil.example/openid/login" }), "not Steam's answer");
  assert.equal(bad({ "openid.return_to": "https://evil.example/?c=ABCD2345&back=1" }), "an answer for another page");
  assert.equal(bad({ "openid.return_to": returnTo(LINK, "ZZZZ2345") }), "an answer for another page");
  assert.equal(bad({ "openid.claimed_id": "https://steamcommunity.com/openid/id/123", "openid.identity": "https://steamcommunity.com/openid/id/123" }), "no Steam id in the answer");
  assert.equal(bad({ "openid.claimed_id": "https://evil.example/openid/id/76561198012345678" }), "no Steam id in the answer");
  assert.equal(bad({ "openid.identity": "https://steamcommunity.com/openid/id/76561198099999999" }), "the identity is not the claimed id");
  assert.equal(bad({ "openid.signed": "signed,op_endpoint,identity,return_to,response_nonce" }), "claimed_id is not signed");
  assert.equal(bad({ "openid.sig": null }), "no signature");
  assert.equal(bad({ "openid.mode": "cancel" }), "the sign-in was cancelled");
  assert.equal(bad({ "openid.mode": "checkid_setup" }), "not a sign-in answer");
  assert.equal(bad({ "openid.ns": "http://openid.net/signon/1.1" }), "not an OpenID 2.0 answer");
});

test("check_authentication: every openid field back to Steam, the mode replaced; is_valid read", () => {
  const form = new URLSearchParams(checkAuthBody(steamBack("ABCD2345")));
  assert.equal(form.get("openid.mode"), "check_authentication");
  assert.equal(form.get("openid.sig"), "c2lnbmF0dXJl");
  assert.equal(form.get("openid.claimed_id"), `https://steamcommunity.com/openid/id/${STEAM_ID}`);
  assert.equal(form.get("c"), null);
  assert.equal(form.get("back"), null);
  assert.equal([...form.keys()].filter((k) => k === "openid.mode").length, 1);
  assert.ok(steamSaysValid("ns:http://specs.openid.net/auth/2.0\nis_valid:true\n"));
  assert.ok(!steamSaysValid("ns:http://specs.openid.net/auth/2.0\nis_valid:false\n"));
  assert.ok(!steamSaysValid("<html>is_valid:true</html>"));
});

test("link codes: eight characters a player can read", () => {
  for (let i = 0; i < 256; i++) assert.match(makeLinkCode(new Uint8Array(8).fill(i)), /^[A-HJ-NP-Z2-9]{8}$/);
  assert.equal(grouped(2000000), "2,000,000");
  assert.equal(grouped(999), "999");
});
