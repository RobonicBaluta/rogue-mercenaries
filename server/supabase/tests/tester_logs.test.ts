// The tester logs' checks on arrival (functions/_shared/tester_logs.ts): node --test server/supabase/tests/
import { test } from "node:test";
import assert from "node:assert/strict";
import { cleanText, decodeMetaHeader, looksLikeZip, makeCode, parseMeta, storagePath } from "../functions/_shared/tester_logs.ts";

const INSTALL = "3f2b8c1e-9a4d-4e7f-b1c2-0d9e8f7a6b5c";

function meta(over: Record<string, unknown> = {}) {
  return {
    install: INSTALL, steam: "Tester 1", version: "0.3.7b", dll: "950a94a1c0ffee00", kind: "session", role: "host",
    partner: "Tester 2", lobby: "109775241234567890", ended: "stopped in arena 6: the partner left", arenas: 6,
    tests: [{ id: "online-bosses#1", mark: "worked" }, { id: "online-bosses#4", mark: "didnt" }], at: "2026-12-09T21:14:00Z",
    ...over,
  };
}

function header(value: unknown): string {
  const bytes = new TextEncoder().encode(JSON.stringify(value));
  return btoa(String.fromCharCode(...bytes));
}

test("a session's meta passes and keeps its fields", () => {
  const m = parseMeta(decodeMetaHeader(header(meta())));
  assert.equal(typeof m, "object");
  if (typeof m === "string") return;
  assert.equal(m.install, INSTALL);
  assert.equal(m.role, "host");
  assert.equal(m.lobby, "109775241234567890");
  assert.equal(m.arenas, 6);
  assert.deepEqual(m.tests, [{ id: "online-bosses#1", mark: "worked" }, { id: "online-bosses#4", mark: "didnt" }]);
});

test("a Steam name in UTF-8 survives the header", () => {
  const m = parseMeta(decodeMetaHeader(header(meta({ steam: "Jöhn 星" }))));
  assert.ok(typeof m === "object" && m.steam === "Jöhn 星");
});

test("refusals: install, kind, role, lobby, dll, arenas, tests", () => {
  assert.equal(parseMeta(meta({ install: "not-a-uuid" })), "install is not a UUID");
  assert.equal(parseMeta(meta({ kind: "spam" })), "kind is not session, crash, previous or button");
  assert.equal(parseMeta(meta({ role: "admin" })), "role is not host, guest or empty");
  assert.equal(parseMeta(meta({ lobby: "12; drop" })), "lobby is not a Steam lobby id");
  assert.equal(parseMeta(meta({ dll: "<b>" })), "dll is not a hash");
  assert.equal(parseMeta(meta({ arenas: -1 })), "arenas is not a count");
  assert.equal(parseMeta(meta({ arenas: 2.5 })), "arenas is not a count");
  assert.equal(parseMeta(meta({ tests: [{ id: "online-bosses", mark: "worked" }] })), "a test mark's id is not <card>#<n>");
  assert.equal(parseMeta(meta({ tests: [{ id: "online-bosses#1", mark: "great" }] })), "a test mark is not worked, didnt or not_tried");
  assert.equal(parseMeta(meta({ tests: new Array(201).fill({ id: "a#1", mark: "worked" }) })), "tests is not a list (at most 200)");
  assert.equal(parseMeta([]), "meta is not a JSON object");
  assert.equal(parseMeta(null), "meta is not a JSON object");
});

test("a crash with no session: empty role, lobby and partner", () => {
  const m = parseMeta(meta({ kind: "crash", role: "", lobby: "", partner: "", arenas: undefined, tests: undefined }));
  assert.ok(typeof m === "object" && m.kind === "crash" && m.role === "" && m.arenas === 0 && m.tests.length === 0);
});

test("bad headers decode to nothing", () => {
  assert.equal(decodeMetaHeader(null), null);
  assert.equal(decodeMetaHeader("%%%"), null);
  assert.equal(decodeMetaHeader(btoa("not json")), null);
  assert.equal(decodeMetaHeader(btoa("\xff\xfe{}")), null); // not UTF-8
});

test("text is cleaned and cut", () => {
  assert.equal(cleanText("  a\nb\u0007c  ", 10), "a b c");
  assert.equal(cleanText("x".repeat(100), 64).length, 64);
  assert.equal(cleanText(42, 10), "");
});

test("a ZIP is recognised by its first bytes", () => {
  const zip = new Uint8Array(30); zip.set([0x50, 0x4b, 0x03, 0x04]);
  const empty = new Uint8Array(22); empty.set([0x50, 0x4b, 0x05, 0x06]);
  assert.ok(looksLikeZip(zip));
  assert.ok(looksLikeZip(empty));
  assert.ok(!looksLikeZip(new TextEncoder().encode("<html>hello there, this is not a zip</html>")));
  assert.ok(!looksLikeZip(new Uint8Array([0x50, 0x4b, 0x03, 0x04])));
});

test("codes: four characters a tester can read (no I, O, 0, 1)", () => {
  assert.equal(makeCode(new Uint8Array([0, 1, 2, 31])), "ABC9");
  for (let i = 0; i < 256; i++) assert.match(makeCode(new Uint8Array([i, i, i, i])), /^[A-HJ-NP-Z2-9]{4}$/);
});

test("files are kept by their UTC day", () => {
  assert.equal(storagePath("abc", new Date("2026-12-09T23:59:00Z")), "2026-12-09/abc.zip");
});
