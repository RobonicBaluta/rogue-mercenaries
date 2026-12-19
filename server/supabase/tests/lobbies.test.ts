// Public Rogue lobbies (functions/_shared/lobbies.ts; the Online: The Next Things workshop, 2026-12-19, F1 "post"):
// node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { FakeDb } from "./support/fake_db.ts";
import {
  cleanName, clientKey, hashToken, lobbiesAction, LIVE_SECONDS, MAX_LIVE, MAX_PER_CLIENT, parseUp, postedLobbies, steamLobby,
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
