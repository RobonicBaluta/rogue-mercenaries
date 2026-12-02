// A player joins the boards, or renames: POST {id, secret, name}. The mod makes the ID and the secret on the player's PC
// once; the first call keeps the secret's hash, later ones must bring the same secret.
import { createClient } from "npm:@supabase/supabase-js@2.45.4";
import { credentials, hashSecret, reply } from "../_shared/http.ts";
import { cleanName } from "../_shared/receipt.ts";

const db = createClient(Deno.env.get("SUPABASE_URL")!, Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!);

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null) return reply(400, { ok: false, reason: "not JSON" });
  const who = credentials(body);
  const name = cleanName((body as Record<string, unknown>).name);
  if (!who || !name) return reply(400, { ok: false, reason: "bad ID, secret or name" });
  const hash = await hashSecret(who.secret);
  const { data: known, error } = await db.from("players").select("secret_hash, blocked").eq("id", who.id).maybeSingle();
  if (error) return reply(500, { ok: false, reason: "the board is not answering" });
  if (known) {
    if (known.secret_hash !== hash) return reply(403, { ok: false, reason: "not this player's secret" });
    if (known.blocked) return reply(403, { ok: false, reason: "blocked" });
    const { error: e } = await db.from("players").update({ name, updated_at: new Date().toISOString() }).eq("id", who.id);
    return e ? reply(500, { ok: false, reason: "the name was not saved" }) : reply(200, { ok: true, name });
  }
  const { error: e } = await db.from("players").insert({ id: who.id, secret_hash: hash, name });
  return e ? reply(500, { ok: false, reason: "the player was not saved" }) : reply(201, { ok: true, name });
});
