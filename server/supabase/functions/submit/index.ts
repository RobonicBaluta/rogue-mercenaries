// A run's record arrives: POST {id, secret, receipt}. The checks on arrival (../_shared/receipt.ts) decide whether it goes on
// its board; one daily a player a day, the first to arrive. A run on the board then pays its BOUNTY (../_shared/season.ts
// payRun, the Season Shop): the 201 answer carries `bounty` {amount, status, why, contracts}; a failure there is logged and
// never fails the submit (old clients ignore the field). A run over the rules' ceilings, or with the game's trainer marks
// (receipt.ts reviewReason, the Cheaters workshop 2026-12-17), is kept held for a look: off the boards and unpaid until the
// desk's review list approves it; its answer's bounty says so {amount 0, status "held", why}. An online run's two records
// (2026-12-21, the pair: one CO-OP row for the two) are held together (review.ts holdPair).
import { adminClient, credentials, hashSecret, reply } from "../_shared/http.ts";
import { type Receipt, refusal, refusedRun, reviewReason, utcDay, weekOf } from "../_shared/receipt.ts";
import { holdPair } from "../_shared/review.ts";
import { type Bounty, payRun } from "../_shared/season.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  if (!who) return reply(400, { ok: false, reason: "bad ID or secret" });
  const { data: player, error } = await db.from("players").select("secret_hash, blocked, steam_id").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the board is not answering" });
  if (!player) return reply(404, { ok: false, reason: "register first" });
  if (player.secret_hash !== (await hashSecret(who.secret))) return reply(403, { ok: false, reason: "not this player's secret" });
  if (player.blocked) return reply(403, { ok: false, reason: "blocked" });

  const { data: versions } = await db.from("versions").select("version");
  const now = Date.now();
  const receipt = (body as Record<string, unknown>).receipt;
  const why = refusal(receipt, now, new Set((versions ?? []).map((v) => v.version as string)));
  if (why) {
    // The game drops a refused record for good: the function's log says which run it was and why.
    console.warn("submit: refused", why, who.id, refusedRun(receipt));
    return reply(422, { ok: false, reason: why });
  }
  const r = receipt as Receipt;
  const held = reviewReason(r);
  const row = {
    player_id: who.id,
    board: r.board,
    day: r.board === "daily" ? r.day : null,
    week: weekOf(r.board === "daily" ? r.day : utcDay(now)),
    run_id: r.run,
    character: r.character,
    skin: r.skin,
    length: r.length,
    players: r.players,
    online: r.online,
    endless: r.endless,
    perks: r.perks,
    total: r.total,
    arenas_cleared: r.arenas_cleared,
    arena_count: r.arena_count,
    seconds: r.seconds,
    kills: r.kills,
    completed: r.completed,
    version: r.version,
    receipt: r,
    ...(held ? { hidden: true, review: "held", review_why: held } : {}),
  };
  const { data, error: e } = await db.from("runs").insert(row).select("id, board, day, total, ranked, online, players, created_at").single();
  if (e) {
    // 23505: this run, or a daily of that day, is on the board already.
    if (e.code === "23505") return reply(409, { ok: false, reason: r.board === "daily" ? "today's daily is posted already" : "posted already" });
    return reply(500, { ok: false, reason: "the run was not saved" });
  }
  // An online run's pair: held with its partner's record (either way); a failure here keeps the record as it arrived.
  const kept = await holdPair(db, { id: data.id, player_id: who.id, run_id: r.run }, r, held, now).catch((err) => {
    console.error("submit: pair", err);
    return held;
  });
  if (kept) {
    console.warn("submit: held for a look", kept, who.id, data.id);
    return reply(201, { ok: true, id: data.id, held: true, bounty: { amount: 0, status: "held", why: kept, contracts: [] } });
  }
  const bounty: Bounty = await payRun(db, { id: who.id, steam_id: player.steam_id ?? null, blocked: player.blocked }, data, r)
    .catch((err) => {
      console.error("submit: bounty", err);
      return { amount: 0, status: "none", why: "the season is not answering", contracts: [] } as Bounty;
    });
  return reply(201, { ok: true, id: data.id, bounty });
});
