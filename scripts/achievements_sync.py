#!/usr/bin/env python3
"""Achievements' one source, configs/achievements.json, written out for the boards' server (server/supabase/SEASON.md,
"Achievements").

    python scripts/achievements_sync.py           check it, then write the file below
    python scripts/achievements_sync.py --check   exit 1 when the file would change (nothing written)

Writes server/supabase/functions/_shared/achievements_data.ts: the points by metal, every PC-counted achievement's metals by
tier (the claims the game sends are checked against them; CHARACTERS' five for each playable character of
configs/characters.json), every look they give with the claims that give it (PC_LOOKS: the WARDROBE's looks the boards
show), the server's own checks (LADDER, the server's SECRETS) with the WARDROBE items they give (`items`: every
look, the Achievement Looks workshop's; `title` and `badge` the first of each, as before), and the
holiday events with their missions. Byte-identical on a second run. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import re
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


LOOK_KINDS = ("title", "plate", "badge", "colour")
GIVE_KINDS = ("title", "plate", "banner", "badge", "emblem", "colour")
# The WARDROBE slot each kind is worn in (a banner is a background, an emblem an icon).
GIVE_SLOT = {"title": "title", "plate": "plate", "banner": "plate", "badge": "badge", "emblem": "badge", "colour": "colour"}
ITEM_ID = re.compile(r"[a-z0-9-]{1,32}")


def pc_looks(cfg: dict, playable: list[str]) -> dict[str, dict]:
    """Every look a PC-counted achievement gives, as rm/achievement_looks.h names it, with its WARDROBE slot and the claims
    that give it (achievement id -> the tier it comes at; a character's master title: each of their five at 1). The boards'
    server shows a worn one only when the wallet's claims have it (the desk card wardrobe, 2026-12-14).
    test_achievement_looks.cpp checks this table against the game's own (rm::looks::Items and Needs)."""
    tier_metals = cfg["tier_metals"]
    out: dict[str, dict] = {}

    def add(item: str, slot: str, needs: dict[str, int]) -> None:
        if ITEM_ID.fullmatch(item) and item not in out:
            out[item] = {"slot": slot, "needs": needs}

    for a in cfg["achievements"]:
        if "server" in a:
            continue
        tiers = len(a.get("tiers", [])) or 1

        def metal_at(t: int, a=a) -> str:
            return tier_metals[min(max(t, 1), len(tier_metals)) - 1] if a.get("tiers") and tier_metals else a.get("metal", "bronze")

        for g in a.get("gives", []):
            kind = g["kind"]
            if a["tab"] == "career" and kind == "badge":
                # CAREER's badge climbs: one look for each tier its metal starts at.
                start = max(1, g.get("tier", 1))
                for t in range(start, tiers + 1):
                    if t == start or metal_at(t) != metal_at(t - 1):
                        add(f"ach-{a['id']}-badge-{t}", "badge", {a["id"]: t})
                continue
            add(f"ach-{a['id']}-{kind}", GIVE_SLOT[kind], {a["id"]: min(max(g.get("tier", 1), 1), tiers)})
    mastery = cfg.get("mastery", [])
    looks = cfg.get("mastery_looks", {})
    for c in playable:
        for k in mastery:
            kind = k.get("gives")
            # A character without mastery_looks (a mod's) gets only their bust.
            if not kind or (kind != "emblem" and c not in looks):
                continue
            add(f"ach-mas-{c}-{kind}", GIVE_SLOT[kind], {f"mas-{c}-{k['id']}": 1})
    if mastery:
        for c in playable:
            add(f"ach-mas-{c}-master", "title", {f"mas-{c}-{k['id']}": 1 for k in mastery})
    return out


def check_gives(aid: str, gives, tiers: int, pictures: dict, errs: list[str]) -> None:
    """A PC-counted achievement's looks (rm/achievement_looks.h reads them the same way)."""
    if not isinstance(gives, list):
        errs.append(f"{aid}: gives is not a list")
        return
    for g in gives:
        kind = g.get("kind") if isinstance(g, dict) else None
        if kind not in GIVE_KINDS:
            errs.append(f"{aid}: gives a {kind!r}, not one of {', '.join(GIVE_KINDS)}")
            continue
        tier = g.get("tier", 1)
        if not isinstance(tier, int) or not 1 <= tier <= tiers:
            errs.append(f"{aid}: gives a {kind} at tier {tier!r}")
        pic = g.get("picture")
        if kind in ("banner", "emblem"):
            if not isinstance(pic, str) or not (pic in pictures or pic.split(":", 1)[0] in ("bust", "slot", "item")):
                errs.append(f"{aid}: its {kind}'s picture {pic!r} is not in pictures")
        if kind == "title" and not (isinstance(g.get("text"), str) and 0 < len(g["text"]) <= 24):
            errs.append(f"{aid}: its title needs 1 to 24 characters")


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
            # Its looks: season.json's hidden items the server gives (the Achievement Looks workshop, 2026-12-12), the
            # first title and badge named on their own as before.
            given = a.get("items", [])
            if not isinstance(given, list) or len(set(given)) != len(given):
                errs.append(f"{a['id']}: items is not a list of different item ids")
                given = []
            for it in given:
                if it not in items or not items[it].get("hidden") or items[it]["kind"] not in LOOK_KINDS:
                    errs.append(f"{a['id']}: season.json needs the hidden look {it}")
            if "title" in a or "badge" in a or "gives" in a:
                errs.append(f"{a['id']}: the server's achievements name their looks in items")
            title = next((it for it in given if items.get(it, {}).get("kind") == "title"), None)
            badge = next((it for it in given if items.get(it, {}).get("kind") == "badge"), None)
            server.append({"id": a["id"], "check": a["server"], "metal": a.get("metal", "bronze"), "repeats": bool(a.get("repeats")),
                           "title": title, "badge": badge, "items": list(given)})
        elif a["tab"] == "career":
            pc[a["id"]] = list(tier_metals)
        else:
            pc[a["id"]] = [a.get("metal", "bronze")]
        if "server" not in a:
            check_gives(a["id"], a.get("gives", []), len(a.get("tiers", [])) or 1, cfg.get("pictures", {}), errs)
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
    return {"points": {m: cfg["points"][m] for m in METALS}, "pc": pc, "looks": pc_looks(cfg, playable), "server": server,
            "events": events}


def render(data: dict) -> str:
    def js(v) -> str:
        return json.dumps(v, ensure_ascii=False, separators=(", ", ": "))

    lines = [
        "// Written by scripts/achievements_sync.py from configs/achievements.json (do not edit: change the json and run it;",
        "// --check fails when this file is out of date).",
        "",
        "export type Metal = \"bronze\" | \"silver\" | \"gold\" | \"platinum\";",
        "export interface ServerAchievement {",
        "  id: string; check: string; metal: Metal; repeats: boolean; title: string | null; badge: string | null; items: string[];",
        "}",
        "export interface EventMission { id: string; kind: string; target: number; bounty: number }",
        "export type LookSlot = \"plate\" | \"title\" | \"badge\" | \"colour\";",
        "export interface PcLook { slot: LookSlot; needs: Record<string, number> }",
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
    lines.append("/** Every look a PC-counted achievement gives (rm/achievement_looks.h's ids): its WARDROBE slot and the claims that give")
    lines.append(" * it (achievement id -> the tier from; a character's master title: all five). The boards show one a wallet wears only")
    lines.append(" * when its claims have it (wear_pc; the desk card wardrobe, 2026-12-14). */")
    lines.append("export const PC_LOOKS: Record<string, PcLook> = {")
    for k, v in data["looks"].items():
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
