"""Dump an RE5 .mod (version 156) with Albam's own parser: header, bones, palettes, groups, textures, materials, meshes.

  blender -b --factory-startup? (no: Albam must load) -> blender -b --python mod_dump.py -- MOD_FILE [JSON_OUT]
"""
import importlib
import json
import sys

args = sys.argv[sys.argv.index("--") + 1:]
mod_path = args[0]
Mod156 = importlib.import_module("bl_ext.user_default.albam.engines.mtfw.structs.mod_156").Mod156


def plain(obj, depth=0):
    if isinstance(obj, (int, float, str, bool)) or obj is None:
        return obj
    if isinstance(obj, bytes):
        return obj.hex()
    if isinstance(obj, list):
        return [plain(o, depth + 1) for o in obj]
    out = {}
    for k, v in vars(obj).items():
        if k.startswith("_") or k.endswith("__to_write") or k.startswith("_m_"):
            continue
        out[k] = plain(v, depth + 1)
    return out


def describe(mod_bytes):
    mod = Mod156.from_bytes(mod_bytes)
    mod._read()
    h = mod.header
    d = {"header": plain(h), "reserved_01": mod.reserved_01, "reserved_02": mod.reserved_02,
         "bsphere": plain(mod.bsphere), "bbox_min": plain(mod.bbox_min), "bbox_max": plain(mod.bbox_max),
         "model_info": plain(mod.model_info), "rcn_header": plain(mod.rcn_header)}
    if h.num_bones:
        bd = mod.bones_data
        d["bones"] = [plain(b) for b in bd.bones_hierarchy]
        d["bone_map_nonff"] = {i: v for i, v in enumerate(bd.bone_map) if v != 0xFF}
        d["bone_palettes"] = [{"count": p.unk_01, "indices": p.indices[:p.unk_01]} for p in bd.bone_palettes]
        d["parent_space_matrices"] = [plain(m) for m in bd.parent_space_matrices]
        d["inverse_bind_matrices"] = [plain(m) for m in bd.inverse_bind_matrices]
    d["groups"] = [plain(g) for g in mod.groups]
    md = mod.materials_data
    d["textures"] = list(md.textures)
    d["materials"] = [plain(m) for m in md.materials]
    meshes = []
    for m in mod.meshes_data.meshes:
        mm = {k: v for k, v in plain(m).items() if k not in ("indices", "vertices", "vertices2")}
        meshes.append(mm)
    d["meshes"] = meshes
    d["num_weight_bounds"] = mod.meshes_data.num_weight_bounds
    d["weight_bounds"] = [plain(w) for w in mod.meshes_data.weight_bounds]
    return mod, d


if __name__ == "__main__":
    data = open(mod_path, "rb").read()
    mod, d = describe(data)
    text = json.dumps(d, indent=1)
    if len(args) > 1:
        open(args[1], "w").write(text)
    h = d["header"]
    print("MODDUMP header", {k: h[k] for k in ("version", "revision", "num_bones", "num_meshes", "num_materials", "num_vertices", "num_faces", "num_edges", "size_vertex_buffer", "size_vertex_buffer_2", "num_textures", "num_groups", "num_bone_palettes")})
    print("MODDUMP bbox", d["bbox_min"], d["bbox_max"], "bsphere", d["bsphere"])
    print("MODDUMP model_info", d["model_info"], "rcn", d["rcn_header"])
    print("MODDUMP textures", d["textures"])
    for i, m in enumerate(d["materials"]):
        print("MODDUMP material", i, m)
    for i, m in enumerate(d["meshes"]):
        print("MODDUMP mesh", i, m)
    if "bones" in d:
        for i, b in enumerate(d["bones"]):
            print("MODDUMP bone", i, b)
        print("MODDUMP palettes", d["bone_palettes"], "bone_map", d["bone_map_nonff"])
    print("MODDUMP groups", d["groups"])
