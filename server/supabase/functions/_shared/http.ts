// What the leaderboard functions share: the database client, their replies, and the player's ID and secret (made on their
// PC by the mod).
import { createClient } from "npm:@supabase/supabase-js@2";

/** The service's own client (the project's secret key: it bypasses row-level security, so it never leaves the function).
 * The new secret keys first (SUPABASE_SECRET_KEYS, Supabase's docs 2026-12), the legacy service_role key otherwise. */
export function adminClient() {
  let key: string | undefined;
  try {
    key = JSON.parse(Deno.env.get("SUPABASE_SECRET_KEYS") ?? "{}").default;
  } catch {
    key = undefined;
  }
  return createClient(Deno.env.get("SUPABASE_URL")!, key ?? Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!, {
    auth: { persistSession: false, autoRefreshToken: false },
  });
}

export function reply(status: number, body: Record<string, unknown>): Response {
  return new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json" } });
}

const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
const SECRET = /^[0-9a-f]{64}$/;

/** The player's ID and secret from a request's body, or null. */
export function credentials(body: Record<string, unknown>): { id: string; secret: string } | null {
  const id = body.id, secret = body.secret;
  if (typeof id !== "string" || typeof secret !== "string") return null;
  if (!UUID.test(id) || !SECRET.test(secret)) return null;
  return { id, secret };
}

/** The secret's SHA-256, as the players table keeps it. */
export async function hashSecret(secret: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(secret));
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}
