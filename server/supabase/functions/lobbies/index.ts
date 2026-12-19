// Public Rogue lobbies (../_shared/lobbies.ts; server/supabase/README.md "Lobbies"): the game's POST {action: "up" | "down" |
// "count", ...} with the publishable key. "up" keeps a public host's lobby (its own random token guards it), "down" ends it,
// "count" says how many are up for ONLINE CO-OP's rows. The Discord bot reads the posted ones through season-desk "lobbies".
import { adminClient, reply } from "../_shared/http.ts";
import { clientKey, lobbiesAction } from "../_shared/lobbies.ts";

const db = adminClient();
// The key the caller's address is hashed under (never kept in the clear): the project's own secret, which never leaves here.
const secret = (() => {
  try {
    return JSON.parse(Deno.env.get("SUPABASE_SECRET_KEYS") ?? "{}").default ?? Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  } catch {
    return Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  }
})();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null || Array.isArray(body)) return reply(400, { ok: false, reason: "not JSON" });
  try {
    // The caller's address, as Supabase's gateway passes it on (the first of x-forwarded-for).
    const address = (req.headers.get("x-forwarded-for") ?? "").split(",")[0].trim();
    const a = await lobbiesAction(db, body as Record<string, unknown>, Date.now(), await clientKey(address, secret));
    return reply(a.status, a.body);
  } catch (e) {
    console.error("lobbies:", e);
    return reply(500, { ok: false, reason: "the lobbies are not answering" });
  }
});
