#!/usr/bin/env python3
"""The Season Shop's one source, configs/season.json, written out for the server (server/supabase/SEASON.md).

    python scripts/season_sync.py           check season.json, then write the two files below
    python scripts/season_sync.py --check   exit 1 when either file would change (nothing written)

Writes:
  server/supabase/functions/_shared/season_data.ts                the rules, tiers, seasons, contract pool and catalogue
  server/supabase/migrations/20261210150000_season_catalogue.sql  idempotent upserts of the seasons, the tiers and every
                                                                   catalogue row

Running it twice gives byte-identical files (no clock, no dict order but the file's own). Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "configs" / "season.json"
TS_OUT = ROOT / "server" / "supabase" / "functions" / "_shared" / "season_data.ts"
SQL_OUT = ROOT / "server" / "supabase" / "migrations" / "20261210150000_season_catalogue.sql"

KINDS = ("plate", "title", "badge", "colour", "album", "set")
ITEM_ID = re.compile(r"^[a-z0-9][a-z0-9-]{0,63}$")
TIER_ID = re.compile(r"^[a-z][a-z0-9_]{0,31}$")
CONTRACT_ID = re.compile(r"^[a-z0-9_]{1,64}$")
RULE_KEYS = ("day_full", "past_day_full", "review_run", "review_day", "daily_first_mult", "online_mult", "gifts_per_day")
INT_RULES = ("day_full", "review_run", "review_day", "gifts_per_day")


class Bad(Exception):
    pass


def _int(v) -> bool:
    return isinstance(v, int) and not isinstance(v, bool)


def _num(v) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def _hundredths(v: float) -> bool:
    """A multiplier the server applies exactly as a whole number of hundredths (1.10 -> 110)."""
    return abs(v * 100 - round(v * 100)) < 1e-9


def validate(cfg: dict) -> list[str]:
    """Every problem with season.json, or an empty list."""
    errs: list[str] = []
    if cfg.get("schema") != 1:
        errs.append("schema is not 1")
    if not isinstance(cfg.get("currency"), str) or not cfg["currency"]:
        errs.append("currency missing")

    rules = cfg.get("rules")
    if not isinstance(rules, dict):
        errs.append("rules missing")
        rules = {}
    for k in RULE_KEYS:
        v = rules.get(k)
        if k in INT_RULES:
            if not _int(v) or v <= 0:
                errs.append(f"rules.{k} is not a positive whole number")
        elif not _num(v) or v <= 0:
            errs.append(f"rules.{k} is not a positive number")
        elif not _hundredths(v):
            errs.append(f"rules.{k} has more than two decimals")
    if _num(rules.get("past_day_full")) and rules["past_day_full"] > 1:
        errs.append("rules.past_day_full is over 1")

    tiers = cfg.get("tiers")
    if not isinstance(tiers, list) or not tiers:
        errs.append("tiers missing")
        tiers = []
    last = None
    seen_tiers: set[str] = set()
    for i, t in enumerate(tiers):
        tid = t.get("id") if isinstance(t, dict) else None
        if not isinstance(tid, str) or not TIER_ID.match(tid):
            errs.append(f"tiers[{i}] has a bad id")
            continue
        if tid in seen_tiers:
            errs.append(f"tier {tid} twice")
        seen_tiers.add(tid)
        if not isinstance(t.get("name"), str) or not t["name"]:
            errs.append(f"tier {tid} has no name")
        eur = t.get("eur")
        if not _num(eur) or eur <= 0 or not _hundredths(eur):
            errs.append(f"tier {tid} has a bad eur")
        elif last is not None and eur <= last:
            errs.append(f"tier {tid} is not above the tier before it ({eur} <= {last})")
        else:
            last = eur

    seasons = cfg.get("seasons")
    if not isinstance(seasons, list) or not seasons:
        errs.append("seasons missing")
        seasons = []
    season_ids: set[int] = set()
    prev_end = None
    for i, s in enumerate(seasons):
        sid = s.get("id") if isinstance(s, dict) else None
        if not _int(sid) or sid <= 0:
            errs.append(f"seasons[{i}] has a bad id")
            continue
        if sid in season_ids:
            errs.append(f"season {sid} twice")
        season_ids.add(sid)
        if not isinstance(s.get("name"), str) or not s["name"]:
            errs.append(f"season {sid} has no name")
        if not _int(s.get("year")):
            errs.append(f"season {sid} has no year")
        ends = s.get("ends")
        if not isinstance(ends, str) or not re.match(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$", ends):
            errs.append(f"season {sid} ends is not an ISO UTC time (YYYY-MM-DDTHH:MM:SSZ)")
        elif prev_end is not None and ends <= prev_end:
            errs.append(f"season {sid} ends before the season before it")
        else:
            prev_end = ends
        starts = s.get("starts")
        if starts is not None and (not isinstance(starts, str) or not isinstance(ends, str) or starts >= ends):
            errs.append(f"season {sid} starts is not before its end")

    items = cfg.get("items")
    if not isinstance(items, list) or not items:
        errs.append("items missing")
        items = []
    by_id: dict[str, dict] = {}
    for i, it in enumerate(items):
        iid = it.get("id") if isinstance(it, dict) else None
        if not isinstance(iid, str) or not ITEM_ID.match(iid):
            errs.append(f"items[{i}] has a bad id")
            continue
        if iid in by_id:
            errs.append(f"item {iid} twice")
        by_id[iid] = it
        if it.get("kind") not in KINDS:
            errs.append(f"item {iid} has kind {it.get('kind')!r}, not one of {', '.join(KINDS)}")
        if it.get("season") not in season_ids:
            errs.append(f"item {iid} is of season {it.get('season')!r}, not in seasons")
        if not isinstance(it.get("name"), str) or not it["name"]:
            errs.append(f"item {iid} has no name")
        hidden = it.get("hidden", False)
        if not isinstance(hidden, bool):
            errs.append(f"item {iid} hidden is not true or false")
        price = it.get("price")
        if hidden:
            if price is not None:
                errs.append(f"item {iid} is hidden but has a price")
        elif not _int(price) or price <= 0:
            errs.append(f"item {iid} is on sale without a whole positive price")
        if it.get("kind") == "set":
            if hidden:
                errs.append(f"set {iid} is hidden")
        elif "grants" in it:
            errs.append(f"item {iid} grants items but is not a set")
    for iid, it in by_id.items():
        if it.get("kind") != "set":
            continue
        grants = it.get("grants")
        if not isinstance(grants, list) or not grants:
            errs.append(f"set {iid} grants nothing")
            continue
        for g in grants:
            target = by_id.get(g) if isinstance(g, str) else None
            if target is None:
                errs.append(f"set {iid} grants {g!r}, no such item")
            elif not target.get("hidden", False):
                errs.append(f"set {iid} grants {g}, which is not hidden")
            elif target.get("kind") == "set":
                errs.append(f"set {iid} grants another set, {g}")
            elif target.get("season") != it.get("season"):
                errs.append(f"set {iid} grants {g} of another season")
        if len(set(grants)) != len(grants):
            errs.append(f"set {iid} grants an item twice")

    con = cfg.get("contracts")
    if not isinstance(con, dict):
        errs.append("contracts missing")
        con = {}
    if not _int(con.get("reward")) or con.get("reward", 0) <= 0:
        errs.append("contracts.reward is not a whole positive number")
    pools = {"arenas_as": "characters", "boss": "bosses", "finish": "lengths"}
    for kind, key in pools.items():
        c = con.get(kind)
        if not isinstance(c, dict) or not isinstance(c.get("text"), str):
            errs.append(f"contracts.{kind} missing or without text")
            continue
        pairs = c.get(key)
        if not isinstance(pairs, list) or not pairs:
            errs.append(f"contracts.{kind}.{key} is empty")
            continue
        ids = set()
        for p in pairs:
            if not (isinstance(p, list) and len(p) == 2 and all(isinstance(x, str) and x for x in p)):
                errs.append(f"contracts.{kind}.{key} has a bad pair {p!r}")
                continue
            if kind != "boss" and not CONTRACT_ID.match(p[0]):
                errs.append(f"contracts.{kind}.{key} has a bad id {p[0]!r}")
            if p[0] in ids:
                errs.append(f"contracts.{kind}.{key} has {p[0]!r} twice")
            ids.add(p[0])
    for kind in ("arenas_as", "online", "daily", "style"):
        c = con.get(kind)
        if not isinstance(c, dict) or not _int(c.get("target")) or c["target"] <= 0:
            errs.append(f"contracts.{kind}.target is not a whole positive number")
        elif not isinstance(c.get("text"), str) or "{n}" not in c["text"]:
            errs.append(f"contracts.{kind}.text has no {{n}}")
    return errs


# ---- the TypeScript constants ----------------------------------------------------------------------------------------

def _js(v) -> str:
    """A JSON value as TypeScript source (JSON is valid TS)."""
    return json.dumps(v, ensure_ascii=False)


def catalogue_rows(cfg: dict) -> list[dict]:
    rows = []
    for sort, it in enumerate(cfg["items"], start=1):
        rows.append({
            "item": it["id"],
            "season": it["season"],
            "kind": it["kind"],
            "name": it["name"],
            "price": None if it.get("hidden", False) else it["price"],
            "grants": list(it.get("grants", [])),
            "hidden": bool(it.get("hidden", False)),
            "sort": sort,
        })
    return rows


def season_rows(cfg: dict) -> list[dict]:
    """Each season with the start a missing row is inserted with: its own `starts`, else the end of the season before,
    else the migration's time (null here, now() in SQL)."""
    out = []
    prev_end = None
    for s in cfg["seasons"]:
        out.append({"id": s["id"], "name": s["name"], "year": s["year"], "starts": s.get("starts", prev_end), "ends": s["ends"]})
        prev_end = s["ends"]
    return out


def write_ts(cfg: dict) -> str:
    rules = cfg["rules"]
    con = cfg["contracts"]
    lines = [
        "// Generated by scripts/season_sync.py from configs/season.json: do not edit by hand. Run the script after any change",
        "// to season.json (python scripts/season_sync.py; --check fails when this file is out of date).",
        "",
        "export type ItemKind = \"plate\" | \"title\" | \"badge\" | \"colour\" | \"album\" | \"set\";",
        "",
        "export interface Rules {",
        "  day_full: number;",
        "  past_day_full: number;",
        "  review_run: number;",
        "  review_day: number;",
        "  daily_first_mult: number;",
        "  online_mult: number;",
        "  gifts_per_day: number;",
        "}",
        "",
        "export interface Tier {",
        "  id: string;",
        "  name: string;",
        "  eur: number;",
        "}",
        "",
        "export interface SeasonDef {",
        "  id: number;",
        "  name: string;",
        "  year: number;",
        "  starts: string | null;",
        "  ends: string;",
        "}",
        "",
        "export interface CatalogueItem {",
        "  item: string;",
        "  season: number;",
        "  kind: ItemKind;",
        "  name: string;",
        "  price: number | null;",
        "  grants: string[];",
        "  hidden: boolean;",
        "  sort: number;",
        "}",
        "",
        "export interface ContractPool {",
        "  reward: number;",
        "  arenas_as: { target: number; text: string; characters: [string, string][] };",
        "  boss: { text: string; bosses: [string, string][] };",
        "  finish: { text: string; lengths: [string, string][] };",
        "  online: { target: number; text: string };",
        "  daily: { target: number; text: string };",
        "  style: { target: number; text: string };",
        "}",
        "",
        f"export const CURRENCY = {_js(cfg['currency'])};",
        "",
        "export const RULES: Rules = {",
    ]
    for k in RULE_KEYS:
        lines.append(f"  {k}: {_js(rules[k])},")
    lines += ["};", "", "export const TIERS: Tier[] = ["]
    for t in cfg["tiers"]:
        lines.append(f"  {{ id: {_js(t['id'])}, name: {_js(t['name'])}, eur: {_js(t['eur'])} }},")
    lines += ["];", "", "export const SEASONS: SeasonDef[] = ["]
    for s in season_rows(cfg):
        lines.append(f"  {{ id: {s['id']}, name: {_js(s['name'])}, year: {s['year']}, starts: {_js(s['starts'])}, ends: {_js(s['ends'])} }},")
    lines += ["];", "", "export const CONTRACTS: ContractPool = {", f"  reward: {con['reward']},"]
    a = con["arenas_as"]
    lines.append(f"  arenas_as: {{ target: {a['target']}, text: {_js(a['text'])}, characters: [")
    for p in a["characters"]:
        lines.append(f"    [{_js(p[0])}, {_js(p[1])}],")
    lines.append("  ] },")
    b = con["boss"]
    lines.append(f"  boss: {{ text: {_js(b['text'])}, bosses: [")
    for p in b["bosses"]:
        lines.append(f"    [{_js(p[0])}, {_js(p[1])}],")
    lines.append("  ] },")
    f = con["finish"]
    lines.append(f"  finish: {{ text: {_js(f['text'])}, lengths: [")
    for p in f["lengths"]:
        lines.append(f"    [{_js(p[0])}, {_js(p[1])}],")
    lines.append("  ] },")
    for k in ("online", "daily", "style"):
        c = con[k]
        lines.append(f"  {k}: {{ target: {c['target']}, text: {_js(c['text'])} }},")
    lines += ["};", "", "export const CATALOGUE: CatalogueItem[] = ["]
    for r in catalogue_rows(cfg):
        lines.append(
            f"  {{ item: {_js(r['item'])}, season: {r['season']}, kind: {_js(r['kind'])}, name: {_js(r['name'])}, "
            f"price: {_js(r['price'])}, grants: {_js(r['grants'])}, hidden: {_js(r['hidden'])}, sort: {r['sort']} }},"
        )
    lines += ["];", ""]
    return "\n".join(lines)


# ---- the SQL migration -----------------------------------------------------------------------------------------------

def _q(s: str) -> str:
    return "'" + s.replace("'", "''") + "'"


def _arr(xs: list[str]) -> str:
    return "array[" + ", ".join(_q(x) for x in xs) + "]::text[]" if xs else "'{}'::text[]"


def _num_sql(v) -> str:
    return str(v) if _int(v) else repr(float(v))


def write_sql(cfg: dict) -> str:
    out = [
        "-- Generated by scripts/season_sync.py from configs/season.json: do not edit by hand. The Season Shop's seasons, supporter",
        "-- tiers and catalogue (server/supabase/SEASON.md). Idempotent: apply it again after any change to season.json.",
        "-- A missing season is inserted as a test season (the closed beta's) starting now (or where season.json says, or at the",
        "-- end of the season before); an existing season keeps its start and test mark (season_start moves them), and only its",
        "-- name, year and end follow season.json. Catalogue rows are never deleted (owned rows point at them).",
        "",
        "insert into public.seasons (id, name, year, starts_at, ends_at, test) values",
    ]
    vals = []
    for s in season_rows(cfg):
        start = "now()" if s["starts"] is None else _q(s["starts"]) + "::timestamptz"
        vals.append(f"  ({s['id']}, {_q(s['name'])}, {s['year']}, {start}, {_q(s['ends'])}::timestamptz, true)")
    out.append(",\n".join(vals))
    out += [
        "on conflict (id) do update set name = excluded.name, year = excluded.year, ends_at = excluded.ends_at;",
        "",
        "insert into public.season_tiers (id, name, eur, sort) values",
    ]
    vals = []
    for i, t in enumerate(cfg["tiers"], start=1):
        vals.append(f"  ({_q(t['id'])}, {_q(t['name'])}, {_num_sql(t['eur'])}, {i})")
    out.append(",\n".join(vals))
    tier_ids = ", ".join(_q(t["id"]) for t in cfg["tiers"])
    out += [
        "on conflict (id) do update set name = excluded.name, eur = excluded.eur, sort = excluded.sort;",
        f"delete from public.season_tiers where id not in ({tier_ids});",
        "",
        "insert into public.catalogue (item, season, kind, name, price, grants, hidden, sort) values",
    ]
    vals = []
    for r in catalogue_rows(cfg):
        price = "null" if r["price"] is None else str(r["price"])
        vals.append(
            f"  ({_q(r['item'])}, {r['season']}, {_q(r['kind'])}, {_q(r['name'])}, {price}, {_arr(r['grants'])}, "
            f"{'true' if r['hidden'] else 'false'}, {r['sort']})"
        )
    out.append(",\n".join(vals))
    out += [
        "on conflict (item) do update set season = excluded.season, kind = excluded.kind, name = excluded.name,",
        "  price = excluded.price, grants = excluded.grants, hidden = excluded.hidden, sort = excluded.sort;",
        "",
    ]
    return "\n".join(out)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 when a written file would change; write nothing")
    ap.add_argument("--source", type=Path, default=SOURCE, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)

    try:
        cfg = json.loads(args.source.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        print(f"season_sync: cannot read {args.source}: {e}", file=sys.stderr)
        return 2
    errs = validate(cfg) if isinstance(cfg, dict) else ["season.json is not an object"]
    if errs:
        for e in errs:
            print(f"season_sync: {e}", file=sys.stderr)
        return 2

    outputs = {TS_OUT: write_ts(cfg), SQL_OUT: write_sql(cfg)}
    stale = []
    for path, text in outputs.items():
        data = text.encode("utf-8")
        old = path.read_bytes() if path.exists() else None
        # A checkout with core.autocrlf turns the files' LF into CRLF: that is not a change.
        if old is None or old.replace(b"\r\n", b"\n") != data:
            stale.append(path)
            if not args.check:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
    rel = [str(p.relative_to(ROOT)).replace("\\", "/") for p in stale]
    if args.check:
        if stale:
            print("season_sync: out of date: " + ", ".join(rel), file=sys.stderr)
            return 1
        print("season_sync: up to date")
        return 0
    print("season_sync: wrote " + ", ".join(rel) if rel else "season_sync: nothing changed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
