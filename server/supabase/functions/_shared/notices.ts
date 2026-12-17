// A player's runs held for a look, taken off the boards, or back on them after a look (the Cheaters workshop, 2026-12-17,
// "tell"): what the notices function answers. On its own, without the season's code, so the function stays small.

interface DbError {
  code?: string;
  message?: string;
}

// deno-lint-ignore no-explicit-any
type Row = Record<string, any>;
// deno-lint-ignore no-explicit-any
type Admin = any; // the supabase-js client (adminClient()); a structural fake in the tests

// deno-lint-ignore no-explicit-any
async function q<T = any>(p: PromiseLike<{ data: T; error: DbError | null }>): Promise<T> {
  const { data, error } = await p;
  if (error) throw new Error(error.message ?? "database error");
  return data;
}

/** What a held or hidden run says to its player when no reason was written. */
export const HIDDEN_WHY = "taken off after a look at the run";

export interface Notice {
  run_id: string;
  state: "held" | "hidden" | "approved";
  why: string;
  at: string;
}

/** The notices of a wallet's players (every install on the Steam account): their runs held, hidden or approved, newest first. */
export async function noticesOf(db: Admin, player: { id: string; steam_id: string | null }, now = Date.now()): Promise<Notice[]> {
  let ids = [player.id];
  if (player.steam_id) {
    const rows: Row[] = await q(db.from("players").select("id").eq("steam_id", player.steam_id));
    ids = [...new Set([player.id, ...(rows ?? []).map((r) => r.id)])];
  }
  const since = new Date(now - 60 * 86400000).toISOString();
  const runs: Row[] = await q(
    db.from("runs").select("run_id, review, review_why, reviewed_at, created_at").in("player_id", ids)
      .in("review", ["held", "hidden", "approved"]).gte("created_at", since).order("id", { ascending: false }).limit(200),
  );
  return (runs ?? []).map((r) => ({
    run_id: r.run_id,
    state: r.review,
    why: r.review === "approved" ? "" : (r.review_why ?? HIDDEN_WHY),
    at: r.reviewed_at ?? r.created_at,
  }));
}
