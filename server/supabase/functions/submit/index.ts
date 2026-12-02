// A run's record arrives: POST {id, secret, receipt}. The checks on arrival (../_shared/receipt.ts) decide whether it goes on
// its board; one daily a player a day, the first to arrive.
import { createClient } from "npm:@supabase/supabase-js@2.45.4";
import { credentials, hashSecret, reply } from "../_shared/http.ts";
import { type Receipt, refusal, utcDay, weekOf } from "../_shared/receipt.ts";

const db = createClient(Deno.env.get("SUPABASE_URL")!, Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!);

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  if (!who) return reply(400, { ok: false, reason: "bad ID or secret" });
  const { data: player, error } = await db.from("players").select("secret_hash, blocked").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the board is not answering" });
  if (!player) return reply(404, { ok: false, reason: "register first" });
  if (player.secret_hash !== (await hashSecret(who.secret))) return reply(403, { ok: false, reason: "not this player's secret" });
  if (player.blocked) return reply(403, { ok: false, reason: "blocked" });

  const { data: versions } = await db.from("versions").select("version");
  const now = Date.now();
  const receipt = (body as Record<string, unknown>).receipt;
  const why = refusal(receipt, now, new Set((versions ?? []).map((v) => v.version as string)));
  if (why) return reply(422, { ok: false, reason: why });
  const r = receipt as Receipt;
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
  };
  const { data, error: e } = await db.from("runs").insert(row).select("id").single();
  if (e) {
    // 23505: this run, or a daily of that day, is on the board already.
    if (e.code === "23505") return reply(409, { ok: false, reason: r.board === "daily" ? "today's daily is posted already" : "posted already" });
    return reply(500, { ok: false, reason: "the run was not saved" });
  }
  return reply(201, { ok: true, id: data.id });
});
