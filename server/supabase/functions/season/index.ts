// The Season Shop for the game (server/supabase/SEASON.md "functions/season"): POST {id, secret, action, ...} with the
// `apikey` header; the player's ID and secret as in submit. Actions state, buy, equip, wear_pc, gift, link
// (../_shared/season.ts seasonAction). 400 a bad body, 404 register first, 403 a wrong secret or a blocked player, 503 no
// current season (state still answers, with season null), 500 the database is not answering.
import { adminClient, credentials, hashSecret, reply } from "../_shared/http.ts";
import { seasonAction } from "../_shared/season.ts";

const db = adminClient();
const BASE = Deno.env.get("SUPABASE_URL")!; // the public host (a request's own origin may be Supabase's internal one)

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null || Array.isArray(body)) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  if (!who || typeof (body as Record<string, unknown>).action !== "string") return reply(400, { ok: false, reason: "bad ID, secret or action" });
  const { data: player, error } = await db.from("players").select("id, name, steam_id, tag, blocked, secret_hash").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the season is not answering" });
  if (!player) return reply(404, { ok: false, reason: "register first" });
  if (player.secret_hash !== (await hashSecret(who.secret))) return reply(403, { ok: false, reason: "not this player's secret" });
  if (player.blocked) return reply(403, { ok: false, reason: "blocked" });
  try {
    const a = await seasonAction(db, player, body as Record<string, unknown>, BASE);
    return reply(a.status, a.body);
  } catch (e) {
    console.error("season:", e);
    return reply(500, { ok: false, reason: "the season is not answering" });
  }
});
