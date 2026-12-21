// A tester's logs arrive (2026-12-09, the Online: What's Next workshop, T2 "upload" and T3 "auto"): POST the ZIP as the body,
// `Content-Type: application/zip`, `x-rm-meta: <base64 of UTF-8 JSON>` (the game's test builds: each online session's logs,
// a crash's at the next start, or SEND LOGS NOW). Kept in the private bucket `tester-logs`, a row in `tester_logs`; the
// desk reads them through `tester-logs`. The game's ZIP only stores its files, so the copy kept is deflated first
// (_shared/zip.ts, 2026-12-21: about a seventh, which is what each of the desk's downloads costs in egress). Replies: 201
// {code, id}; 400 a bad meta or body; 413 over 10 MB; 429 over 20 in a day for this install; 500 not stored (the game keeps it
// and tries again).
import { adminClient, reply } from "../_shared/http.ts";
import { decodeMetaHeader, looksLikeZip, makeCode, MAX_BYTES, parseMeta, PER_DAY, storagePath } from "../_shared/tester_logs.ts";
import { packZip } from "../_shared/zip.ts";

const db = adminClient();

Deno.serve(async (req) => {
  if (req.method !== "POST") return reply(405, { ok: false, error: "POST only" });
  const meta = parseMeta(decodeMetaHeader(req.headers.get("x-rm-meta")));
  if (typeof meta === "string") return reply(400, { ok: false, error: meta });
  const declared = Number(req.headers.get("content-length") ?? "0");
  if (declared > MAX_BYTES) return reply(413, { ok: false, error: "over 10 MB" });
  const body = new Uint8Array(await req.arrayBuffer());
  if (body.length > MAX_BYTES) return reply(413, { ok: false, error: "over 10 MB" });
  if (!looksLikeZip(body)) return reply(400, { ok: false, error: "the body is not a ZIP" });

  const since = new Date(Date.now() - 24 * 3600 * 1000).toISOString();
  const { count, error: e0 } = await db.from("tester_logs").select("id", { count: "exact", head: true })
    .eq("install", meta.install).gte("created_at", since);
  if (e0) return reply(500, { ok: false, error: "the store is not answering" });
  if ((count ?? 0) >= PER_DAY) return reply(429, { ok: false, error: "20 uploads in a day already" });

  let kept: Uint8Array = body;
  try {
    kept = (await packZip(body)) ?? body;
  } catch (e) {
    console.error("upload-logs: kept as it came:", e);
  }

  const id = crypto.randomUUID();
  const path = storagePath(id, new Date());
  const { error: e1 } = await db.storage.from("tester-logs").upload(path, kept, { contentType: "application/zip", upsert: false });
  if (e1) return reply(500, { ok: false, error: "the logs were not stored" });

  // The code is short, so it can collide: a few tries, each a new one.
  for (let attempt = 0; attempt < 6; attempt++) {
    const code = makeCode(crypto.getRandomValues(new Uint8Array(4)));
    const { error: e2 } = await db.from("tester_logs").insert({ id, code, path, size: kept.length, ...meta });
    if (!e2) return reply(201, { ok: true, code, id });
    if (e2.code !== "23505" || !String(e2.message ?? "").includes("code")) break;
  }
  await db.storage.from("tester-logs").remove([path]);
  return reply(500, { ok: false, error: "the upload was not recorded" });
});
