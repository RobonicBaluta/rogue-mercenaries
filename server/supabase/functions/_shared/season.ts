// The Season Shop (server/supabase/SEASON.md; the user's Season Shop and VIP workshop, desk card online-shop, 2026-12-10):
// BOUNTY for accepted runs, weekly contracts, the shop, gifts, the Steam link, Ko-fi supporters and the desk's actions.
// The pure rules come first (the Node tests import them: server/supabase/tests/season.test.ts); then the parts that touch
// the database, each taking the functions' admin client (`adminClient()` in Deno, a fake in the tests) and answering
// {status, body}, so the index.ts handlers stay thin. The money-moving steps that must not race (a buy, a gift, the link's
// wallet move, a wipe) are SQL functions of migration 20261210140000_season.sql, called through rpc.
import { CATALOGUE, type CatalogueItem, CONTRACTS, type ContractPool, type GoalKind, RULES, type Rules, type Tier, TIERS } from "./season_data.ts";
import { achievementsPart, keptPcLook, storeClaims } from "./achievements.ts";

// ---- Words ---------------------------------------------------------------------------------------------------------

const DAY_MS = 86400000;
export const WALLET = /^(s:[0-9]{17}|p:[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})$/;
export const ITEM = /^[a-z0-9][a-z0-9-]{0,63}$/;
export const SLOTS = ["plate", "title", "badge", "colour"] as const;
export type Slot = (typeof SLOTS)[number];
/** A gun of season.json's guns (a finish's `gun`). */
export const GUN = /^[a-z0-9]{1,8}$/;

/** Crockford's base32: 0-9 and A-Z without I, L, O and U. */
export const CROCKFORD = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
export const TAG = /^RM-[0-9A-HJKMNP-TV-Z]{5}$/;

/** A new tag from five random bytes: RM- and 5 Crockford characters (32 divides 256, so each is equally likely). */
export function makeTag(random: Uint8Array): string {
  let out = "RM-";
  for (let i = 0; i < 5; i++) out += CROCKFORD[random[i] % 32];
  return out;
}

/** Five typed characters as a tag's: upper case, Crockford's look-alikes read as theirs (I and L as 1, O as 0); null with a U. */
function tagChars(five: string): string | null {
  const s = five.toUpperCase().replace(/[IL]/g, "1").replace(/O/g, "0");
  return /U/.test(s) ? null : "RM-" + s;
}

/** A tag as a person typed it (the desk, the bot): case ignored, the dash optional. null when it is not one. */
export function normalTag(text: unknown): string | null {
  if (typeof text !== "string") return null;
  const m = /^\s*RM-?([0-9A-Z]{5})\s*$/i.exec(text);
  return m ? tagChars(m[1]) : null;
}

/** The first tag in a Ko-fi message (RM-?XXXXX, case ignored, not inside a longer word), or null. */
export function findTag(message: unknown): string | null {
  if (typeof message !== "string") return null;
  for (const m of message.matchAll(/(?<![0-9A-Z])RM-?([0-9A-Z]{5})(?![0-9A-Z])/gi)) {
    const tag = tagChars(m[1]);
    if (tag) return tag;
  }
  return null;
}

export interface PlayerRow {
  id: string;
  name?: string;
  steam_id: string | null;
  tag?: string | null;
  blocked: boolean;
}

/** A player's wallet: s:<steamid64> once linked to Steam, else p:<players.id> (the install's holding wallet). */
export function walletOf(p: { id: string; steam_id?: string | null }): string {
  return p.steam_id ? "s:" + p.steam_id : "p:" + p.id;
}

export interface Season {
  id: number;
  name: string;
  year: number;
  starts_at: string;
  ends_at: string;
  test: boolean;
}

/** The season on at `now`: starts_at <= now < ends_at (the latest start if two overlap), or null. */
export function currentSeason(rows: readonly Season[] | null | undefined, now: number): Season | null {
  let best: Season | null = null;
  for (const s of rows ?? []) {
    const a = Date.parse(s.starts_at), b = Date.parse(s.ends_at);
    if (a <= now && now < b && (!best || a > Date.parse(best.starts_at))) best = s;
  }
  return best;
}

/** The UTC day of a time, "2026-12-10". */
export function utcDay(ms: number): string {
  return new Date(ms).toISOString().slice(0, 10);
}

/** 2000000 as "2,000,000" (the same on every server, whatever its locale). */
export function grouped(n: number): string {
  return String(Math.trunc(n)).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
}

// ---- Paying a run ---------------------------------------------------------------------------------------------------

/** A run's points: the score raised by Ascension (runs.ranked) on the runs board, the total on the daily and style boards. */
export function pointsOf(run: { board: string; total: number; ranked?: number | null }): number {
  const p = run.board === "runs" ? (run.ranked ?? run.total) : run.total;
  return Number.isSafeInteger(p) && p > 0 ? p : 0;
}

export interface PayInput {
  points: number;
  board: string;
  online: boolean;
  players: number;
  /** The wallet has no earlier daily of this daily's day. */
  firstDaily: boolean;
  /** The wallet's run rows of this UTC day so far, paid or held: their amounts and their points. */
  paidToday: number;
  pointsToday: number;
}

export interface Pay {
  amount: number;
  status: "paid" | "held";
  /** What the ledger row's note says: the bonuses and the day's cut. */
  note: string;
  /** Why it was held, or the note. */
  why: string;
}

const hundredths = (x: number) => BigInt(Math.round(x * 100));
const multText = (x: number) => "x" + Math.round(x * 100) / 100;

/**
 * The pay rules (SEASON.md "Paying a run"): points; a first daily of the day x daily_first_mult, an online two-player run x
 * online_mult (rounded down); the part that fits under day_full today is paid in full, the rest at past_day_full (rounded
 * down); held when the run's points > review_run or the day's points with this run's > review_day. Whole-number maths
 * (multipliers as hundredths), so 1.10 never pays a point less than it should.
 */
export function payFor(i: PayInput, rules: Rules = RULES): Pay {
  const notes: string[] = [];
  let num = 1n, den = 1n;
  if (i.board === "daily" && i.firstDaily) {
    num *= hundredths(rules.daily_first_mult);
    den *= 100n;
    notes.push("first daily " + multText(rules.daily_first_mult));
  }
  if (i.online && i.players === 2) {
    num *= hundredths(rules.online_mult);
    den *= 100n;
    notes.push("online " + multText(rules.online_mult));
  }
  const pay = (BigInt(Math.max(0, i.points)) * num) / den;
  const room = BigInt(Math.max(0, rules.day_full - Math.max(0, i.paidToday)));
  const full = pay < room ? pay : room;
  const rest = pay - full;
  const amount = full + (rest * hundredths(rules.past_day_full)) / 100n;
  if (rest > 0n) notes.push(`past the day's ${grouped(rules.day_full)} at ${Math.round(rules.past_day_full * 100)}%`);
  const note = notes.join(", ");
  let why = note;
  let status: Pay["status"] = "paid";
  if (i.points > rules.review_run) {
    status = "held";
    why = `waits for review: a run over ${grouped(rules.review_run)} points`;
  } else if (i.pointsToday + i.points > rules.review_day) {
    status = "held";
    why = `waits for review: over ${grouped(rules.review_day)} points today`;
  }
  return { amount: Number(amount), status, note, why };
}

/** Is this daily the wallet's first of its day? `earlier`: the wallet's other dailies of the same day, by runs.id. */
export function isFirstDaily(runId: number, day: string | null, earlier: readonly { id: number; day: string | null }[]): boolean {
  return !earlier.some((r) => r.day === day && r.id < runId);
}

// ---- Contracts ------------------------------------------------------------------------------------------------------

/** The ISO week (UTC) of a time, "2026-W50": weeks start on Monday, week 1 holds the year's first Thursday. */
export function isoWeek(ms: number): string {
  const d = new Date(ms);
  const day0 = Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate());
  const dow = (new Date(day0).getUTCDay() + 6) % 7; // Monday 0 .. Sunday 6
  const thursday = day0 + (3 - dow) * DAY_MS;
  const year = new Date(thursday).getUTCFullYear();
  const week = 1 + Math.floor((thursday - Date.UTC(year, 0, 1)) / (7 * DAY_MS));
  return `${year}-W${String(week).padStart(2, "0")}`;
}

/** A week's first and last instant: [start, end) in milliseconds, or null for a week that does not exist. */
export function weekBounds(week: string): { start: number; end: number } | null {
  const m = /^(\d{4})-W(\d{2})$/.exec(week);
  if (!m) return null;
  const year = Number(m[1]), w = Number(m[2]);
  const jan4 = Date.UTC(year, 0, 4);
  const monday1 = jan4 - ((new Date(jan4).getUTCDay() + 6) % 7) * DAY_MS;
  const start = monday1 + (w - 1) * 7 * DAY_MS;
  if (w < 1 || isoWeek(start) !== week) return null;
  return { start, end: start + 7 * DAY_MS };
}

/** FNV-1a, 32 bits, of the text's UTF-8 bytes. */
export function fnv1a32(text: string): number {
  let h = 0x811c9dc5;
  for (const b of new TextEncoder().encode(text)) {
    h ^= b;
    h = Math.imul(h, 0x01000193) >>> 0;
  }
  return h >>> 0;
}

export type { GoalKind };

export interface Goal {
  slot: 1 | 2 | 3;
  /** easy, medium, hard (the tier's id). */
  tier: string;
  kind: GoalKind;
  /** The character, the boss's map name, the run length; the kind for online, daily and style. */
  id: string;
  text: string;
  target: number;
  reward: number;
  /** finish: the lowest Ascension the run may be at (0 any). */
  ascension: number;
}

function fill(text: string, n: number | null, name: string | null): string {
  return text.replace("{n}", n === null ? "" : grouped(n)).replace("{name}", name ?? "");
}

/**
 * The week's three goals, the same for everyone (the Season Shop Rework, 2026-12-11: easy, medium and hard, each its own
 * pool): slot s takes goal fnv1a32(`${s}:${week}`) mod its tier's goals; an arenas_as goal then takes its character by
 * fnv1a32(`${s}c:${week}`) (the salts keep the draws apart).
 */
export function drawContracts(week: string, pool: ContractPool = CONTRACTS): Goal[] {
  const hash = (salt: string) => fnv1a32(`${salt}:${week}`);
  return pool.tiers.map((tier): Goal => {
    const g = tier.goals[hash(String(tier.slot)) % tier.goals.length];
    const base = { slot: tier.slot, tier: tier.id, kind: g.kind, reward: tier.reward, ascension: g.ascension ?? 0 };
    switch (g.kind) {
      case "arenas_as": {
        const chars = g.characters ?? [];
        const [id, name] = chars[hash(`${tier.slot}c`) % chars.length];
        return { ...base, id, text: fill(g.text, g.target ?? 1, name), target: g.target ?? 1 };
      }
      case "boss":
        return { ...base, id: g.map ?? "", text: fill(g.text, null, null), target: 1 };
      case "finish":
        return { ...base, id: g.length ?? "", text: fill(g.text, null, null), target: 1 };
      default:
        return { ...base, id: g.kind, text: fill(g.text, g.target ?? 1, null), target: g.target ?? 1 };
    }
  });
}

/** A run of the wallet's week, as the contracts read it (runs' columns; `arenas` is the record's). */
export interface WeekRun {
  board: string;
  character: string;
  length: string;
  online: boolean;
  completed: boolean;
  arenas_cleared: number;
  total: number;
  /** The run's Ascension level (runs.ascension; 0 before 0.3.7). */
  ascension?: number | null;
  arenas?: { map?: unknown; boss?: unknown; cleared?: unknown }[] | null;
}

/**
 * A goal's progress over the week's accepted runs, at most its target. arenas_as: arenas cleared as the character; boss: a
 * run that cleared a boss arena on that map (1); finish: a completed run of that length at the goal's Ascension or higher
 * (1); online: arenas cleared online; daily and style: the best total on that board.
 */
export function progressOf(goal: Goal, runs: readonly WeekRun[]): number {
  let n = 0;
  switch (goal.kind) {
    case "arenas_as":
      for (const r of runs) if (r.character === goal.id) n += Math.max(0, r.arenas_cleared | 0);
      break;
    case "online":
      for (const r of runs) if (r.online) n += Math.max(0, r.arenas_cleared | 0);
      break;
    case "boss":
      n = runs.some((r) => Array.isArray(r.arenas) && r.arenas.some((a) => a && a.map === goal.id && a.boss === true && a.cleared === true)) ? 1 : 0;
      break;
    case "finish":
      n = runs.some((r) => r.length === goal.id && r.completed === true && (r.ascension ?? 0) >= goal.ascension) ? 1 : 0;
      break;
    case "daily":
    case "style":
      for (const r of runs) if (r.board === goal.kind && r.total > n) n = r.total;
      break;
  }
  return Math.min(n, goal.target);
}

/**
 * The hidden items a run earns (season.json `earn`; the Uroboros M92F: beat Uroboros Wesker at Ascension 10): its record
 * cleared that map's boss arena, at the item's Ascension or higher. Only the season's own items.
 */
export function earnedBy(
  receipt: { arenas?: unknown; ascension?: unknown },
  season: number,
  catalogue: readonly CatalogueItem[] = CATALOGUE,
): CatalogueItem[] {
  const arenas: { map?: unknown; boss?: unknown; cleared?: unknown }[] = Array.isArray(receipt.arenas) ? receipt.arenas : [];
  const level = typeof receipt.ascension === "number" && Number.isInteger(receipt.ascension) ? receipt.ascension : 0;
  return catalogue.filter((c) =>
    c.earn !== null && c.season === season && level >= (c.earn.ascension ?? 0) &&
    arenas.some((a) => a && a.map === c.earn!.boss && a.boss === true && a.cleared === true)
  );
}

/** A contract's ledger ref: one a goal, a week and a wallet. */
export function contractRef(week: string, slot: number, wallet: string): string {
  return `contract:${week}:${slot}:${wallet}`;
}

// ---- Supporters -----------------------------------------------------------------------------------------------------

export interface TierView {
  id: string | null;
  name: string | null;
  eur: number;
  next_id: string | null;
  next_eur: number | null;
}

/** A wallet's tier from its assigned payments' sum: the highest reached (null below the first), and the next one. null
 * when the wallet never gave. */
export function tierOf(eur: number, tiers: readonly Tier[] = TIERS): TierView | null {
  if (!(eur > 0)) return null;
  let reached: Tier | null = null, next: Tier | null = null;
  for (const t of tiers) {
    if (t.eur <= eur + 1e-9) reached = t;
    else if (!next) next = t;
  }
  return {
    id: reached?.id ?? null, name: reached?.name ?? null, eur: Math.round(eur * 100) / 100,
    next_id: next?.id ?? null, next_eur: next?.eur ?? null,
  };
}

export interface KofiPayment {
  id: string;
  at: string;
  amount: string; // "3.00": numeric(10,2) as text, exactly
  currency: string;
  kind: string;
  monthly: boolean;
  from_name: string;
  public: boolean;
  message: string;
  token: string;
  raw: Record<string, unknown>;
}

// deno-lint-ignore no-control-regex
const clip = (v: unknown, max: number) => (typeof v === "string" ? v.replace(/[\u0000-\u001f\u007f]/g, " ").trim().slice(0, max) : "");

/** Ko-fi's webhook body (application/x-www-form-urlencoded, one field `data` holding JSON), or why it is refused. The
 * email, the verification token and a shop order's shipping address never reach `raw`. */
export function parseKofi(body: string): KofiPayment | string {
  if (typeof body !== "string" || body.length > 65536) return "no body";
  const data = new URLSearchParams(body).get("data");
  if (!data) return "no data field";
  let x: unknown;
  try {
    x = JSON.parse(data);
  } catch {
    return "data is not JSON";
  }
  if (typeof x !== "object" || x === null || Array.isArray(x)) return "data is not an object";
  const d = x as Record<string, unknown>;
  const id = d.kofi_transaction_id;
  if (typeof id !== "string" || !/^[A-Za-z0-9._:-]{1,100}$/.test(id)) return "no kofi_transaction_id";
  if (typeof d.verification_token !== "string") return "no verification_token";
  const amountText = typeof d.amount === "number" ? String(d.amount) : d.amount;
  if (typeof amountText !== "string" || !/^\d{1,8}(\.\d+)?$/.test(amountText.trim())) return "bad amount";
  const at = typeof d.timestamp === "string" ? Date.parse(d.timestamp) : NaN;
  if (Number.isNaN(at)) return "bad timestamp";
  const raw: Record<string, unknown> = { ...d };
  delete raw.email;
  delete raw.verification_token;
  delete raw.shipping;
  return {
    id,
    at: new Date(at).toISOString(),
    amount: Number(amountText.trim()).toFixed(2),
    currency: clip(d.currency, 8).toUpperCase(),
    kind: clip(d.type, 32),
    monthly: d.is_subscription_payment === true,
    from_name: clip(d.from_name, 100),
    public: d.is_public === true,
    message: clip(d.message, 1000),
    token: d.verification_token,
    raw,
  };
}

/** Two secrets compared without stopping at the first difference. */
export function sameSecret(a: string, b: string): boolean {
  const x = new TextEncoder().encode(a), y = new TextEncoder().encode(b);
  let diff = x.length ^ y.length;
  for (let i = 0; i < Math.max(x.length, y.length); i++) diff |= (x[i] ?? 0) ^ (y[i] ?? 0);
  return diff === 0;
}

// ---- The Steam link (OpenID 2.0) ------------------------------------------------------------------------------------

export const STEAM_OPENID = "https://steamcommunity.com/openid/login";
const OPENID_NS = "http://specs.openid.net/auth/2.0";
const IDENTIFIER_SELECT = "http://specs.openid.net/auth/2.0/identifier_select";
const CLAIMED = /^https?:\/\/steamcommunity\.com\/openid\/id\/([0-9]{17})$/;
export const LINK_MINUTES = 10;
// No I, O, 0 or 1 (the tester logs' code letters): a player may read it off the screen.
const LINK_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
export const LINK_CODE = /^[A-HJ-NP-Z2-9]{8}$/;

/** A link code from eight random bytes. */
export function makeLinkCode(random: Uint8Array): string {
  let out = "";
  for (let i = 0; i < 8; i++) out += LINK_LETTERS[random[i] % LINK_LETTERS.length];
  return out;
}

/** The public URL of a function, from SUPABASE_URL (a request's own origin may be Supabase's internal one). */
export function functionUrl(base: string, name: string): string {
  return `${base.replace(/\/+$/, "")}/functions/v1/${name}`;
}

/** Where Steam sends the player back: the steam-link function with the code and back=1. */
export function returnTo(linkUrl: string, code: string): string {
  return `${linkUrl}?c=${encodeURIComponent(code)}&back=1`;
}

/** Steam's sign-in page for a link code (OpenID 2.0 checkid_setup, identifier_select, realm = the function's origin). */
export function steamLoginUrl(linkUrl: string, code: string): string {
  const u = new URL(STEAM_OPENID);
  u.searchParams.set("openid.ns", OPENID_NS);
  u.searchParams.set("openid.mode", "checkid_setup");
  u.searchParams.set("openid.claimed_id", IDENTIFIER_SELECT);
  u.searchParams.set("openid.identity", IDENTIFIER_SELECT);
  u.searchParams.set("openid.return_to", returnTo(linkUrl, code));
  u.searchParams.set("openid.realm", new URL(linkUrl).origin);
  return u.toString();
}

/**
 * Steam's answer as it comes back (the query's openid.* fields), checked before asking Steam about it: an id_res of
 * OpenID 2.0 from Steam's own endpoint, for our return_to, with a claimed id of Steam's form (17 digits) that is also the
 * identity, and those fields among the signed ones. The signature itself is Steam's to confirm (check_authentication).
 */
export function steamReturn(q: URLSearchParams, expectedReturnTo: string): { steamId: string } | { error: string } {
  if (q.get("openid.mode") === "cancel") return { error: "the sign-in was cancelled" };
  if (q.get("openid.ns") !== OPENID_NS) return { error: "not an OpenID 2.0 answer" };
  if (q.get("openid.mode") !== "id_res") return { error: "not a sign-in answer" };
  if (q.get("openid.op_endpoint") !== STEAM_OPENID) return { error: "not Steam's answer" };
  if (q.get("openid.return_to") !== expectedReturnTo) return { error: "an answer for another page" };
  const claimed = q.get("openid.claimed_id") ?? "";
  const m = CLAIMED.exec(claimed);
  if (!m) return { error: "no Steam id in the answer" };
  if (q.get("openid.identity") !== claimed) return { error: "the identity is not the claimed id" };
  const signed = (q.get("openid.signed") ?? "").split(",");
  for (const f of ["op_endpoint", "claimed_id", "identity", "return_to", "response_nonce"]) {
    if (!signed.includes(f)) return { error: `${f} is not signed` };
  }
  if (!q.get("openid.sig") || !q.get("openid.assoc_handle")) return { error: "no signature" };
  return { steamId: m[1] };
}

/** The form Steam checks the answer with: every openid.* field received, the mode replaced by check_authentication. */
export function checkAuthBody(q: URLSearchParams): string {
  const out = new URLSearchParams();
  for (const [k, v] of q) if (k.startsWith("openid.") && k !== "openid.mode") out.append(k, v);
  out.set("openid.mode", "check_authentication");
  return out.toString();
}

/** Steam's key-value answer to check_authentication says the assertion is valid. */
export function steamSaysValid(text: string): boolean {
  return /^is_valid\s*:\s*true\s*$/m.test(text);
}

// ---- The database ---------------------------------------------------------------------------------------------------

// deno-lint-ignore no-explicit-any
export type Admin = any; // the supabase-js client the functions make (adminClient()); a structural fake in the tests

export interface Answer {
  status: number;
  body: Record<string, unknown>;
}

export interface TextAnswer {
  status: number;
  text: string;
  location?: string;
}

interface DbError {
  code?: string;
  message?: string;
}

class DbFailed extends Error {
  db: DbError;
  constructor(db: DbError) {
    super(db?.message ?? "database error");
    this.db = db;
  }
}

/** A query's data, or a throw. */
// deno-lint-ignore no-explicit-any
async function q<T = any>(p: PromiseLike<{ data: T; error: DbError | null }>): Promise<T> {
  const { data, error } = await p;
  if (error) throw new DbFailed(error);
  return data;
}

/** An rpc's first row (PostgREST answers a set-returning function with an array, a scalar or jsonb one with the value). */
// deno-lint-ignore no-explicit-any
type Row = Record<string, any>;

async function one(p: PromiseLike<{ data: unknown; error: DbError | null }>): Promise<Row> {
  const data = await q(p);
  const row = Array.isArray(data) ? data[0] : data;
  return (row ?? {}) as Row;
}

const ok = (body: Record<string, unknown>, status = 200): Answer => ({ status, body: { ok: true, ...body } });
const no = (status: number, reason: string, extra: Record<string, unknown> = {}): Answer => ({
  status,
  body: { ok: false, reason, ...extra },
});

function randomBytes(n: number): Uint8Array {
  return crypto.getRandomValues(new Uint8Array(n));
}

const SEASON_FIELDS = "id, name, year, starts_at, ends_at, test";

async function seasonNow(db: Admin, now: number): Promise<Season | null> {
  return currentSeason(await q(db.from("seasons").select(SEASON_FIELDS)), now);
}

/** The player rows behind a wallet (every install linked to the Steam account, or the one install). */
async function walletPlayers(db: Admin, player: PlayerRow): Promise<string[]> {
  if (!player.steam_id) return [player.id];
  const rows: { id: string }[] = await q(db.from("players").select("id").eq("steam_id", player.steam_id));
  const ids = rows.map((r) => r.id);
  if (!ids.includes(player.id)) ids.push(player.id);
  return ids;
}

export interface Totals {
  balance: number;
  earned: number;
  lifetime: number;
  held: number;
  today: number;
  today_points: number;
}

async function totalsOf(db: Admin, wallet: string, season: number | null, day: string): Promise<Totals> {
  const t = await one(db.rpc("season_totals", { p_wallet: wallet, p_season: season, p_day: day }));
  return {
    balance: Number(t.balance ?? 0),
    earned: Number(t.earned ?? 0),
    lifetime: Number(t.lifetime ?? 0),
    held: Number(t.held ?? 0),
    today: Number(t.today ?? 0),
    today_points: Number(t.today_points ?? 0),
  };
}

async function eurOf(db: Admin, wallet: string): Promise<number> {
  const v = await q(db.rpc("season_eur", { p_wallet: wallet }));
  return Number(Array.isArray(v) ? v[0] : v) || 0;
}

const PAGE = 1000; // PostgREST's default most rows an answer

/** The wallet's accepted (not hidden) runs of an ISO week, page by page. */
async function weekRuns(db: Admin, ids: string[], week: string): Promise<WeekRun[]> {
  const b = weekBounds(week);
  if (!b) return [];
  const out: WeekRun[] = [];
  for (let from = 0; from < 50 * PAGE; from += PAGE) {
    const page: WeekRun[] = await q(
      db.from("runs")
        .select("id, board, character, length, online, completed, arenas_cleared, total, ascension, arenas:receipt->arenas")
        .in("player_id", ids)
        .eq("hidden", false)
        .gte("created_at", new Date(b.start).toISOString())
        .lt("created_at", new Date(b.end).toISOString())
        .order("id")
        .range(from, from + PAGE - 1),
    );
    out.push(...page);
    if (page.length < PAGE) break;
  }
  return out;
}

export interface Bounty {
  amount: number;
  status: "paid" | "held" | "none";
  why: string;
  contracts: { slot: number; text: string; reward: number }[];
  /** The hidden items this run earned (season.json `earn`), each the first time. */
  earned?: { item: string; name: string }[];
}

export interface RunRow {
  id: number;
  board: string;
  day: string | null;
  total: number;
  ranked: number | null;
  online: boolean;
  players: number;
  created_at: string;
}

/**
 * A run's BOUNTY (SEASON.md "Paying a run"), called by submit after the run's insert. Never throws: an error is logged and
 * answers status none, so the submit still answers 201.
 */
export async function payRun(
  db: Admin,
  player: PlayerRow,
  run: RunRow,
  receipt: { version: string; arenas?: unknown; ascension?: unknown },
  now = Date.now(),
): Promise<Bounty> {
  try {
    return await payRunOrThrow(db, player, run, receipt, now);
  } catch (e) {
    console.error("season: payRun failed", run?.id, e instanceof DbFailed ? e.db : e);
    return { amount: 0, status: "none", why: "the season is not answering", contracts: [] };
  }
}

async function payRunOrThrow(
  db: Admin,
  player: PlayerRow,
  run: RunRow,
  receipt: { version: string; arenas?: unknown; ascension?: unknown },
  now: number,
): Promise<Bounty> {
  const none = (why: string): Bounty => ({ amount: 0, status: "none", why, contracts: [] });
  const v = await q(db.from("versions").select("bounty").eq("version", receipt.version).maybeSingle());
  if (!v?.bounty) return none("this version does not pay BOUNTY");
  const season = await seasonNow(db, now);
  if (!season) return none("no season is on");
  if (player.blocked) return none("blocked");

  const wallet = walletOf(player);
  const ids = await walletPlayers(db, player);
  const at = Date.parse(run.created_at) || now;
  let firstDaily = false;
  if (run.board === "daily") {
    const earlier = await q(
      db.from("runs").select("id, day").in("player_id", ids).eq("board", "daily").eq("day", run.day).lt("id", run.id).limit(1),
    );
    firstDaily = isFirstDaily(run.id, run.day, earlier ?? []);
  }
  const t = await totalsOf(db, wallet, season.id, utcDay(at));
  const points = pointsOf(run);
  const pay = payFor({
    points, board: run.board, online: run.online, players: run.players, firstDaily, paidToday: t.today, pointsToday: t.today_points,
  });
  const { error } = await db.from("ledger").insert({
    wallet, player: player.id, season: season.id, kind: "run", amount: pay.amount, points, ref: `run:${run.id}`, run: run.id,
    status: pay.status, note: pay.note || null, created_at: new Date(at).toISOString(),
  });
  if (error) {
    if (error.code !== "23505") throw new DbFailed(error);
    const had = await q(db.from("ledger").select("amount, status").eq("ref", `run:${run.id}`).maybeSingle());
    return { amount: Number(had?.amount ?? 0), status: had?.status === "held" ? "held" : "paid", why: "paid already", contracts: [] };
  }
  const contracts = await payContracts(db, wallet, player.id, season.id, ids, at);
  const earned = await giveEarned(db, wallet, season.id, receipt);
  return { amount: pay.amount, status: pay.status, why: pay.why, contracts, earned };
}

/** The items the run earned (earnedBy) that the wallet does not own yet, given (owned via 'earned'). A run held for review
 * gives them too: they are looks only, and a desk wipe takes them with the season's other items. */
async function giveEarned(db: Admin, wallet: string, season: number, receipt: { arenas?: unknown; ascension?: unknown }) {
  const items = earnedBy(receipt, season);
  if (items.length === 0) return [];
  const had: { item: string }[] = await q(db.from("owned").select("item").eq("wallet", wallet).in("item", items.map((c) => c.item)));
  const have = new Set((had ?? []).map((o) => o.item));
  const fresh = items.filter((c) => !have.has(c.item));
  if (fresh.length === 0) return [];
  const { error } = await db.from("owned").upsert(
    fresh.map((c) => ({ wallet, item: c.item, season, via: "earned" })),
    { onConflict: "wallet,item", ignoreDuplicates: true },
  );
  if (error) throw new DbFailed(error);
  return fresh.map((c) => ({ item: c.item, name: c.name }));
}

/** After a run's row: each of the week's goals the wallet now meets and was not paid for adds a contract row (paid). */
async function payContracts(db: Admin, wallet: string, playerId: string, seasonId: number, ids: string[], at: number) {
  const week = isoWeek(at);
  const goals = drawContracts(week);
  const runs = await weekRuns(db, ids, week);
  const met = goals.filter((g) => progressOf(g, runs) >= g.target);
  if (!met.length) return [];
  const rows = met.map((g) => ({
    wallet, player: playerId, season: seasonId, kind: "contract", amount: g.reward, points: 0,
    ref: contractRef(week, g.slot, wallet), status: "paid", note: `${week}: ${g.text}`,
  }));
  const inserted: { ref: string }[] = await q(db.from("ledger").upsert(rows, { onConflict: "ref", ignoreDuplicates: true }).select("ref"));
  const fresh = new Set((inserted ?? []).map((r) => r.ref));
  return met.filter((g) => fresh.has(contractRef(week, g.slot, wallet))).map((g) => ({ slot: g.slot, text: g.text, reward: g.reward }));
}

/** The player's tag, given now if it has none (retried on the rare clash). */
async function tagOf(db: Admin, player: PlayerRow, random = randomBytes): Promise<string> {
  if (player.tag) return player.tag;
  for (let i = 0; i < 8; i++) {
    const tag = makeTag(random(5));
    const { data, error } = await db.from("players").update({ tag }).eq("id", player.id).is("tag", null).select("tag");
    if (error) {
      if (error.code === "23505") continue;
      throw new DbFailed(error);
    }
    if (data?.length) return tag;
    const row = await q(db.from("players").select("tag").eq("id", player.id).maybeSingle());
    if (row?.tag) return row.tag;
  }
  throw new Error("no free tag");
}

interface OwnedRow {
  item: string;
  season: number;
  via: string;
}

async function ownedOf(db: Admin, wallet: string): Promise<OwnedRow[]> {
  return await q(db.from("owned").select("item, season, via").eq("wallet", wallet).eq("wiped", false).order("at"));
}

export type LookView = Record<Slot, string | null> & { finishes: Record<string, string> };

/** A look row's finishes as shown: each gun's item while the wallet owns it (not wiped). */
export function shownFinishes(value: unknown, have: ReadonlySet<string>): Record<string, string> {
  const out: Record<string, string> = {};
  if (!value || typeof value !== "object" || Array.isArray(value)) return out;
  for (const [gun, item] of Object.entries(value as Record<string, unknown>)) {
    if (GUN.test(gun) && typeof item === "string" && have.has(item)) out[gun] = item;
  }
  return out;
}

/** The wallet's look as shown: an item it no longer owns, or owns wiped, reads as none. */
async function lookOf(db: Admin, wallet: string, owned?: OwnedRow[]): Promise<LookView> {
  const have = new Set((owned ?? await ownedOf(db, wallet)).map((o) => o.item));
  const row = await q(db.from("looks").select("plate, title, badge, colour, finishes").eq("wallet", wallet).maybeSingle());
  const shown = (v: unknown) => (typeof v === "string" && have.has(v) ? v : null);
  return {
    plate: shown(row?.plate), title: shown(row?.title), badge: shown(row?.badge), colour: shown(row?.colour),
    finishes: shownFinishes(row?.finishes, have),
  };
}

/** The achievements' looks the wallet's PC wears (`wear_pc`), as stored: null when the database has none yet (before
 * migration 20261214120000), so the state answers without `pc` and the game never sends them. */
async function pcOf(db: Admin, wallet: string): Promise<Partial<Record<Slot, string>> | null> {
  try {
    const row = await q(db.from("looks").select("pc").eq("wallet", wallet).maybeSingle());
    const pc = row?.pc;
    const out: Partial<Record<Slot, string>> = {};
    if (pc && typeof pc === "object" && !Array.isArray(pc))
      for (const slot of SLOTS) if (typeof pc[slot] === "string" && ITEM.test(pc[slot])) out[slot] = pc[slot];
    return out;
  } catch (e) {
    console.error("season: the looks' pc:", e);
    return null;
  }
}

/** `wear_pc {look: {plate, title, badge, colour}, claims?}` (the desk card wardrobe, 2026-12-14, the user: "the wardrobe
 * should be applied to the leaderboards too"): the achievements' looks the PC wears, which the boards (season_looks) show
 * over the season's, slot by slot. The claims it carries are stored first (as a state ask's); each look is kept only when
 * the wallet's claims have it (keptPcLook). Between seasons too. 200 {pc, refused}; 400 a look that is no object. */
export async function wearPc(db: Admin, player: PlayerRow, look: unknown, claims: unknown, now = Date.now()): Promise<Answer> {
  if (look !== null && (typeof look !== "object" || Array.isArray(look))) return no(400, "bad look");
  const wallet = walletOf(player);
  await storeClaims(db, wallet, claims, now);
  const rows = await q(db.from("ach_claims").select("id, tier").eq("wallet", wallet));
  const have: Record<string, number> = {};
  for (const r of rows ?? []) have[String(r.id)] = Number(r.tier);
  const { pc, refused } = keptPcLook(look, have);
  await q(db.from("looks").upsert({ wallet, pc, updated_at: new Date(now).toISOString() }, { onConflict: "wallet" }));
  return ok({ pc, refused });
}

async function contractsOf(db: Admin, wallet: string, ids: string[], now: number) {
  const week = isoWeek(now);
  const b = weekBounds(week)!;
  const goals = drawContracts(week);
  const runs = await weekRuns(db, ids, week);
  const refs = goals.map((g) => contractRef(week, g.slot, wallet));
  const paid: { ref: string }[] = await q(db.from("ledger").select("ref").in("ref", refs));
  const have = new Set((paid ?? []).map((r) => r.ref));
  return {
    week,
    ends_at: new Date(b.end).toISOString(),
    goals: goals.map((g, i) => {
      const progress = progressOf(g, runs);
      return {
        slot: g.slot, tier: g.tier, text: g.text, target: g.target, progress, done: have.has(refs[i]) || progress >= g.target,
        reward: g.reward,
      };
    }),
  };
}

function dayRange(now: number): [string, string] {
  const start = Date.parse(utcDay(now) + "T00:00:00Z");
  return [new Date(start).toISOString(), new Date(start + DAY_MS).toISOString()];
}

async function giftsToday(db: Admin, wallet: string, now: number): Promise<number> {
  const [a, b] = dayRange(now);
  const { count, error } = await db.from("ledger").select("id", { count: "exact", head: true })
    .eq("wallet", wallet).eq("kind", "purchase").like("ref", `gift:${wallet}:%`).neq("status", "refused")
    .gte("created_at", a).lt("created_at", b);
  if (error) throw new DbFailed(error);
  return count ?? 0;
}

/** `state`: everything the game's SEASON screen shows. Answers even without a season (season null, no shop). */
export async function stateOf(db: Admin, player: PlayerRow, now = Date.now(), random = randomBytes, claims: unknown = null): Promise<Answer> {
  const tag = await tagOf(db, player, random);
  const season = await seasonNow(db, now);
  const wallet = walletOf(player);
  const ids = await walletPlayers(db, player);
  const t = await totalsOf(db, wallet, season?.id ?? null, utcDay(now));
  const owned = await ownedOf(db, wallet);
  const look = await lookOf(db, wallet, owned);
  const pc = await pcOf(db, wallet);
  const rows: Record<string, unknown>[] = season
    ? await q(
      db.from("catalogue").select("item, kind, name, price, season, sort, gun, finish, available_from").eq("season", season.id)
        .eq("hidden", false).order("sort"),
    )
    : [];
  // Each row as the game reads it; a finish with its gun and look, a later drop with `from` (the game shows it locked
  // until then, and NEW for 14 days after).
  const shop = (rows ?? []).map(({ available_from, gun, finish, ...r }) => ({
    ...r,
    ...(gun ? { gun, finish } : {}),
    ...(available_from ? { from: new Date(String(available_from)).toISOString() } : {}),
  }));
  return ok({
    season: season
      ? { id: season.id, name: season.name, year: season.year, starts_at: season.starts_at, ends_at: season.ends_at, test: season.test }
      : null,
    tag,
    linked: !!player.steam_id,
    wallet: { balance: t.balance, earned: t.earned, lifetime: t.lifetime, held: t.held, today: t.today, day_full: RULES.day_full },
    tier: tierOf(await eurOf(db, wallet)),
    look,
    ...(pc ? { pc } : {}),
    owned: owned.map((o) => ({ item: o.item, season: o.season, via: o.via })),
    shop,
    contracts: await contractsOf(db, wallet, ids, now),
    gifts_left: Math.max(0, RULES.gifts_per_day - await giftsToday(db, wallet, now)),
    achievements: await achievementsOrNull(db, player, ids, claims, now),
  });
}

/** The achievements part (achievements.ts); null when it fails, so the shop still answers. */
async function achievementsOrNull(db: Admin, player: PlayerRow, ids: string[], claims: unknown, now: number) {
  try {
    return await achievementsPart(db, player, ids, claims, now);
  } catch (e) {
    console.error("season: achievements:", e);
    return null;
  }
}

const NO_SEASON = () => no(503, "no season is on");
const LINK_FIRST = () => no(403, "link Steam first", { why: "link" });

/** `buy {item}`: 200 {balance, owned}; 403 {why: link}; 404 no such item; 409 owned; 402 not enough; 410 not on sale. */
export async function buy(db: Admin, player: PlayerRow, item: unknown, now = Date.now()): Promise<Answer> {
  if (typeof item !== "string" || !ITEM.test(item)) return no(400, "bad item");
  const season = await seasonNow(db, now);
  if (!season) return NO_SEASON();
  if (!player.steam_id) return LINK_FIRST();
  const wallet = walletOf(player);
  const r = await one(db.rpc("season_buy", { p_wallet: wallet, p_player: player.id, p_item: item, p_season: season.id }));
  switch (r.code) {
    case "ok":
      return ok({ balance: Number(r.balance), owned: (await ownedOf(db, wallet)).map((o) => ({ item: o.item, season: o.season, via: o.via })) });
    case "no_item":
      return no(404, "no such item");
    case "not_on_sale":
      return no(410, "not on sale");
    case "soon":
      return no(425, "on sale later", { why: "soon", from: r.from ?? null });
    case "owned":
      return no(409, "owned already");
    case "poor":
      return no(402, "not enough BOUNTY", { balance: Number(r.balance ?? 0) });
    default:
      throw new Error("season_buy answered " + JSON.stringify(r));
  }
}

/** `equip {slot, item|null}`: 200 {look}; 403 not owned (or wiped); 400 the item is not of that slot's kind.
 * `equip {slot: "finish", gun, item|null}`: the gun's finish (one per gun), or none. */
export async function equip(db: Admin, player: PlayerRow, slot: unknown, item: unknown, now = Date.now(), gun: unknown = null): Promise<Answer> {
  if (slot === "finish") return await equipFinish(db, player, gun, item, now);
  if (typeof slot !== "string" || !(SLOTS as readonly string[]).includes(slot)) return no(400, "bad slot");
  if (item !== null && (typeof item !== "string" || !ITEM.test(item))) return no(400, "bad item");
  const season = await seasonNow(db, now);
  if (!season) return NO_SEASON();
  const wallet = walletOf(player);
  if (item !== null) {
    const have = await q(db.from("owned").select("wiped").eq("wallet", wallet).eq("item", item).maybeSingle());
    if (!have || have.wiped) return no(403, "not owned");
    const cat = await q(db.from("catalogue").select("kind").eq("item", item).maybeSingle());
    if (!cat || cat.kind !== slot) return no(400, "not a " + slot);
  }
  await q(db.from("looks").upsert({ wallet, [slot]: item, updated_at: new Date(now).toISOString() }, { onConflict: "wallet" }));
  return ok({ look: await lookOf(db, wallet) });
}

/** A gun's finish: 200 {look}; 403 not owned (or wiped); 400 not a finish of that gun. */
async function equipFinish(db: Admin, player: PlayerRow, gun: unknown, item: unknown, now: number): Promise<Answer> {
  if (typeof gun !== "string" || !GUN.test(gun)) return no(400, "bad gun");
  if (item !== null && (typeof item !== "string" || !ITEM.test(item))) return no(400, "bad item");
  const season = await seasonNow(db, now);
  if (!season) return NO_SEASON();
  const wallet = walletOf(player);
  if (item !== null) {
    const have = await q(db.from("owned").select("wiped").eq("wallet", wallet).eq("item", item).maybeSingle());
    if (!have || have.wiped) return no(403, "not owned");
    const cat = await q(db.from("catalogue").select("kind, gun").eq("item", item).maybeSingle());
    if (!cat || cat.kind !== "finish" || cat.gun !== gun) return no(400, "not a finish of " + gun);
  }
  const row = await q(db.from("looks").select("finishes").eq("wallet", wallet).maybeSingle());
  const finishes: Record<string, unknown> =
    row?.finishes && typeof row.finishes === "object" && !Array.isArray(row.finishes) ? { ...row.finishes } : {};
  if (item === null) delete finishes[gun];
  else finishes[gun] = item;
  await q(db.from("looks").upsert({ wallet, finishes, updated_at: new Date(now).toISOString() }, { onConflict: "wallet" }));
  return ok({ look: await lookOf(db, wallet) });
}

const GIFT_UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;

/** `gift {item, to_player: uuid}` (the game: the partner's board id from the lobby's look, never their tag, which Steam's
 * public lobby data must not carry) or `gift {item, to: tag}`: 200 {balance}; 403 {why: link}; 404 no such player, tag or
 * item; 409 the other wallet owns it; 422 a set, or the giver's own wallet; 402 not enough; 410 not on sale; 429
 * gifts_per_day reached. */
export async function gift(db: Admin, player: PlayerRow, item: unknown, to: unknown, now = Date.now()): Promise<Answer> {
  const toPlayer = typeof to === "string" && GIFT_UUID.test(to) ? to : null;
  const tag = toPlayer ? null : normalTag(to);
  if (typeof item !== "string" || !ITEM.test(item) || (!toPlayer && !tag)) return no(400, "bad item or player");
  const season = await seasonNow(db, now);
  if (!season) return NO_SEASON();
  if (!player.steam_id) return LINK_FIRST();
  const target = toPlayer
    ? await q(db.from("players").select("id, steam_id, blocked").eq("id", toPlayer).maybeSingle())
    : await q(db.from("players").select("id, steam_id, blocked").eq("tag", tag).maybeSingle());
  if (!target || target.blocked) return no(404, toPlayer ? "no such player" : "no such tag");
  const from = walletOf(player), toWallet = walletOf(target);
  if (from === toWallet) return no(422, "your own wallet");
  const r = await one(db.rpc("season_gift", {
    p_from: from, p_player: player.id, p_to: toWallet, p_item: item, p_season: season.id, p_per_day: RULES.gifts_per_day,
  }));
  switch (r.code) {
    case "ok":
      return ok({ balance: Number(r.balance) });
    case "no_item":
      return no(404, "no such item");
    case "set":
      return no(422, "a set is not giftable");
    case "self":
      return no(422, "your own wallet");
    case "not_on_sale":
      return no(410, "not on sale");
    case "soon":
      return no(425, "on sale later", { why: "soon", from: r.from ?? null });
    case "owned":
      return no(409, "they own it already");
    case "limit":
      return no(429, `${RULES.gifts_per_day} gifts a day`);
    case "poor":
      return no(402, "not enough BOUNTY", { balance: Number(r.balance ?? 0) });
    default:
      throw new Error("season_gift answered " + JSON.stringify(r));
  }
}

/** `link`: a fresh link code (8 characters, 10 minutes; the player's older codes go) and the page that opens Steam. */
export async function startLink(db: Admin, player: PlayerRow, base: string, now = Date.now(), random = randomBytes): Promise<Answer> {
  await q(db.from("link_codes").delete().eq("player_id", player.id));
  const expires_at = new Date(now + LINK_MINUTES * 60000).toISOString();
  for (let i = 0; i < 8; i++) {
    const code = makeLinkCode(random(8));
    const { error } = await db.from("link_codes").insert({ code, player_id: player.id, expires_at });
    if (!error) return ok({ code, url: `${functionUrl(base, "steam-link")}?c=${code}`, expires_at });
    if (error.code !== "23505") throw new DbFailed(error);
  }
  throw new Error("no free link code");
}

const LINK_GONE = "This link is not valid any more. Start again from the game (MOD SETTINGS, STEAM LINK).";

async function liveCode(db: Admin, code: string | null, now: number): Promise<{ player_id: string } | null> {
  if (!code || !LINK_CODE.test(code)) return null;
  const row = await q(db.from("link_codes").select("player_id, expires_at").eq("code", code).maybeSingle());
  return row && Date.parse(row.expires_at) > now ? row : null;
}

/** steam-link `?c=<code>`: 302 to Steam's sign-in, or 410 for an unknown or expired code. */
export async function openSteam(db: Admin, code: string | null, base: string, now = Date.now()): Promise<TextAnswer> {
  if (!(await liveCode(db, code, now))) return { status: 410, text: LINK_GONE };
  const url = steamLoginUrl(functionUrl(base, "steam-link"), code!);
  return { status: 302, text: "To Steam: " + url, location: url };
}

/**
 * steam-link `?c=<code>&back=1&openid.*`: checks Steam's answer here and with Steam (`checkWithSteam` POSTs the form to
 * Steam's endpoint and answers its text), then sets players.steam_id and moves the holding wallet (season_link).
 */
export async function finishLink(
  db: Admin,
  query: URLSearchParams,
  base: string,
  checkWithSteam: (form: string) => Promise<string>,
  now = Date.now(),
): Promise<TextAnswer> {
  const code = query.get("c");
  const row = await liveCode(db, code, now);
  if (!row) return { status: 410, text: LINK_GONE };
  const r = steamReturn(query, returnTo(functionUrl(base, "steam-link"), code!));
  if ("error" in r) return { status: 400, text: `Steam's answer was not accepted (${r.error}). Start again from the game.` };
  let said: string;
  try {
    said = await checkWithSteam(checkAuthBody(query));
  } catch {
    return { status: 502, text: "Steam is not answering. Try again in a minute." };
  }
  if (!steamSaysValid(said)) return { status: 403, text: "Steam did not confirm the sign-in. Start again from the game." };
  const res = await one(db.rpc("season_link", { p_player: row.player_id, p_steam: r.steamId }));
  if (res.code === "ok") return { status: 200, text: "Steam linked. Go back to the game." };
  if (res.code === "other") return { status: 409, text: "This player is linked to another Steam account already." };
  return { status: 410, text: LINK_GONE };
}

/** The `season` function's actions for a checked player (the handler has checked the ID, the secret and the block). */
export async function seasonAction(db: Admin, player: PlayerRow, body: Record<string, unknown>, base: string, now = Date.now()): Promise<Answer> {
  switch (body.action) {
    case "state":
      return await stateOf(db, player, now, randomBytes, body.claims);
    case "buy":
      return await buy(db, player, body.item, now);
    case "equip":
      return await equip(db, player, body.slot, body.item, now, body.gun);
    case "wear_pc":
      return await wearPc(db, player, body.look ?? null, body.claims, now);
    case "gift":
      return await gift(db, player, body.item, body.to_player ?? body.to, now);
    case "link":
      return await startLink(db, player, base, now);
    default:
      return no(400, "no such action");
  }
}

// ---- Ko-fi ----------------------------------------------------------------------------------------------------------

/** Ko-fi's webhook: the token checked (no secret set: 503, nothing stored), the payment stored once by its transaction id,
 * assigned to the wallet of the first tag in its message (else unassigned). 200 for every stored payment and repeat. */
export async function storeKofi(db: Admin, body: string, secret: string | undefined): Promise<Answer> {
  if (!secret) return no(503, "the Ko-fi token is not set");
  const p = parseKofi(body);
  if (typeof p === "string") return no(400, p);
  if (!sameSecret(p.token, secret)) return no(401, "not Ko-fi's token");
  const tag = findTag(p.message);
  let wallet: string | null = null;
  if (tag) {
    const who = await q(db.from("players").select("id, steam_id").eq("tag", tag).maybeSingle());
    if (who) wallet = walletOf(who);
  }
  const status = wallet ? "assigned" : "unassigned";
  const { error } = await db.from("payments").insert({
    id: p.id, at: p.at, amount: p.amount, currency: p.currency, kind: p.kind, monthly: p.monthly, from_name: p.from_name,
    public: p.public, message: p.message, tag, wallet, status, raw: p.raw,
  });
  if (error) {
    if (error.code === "23505") return ok({ repeat: true });
    throw new DbFailed(error);
  }
  return ok({ status });
}

// ---- Rogue Desk and the bot -----------------------------------------------------------------------------------------

/** The hex SHA-256 of a desk key, as desk_keys keeps it (the tester-logs check). */
export async function sha256Hex(text: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text));
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}

export async function deskKeyKnown(db: Admin, key: string | null): Promise<boolean> {
  if (!key || key.length < 32 || key.length > 256) return false;
  const row = await q(db.from("desk_keys").select("hash").eq("hash", await sha256Hex(key)).maybeSingle());
  return !!row;
}

const PAYMENT_FIELDS = "id, at, amount, currency, kind, monthly, from_name, public, message, tag, wallet, status, raw, decided_at";

async function paymentStatus(db: Admin, id: unknown, patch: Record<string, unknown>, now: number): Promise<Answer> {
  if (typeof id !== "string" || !id) return no(400, "bad payment id");
  const rows = await q(db.from("payments").update({ ...patch, decided_at: new Date(now).toISOString() }).eq("id", id).select(PAYMENT_FIELDS));
  return rows?.length ? ok({ ...rows[0] }) : no(404, "no such payment"); // "the row": its fields are the answer
}

/** One desk action (SEASON.md "functions/season-desk"); the handler has checked the desk key. */
export async function deskAction(db: Admin, body: Record<string, unknown>, now = Date.now()): Promise<Answer> {
  switch (body.action) {
    case "queue":
      return ok({ rows: await q(db.rpc("season_desk_queue")) ?? [] });
    case "decide": {
      const id = body.id;
      if (typeof id !== "number" || !Number.isSafeInteger(id) || typeof body.ok !== "boolean") return no(400, "bad id or ok");
      const status = body.ok ? "paid" : "refused";
      const rows = await q(db.from("ledger").update({ status, decided_at: new Date(now).toISOString() }).eq("id", id).eq("status", "held").select("status"));
      if (rows?.length) return ok({ status });
      const cur = await q(db.from("ledger").select("status").eq("id", id).maybeSingle());
      return cur ? no(409, "not held", { status: cur.status }) : no(404, "no such row");
    }
    case "players": {
      const raw = typeof body.q === "string" ? body.q.trim().slice(0, 64) : "";
      const text = normalTag(raw) ?? raw; // a tag typed without its dash still finds its wallet
      return ok({ rows: await q(db.rpc("season_desk_players", { p_q: text })) ?? [] });
    }
    case "wipe": {
      const wallet = body.wallet;
      if (typeof wallet !== "string" || !WALLET.test(wallet)) return no(400, "bad wallet");
      const n = await q(db.rpc("season_wipe", { p_wallet: wallet, p_undo: body.undo === true }));
      return ok({ wallet, rows: Number(Array.isArray(n) ? n[0] : n) || 0 });
    }
    case "payments": {
      const un = await q(db.from("payments").select(PAYMENT_FIELDS).eq("status", "unassigned").order("at", { ascending: false }).limit(200));
      const rest = un.length < 200
        ? await q(db.from("payments").select(PAYMENT_FIELDS).neq("status", "unassigned").order("at", { ascending: false }).limit(200 - un.length))
        : [];
      return ok({ rows: [...un, ...rest] });
    }
    case "assign": {
      const tag = normalTag(body.tag);
      if (typeof body.id !== "string" || !tag) return no(400, "bad payment id or tag");
      const who = await q(db.from("players").select("id, steam_id").eq("tag", tag).maybeSingle());
      if (!who) return no(404, "no such tag");
      return await paymentStatus(db, body.id, { tag, wallet: walletOf(who), status: "assigned" }, now);
    }
    case "refund":
      return await paymentStatus(db, body.id, { status: "refunded" }, now);
    case "ignore":
      return await paymentStatus(db, body.id, { status: "ignored" }, now);
    case "supporters":
      return ok({ rows: await q(db.rpc("season_desk_supporters")) ?? [] });
    case "discord_claim":
      return await discordClaim(db, body.tag, body.discord_user, now);
    case "discord_unclaim": {
      const tag = normalTag(body.tag);
      if (!tag) return no(400, "bad tag");
      await q(db.from("discord_links").delete().eq("tag", tag));
      return ok({ tag });
    }
    case "discord_tiers":
      return ok({ rows: await q(db.rpc("season_discord_tiers")) ?? [] });
    default:
      return no(400, "no such action");
  }
}

/** The bot's /supporter: a Discord user claims a tag (their older claim goes). 200 {tier}; 404 no such tag; 409 the tag
 * is another user's. */
export async function discordClaim(db: Admin, tagText: unknown, user: unknown, now = Date.now()): Promise<Answer> {
  const tag = normalTag(tagText);
  if (!tag || typeof user !== "string" || !/^[0-9]{5,25}$/.test(user)) return no(400, "bad tag or Discord user");
  const who = await q(db.from("players").select("id, steam_id").eq("tag", tag).maybeSingle());
  if (!who) return no(404, "no such tag");
  const held = await q(db.from("discord_links").select("discord_user").eq("tag", tag).maybeSingle());
  if (held && held.discord_user !== user) return no(409, "the tag is claimed by another user");
  await q(db.from("discord_links").delete().eq("discord_user", user).neq("tag", tag));
  await q(db.from("discord_links").upsert({ tag, discord_user: user, at: new Date(now).toISOString() }, { onConflict: "tag" }));
  return ok({ tier: tierOf(await eurOf(db, walletOf(who)))?.id ?? null });
}

