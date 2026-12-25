"""RE5 PC archive (.arc, "ARC\\0" version 7) and model (.mod, "MOD\\0" 0x9C) helpers. Pure Python (zlib, struct): runs in
Blender's Python or a system Python.

Archive layout (as G:/Projects/re5mod core/common/effects.cpp rm::fx::WriteArchive and arc_entries.h read it):
  "ARC\\0", u16 version (7), u16 count, then `count` 80-byte entries: char path[64] (backslashes, no extension),
  u32 type hash, u32 packed size, u32 flags|size (size in the low 24 bits; 0x40000000 set), u32 data offset;
  each entry's data a zlib stream. Data starts at 0x8000 (the C++ writer's choice).

  python arc_tool.py list ARC
  python arc_tool.py extract ARC OUT_DIR
"""
import os
import struct
import sys
import zlib

TYPE_MODEL = 0x58A15856  # rModel
TYPE_TEXTURE = 0x241F5DEB  # rTexture
TYPE_NAMES = {TYPE_MODEL: "rModel", TYPE_TEXTURE: "rTexture"}
EXT = {TYPE_MODEL: "mod", TYPE_TEXTURE: "tex"}
ENTRY = 80
PATH = 64
DATA_START = 0x8000
SIZE_FLAG = 0x40000000
SIZE_MASK = 0x00FFFFFF

MOD_TEXTURE_COUNT = 0x20
MOD_TEXTURE_TABLE = 0x34


def read_table(data):
    if data[:4] != b"ARC\0":
        raise ValueError("not an ARC file")
    version, count = struct.unpack_from("<HH", data, 4)
    out = []
    for i in range(count):
        at = 8 + i * ENTRY
        raw = data[at:at + PATH]
        path = raw.split(b"\0", 1)[0].decode("ascii")
        type_hash, packed, flags_size, offset = struct.unpack_from("<IIII", data, at + PATH)
        out.append({"path": path, "type": type_hash, "packed": packed, "size": flags_size & SIZE_MASK,
                    "flags": flags_size & ~SIZE_MASK & 0xFFFFFFFF, "offset": offset})
    return version, out


def entry_bytes(data, e):
    raw = zlib.decompress(data[e["offset"]:e["offset"] + e["packed"]])
    if len(raw) != e["size"]:
        raise ValueError(f"{e['path']}: inflated {len(raw)} bytes, table says {e['size']}")
    return raw


def write_archive(entries):
    """entries: list of (path, type_hash, bytes). Returns the archive's bytes (zlib level 9, data from 0x8000)."""
    table = 8 + len(entries) * ENTRY
    start = max(DATA_START, (table + DATA_START - 1) // DATA_START * DATA_START)
    packed = []
    for path, _type, raw in entries:
        if len(path.encode("ascii")) >= PATH:
            raise ValueError(f"path too long for its 64-byte field: {path}")
        if len(raw) > SIZE_MASK:
            raise ValueError(f"{path}: {len(raw)} bytes do not fit the 24-bit size")
        packed.append(zlib.compress(raw, 9))
    out = bytearray(b"ARC\0" + struct.pack("<HH", 7, len(entries)))
    at = start
    for (path, type_hash, raw), p in zip(entries, packed):
        out += path.encode("ascii").ljust(PATH, b"\0")
        out += struct.pack("<IIII", type_hash, len(p), SIZE_FLAG | len(raw), at)
        at += len(p)
    out += b"\0" * (start - len(out))
    for p in packed:
        out += p
    return bytes(out)


def model_textures(mod):
    """The texture paths a model names (64-byte fields from the table at +0x34, count at +0x20)."""
    if mod[:4] != b"MOD\0":
        raise ValueError("not a MOD file")
    count, = struct.unpack_from("<I", mod, MOD_TEXTURE_COUNT)
    table, = struct.unpack_from("<I", mod, MOD_TEXTURE_TABLE)
    return [mod[table + i * PATH: table + (i + 1) * PATH].split(b"\0", 1)[0].decode("ascii") for i in range(count)]


def rename_model_textures(mod, mapping):
    """A copy of `mod` with each texture field whose path (any case) is in `mapping` rewritten (zero padded)."""
    out = bytearray(mod)
    count, = struct.unpack_from("<I", out, MOD_TEXTURE_COUNT)
    table, = struct.unpack_from("<I", out, MOD_TEXTURE_TABLE)
    lower = {k.lower(): v for k, v in mapping.items()}
    done = 0
    for i in range(count):
        at = table + i * PATH
        old = out[at:at + PATH].split(b"\0", 1)[0].decode("ascii")
        new = lower.get(old.lower())
        if new is None:
            continue
        b = new.encode("ascii")
        if len(b) >= PATH:
            raise ValueError(f"texture path too long: {new}")
        out[at:at + PATH] = b.ljust(PATH, b"\0")
        done += 1
    return bytes(out), done


def main(argv):
    cmd, arc = argv[0], argv[1]
    data = open(arc, "rb").read()
    version, table = read_table(data)
    print(f"{arc}: ARC version {version}, {len(table)} entries, {len(data)} bytes")
    for e in table:
        print(f"  {e['path']:<56} {e['type']:#010x} {TYPE_NAMES.get(e['type'], '?'):<9} packed {e['packed']:>7} size {e['size']:>7} flags {e['flags']:#x} at {e['offset']:#x}")
    if cmd == "extract":
        out_dir = argv[2]
        for e in table:
            raw = entry_bytes(data, e)
            name = os.path.join(out_dir, e["path"].replace("\\", os.sep) + "." + EXT.get(e["type"], f"{e['type']:08x}"))
            os.makedirs(os.path.dirname(name), exist_ok=True)
            open(name, "wb").write(raw)


if __name__ == "__main__":
    main(sys.argv[1:])
