"""Rogue Desk's Boards tab: the game's leaderboards as the desk sees them, and the runs worth a look.

The Interactive Leaderboard workshop (desk interactive-leaderboard, answered 2026-12-19,
https://claude.ai/artifact/6yuPBU8QJw6NMkjqt8Zbmu): a Boards tab with Fair play moved in, in three views (Boards, Suspicious,
Players); the board and the opened run side by side; a run judged by a sum of signs, each written out with its numbers, the
list sorted by the sum; 50 or more is worth a look; a run over the line stays on the boards until the user calls it Fine,
holds it for a look or hides it. Signs: the rules' ceilings, points a kill and kills a minute against the other players on
the same map and Ascension, untouched fights, the daily's gap, a board's leader far ahead and a jump over the player's own
best. Held and hidden runs show greyed in their place; each player has a page; nobody is trusted.

The runs come from the season-desk function's runs_page (every run, held and hidden ones too, with their records). Until
that function is deployed, from the public boards (the runs on them, as the game reads them) and the review list (held and
hidden runs without their records). The desk reads what is new every minute. Everything (1.2 MB for 4,300 runs, their records
in) once a day: the runs read are kept in a file (`keep`), so a desk that starts again reads only what is new. It was every ten
minutes until 2026-12-21, 130 MB a day of the project's egress (the user: "high egress usage lately, fix"). Between the day's
reads the review list brings every hold and decision, and a player's new run their name and person.

The boards rank by points and give a person one place, their best run's, under all their player ids (2026-12-21, the user:
"by points ... best run so someone can't flood the leaderboards"). Who is one person is the database's own answer, on each of
runs_page's players (`person`, board_people in 20261221150000_boards_by_points.sql); without it each id stands for itself. WITH
EM and WITHOUT EM (2026-12-24, board_view4): a run whose record says Enhanced Movement was in the game (an online pair's when
either record says so) ranks on a side of its own; the filter shows one side, or every run.

Two-player runs as the game shows them since the Online leaderboards workshop (2026-12-24, desk online-leaderboards; the user:
"I don't see any online leadeboards, please fix"; board_view5 in 20261224234500_online_boards.sql). CO-OP is gone: ONLINE,
second after DAILY, has the records whose receipt says "online", SPLIT SCREEN the other two-player ones ("coop" still opens
it, for a page or link from before), each with the game's length filter (RT: ALL LENGTHS, each length, ENDLESS); DAILY FOR TWO
is ONLINE's day board, the records with a "coop_day" (the game's next version sends it; one a player a day, the server's
unique index). An online run is one row. Both records on the boards: the host's, its guest beside it. A record whose partner's
has not come shows at once, alone, the partner named when the desk knows them (one row a run: the host's record, else the
first to arrive), but not while any record of its run is held, hidden or its player blocked (private.withheld_runs); when the
partner's comes the two are the one row. Such a record is its own player's best only: the partner it names is not credited
with it (a record could name anyone; the second read, 2026-12-25). One player in both seats (the record names its own player,
or the pair's two ids, or a lone record's and the one it names, are one person's) is one row, the name once, BOTH SEATS. Each row says which (`pair_state`: pair, lone, both; none for a run
that was not online).

    boards = Boards(call, review, rest, economy_json, keep)
    boards.board_view(...), boards.suspicious_view(), boards.players_view(q), boards.player_view(id), boards.run_view(id)
"""
from __future__ import annotations

import collections
import datetime as dt
import json
import math
import os
import re
import threading
import time
from pathlib import Path

CACHE = 60  # seconds between reads of what is new, unless Refresh
FULL_EVERY = 86400  # seconds between reads of everything (a new name without a run, a run gone from the server)
FULL_AGAIN = 3600  # Refresh reads everything when the last time is longer ago than this, what is new otherwise
KEEP_EVERY = 600  # seconds between writes of the file with the runs read
KEEP_SHAPE = 1  # the file's shape: another one is not read
PAGE = 1000  # runs a read asks for (the REST's and runs_page's most)
MAX_PAGES = 200
ROWS = 300  # rows a list shows at most
LINE = 50  # the workshop's "level": a sum of 50 or more is worth a look

# The sum's numbers, in one place (the workshop's "sum"; build/workshops/interactive-leaderboard/analyze5.py was its draft).
# The rules' ceilings are server/supabase/functions/_shared/receipt.ts CEILINGS.
BOSS_CLEAR = 14125  # the most a boss arena's clear gives
NIGHTMARE_BOSSES = 2  # a Nightmare's arena (marked in its record): two boss clears and the points a kill for each kill
POINTS_PER_KILL = 3000  # the most points a kill over an arena of MANY_KILLS kills or more
MANY_KILLS = 20
CEILING_POINTS = 100  # over a ceiling: worth a look on its own
PACK_KILLS = 20  # an arena counts in the comparisons with this many kills or more (cleared, no boss)
PACK_ARENAS = 30  # ... when the other players have this many arenas of its kind
PACK_PLAYERS = 5  # ... from this many players
PACK_OVER = 1.2  # an arena counts as a sign when it is this many times the other players' top 1% (their 99th percentile)
PPK = (100, 60, 10, 30)  # points a kill: per ×1 over, the most for that, per arena more, the most for those
KPM = (80, 40, 5, 20)  # kills a minute: the same
UNTOUCHED_FIGHTS = 8  # untouched: a run with this many fights (cleared, no boss, 5 kills or more) ...
UNTOUCHED_KILLS = 5
UNTOUCHED_SHARE = 0.75  # ... untouched in this share or more: (share − 0.5) × 100, in full from UNTOUCHED_FULL fights
UNTOUCHED_FULL = 20
JUMP_AFTER = 5  # own jump: after this many runs of a kind (board, length, players) ...
JUMP_TIMES = 3  # ... a total over this many times their best before it
JUMP_POINTS = 30
DAILY_PLAYERS = 6  # the daily's gap: a day with this many players, the top over DAILY_TIMES the second
DAILY_TIMES = 1.4
DAILY = (60, 50)  # per ×1 over, the most
GAP_PLAYERS = 5  # a board's gap (board, length, players; each player's best ranked score): this many players ...
GAP_TIMES = 1.5  # ... the top over this many times the second
GAP = (40, 40)

KINDS = {  # each sign's name on the page
    "ceiling": "Over the rules' ceiling",
    "pack": "Points a kill",
    "speed": "Kills a minute",
    "untouched": "Untouched",
    "jump": "Own jump",
    "daily": "The daily's gap",
    "gap": "The board's gap",
}
RULES = [  # the sum, in words, for the page
    f"Over the rules' ceiling: +{CEILING_POINTS} (a boss clear over {BOSS_CLEAR:,}, a Nightmare's {NIGHTMARE_BOSSES} boss clears and "
    f"{POINTS_PER_KILL:,} a kill; over {POINTS_PER_KILL:,} points a kill in an arena of {MANY_KILLS} kills or more).",
    f"Points a kill and kills a minute: each arena of {PACK_KILLS}+ kills (cleared, no boss) against the other players' top 1% on the "
    f"same map, style or fight, and Ascension band, the player left out (from {PACK_ARENAS} arenas of {PACK_PLAYERS} players). An arena "
    f"over ×{PACK_OVER} counts: points a kill +{PPK[0]} for each ×1 over (at most {PPK[1]}) and +{PPK[2]} for each arena more (at most "
    f"{PPK[3]}); kills a minute +{KPM[0]} for each ×1 (at most {KPM[1]}) and +{KPM[2]} for each arena more (at most {KPM[3]}).",
    f"Untouched: {UNTOUCHED_FIGHTS} fights or more (cleared, no boss, {UNTOUCHED_KILLS}+ kills), untouched in {UNTOUCHED_SHARE:.0%} or more of "
    f"them: (share − 50%) × 100, in full from {UNTOUCHED_FULL} fights.",
    f"Own jump: after {JUMP_AFTER} runs of a kind, a total over {JUMP_TIMES}× their best before it: +{JUMP_POINTS}.",
    f"The daily's gap: with {DAILY_PLAYERS}+ players that day, the top over {DAILY_TIMES}× the second: +{DAILY[0]} for each ×1 over (at most "
    f"{DAILY[1]}).",
    f"The board's gap: with {GAP_PLAYERS}+ players on a board, the top over {GAP_TIMES}× the second: +{GAP[0]} for each ×1 over (at most "
    f"{GAP[1]}).",
    f"{LINE} or more is worth a look. Fine keeps a run quiet; Hold for a look takes it off the boards until you decide.",
]
REVIEWS = ("held", "hidden", "approved", "fine")
BANDS = {0: "A0", 1: "A1-4", 5: "A5-9", 10: "A10-14", 15: "A15+"}


def _tab(tid: str, title: str, board: str = "runs", *, today: bool = False, length: str = "", players: int = 1, endless: int = -1,
         online: int = -1, lengths: bool = False, coop_daily: bool = False) -> dict:
    """A tab as the game's rm::Tab: `online` 1 online runs only, 0 none, -1 any; `lengths` the length filter (RT) on it;
    `coop_daily` DAILY FOR TWO's day board."""
    return {"id": tid, "title": title, "board": board, "today": today, "length": length, "players": players, "endless": endless,
            "online": online, "lengths": lengths, "coop_daily": coop_daily}


TABS = [  # the game's LEADERBOARDS tabs (core/runs/leaderboard.cpp Tabs) when configs/economy.json cannot be read
    _tab("daily", "DAILY", "daily", today=True, players=0),
    _tab("online", "ONLINE", players=2, online=1, lengths=True),
    _tab("coop_daily", "DAILY FOR TWO", today=True, players=2, online=1, coop_daily=True),
    _tab("short", "SHORT", length="short", endless=0),
    _tab("long", "LONG", length="long", endless=0),
    _tab("marathon", "MARATHON", length="marathon", endless=0),
    _tab("endless", "ENDLESS", endless=1),
    _tab("split", "SPLIT SCREEN", players=2, online=0, lengths=True),
    _tab("style", "STYLE", "style"),
]
TAB_ALIASES = {"coop": "split"}  # CO-OP until 2026-12-24: its two-player runs are ONLINE's and SPLIT SCREEN's now
ALL_LENGTHS = {"id": "", "title": "ALL LENGTHS", "length": "", "endless": -1}  # the length filter's first (rm::LengthChip)
COOP_DAY = re.compile(r"[0-9]{4}-[0-9]{2}-[0-9]{2}")  # runs.coop_day's check
PERIODS = ("all", "season", "week", "today")
RUN_SELECT = "id,run_id,player_id,board,day,total,ranked,ascension,version,created_at,review,review_why,reviewed_at,receipt"


class BoardsError(Exception):
    """What the page's toast says (bugdesk.py answers it with a 400)."""


class Refused(Exception):
    """The season-desk service refused an action (a 4xx other than 401): it has no runs_page yet, or an older one."""

    def __init__(self, code: int, said: str = "") -> None:
        super().__init__(f"{code}" + (f": {said}" if said else ""))
        self.code = code


class Unreachable(Exception):
    """The service or the public boards could not be read: no key, a refused key, down, not JSON."""


# ---------------------------------------------------------------------------------------------------------------- helpers
def _int(v) -> int:
    if isinstance(v, bool):
        return int(v)
    if isinstance(v, int):
        return v
    if isinstance(v, float) and math.isfinite(v):
        return int(v)
    if isinstance(v, str) and v.strip().lstrip("-").isdigit():
        return int(v.strip())
    return 0


def _num(v) -> float:
    return float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) else 0.0


def _text(v, most: int = 200) -> str:
    return " ".join(v.split())[:most] if isinstance(v, str) else ""


def pct(xs: list[float], q: float) -> float | None:
    """The q-th quantile of sorted xs, between neighbours (as numpy's default)."""
    if not xs:
        return None
    k = (len(xs) - 1) * q
    f, c = math.floor(k), math.ceil(k)
    return xs[f] if f == c else xs[f] + (xs[c] - xs[f]) * (k - f)


def band(a: int) -> int:
    return 0 if a <= 0 else 1 if a < 5 else 5 if a < 10 else 10 if a < 15 else 15


def utc_day(iso: str) -> str:
    """An ISO time's UTC date, YYYY-MM-DD ("" when it is not one)."""
    try:
        t = dt.datetime.fromisoformat(iso.replace("Z", "+00:00"))
    except (AttributeError, ValueError):
        return ""
    if t.tzinfo is None:
        t = t.replace(tzinfo=dt.timezone.utc)
    return t.astimezone(dt.timezone.utc).date().isoformat()


def version_key(v: str) -> list[tuple]:
    """0.3.9b after 0.3.9 after 0.3.10's elders: numbers as numbers, letters after them."""
    return [(0, int(x), "") if x.isdigit() else (1, 0, x) for x in re.findall(r"\d+|[A-Za-z]+", v)]


def monday(day: str) -> str:
    try:
        d = dt.date.fromisoformat(day)
    except ValueError:
        return ""
    return (d - dt.timedelta(days=d.weekday())).isoformat()


def arenas_of(r: dict) -> list[dict]:
    rc = r.get("rc") or {}
    out = []
    for a in rc.get("arenas") or []:
        if isinstance(a, dict):
            out.append({"n": _int(a.get("n")), "map": _text(a.get("map"), 60), "boss": a.get("boss") is True, "seconds": _num(a.get("seconds")),
                        "kills": _int(a.get("kills")), "hits": _int(a.get("hits")), "score": _int(a.get("score")),
                        "cleared": a.get("cleared") is True, "redo": a.get("redo") is True, "nightmare": a.get("nightmare") is True})
    return out


def counts_in_pack(a: dict) -> bool:
    return a["cleared"] and not a["boss"] and a["kills"] >= PACK_KILLS


def is_fight(a: dict) -> bool:
    return a["cleared"] and not a["boss"] and a["kills"] >= UNTOUCHED_KILLS


def ceiling_of(a: dict) -> int:
    return NIGHTMARE_BOSSES * BOSS_CLEAR + a["kills"] * POINTS_PER_KILL if a["nightmare"] else BOSS_CLEAR


def coop_day(r: dict) -> str:
    """DAILY FOR TWO's day a record names (runs.coop_day: a YYYY-MM-DD "coop_day"), "" none."""
    v = (r["rc"] or {}).get("coop_day")
    return v if isinstance(v, str) and COOP_DAY.fullmatch(v) else ""


def pair_of(r: dict) -> dict | None:
    """An online pair's record's "pair" ({host, partner}); None for any other record (board_view5's `paired`: online, a pair)."""
    rc = r["rc"] or {}
    p = rc.get("pair")
    return p if rc.get("online") is True and isinstance(p, dict) else None


def partner_of(r: dict) -> str:
    """The partner's player id an online pair's record names ("" none: runs.pair_partner)."""
    v = (pair_of(r) or {}).get("partner")
    return "" if v is None else v if isinstance(v, str) else json.dumps(v)


def is_host(r: dict) -> bool:
    return (pair_of(r) or {}).get("host") is True


def clean_run(r) -> dict | None:
    """A run as the service or the public boards give it, kept as the desk uses it (its record as it came)."""
    if not isinstance(r, dict) or not isinstance(r.get("id"), int) or isinstance(r.get("id"), bool) or r["id"] <= 0:
        return None
    rc = r.get("receipt") if isinstance(r.get("receipt"), dict) else None
    review = r.get("review") if r.get("review") in REVIEWS else ""
    total = _int(r.get("total"))
    asc = _int(r.get("ascension")) if r.get("ascension") is not None else _int((rc or {}).get("ascension"))
    return {"id": r["id"], "run_id": _text(r.get("run_id"), 24), "player": _text(r.get("player_id") or r.get("player"), 40),
            "board": _text(r.get("board"), 12), "day": _text(r.get("day"), 12) or "", "total": total,
            "ranked": _int(r.get("ranked")) if r.get("ranked") is not None else round(total * (1 + 0.1 * asc)), "asc": asc,
            "version": _text(r.get("version") or (rc or {}).get("version"), 20), "at": _text(r.get("created_at"), 40),
            "hidden": r.get("hidden") is True or review in ("held", "hidden"), "review": review,
            "why": _text(r.get("review_why") if "review_why" in r else r.get("why"), 300), "reviewed_at": _text(r.get("reviewed_at"), 40), "rc": rc}


# ---------------------------------------------------------------------------------------------------------------- the sum
class Sums:
    """Every run's signs and their sum, worked out from all the runs at once (the comparisons need the others)."""

    def __init__(self, runs: list[dict]) -> None:
        self.runs = {r["id"]: r for r in runs}
        with_rc = [r for r in runs if r["rc"]]
        pool = [r for r in with_rc if not r["hidden"]]  # the boards as the players see them: the comparisons
        self.groups: dict[tuple, dict[str, list[tuple[float, float]]]] = collections.defaultdict(lambda: collections.defaultdict(list))
        for r in pool:
            style = r["board"] == "style"
            for a in arenas_of(r):
                if counts_in_pack(a):
                    self.groups[(style, a["map"], band(r["asc"]))][r["player"]].append((a["score"] / a["kills"], a["kills"] / max(a["seconds"], 1.0) * 60))
        self._top: dict[tuple, tuple | None] = {}
        self.parts: dict[int, list[dict]] = collections.defaultdict(list)
        # Untouched across players: each player's share over all their fights, for the words.
        shares = []
        byp: dict[str, list[int]] = collections.defaultdict(lambda: [0, 0])
        for r in pool:
            for a in arenas_of(r):
                if is_fight(a):
                    byp[r["player"]][0] += a["hits"] == 0
                    byp[r["player"]][1] += 1
        shares = sorted(u / n for u, n in byp.values() if n >= UNTOUCHED_FIGHTS)
        self.untouched_mid = pct(shares, 0.5)
        self.untouched_top = pct(shares, 0.9)
        for r in with_rc:
            self.run_signs(r)
        self.jumps(with_rc)
        self.dailies(pool)
        self.gaps(pool)
        self.total = {rid: sum(p["pts"] for p in ps) for rid, ps in self.parts.items()}

    def top(self, key: tuple, player: str) -> tuple | None:
        """The other players' top 1% on a map, style or fight, and Ascension band: (points a kill, kills a minute, arenas,
        players), None when there are too few of them."""
        k = (key, player)
        if k not in self._top:
            byp = self.groups.get(key) or {}
            rest = [v for q, vs in byp.items() if q != player for v in vs]
            others = sum(1 for q in byp if q != player)
            if len(rest) >= PACK_ARENAS and others >= PACK_PLAYERS:
                self._top[k] = (pct(sorted(v[0] for v in rest), 0.99), pct(sorted(v[1] for v in rest), 0.99), len(rest), others)
            else:
                self._top[k] = None
        return self._top[k]

    def add(self, rid: int, kind: str, pts: float, text: str, calc: str, arena: int | None = None) -> None:
        self.parts[rid].append({"kind": kind, "name": KINDS[kind], "pts": int(round(pts)), "text": text, "calc": calc, "arena": arena})

    def arena_rows(self, r: dict) -> list[dict]:
        """A run's arenas with the comparisons each one gets (for the run's page and its own signs)."""
        out = []
        style = r["board"] == "style"
        for a in arenas_of(r):
            row = dict(a)
            row["ppk"] = a["score"] / a["kills"] if a["kills"] else None
            row["kpm"] = a["kills"] / max(a["seconds"], 1.0) * 60 if a["kills"] else None
            row["ceiling"] = ceiling_of(a) if a["boss"] else (a["kills"] * POINTS_PER_KILL if a["kills"] >= MANY_KILLS else None)
            row["over_ceiling"] = bool(a["boss"] and a["cleared"] and a["score"] > ceiling_of(a)) or bool(
                not a["boss"] and a["kills"] >= MANY_KILLS and a["score"] > a["kills"] * POINTS_PER_KILL)
            t = self.top((style, a["map"], band(r["asc"])), r["player"]) if counts_in_pack(a) else None
            row["pack"] = None if not t else {"ppk": t[0], "kpm": t[1], "arenas": t[2], "players": t[3],
                                              "x_ppk": row["ppk"] / t[0] if t[0] else None, "x_kpm": row["kpm"] / t[1] if t[1] else None}
            row["untouched"] = is_fight(a) and a["hits"] == 0
            out.append(row)
        return out

    def run_signs(self, r: dict) -> None:
        rows = self.arena_rows(r)
        for a in rows:
            if a["boss"] and a["cleared"] and a["score"] > ceiling_of(a):
                most = ceiling_of(a)
                self.add(r["id"], "ceiling", CEILING_POINTS, f"Arena {a['n']}, a boss{' (a Nightmare)' if a['nightmare'] else ''}: {a['score']:,}",
                         f"the most a {'Nightmare boss' if a['nightmare'] else 'boss'} clear gives is {most:,}", a["n"])
            elif not a["boss"] and a["kills"] >= MANY_KILLS and a["score"] > a["kills"] * POINTS_PER_KILL:
                self.add(r["id"], "ceiling", CEILING_POINTS, f"Arena {a['n']}: {a['score'] / a['kills']:,.0f} a kill",
                         f"{a['score']:,} ÷ {a['kills']} kills; the most is {POINTS_PER_KILL:,}", a["n"])
        ppk = sorted((a for a in rows if a["pack"] and a["pack"]["x_ppk"] and a["pack"]["x_ppk"] > PACK_OVER), key=lambda a: -a["pack"]["x_ppk"])
        kpm = sorted((a for a in rows if a["pack"] and a["pack"]["x_kpm"] and a["pack"]["x_kpm"] > PACK_OVER), key=lambda a: -a["pack"]["x_kpm"])
        at = BANDS[band(r["asc"])]
        if ppk:
            a, x = ppk[0], ppk[0]["pack"]["x_ppk"]
            pts = min(PPK[1], (x - 1) * PPK[0]) + min(PPK[3], PPK[2] * (len(ppk) - 1))
            self.add(r["id"], "pack", pts, f"Arena {a['n']} ({a['map']}): {a['ppk']:,.0f} a kill" + (f", and {len(ppk) - 1} more arena{'s' if len(ppk) > 2 else ''}" if len(ppk) > 1 else ""),
                     f"{a['score']:,} ÷ {a['kills']} kills = {a['ppk']:,.0f}; the other players' top 1% there at {at}: {a['pack']['ppk']:,.0f} "
                     f"(from {a['pack']['arenas']} arenas) = ×{x:.2f}", a["n"])
        if kpm:
            a, x = kpm[0], kpm[0]["pack"]["x_kpm"]
            pts = min(KPM[1], (x - 1) * KPM[0]) + min(KPM[3], KPM[2] * (len(kpm) - 1))
            self.add(r["id"], "speed", pts, f"Arena {a['n']} ({a['map']}): {a['kpm']:.0f} kills a minute" + (f", and {len(kpm) - 1} more arena{'s' if len(kpm) > 2 else ''}" if len(kpm) > 1 else ""),
                     f"{a['kills']} kills in {a['seconds']:.0f} s; the other players' top 1% there: {a['pack']['kpm']:.0f} a minute = ×{x:.2f}", a["n"])
        fights = [a for a in rows if is_fight(a)]
        if len(fights) >= UNTOUCHED_FIGHTS:
            u = sum(1 for a in fights if a["hits"] == 0)
            share = u / len(fights)
            if share >= UNTOUCHED_SHARE:
                most = (f"; most players: {self.untouched_mid:.0%} of their fights, the top tenth {self.untouched_top:.0%}"
                        if self.untouched_mid is not None else "")
                self.add(r["id"], "untouched", (share - 0.5) * 100 * min(1.0, len(fights) / UNTOUCHED_FULL), f"Untouched in {u} of {len(fights)} fights",
                         f"{share:.0%}{most}")

    def jumps(self, runs: list[dict]) -> None:
        kinds: dict[tuple, list[dict]] = collections.defaultdict(list)
        for r in sorted(runs, key=lambda r: r["id"]):
            rc = r["rc"]
            kinds[(r["player"], r["board"], rc.get("length"), rc.get("players"))].append(r)
        for rs in kinds.values():
            best = 0
            for i, r in enumerate(rs):
                if i >= JUMP_AFTER and best > 0 and r["total"] > JUMP_TIMES * best:
                    self.add(r["id"], "jump", JUMP_POINTS, f"{r['total'] / best:.1f}× their best before it",
                             f"{r['total']:,} against {best:,}, over {i} earlier runs of this kind")
                best = max(best, r["total"])

    def dailies(self, pool: list[dict]) -> None:
        days: dict[str, dict[str, dict]] = collections.defaultdict(dict)
        for r in pool:
            if r["board"] == "daily" and r["day"]:
                b = days[r["day"]].get(r["player"])
                if not b or r["total"] > b["total"]:
                    days[r["day"]][r["player"]] = r
        for d, m in days.items():
            t = sorted(m.values(), key=lambda r: -r["total"])
            if len(t) >= DAILY_PLAYERS and t[1]["total"] > 0 and t[0]["total"] > DAILY_TIMES * t[1]["total"]:
                x = t[0]["total"] / t[1]["total"]
                self.add(t[0]["id"], "daily", min(DAILY[1], (x - 1) * DAILY[0]), f"Daily {d}: {x:.2f}× the next best",
                         f"{t[0]['total']:,} against {t[1]['total']:,} ({{second}}); the day's middle run: {pct(sorted(r['total'] for r in t), 0.5):,.0f}")
                self.parts[t[0]["id"]][-1]["second"] = t[1]["player"]

    def gaps(self, pool: list[dict]) -> None:
        boards: dict[tuple, dict[str, dict]] = collections.defaultdict(dict)
        for r in pool:
            if r["board"] == "daily":
                continue
            k = (r["board"], r["rc"].get("length"), r["rc"].get("players"))
            c = boards[k].get(r["player"])
            if not c or r["ranked"] > c["ranked"]:
                boards[k][r["player"]] = r
        for m in boards.values():
            t = sorted(m.values(), key=lambda r: -r["ranked"])
            if len(t) >= GAP_PLAYERS and t[1]["ranked"] > 0 and t[0]["ranked"] > GAP_TIMES * t[1]["ranked"]:
                x = t[0]["ranked"] / t[1]["ranked"]
                self.add(t[0]["id"], "gap", min(GAP[1], (x - 1) * GAP[0]), f"{x:.1f}× the board's second",
                         f"{t[0]['ranked']:,} against {t[1]['ranked']:,} ({{second}})")
                self.parts[t[0]["id"]][-1]["second"] = t[1]["player"]


# ---------------------------------------------------------------------------------------------------------------- the tab
class Boards:
    """The runs read and kept, their sums, and the views the page asks for.

    call(action, fields) -> dict: the season-desk function (raises Refused or Unreachable); review() -> {held, reports,
    recent, problem}: the review list as the Season tab read it; rest(path) -> list: the project's public REST with the
    game's own key (raises Unreachable); economy: configs/economy.json, for the game's tabs; keep() -> Path or None: the file
    with the runs read from the service."""

    def __init__(self, call, review, rest, economy: Path | None = None, keep=lambda: None) -> None:
        self.call, self.review_of, self.rest, self.economy, self.keep = call, review, rest, economy, keep
        self.kept_at = 0.0  # when the file was written or read
        self.looked = False  # the file was looked for (at the first read)
        self.lock = threading.Lock()  # the state below
        self.reading = threading.Lock()  # one read at a time
        self.runs: dict[int, dict] = {}
        self.players: dict[str, dict] = {}
        self.seasons: list[dict] = []
        self.review: dict = {"held": [], "reports": [], "recent": []}
        self.review_problem: str | None = None
        self.source = ""  # "service" (runs_page) or "public" (the boards and the review list)
        self.source_why = ""  # why it is the public boards
        self.last_id = 0
        self.full_at = self.read = self.tried = 0.0
        self.problem: str | None = None
        self.sums: Sums | None = None
        self.sig = 0
        self.dirty = True

    # -- the file with the runs read
    def load_kept(self) -> None:
        """What an earlier desk read: only runs from the service, whole; anything wrong with the file is no file."""
        self.looked = True
        try:
            path = self.keep()
            d = json.loads(path.read_text(encoding="utf-8")) if path else None
            if not isinstance(d, dict) or d.get("shape") != KEEP_SHAPE:
                return
            runs = {r["id"]: r for r in d["runs"] if isinstance(r["rc"], dict) or r["rc"] is None}
            players, seasons, last_id, full_at = dict(d["players"]), list(d["seasons"]), int(d["last_id"]), float(d["full_at"])
        except (OSError, ValueError, KeyError, TypeError):
            return
        if not runs or last_id < max(runs) or not 0 < full_at <= time.time():
            return
        with self.lock:
            self.runs, self.players, self.seasons, self.last_id, self.full_at = runs, players, seasons, last_id, full_at
            self.source, self.dirty, self.kept_at = "service", True, time.time()

    def save_kept(self) -> None:
        path = self.keep()
        if not path:
            return
        with self.lock:
            text = json.dumps({"shape": KEEP_SHAPE, "full_at": self.full_at, "last_id": self.last_id, "runs": list(self.runs.values()),
                               "players": self.players, "seasons": self.seasons}, ensure_ascii=False, separators=(",", ":"))
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            tmp = path.with_name(path.name + ".tmp")
            tmp.write_text(text, encoding="utf-8")
            os.replace(tmp, path)
        except OSError:
            return  # not kept: the next desk reads everything
        self.kept_at = time.time()

    # -- reading
    def read_service(self, after: int) -> tuple[list[dict], list[dict], list[dict]]:
        rows, players, seasons = [], [], []
        for _ in range(MAX_PAGES):
            got = self.call("runs_page", {"after": after, "limit": PAGE})
            page = got.get("rows")
            if not isinstance(page, list):
                raise Unreachable("the season-desk service's runs_page answer has no rows list")
            rows += [c for c in map(clean_run, page) if c]
            players += [p for p in (got.get("players") or []) if isinstance(p, dict)]
            seasons = [s for s in (got.get("seasons") or []) if isinstance(s, dict)] or seasons
            ids = [r["id"] for r in page if isinstance(r, dict) and isinstance(r.get("id"), int)]
            if not got.get("more") or not ids:
                break
            after = max(ids)
        return rows, players, seasons

    def read_public(self, after: int, all_players: bool) -> tuple[list[dict], list[dict]]:
        rows: list[dict] = []
        for _ in range(MAX_PAGES):
            page = self.rest(f"runs?select={RUN_SELECT}&id=gt.{after}&order=id&limit={PAGE}")
            if not isinstance(page, list):
                raise Unreachable("the public boards' answer is not a list of runs")
            rows += [c for c in map(clean_run, page) if c]
            if len(page) < PAGE:
                break
            after = max(r["id"] for r in page if isinstance(r, dict) and isinstance(r.get("id"), int))
        players: list[dict] = []
        if all_players or any(r["player"] not in self.players for r in rows):
            last = ""
            for _ in range(MAX_PAGES):
                page = self.rest("players?select=id,name,verified&order=id&limit=1000" + (f"&id=gt.{last}" if last else ""))
                if not isinstance(page, list):
                    raise Unreachable("the public players' answer is not a list")
                players += [p for p in page if isinstance(p, dict)]
                if len(page) < 1000 or not page:
                    break
                last = str(page[-1].get("id") or "")
        return rows, players

    def person(self, player: str) -> str:
        """The one id that stands for all of a person's ids."""
        return self.players.get(player, {}).get("person") or player

    def theirs(self, row: dict, player: str) -> bool:
        """Is a board's row this player's (under any of their ids, or as the other one of an online pair; not as the one a
        lone record names)?"""
        partner = "" if row.get("pair_state") == "lone" else row.get("partner") or ""
        return self.person(player) in (self.person(row["player"]), self.person(partner))

    @staticmethod
    def em_of(r: dict | None) -> bool:
        """The record says Enhanced Movement was in the game (the boards' WITH EM side; none or not true: WITHOUT EM)."""
        return r is not None and (r.get("rc") or {}).get("enhanced_movement") is True

    def side_of(self, r: dict) -> str:
        """A run's side, "with" (WITH EM) or "without": its record's, an online pair's WITH EM when either record says so."""
        em = self.em_of(r)
        if not em and pair_of(r) is not None:
            for host, guest in self.pairs([x for x in list(self.runs.values()) if x["run_id"] == r["run_id"]]).items():
                if guest is not None and r["id"] in (host, guest["id"]):
                    em = self.em_of(self.runs.get(host)) or self.em_of(guest)
        return "with" if em else "without"

    @staticmethod
    def pairs(runs: list[dict]) -> dict[int, dict | None]:
        """The online pairs' records among `runs` (the ones on the boards), as board_view5 pairs them: a host's record -> its
        guest's (the first to arrive that names no one else, and that the host names when it names one); any other -> None."""
        by: dict[str, list[dict]] = collections.defaultdict(list)
        for r in sorted(runs, key=lambda r: (r["at"], r["id"])):
            if pair_of(r) is not None:
                by[r["run_id"]].append(r)
        out: dict[int, dict | None] = {}
        for rs in by.values():
            out.update({r["id"]: None for r in rs})
            found = next(((h, g) for h in rs if is_host(h) for g in rs
                          if not is_host(g) and g["player"] != h["player"]
                          and partner_of(h) in ("", g["player"]) and partner_of(g) in ("", h["player"])), None)
            if found:
                out[found[0]["id"]] = found[1]
        return out

    def withheld(self, runs: list[dict]) -> set[str]:
        """private.withheld_runs(): the online runs one of whose records is off the boards (held, hidden, its player blocked); a
        record the review list brought without its receipt counts by its run id (only an online run's two records share one)."""
        return {r["run_id"] for r in runs if r["run_id"] and not self.on_boards(r) and (pair_of(r) is not None or r["rc"] is None)}

    def online_rows(self, recs: list[dict], withheld: set[str]) -> dict[int, dict]:
        """board_view5's online rows among `recs` (a tab's records on the boards): the record a row shows -> {"guest": a pair's
        guest's record or None, "partner": the player named beside it ("" none), "state": "pair", "lone" or "both", "em": its
        side}. An online pair's record that is no key has no row of its own: a guest's, the other record of a run shown alone,
        or one of a run in `withheld`."""
        by_id = {r["id"]: r for r in recs}
        out: dict[int, dict] = {}
        for hid, g in self.pairs(recs).items():
            if g is not None:
                h = by_id[hid]
                both = self.person(h["player"]) == self.person(g["player"])  # two ids of one person, one in each seat
                out[hid] = {"guest": g, "partner": "" if both else g["player"], "state": "both" if both else "pair",
                            "em": self.em_of(h) or self.em_of(g)}
        formed = {by_id[hid]["run_id"] for hid in out}
        seen: set[str] = set()
        alone = (r for r in recs if pair_of(r) is not None and r["run_id"] not in formed and r["run_id"] not in withheld)
        for r in sorted(alone, key=lambda r: (not is_host(r), r["at"], r["id"])):  # one a run: the host's, else the first
            if r["run_id"] in seen:
                continue
            seen.add(r["run_id"])
            named = partner_of(r)
            both = named == r["player"] or bool(named) and named in self.players and self.person(named) == self.person(r["player"])  # one person in both seats
            out[r["id"]] = {"guest": None, "partner": named if named and not both and named in self.players else "",
                            "state": "both" if both else "lone", "em": self.em_of(r)}
        return out

    def people(self, r: dict, info: dict | None) -> set[str]:
        """The people a board's row is a run of: its player, and a pair's guest (not the one a lone record names: it is credited
        to its own player only)."""
        ids = [r["player"]] + ([info["guest"]["player"]] if info and info["guest"] else [])
        return {self.person(p) for p in ids}

    def refresh(self, force: bool = False) -> None:
        if not force and time.time() - self.tried < CACHE:
            return
        if not self.reading.acquire(timeout=120):
            return
        try:
            if not force and time.time() - self.tried < CACHE:
                return
            self.tried = time.time()
            if not self.looked:
                self.load_kept()
            full = not self.runs or time.time() - self.full_at >= (FULL_AGAIN if force else FULL_EVERY)
            try:
                rows, players, seasons = self.read_service(0 if full or self.source != "service" else self.last_id)
                source, why, full = "service", "", full or self.source != "service"
            except (Refused, Unreachable) as e:
                if isinstance(e, Unreachable) and self.source == "service" and self.runs:  # a hiccup: no reading it all twice over
                    self.problem = f"The boards could not be read: {e}"
                    return
                why = (f"The season-desk function has no runs_page yet ({e}): the desk shows the runs on the public boards and the "
                       "review list's held and hidden runs (without their records). Deploying functions/season-desk with "
                       "functions/_shared/review.ts brings every run." if isinstance(e, Refused)
                       else f"The season-desk service could not be read ({e}): the desk shows the runs on the public boards.")
                try:
                    full = full or self.source != "public"
                    rows, players = self.read_public(0 if full else self.last_id, full)
                    seasons, source = self.seasons, "public"
                except Unreachable as e2:
                    self.problem = f"The boards could not be read: {e2}"
                    return
            review = self.review_of() or {}
            with self.lock:
                if full:
                    old = self.runs
                    self.runs = {r["id"]: r for r in rows}
                    if source == "public":  # runs that left the public boards since: hidden now, their records kept
                        for rid, r in old.items():
                            if rid not in self.runs and r["rc"]:
                                self.runs[rid] = {**r, "hidden": True, "review": r["review"] if r["review"] in ("held", "hidden") else "hidden"}
                    self.full_at = time.time()
                else:
                    for r in rows:
                        self.runs[r["id"]] = r
                for p in players:
                    pid = _text(p.get("id"), 40)
                    if pid:
                        was = self.players.get(pid, {})
                        self.players[pid] = {"name": _text(p.get("name"), 60) or was.get("name", ""), "tag": _text(p.get("tag"), 12) or was.get("tag", ""),
                                             "blocked": p.get("blocked") is True if "blocked" in p else was.get("blocked", False),
                                             "verified": p.get("verified") is True,
                                             "person": _text(p.get("person"), 40) if "person" in p else was.get("person", "")}
                if seasons:
                    self.seasons = [{"id": _int(s.get("id")), "name": _text(s.get("name"), 40), "year": _int(s.get("year")),
                                     "starts_at": _text(s.get("starts_at"), 40), "ends_at": _text(s.get("ends_at"), 40)} for s in seasons]
                self.last_id = max([r["id"] for r in rows] + ([] if full else [self.last_id]), default=0)
                self.patch_review(review)
                self.source, self.source_why = source, why
                self.dirty = True
            self.read, self.problem = time.time(), None
            if source == "service" and (full or (rows and time.time() - self.kept_at >= KEEP_EVERY)):
                self.save_kept()
        finally:
            self.reading.release()

    def patch_review(self, review: dict) -> None:
        """The review list's held runs, reports and decisions over the runs read (fresher than the last full read); a held or
        hidden run the public boards do not show is added without its record."""
        self.review = {k: [x for x in (review.get(k) or []) if isinstance(x, dict)] for k in ("held", "reports", "recent")}
        self.review_problem = review.get("problem")
        rows = self.review["held"] + self.review["recent"] + [rep["run"] for rep in self.review["reports"] if isinstance(rep.get("run"), dict)]
        for x in rows:
            rid = x.get("id")
            if not isinstance(rid, int) or isinstance(rid, bool) or rid <= 0:
                continue
            if x.get("player"):
                was = self.players.get(x["player"], {})
                self.players[x["player"]] = {**was, "name": x.get("name") or was.get("name", ""), "tag": x.get("tag") or was.get("tag", ""),
                                             "blocked": bool(x.get("blocked")), "verified": was.get("verified", False)}
            r = self.runs.get(rid)
            review = x.get("review") if x.get("review") in REVIEWS else ""
            if r is None:
                if review not in ("held", "hidden") and not x.get("hidden"):
                    continue  # on the boards: the next read brings it
                r = clean_run({**x, "player_id": x.get("player"), "review_why": x.get("why")})
                if r is None:
                    continue
                self.runs[rid] = r
            if review:
                r["review"] = review
                r["hidden"] = review in ("held", "hidden") or (bool(x.get("hidden")) and review != "fine" and review != "approved")
                r["why"] = _text(x.get("why"), 300) or r["why"]
                r["reviewed_at"] = _text(x.get("reviewed_at"), 40) or r["reviewed_at"]

    def mark(self, rid: int, review: str | None = None, player: str | None = None, blocked: bool | None = None) -> None:
        """After a button: the state the service now has, kept at once (the next read confirms it)."""
        with self.lock:
            r = self.runs.get(rid) if rid else None
            if r is not None and review:
                r["review"] = review
                r["hidden"] = review in ("held", "hidden")
                r["reviewed_at"] = dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")
            if player and blocked is not None:
                self.players.setdefault(player, {"name": "", "tag": "", "verified": False})["blocked"] = blocked
            self.dirty = True
        self.tried = 0.0

    def calc(self) -> Sums:
        with self.lock:
            if self.sums is not None and self.dirty:
                sig = hash(tuple((r["id"], r["hidden"], r["review"], r["total"]) for r in self.runs.values()))
                self.dirty = sig != self.sig
            if self.sums is None or self.dirty:
                self.sums, self.dirty = Sums(list(self.runs.values())), False
                self.sig = hash(tuple((r["id"], r["hidden"], r["review"], r["total"]) for r in self.runs.values()))
            return self.sums

    # -- the pieces of a view
    def economy_of(self) -> dict | None:
        try:
            e = json.loads(self.economy.read_text(encoding="utf-8")) if self.economy else None
        except (OSError, ValueError):
            return None
        return e if isinstance(e, dict) else None

    def tabs(self) -> list[dict]:
        """The game's Tabs: DAILY, ONLINE, DAILY FOR TWO (with the daily), one a ladder length, ENDLESS, SPLIT SCREEN, STYLE."""
        e = self.economy_of()
        if e is None:
            return [dict(t) for t in TABS]
        fixed = {t["id"]: t for t in TABS}
        tabs = []
        daily = (e.get("daily") or {}).get("enabled", True)
        if daily:
            tabs.append(dict(fixed["daily"]))
        tabs.append(dict(fixed["online"]))
        if daily:
            tabs.append(dict(fixed["coop_daily"]))
        ladder = e.get("ladder") or {}
        if ladder.get("enabled", True):
            for ln in ladder.get("lengths") or []:
                if isinstance(ln, dict) and ln.get("id"):
                    tabs.append(_tab(ln["id"], str(ln.get("name") or ln["id"]).upper(), length=ln["id"], endless=0))
            end = ladder.get("endless") or {}
            if end.get("id"):
                tabs.append(_tab("endless", str(end.get("name") or "Endless").upper(), endless=1))
        tabs.append(dict(fixed["split"]))
        if (e.get("style") or {}).get("enabled", True):
            tabs.append(dict(fixed["style"]))
        return tabs

    def length_chips(self) -> list[dict]:
        """The two-player boards' length filter, as the game's LengthChips: ALL LENGTHS, each ladder length, ENDLESS."""
        e = self.economy_of()
        if e is None:
            return [dict(ALL_LENGTHS)] + [{"id": t["length"] or "endless", "title": t["title"], "length": t["length"], "endless": t["endless"]}
                                          for t in TABS if t["board"] == "runs" and t["players"] == 1]
        chips = [dict(ALL_LENGTHS)]
        ladder = e.get("ladder") or {}
        if not ladder.get("enabled", True):
            return chips
        for ln in ladder.get("lengths") or []:
            if isinstance(ln, dict) and ln.get("id"):
                chips.append({"id": ln["id"], "title": str(ln.get("name") or ln["id"]).upper(), "length": ln["id"], "endless": 0})
        end = ladder.get("endless") or {}
        if end.get("id"):
            chips.append({"id": "endless", "title": str(end.get("name") or "Endless").upper(), "length": "", "endless": 1})
        return chips

    @staticmethod
    def chip_takes(r: dict, c: dict) -> bool:
        """A record under a length chip (LengthChipFor): an endless run under ENDLESS, another under its length's."""
        rc = r["rc"] or {}
        if c["endless"] == 1:
            return rc.get("endless") is True
        if c["endless"] == 0:
            return rc.get("endless") is not True and rc.get("length") == c["length"]
        return True

    @staticmethod
    def in_tab(r: dict, t: dict, strict: bool = False) -> bool:
        """A record on a tab's board (board_view5 with the tab's filters: ONLINE has the co-op dailies too). `strict`: the tab the
        game's TabFor gives it (a co-op daily's is DAILY FOR TWO alone)."""
        rc = r["rc"]
        if rc is None or r["board"] != t["board"]:
            return False
        players = _int(rc.get("players")) or 1
        endless = rc.get("endless") is True
        if t["players"] and players != t["players"]:
            return False
        online = rc.get("online") is True
        if t.get("online", -1) == 1 and not online or t.get("online", -1) == 0 and online:
            return False
        if (t.get("coop_daily") or strict) and bool(t.get("coop_daily")) != bool(coop_day(r)):
            return False
        if t["endless"] == 1 and not endless or t["endless"] == 0 and endless:
            return False
        return not t["length"] or rc.get("length") == t["length"]

    def tab_of(self, r: dict, tabs: list[dict]) -> dict | None:
        return next((t for t in tabs if self.in_tab(r, t, strict=True)), None)  # the game's TabFor: the first that takes it

    def state(self, r: dict) -> str:
        """held, hidden, fine, approved, blocked (a blocked player's run is off the boards) or "" (on the boards)."""
        if r["review"] in ("held", "hidden"):
            return r["review"]
        if r["hidden"]:
            return "hidden"
        if self.players.get(r["player"], {}).get("blocked"):
            return "blocked"
        return r["review"]

    def on_boards(self, r: dict) -> bool:
        return self.state(r) in ("", "fine", "approved")

    def row(self, r: dict, s: Sums) -> dict:
        rc = r["rc"] or {}
        p = self.players.get(r["player"], {})
        fights = [a for a in arenas_of(r) if is_fight(a)]
        parts = s.parts.get(r["id"], [])
        return {"id": r["id"], "run_id": r["run_id"], "player": r["player"], "name": p.get("name") or "?", "tag": p.get("tag") or "",
                "blocked": bool(p.get("blocked")), "board": r["board"], "day": r["day"], "length": _text(rc.get("length"), 20),
                "players": _int(rc.get("players")) or (1 if rc else 0), "endless": rc.get("endless") is True, "online": rc.get("online") is True,
                "character": _text(rc.get("character"), 20), "skin": _text(rc.get("skin"), 40), "asc": r["asc"], "total": r["total"],
                "ranked": r["ranked"], "arenas": _int(rc.get("arenas_cleared")), "arena_count": _int(rc.get("arena_count")),
                "seconds": round(_num(rc.get("seconds")), 1), "kills": _int(rc.get("kills")), "version": r["version"], "at": r["at"],
                "em": rc.get("enhanced_movement") is True,
                "state": self.state(r), "why": r["why"], "reviewed_at": r["reviewed_at"], "record": bool(rc),
                "sus": s.total.get(r["id"], 0), "kinds": sorted({p["kind"] for p in parts}),
                "unt": [sum(1 for a in fights if a["hits"] == 0), len(fights)]}

    @staticmethod
    def sort_key(r: dict) -> tuple:
        rc = r["rc"] or {}
        return (-r["ranked"], -_int(rc.get("arenas_cleared")), _num(rc.get("seconds")), r["at"])

    def current_season(self) -> dict | None:
        now = dt.datetime.now(dt.timezone.utc).isoformat()
        on = [s for s in self.seasons if s["starts_at"] and s["starts_at"] <= now < (s["ends_at"] or "9")]
        return max(on, key=lambda s: s["starts_at"]) if on else None

    def stamp(self, t: float) -> str | None:
        return dt.datetime.fromtimestamp(t).astimezone().isoformat(timespec="seconds") if t else None

    def head(self, s: Sums) -> dict:
        """What every view carries: where the runs came from, the counts for the tab's badge, the problems."""
        over = sum(1 for r in self.runs.values() if s.total.get(r["id"], 0) >= LINE and self.state(r) == "")
        held = len(self.review["held"])
        reports = len(self.review["reports"])
        return {"source": self.source, "source_why": self.source_why, "read": self.stamp(self.read), "tried": self.stamp(self.tried),
                "every": CACHE, "problem": self.problem, "review_problem": self.review_problem, "line": LINE,
                "runs": len(self.runs), "players_known": len(self.players), "waiting": held + reports + over,
                "counts": {"held": held, "reports": reports, "over": over}}

    # -- the views
    def head_view(self, refresh: bool = False) -> dict:
        """The counts alone, for the tab's badge while another tab is open."""
        self.refresh(refresh)
        return self.head(self.calc())

    def board_row(self, r: dict, s: Sums, info: dict | None) -> dict:
        """A board's row: the record's, with an online row's partner, side and state (pair, lone, both; None for any other)."""
        row = {**self.row(r, s), "pair_state": info["state"] if info else None}
        if info:
            row["em"] = info["em"]  # a pair is WITH EM when either record says so
            if info["partner"]:
                row.update(partner=info["partner"], partner_name=self.players.get(info["partner"], {}).get("name") or "?")
        return row

    def board_view(self, tab: str = "", period: str = "all", day: str = "", character: str = "", version: str = "",
                   every: bool = False, greyed: bool = True, refresh: bool = False, em: str = "", length: str = "") -> dict:
        """`em`: "with" (WITH EM), "without" (WITHOUT EM), anything else every run (ALL), as the game's LT. `length`: on ONLINE and
        SPLIT SCREEN, a length chip's id ("short", "endless"; anything else ALL LENGTHS), as the game's RT; the tab can carry it
        after a colon ("online:long", the page's way through /api/boards). "coop" (CO-OP until 2026-12-24) is SPLIT SCREEN."""
        self.refresh(refresh)
        s = self.calc()
        tabs = self.tabs()
        tab, _, chip = (tab or "").partition(":")
        tab = TAB_ALIASES.get(tab, tab)
        t = next((x for x in tabs if x["id"] == tab), tabs[0] if tabs else TABS[0])
        chips = self.length_chips() if t.get("lengths") else []
        c = next((x for x in chips if x["id"] == (length or chip)), chips[0] if chips else None)
        season = self.current_season()
        periods = [p for p in PERIODS if p != "season" or season]
        if t["today"]:
            period = "day"
        elif period not in periods:
            period = "all"
        today = dt.datetime.now(dt.timezone.utc).date().isoformat()
        with self.lock:
            runs = list(self.runs.values())
        pool = [r for r in runs if self.in_tab(r, t)]
        day_of = coop_day if t.get("coop_daily") else (lambda r: r["day"])  # DAILY FOR TWO's day is the record's coop_day
        days = sorted({day_of(r) for r in pool if day_of(r)}, reverse=True)[:60] if t["today"] else []
        if t["today"]:
            day = day if day in days else today
        listed = [r for r in pool if not t["today"] or day_of(r) == day]
        characters = sorted({_text((r["rc"] or {}).get("character"), 20) for r in listed} - {""})
        versions = sorted({r["version"] for r in listed} - {""}, key=version_key, reverse=True)

        def kept(r: dict) -> bool:  # the filters on a row's own record (board_view5 pairs first, then filters the rows)
            if t["today"]:
                if day_of(r) != day:
                    return False
            elif period == "today":
                if (r["day"] or coop_day(r) or utc_day(r["at"])) != today:
                    return False
            elif period == "week":
                if monday(utc_day(r["at"])) != monday(today):
                    return False
            elif period == "season" and season and not season["starts_at"] <= r["at"] < (season["ends_at"] or "9"):
                return False
            if c is not None and not self.chip_takes(r, c):
                return False
            return not version or r["version"] == version

        char_of = lambda r: (r["rc"] or {}).get("character")  # noqa: E731
        on = [r for r in pool if self.on_boards(r)]
        off = [r for r in pool if not self.on_boards(r) and kept(r) and (not character or char_of(r) == character)]
        info = self.online_rows(on, self.withheld(runs))
        host_of = {i["guest"]["id"]: hid for hid, i in info.items() if i["guest"]}

        def plays(r: dict) -> bool:  # the character filter: a pair's row when either of the two played them
            i = info.get(r["id"])
            return not character or char_of(r) == character or bool(i and i["guest"] and char_of(i["guest"]) == character)

        # Every record on the boards with the switch; else the board's rows: an online pair's records only as its rows.
        shown = [r for r in on if (every or pair_of(r) is None or r["id"] in info) and kept(r) and plays(r)]
        em = em if em in ("with", "without") else ""
        if em:
            want = em == "with"
            side = lambda r: (info.get(r["id"]) or info.get(host_of.get(r["id"])) or {"em": self.em_of(r)})["em"]  # noqa: E731
            shown = [r for r in shown if side(r) == want]  # a pair's side (its guest's record too): WITH EM when either says so
            off = [r for r in off if self.em_of(r) == want]
        key = self.sort_key
        if not every:
            best: dict[str, dict] = {}
            for r in sorted(shown, key=key):  # each person's best row, played alone or in a pair (either seat)
                for who in self.people(r, info.get(r["id"])):
                    best.setdefault(who, r)
            shown = list({r["id"]: r for r in best.values()}.values())
            mine = {p: key(r) for p, r in best.items()}
            off_best: dict[str, dict] = {}
            for r in sorted(off, key=key):
                who = self.person(r["player"])
                if who not in off_best and (who not in mine or key(r) < mine[who]):
                    off_best[who] = r
            off = list(off_best.values())
        shown.sort(key=key)
        rows, place, prev = [], 0, None
        for i, r in enumerate(shown):
            k = key(r)[:3]
            if k != prev:
                place, prev = i + 1, k
            rows.append({**self.board_row(r, s, info.get(r["id"])), "place": place})
        if greyed:
            for r in off:
                rows.append({**self.board_row(r, s, None), "place": None})
            rows.sort(key=lambda x: key(self.runs[x["id"]]))
        entries = len(shown)
        return {**self.head(s), "tabs": [{"id": x["id"], "title": x["title"]} for x in tabs], "tab": t["id"], "about": self.tab_about(t),
                "period": period, "periods": periods, "season": season, "day": day, "days": days, "today": today,
                "character": character, "characters": characters, "version": version, "versions": versions, "every": every, "greyed": greyed,
                "em": em, "length": c["id"] if c else "", "lengths": [{"id": x["id"], "title": x["title"]} for x in chips],
                "entries": entries, "off": len(off), "rows": rows[:ROWS], "more": max(0, len(rows) - ROWS)}

    @staticmethod
    def tab_about(t: dict) -> str:
        if t.get("coop_daily"):
            return "The day's DAILY FOR TWO runs: online, the same for everyone, one try a player."
        if t["today"]:
            return "The day's daily runs: the same for everyone, one try."
        if t.get("online") == 1:
            return ("Online runs for two, by score: a pair is one row; a record whose partner's has not come shows alone, its partner "
                    "named; one player in both seats is one row.")
        if t.get("online") == 0:
            return "Split-screen runs for two, by score."
        if t["players"] == 2:
            return "Two-player runs (split screen or online), by score."
        if t["board"] == "style":
            return "Style runs, by style points."
        if t["endless"] == 1:
            return "Solo endless runs, by score (Ascension adds 10% a level)."
        return f"Solo {t['title'].lower()} runs, by score (Ascension adds 10% a level)."

    def suspicious_view(self, every: bool = False, refresh: bool = False) -> dict:
        self.refresh(refresh)
        s = self.calc()
        with self.lock:
            runs = list(self.runs.values())
            review = {k: list(v) for k, v in self.review.items()}
        enrich = lambda x: {**x, "sums": self.run_brief(x.get("id"), s)}  # noqa: E731
        over = sorted((r for r in runs if s.total.get(r["id"], 0) >= LINE and self.state(r) == ""), key=lambda r: -s.total[r["id"]])
        quiet = sorted((r for r in runs if s.total.get(r["id"], 0) >= LINE and self.state(r) in ("fine", "approved")), key=lambda r: -s.total[r["id"]])
        under = sorted((r for r in runs if 0 < s.total.get(r["id"], 0) < LINE and self.state(r) == ""), key=lambda r: -s.total[r["id"]]) if every else []
        return {**self.head(s), "rules": RULES, "every": every,
                "held": [enrich(x) for x in review["held"]],
                "reports": [{**rep, "run": enrich(rep["run"]) if isinstance(rep.get("run"), dict) else rep.get("run")} for rep in review["reports"]],
                "recent": [enrich(x) for x in review["recent"]],
                "over": [{**self.row(r, s), "parts": self.parts_of(r, s)} for r in over[:ROWS]],
                "quiet": [{**self.row(r, s), "parts": self.parts_of(r, s)} for r in quiet[:ROWS]],
                "under": [{**self.row(r, s), "parts": self.parts_of(r, s)} for r in under[:ROWS]]}

    def run_brief(self, rid, s: Sums) -> dict | None:
        r = self.runs.get(rid) if isinstance(rid, int) else None
        if r is None:
            return None
        return {"sus": s.total.get(r["id"], 0), "parts": self.parts_of(r, s), "record": bool(r["rc"])}

    def parts_of(self, r: dict, s: Sums) -> list[dict]:
        out = []
        for p in sorted(s.parts.get(r["id"], []), key=lambda p: -p["pts"]):
            q = dict(p)
            second = q.pop("second", None)
            if second:
                q["calc"] = q["calc"].replace("{second}", self.players.get(second, {}).get("name") or "?")
            out.append(q)
        return out

    def players_view(self, q: str = "", refresh: bool = False) -> dict:
        self.refresh(refresh)
        s = self.calc()
        q = _text(q, 64).lower()
        with self.lock:
            runs = list(self.runs.values())
        per: dict[str, dict] = {}
        for r in runs:
            p = per.setdefault(r["player"], {"runs": 0, "on": 0, "flagged": 0, "top": 0, "u": 0, "n": 0, "versions": set(), "last": "", "best": 0})
            p["runs"] += 1
            p["on"] += self.on_boards(r)
            sus = s.total.get(r["id"], 0)
            p["flagged"] += sus >= LINE and self.state(r) == ""
            p["top"] = max(p["top"], sus if self.state(r) not in ("fine", "approved") else 0)
            for a in arenas_of(r):
                if is_fight(a):
                    p["u"] += a["hits"] == 0
                    p["n"] += 1
            if r["version"]:
                p["versions"].add(r["version"])
            p["last"] = max(p["last"], r["at"])
            p["best"] = max(p["best"], r["ranked"])
        rows = []
        for pid, p in per.items():
            info = self.players.get(pid, {})
            name, tag = info.get("name") or "?", info.get("tag") or ""
            if q and q not in name.lower() and q not in tag.lower() and q != pid:
                continue
            rows.append({"id": pid, "name": name, "tag": tag, "blocked": bool(info.get("blocked")), "verified": bool(info.get("verified")),
                         "runs": p["runs"], "on": p["on"], "flagged": p["flagged"], "top": p["top"], "untouched": [p["u"], p["n"]],
                         "versions": sorted(p["versions"]), "last": p["last"], "best": p["best"]})
        rows.sort(key=lambda x: (-x["flagged"], -x["top"], -x["runs"], x["name"].lower()))
        return {**self.head(s), "q": q, "rows": rows[:ROWS], "more": max(0, len(rows) - ROWS), "count": len(rows)}

    def player_view(self, pid: str, refresh: bool = False) -> dict:
        self.refresh(refresh)
        s = self.calc()
        with self.lock:
            runs = sorted((r for r in self.runs.values() if r["player"] == pid), key=lambda r: r["id"])
        info = self.players.get(pid)
        if not runs and not info:
            raise BoardsError("no such player on the boards")
        info = info or {}
        u = n = 0
        versions: collections.Counter = collections.Counter()
        for r in runs:
            versions[r["version"] or "?"] += 1
            for a in arenas_of(r):
                if is_fight(a):
                    u += a["hits"] == 0
                    n += 1
        tabs = self.tabs()
        places = []
        for t in tabs:
            mine = [r for r in runs if self.in_tab(r, t) and self.on_boards(r) and not t["today"]]
            if mine:
                v = self.board_view(t["id"], "all", greyed=False)
                at = next((x for x in v["rows"] if self.theirs(x, pid)), None)
                places.append({"tab": t["id"], "title": t["title"], "place": at["place"] if at else None, "entries": v["entries"],
                               "ranked": max(r["ranked"] for r in mine)})
        return {**self.head(s), "id": pid, "name": info.get("name") or "?", "tag": info.get("tag") or "", "blocked": bool(info.get("blocked")),
                "verified": bool(info.get("verified")), "untouched": [u, n], "mid": s.untouched_mid, "top10": s.untouched_top,
                "versions": [{"version": v, "runs": c} for v, c in sorted(versions.items())], "places": places,
                "runs": [self.row(r, s) for r in runs][-ROWS:], "count": len(runs)}

    def run_view(self, rid: int, refresh: bool = False) -> dict:
        self.refresh(refresh)
        s = self.calc()
        r = self.runs.get(rid)
        if r is None:
            raise BoardsError("no such run on the boards (read again with Refresh)")
        rc = r["rc"] or {}
        tabs = self.tabs()
        t = self.tab_of(r, tabs)
        place = best = None
        em = self.side_of(r)  # its place on its own side, WITH EM or WITHOUT EM
        if t:  # a day's board on its day (the daily's day, DAILY FOR TWO's coop_day), another for all time
            v = (self.board_view(t["id"], day=coop_day(r) if t.get("coop_daily") else r["day"], greyed=False, em=em) if t["today"]
                 else self.board_view(t["id"], "all", greyed=False, em=em))
            place = next((x["place"] for x in v["rows"] if x["id"] == rid), None)
            best = next((x for x in v["rows"] if self.theirs(x, r["player"])), None)  # a pair's guest's: the pair's row
        theirs = [x for x in self.runs.values() if x["player"] == r["player"]]
        return {**self.head(s), **self.row(r, s), "parts": self.parts_of(r, s), "arena_list": s.arena_rows(r) if rc else [], "band": BANDS[band(r["asc"])],
                "tab": t["id"] if t else "", "tab_title": t["title"] if t else "", "place": place,
                "best_place": best["place"] if best and best["id"] != rid else None, "best_id": best["id"] if best and best["id"] != rid else None,
                "perks": [str(p)[:40] for p in (rc.get("perks") or [])][:40], "end_reason": _text(rc.get("end_reason"), 30),
                "completed": rc.get("completed") is True, "marks": {str(k)[:40]: _int(v) for k, v in (rc.get("marks") or {}).items()} if isinstance(rc.get("marks"), dict) else {},
                "redos": _int(rc.get("redos")), "seed": _text(rc.get("seed"), 30),
                "their_runs": len(theirs), "their_flagged": sum(1 for x in theirs if s.total.get(x["id"], 0) >= LINE and self.state(x) == ""),
                "rules": RULES}
