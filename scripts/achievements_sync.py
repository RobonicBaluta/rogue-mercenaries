#!/usr/bin/env python3
"""Achievements' one source, configs/achievements.json, written out for the boards' server (server/supabase/SEASON.md,
"Achievements").

    python scripts/achievements_sync.py           check it, then write the file below
    python scripts/achievements_sync.py --check   exit 1 when the file would change (nothing written)

Writes server/supabase/functions/_shared/achievements_data.ts: the points by metal, every PC-counted achievement's metals by
tier (the claims the game sends are checked against them; CHARACTERS' five for each playable character of
configs/characters.json), the server's own checks (LADDER, the server's SECRETS) with the WARDROBE items they give, and the
holiday events with their missions. Byte-identical on a second run. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "configs" / "achievements.json"
CHARACTERS = ROOT / "configs" / "characters.json"
SEASON = ROOT / "configs" / "season.json"
TS_OUT = ROOT / "server" / "supabase" / "functions" / "_shared" / "achievements_data.ts"

METALS = ("bronze", "silver", "gold", "platinum")
CHECKS = ("daily_top_1", "daily_top_3", "daily_top_10", "daily_week_100", "length_first", "coop_first", "style_first",
          "season_top_10", "season_top_1", "ascension_15_first", "beat_developer")
MISSION_KINDS = ("kills", "clean_arenas", "dailies", "online_arenas", "bosses", "style_score")


def load(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def build(cfg: dict, characters: dict, season: dict) -> dict:
    errs: list[str] = []
    items = {i["id"]: i for i in season.get("items", [])}
    tier_metals = cfg["tier_metals"]
    pc: dict[str, list[str]] = {}
    server: list[dict] = []
    for a in cfg["achievements"]:
        if "server" in a:
            if a["server"] not in CHECKS:
                errs.append(f"{a['id']}: unknown server check {a['server']}")
            suffix = a["id"].split("-", 1)[1]
            title = f"ach-title-{suffix}" if a.get("title") else None
            badge = f"ach-badge-{suffix}" if a.get("badge") else None
            for it, kind in ((title, "title"), (badge, "badge")):
                if it and (it not in items or not items[it].get("hidden") or items[it]["kind"] != kind):
                    errs.append(f"{a['id']}: season.json needs the hidden {kind} {it}")
            server.append({"id": a["id"], "check": a["server"], "metal": a.get("metal", "bronze"), "repeats": bool(a.get("repeats")),
                           "title": title, "badge": badge})
        elif a["tab"] == "career":
            pc[a["id"]] = list(tier_metals)
        else:
            pc[a["id"]] = [a.get("metal", "bronze")]
    playable = [c["id"] for c in characters["characters"] if c.get("enabled", True) and not c.get("tester_only")]
    for c in playable:
        for k in cfg.get("mastery", []):
            pc[f"mas-{c}-{k['id']}"] = [k["metal"]]
    events = []
    for e in cfg.get("events", []):
        for it, kind in ((e["title_item"], "title"), (e["badge_item"], "badge")):
            if it not in items or not items[it].get("hidden") or items[it]["kind"] != kind:
                errs.append(f"{e['id']}: season.json needs the hidden {kind} {it}")
        missions = []
        for m in e["missions"]:
            if m["kind"] not in MISSION_KINDS:
                errs.append(f"{m['id']}: unknown kind {m['kind']}")
            missions.append({"id": m["id"], "kind": m["kind"], "target": m["target"], "bounty": m["bounty"]})
        events.append({"id": e["id"], "season": e["season"], "starts": e["starts"], "ends": e["ends"], "title": e["title_item"],
                       "badge": e["badge_item"], "missions": missions})
    for m in [*cfg["points"].keys(), *tier_metals]:
        if m not in METALS:
            errs.append(f"unknown metal {m}")
    if errs:
        raise SystemExit("achievements_sync: " + "; ".join(errs))
    return {"points": {m: cfg["points"][m] for m in METALS}, "pc": pc, "server": server, "events": events}


def render(data: dict) -> str:
    def js(v) -> str:
        return json.dumps(v, ensure_ascii=False, separators=(", ", ": "))

    lines = [
        "// Written by scripts/achievements_sync.py from configs/achievements.json (do not edit: change the json and run it;",
        "// --check fails when this file is out of date).",
        "",
        "export type Metal = \"bronze\" | \"silver\" | \"gold\" | \"platinum\";",
        "export interface ServerAchievement {",
        "  id: string; check: string; metal: Metal; repeats: boolean; title: string | null; badge: string | null;",
        "}",
        "export interface EventMission { id: string; kind: string; target: number; bounty: number }",
        "export interface HolidayEvent {",
        "  id: string; season: number; starts: string; ends: string; title: string; badge: string; missions: EventMission[];",
        "}",
        "",
        f"export const POINTS: Record<Metal, number> = {js(data['points'])};",
        "",
        "/** Every PC-counted achievement: its metal at each tier (CAREER five, the others one). */",
        "export const PC: Record<string, Metal[]> = {",
    ]
    for k, v in data["pc"].items():
        lines.append(f"  {js(k)}: {js(v)},")
    lines.append("};")
    lines.append("")
    lines.append("export const SERVER: ServerAchievement[] = [")
    for s in data["server"]:
        lines.append(f"  {js(s)},")
    lines.append("];")
    lines.append("")
    lines.append("export const EVENTS: HolidayEvent[] = [")
    for e in data["events"]:
        lines.append(f"  {js(e)},")
    lines.append("];")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 when the written file would change; write nothing")
    args = ap.parse_args(argv)
    text = render(build(load(SOURCE), load(CHARACTERS), load(SEASON)))
    old = TS_OUT.read_text(encoding="utf-8") if TS_OUT.exists() else None
    if args.check:
        if old != text:
            print(f"achievements_sync: {TS_OUT.relative_to(ROOT)} is out of date", file=sys.stderr)
            return 1
        return 0
    if old != text:
        TS_OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"achievements_sync: wrote {TS_OUT.relative_to(ROOT).as_posix()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
