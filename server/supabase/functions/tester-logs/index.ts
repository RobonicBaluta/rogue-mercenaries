// Rogue Desk reads the testers' uploads (2026-12-09, the Online: What's Next workshop: "The game can only send. Reading takes a
// desk key kept on your PC beside the bot's token"). GET ?since=<ISO time>, `x-desk-key: <the key>`; desk_keys keeps only the
// key's SHA-256. Each call first deletes the uploads older than 30 days (rows and files). Replies: 200 {uploads: [... each with
// `url`, a signed download link valid one hour]}; 401 a wrong or missing key.
import { adminClient, reply } from "../_shared/http.ts";
import { KEEP_DAYS, sha256Hex } from "../_shared/tester_logs.ts";

const db = adminClient();
const FIELDS = "id, code, created_at, install, steam, version, dll, kind, role, partner, lobby, ended, arenas, tests, size, path";

Deno.serve(async (req) => {
  if (req.method !== "GET") return reply(405, { ok: false, error: "GET only" });
  const key = req.headers.get("x-desk-key") ?? "";
  if (key.length < 32 || key.length > 256) return reply(401, { ok: false, error: "no desk key" });
  const { data: known, error: e0 } = await db.from("desk_keys").select("hash").eq("hash", await sha256Hex(key)).maybeSingle();
  if (e0) return reply(500, { ok: false, error: "the store is not answering" });
  if (!known) return reply(401, { ok: false, error: "not a desk key" });

  // Older than 30 days: gone (files first, then their rows).
  const cutoff = new Date(Date.now() - KEEP_DAYS * 24 * 3600 * 1000).toISOString();
  const { data: old } = await db.from("tester_logs").select("id, path").lt("created_at", cutoff).limit(500);
  if (old && old.length) {
    const { error: e1 } = await db.storage.from("tester-logs").remove(old.map((r) => r.path));
    if (!e1) await db.from("tester_logs").delete().in("id", old.map((r) => r.id));
  }

  let query = db.from("tester_logs").select(FIELDS).order("created_at", { ascending: false }).limit(500);
  const since = new URL(req.url).searchParams.get("since");
  if (since) {
    const t = Date.parse(since);
    if (Number.isNaN(t)) return reply(400, { ok: false, error: "since is not a time" });
    query = query.gt("created_at", new Date(t).toISOString());
  }
  const { data: rows, error: e2 } = await query;
  if (e2) return reply(500, { ok: false, error: "the store is not answering" });
  const list = rows ?? [];
  const urls = new Map<string, string>();
  if (list.length) {
    const { data: signed } = await db.storage.from("tester-logs").createSignedUrls(list.map((r) => r.path), 3600);
    for (const s of signed ?? []) if (s.path && s.signedUrl) urls.set(s.path, s.signedUrl);
  }
  const uploads = list.map(({ path, ...r }) => ({ ...r, url: urls.get(path) ?? "" }));
  return reply(200, { ok: true, uploads });
});
