// The Steam link (server/supabase/SEASON.md "functions/steam-link"), opened in the player's browser from the game's link
// code: GET ?c=<code> sends them to Steam's sign-in (OpenID 2.0, no Steam key needed); Steam sends them back to
// ?c=<code>&back=1&openid.*, which is checked here and with Steam (check_authentication) before players.steam_id is set and
// the install's holding wallet moves into the Steam wallet (SQL season_link). No headers needed: verify_jwt is off and the
// code is the proof. Plain text answers (Supabase serves a function's HTML as text/plain).
import { adminClient } from "../_shared/http.ts";
import { finishLink, openSteam, STEAM_OPENID } from "../_shared/season.ts";

const db = adminClient();
const BASE = Deno.env.get("SUPABASE_URL")!; // the public host: Steam's return_to and realm must be the address it opened

function text(status: number, body: string): Response {
  return new Response(body + "\n", { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });
}

/** Steam's check of the answer it gave: the form POSTed back to its endpoint; its key-value text. */
async function checkWithSteam(form: string): Promise<string> {
  const r = await fetch(STEAM_OPENID, {
    method: "POST",
    headers: { "content-type": "application/x-www-form-urlencoded" },
    body: form,
    signal: AbortSignal.timeout(10000),
  });
  if (!r.ok) throw new Error(`Steam answered ${r.status}`);
  return await r.text();
}

Deno.serve(async (req) => {
  if (req.method !== "GET") return text(405, "GET only");
  const query = new URL(req.url).searchParams;
  try {
    const a = query.get("back") === "1"
      ? await finishLink(db, query, BASE, checkWithSteam)
      : await openSteam(db, query.get("c"), BASE);
    if (a.location) {
      return new Response(null, { status: 302, headers: { location: a.location, "cache-control": "no-store" } });
    }
    return text(a.status, a.text);
  } catch (e) {
    console.error("steam-link:", e);
    return text(500, "Something went wrong. Start again from the game.");
  }
});
