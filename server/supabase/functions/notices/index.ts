// A player's runs held for a look, taken off the boards, or back on them after a look (the Cheaters workshop, 2026-12-17,
// "tell": "a card in the game tells a player when a run of theirs is held or hidden and why"): POST {id, secret} ->
// {ok, notices: [{run_id, state, why, at}]}, newest first, the last 60 days (../_shared/notices.ts noticesOf). The game asks in
// its menus every ten minutes and shows each notice's card once (core/runs/season.cpp NoticeTexts).
import { adminClient, credentials, hashSecret, reply } from "../_shared/http.ts";
import { noticesOf } from "../_shared/notices.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  if (!who) return reply(400, { ok: false, reason: "bad ID or secret" });
  const { data: player, error } = await db.from("players").select("secret_hash, steam_id").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the board is not answering" });
  if (!player) return reply(404, { ok: false, reason: "register first" });
  if (player.secret_hash !== (await hashSecret(who.secret))) return reply(403, { ok: false, reason: "not this player's secret" });
  try {
    return reply(200, { ok: true, notices: await noticesOf(db, { id: who.id, steam_id: player.steam_id ?? null }) });
  } catch (e) {
    console.error("notices:", e);
    return reply(500, { ok: false, reason: "the board is not answering" });
  }
});
