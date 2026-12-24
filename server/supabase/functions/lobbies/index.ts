// Public Rogue lobbies (../_shared/lobbies.ts; server/supabase/README.md "Lobbies"): the game's POST {action: "up" | "down" |
// "count" | "clicked", ...} with the publishable key. "up" keeps a host's lobby (its own random token guards it), "down" ends
// it, "count" says how many are up for ONLINE CO-OP's rows, "clicked" which lobby a JOIN link sent this place to. The Discord
// bot reads the posted ones with "posted" and its desk key (x-desk-key). A GET with ?join=<lobby> is the JOIN link: 302 to
// Steam's join of it (better join, 2026-12-24).
import { adminClient, reply } from "../_shared/http.ts";
import { clientKey, deskKeyKnown, joinLobby, lobbiesAction } from "../_shared/lobbies.ts";

const db = adminClient();
// The key the caller's address is hashed under (never kept in the clear): the project's own secret, which never leaves here.
const secret = (() => {
  try {
    return JSON.parse(Deno.env.get("SUPABASE_SECRET_KEYS") ?? "{}").default ?? Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  } catch {
    return Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
  }
})();

const text = (status: number, body: string) =>
  new Response(body, { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });

Deno.serve(async (req) => {
  // The caller's address, as Supabase's gateway passes it on (the first of x-forwarded-for).
  const address = (req.headers.get("x-forwarded-for") ?? "").split(",")[0].trim();
  if (req.method === "GET") {
    // The JOIN link (the bot's card, the host's clipboard): ?join=<lobby>.
    const lobby = new URL(req.url).searchParams.get("join");
    try {
      const a = await joinLobby(db, lobby, Date.now(), await clientKey(address, secret));
      if (a.location) return new Response(null, { status: 302, headers: { location: a.location, "cache-control": "no-store" } });
      return text(a.status, a.text ?? "");
    } catch (e) {
      console.error("lobbies join:", e);
      return text(500, "The lobbies are not answering. Try again in a moment.");
    }
  }
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.json().catch(() => null);
  if (typeof body !== "object" || body === null || Array.isArray(body)) return reply(400, { ok: false, reason: "not JSON" });
  try {
    const action = (body as Record<string, unknown>).action;
    const desk = action === "posted" && (await deskKeyKnown(db, req.headers.get("x-desk-key")));
    const a = await lobbiesAction(db, body as Record<string, unknown>, Date.now(), await clientKey(address, secret), desk);
    return reply(a.status, a.body);
  } catch (e) {
    console.error("lobbies:", e);
    return reply(500, { ok: false, reason: "the lobbies are not answering" });
  }
});
