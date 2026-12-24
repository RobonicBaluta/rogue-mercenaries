// Achievements on the boards' server (server/supabase/SEASON.md "Achievements"; the user's answers on the Achievements
// workshop, 2026-12-10, desk card achievements). The PC counts CAREER, FEATS, SECRETS and CHARACTERS and sends what it has
// with each season state ask (`claims`: id -> tier, checked against achievements_data.ts); this server checks LADDER (a
// day's or a season's place once it closes, a record board the moment it is reached; kept forever, the repeating ones
// counted each time) and its own SECRET (beating the developer's daily), and the holiday EVENTS (each mission from the
// event's runs, its BOUNTY paid once; every mission done gives the event's title and badge). It answers the player's
// earned ones, how many players have each (rarity), the event's missions and the points. Lazy: a closed day or season is
// worked out by the first state ask after it, once (ach_checked). Pure rules first (tests/achievements.test.ts).
import { EVENTS, type HolidayEvent, type LookSlot, type Metal, PC, PC_LOOKS, POINTS, SERVER, type ServerAchievement } from "./achievements_data.ts";
import { LIMITS } from "./receipt.ts";

// deno-lint-ignore no-explicit-any
type Admin = any;
// deno-lint-ignore no-explicit-any
type Row = Record<string, any>;
const DAY_MS = 86400000;
const LATE_DAYS = 7;   // a closed day is worked out up to this many days late (the first state ask after it)
// A day closes once its dailies stop coming: the receipt takes yesterday's daily until this long after midnight (UTC).
const DAY_GRACE_MS = LIMITS.graceSeconds * 1000;
const PAGE = 1000;     // PostgREST's most rows an answer: longer reads go page by page

export function utcDay(ms: number): string {
  return new Date(ms).toISOString().slice(0, 10);
}
function walletOf(p: { id: string; steam_id?: string | null }): string {
  return p.steam_id ? "s:" + p.steam_id : "p:" + p.id;
}

/** The claims a state ask carried: only known ids, at a whole tier from 1 (more than it has: its last). */
export function cleanClaims(raw: unknown): Record<string, number> {
  const out: Record<string, number> = {};
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return out;
  for (const [id, tier] of Object.entries(raw as Record<string, unknown>)) {
    const metals = Object.hasOwn(PC, id) ? PC[id] : undefined;
    if (!metals || typeof tier !== "number" || !Number.isInteger(tier) || tier < 1) continue;
    out[id] = Math.min(tier, metals.length);
  }
  return out;
}

/** The achievements' looks a PC wears (`wear_pc`, the desk card wardrobe, 2026-12-14: "the wardrobe should be applied to
 * the leaderboards too"), slot by slot: each kept only when it is such a look (PC_LOOKS), worn in its own slot, and the
 * wallet's claims reach every tier it needs. `pc` the kept ones (only the slots worn), `refused` the rest's ids. The
 * season's items never pass (they are worn with `equip`, which checks the wallet owns them). */
export function keptPcLook(raw: unknown, claims: Readonly<Record<string, number>>): { pc: Partial<Record<LookSlot, string>>; refused: string[] } {
  const pc: Partial<Record<LookSlot, string>> = {};
  const refused: string[] = [];
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return { pc, refused };
  for (const slot of ["plate", "title", "badge", "colour"] as const) {
    const item = (raw as Record<string, unknown>)[slot];
    if (item === null || item === undefined || item === "") continue;
    const look = typeof item === "string" && Object.hasOwn(PC_LOOKS, item) ? PC_LOOKS[item] : undefined;
    const had = look !== undefined && look.slot === slot &&
      Object.entries(look.needs).every(([id, tier]) => Object.hasOwn(claims, id) && claims[id] >= tier);
    if (had) pc[slot] = item as string;
    else refused.push(typeof item === "string" ? item.slice(0, 64) : "?");
  }
  return { pc, refused };
}

/** A claim's points: each tier reached its metal's (CAREER I to V: 10 + 10 + 25 + 50 + 100). */
export function claimPoints(id: string, tier: number): number {
  const metals = Object.hasOwn(PC, id) ? PC[id] : [];
  let sum = 0;
  for (let t = 0; t < Math.min(tier, metals.length); t++) sum += POINTS[metals[t]];
  return sum;
}
/** A server achievement's points: once, however many times it was earned. */
export function serverPoints(id: string): number {
  const metal = SERVER.find((a) => a.id === id)?.metal as Metal | undefined;
  return metal ? POINTS[metal] : 0;
}

/** Players by their best score, best first (a tie: the earlier run), each once. */
export function rankPlayers(runs: readonly { id: number; player_id: string; total: number }[]): string[] {
  const best = new Map<string, { total: number; id: number }>();
  for (const r of runs) {
    const total = Number(r.total);
    const b = best.get(r.player_id);
    if (!b || total > b.total || (total === b.total && r.id < b.id)) best.set(r.player_id, { total, id: r.id });
  }
  return [...best.entries()].sort((a, b) => b[1].total - a[1].total || a[1].id - b[1].id).map(([p]) => p);
}

/** How many days in a row end on `day`. */
export function streakEnding(days: ReadonlySet<string>, day: string): number {
  let n = 0;
  for (let t = Date.parse(day + "T00:00:00Z"); days.has(utcDay(t)); t -= DAY_MS) n++;
  return n;
}

export interface EventRun {
  board: string;
  online: boolean;
  kills: number;
  total: number;
  arenas: { boss?: boolean; hits?: number; cleared?: boolean }[] | null;
}

/** A mission's progress from the event's runs (arenas: the cleared ones only). */
export function missionProgress(kind: string, runs: readonly EventRun[]): number {
  const cleared = (r: EventRun) => (Array.isArray(r.arenas) ? r.arenas : []).filter((a) => a && a.cleared === true);
  switch (kind) {
    case "kills": return runs.reduce((s, r) => s + Number(r.kills || 0), 0);
    case "clean_arenas": return runs.reduce((s, r) => s + cleared(r).filter((a) => a.hits === 0).length, 0);
    case "dailies": return runs.filter((r) => r.board === "daily").length;
    case "online_arenas": return runs.filter((r) => r.online).reduce((s, r) => s + cleared(r).length, 0);
    case "bosses": return runs.reduce((s, r) => s + cleared(r).filter((a) => a.boss === true).length, 0);
    case "style_score": return runs.filter((r) => r.board === "style").reduce((m, r) => Math.max(m, Number(r.total || 0)), 0);
    default: return 0;
  }
}

/** The events begun by `now` (the ones over included: their missions stay shown, done or not). */
export function eventsBegun(now: number, events: readonly HolidayEvent[] = EVENTS): HolidayEvent[] {
  return events.filter((e) => Date.parse(e.starts) <= now);
}

/** A mission can still be finished: its event has begun and ended no more than LATE_DAYS ago (a run sent late). */
export function missionOpen(e: HolidayEvent, now: number): boolean {
  return Date.parse(e.starts) <= now && now < Date.parse(e.ends) + LATE_DAYS * DAY_MS;
}

/** The rarity map from ach_rarity's rows: id -> share of players (0..1, four decimals). */
export function rarityOf(rows: readonly { id: string; n: number | string; players: number | string }[]): { rarity: Record<string, number>; players: number } {
  const players = rows.length ? Number(rows[0].players) : 0;
  const rarity: Record<string, number> = {};
  if (players > 0) for (const r of rows) rarity[r.id] = Math.round((Number(r.n) / players) * 10000) / 10000;
  return { rarity, players };
}

// ---- the database ---------------------------------------------------------------------------------------------------

async function q(p: PromiseLike<{ data: unknown; error: { message?: string } | null }>): Promise<Row[] & Row> {
  const { data, error } = await p;
  if (error) throw new Error(error.message ?? "database error");
  return data as Row[] & Row;
}

/** Every row `build()` selects (it must order by a unique column), page by page past PostgREST's 1,000. */
// deno-lint-ignore no-explicit-any
async function allRows(build: () => any, most = 200): Promise<Row[]> {
  const out: Row[] = [];
  for (let i = 0; i < most; i++) {
    const page = await q(build().range(i * PAGE, i * PAGE + PAGE - 1));
    out.push(...page);
    if (page.length < PAGE) break;
  }
  return out;
}

/** Inserts `row`; false when it was there (a unique key), else throws on a database error. */
async function insertOnce(db: Admin, table: string, row: Row): Promise<boolean> {
  const { error } = await db.from(table).insert(row);
  if (!error) return true;
  if (error.code === "23505") return false;
  throw new Error(error.message ?? "database error");
}

/** Wallets of players (a blocked player's left out). */
async function walletsOfPlayers(db: Admin, ids: readonly string[]): Promise<Map<string, string>> {
  const out = new Map<string, string>();
  const uniq = [...new Set(ids)];
  for (let i = 0; i < uniq.length; i += 200) {
    const rows = await q(db.from("players").select("id, steam_id, blocked").in("id", uniq.slice(i, i + 200)));
    for (const r of rows) if (!r.blocked) out.set(String(r.id), walletOf(r as { id: string; steam_id: string | null }));
  }
  return out;
}

/** The wallets with a blocked player among `wallets`. */
async function blockedWallets(db: Admin, wallets: readonly string[]): Promise<Set<string>> {
  const steam = wallets.filter((w) => w.startsWith("s:")).map((w) => w.slice(2));
  const own = wallets.filter((w) => w.startsWith("p:")).map((w) => w.slice(2));
  const out = new Set<string>();
  for (let i = 0; i < steam.length; i += 200) {
    for (const r of await q(db.from("players").select("steam_id").in("steam_id", steam.slice(i, i + 200)).eq("blocked", true))) out.add("s:" + r.steam_id);
  }
  for (let i = 0; i < own.length; i += 200) {
    for (const r of await q(db.from("players").select("id").in("id", own.slice(i, i + 200)).eq("blocked", true))) out.add("p:" + r.id);
  }
  return out;
}

async function give(db: Admin, wallet: string, item: string, via: "achievement" | "event", now: number) {
  const cat = await q(db.from("catalogue").select("season").eq("item", item).maybeSingle());
  if (!cat) return;
  await insertOnce(db, "owned", { wallet, item, season: cat.season, via, at: new Date(now).toISOString() });
}

/** Gives server achievement `id` to `wallet` for `ref` (a day, season:<id>, once): false when it had it for that ref.
 * The first time brings its looks (WARDROBE items only achievements give). */
export async function award(db: Admin, wallet: string, id: string, ref: string, now: number): Promise<boolean> {
  const def = SERVER.find((a) => a.id === id);
  if (!def) throw new Error("no server achievement " + id);
  const at = new Date(now).toISOString();
  if (!(await insertOnce(db, "ach_awards", { wallet, id, ref, at }))) return false;
  const had = await q(db.from("ach_earned").select("times").eq("wallet", wallet).eq("id", id).maybeSingle());
  if (had) await q(db.from("ach_earned").update({ times: Number(had.times) + 1, last_at: at }).eq("wallet", wallet).eq("id", id));
  else await q(db.from("ach_earned").insert({ wallet, id, times: 1, points: serverPoints(id), first_at: at, last_at: at }));
  // Every look it gives (the Achievement Looks workshop, 2026-12-12: banners, emblems and plates too); an older data file's title
  // and badge.
  for (const item of looksOf(def)) await give(db, wallet, item, "achievement", now);
  return true;
}

/** The season items a server achievement gives. */
function looksOf(def: ServerAchievement): string[] {
  const looks: (string | null | undefined)[] = def.items && def.items.length ? [...def.items] : [def.title, def.badge];
  return looks.filter((i): i is string => !!i);
}

/** Gives `wallet` the looks of the server achievements it earned that it lacks: looks added to an achievement after it was
 * earned (the Achievement Looks workshop, 2026-12-12: every look also for what was earned before). The count given. */
export async function giveMissingLooks(db: Admin, wallet: string, earned: readonly string[], now: number): Promise<number> {
  const want = new Set<string>();
  for (const id of earned) {
    const def = SERVER.find((a) => a.id === id);
    if (def) for (const item of looksOf(def)) want.add(item);
  }
  if (!want.size) return 0;
  const have = new Set((await q(db.from("owned").select("item").eq("wallet", wallet).in("item", [...want]))).map((r: Row) => String(r.item)));
  let given = 0;
  for (const item of want) {
    if (have.has(item)) continue;
    await give(db, wallet, item, "achievement", now);
    given++;
  }
  return given;
}

/** The keys of `whats` not worked out yet. */
async function notChecked(db: Admin, whats: string[]): Promise<string[]> {
  if (!whats.length) return [];
  const done = new Set((await q(db.from("ach_checked").select("what").in("what", whats))).map((r: Row) => String(r.what)));
  return whats.filter((w) => !done.has(w));
}

/** The closed days of the last week not worked out yet: the daily's top 1, 3 and 10, the top 100's streaks, the
 * developer beaten. A day closes an hour after its end (the receipt still takes its dailies until then). Each day once:
 * its ach_checked row goes in when the work is done (a failure part way is worked out again by the next ask; the
 * awards are kept once each, so two asks at once give nothing twice). */
export async function closeDays(db: Admin, now: number) {
  const days: string[] = [];
  for (let back = LATE_DAYS; back >= 1; back--) {
    const day = utcDay(now - back * DAY_MS);
    if (Date.parse(day + "T00:00:00Z") + DAY_MS + DAY_GRACE_MS < now) days.push("day:" + day);
  }
  const todo = await notChecked(db, days);
  if (!todo.length) return;
  const dev = await q(db.from("ach_settings").select("value").eq("key", "developer").maybeSingle());
  for (const what of todo) {
    const day = what.slice(4);
    const runs = await allRows(() => db.from("runs").select("id, player_id, total, em").eq("board", "daily").eq("day", day)
      .eq("hidden", false).order("id")) as unknown as { id: number; player_id: string; total: number; em?: boolean }[];
    const wallets = await walletsOfPlayers(db, rankPlayers(runs));
    // Each board its own (the Enhanced Movement in runs workshop, 2026-12-24: WITHOUT EM and WITH EM each rank on their own, and
    // the places that win something come from each): each side's first, top 3 and top 10. The WITH EM side's awards are kept
    // under "<day> em", so one wallet first on both sides the same day has both. The top 100 of either side is a Regular's day.
    const top100: string[] = [];
    for (const em of [false, true]) {
      const ranked = rankPlayers(runs.filter((r) => Boolean(r.em) === em));
      const top: string[] = [];
      for (const p of ranked) {
        const w = wallets.get(p);
        if (w && !top.includes(w)) top.push(w);  // a PC and a Deck of one Steam account: one place
        if (top.length >= 100) break;
      }
      const ref = em ? day + " em" : day;
      for (let i = 0; i < top.length; i++) {
        if (i < 1) await award(db, top[i], "lad-champ", ref, now);
        if (i < 3) await award(db, top[i], "lad-podium", ref, now);
        if (i < 10) await award(db, top[i], "lad-ten", ref, now);
        await insertOnce(db, "ach_day_top", { day, wallet: top[i] });
        if (!top100.includes(top[i])) top100.push(top[i]);
      }
    }
    // Seven days in a row in the top 100: earned on the seventh, the fourteenth...
    for (const w of top100) {
      const rows = await q(db.from("ach_day_top").select("day").eq("wallet", w).gte("day", utcDay(Date.parse(day) - 70 * DAY_MS)));
      const n = streakEnding(new Set(rows.map((r: Row) => String(r.day).slice(0, 10))), day);
      if (n >= 7 && n % 7 === 0) await award(db, w, "lad-regular", day, now);
    }
    // Beat the Developer: a better score on a daily the developer played (their own wallet never).
    const devId = dev?.value ? String(dev.value) : "";
    const devRuns = runs.filter((r) => r.player_id === devId);
    if (devRuns.length) {
      const devBest = Math.max(...devRuns.map((r) => Number(r.total)));
      const devWallet = (await walletsOfPlayers(db, [devId])).get(devId);
      for (const r of runs) {
        const w = Number(r.total) > devBest ? wallets.get(r.player_id) : undefined;
        if (w && w !== devWallet) await award(db, w, "sec-dev", "once", now);
      }
    }
    await insertOnce(db, "ach_checked", { what, at: new Date(now).toISOString() });
  }
}

/** The seasons over and not worked out: their BOUNTY top 10 and first (the season board's 'season' sums). */
export async function closeSeasons(db: Admin, now: number) {
  const seasons = await q(db.from("seasons").select("id, ends_at, test"));
  const over = seasons.filter((s: Row) => !s.test && Date.parse(s.ends_at) <= now).map((s: Row) => "season:" + s.id);
  for (const what of await notChecked(db, over)) {
    const id = Number(what.slice(7));
    const rows = await allRows(() => db.from("ledger").select("id, wallet, amount, kind").eq("season", id).eq("status", "paid").order("id"));
    const earned = new Map<string, number>();
    for (const r of rows) if (r.kind !== "purchase") earned.set(r.wallet, (earned.get(r.wallet) ?? 0) + Number(r.amount));
    const blocked = await blockedWallets(db, [...earned.keys()]);
    const order = [...earned.entries()].filter(([w, v]) => v > 0 && !blocked.has(w)).sort((a, b) => b[1] - a[1]).map(([w]) => w);
    for (let i = 0; i < Math.min(10, order.length); i++) {
      await award(db, order[i], "lad-season", what, now);
      if (i === 0) await award(db, order[i], "lad-one", what, now);
    }
    await insertOnce(db, "ach_checked", { what, at: new Date(now).toISOString() });
  }
}

/** The record boards' first places now (Best in Class, Dream Team, Star of the Show) and World First (the first won run
 * at Ascension 15, one player ever). Each once a wallet. Each board in the game's own order (board_view3): by score, then
 * arenas, then time, CO-OP too since 2026-12-21; the first run of a tie. An online record counts by itself here, its partner's
 * there or not. Each side its own (2026-12-24, the Enhanced Movement in runs workshop): the WITHOUT EM boards' firsts as before
 * ("once"), the WITH EM boards' kept under "once em", World First one player ever on each side. An online record is on its
 * pair's side, WITH EM when either of the pair's records says so (board_view4). */
export async function recordBoards(db: Admin, now: number) {
  // The online runs whose pair has a record with Enhanced Movement: every record of theirs is WITH EM (few: read whole).
  const emPairs = [...new Set((await allRows(() => db.from("runs").select("run_id").eq("paired", true).eq("em", true).eq("hidden", false)
    .order("id"))).map((r: Row) => String(r.run_id)))];
  const inEmPair = (r: Row) => Boolean(r.paired) && emPairs.includes(String(r.run_id));
  // The first of a read (in its order) on a side, for the boards an online record is on, a row or a few each: WITH EM, the
  // first of the records with it and of the EM pairs' others; WITHOUT EM, the first record without it that is no EM pair's
  // (a few skipped: the EM pairs' records without it).
  // deno-lint-ignore no-explicit-any
  const firstOn = async (build: () => any, em: boolean, before: (a: Row, b: Row) => boolean): Promise<Row | null> => {
    if (em) {
      const own = await q(build().eq("em", true).limit(1).maybeSingle());
      const pair = emPairs.length ? await q(build().eq("paired", true).in("run_id", emPairs).limit(1).maybeSingle()) : null;
      return own && pair ? (before(pair, own) ? pair : own) : own ?? pair;
    }
    for (let n = emPairs.length * 2 + 1; ; n *= 2) {
      const rows = await q(build().eq("em", false).limit(n));
      const hit = rows.find((r: Row) => !inEmPair(r));
      if (hit || rows.length < n || n >= PAGE) return hit ?? null;
    }
  };
  // The boards' order (ranked, arenas, time, id) and World First's (id).
  const byBoard = (a: Row, b: Row) =>
    Number(a.ranked) !== Number(b.ranked) ? Number(a.ranked) > Number(b.ranked)
    : Number(a.arenas_cleared) !== Number(b.arenas_cleared) ? Number(a.arenas_cleared) > Number(b.arenas_cleared)
    : Number(a.seconds) !== Number(b.seconds) ? Number(a.seconds) < Number(b.seconds) : Number(a.id) < Number(b.id);
  const byId = (a: Row, b: Row) => Number(a.id) < Number(b.id);
  // deno-lint-ignore no-explicit-any
  const ordered = (b: any) =>
    b.eq("hidden", false).order("ranked", { ascending: false }).order("arenas_cleared", { ascending: false }).order("seconds").order("id");
  for (const em of [false, true]) {
    const ref = em ? "once em" : "once";
    // One player's boards: the record's own side.
    // deno-lint-ignore no-explicit-any
    const best = (b: any) => ordered(b.eq("em", em)).limit(1).maybeSingle();
    const firsts: [string, Row | null][] = [];
    for (const length of ["short", "long", "marathon"]) {
      firsts.push(["lad-class", await q(best(db.from("runs").select("player_id").eq("board", "runs").eq("length", length)
        .eq("players", 1).eq("endless", false)))]);
    }
    firsts.push(["lad-team", await firstOn(() => ordered(db.from("runs").select("id, player_id, ranked, arenas_cleared, seconds, paired, run_id")
      .eq("board", "runs").eq("players", 2)), em, byBoard)]);
    firsts.push(["lad-show", await q(best(db.from("runs").select("player_id").eq("board", "style")))]);
    const someone = await q(db.from("ach_awards").select("wallet").eq("id", "lad-first").eq("ref", ref).limit(1));
    if (!someone.length) {
      const first = await firstOn(() => db.from("runs").select("id, player_id, paired, run_id").eq("board", "runs").eq("completed", true)
        .eq("ascension", 15).eq("hidden", false).order("id"), em, byId);
      if (first) firsts.push(["lad-first", first]);
    }
    const wallets = await walletsOfPlayers(db, firsts.filter(([, r]) => r).map(([, r]) => String(r!.player_id)));
    for (const [id, r] of firsts) {
      const w = r ? wallets.get(String(r.player_id)) : undefined;
      if (w) await award(db, w, id, ref, now);
    }
  }
}

export interface MissionState { id: string; progress: number; done: boolean }

/** The events' missions for a wallet: each one's progress from its players' runs in the event, the BOUNTY of one just done
 * (once, into the event's season), and the event's title and badge once every mission is done. */
export async function eventMissions(db: Admin, wallet: string, player: string, ids: readonly string[], now: number): Promise<MissionState[]> {
  const out: MissionState[] = [];
  const begun = eventsBegun(now);
  if (!begun.length) return out;
  const had = new Set((await q(db.from("event_done").select("mission").eq("wallet", wallet))).map((d: Row) => String(d.mission)));
  for (const e of begun) {
    const runs = await q(db.from("runs").select("board, online, kills, total, arenas:receipt->arenas").in("player_id", [...ids])
      .eq("hidden", false).gte("created_at", e.starts).lt("created_at", e.ends).limit(10000)) as EventRun[];
    let all = true;
    for (const m of e.missions) {
      const progress = missionProgress(m.kind, runs);
      let done = had.has(m.id);
      if (!done && progress >= m.target && missionOpen(e, now)) {
        if (await insertOnce(db, "event_done", { wallet, mission: m.id, at: new Date(now).toISOString() }) && m.bounty > 0) {
          await insertOnce(db, "ledger", {
            wallet, player, season: e.season, kind: "event", amount: m.bounty, points: 0, ref: `event:${m.id}:${wallet}`,
            status: "paid", note: e.id,
          });
        }
        done = true;
      }
      all &&= done;
      out.push({ id: m.id, progress: Math.min(progress, m.target), done });
    }
    if (all && e.missions.length) for (const item of [e.title, e.badge]) await give(db, wallet, item, "event", now);
  }
  return out;
}

/** Stores the claims (each id at the highest tier either PC sent: a Deck behind the PC never lowers one). */
export async function storeClaims(db: Admin, wallet: string, raw: unknown, now: number): Promise<void> {
  const claims = cleanClaims(raw);
  if (!Object.keys(claims).length) return;
  const old = new Map((await q(db.from("ach_claims").select("id, tier").eq("wallet", wallet))).map((r: Row) => [String(r.id), Number(r.tier)]));
  const at = new Date(now).toISOString();
  const rows = Object.entries(claims).filter(([id, tier]) => tier > (old.get(id) ?? 0))
    .map(([id, tier]) => ({ wallet, id, tier, points: claimPoints(id, tier), updated_at: at }));
  if (rows.length) await q(db.from("ach_claims").upsert(rows, { onConflict: "wallet,id" }));
}

export interface AchievementsPart {
  earned: { id: string; times: number; at: string }[];
  rarity: Record<string, number>;
  players: number;
  missions: MissionState[];
  points: number;
}

/** The state answer's `achievements`: the claims stored, the closed days and seasons and the record boards worked out,
 * then this wallet's. */
export async function achievementsPart(db: Admin, player: { id: string; steam_id?: string | null }, ids: readonly string[],
  claims: unknown, now: number): Promise<AchievementsPart> {
  const wallet = walletOf(player);
  await storeClaims(db, wallet, claims, now);
  await closeDays(db, now);
  await closeSeasons(db, now);
  await recordBoards(db, now);
  const missions = await eventMissions(db, wallet, player.id, ids, now);
  const mine = await q(db.from("ach_earned").select("id, times, points, last_at").eq("wallet", wallet));
  await giveMissingLooks(db, wallet, mine.map((r: Row) => String(r.id)), now);
  const stored = await q(db.from("ach_claims").select("points").eq("wallet", wallet));
  const counted = ((await q(db.rpc("ach_rarity"))) ?? []) as unknown as { id: string; n: number | string; players: number | string }[];
  const { rarity, players } = rarityOf(counted);
  return {
    earned: mine.map((r: Row) => ({ id: String(r.id), times: Number(r.times), at: String(r.last_at) })),
    rarity,
    players,
    missions,
    points: [...stored, ...mine].reduce((s: number, r: Row) => s + Number(r.points), 0),
  };
}
