// Public Rogue lobbies (desk online-2, the Online: The Next Things workshop, 2026-12-19, F1 "post": "a hosts count on ONLINE
// CO-OP and Quick Join that hosts when nobody is, plus the Discord post per public lobby through the server and the bot (L1)").
// The game's public host says its lobby is up (every 60 s and at each change) and gone when it ends; ONLINE CO-OP asks how many
// are up; the Discord bot reads the ones their hosts let it post (season-desk "lobbies"). The game never talks to Discord.
// On its own, without the season's code, so the function stays small.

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

const LOBBY = /^[0-9]{15,20}$/; // a Steam lobby id (CSteamID, decimal)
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
  arena: number; // the arena under way while playing (0: none yet)
  stage: number | null; // the starting arena's map (its stage key)
  arenas: number; // the run's length (0: endless)
  ascension: number;
  wear: string; // the host's "character/skin" ("" unknown)
  post: boolean; // the host let the Discord bot post it
  name: string | null; // the host's Steam name, only when they let it be posted with it
}

/** A text kept to printable characters on one line, at most `max` long ("" for anything else). */
export function cleanName(value: unknown, max = 32): string {
  if (typeof value !== "string") return "";
  return value.replace(/[\u0000-\u001f\u007f\u2028\u2029]/g, " ").replace(/\s+/g, " ").trim().slice(0, max);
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
  const arena = body.arena === undefined ? 0 : int(body.arena, 0, 999);
  const stage = body.stage === undefined || body.stage === null ? null : int(body.stage, 0, 999);
  const arenas = body.arenas === undefined ? 0 : int(body.arenas, 0, 99);
  const ascension = body.ascension === undefined ? 0 : int(body.ascension, 0, 99);
  if (arena === null || arenas === null || ascension === null) return "bad numbers";
  if (body.stage !== undefined && body.stage !== null && stage === null) return "bad stage";
  const wear = typeof body.wear === "string" && WEAR.test(body.wear) ? body.wear : "";
  const post = body.post === true;
  const name = post ? cleanName(body.name) || null : null; // a name only goes with a post the host allowed
  return { lobby, token, build, version, test: body.test === true, state, arena, stage, arenas, ascension, wear, post, name };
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
  const rows: Row[] = await q(db.from("lobbies").select("build, version, state").gte("seen_at", since(now, LIVE_SECONDS)).limit(MAX_LIVE));
  const c: Counts = { hosts: 0, joinable: 0, playing: 0, versions: {} };
  for (const r of rows ?? []) {
    if (r.state === "playing") {
      c.playing++;
      continue;
    }
    if (r.state !== "open") continue;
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
  const held: Row | null = await q(db.from("lobbies").select("token_hash, started_at").eq("lobby", up.lobby).maybeSingle());
  if (held && held.token_hash !== hash) return no(403, "not this lobby's token");
  const at = new Date(now).toISOString();
  const fields = {
    build: up.build, version: up.version, test_build: up.test, state: up.state, arena: up.arena, stage: up.stage, arenas: up.arenas,
    ascension: up.ascension, wear: up.wear, post: up.post, name: up.name, seen_at: at,
  };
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
  return ok({ ...(await countLobbies(db, up.build, now)) });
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

/** The game's POST: {action: "up" | "down" | "count", ...}; `client` the caller's place as a keyed hash ("" unknown). */
export async function lobbiesAction(db: Admin, body: Record<string, unknown>, now = Date.now(), client = ""): Promise<Answer> {
  switch (body.action) {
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

/** The Discord bot's list (season-desk "lobbies"): the live lobbies their hosts let it post, oldest first. No tokens. */
export async function postedLobbies(db: Admin, now = Date.now()): Promise<Row[]> {
  const rows: Row[] = await q(
    db.from("lobbies").select("lobby, version, test_build, state, arena, stage, arenas, ascension, wear, name, started_at, seen_at")
      .eq("post", true).gte("seen_at", since(now, LIVE_SECONDS)).order("started_at", { ascending: true }).limit(50),
  );
  return rows ?? [];
}
