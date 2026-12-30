"""Bundle the offline Finish Studio and the private Desk's concept viewer from shared artwork."""
from __future__ import annotations

import io
import json
import zipfile
from pathlib import Path

ROOT = Path(__file__).absolute().parents[2]
SRC = ROOT / "tools" / "skin-studio"
KIT_NAME = "Rogue-Finish-Studio.zip"
ALIASES = {"ithaca_m37": "m37", "l_hawk": "lhawk", "dragunov": "svd"}


def read(path: Path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def catalogue() -> dict:
    crates = read(ROOT / "configs/crates.json")
    season = read(ROOT / "configs/season.json")
    weapons = read(ROOT / "configs/weapons.json")
    field = next(c for c in crates["crates"] if c["id"] == "field")
    guns = {g["id"]: g["name"] for g in crates["guns"] if g["id"] in field["guns"]}
    archives = {g["id"]: "uWp" + g["model"][2:] + ".arc" for g in crates["guns"]}
    paints = read(SRC / "paints.json")
    briefs = read(SRC / "briefs.json")
    entries = []
    for key in ("weapons", "named"):
        for weapon in weapons[key]:
            wid = weapon["id"]
            target = ALIASES.get(wid, wid)
            crate = target if key == "weapons" and target in guns else None
            group = "Named weapons · concept only" if key == "named" else "Other weapons · concept only"
            brief = briefs.get(wid, {"tip": "Choose a focal colour that stands out in the small preview."})
            entries.append({"id": wid, "name": guns.get(crate, weapon["name"]), "crate": crate,
                            "archive": archives.get(crate), "tip": brief["tip"],
                            "group": "Field Crate" if crate else group})
    return {"weapons": entries, "paints": paints,
            "reserved": [x["id"] for x in crates["finishes"] + season["finishes"] + paints]}


def script_data(data) -> str:
    return json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")


def scripts(*extra: str) -> str:
    return "\n".join((SRC / name).read_text(encoding="utf-8") for name in ("paint.js", "model.js", *extra))


def studio(data: dict | None = None) -> bytes:
    template = (SRC / "studio.html").read_text(encoding="utf-8")
    bundle = ('<script id="catalogue" type="application/json">' + script_data(data or catalogue()) +
              '</script>\n<script>\n' + scripts("archive.js", "editor.js") + '\n</script>')
    return template.replace("<!-- STUDIO_SCRIPTS -->", bundle).encode("utf-8")


def preview() -> bytes:
    data = read(SRC / "paints.json")
    return ("const fieldPaints = " + script_data(data) + ";\n" +
            scripts("iris.js", "motifs.js", "concepts.js")).encode("utf-8")


def kit() -> bytes:
    data = catalogue()
    guide = (ROOT / "desk/walkthroughs/gun-finish.md").read_text(encoding="utf-8")
    guide = "\n".join(line for line in guide[guide.index("# Make your first"):].splitlines()
                      if not line.startswith("[Open Finish Studio]"))
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("Finish Studio.html", studio(data))
        z.writestr("START HERE.txt", guide.replace("**", "").replace("\n", "\r\n").encode("utf-8-sig"))
        for paint in data["paints"]:
            target = next(w for w in data["weapons"] if w["crate"] == paint["guns"][0])
            sample = {"format": "rogue-finish/1", "target": target["id"], "weapon": target["name"],
                      "scope": "field", "credit": "", "permission": False, "notes": "",
                      "preview": {"number": 417, "wear": "mint"},
                      "design": {**paint, "id": "kit" + target["crate"], "name": target["name"] + " study"}}
            z.writestr("Starters/" + target["crate"] + ".json", json.dumps(sample, indent=2))
    return out.getvalue()


if __name__ == "__main__":
    output = ROOT / "dist" / "creator-kit"
    output.mkdir(exist_ok=True, parents=True)
    (output / KIT_NAME).write_bytes(kit())
    (output / "Finish Studio.html").write_bytes(studio())
    print(output / KIT_NAME)
