"""Finish Albam's export and pack rmDrone.arc (system Python, no Blender), then read the archive back and check it.

  python pack.py EXPORT_DIR OUT_ARC [BASE_ARC]

On the model (each step prints what it changed):
  1. its texture fields (64 bytes each: count at +0x20, the table at +0x34) all name pawn\\wp\\rm\\drone\\model\\drone00_*:
     any still naming another path is rewritten by its suffix (_BM / _NM / _MM), as core/common/gun_models.cpp does;
  2. its two groups (parts' spheres; Albam copies the grenade's, 11 cm and 5 cm) get the drone's bounding sphere;
  3. the unused second UV of every vertex is set to 0xFFFF 0xFFFF, as the grenade's are (Albam writes zeros).
The archive ("ARC\\0" version 7, zlib entries from 0x8000) holds the three textures, then the model.
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arc_tool  # noqa: E402
import drone_layout as L  # noqa: E402
import tex_tool  # noqa: E402

HEADER = struct.Struct("<4sBBHHHIIIIIIIIIIIIIII")  # MOD header, 72 bytes (version 156)
FIELDS = ("ident", "version", "revision", "num_bones", "num_meshes", "num_materials", "num_vertices", "num_faces",
          "num_edges", "size_vb", "size_vb2", "num_textures", "num_groups", "num_bone_palettes", "off_bones",
          "off_groups", "off_materials", "off_meshes", "off_vb", "off_vb2", "off_ib")
MESH_SIZE = 52
VERTEX_STRIDE = 32


def mod_header(mod):
    return dict(zip(FIELDS, HEADER.unpack_from(mod, 0)))


def meshes(mod):
    h = mod_header(mod)
    out = []
    for i in range(h["num_meshes"]):
        at = h["off_meshes"] + i * MESH_SIZE
        idx_group, idx_material, disp, lod, _alpha, max_bones, stride, stride2 = struct.unpack_from("<HHBBBBBB", mod, at)
        num_vertices, max_index = struct.unpack_from("<HH", mod, at + 12)
        vpos2, voff, voff2, fpos, nidx, foff = struct.unpack_from("<6I", mod, at + 16)
        vdeclbase, vdecl, min_index = struct.unpack_from("<BBH", mod, at + 40)
        out.append({"idx_group": idx_group, "idx_material": idx_material, "lod": lod, "max_bones": max_bones,
                    "stride": stride, "stride2": stride2, "num_vertices": num_vertices, "vertex_offset": voff,
                    "min_index": min_index, "face_position": fpos, "num_indices": nidx, "vdeclbase": vdeclbase,
                    "vdecl": vdecl})
    return out


def bsphere(mod):
    return struct.unpack_from("<4f", mod, 0x50)


def finish_model(mod):
    out = bytearray(mod)
    h = mod_header(out)
    log = []
    if h["ident"] != b"MOD\0" or h["version"] != 156:
        raise ValueError(f"not an RE5 model (version 156): {h['ident']} {h['version']}")
    # 1. texture fields
    names = arc_tool.model_textures(bytes(out))
    mapping = {}
    for name in names:
        suffix = name.rsplit("_", 1)[-1].upper()
        want = L.TEXTURE_PATHS.get(suffix)
        if want is None:
            raise ValueError(f"texture field {name}: no drone texture for suffix {suffix}")
        if name != want:
            mapping[name] = want
    if mapping:
        renamed, count = arc_tool.rename_model_textures(bytes(out), mapping)
        out = bytearray(renamed)
        log.append(f"texture fields renamed: {count} ({mapping})")
    else:
        log.append(f"texture fields already name the drone's paths: {names}")
    # 2. groups' spheres
    cx, cy, cz, radius = bsphere(out)
    for g in range(h["num_groups"]):
        at = h["off_groups"] + g * 32
        old = struct.unpack_from("<4f", out, at + 16)
        struct.pack_into("<4f", out, at + 16, cx, cy, cz, radius)
        log.append(f"group {g}: sphere {tuple(round(v, 3) for v in old)} -> {(round(cx, 3), round(cy, 3), round(cz, 3), round(radius, 3))}")
    # 3. unused second UV
    patched = 0
    for m in meshes(out):
        if m["stride"] != VERTEX_STRIDE:
            raise ValueError(f"mesh with stride {m['stride']}: this expects the grenade's 32-byte skinned vertex")
        base = h["off_vb"] + m["vertex_offset"] + m["min_index"] * VERTEX_STRIDE
        for v in range(m["num_vertices"]):
            at = base + v * VERTEX_STRIDE + 28
            out[at:at + 4] = b"\xff\xff\xff\xff"
            patched += 1
    log.append(f"second UV set to 0xFFFF on {patched} vertices (of {h['num_vertices']})")
    return bytes(out), log


def verify(arc_path, expected):
    """Read the archive back with arc_tool's reader: every entry's path, type and sizes; the bytes as packed; the
    model's texture fields all inside the archive as textures."""
    data = open(arc_path, "rb").read()
    version, table = arc_tool.read_table(data)
    report = {"path": arc_path, "bytes": len(data), "version": version, "entries": []}
    assert version == 7, version
    assert len(table) == len(expected), (len(table), len(expected))
    for e, (path, type_hash, raw) in zip(table, expected):
        got = arc_tool.entry_bytes(data, e)
        assert e["path"] == path and e["type"] == type_hash, (e["path"], path, hex(e["type"]))
        assert got == raw, f"{path}: bytes differ after packing"
        assert e["flags"] == arc_tool.SIZE_FLAG, hex(e["flags"])
        assert e["offset"] >= arc_tool.DATA_START
        report["entries"].append({"path": e["path"], "type": f"{e['type']:#010x}",
                                  "type_name": arc_tool.TYPE_NAMES.get(e["type"]), "packed": e["packed"],
                                  "size": e["size"], "offset": e["offset"]})
    models = [e for e in table if e["type"] == arc_tool.TYPE_MODEL]
    textures = {e["path"].lower() for e in table if e["type"] == arc_tool.TYPE_TEXTURE}
    assert len(models) == 1
    mod = arc_tool.entry_bytes(data, models[0])
    fields = arc_tool.model_textures(mod)
    report["model_texture_fields"] = fields
    missing = [f for f in fields if f.lower() not in textures]
    assert not missing, f"texture fields not in the archive: {missing}"
    report["texture_fields_inside_archive"] = True
    tex_info = {}
    for e in table:
        if e["type"] == arc_tool.TYPE_TEXTURE:
            hd = tex_tool.read_header(arc_tool.entry_bytes(data, e))
            tex_info[e["path"]] = {"format": hd["format"].decode(), "size": [hd["width"], hd["height"]],
                                   "mips": hd["mips"], "encoded_type": hd["encoded_type"], "version": hd["version"]}
    report["textures"] = tex_info
    h = mod_header(mod)
    report["model"] = {k: h[k] for k in ("version", "num_bones", "num_meshes", "num_materials", "num_vertices",
                                          "num_textures", "num_groups", "num_bone_palettes")}
    report["model"]["bsphere"] = bsphere(mod)
    report["model"]["meshes"] = meshes(mod)
    report["model"]["groups"] = [struct.unpack_from("<I4f", mod, h["off_groups"] + g * 32)[0:1] +
                                 struct.unpack_from("<4f", mod, h["off_groups"] + g * 32 + 16)
                                 for g in range(h["num_groups"])]
    return report


def main(export_dir, out_arc):
    mod = open(os.path.join(export_dir, "drone00.mod"), "rb").read()
    mod, log = finish_model(mod)
    for line in log:
        print("PACK", line)
    with open(os.path.join(export_dir, "drone00_final.mod"), "wb") as f:
        f.write(mod)
    entries = []
    for key in ("BM", "NM", "MM"):
        raw = open(os.path.join(export_dir, f"drone00_{key}.tex"), "rb").read()
        entries.append((L.TEXTURE_PATHS[key], arc_tool.TYPE_TEXTURE, raw))
    entries.append((L.MODEL_PATH, arc_tool.TYPE_MODEL, mod))
    arc = arc_tool.write_archive(entries)
    os.makedirs(os.path.dirname(os.path.abspath(out_arc)), exist_ok=True)
    with open(out_arc, "wb") as f:
        f.write(arc)
    report = verify(out_arc, entries)
    report["pack_log"] = log
    with open(os.path.join(export_dir, "pack_report.json"), "w") as f:
        json.dump(report, f, indent=1, default=str)
    print(f"PACK wrote {out_arc}: {report['bytes']} bytes, ARC version {report['version']}, {len(report['entries'])} entries")
    for e in report["entries"]:
        print(f"PACK   {e['path']:<40} {e['type']} {e['type_name']:<8} packed {e['packed']:>6} size {e['size']:>6} at {e['offset']:#x}")
    print("PACK   model texture fields:", report["model_texture_fields"], "all inside the archive")
    for path, t in report["textures"].items():
        print(f"PACK   {path}: {t}")
    print("PACK   model:", {k: v for k, v in report["model"].items() if k != "meshes"})
    for m in report["model"]["meshes"]:
        print("PACK   mesh:", m)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
