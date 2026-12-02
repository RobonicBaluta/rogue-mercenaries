// What the leaderboard functions share: their replies, and the player's ID and secret (made on their PC by the mod).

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
