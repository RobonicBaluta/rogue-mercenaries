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
  redo?: boolean;  // played again after the player left it (the Cheaters workshop, 2026-12-17); only on those arenas
  nightmare?: boolean;  // a Nightmare boss's arena (a second boss or a crew beside it; the game marks it from the version after 0.3.9g); only on those arenas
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
  group_seat?: number;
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
  // The Cheaters workshop's (2026-12-17); a record from before them has none of these.
  redos?: number;                  // arenas played again after leaving them
  save_mismatch?: boolean;         // an older save was put back during the run
  rules_changed?: boolean;         // played with rule files that are not the shipped ones
  marks?: Record<string, number>;  // what the game noted that a trainer does (hits that took no health, ...): kind -> count
  // Played with Enhanced Movement in the game (the "Enhanced Movement in runs" workshop, 2026-12-23): Rogue limits it in runs
  // (no dodge, gun or speed changes, drone) and its runs get a board of their own (WITH EM / WITHOUT EM). It posts as any run.
  // A record from before it has none.
  enhanced_movement?: boolean;
  // An online run's pair (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair"): each PC posts its own record
  // under the run's id, saying whether it hosted and its partner's player id ("" not known). The CO-OP board (board_view3)
  // shows the two as one row. Only on an online record.
  pair?: { host: boolean; partner: string };
  // DAILY FOR TWO's day (2026-12-24, the "Online leaderboards" workshop's quick pick: its own day board, pairs only, one try a
  // pair): an online record of that day's co-op daily. It posts on the runs board as any online run (runs.coop_day, one a
  // player a day); a record from before it has none.
  coop_day?: string;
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

/**
 * The ceilings a run is held for a look over (the Cheaters workshop, 2026-12-17, "ceilings"): what the rules can give at most,
 * with room. Held, not refused: the run waits on the review list (Rogue Desk) and pays no BOUNTY until it is approved.
 */
export const CEILINGS = {
  bossClear: 14125,      // a boss arena's clear: the boss, its bonuses and the clear's
  // A Nightmare boss's arena (its record says so from the version after 0.3.9g): two boss clears and the points a kill for each kill in it
  // (the Interactive Leaderboard workshop, 2026-12-19: Nightmares paid 14,175 and 15,888 on 0.3.9d and 0.3.9f, over the
  // plain ceiling). A Nightmare's arena in an older record has no mark and is held as before, for the desk to approve.
  nightmareBosses: 2,
  pointsPerKill: 3000,   // the points a kill over an arena of at least `manyKills` kills
  manyKills: 20,
};

/** The game's marks (core: fair_play.h), in the words the player and the desk read. */
export const MARK_WORDS: Record<string, string> = {
  hit_no_health: "hits that took no health",
  endless_magazine: "a magazine that never emptied",
  fast_fire: "shots faster than the gun fires",
};

/** A record's Ascension level: 0 for one from before 0.3.7. */
export function ascensionOf(r: Record<string, unknown>): number {
  return isInt(r.ascension) ? r.ascension : 0;
}

const ID = /^[a-z0-9_]{1,64}$/;
const PLAYER = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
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
  // The Cheaters workshop: a run with changed rule files, or one an older save was put back in, plays on but never posts.
  if (x.rules_changed !== undefined && typeof x.rules_changed !== "boolean") return "bad flags";
  if (x.save_mismatch !== undefined && typeof x.save_mismatch !== "boolean") return "bad flags";
  if (x.enhanced_movement !== undefined && typeof x.enhanced_movement !== "boolean") return "bad flags";
  if (x.rules_changed === true) return "played with changed rule files";
  if (x.save_mismatch === true) return "an older save was put back during the run";
  if (x.redos !== undefined && (!isInt(x.redos) || x.redos < 0 || x.redos > LIMITS.arenas)) return "bad redos";
  if (x.marks !== undefined && !marksOk(x.marks)) return "bad marks";
  if (x.board !== "daily" && x.board !== "style" && x.board !== "runs") return "no such board";
  for (const key of ["run", "seed", "character", "skin", "length", "end_reason", "day"]) {
    if (typeof x[key] !== "string") return "missing " + key;
  }
  if (!ID.test(x.character as string) || !ID.test(x.skin as string) || (x.length !== "" && !ID.test(x.length as string))) {
    return "bad character, outfit or length";
  }
  if (!Array.isArray(x.perks) || x.perks.length > LIMITS.perks || !x.perks.every((p) => typeof p === "string" && ID.test(p))) return "bad perks";
  if (x.players === 3 || x.players === 4) {
    if (x.board !== "runs" || x.online !== true || x.pair !== undefined ||
        !Number.isInteger(x.group_seat) || (x.group_seat as number) < 0 ||
        (x.group_seat as number) >= x.players) return "bad group seat";
  } else if ((x.players !== 1 && x.players !== 2) || x.group_seat !== undefined) return "bad players";
  if (typeof x.online !== "boolean" || typeof x.endless !== "boolean" || typeof x.completed !== "boolean") return "bad flags";
  if (x.pair !== undefined) {
    const p = x.pair as Record<string, unknown>;
    if (typeof p !== "object" || p === null || Array.isArray(p) || typeof p.host !== "boolean" || typeof p.partner !== "string" ||
        (p.partner !== "" && !PLAYER.test(p.partner))) return "bad pair";
    if (x.online !== true || x.players !== 2) return "a pair on a run that is not online";
  }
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
    if (a.redo !== undefined && typeof a.redo !== "boolean") return "bad arena";
    if (a.nightmare !== undefined && typeof a.nightmare !== "boolean") return "bad arena";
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

  const today = utcDay(now);
  const yesterday = utcDay(now - 86400000);
  const sinceMidnight = now - Date.parse(today + "T00:00:00Z");
  const isToday = (day: unknown) => day === today || (day === yesterday && sinceMidnight <= LIMITS.graceSeconds * 1000);
  if (x.board === "daily") {
    if (!DAY.test(x.day as string) || (x.players as number) !== 1) return "bad daily";
    if (!isToday(x.day)) return "not today's daily";
  } else if (x.day !== "") {
    return "a day on a board without days";
  }
  // A co-op daily's record that comes late (the game offline that day) still goes on its day's board: only a day to come is
  // refused.
  if (x.coop_day !== undefined) {
    // A real day ("2026-02-30" is shaped like one).
    const at = typeof x.coop_day === "string" && DAY.test(x.coop_day) ? Date.parse(`${x.coop_day}T00:00:00Z`) : NaN;
    if (Number.isNaN(at) || new Date(at).toISOString().slice(0, 10) !== x.coop_day) return "bad co-op daily";
    if (x.board !== "runs" || x.online !== true || x.players !== 2) return "a co-op daily that is not online";
    if (x.coop_day > today) return "a co-op daily of a day to come";
  }
  return null;
}

function marksOk(m: unknown): boolean {
  if (typeof m !== "object" || m === null || Array.isArray(m)) return false;
  const entries = Object.entries(m as Record<string, unknown>);
  return entries.length <= 16 && entries.every(([k, n]) => ID.test(k) && isInt(n) && n >= 0 && n <= 1000000);
}

const grouped = (n: number) => Math.round(n).toLocaleString("en-US");

/** The most a boss arena's clear gives: a Nightmare's (marked in its record) two boss clears and its kills' points. */
export function bossCeiling(a: ReceiptArena): number {
  return a.nightmare === true ? CEILINGS.nightmareBosses * CEILINGS.bossClear + a.kills * CEILINGS.pointsPerKill : CEILINGS.bossClear;
}

/**
 * Why a record that passed the checks is held for a look, in the player's words ("arena 18: 3,029 points a kill, the most is
 * 3,000"), or null when it goes on the boards. The first reason, and how many more. Run on arrival (submit) and over a
 * season's past runs (the desk's recheck).
 */
export function reviewReason(r: Receipt): string | null {
  const why: string[] = [];
  const marks = Object.entries(r.marks ?? {}).filter(([, n]) => isInt(n) && n > 0).map(([k]) => MARK_WORDS[k] ?? k.replace(/_/g, " "));
  if (marks.length) why.push("the game noted " + marks.join(", "));
  for (const a of r.arenas ?? []) {
    const most = bossCeiling(a);
    if (a.boss && a.cleared && a.score > most) {
      why.push(`arena ${a.n}, a boss: ${grouped(a.score)} points, the most is ${grouped(most)}`);
    } else if (a.kills >= CEILINGS.manyKills && a.score > a.kills * CEILINGS.pointsPerKill) {
      why.push(`arena ${a.n}: ${grouped(a.score / a.kills)} points a kill, the most is ${grouped(CEILINGS.pointsPerKill)}`);
    }
  }
  if (why.length === 0) return null;
  return why.length === 1 ? why[0] : `${why[0]} (and ${why.length - 1} more)`;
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
