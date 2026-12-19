// Rogue Desk's Season tab and the Discord bot (server/supabase/SEASON.md "functions/season-desk"): POST {action, ...} with
// the `apikey` and `x-desk-key` headers; the key is checked as tester-logs does (its SHA-256 in desk_keys). 401 without a
// known key. Actions: queue, decide, players, wipe, payments, assign, refund, ignore, supporters, discord_claim,
// discord_unclaim, discord_tiers (../_shared/season.ts deskAction); the review list's review_list, review_approve,
// review_hide, review_block, review_unblock, report_close and review_recheck (../_shared/review.ts deskReview, the Cheaters
// workshop 2026-12-17); the Boards tab's review_fine, review_hold and runs_page (the Interactive Leaderboard workshop,
// 2026-12-19); the Discord bot's lobbies (the public lobbies their hosts let it post: ../_shared/lobbies.ts postedLobbies, the
// Online: The Next Things workshop 2026-12-19, F1 "post").
import { adminClient, reply } from "../_shared/http.ts";
import { postedLobbies } from "../_shared/lobbies.ts";
import { deskReview } from "../_shared/review.ts";
import { deskAction, deskKeyKnown } from "../_shared/season.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, error: "POST only" });
  try {
    if (!(await deskKeyKnown(db, req.headers.get("x-desk-key")))) return reply(401, { ok: false, error: "not a desk key" });
    const body = await req.json().catch(() => null);
    if (typeof body !== "object" || body === null || Array.isArray(body)) return reply(400, { ok: false, error: "not JSON" });
    if ((body as Record<string, unknown>).action === "lobbies") return reply(200, { ok: true, rows: await postedLobbies(db) });
    const a = (await deskReview(db, body as Record<string, unknown>)) ?? (await deskAction(db, body as Record<string, unknown>));
    return reply(a.status, a.body);
  } catch (e) {
    console.error("season-desk:", e);
    return reply(500, { ok: false, error: "the store is not answering" });
  }
});
