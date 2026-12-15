// The checks a run's record passes on arrival (the leaderboards plan, https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN,
// and the user's pick `plausible`: "Checks on arrival and moderation"). The record is the mod's rm::RunReceipt
// (core/include/rm/receipt.h, SerializeReceipt). Pure code: the submit function runs it, and so do the Node tests.

export interface ReceiptArena {
  n: number;
  map: string;
  boss: boolean;
  seconds: number;
  kills: number;
  hits: number;
  score: number;
  cleared: boolean;
}

export interface Receipt {
  schema: number;
  board: string;
  day: string;
  run: string;
  seed: string;
  character: string;
  skin: string;
  length: string;
  players: number;
  online: boolean;
  endless: boolean;
  ascension?: number;  // its Ascension level (0.3.7 on; a record without one is level 0)
  perks: string[];
  arenas: ReceiptArena[];
  total: number;
  arenas_cleared: number;
  arena_count: number;
  seconds: number;
  kills: number;
  completed: boolean;
  end_reason: string;
  version: string;
  unlocked: boolean;
  developer: boolean;
}

/** The bounds of a plausible arena. Generous on purpose: they stop made-up numbers, not good runs. */
export const LIMITS = {
  pointsPerKill: 60000,   // a kill is worth its enemy's health times the chain and clean bonuses; no enemy nears this
  bonusPerArena: 200000,  // a clear's quick, untouched and finisher bonuses
  killsPerSecond: 6,      // no arena is cleared faster
  // An Endless run has no last arena: this only keeps a record's size in bounds (about 134 bytes an arena, and a board's
  // answer carries every row's). It was 60 until a run of 80 was refused (Discord "my record in the clouds", 2026-12-15).
  arenas: 500,
  perks: 200,             // every perk and curse it ended with; none is ever dropped, so a long Endless run holds many
  graceSeconds: 3600,     // a daily that ends this long after its day (UTC) still counts for it
  ascension: 30,          // the highest Ascension level a record may carry
};

/** A record's Ascension level: 0 for one from before 0.3.7. */
export function ascensionOf(r: Record<string, unknown>): number {
  return isInt(r.ascension) ? r.ascension : 0;
}

const ID = /^[a-z0-9_]{1,64}$/;
const DAY = /^\d{4}-\d{2}-\d{2}$/;

/** The UTC day of a time, "2026-12-02". */
export function utcDay(ms: number): string {
  return new Date(ms).toISOString().slice(0, 10);
}

/** The Monday (UTC) of a day's week, "2026-11-30": the weekly boards' key. */
export function weekOf(day: string): string {
  const d = new Date(day + "T00:00:00Z");
  const back = (d.getUTCDay() + 6) % 7;  // Monday 0 .. Sunday 6
  return utcDay(d.getTime() - back * 86400000);
}

function isInt(v: unknown): v is number {
  return typeof v === "number" && Number.isInteger(v);
}

/**
 * Why a record can't go on a board, or null when it can. `now` in milliseconds; `versions` the mod versions that may post.
 */
export function refusal(r: unknown, now: number, versions: ReadonlySet<string>): string | null {
  if (typeof r !== "object" || r === null) return "not a record";
  const x = r as Record<string, unknown>;
  if (x.schema !== 1) return "unknown schema";
  if (typeof x.version !== "string" || !versions.has(x.version)) return "this mod version does not post";
  if (x.unlocked === true) return "the unlocked package does not post";
  if (x.developer === true) return "played with developer settings";
  if (x.board !== "daily" && x.board !== "style" && x.board !== "runs") return "no such board";
  for (const key of ["run", "seed", "character", "skin", "length", "end_reason", "day"]) {
    if (typeof x[key] !== "string") return "missing " + key;
  }
  if (!ID.test(x.character as string) || !ID.test(x.skin as string) || (x.length !== "" && !ID.test(x.length as string))) {
    return "bad character, outfit or length";
  }
  if (!Array.isArray(x.perks) || x.perks.length > LIMITS.perks || !x.perks.every((p) => typeof p === "string" && ID.test(p))) return "bad perks";
  if (x.players !== 1 && x.players !== 2) return "bad players";
  if (typeof x.online !== "boolean" || typeof x.endless !== "boolean" || typeof x.completed !== "boolean") return "bad flags";
  if (x.ascension !== undefined && (!isInt(x.ascension) || x.ascension < 0 || x.ascension > LIMITS.ascension)) return "bad ascension";
  if (x.board !== "runs" && ascensionOf(x) !== 0) return "an ascension on a board without levels";
  if (!isInt(x.total) || x.total < 0) return "bad total";
  if (!isInt(x.arenas_cleared) || !isInt(x.arena_count) || x.arenas_cleared < 0 || x.arena_count < 0) return "bad arena counts";
  if (!isInt(x.kills) || x.kills < 0 || typeof x.seconds !== "number" || !(x.seconds >= 0)) return "bad kills or time";
  if (!Array.isArray(x.arenas) || x.arenas.length === 0 || x.arenas.length > LIMITS.arenas) return "bad arenas";

  let sum = 0;
  let cleared = 0;
  let kills = 0;
  for (let i = 0; i < x.arenas.length; ++i) {
    const a = x.arenas[i] as Record<string, unknown>;
    if (typeof a !== "object" || a === null) return "bad arena";
    if (a.n !== i + 1) return "arenas out of order";
    if (!isInt(a.score) || !isInt(a.kills) || !isInt(a.hits) || a.score < 0 || a.kills < 0 || a.hits < 0) return "bad arena numbers";
    if (typeof a.seconds !== "number" || !(a.seconds >= 0) || typeof a.cleared !== "boolean") return "bad arena";
    // Only the last arena may be the one the run ended in.
    if (!a.cleared && i !== x.arenas.length - 1) return "an unfinished arena before the last";
    if (a.score > a.kills * LIMITS.pointsPerKill + LIMITS.bonusPerArena) return "more points than the kills can give";
    if (a.kills > Math.ceil(a.seconds * LIMITS.killsPerSecond) + 1) return "kills faster than possible";
    sum += a.score;
    kills += a.kills;
    if (a.cleared) ++cleared;
  }
  if (sum !== x.total) return "the total is not its arenas'";
  if (cleared !== x.arenas_cleared) return "the arenas cleared do not add up";
  if (kills > (x.kills as number)) return "the kills do not add up";
  if (!x.endless && (x.arenas_cleared as number) > (x.arena_count as number)) return "more arenas than the run has";

  if (x.board === "daily") {
    if (!DAY.test(x.day as string) || (x.players as number) !== 1) return "bad daily";
    const today = utcDay(now);
    const yesterday = utcDay(now - 86400000);
    const sinceMidnight = now - Date.parse(today + "T00:00:00Z");
    if (x.day !== today && !(x.day === yesterday && sinceMidnight <= LIMITS.graceSeconds * 1000)) return "not today's daily";
  } else if (x.day !== "") {
    return "a day on a board without days";
  }
  return null;
}

/** A refused record in one line for the function's log: which run it was. Any input: what is not of its type is left out. */
export function refusedRun(r: unknown): string {
  const x = (typeof r === "object" && r !== null ? r : {}) as Record<string, unknown>;
  const text = (v: unknown) => (typeof v === "string" ? v.slice(0, 64) : null);
  const count = (v: unknown) => (Array.isArray(v) ? v.length : null);
  return JSON.stringify({
    run: text(x.run), version: text(x.version), board: text(x.board), arenas: count(x.arenas), perks: count(x.perks),
    total: isInt(x.total) ? x.total : null,
  });
}

/** A player's chosen name: 2 to 24 letters, digits, spaces, dots, dashes or underscores, trimmed. */
export function cleanName(name: unknown): string | null {
  if (typeof name !== "string") return null;
  const n = name.trim().replace(/\s+/g, " ");
  return /^[\p{L}\p{N} ._-]{2,24}$/u.test(n) ? n : null;
}
