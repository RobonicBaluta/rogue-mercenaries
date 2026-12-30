// Public Rogue lobbies (functions/_shared/lobbies.ts; the Online: The Next Things workshop, 2026-12-19, F1 "post"):
// node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { FakeDb } from "./support/fake_db.ts";
import {
  botLobbies, CLICK_SECONDS, cleanName, clickedLobby, clientKey, deskKeyKnown, hashToken, joinLobby, lobbiesAction, LIVE_SECONDS, MAX_LIVE,
  MAX_PER_CLIENT, parseUp, PING_EVERY, PING_FLOOR, postedLobbies, PUSH_EVERY, steamLobby, steamPerson,
} from "../functions/_shared/lobbies.ts";

const NOW = Date.parse("2026-12-19T21:00:00Z");
// As the game makes it (online_handshake_codec.h LobbyCompatibilityTag): every digit in capitals, the hash's too.
const BUILD = "302E332E3968-302E332E3968-" + "AB".repeat(32);
const OTHER = "302E332E3967-302E332E3967-" + "CD".repeat(32);
// Steam matchmaking lobbies' ids: the same top half (0x01860000), then a number.
const lobbyId = (i: number) => String(0x0186000000000000n + BigInt(i));
const TOKEN = "0123456789abcdef0123456789abcdef";

function up(over: Record<string, unknown> = {}) {
  return {
    action: "up", lobby: "109775242883467522", token: TOKEN, build: BUILD, version: "0.3.9h", test: true, state: "open",
    arena: 0, stage: 0, arenas: 8, ascension: 2, wear: "chris/chris_bsaa", post: true, name: "Host 1", ...over,
  };
}

test("an up keeps the lobby with its token's hash, never the token", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  const a = await lobbiesAction(db, up(), NOW);
  assert.equal(a.status, 200);
  assert.equal(a.body.hosts, 1);
  assert.equal(a.body.joinable, 1);
  const row = db.rows("lobbies")[0];
  assert.equal(row.token_hash, await hashToken(TOKEN));
  assert.ok(!JSON.stringify(db.rows("lobbies")).includes(TOKEN));
  assert.equal(row.name, "Host 1");
  assert.equal(row.wear, "chris/chris_bsaa");
  assert.equal(row.started_at, new Date(NOW).toISOString());
});

test("another token can neither change nor end a lobby", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up(), NOW);
  const other = "f".repeat(32);
  assert.equal((await lobbiesAction(db, up({ token: other, name: "Someone" }), NOW)).status, 403);
  assert.equal((await lobbiesAction(db, { action: "down", lobby: "109775242883467522", token: other }, NOW)).status, 403);
  assert.equal(db.rows("lobbies")[0].name, "Host 1");
  const down = await lobbiesAction(db, { action: "down", lobby: "109775242883467522", token: TOKEN }, NOW);
  assert.equal(down.status, 200);
  assert.equal(down.body.gone, true);
  assert.equal(db.rows("lobbies").length, 0);
});

test("the next up keeps when it started and changes the rest", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up(), NOW);
  await lobbiesAction(db, up({ state: "playing", arena: 3 }), NOW + 60000);
  const row = db.rows("lobbies")[0];
  assert.equal(row.started_at, new Date(NOW).toISOString());
  assert.equal(row.seen_at, new Date(NOW + 60000).toISOString());
  assert.equal(row.state, "playing");
  assert.equal(row.arena, 3);
});

test("the count: open seats by build and version; a lobby unseen 150 s is gone", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up(), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467523", build: OTHER, version: "0.3.9g" }), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467524", state: "playing", arena: 2 }), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467525", state: "full" }), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467526" }), NOW - (LIVE_SECONDS + 1) * 1000);
  const c = await lobbiesAction(db, { action: "count", build: BUILD }, NOW);
  assert.equal(c.status, 200);
  assert.equal(c.body.hosts, 2);
  assert.equal(c.body.joinable, 1);
  assert.equal(c.body.playing, 1);
  assert.deepEqual(c.body.versions, { "0.3.9h": 1, "0.3.9g": 1 });
  const none = await lobbiesAction(db, { action: "count" }, NOW);
  assert.equal(none.body.joinable, 0);
});

test("the bot's list: only lobbies their hosts let it post, a name only with the host's OK", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up(), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467523", post: false, name: "Hidden Name" }), NOW);
  await lobbiesAction(db, up({ lobby: "109775242883467524", name: "" }), NOW + 1000);
  const rows = await postedLobbies(db, NOW + 2000);
  assert.deepEqual(rows.map((r) => r.lobby), ["109775242883467522", "109775242883467524"]);
  assert.equal(rows[1].name, null);
  assert.ok(rows.every((r) => !("token_hash" in r) && !("post" in r)));
  assert.equal(db.rows("lobbies").find((r) => r.lobby === "109775242883467523")!.name, null);  // not posted: no name kept
});

// Project Bingo online (2026-12-25, the user's "browse"): the host's version on the bot's card.
test("Project Bingo: the host's version kept for the bot's card; anything else dropped, never refused", async () => {
  const p = parseUp(up({ bingo: "V3" }));
  assert.ok(typeof p !== "string");
  assert.equal(p.bingo, "V3");
  for (const odd of ["X", "V", "V333", "v3", " V3", 3, null]) {
    const q = parseUp(up({ bingo: odd }));
    assert.ok(typeof q !== "string", JSON.stringify(odd));
    assert.equal(q.bingo, "", JSON.stringify(odd));
  }
  const old = parseUp(up());  // an older game says nothing
  assert.ok(typeof old !== "string");
  assert.equal(old.bingo, "");
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up({ bingo: "V3" }), NOW);
  await lobbiesAction(db, up({ lobby: lobbyId(5), token: "e".repeat(32) }), NOW + 1000);
  assert.deepEqual((await botLobbies(db, NOW + 2000)).map((r) => r.bingo), ["V3", ""]);
  await lobbiesAction(db, up({ bingo: "" }), NOW + 3000);  // the host turned Bingo off: the card loses the tag
  assert.equal((await botLobbies(db, NOW + 4000))[0].bingo, "");
});

test("bad bodies are refused before the store", async () => {
  for (const bad of [{ lobby: "12" }, { token: "XYZ" }, { build: "nope" }, { version: "1.0" }, { state: "lost" }, { arena: -1 },
    { arenas: 100 }, { ascension: 1.5 }, { stage: 1000 }]) {
    assert.equal(typeof parseUp(up(bad)), "string", JSON.stringify(bad));
  }
  const db = new FakeDb();
  assert.equal((await lobbiesAction(db, { action: "nope" }, NOW)).status, 400);
  assert.equal((await lobbiesAction(db, up({ token: "1" }), NOW)).status, 400);
  assert.equal(db.rows("lobbies").length, 0);
  const p = parseUp(up({ wear: "<b>x</b>", name: "a\u0000b\n  c" }));
  assert.ok(typeof p !== "string");
  assert.equal(p.wear, "");
  assert.equal(p.name, "a b c");
  assert.equal(cleanName("x".repeat(50)).length, 32);
});

test("a flood stops at the most live lobbies; old rows are swept", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  for (let i = 0; i < MAX_LIVE; i++) await lobbiesAction(db, up({ lobby: lobbyId(i) }), NOW);
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(999999) }), NOW)).status, 429);
  // the same hosts again are fine
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(0) }), NOW)).status, 200);
  // eleven minutes on, the flood is swept by the next up
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(999999) }), NOW + 11 * 60000)).status, 200);
  assert.equal(db.rows("lobbies").length, 1);
});

test("the game's build is taken as it sends it (capitals); only Steam lobby ids", async () => {
  assert.equal(typeof parseUp(up()), "object");
  assert.equal(parseUp(up({ build: "302E332E3968-302E332E3968-" + "ab".repeat(32) })), "bad build");
  assert.ok(steamLobby("109775242883467522"));  // a real lobby from a tester's log
  assert.ok(!steamLobby("76561198000000000"));  // a player's own SteamID
  assert.ok(!steamLobby("100000000000000000"));
  assert.equal(parseUp(up({ lobby: "76561198000000000" })), "bad lobby");
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  assert.equal((await lobbiesAction(db, { action: "down", lobby: "76561198000000000", token: TOKEN }, NOW)).status, 400);
  await lobbiesAction(db, up(), NOW);
  assert.equal((await lobbiesAction(db, { action: "count", build: BUILD }, NOW)).body.joinable, 1);
});

test("one place holds at most three live lobbies; another place and the same lobbies again are fine", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  const here = await clientKey("203.0.113.7", "project-secret");
  const there = await clientKey("198.51.100.9", "project-secret");
  assert.match(here, /^[0-9a-f]{64}$/);
  assert.notEqual(here, await clientKey("203.0.113.7", "another-secret"));
  assert.equal(await clientKey("", "project-secret"), "");
  for (let i = 0; i < MAX_PER_CLIENT; i++) assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(i) }), NOW, here)).status, 200);
  const over = await lobbiesAction(db, up({ lobby: lobbyId(50) }), NOW, here);
  assert.equal(over.status, 429);
  assert.equal(over.body.reason, "too many lobbies from here");
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(0), state: "full" }), NOW + 1000, here)).status, 200);
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(50) }), NOW, there)).status, 200);
  assert.ok(!JSON.stringify(db.rows("lobbies")).includes("203.0.113.7"));
  // once the old ones are gone, the place can host again
  assert.equal((await lobbiesAction(db, up({ lobby: lobbyId(51) }), NOW + (LIVE_SECONDS + 1) * 1000, here)).status, 200);
});

test("two first ups at once: the first token keeps the lobby, the other is refused", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  await lobbiesAction(db, up({ token: "e".repeat(32), name: "First" }), NOW);
  // The second asked while the first was still being made: its look found no row.
  const from = db.from.bind(db);
  let n = 0;
  // deno-lint-ignore no-explicit-any
  (db as any).from = (table: string) => {
    const query = from(table);
    if (table === "lobbies" && ++n === 2) query.maybeSingle = () => Promise.resolve({ data: null, error: null });
    return query;
  };
  const late = await lobbiesAction(db, up({ name: "Second" }), NOW + 10);
  assert.equal(late.status, 403);
  assert.equal(db.rows("lobbies").length, 1);
  assert.equal(db.rows("lobbies")[0].name, "First");
  assert.equal(db.rows("lobbies")[0].token_hash, await hashToken("e".repeat(32)));
});

// Better join's Discord half (2026-12-24): LB POST ON DISCORD, FRIENDS ONLY lobbies, the JOIN link, the bot's list.
const HOST = "76561198000000001"; // a person's Steam id
const HOST2 = "76561198000000002";
const CLIENT = "ab".repeat(32);

test("LB POST ON DISCORD: the card to the newest at most every 2 minutes, the ping once per host every 15", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"], lobby_pings: ["host"] } });
  const first = await lobbiesAction(db, up({ host: HOST, push: true }), NOW);
  assert.equal(first.status, 200);
  assert.deepEqual(first.body.push, { pushed: true, ping: true, again: PUSH_EVERY });
  const row = db.rows("lobbies")[0];
  assert.equal(row.pushed_at, new Date(NOW).toISOString());
  assert.equal(row.ping_at, row.pushed_at);
  assert.equal(row.host, HOST);
  // Again within 2 minutes: kept up, not pushed; the game says how long.
  const soon = await lobbiesAction(db, up({ host: HOST, push: true }), NOW + 42_000);
  assert.equal(soon.status, 200);
  assert.deepEqual(soon.body.push, { pushed: false, again: PUSH_EVERY - 42 });
  assert.equal(db.rows("lobbies")[0].pushed_at, new Date(NOW).toISOString());
  // After 2 minutes: to the newest again, but no ping within 15 minutes of the last.
  const later = await lobbiesAction(db, up({ host: HOST, push: true }), NOW + PUSH_EVERY * 1000);
  assert.deepEqual(later.body.push, { pushed: true, ping: false, again: PUSH_EVERY });
  assert.equal(db.rows("lobbies")[0].pushed_at, new Date(NOW + PUSH_EVERY * 1000).toISOString());
  assert.equal(db.rows("lobbies")[0].ping_at, new Date(NOW).toISOString()); // the last ping's, not this push's
  // The same host's next lobby within the 15 minutes: no ping either; another host pings.
  const next = await lobbiesAction(db, up({ lobby: lobbyId(7), host: HOST, push: true }), NOW + 300_000);
  assert.equal((next.body.push as Record<string, unknown>).ping, false);
  const other = await lobbiesAction(db, up({ lobby: lobbyId(8), token: "f".repeat(32), host: HOST2, push: true }), NOW + 300_000);
  assert.equal((other.body.push as Record<string, unknown>).ping, true);
  // 15 minutes on: the first host pings again.
  const again = await lobbiesAction(db, up({ host: HOST, push: true }), NOW + PING_EVERY * 1000);
  assert.equal((again.body.push as Record<string, unknown>).ping, true);
  // An ordinary up says nothing of a push and keeps the last one.
  const plain = await lobbiesAction(db, up({ host: HOST }), NOW + PING_EVERY * 1000 + 5000);
  assert.equal(plain.body.push, undefined);
  assert.equal(db.rows("lobbies")[0].pushed_at, new Date(NOW + PING_EVERY * 1000).toISOString());
});

test("the ping: once per host and once per place every 15 minutes, any two 2 minutes apart, only for a push kept", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"], lobby_pings: ["host"] } });
  const ping = (a: { body: Record<string, unknown> }) => (a.body.push as Record<string, unknown>).ping;
  // Made-up host ids from one place: the first pings, the rest don't (a down frees the lobby's slot, not the ping).
  assert.equal(ping(await lobbiesAction(db, up({ host: HOST, push: true }), NOW, CLIENT)), true);
  await lobbiesAction(db, { action: "down", lobby: lobbyId(2), token: TOKEN }, NOW + 1000, CLIENT);
  for (let i = 3; i < 8; i++) {
    const host = `7656119800000001${i}`;
    const a = await lobbiesAction(db, up({ lobby: lobbyId(10 + i), token: String(i).repeat(32), host, push: true }), NOW + PING_FLOOR * 1000 + i * 1000, CLIENT);
    assert.equal(a.status, 200);
    assert.equal(ping(a), false);
    await lobbiesAction(db, { action: "down", lobby: lobbyId(10 + i), token: String(i).repeat(32) }, NOW + PING_FLOOR * 1000 + i * 1000 + 500, CLIENT);
  }
  // Another place within 2 minutes of the last ping anywhere: no; after them: yes.
  const other = "cd".repeat(32);
  assert.equal(ping(await lobbiesAction(db, up({ lobby: lobbyId(20), token: "1".repeat(32), host: HOST2, push: true }), NOW + 60_000, other)), false);
  assert.equal(ping(await lobbiesAction(db, up({ lobby: lobbyId(21), token: "2".repeat(32), host: "76561198000000009", push: true }), NOW + PING_FLOOR * 1000 + 1, other)), true);
  // A push the store refuses (another token's lobby) takes no ping.
  const refused = await lobbiesAction(db, up({ lobby: lobbyId(21), token: "3".repeat(32), host: "76561198000000008", push: true }), NOW + 250_000, "ef".repeat(32)); // a ping could go then
  assert.equal(refused.status, 403);
  assert.equal(db.rows("lobby_pings").some((r) => r.host === "76561198000000008"), false);
});

test("a push needs a post and the host's id; the id is kept only with a post", async () => {
  assert.equal(parseUp(up({ push: true })), "bad host");
  assert.equal(parseUp(up({ push: true, host: "123" })), "bad host");
  assert.equal(parseUp(up({ push: true, host: "109775242883467522" })), "bad host"); // a lobby's id, not a person's
  const unposted = parseUp(up({ post: false, push: true, host: HOST }));
  assert.ok(typeof unposted !== "string");
  assert.equal(unposted.host, null);
  assert.equal(unposted.push, false);
  assert.ok(steamPerson(HOST));
  assert.ok(!steamPerson("76561198000000001x"));
  assert.ok(!steamPerson(lobbyId(1)));
});

test("FRIENDS ONLY: posted by its host's LB, never counted for Quick Join or Browse Hosts", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"], lobby_pings: ["host"] } });
  const a = await lobbiesAction(db, up({ listed: false, host: HOST, push: true }), NOW);
  assert.equal(a.status, 200);
  assert.equal(a.body.hosts, 0);
  assert.equal(a.body.joinable, 0);
  assert.equal(db.rows("lobbies")[0].listed, false);
  await lobbiesAction(db, up({ lobby: lobbyId(3), token: "e".repeat(32) }), NOW);
  const c = await lobbiesAction(db, { action: "count", build: BUILD }, NOW);
  assert.equal(c.body.hosts, 1);
  // An older game sends no "listed": its lobbies were all public.
  const old = parseUp(up());
  assert.ok(typeof old !== "string" && old.listed === true);
});

test("the JOIN link: Steam's join while the lobby is posted, live and open; why not otherwise; the click kept", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"], lobby_pings: ["host"], lobby_clicks: ["client"] } });
  const lobby = "109775242883467522";
  assert.equal((await joinLobby(db, lobby, NOW, CLIENT)).status, 410); // not up
  await lobbiesAction(db, up({ host: HOST }), NOW);
  const a = await joinLobby(db, lobby, NOW + 1000, CLIENT);
  assert.equal(a.status, 302);
  assert.equal(a.location, `steam://joinlobby/21690/${lobby}/${HOST}`);
  assert.equal(await clickedLobby(db, "cd".repeat(32), NOW + 2000), null); // another place
  assert.equal(await clickedLobby(db, "", NOW + 2000), null);
  const asked = await lobbiesAction(db, { action: "clicked" }, NOW + 3000, CLIENT);
  assert.deepEqual(asked.body, { ok: true, lobby });
  assert.equal(await clickedLobby(db, CLIENT, NOW + 3500), null); // a click starts one game: used up
  await joinLobby(db, lobby, NOW + 4000, CLIENT);
  assert.equal(await clickedLobby(db, CLIENT, NOW + 4000 + CLICK_SECONDS * 1000 + 1), null); // too long ago
  // An older game's posted lobby (no host id): no Steam link, the way in the game instead.
  await lobbiesAction(db, up({ lobby: lobbyId(5), token: "c".repeat(32) }), NOW + 4500);
  const old = await joinLobby(db, lobbyId(5), NOW + 4600);
  assert.equal(old.status, 409);
  assert.match(old.text ?? "", /older Rogue Mercenaries/);
  // Full, playing, unposted, unseen, not a lobby.
  await lobbiesAction(db, up({ host: HOST, state: "full" }), NOW + 5000);
  assert.equal((await joinLobby(db, lobby, NOW + 6000)).status, 409);
  await lobbiesAction(db, up({ host: HOST, state: "playing", arena: 2 }), NOW + 7000);
  assert.equal((await joinLobby(db, lobby, NOW + 8000)).status, 409);
  await lobbiesAction(db, up({ post: false, host: HOST, state: "open" }), NOW + 9000);
  assert.equal((await joinLobby(db, lobby, NOW + 9500)).status, 410);
  await lobbiesAction(db, up({ host: HOST, state: "open" }), NOW + 10_000);
  assert.equal((await joinLobby(db, lobby, NOW + 10_000 + LIVE_SECONDS * 1000 + 1)).status, 410);
  assert.equal((await joinLobby(db, "12345", NOW)).status, 400);
  assert.equal((await joinLobby(db, null, NOW)).status, 400);
});

test("the bot's list needs its desk key; it has the pushes and never a token, a host's id or a place", async () => {
  const key = "k".repeat(40);
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(key));
  const hash = Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
  const db = new FakeDb({ unique: { lobbies: ["lobby"], lobby_pings: ["host"] }, tables: { desk_keys: [{ hash }] } });
  assert.equal(await deskKeyKnown(db, key), true);
  assert.equal(await deskKeyKnown(db, "x".repeat(40)), false);
  assert.equal(await deskKeyKnown(db, null), false);
  await lobbiesAction(db, up({ host: HOST, push: true, listed: false }), NOW, CLIENT);
  await lobbiesAction(db, up({ lobby: lobbyId(4), token: "d".repeat(32), post: false }), NOW, CLIENT);
  assert.equal((await lobbiesAction(db, { action: "posted" }, NOW)).status, 401);
  const a = await lobbiesAction(db, { action: "posted" }, NOW, "", true);
  assert.equal(a.status, 200);
  const rows = a.body.rows as Record<string, unknown>[];
  assert.equal(rows.length, 1);
  assert.equal(rows[0].pushed_at, new Date(NOW).toISOString());
  assert.equal(rows[0].ping_at, rows[0].pushed_at);
  assert.equal(rows[0].listed, false);
  assert.equal(rows[0].joinable, true);
  assert.equal("host" in rows[0], false);
  const text = JSON.stringify(rows);
  for (const secret of [TOKEN, HOST, CLIENT]) assert.ok(!text.includes(secret));
  assert.deepEqual(await botLobbies(db, NOW + LIVE_SECONDS * 1000 + 1), []);
  // season-desk's older list stays as it was (an older bot).
  assert.equal((await postedLobbies(db, NOW)).length, 1);
});

test("the Discord feed keeps version and free seats, and closes JOIN at countdown even with one vacancy", async () => {
  const db = new FakeDb({ unique: { lobbies: ["lobby"] } });
  for (const invalid of [{ members: 4, capacity: 4 }, { members: 1 }, { members: 0, capacity: 4 }, { members: 3, capacity: 8 }]) {
    assert.equal(parseUp(up(invalid)), "bad seats");
  }
  const room = { members: 3, capacity: 4, host: HOST };
  await lobbiesAction(db, up(room), NOW);
  const open = (await botLobbies(db, NOW))[0];
  assert.equal(open.seatsFree, 1);
  assert.equal(open.version, "0.3.9h");
  assert.equal(open.joinable, true);
  assert.equal("host" in open, false);
  await lobbiesAction(db, up({ ...room, state: "full" }), NOW + 6000);
  const closed = (await botLobbies(db, NOW + 6000))[0];
  assert.equal(closed.seatsFree, 0);
  assert.equal(closed.joinable, false);
  assert.equal((await joinLobby(db, closed.lobby, NOW + 6000)).status, 409);
});
