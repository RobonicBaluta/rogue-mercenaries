// Ko-fi's webhook (server/supabase/SEASON.md "functions/kofi"): POST application/x-www-form-urlencoded, one field `data`
// holding Ko-fi's JSON. The verification token is checked against the function secret KOFI_VERIFICATION_TOKEN (not set:
// 503, nothing stored; wrong: 401); each payment is stored once by its kofi_transaction_id (a repeat answers 200) and
// assigned to the wallet of the first RM- tag in its message, else left unassigned for the desk. The email is never kept.
// Ko-fi retries a delivery that does not answer 200, so a database error answers 500.
import { adminClient, reply } from "../_shared/http.ts";
import { storeKofi } from "../_shared/season.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, reason: "POST only" });
  const body = await req.text().catch(() => "");
  try {
    const a = await storeKofi(db, body, Deno.env.get("KOFI_VERIFICATION_TOKEN") || undefined);
    return reply(a.status, a.body);
  } catch (e) {
    console.error("kofi:", e);
    return reply(500, { ok: false, reason: "not stored" });
  }
});
