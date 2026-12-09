// Tester logs (2026-12-09, the user's Online: What's Next workshop, https://claude.ai/artifact/59QZtjNUr1USYhLZEJFnJW:
// T2 "upload": the game uploads a session's logs to this project's private storage; T3 "auto": test builds send every online
// session's and every crash's on their own; T4 "card": the TESTS marks come with them). Pure code: the upload-logs function
// runs it, and so do the Node tests (server/supabase/tests/tester_logs.test.ts).

export const MAX_BYTES = 10 * 1024 * 1024; // the page's "10 MB"
export const PER_DAY = 20; // uploads an install may make in 24 hours
export const KEEP_DAYS = 30; // uploads older than this are deleted when the desk reads

export const KINDS = ["session", "crash", "previous", "button"] as const;
export const ROLES = ["host", "guest", ""] as const;
export const MARKS = ["worked", "didnt", "not_tried"] as const;

export interface TestMark {
  id: string;
  mark: (typeof MARKS)[number];
}

/** What the game says about an upload (the x-rm-meta header: base64 of UTF-8 JSON), cleaned for the table. */
export interface Meta {
  install: string;
  steam: string;
  version: string;
  dll: string;
  kind: (typeof KINDS)[number];
  role: (typeof ROLES)[number];
  partner: string;
  lobby: string;
  ended: string;
  arenas: number;
  tests: TestMark[];
}

const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i;
const CHECK_ID = /^[a-z0-9][a-z0-9-]{0,60}#[0-9]{1,3}$/;

/** Text from the game: control characters out, trimmed, cut to `max` characters. Never markup: the desk shows it as text. */
export function cleanText(value: unknown, max: number): string {
  if (typeof value !== "string") return "";
  return value.replace(/[\u0000-\u001f\u007f]/g, " ").trim().slice(0, max);
}

/** The header's base64 decoded as UTF-8 JSON, or null. */
export function decodeMetaHeader(header: string | null): unknown {
  if (!header || header.length > 16384) return null;
  try {
    const bin = atob(header.trim());
    const bytes = Uint8Array.from(bin, (c) => c.charCodeAt(0));
    return JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes));
  } catch {
    return null;
  }
}

/** The upload's meta, or the reason it is refused (a 400). */
export function parseMeta(raw: unknown): Meta | string {
  if (typeof raw !== "object" || raw === null || Array.isArray(raw)) return "meta is not a JSON object";
  const m = raw as Record<string, unknown>;
  const install = typeof m.install === "string" ? m.install.toLowerCase() : "";
  if (!UUID.test(install)) return "install is not a UUID";
  const kind = m.kind;
  if (typeof kind !== "string" || !(KINDS as readonly string[]).includes(kind)) return "kind is not session, crash, previous or button";
  const role = typeof m.role === "string" ? m.role : "";
  if (!(ROLES as readonly string[]).includes(role)) return "role is not host, guest or empty";
  const lobby = typeof m.lobby === "string" ? m.lobby.trim() : "";
  if (lobby !== "" && !/^[0-9]{1,20}$/.test(lobby)) return "lobby is not a Steam lobby id";
  const dll = typeof m.dll === "string" ? m.dll.trim().toLowerCase() : "";
  if (dll !== "" && !/^[0-9a-f]{8,64}$/.test(dll)) return "dll is not a hash";
  const arenas = m.arenas === undefined ? 0 : m.arenas;
  if (typeof arenas !== "number" || !Number.isInteger(arenas) || arenas < 0 || arenas > 999) return "arenas is not a count";
  const tests: TestMark[] = [];
  if (m.tests !== undefined) {
    if (!Array.isArray(m.tests) || m.tests.length > 200) return "tests is not a list (at most 200)";
    for (const t of m.tests) {
      if (typeof t !== "object" || t === null) return "a test mark is not an object";
      const id = (t as Record<string, unknown>).id, mark = (t as Record<string, unknown>).mark;
      if (typeof id !== "string" || !CHECK_ID.test(id)) return "a test mark's id is not <card>#<n>";
      if (typeof mark !== "string" || !(MARKS as readonly string[]).includes(mark)) return "a test mark is not worked, didnt or not_tried";
      tests.push({ id, mark: mark as TestMark["mark"] });
    }
  }
  return {
    install,
    steam: cleanText(m.steam, 64),
    version: cleanText(m.version, 24),
    dll,
    kind: kind as Meta["kind"],
    role: role as Meta["role"],
    partner: cleanText(m.partner, 64),
    lobby,
    ended: cleanText(m.ended, 160),
    arenas,
    tests,
  };
}

/** A ZIP starts with a local file header (PK 3 4) or, when empty, its end record (PK 5 6). */
export function looksLikeZip(bytes: Uint8Array): boolean {
  return bytes.length >= 22 && bytes[0] === 0x50 && bytes[1] === 0x4b &&
    ((bytes[2] === 0x03 && bytes[3] === 0x04) || (bytes[2] === 0x05 && bytes[3] === 0x06));
}

// No I, O, 0 or 1: a tester reads the code off the screen and types it on Discord.
const CODE_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/** A short code the tester sees (LOGS SENT · CODE K7Q2), from four random bytes. */
export function makeCode(random: Uint8Array): string {
  let out = "";
  for (let i = 0; i < 4; i++) out += CODE_LETTERS[random[i] % CODE_LETTERS.length];
  return out;
}

/** Where an upload is kept in the private bucket: its UTC day, then its row's id. */
export function storagePath(id: string, now: Date): string {
  return `${now.toISOString().slice(0, 10)}/${id}.zip`;
}

/** The hex SHA-256 of a desk key, as desk_keys keeps it. */
export async function sha256Hex(text: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text));
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}
