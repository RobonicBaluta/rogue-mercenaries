// A tester's logs packed on arrival (functions/_shared/zip.ts): node --test server/supabase/tests/
// RM_ZIP=<a real upload.zip> RM_ZIP_OUT=<file> packs that one too, for another reader to open.
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, writeFileSync } from "node:fs";
import { createHash } from "node:crypto";
import { crc32, deflateRawSync, inflateRawSync } from "node:zlib";
import { packZip } from "../functions/_shared/zip.ts";
import { looksLikeZip } from "../functions/_shared/tester_logs.ts";

interface File {
  name: string;
  data: Buffer;
  method?: number;
  flags?: number;
}

/** A ZIP as the game writes it (core WriteStoredZip): stored files, 1980-01-01, no extras, no comment. */
function zipOf(files: File[]): Uint8Array {
  const parts: Buffer[] = [], records: Buffer[] = [];
  let offset = 0;
  for (const f of files) {
    const name = Buffer.from(f.name, "utf8"), method = f.method ?? 0, body = method === 8 ? deflateRawSync(f.data) : f.data;
    const local = Buffer.alloc(30), record = Buffer.alloc(46);
    local.writeUInt32LE(0x04034b50, 0);
    record.writeUInt32LE(0x02014b50, 0);
    record.writeUInt16LE(20, 4);
    for (const [b, at] of [[local, 4], [record, 6]] as const) {
      b.writeUInt16LE(20, at);
      b.writeUInt16LE(f.flags ?? 0x0800, at + 2);
      b.writeUInt16LE(method, at + 4);
      b.writeUInt16LE(0x21, at + 8);
      b.writeUInt32LE(crc32(f.data), at + 10);
      b.writeUInt32LE(body.length, at + 14);
      b.writeUInt32LE(f.data.length, at + 18);
      b.writeUInt16LE(name.length, at + 22);
    }
    record.writeUInt32LE(offset, 42);
    parts.push(local, name, body);
    records.push(record, name);
    offset += 30 + name.length + body.length;
  }
  const directory = Buffer.concat(records), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0);
  end.writeUInt16LE(files.length, 8);
  end.writeUInt16LE(files.length, 10);
  end.writeUInt32LE(directory.length, 12);
  end.writeUInt32LE(offset, 16);
  return new Uint8Array(Buffer.concat([...parts, directory, end]));
}

/** Every file of a ZIP, read through its directory, each checked against its local header, its size and its CRC-32. */
function filesOf(zip: Uint8Array): { name: string; data: Buffer; method: number }[] {
  const b = Buffer.from(zip), end = b.length - 22, out = [];
  let at = b.readUInt32LE(end + 16);
  for (let i = 0; i < b.readUInt16LE(end + 10); i++) {
    const method = b.readUInt16LE(at + 10), packed = b.readUInt32LE(at + 20), size = b.readUInt32LE(at + 24), n = b.readUInt16LE(at + 28);
    const local = b.readUInt32LE(at + 42), name = b.toString("utf8", at + 46, at + 46 + n);
    assert.equal(b.readUInt32LE(local), 0x04034b50);
    assert.deepEqual(b.subarray(local + 6, local + 28), b.subarray(at + 8, at + 30), `${name}: its two headers agree`);
    assert.equal(b.toString("utf8", local + 30, local + 30 + n), name);
    const raw = b.subarray(local + 30 + n, local + 30 + n + packed), data = method === 8 ? inflateRawSync(raw) : Buffer.from(raw);
    assert.equal(data.length, size);
    assert.equal(crc32(data), b.readUInt32LE(at + 16));
    out.push({ name, data, method });
    at += 46 + n;
  }
  assert.equal(at, end, "the directory ends at the end record");
  return out;
}

const log = Buffer.from(Array.from({ length: 20000 }, (_, i) => `2026-12-21 14:0${i % 10}:00 [INFO] [t1] arena ${i % 9}: line ${i}\r\n`).join(""));
const noise = Buffer.concat(Array.from({ length: 128 }, (_, i) => createHash("sha256").update(`${i}`).digest())); // does not deflate

test("a stored ZIP comes out deflated, each file the same", async () => {
  const files = [{ name: "summary.txt", data: Buffer.from("x") }, { name: "logs/adapter.log", data: log }, { name: "logs/Jöhn 星.log", data: log.subarray(0, 900) },
    { name: "logs/empty.log", data: Buffer.alloc(0) }, { name: "crash.dmp", data: noise }];
  const zip = zipOf(files), packed = await packZip(zip);
  assert.ok(packed && packed.length < zip.length / 5, `${zip.length} -> ${packed?.length}`);
  assert.ok(looksLikeZip(packed));
  const got = filesOf(packed);
  assert.deepEqual(got.map((f) => f.name), files.map((f) => f.name));
  got.forEach((f, i) => assert.ok(f.data.equals(files[i].data), f.name));
  assert.deepEqual(got.map((f) => f.method), [0, 8, 8, 0, 0], "what does not get smaller stays stored");
});

test("a ZIP inside a larger buffer is read from its own start", async () => {
  const zip = zipOf([{ name: "a.log", data: log }]), room = new Uint8Array(zip.length + 64);
  room.set(zip, 33);
  assert.deepEqual(await packZip(room.subarray(33, 33 + zip.length)), await packZip(zip));
});

test("a file deflated already is copied as it is", async () => {
  const packed = await packZip(zipOf([{ name: "a.log", data: log, method: 8 }, { name: "b.log", data: log }]));
  assert.ok(packed);
  for (const f of filesOf(packed)) assert.ok(f.data.equals(log) && f.method === 8, f.name);
});

test("nothing to gain or not a plain ZIP: null, and the original is kept", async () => {
  assert.equal(await packZip(zipOf([])), null);
  assert.equal(await packZip(zipOf([{ name: "crash.dmp", data: noise }])), null);
  assert.equal(await packZip(zipOf([{ name: "a.log", data: log, method: 8 }])), null);
  assert.equal(await packZip(zipOf([{ name: "a.log", data: log, flags: 0x0001 }])), null, "encrypted");
  assert.equal(await packZip(zipOf([{ name: "a.log", data: log, flags: 0x0008 }])), null, "its sizes after the data");
  assert.equal(await packZip(new Uint8Array(0)), null);
  assert.equal(await packZip(new Uint8Array(100)), null);
  const zip = zipOf([{ name: "a.log", data: log }, { name: "b.log", data: log }]);
  assert.equal(await packZip(zip.subarray(0, zip.length - 1)), null, "cut short");
  for (const at of [zip.length - 22 + 16, zip.length - 22 + 12, zip.length - 22 + 10]) { // the directory's place, size and count
    const bad = zip.slice();
    bad[at] ^= 1;
    assert.equal(await packZip(bad), null, `end record + ${at - zip.length + 22}`);
  }
});

test("a real upload, when RM_ZIP names one", { skip: !process.env.RM_ZIP }, async () => {
  const zip = new Uint8Array(readFileSync(process.env.RM_ZIP!)), started = performance.now(), packed = await packZip(zip);
  assert.ok(packed);
  console.log(`${zip.length} -> ${packed.length} bytes in ${Math.round(performance.now() - started)} ms`);
  const was = filesOf(zip), is = filesOf(packed);
  assert.equal(is.length, was.length);
  is.forEach((f, i) => assert.ok(f.name === was[i].name && f.data.equals(was[i].data), f.name));
  if (process.env.RM_ZIP_OUT) writeFileSync(process.env.RM_ZIP_OUT, packed);
});
