// Public Rogue lobbies (desk online-2, the Online: The Next Things workshop, 2026-12-19, F1 "post": "a hosts count on ONLINE
// CO-OP and Quick Join that hosts when nobody is, plus the Discord post per public lobby through the server and the bot (L1)").
// The game's public host says its lobby is up (every 60 s and at each change) and gone when it ends; ONLINE CO-OP asks how many
// are up; the Discord bot reads the ones their hosts let it post (season-desk "lobbies"). The game never talks to Discord.
// On its own, without the season's code, so the function stays small.
//
// Better join (desk better-join, the Better join workshop 2026-12-24, https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD): the
// host's LB POST ON DISCORD is an "up" with `push` (any lobby, FRIENDS ONLY too: `listed` false keeps it out of the counts),
// at most every PUSH_EVERY seconds; it asks the bot to move the card to the newest and ping the opt-in Co-op ping role, at most
// once per host every PING_EVERY seconds (lobby_pings). A posted lobby carries its host's Steam id for its JOIN link: a GET of
// this function with ?join=<lobby> answers 302 to steam://joinlobby/21690/<lobby>/<host> while it has a free seat, and keeps
// the click under the caller's place (lobby_clicks) so a game Steam starts for it (its lobby id dropped by RE5's Launcher.exe)
// asks "clicked" and joins it. The bot reads its rows with "posted" and its desk key (deskKeyKnown's check, as season-desk's).

interface DbError {
  code?: string;
  message?: string;
}

// deno-lint-ignore no-explicit-any
type Row = Record<string, any>;
// deno-lint-ignore no-explicit-any
type Admin = any; // the supabase-js client (adminClient()); a structural fake in the tests

export interface Answer {
  status: number;
  body: Record<string, unknown>;
}

// deno-lint-ignore no-explicit-any
async function q<T = any>(p: PromiseLike<{ data: T; error: DbError | null }>): Promise<T> {
  const { data, error } = await p;
  if (error) throw new Error(error.message ?? "database error");
  return data;
}

const ok = (body: Record<string, unknown>): Answer => ({ status: 200, body: { ok: true, ...body } });
const no = (status: number, reason: string): Answer => ({ status, body: { ok: false, reason } });

/** A lobby unseen this long is gone (its host says it's up every 60 s: two missed and a little). */
export const LIVE_SECONDS = 150;
/** Rows unseen this long are swept on the next "up". */
export const SWEEP_SECONDS = 600;
/** The most live lobbies at once (a flood of made-up ones stops here). */
export const MAX_LIVE = 200;
/** The most live lobbies from one place (the caller's address, kept only as a keyed hash): one PC hosts one at a time. */
export const MAX_PER_CLIENT = 3;
/** LB POST ON DISCORD again after this long (the game's POSTED 0:42 AGO · AGAIN IN 1:18). */
export const PUSH_EVERY = 120;
/** The Co-op ping role at most once per host this often (the user's pick "role": at most once per host every 15 minutes). */
export const PING_EVERY = 900;
/** ... and from one place (the caller's address) as often, whatever host ids it sends; any two pings this far apart at least
 * (the second read, 2026-12-24: a made-up host id each time pinged at will). */
export const PING_FLOOR = 120;
/** A JOIN click answers the game Steam starts for it this long. */
export const CLICK_SECONDS = 180;
/** RE5's Steam app id (steam://joinlobby/21690/...). */
export const APP_ID = 21690;

const LOBBY = /^[0-9]{15,20}$/; // a Steam lobby id (CSteamID, decimal)
const PERSON = /^[0-9]{17}$/; // a Steam account's id (CSteamID, decimal)
// Every person's CSteamID: universe 1 (public), account type 1 (individual), instance 1.
const PERSON_HIGH = 0x01100001n;
/** A Steam person's id, in decimal. */
export function steamPerson(value: unknown): value is string {
  return typeof value === "string" && PERSON.test(value) && BigInt(value) >> 32n === PERSON_HIGH;
}
// Every matchmaking lobby's CSteamID has the same top half: universe 1 (public), account type 8 (chat), the lobby flags.
const LOBBY_HIGH = 0x01860000n;
/** A Steam matchmaking lobby's id, in decimal. */
export function steamLobby(value: unknown): value is string {
  return typeof value === "string" && LOBBY.test(value) && BigInt(value) >> 32n === LOBBY_HIGH;
}
const TOKEN = /^[0-9a-f]{32}$/; // the host's own random token for this lobby (only its SHA-256 is kept)
// The lobby's build value (online_handshake_codec.h LobbyCompatibilityTag): the mod's and the adapter's versions in hex, then
// the content's SHA-256, all in capitals (online_identity.cpp Hex). Two lobbies with the same one can play together.
const BUILD = /^[0-9A-F]{2,64}-[0-9A-F]{2,64}-[0-9A-F]{64}$/;
const VERSION = /^[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}[a-z]?$/;
const WEAR = /^[a-z0-9_]{1,48}\/[a-z0-9_]{1,48}$/; // "character/skin"
export const STATES = ["open", "full", "playing"] as const;
export type LobbyState = (typeof STATES)[number];

export interface LobbyUp {
  lobby: string;
  token: string;
  build: string;
  version: string;
  test: boolean;
  state: LobbyState;
  members: number | null;
  capacity: number | null;
  arena: number; // the arena under way while playing (0: none yet)
  stage: number | null; // the starting arena's map (its stage key)
  arenas: number; // the run's length (0: endless)
  ascension: number;
  wear: string; // the host's "character/skin" ("" unknown)
  post: boolean; // the host let the Discord bot post it (DISCORD LOBBIES, or LB POST ON DISCORD for this lobby)
  name: string | null; // the host's Steam name, only when they let it be posted with it
  listed: boolean; // Browse Hosts lists it (false: FRIENDS ONLY, posted only by LB, never counted)
  host: string | null; // the host's Steam id, only with post (the JOIN link's steam://joinlobby/.../<host>)
  push: boolean; // LB POST ON DISCORD pressed now (only with post)
  bingo: string; // the host's Project Bingo version when its run may have Bingo's enemies online ("V3"; "" none)
}

// Project Bingo online (2026-12-25, desk project-bingo-online, the user's "browse"): the version the bot's card names.
const BINGO = /^V[0-9]{1,2}$/;

/** A text kept to printable characters on one line, at most `max` long ("" for anything else). */
// The control characters and the two line separators, built from their code points: a deploy through the Supabase MCP turns
// a written backslash-u escape into its character, which ends a regex's line (2026-12-20; README "Rolled out").
const UNPRINTABLE = new RegExp("[" + String.fromCharCode(0x00, 0x2d, 0x1f, 0x7f, 0x2028, 0x2029) + "]", "g");
export function cleanName(value: unknown, max = 32): string {
  if (typeof value !== "string") return "";
  return value.replace(UNPRINTABLE, " ").replace(/\s+/g, " ").trim().slice(0, max);
}

const int = (v: unknown, lo: number, hi: number): number | null =>
  typeof v === "number" && Number.isInteger(v) && v >= lo && v <= hi ? v : null;

/** An "up" body as the store keeps it, or why not. */
export function parseUp(body: Record<string, unknown>): LobbyUp | string {
  const { lobby, token, build, version } = body;
  if (!steamLobby(lobby)) return "bad lobby";
  if (typeof token !== "string" || !TOKEN.test(token)) return "bad token";
  if (typeof build !== "string" || build.length > 220 || !BUILD.test(build)) return "bad build";
  if (typeof version !== "string" || !VERSION.test(version)) return "bad version";
  const state = typeof body.state === "string" && (STATES as readonly string[]).includes(body.state) ? body.state as LobbyState : null;
  if (!state) return "bad state";
  // Older hosts omit both fields. Never advertise a full room as open, even on a delayed update.
  const capacity = body.capacity === undefined ? null : int(body.capacity, 2, 4);
  const members = capacity === null ? null : int(body.members, 1, capacity);
  if ((body.members !== undefined || body.capacity !== undefined) && (capacity === null || members === null)) return "bad seats";
  if (state === "open" && capacity !== null && members === capacity) return "bad seats";
  const arena = body.arena === undefined ? 0 : int(body.arena, 0, 999);
  const stage = body.stage === undefined || body.stage === null ? null : int(body.stage, 0, 999);
  const arenas = body.arenas === undefined ? 0 : int(body.arenas, 0, 99);
  const ascension = body.ascension === undefined ? 0 : int(body.ascension, 0, 99);
  if (arena === null || arenas === null || ascension === null) return "bad numbers";
  if (body.stage !== undefined && body.stage !== null && stage === null) return "bad stage";
  const wear = typeof body.wear === "string" && WEAR.test(body.wear) ? body.wear : "";
  const post = body.post === true;
  const name = post ? cleanName(body.name) || null : null; // a name only goes with a post the host allowed
  const listed = body.listed !== false; // an older game says nothing: its lobbies were all listed
  const host = post && steamPerson(body.host) ? body.host : null; // the host's id only with a post
  const push = post && body.push === true;
  if (push && !host) return "bad host";
  const bingo = typeof body.bingo === "string" && BINGO.test(body.bingo) ? body.bingo : ""; // an older game says nothing
  return { lobby, token, build, version, test: body.test === true, state, members, capacity, arena, stage, arenas, ascension, wear, post, name, listed, host, push, bingo };
}

/** The token's SHA-256, as the row keeps it. */
export async function hashToken(token: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(token));
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}

const since = (now: number, seconds: number) => new Date(now - seconds * 1000).toISOString();

export interface Counts {
  hosts: number; // live lobbies with an open seat, any build
  joinable: number; // of them, those with the asker's build
  playing: number; // live lobbies with a run under way
  versions: Record<string, number>; // open lobbies by version
}

/** What ONLINE CO-OP shows: the live lobbies now, `build`'s own among them. */
export async function countLobbies(db: Admin, build: string, now = Date.now()): Promise<Counts> {
  const rows: Row[] = await q(db.from("lobbies").select("build, version, state, listed").gte("seen_at", since(now, LIVE_SECONDS)).limit(MAX_LIVE));
  const c: Counts = { hosts: 0, joinable: 0, playing: 0, versions: {} };
  for (const r of rows ?? []) {
    if (r.listed === false) continue; // FRIENDS ONLY: posted by LB alone, never counted
    if (r.state === "playing") {
      c.playing++;
      continue;
    }
    if (r.state !== "open" || r.listed === false) continue; // FRIENDS ONLY: posted by its host's LB, never found by others
    c.hosts++;
    if (r.build === build) c.joinable++;
    c.versions[r.version] = (c.versions[r.version] ?? 0) + 1;
  }
  return c;
}

/**
 * A host's lobby up, or changed: its row made or kept (the same token only), the old ones swept; the counts back. `client` is
 * the caller's place as a keyed hash ("" unknown): a place holds at most MAX_PER_CLIENT live lobbies.
 */
export async function lobbyUp(db: Admin, up: LobbyUp, now = Date.now(), client = ""): Promise<Answer> {
  await q(db.from("lobbies").delete().lt("seen_at", since(now, SWEEP_SECONDS)));
  const hash = await hashToken(up.token);
  const held: Row | null = await q(db.from("lobbies").select("token_hash, started_at, pushed_at").eq("lobby", up.lobby).maybeSingle());
  if (held && held.token_hash !== hash) return no(403, "not this lobby's token");
  const at = new Date(now).toISOString();
  const fields: Row = {
    build: up.build, version: up.version, test_build: up.test, state: up.state, arena: up.arena, stage: up.stage, arenas: up.arenas,
    ascension: up.ascension, wear: up.wear, post: up.post, name: up.name, listed: up.listed, host: up.host, bingo: up.bingo, members: up.members, capacity: up.capacity, seen_at: at,
  };
  // LB POST ON DISCORD: the card to the newest at most every PUSH_EVERY s; the ping (pingAllowed) once the row is kept.
  let pushed: Record<string, unknown> | null = null;
  if (up.push && up.host) {
    const last = held?.pushed_at ? Date.parse(held.pushed_at) : NaN;
    if (Number.isFinite(last) && now - last < PUSH_EVERY * 1000) {
      pushed = { pushed: false, again: Math.ceil((PUSH_EVERY * 1000 - (now - last)) / 1000) };
    } else {
      fields.pushed_at = at;
      pushed = { pushed: true, ping: false, again: PUSH_EVERY };
    }
  }
  if (!held) {
    const fresh = since(now, LIVE_SECONDS);
    const live: Row[] = await q(db.from("lobbies").select("lobby").gte("seen_at", fresh).limit(MAX_LIVE));
    if ((live ?? []).length >= MAX_LIVE) return no(429, "too many lobbies");
    if (client) {
      const mine: Row[] = await q(db.from("lobbies").select("lobby").eq("client", client).gte("seen_at", fresh).limit(MAX_PER_CLIENT));
      if ((mine ?? []).length >= MAX_PER_CLIENT) return no(429, "too many lobbies from here");
    }
    // Made only if nobody made it first (two first "up"s at once: the first token keeps it, the other is refused below).
    const row = { lobby: up.lobby, token_hash: hash, client: client || null, started_at: at, ...fields };
    await q(db.from("lobbies").upsert(row, { onConflict: "lobby", ignoreDuplicates: true }));
    const made: Row | null = await q(db.from("lobbies").select("token_hash").eq("lobby", up.lobby).maybeSingle());
    if (!made || made.token_hash !== hash) return no(403, "not this lobby's token");
  } else {
    // Changed only under this token: a row another token took meanwhile stays theirs.
    const kept: Row[] = await q(db.from("lobbies").update(fields).eq("lobby", up.lobby).eq("token_hash", hash).select("lobby"));
    if (!kept || kept.length === 0) return no(403, "not this lobby's token");
  }
  // The push kept: whether it pings (ping_at = pushed_at tells the bot).
  if (pushed?.pushed && up.host && (await pingAllowed(db, up.host, now, client))) {
    await q(db.from("lobbies").update({ ping_at: at }).eq("lobby", up.lobby).eq("token_hash", hash));
    pushed.ping = true;
  }
  return ok({ ...(await countLobbies(db, up.build, now)), ...(pushed ? { push: pushed } : {}) });
}

/**
 * Whether `host`'s push pings the Co-op ping role now: none for this host, nor from this place (`client`, "" unknown), in the
 * last PING_EVERY s, and none at all in the last PING_FLOOR s; taken when it does.
 */
export async function pingAllowed(db: Admin, host: string, now = Date.now(), client = ""): Promise<boolean> {
  await q(db.from("lobby_pings").delete().lt("at", since(now, 3600)));
  const recent: Row[] = (await q(db.from("lobby_pings").select("host, client, at").gt("at", since(now, PING_EVERY)))) ?? [];
  const floor = now - PING_FLOOR * 1000;
  if (recent.some((r) => r.host === host || (client && r.client === client) || Date.parse(r.at) > floor)) return false;
  await q(db.from("lobby_pings").upsert({ host, client: client || null, at: new Date(now).toISOString() }, { onConflict: "host" }));
  return true;
}

/** A host's lobby gone (left, the run over): its row deleted (the same token only). */
export async function lobbyDown(db: Admin, body: Record<string, unknown>): Promise<Answer> {
  const { lobby, token } = body;
  if (!steamLobby(lobby)) return no(400, "bad lobby");
  if (typeof token !== "string" || !TOKEN.test(token)) return no(400, "bad token");
  const held: Row | null = await q(db.from("lobbies").select("token_hash").eq("lobby", lobby).maybeSingle());
  if (!held) return ok({ gone: false });
  if (held.token_hash !== (await hashToken(token))) return no(403, "not this lobby's token");
  await q(db.from("lobbies").delete().eq("lobby", lobby));
  return ok({ gone: true });
}

/**
 * The game's POST: {action: "up" | "down" | "count" | "clicked", ...}, and the bot's "posted" (`desk`: its desk key checked);
 * `client` the caller's place as a keyed hash ("" unknown).
 */
export async function lobbiesAction(db: Admin, body: Record<string, unknown>, now = Date.now(), client = "", desk = false): Promise<Answer> {
  switch (body.action) {
    case "posted":
      return desk ? ok({ rows: await botLobbies(db, now) }) : no(401, "not a desk key");
    case "clicked":
      return ok({ lobby: await clickedLobby(db, client, now) });
    case "up": {
      const up = parseUp(body);
      return typeof up === "string" ? no(400, up) : await lobbyUp(db, up, now, client);
    }
    case "down":
      return await lobbyDown(db, body);
    case "count": {
      const build = typeof body.build === "string" && BUILD.test(body.build) ? body.build : "";
      return ok({ ...(await countLobbies(db, build, now)) });
    }
    default:
      return no(400, "unknown action");
  }
}

/** The caller's place as the rows keep it: an HMAC-SHA-256 of its address under the functions' own secret ("" none). */
export async function clientKey(address: string, secret: string): Promise<string> {
  if (!address || !secret) return "";
  const key = await crypto.subtle.importKey("raw", new TextEncoder().encode(secret), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  const mac = await crypto.subtle.sign("HMAC", key, new TextEncoder().encode("rogue-lobbies|" + address));
  return Array.from(new Uint8Array(mac), (b) => b.toString(16).padStart(2, "0")).join("");
}

/**
 * The Discord bot's list (the lobbies function's "posted"): the live lobbies their hosts let it post, oldest first, with when
 * LB last pushed each (pushed_at) and whether that push pings (ping_at equal to it). No tokens, hosts' ids or places.
 */
export async function botLobbies(db: Admin, now = Date.now()): Promise<Row[]> {
  const rows: Row[] = await q(
    db.from("lobbies")
      .select("lobby, version, test_build, state, arena, stage, arenas, ascension, wear, name, listed, host, bingo, members, capacity, started_at, seen_at, pushed_at, ping_at")
      .eq("post", true).gte("seen_at", since(now, LIVE_SECONDS)).order("started_at", { ascending: true }).limit(50),
  );
  // Whether its JOIN link works (the host's game sent its id: 0.4.0a and older don't), never the id itself.
  return (rows ?? []).map(({ host, ...r }) => ({
    ...r,
    seatsFree: r.state !== "open" ? 0 : r.capacity == null ? null : r.capacity - r.members,
    joinable: r.state === "open" && typeof host === "string" && host.length > 0,
  }));
}

/** The bot's desk key: its SHA-256 a row of desk_keys (the same check as season.ts deskKeyKnown, kept here so this stays small). */
export async function deskKeyKnown(db: Admin, key: string | null): Promise<boolean> {
  if (!key || key.length < 32 || key.length > 256) return false;
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(key));
  const hash = Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
  const row: Row | null = await q(db.from("desk_keys").select("hash").eq("hash", hash).maybeSingle());
  return !!row;
}

export interface JoinAnswer {
  status: number;
  location?: string; // the steam:// link (302)
  text?: string; // why not (plain text: Supabase serves a function's pages as text)
}

/**
 * A JOIN link's click (GET ?join=<lobby>): 302 to Steam's join of the lobby while it is posted, live and has a free seat; the
 * click kept under `client` for "clicked". Otherwise a line saying why.
 */
export async function joinLobby(db: Admin, lobby: unknown, now = Date.now(), client = ""): Promise<JoinAnswer> {
  if (!steamLobby(lobby)) return { status: 400, text: "That is not a Rogue Mercenaries lobby link." };
  const row: Row | null = await q(
    db.from("lobbies").select("state, host, post, seen_at").eq("lobby", lobby).maybeSingle(),
  );
  const live = row && row.post === true && Date.parse(row.seen_at) >= now - LIVE_SECONDS * 1000;
  if (!live) return { status: 410, text: "This Rogue Mercenaries lobby is gone: its host left, or its run is over." };
  if (!row.host) {
    return { status: 409, text: "This lobby's host plays an older Rogue Mercenaries: find it in the game, ONLINE CO-OP > BROWSE HOSTS." };
  }
  if (row.state !== "open") {
    return { status: 409, text: row.state === "full" ? "This Rogue Mercenaries lobby is full now." : "This lobby's run has started." };
  }
  if (client) {
    await q(db.from("lobby_clicks").delete().lt("at", since(now, 600)));
    await q(db.from("lobby_clicks").upsert({ client, lobby, at: new Date(now).toISOString() }, { onConflict: "client" }));
  }
  return { status: 302, location: `steam://joinlobby/${APP_ID}/${lobby}/${row.host}` };
}

/** The lobby a JOIN link sent this place to in the last CLICK_SECONDS (null none): a game Steam started without its lobby id. */
export async function clickedLobby(db: Admin, client: string, now = Date.now()): Promise<string | null> {
  if (!client) return null;
  const row: Row | null = await q(db.from("lobby_clicks").select("lobby, at").eq("client", client).maybeSingle());
  if (!row) return null;
  await q(db.from("lobby_clicks").delete().eq("client", client)); // a click starts one game
  return Date.parse(row.at) >= now - CLICK_SECONDS * 1000 ? String(row.lobby) : null;
}

/** The Discord bot's list (season-desk "lobbies"): the live lobbies their hosts let it post, oldest first. No tokens. */
export async function postedLobbies(db: Admin, now = Date.now()): Promise<Row[]> {
  const rows: Row[] = await q(
    db.from("lobbies").select("lobby, version, test_build, state, arena, stage, arenas, ascension, wear, name, started_at, seen_at")
      .eq("post", true).gte("seen_at", since(now, LIVE_SECONDS)).order("started_at", { ascending: true }).limit(50),
  );
  return rows ?? [];
}
