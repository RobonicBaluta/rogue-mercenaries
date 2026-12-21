// A tester's logs, packed on arrival (2026-12-21, the user: "high egress usage lately, fix"): the game's ZIP only stores its
// files (rm::WriteStoredZip), so 10 MB of text went to the desk as 10 MB, about 700 MB a day. upload-logs keeps this copy
// instead: the same files, names, times and checksums, deflated (about a seventh). Pure code on the platform's own
// CompressionStream; the Node tests run it too (server/supabase/tests/zip.test.ts).

const LOCAL = 0x04034b50, CENTRAL = 0x02014b50, END = 0x06054b50;
const STORED = 0, DEFLATED = 8;
const UTF8_NAME = 0x0800; // the only flag the game's ZIPs may have
const MOST_FILES = 2000;

async function deflate(bytes: Uint8Array): Promise<Uint8Array> {
  const packed = new Blob([bytes as BlobPart]).stream().pipeThrough(new CompressionStream("deflate-raw"));
  return new Uint8Array(await new Response(packed).arrayBuffer());
}

/** Where the end record is, or -1 (nothing may follow it: the game's ZIPs have no comment). */
function endRecord(view: DataView): number {
  const at = view.byteLength - 22;
  return at >= 0 && view.getUint32(at, true) === END && view.getUint16(at + 20, true) === 0 ? at : -1;
}

/**
 * The same ZIP with its stored files deflated (one that would not get smaller stays stored; one deflated already is copied).
 * Null when it is not a plain ZIP (several disks, ZIP64, encrypted, sizes after the data, records that don't add up) or
 * nothing is gained: the caller then keeps the original.
 */
export async function packZip(zip: Uint8Array): Promise<Uint8Array | null> {
  const view = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
  const end = endRecord(view);
  if (end < 0) return null;
  const count = view.getUint16(end + 10, true);
  if (view.getUint16(end + 4, true) !== 0 || view.getUint16(end + 6, true) !== 0 || view.getUint16(end + 8, true) !== count) return null;
  if (count > MOST_FILES) return null;
  const directory = view.getUint32(end + 16, true);
  if (directory + view.getUint32(end + 12, true) !== end) return null;

  const parts: Uint8Array[] = [];
  const records: Uint8Array[] = [];
  let offset = 0, at = directory, gained = false;
  for (let i = 0; i < count; i++) {
    if (at + 46 > end || view.getUint32(at, true) !== CENTRAL) return null;
    const flags = view.getUint16(at + 8, true), method = view.getUint16(at + 10, true);
    const packedSize = view.getUint32(at + 20, true), size = view.getUint32(at + 24, true);
    const nameSize = view.getUint16(at + 28, true), extraSize = view.getUint16(at + 30, true), commentSize = view.getUint16(at + 32, true);
    const local = view.getUint32(at + 42, true);
    if ((flags & ~UTF8_NAME) !== 0 || (method !== STORED && method !== DEFLATED) || extraSize !== 0 || commentSize !== 0) return null;
    if (method === STORED && packedSize !== size) return null;
    if (at + 46 + nameSize > end || local + 30 > directory || view.getUint32(local, true) !== LOCAL) return null;
    const from = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
    if (from + packedSize > directory) return null;

    let data = zip.subarray(from, from + packedSize), kept = method;
    if (method === STORED && size > 0) {
      const packed = await deflate(data);
      if (packed.length < data.length) [data, kept, gained] = [packed, DEFLATED, true];
    }
    const name = zip.subarray(at + 46, at + 46 + nameSize);
    const head = new Uint8Array(30 + nameSize), h = new DataView(head.buffer);
    h.setUint32(0, LOCAL, true);
    h.setUint16(4, 20, true); // the version that unpacks it: 2.0
    h.setUint16(6, flags, true);
    h.setUint16(8, kept, true);
    head.set(zip.subarray(at + 12, at + 20), 10); // time, date, CRC-32
    h.setUint32(18, data.length, true);
    h.setUint32(22, size, true);
    h.setUint16(26, nameSize, true);
    head.set(name, 30);
    const record = zip.slice(at, at + 46 + nameSize), r = new DataView(record.buffer);
    r.setUint16(6, 20, true);
    r.setUint16(10, kept, true);
    r.setUint32(20, data.length, true);
    r.setUint32(42, offset, true);
    parts.push(head, data);
    records.push(record);
    offset += head.length + data.length;
    at += 46 + nameSize;
  }
  if (at !== end || !gained) return null;

  const tail = zip.slice(end, end + 22), t = new DataView(tail.buffer);
  t.setUint32(12, records.reduce((n, r) => n + r.length, 0), true);
  t.setUint32(16, offset, true);
  const all = [...parts, ...records, tail];
  const out = new Uint8Array(all.reduce((n, p) => n + p.length, 0));
  let to = 0;
  for (const p of all) {
    out.set(p, to);
    to += p.length;
  }
  return out.length < zip.length ? out : null;
}
