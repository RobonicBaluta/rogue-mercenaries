// Runs held for a look, and what Rogue Desk does with them (the Cheaters workshop, 2026-12-17,
// https://claude.ai/artifact/71TMiAFKCJnzc1Qq5P4mer, "review"): a run over the rules' ceilings or with the game's trainer marks
// (receipt.ts reviewReason) arrives held, off the boards and unpaid; the desk's review list shows why, with Approve, Hide run
// and Block player; players' reports land in the same list. The player learns of it from the notices function (./notices.ts).
// The season-desk function routes the review_* and report_* actions here (deskReview); the submit function holds on arrival.
// The Interactive Leaderboard workshop (2026-12-19, https://claude.ai/artifact/6yuPBU8QJw6NMkjqt8Zbmu): the desk's Boards tab
// reads every run with runs_page (held and hidden ones too, receipts in) and works out its own sums; a run over its line is
// called Fine (review_fine: review 'fine', on the boards, the recheck and the notices leave it) or held for a look
// (review_hold: off the boards, its BOUNTY taken back until an approve), or hidden as before.
import { type Admin, type Answer, payRun, type PlayerRow, type RunRow } from "./season.ts";
import { HIDDEN_WHY } from "./notices.ts";
import { type Receipt, reviewReason } from "./receipt.ts";

interface DbError {
  code?: string;
  message?: string;
}

// deno-lint-ignore no-explicit-any
async function q<T = any>(p: PromiseLike<{ data: T; error: DbError | null }>): Promise<T> {
  const { data, error } = await p;
  if (error) throw new Error(error.message ?? "database error");
  return data;
}

const ok = (body: Record<string, unknown>, status = 200): Answer => ({ status, body: { ok: true, ...body } });
const no = (status: number, reason: string): Answer => ({ status, body: { ok: false, reason } });

const RUN_FIELDS = "id, player_id, run_id, board, day, total, ranked, online, players, created_at, hidden, review, review_why, reviewed_at";
const PAGE = 1000;

export const BLOCKED_WHY = "the player was blocked";
export const HELD_WHY = "held for a look at the run";
export const PAIR_WHY = "held with its partner's record";

function runId(v: unknown): number | null {
  return typeof v === "number" && Number.isSafeInteger(v) && v > 0 ? v : null;
}

function cleanWhy(v: unknown): string | null {
  if (typeof v !== "string") return null;
  const t = v.trim().replace(/\s+/g, " ").slice(0, 300);
  return t || null;
}

// deno-lint-ignore no-explicit-any
type Row = Record<string, any>;

async function playersById(db: Admin, ids: string[]): Promise<Map<string, Row>> {
  const out = new Map<string, Row>();
  const unique = [...new Set(ids)];
  for (let i = 0; i < unique.length; i += 200) {
    const rows: Row[] = await q(db.from("players").select("id, name, tag, steam_id, blocked").in("id", unique.slice(i, i + 200)));
    for (const p of rows ?? []) out.set(p.id, p);
  }
  return out;
}

async function runsById(db: Admin, ids: number[]): Promise<Map<number, Row>> {
  const out = new Map<number, Row>();
  const unique = [...new Set(ids)];
  for (let i = 0; i < unique.length; i += 200) {
    const rows: Row[] = await q(db.from("runs").select(RUN_FIELDS).in("id", unique.slice(i, i + 200)));
    for (const r of rows ?? []) out.set(r.id, r);
  }
  return out;
}

function shown(run: Row, players: Map<string, Row>): Row {
  const p = players.get(run.player_id);
  return {
    id: run.id, run_id: run.run_id, board: run.board, day: run.day, total: run.total, created_at: run.created_at, hidden: run.hidden,
    review: run.review ?? null, why: run.review_why ?? null, reviewed_at: run.reviewed_at ?? null,
    player: run.player_id, name: p?.name ?? null, tag: p?.tag ?? null, blocked: p?.blocked ?? false,
  };
}

/** The review list: the held runs (oldest first), the open reports, and the last fortnight's decisions (to undo one; a Fine
 * is one too). */
async function reviewList(db: Admin, now: number): Promise<Answer> {
  const held: Row[] = await q(db.from("runs").select(RUN_FIELDS).eq("review", "held").order("id").limit(500));
  const reports: Row[] = await q(db.from("reports").select("id, run, reason, reporter, created_at").is("closed_at", null).order("id").limit(500));
  const since = new Date(now - 14 * 86400000).toISOString();
  const recent: Row[] = await q(
    db.from("runs").select(RUN_FIELDS).in("review", ["hidden", "approved", "fine"]).gte("reviewed_at", since)
      .order("reviewed_at", { ascending: false }).limit(200),
  );
  const reported = await runsById(db, (reports ?? []).map((r) => r.run));
  const players = await playersById(db, [
    ...(held ?? []).map((r) => r.player_id), ...(recent ?? []).map((r) => r.player_id), ...[...reported.values()].map((r) => r.player_id),
    ...(reports ?? []).map((r) => r.reporter).filter((x) => typeof x === "string"),
  ]);
  return ok({
    held: (held ?? []).map((r) => shown(r, players)),
    reports: (reports ?? []).map((rep) => {
      const run = reported.get(rep.run);
      return {
        id: rep.id, reason: rep.reason, created_at: rep.created_at, reporter: players.get(rep.reporter)?.name ?? null,
        run: run ? shown(run, players) : { id: rep.run },
      };
    }),
    recent: (recent ?? []).map((r) => shown(r, players)),
  });
}

async function closeReports(db: Admin, runs: number[], outcome: string, now: number) {
  if (!runs.length) return;
  await q(db.from("reports").update({ closed_at: new Date(now).toISOString(), outcome }).in("run", runs).is("closed_at", null));
}

const TAKEN_BACK = "taken back ";

/**
 * Approve: the run goes back on the boards and is paid. A BOUNTY row a hide took back returns to what it was (its `was`: paid,
 * or held where the season's own check held it, for the season list to decide); a row refused or held for another reason stays
 * so. A run never paid (held on arrival) is paid now, as on the day it was played (payRun pays no blocked player).
 */
async function approve(db: Admin, id: number, now: number): Promise<Answer> {
  const run: Row | null = await q(db.from("runs").select(RUN_FIELDS + ", version, receipt").eq("id", id).maybeSingle());
  if (!run) return no(404, "no such run");
  if (run.review !== "held" && run.review !== "hidden") return no(409, "not held or hidden");
  const at = new Date(now).toISOString();
  await q(db.from("runs").update({ hidden: false, review: "approved", reviewed_at: at }).eq("id", id));
  await closeReports(db, [id], "fine", now);
  const rows: Row[] = await q(db.from("ledger").select("id, status, amount, was, note").eq("ref", `run:${id}`));
  const player: PlayerRow | null = await q(db.from("players").select("id, name, steam_id, tag, blocked").eq("id", run.player_id).maybeSingle());
  if (rows?.length) {
    if (player?.blocked) return ok({ id, review: "approved", bounty: 0, why: "blocked" });
    let bounty = 0;
    for (const l of rows) {
      if (l.status !== "refused" || typeof l.note !== "string" || !l.note.startsWith(TAKEN_BACK)) continue;
      const status = l.was === "held" ? "held" : "paid";
      await q(db.from("ledger").update({ status, was: null, decided_at: at, note: `approved after a look ${at.slice(0, 10)}` }).eq("id", l.id));
      if (status === "paid") bounty += Number(l.amount ?? 0);
    }
    return ok({ id, review: "approved", bounty });
  }
  if (!player) return ok({ id, review: "approved", bounty: 0 });
  const played = Date.parse(run.created_at);
  const bounty = await payRun(db, player, run as RunRow, { version: run.version, ...(run.receipt ?? {}) } as Receipt,
    Number.isFinite(played) ? played : now);
  return ok({ id, review: "approved", bounty: bounty.amount, status: bounty.status, why: bounty.why });
}

/** A run's BOUNTY rows, paid or held, refused with a note: what was paid, in Bounty. `was` keeps each row's status for an
 * approve to give back exactly that. */
async function takeBack(db: Admin, runId: number, text: string, at: string): Promise<number> {
  let taken = 0;
  const paid: Row[] = await q(db.from("ledger").select("id, amount, status").eq("ref", `run:${runId}`).in("status", ["paid", "held"]));
  for (const l of paid ?? []) {
    await q(db.from("ledger").update({
      status: "refused", was: l.status, decided_at: at, note: `${TAKEN_BACK}${at.slice(0, 10)}: ${text}`.slice(0, 300),
    }).eq("id", l.id));
    if (l.status === "paid") taken += Number(l.amount ?? 0);
  }
  return taken;
}

/** Hide: off the boards for good (until approved), its BOUNTY taken back. */
async function hideRuns(db: Admin, runs: Row[], why: string | null, now: number, outcome = "hidden"): Promise<number> {
  const at = new Date(now).toISOString();
  let taken = 0;
  for (const run of runs) {
    const text = why ?? run.review_why ?? HIDDEN_WHY;
    await q(db.from("runs").update({ hidden: true, review: "hidden", review_why: text, reviewed_at: at }).eq("id", run.id));
    taken += await takeBack(db, run.id, text, at);
  }
  await closeReports(db, runs.map((r) => r.id), outcome, now);
  return taken;
}

async function hide(db: Admin, id: number, why: string | null, now: number): Promise<Answer> {
  const run: Row | null = await q(db.from("runs").select(RUN_FIELDS).eq("id", id).maybeSingle());
  if (!run) return no(404, "no such run");
  const taken = await hideRuns(db, [run], why, now);
  return ok({ id, review: "hidden", taken });
}

/**
 * Fine (the Boards tab's "Fine"): a run on the boards that the desk's sums put over the line, looked at and left there. Its
 * review is 'fine': the desk's sums and the recheck leave it alone, and the player hears nothing (it never left the boards);
 * its open reports close as fine. A held or hidden run is approved instead (409 here), which also pays it.
 */
async function fine(db: Admin, id: number, now: number): Promise<Answer> {
  const run: Row | null = await q(db.from("runs").select(RUN_FIELDS).eq("id", id).maybeSingle());
  if (!run) return no(404, "no such run");
  if (run.hidden || run.review === "held" || run.review === "hidden") return no(409, "held or hidden: approve it");
  await q(db.from("runs").update({ review: "fine", reviewed_at: new Date(now).toISOString() }).eq("id", id));
  await closeReports(db, [id], "fine", now);
  return ok({ id, review: "fine" });
}

/**
 * Hold for a look (the Boards tab): a run on the boards goes off them, held with why (the player's game says so, as with
 * the ceilings), its BOUNTY taken back until an approve gives it back; Hide run then hides it for good. Its reports stay open.
 */
async function hold(db: Admin, id: number, why: string | null, now: number): Promise<Answer> {
  const run: Row | null = await q(db.from("runs").select(RUN_FIELDS).eq("id", id).maybeSingle());
  if (!run) return no(404, "no such run");
  if (run.hidden || run.review === "held" || run.review === "hidden") return no(409, "off the boards already");
  const at = new Date(now).toISOString();
  const text = why ?? HELD_WHY;
  await q(db.from("runs").update({ hidden: true, review: "held", review_why: text, reviewed_at: at }).eq("id", id));
  const taken = await takeBack(db, id, text, at);
  return ok({ id, review: "held", taken });
}

/**
 * An online run's two records (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair"): the CO-OP board shows
 * them as one row once both are there and on the boards, so the run is the two's. A record held on arrival holds its
 * partner's (off the boards, its BOUNTY taken back until an approve), and one whose partner's record is held or hidden for a
 * look arrives held. Its partner's: the same run id, online, another player, the other side, each naming the other where it
 * names one. `row` is the record just saved, `held` why it was held on arrival (null: not). Answers why it is held, or null.
 */
export async function holdPair(
  db: Admin, row: { id: number; player_id: string; run_id: string }, r: Receipt, held: string | null, now: number,
): Promise<string | null> {
  const pair = r.online ? r.pair : undefined;
  if (!pair) return held;
  const rows: Row[] = await q(db.from("runs").select(RUN_FIELDS + ", receipt").eq("run_id", row.run_id).eq("online", true));
  const partners = (rows ?? []).filter((p) => {
    const theirs = p.receipt?.pair;
    if (p.id === row.id || p.player_id === row.player_id || typeof theirs !== "object" || theirs === null) return false;
    if (theirs.host === pair.host) return false;
    if (pair.partner && pair.partner !== p.player_id) return false;
    return !(typeof theirs.partner === "string" && theirs.partner && theirs.partner !== row.player_id);
  });
  const off = (p: Row) => p.review === "held" || p.review === "hidden";
  const at = new Date(now).toISOString();
  if (held) {
    for (const p of partners.filter((p) => !off(p))) {
      const text = `${PAIR_WHY}: ${held}`.slice(0, 300);
      await q(db.from("runs").update({ hidden: true, review: "held", review_why: text, reviewed_at: at }).eq("id", p.id));
      await takeBack(db, p.id, text, at);
    }
    return held;
  }
  const looked = partners.find(off);
  if (!looked) return null;
  const text = `${PAIR_WHY}: ${looked.review_why ?? HELD_WHY}`.slice(0, 300);
  await q(db.from("runs").update({ hidden: true, review: "held", review_why: text, reviewed_at: at }).eq("id", row.id));
  return text;
}

const PAGE_FIELDS = RUN_FIELDS + ", version, ascension, receipt";

/**
 * Every run for the Boards tab, held and hidden ones too, receipts in: `limit` (at most 1000) after the id `after`, oldest
 * first; each page with its players (name, tag, blocked, verified: never the Steam id; `person`: one id for all the ids of
 * one person, the boards' own answer, board_people; null when blocked) and the seasons (none a test).
 */
async function runsPage(db: Admin, body: Record<string, unknown>): Promise<Answer> {
  const after = body.after === undefined || body.after === 0 ? 0 : runId(body.after);
  if (after === null) return no(400, "bad after");
  const want = body.limit === undefined ? PAGE : runId(body.limit);
  if (want === null) return no(400, "bad limit");
  const limit = Math.min(PAGE, want);
  const rows: Row[] = await q(db.from("runs").select(PAGE_FIELDS).gt("id", after).order("id").limit(limit));
  const players = await playersById(db, (rows ?? []).map((r) => r.player_id));
  const people = new Map<string, string>();
  const ids = [...players.keys()];
  for (let i = 0; i < ids.length; i += 200) {
    const part: Row[] = await q(db.rpc("board_people", { p_players: ids.slice(i, i + 200) }));
    for (const p of part ?? []) people.set(p.player, p.person);
  }
  const seasons: Row[] = await q(db.from("seasons").select("id, name, year, starts_at, ends_at, test").order("id"));
  return ok({
    rows: rows ?? [],
    players: [...players.values()].map((p) => ({
      id: p.id, name: p.name ?? null, tag: p.tag ?? null, blocked: !!p.blocked, verified: typeof p.steam_id === "string" && p.steam_id !== "",
      person: people.get(p.id) ?? null,
    })),
    seasons: (seasons ?? []).filter((s) => !s.test).map((s) => ({ id: s.id, name: s.name, year: s.year, starts_at: s.starts_at, ends_at: s.ends_at })),
    more: (rows ?? []).length === limit,
  });
}

/** Block: the player posts no more; their held runs are hidden. Their other runs stay as they are. */
async function block(db: Admin, player: unknown, now: number, undo: boolean): Promise<Answer> {
  if (typeof player !== "string" || !/^[0-9a-f-]{36}$/.test(player)) return no(400, "bad player");
  const rows: Row[] = await q(db.from("players").update({ blocked: !undo }).eq("id", player).select("id"));
  if (!rows?.length) return no(404, "no such player");
  if (undo) return ok({ player, blocked: false });
  const held: Row[] = await q(db.from("runs").select(RUN_FIELDS).eq("player_id", player).eq("review", "held"));
  const taken = await hideRuns(db, held ?? [], BLOCKED_WHY, now, "blocked");
  // Reports on the player's runs that are still open: closed as blocked.
  const theirs: Row[] = await q(db.from("runs").select("id").eq("player_id", player).limit(5000));
  await closeReports(db, (theirs ?? []).map((r) => r.id), "blocked", now);
  return ok({ player, blocked: true, hidden: held?.length ?? 0, taken });
}

async function closeReport(db: Admin, id: unknown, outcome: unknown, now: number): Promise<Answer> {
  const n = runId(id);
  const o = outcome ?? "fine";
  if (!n || (o !== "fine" && o !== "hidden" && o !== "blocked")) return no(400, "bad report or outcome");
  const rows: Row[] = await q(db.from("reports").update({ closed_at: new Date(now).toISOString(), outcome: o }).eq("id", n).select("id"));
  return rows?.length ? ok({ id: n, outcome: o }) : no(404, "no such report");
}

/**
 * The checks over the season's past runs (the workshop's quick pick "past"): each run on the boards that a check now holds
 * goes held, off the boards. Its BOUNTY, paid already, stays until the desk hides it (then it is taken back).
 */
async function recheck(db: Admin, now: number): Promise<Answer> {
  const seasons: Row[] = await q(db.from("seasons").select("id, starts_at, ends_at"));
  const on = (seasons ?? []).filter((s) => Date.parse(s.starts_at) <= now && now < Date.parse(s.ends_at))
    .sort((a, b) => Date.parse(b.starts_at) - Date.parse(a.starts_at))[0];
  if (!on) return no(409, "no season is on");
  const held: Row[] = [];
  let checked = 0;
  let after = 0;
  for (let n = 0; n < 200; ++n) {
    const page: Row[] = await q(
      db.from("runs").select("id, run_id, player_id, receipt").eq("hidden", false).is("review", null).gt("id", after)
        .gte("created_at", on.starts_at).lt("created_at", on.ends_at).order("id").limit(PAGE),
    );
    for (const r of page ?? []) {
      ++checked;
      after = r.id;
      const why = r.receipt ? reviewReason(r.receipt as Receipt) : null;
      if (why) held.push({ id: r.id, run_id: r.run_id, player: r.player_id, why });
    }
    if (!page || page.length < PAGE) break;
  }
  const at = new Date(now).toISOString();
  for (const h of held) {
    await q(db.from("runs").update({ hidden: true, review: "held", review_why: h.why, reviewed_at: at }).eq("id", h.id).is("review", null));
  }
  return ok({ season: on.id, checked, held });
}

/** One desk action of the review list; null when `body.action` is not one. */
export async function deskReview(db: Admin, body: Record<string, unknown>, now = Date.now()): Promise<Answer | null> {
  switch (body.action) {
    case "review_list":
      return await reviewList(db, now);
    case "review_approve": {
      const id = runId(body.id);
      return id ? await approve(db, id, now) : no(400, "bad run id");
    }
    case "review_hide": {
      const id = runId(body.id);
      return id ? await hide(db, id, cleanWhy(body.why), now) : no(400, "bad run id");
    }
    case "review_fine": {
      const id = runId(body.id);
      return id ? await fine(db, id, now) : no(400, "bad run id");
    }
    case "review_hold": {
      const id = runId(body.id);
      return id ? await hold(db, id, cleanWhy(body.why), now) : no(400, "bad run id");
    }
    case "runs_page":
      return await runsPage(db, body);
    case "review_block":
      return await block(db, body.player, now, false);
    case "review_unblock":
      return await block(db, body.player, now, true);
    case "report_close":
      return await closeReport(db, body.id, body.outcome, now);
    case "review_recheck":
      return await recheck(db, now);
    default:
      return null;
  }
}
