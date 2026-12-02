// A player reports a run from the game's run card (Y; the Leaderboards Refined canvas, 2026-12-02): POST {id, secret, run,
// reason}. Only a player the boards know (one who has posted), never their own run, once a player a run. Whoever moderates
// reads the reports table and hides the run or blocks its player.
import { adminClient, credentials, hashSecret, reply } from "../_shared/http.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  const run = (body as Record<string, unknown>).run;
  const said = (body as Record<string, unknown>).reason;
  if (!who || typeof run !== "number" || !Number.isSafeInteger(run) || run <= 0) {
    return reply(400, { ok: false, reason: "bad ID, secret or run" });
  }
  const reason = (typeof said === "string" ? said.trim().slice(0, 300) : "") || "reported from the game";
  const { data: player, error } = await db.from("players").select("secret_hash, blocked").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the board is not answering" });
  if (!player) return reply(404, { ok: false, reason: "register first" });
  if (player.secret_hash !== (await hashSecret(who.secret))) return reply(403, { ok: false, reason: "not this player's secret" });
  if (player.blocked) return reply(403, { ok: false, reason: "blocked" });
  const { data: entry, error: e1 } = await db.from("runs").select("player_id, hidden").eq("id", run).maybeSingle();
  if (e1) return reply(500, { ok: false, reason: "the board is not answering" });
  if (!entry || entry.hidden) return reply(410, { ok: false, reason: "no such run" });
  if (entry.player_id === who.id) return reply(400, { ok: false, reason: "your own run" });
  const { error: e2 } = await db.from("reports").insert({ run, reporter: who.id, reason });
  if (e2) {
    if (e2.code === "23505") return reply(409, { ok: false, reason: "reported already" });
    return reply(500, { ok: false, reason: "the report was not saved" });
  }
  return reply(201, { ok: true });
});
