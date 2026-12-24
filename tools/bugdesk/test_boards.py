"""Rogue Desk's Boards tab, on a desk of its own (the Interactive Leaderboard workshop, 2026-12-19).

A pretend season-desk service (runs_page, the review list and its buttons, Fine and Hold for a look) and a pretend public
REST (the runs on the boards, the players) run in this process; a second desk on a free port reads them. Made-up runs give
each sign once: points a kill and kills a minute far over the other players' on a map, a boss over the ceiling (and a
Nightmare's under its own), untouched fights, a jump over a player's own best, the daily's gap and a board's gap. The test
checks the sums and their words, the boards as the game ranks them (each player's best, every run, held and hidden runs
greyed or left out, the filters, the daily's days), the suspicious list (held runs, reports, over the line, called fine,
under the line), a run's and a player's page, the buttons' routes and what they change at once, the public boards when
runs_page is not deployed (or the service is down), a read of what is new after a full one, and the page's wiring. The real
desk, the service and the repo are not touched.

    python tools/bugdesk/test_boards.py          prints each check; exit 0 when all pass
"""
from __future__ import annotations

import contextlib
import datetime as dt
import json
import shutil
import socket
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
TMP = Path(tempfile.mkdtemp(prefix="rm-boards-test-"))
sys.path.insert(0, str(HERE))
import boards  # noqa: E402
import bugdesk  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


# ---- the made-up runs
def uid(n: int) -> str:
    return f"4f1c2a7e-0000-4000-8000-{n:012d}"


HONEST = [uid(i) for i in range(1, 7)]
VEX, HELD, BLOCKED = uid(7), uid(8), uid(9)
NAMES = {**{p: f"Honest{i + 1}" for i, p in enumerate(HONEST)}, VEX: "Vex", HELD: "Held Hank", BLOCKED: "Blocked Bo"}
RUNS: list[dict] = []
NEXT = [1000]


def arena(n, map_="Village", kills=30, score=30000, seconds=90.0, hits=3, boss=False, cleared=True, **more):
    return {"n": n, "map": map_, "boss": boss, "seconds": seconds, "kills": kills, "hits": hits, "score": score, "cleared": cleared, **more}


def add_run(player, arenas, board="runs", length="short", players=1, asc=0, day=None, created="2026-12-15T10:00:00+00:00", version="0.3.9g",
            character="chris", review=None, hidden=False, why=None, endless=False, run=None, pair=None, em=None, online=False, coop=None):
    NEXT[0] += 1
    rid = NEXT[0]
    total = sum(a["score"] for a in arenas)
    receipt = {"run": f"run_{rid - 1000:04d}", "board": board, "day": day or "", "length": "endless" if endless else length, "players": players,
               "online": False, "endless": endless, "character": character, "skin": f"{character}_bsaa", "perks": ["field_medic"], "arenas": arenas,
               "total": total, "arenas_cleared": sum(1 for a in arenas if a["cleared"]), "arena_count": len(arenas) + 1,
               "seconds": sum(a["seconds"] for a in arenas), "kills": sum(a["kills"] for a in arenas), "completed": False, "end_reason": "died",
               "version": version, "ascension": asc, "seed": "7"}
    if pair is not None:  # an online run: the same run id on both players' records
        receipt.update(run=run, online=True, pair=pair)
    if em is not None:  # Enhanced Movement in the game (the boards' WITH EM side, 2026-12-24)
        receipt["enhanced_movement"] = em
    if online:  # an online record from before the pair (no "pair")
        receipt["online"] = True
    if coop:  # DAILY FOR TWO's day (the Online leaderboards workshop, 2026-12-24)
        receipt["coop_day"] = coop
    RUNS.append({"id": rid, "run_id": receipt["run"], "player_id": player, "board": board, "day": day, "total": total,
                 "ranked": round(total * (1 + 0.1 * asc)), "ascension": asc, "version": version, "created_at": created,
                 "hidden": hidden or review in ("held", "hidden"), "review": review, "review_why": why, "reviewed_at": None, "receipt": receipt})
    return rid


# Six honest players, two short runs each: four fights on the Village (30 kills, 960 to 1,010 a kill, 20 a minute) and a boss.
for i, p in enumerate(HONEST):
    for k in range(2):
        add_run(p, [arena(j + 1, score=30 * (950 + 10 * (i + 1))) for j in range(4)] + [arena(5, "Mining Area", kills=1, score=9000, seconds=80, hits=1, boss=True)],
                created=f"2026-12-1{k + 1}T1{i}:00:00+00:00", character="sheva" if i % 2 else "chris")
# Vex: one arena at 2,000 a kill and 60 a minute; another run over the boss ceiling, called fine already.
VEX_RUN = add_run(VEX, [arena(1, score=60000, seconds=30.0)] + [arena(j + 2, score=30000) for j in range(3)] + [arena(5, "Mining Area", kills=1, score=9000, seconds=80, hits=1, boss=True)],
                  created="2026-12-16T09:00:00+00:00", em=True)
VEX_FINE = add_run(VEX, [arena(1, "Mining Area", kills=1, score=16000, seconds=90, hits=0, boss=True)], length="long", review="fine", created="2026-12-16T10:00:00+00:00")
# Honest1: a boss at 20,000 (over 14,125). Honest2: a Nightmare's boss at 20,000, marked (its ceiling is 34,250).
CEIL_RUN = add_run(HONEST[0], [arena(1, "Mining Area", kills=1, score=20000, seconds=90, hits=0, boss=True)], length="long", created="2026-12-16T11:00:00+00:00")
NM_RUN = add_run(HONEST[1], [arena(1, "Mining Area", kills=2, score=20000, seconds=90, hits=0, boss=True, nightmare=True)], length="long", created="2026-12-16T12:00:00+00:00")
# Honest3: ten small fights on the Ruins, nine untouched.
UNT_RUN = add_run(HONEST[2], [arena(j + 1, "Ruins", kills=6, score=3000, seconds=60, hits=0 if j else 2) for j in range(10)], length="marathon", created="2026-12-16T13:00:00+00:00")
# Honest4: six long runs of 10,000 each, then one of 40,000.
for k in range(6):
    add_run(HONEST[3], [arena(1, "Docks", kills=10, score=10000)], length="long", created=f"2026-12-14T0{k}:00:00+00:00")
JUMP_RUN = add_run(HONEST[3], [arena(1, "Docks", kills=10, score=40000)], length="long", created="2026-12-14T08:00:00+00:00")
# The daily of 2026-12-18: six players, Honest5 at 2.5x the second.
for i, p in enumerate(HONEST):
    add_run(p, [arena(1, "Docks", kills=10, score=25000 if i == 4 else 10000 - i)], board="daily", day="2026-12-18", length="", created=f"2026-12-18T0{i}:00:00+00:00")
DAILY_TOP = next(r["id"] for r in RUNS if r["board"] == "daily" and r["player_id"] == HONEST[4])
# Style: five players, Honest6 at twice the second.
for i, p in enumerate(HONEST[1:]):
    add_run(p, [arena(1, "Ship Deck", kills=10, score=2000 if p == HONEST[5] else 1000 + i)], board="style", length="", created=f"2026-12-13T0{i}:00:00+00:00")
GAP_TOP = next(r["id"] for r in RUNS if r["board"] == "style" and r["player_id"] == HONEST[5])
# Held Hank: a short run held for a look (over the ceiling). Blocked Bo: a hidden run, and blocked.
HELD_RUN = add_run(HELD, [arena(1, "Village", kills=30, score=100000, seconds=90)], review="held", why="arena 1: 3,333 points a kill, the most is 3,000",
                   created="2026-12-17T09:00:00+00:00")
BO_RUN = add_run(BLOCKED, [arena(1, "Village", kills=30, score=50000)], review="hidden", why="taken off after a look at the run", created="2026-12-17T10:00:00+00:00")
# A co-op run and an endless one, for the tabs.
COOP_RUN = add_run(HONEST[0], [arena(1, "Village", kills=12, score=12000)], players=2, length="long", created="2026-12-12T10:00:00+00:00")
END_RUN = add_run(HONEST[1], [arena(1, "Village", kills=12, score=12000), arena(2, "Village", kills=12, score=11000)], endless=True, created="2026-12-12T11:00:00+00:00")
PLAYERS = {p: {"id": p, "name": NAMES[p], "tag": f"RM-{i:05d}" if i < 3 else None, "blocked": p == BLOCKED, "verified": i % 2 == 0}
           for i, p in enumerate(list(NAMES))}

# The endless board: by points, not arenas (Honest3 cleared less and scored more), and one place a person: Honest2 again under
# a second id (a reinstall: the same name), with a run below their best and a hidden one above it. The service says who is who.
AGAIN = uid(10)
NAMES[AGAIN] = "Honest2"
PLAYERS[AGAIN] = {"id": AGAIN, "name": "Honest2", "tag": None, "blocked": False, "verified": False}
for p in PLAYERS.values():
    p["person"] = None if p["blocked"] else HONEST[1] if p["id"] == AGAIN else p["id"]
END_TOP = add_run(HONEST[2], [arena(1, "Rooftops", kills=20, score=26000)], endless=True, created="2026-12-12T12:00:00+00:00")
END_AGAIN = add_run(AGAIN, [arena(j + 1, "Rooftops", kills=6, score=5000) for j in range(3)], endless=True, created="2026-12-12T13:00:00+00:00")
END_HID = add_run(AGAIN, [arena(1, "Rooftops", kills=10, score=24000)], endless=True, review="hidden", created="2026-12-12T14:00:00+00:00")
add_run(HONEST[1], [arena(1, "Rooftops", kills=2, score=1000)], endless=True, review="hidden", created="2026-12-12T15:00:00+00:00")
# Online runs: each player's own record under the run's id. Honest2 and Honest3's pair is one row, the host's; Honest5's partner
# never sent theirs, so that run shows alone (the Online leaderboards workshop, 2026-12-24: at once, not when it pairs).
PAIR_RUN = add_run(HONEST[1], [arena(1, "Rooftops", kills=20, score=18000)], players=2, run="online_5", pair={"host": True, "partner": HONEST[2]}, created="2026-12-12T16:00:00+00:00")
PAIR_GUEST = add_run(HONEST[2], [arena(1, "Rooftops", kills=20, score=18000)], players=2, run="online_5", pair={"host": False, "partner": ""}, created="2026-12-12T16:00:05+00:00",
                     em=True)  # the guest's game had Enhanced Movement: the pair is WITH EM
PAIR_ALONE = add_run(HONEST[4], [arena(1, "Rooftops", kills=20, score=19000)], players=2, run="online_6", pair={"host": True, "partner": ""}, created="2026-12-12T17:00:00+00:00")


# The Online leaderboards workshop (2026-12-24, board_view5): ONLINE and SPLIT SCREEN apart, a record whose partner's has not
# come shown alone, one row a run, a run with a record off the boards left off, one player in both seats, DAILY FOR TWO. Each
# arena 10 kills and the totals close together: no sign of the sum moves.
def new_player(n: int, name: str, person: str | None = None) -> str:
    pid = uid(n)
    NAMES[pid] = name
    PLAYERS[pid] = {"id": pid, "name": name, "tag": None, "blocked": False, "verified": False, "person": person or pid}
    return pid


def online(player, total, run, created, host, partner="", **more):
    return add_run(player, [arena(1, "Docks", kills=10, score=total)], players=2, run=run, pair={"host": host, "partner": partner}, created=created, **more)


LENA, DANA, ELI, FAY, GIL = new_player(11, "Lena"), new_player(12, "Dana"), new_player(13, "Eli"), new_player(14, "Fay"), new_player(15, "Gil")
HAL, IVY, JO, OSO, PC = new_player(16, "Hal"), new_player(17, "Ivy"), new_player(18, "Jo"), new_player(19, "Oso"), new_player(20, "Two Ids")
DECK = new_player(21, "Two Ids", person=PC)  # the same Steam account on the Deck: one person
KAI, MO, NED, PIA, REX, QUIN = (new_player(22 + i, n) for i, n in enumerate(("Kai", "Mo", "Ned", "Pia", "Rex", "Quin")))
NOBODY = uid(99)  # a player the desk never heard of
DAY0 = dt.datetime.now(dt.timezone.utc).date()
DAY0, DAY1 = DAY0.isoformat(), (DAY0 - dt.timedelta(days=1)).isoformat()
# Lena's record names Honest6, whose own record comes later in the test: alone at once, Honest6 named.
LENA_RUN = online(LENA, 15000, "online_7", "2026-12-13T09:00:00+00:00", True, HONEST[5], length="long")
# Two records of one run that do not pair (the guest's names someone else): one row, the host's though it came later.
ELI_RUN = online(ELI, 14000, "online_8", "2026-12-13T10:00:00+00:00", False, NOBODY, length="long")
DANA_RUN = online(DANA, 14000, "online_8", "2026-12-13T11:00:00+00:00", True, length="long")
# Two guests' records and no host's: one row, the first to come.
FAY_RUN = online(FAY, 13000, "online_9", "2026-12-13T12:00:00+00:00", False, length="marathon")
GIL_RUN = online(GIL, 13000, "online_9", "2026-12-13T12:00:05+00:00", False, length="marathon")
# Runs one of whose records is off the boards (Ivy's hidden; Blocked Bo blocked): the other record stays off too.
HAL_RUN = online(HAL, 25000, "online_10", "2026-12-13T13:00:00+00:00", True, IVY)
IVY_RUN = online(IVY, 25000, "online_10", "2026-12-13T13:00:05+00:00", False, HAL, review="hidden", why="taken off after a look")
JO_RUN = online(JO, 24000, "online_11", "2026-12-13T14:00:00+00:00", True, BLOCKED)
BO_ONLINE = online(BLOCKED, 24000, "online_11", "2026-12-13T14:00:05+00:00", False, JO)
# One player in both seats: a record naming its own player; two ids of one person, one in each seat.
OSO_RUN = online(OSO, 16000, "online_12", "2026-12-13T15:00:00+00:00", True, OSO)
PC_RUN = online(PC, 17000, "online_13", "2026-12-13T16:00:00+00:00", True, DECK, length="long")
DECK_RUN = online(DECK, 17000, "online_13", "2026-12-13T16:00:05+00:00", False, PC, length="long")
# An endless online run, an online record from before the pair, and a second split-screen run (for the length filter).
KAI_END = online(KAI, 12000, "online_14", "2026-12-13T17:00:00+00:00", True, endless=True)
REX_RUN = add_run(REX, [arena(1, "Docks", kills=10, score=10000)], players=2, online=True, created="2026-12-13T18:00:00+00:00")
KAI_SPLIT = add_run(KAI, [arena(1, "Docks", kills=10, score=9500)], players=2, created="2026-12-13T19:00:00+00:00")
# DAILY FOR TWO: today's pair and a host alone, and yesterday's.
MO_RUN = online(MO, 11000, "online_15", f"{DAY0}T00:10:00+00:00", True, NED, coop=DAY0)
NED_RUN = online(NED, 11000, "online_15", f"{DAY0}T00:10:05+00:00", False, MO, coop=DAY0)
PIA_RUN = online(PIA, 10500, "online_16", f"{DAY0}T00:20:00+00:00", True, coop=DAY0)
QUIN_RUN = online(QUIN, 9000, "online_17", f"{DAY1}T00:30:00+00:00", True, coop=DAY1)

# ---- the pretend service and public REST
PUBLISHABLE, KEY = "sb_publishable_pretend", "desk-key-right-0123456789abcdef0123456789"
SVC = free_port()
SVC_BASE = f"http://127.0.0.1:{SVC}"
MODE = {"runs_page": "on", "rest": "on"}  # runs_page: on, missing (400 no such action), down (500); rest: on, down
CALLS: list[dict] = []
REPORTS = [{"id": 5, "run": None, "reason": "reported from the game", "reporter": "Honest1", "created_at": "2026-12-17T11:00:00+00:00"}]


def review_row(r: dict) -> dict:
    p = PLAYERS[r["player_id"]]
    return {"id": r["id"], "run_id": r["run_id"], "board": r["board"], "day": r["day"], "total": r["total"], "created_at": r["created_at"],
            "hidden": r["hidden"], "review": r["review"], "why": r["review_why"], "reviewed_at": r["reviewed_at"], "player": r["player_id"],
            "name": p["name"], "tag": p["tag"], "blocked": p["blocked"]}


class Service(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code: int, body) -> None:
        raw = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):  # noqa: N802  the public REST
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        CALLS.append({"rest": u.path, "q": q, "apikey": self.headers.get("apikey")})
        if MODE["rest"] != "on":
            return self.send(503, {"message": "down"})
        if self.headers.get("apikey") != PUBLISHABLE:
            return self.send(401, {"message": "no key"})
        if u.path == "/rest/v1/runs":
            after = int(q["id"][0].split(".")[1])
            limit = int(q["limit"][0])
            rows = [{k: v for k, v in r.items() if k not in ("hidden",)} for r in RUNS if not r["hidden"] and r["id"] > after
                    and not PLAYERS[r["player_id"]]["blocked"]][:limit]
            return self.send(200, rows)
        if u.path == "/rest/v1/players":
            return self.send(200, [{"id": p["id"], "name": p["name"], "verified": p["verified"]} for p in PLAYERS.values() if not p["blocked"]])
        return self.send(404, {"message": "no such table"})

    def do_POST(self):  # noqa: N802  the season-desk function
        n = int(self.headers.get("Content-Length") or 0)
        b = json.loads(self.rfile.read(n) or b"{}")
        a = b.get("action")
        CALLS.append({"action": a, "body": b})
        if self.headers.get("x-desk-key") != KEY:
            return self.send(401, {"ok": False})
        if a in ("queue", "payments", "supporters"):
            return self.send(200, {"rows": []})
        if a == "review_list":
            held = [review_row(r) for r in RUNS if r["review"] == "held"]
            recent = [review_row(r) for r in RUNS if r["review"] in ("hidden", "approved", "fine") and r["reviewed_at"]]
            reports = [{**rep, "run": review_row(next(r for r in RUNS if r["id"] == rep["run"]))} for rep in REPORTS if rep["run"]]
            return self.send(200, {"held": held, "reports": reports, "recent": recent})
        if a == "runs_page":
            if MODE["runs_page"] == "missing":
                return self.send(400, {"ok": False, "reason": "no such action"})
            if MODE["runs_page"] == "down":
                return self.send(500, {"ok": False, "reason": "boom"})
            rows = [r for r in RUNS if r["id"] > int(b.get("after") or 0)][: int(b.get("limit") or 1000)]
            return self.send(200, {"rows": rows, "players": [PLAYERS[p] for p in {r["player_id"] for r in rows}],
                                   "seasons": [{"id": 1, "name": "Winter", "year": 2026, "starts_at": "2026-12-01T00:00:00+00:00", "ends_at": "2027-03-01T00:00:00+00:00"}],
                                   "more": len(rows) == int(b.get("limit") or 1000)})
        r = next((x for x in RUNS if x["id"] == b.get("id")), None)
        now = "2026-12-19T12:00:00+00:00"
        if a == "review_fine":
            if not r:
                return self.send(404, {"ok": False, "reason": "no such run"})
            if r["hidden"]:
                return self.send(409, {"ok": False, "reason": "held or hidden: approve it"})
            r.update(review="fine", reviewed_at=now)
            return self.send(200, {"id": r["id"], "review": "fine"})
        if a == "review_hold":
            if not r:
                return self.send(404, {"ok": False, "reason": "no such run"})
            if r["hidden"]:
                return self.send(409, {"ok": False, "reason": "off the boards already"})
            r.update(review="held", hidden=True, review_why=b.get("why") or "held for a look at the run", reviewed_at=now)
            return self.send(200, {"id": r["id"], "review": "held", "taken": 4200})
        if a in ("review_approve", "review_hide"):
            if not r:
                return self.send(404, {"ok": False, "reason": "no such run"})
            r.update(review="approved" if a == "review_approve" else "hidden", hidden=a == "review_hide", reviewed_at=now)
            return self.send(200, {"id": r["id"], "review": r["review"], "bounty": 0, "taken": 0})
        if a in ("review_block", "review_unblock"):
            p = PLAYERS.get(b.get("player"))
            if not p:
                return self.send(404, {"ok": False, "reason": "no such player"})
            p["blocked"] = a == "review_block"
            return self.send(200, {"player": p["id"], "blocked": p["blocked"], "hidden": 0, "taken": 0})
        return self.send(400, {"ok": False, "reason": "no such action"})


threading.Thread(target=ThreadingHTTPServer(("127.0.0.1", SVC), Service).serve_forever, daemon=True).start()

BOT = TMP / "bot"
BOT.mkdir()
(BOT / "rm_tester_logs_key.txt").write_text(KEY, encoding="utf-8")
(TMP / "leaderboard.h").write_text(f'inline constexpr const char* kHost = "example.invalid";\n'
                                   f'inline constexpr const char* kPublishableKey = "{PUBLISHABLE}";\n', encoding="utf-8")
bugdesk.TESTER_KEY_FILE = BOT / "rm_tester_logs_key.txt"
bugdesk.LEADERBOARD_H = TMP / "leaderboard.h"
bugdesk.SEASON_API = f"{SVC_BASE}/functions/v1/season-desk"
bugdesk.BOARDS_REST = f"{SVC_BASE}/rest/v1/"
bugdesk.SEASON_CACHE = 0
bugdesk.CHATS_DIR = TMP / "chats"
bugdesk.albums_start = lambda: None
boards.CACHE = 0  # every view reads what is new

PORT = free_port()
threading.Thread(target=bugdesk.serve, args=(None, PORT, False), daemon=True).start()
BASE = f"http://127.0.0.1:{PORT}"
for _ in range(100):
    try:
        urllib.request.urlopen(BASE + "/", timeout=2)
        break
    except (urllib.error.URLError, OSError):
        time.sleep(0.1)


def call(path: str, body=None) -> tuple[int, dict]:
    data = json.dumps(body).encode() if body is not None else None
    h = {"X-Bugdesk": "1", "Content-Type": "application/json"} if data is not None else {}
    req = urllib.request.Request(BASE + path, data=data, headers=h, method="POST" if data is not None else "GET")
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        raw = e.read()
        with contextlib.suppress(ValueError):
            return e.code, json.loads(raw or b"{}")
        return e.code, {"raw": raw.decode("utf-8", "replace")}


def parts_of(view_rows, rid):
    r = next((x for x in view_rows if x["id"] == rid), None)
    return {p["kind"]: p for p in (r or {}).get("parts", [])}, r


try:
    # -- the sums (runs_page deployed: every run, records in)
    code, sv = call("/api/boards/suspicious?every=1&refresh=1")
    check(code == 200 and sv["source"] == "service" and sv["problem"] is None, "the runs come from runs_page")
    check(sv["runs"] == len(RUNS), f"every run read, held and hidden ones too ({sv['runs']} of {len(RUNS)})")
    vex, vrow = parts_of(sv["over"], VEX_RUN)
    check(vrow is not None and vrow["sus"] == 100 and set(vex) == {"pack", "speed"}, "Vex's run: points a kill and kills a minute, 100")
    check(vex.get("pack", {}).get("pts") == 60 and "60,000 ÷ 30 kills = 2,000" in vex.get("pack", {}).get("calc", "")
          and "the other players' top 1% there at A0" in vex["pack"]["calc"], "points a kill: +60, its arithmetic written out")
    check(vex.get("speed", {}).get("pts") == 40 and "30 kills in 30 s" in vex.get("speed", {}).get("calc", ""), "kills a minute: +40 (capped), written out")
    ceil, crow = parts_of(sv["over"], CEIL_RUN)
    check(crow is not None and ceil.get("ceiling", {}).get("pts") == 100 and "the most a boss clear gives is 14,125" in ceil["ceiling"]["calc"],
          "a boss at 20,000: over the ceiling, +100")
    check(all(r["id"] != NM_RUN for r in sv["over"] + sv["under"]), "a Nightmare's boss at 20,000, marked: under its own ceiling, no sign")
    daily, drow = parts_of(sv["over"], DAILY_TOP)
    check(drow is not None and daily.get("daily", {}).get("pts") == 50 and "(Honest1)" in daily["daily"]["calc"]
          and "2.50× the next best" in daily["daily"]["text"], "the daily's gap: +50, the second named")
    jump, jrow = parts_of(sv["under"], JUMP_RUN)
    check(jrow is not None and jump.get("jump", {}).get("pts") == 30 and "4.0× their best before it" in jump["jump"]["text"], "own jump: +30, under the line")
    unt, urow = parts_of(sv["under"], UNT_RUN)
    check(urow is not None and unt.get("untouched", {}).get("pts") == 20 and unt["untouched"]["text"] == "Untouched in 9 of 10 fights",
          "untouched in 9 of 10 fights: +20")
    gap, grow = parts_of(sv["under"], GAP_TOP)
    check(grow is not None and gap.get("gap", {}).get("pts") == 40 and "2.0× the board's second" in gap["gap"]["text"], "the board's gap: +40")
    check([r["id"] for r in sv["over"]] == sorted([r["id"] for r in sv["over"]], key=lambda i: -next(x["sus"] for x in sv["over"] if x["id"] == i)),
          "over the line: sorted by the sum")
    check(any(r["id"] == VEX_FINE and r["state"] == "fine" for r in sv["quiet"]) and all(r["id"] != VEX_FINE for r in sv["over"]),
          "a run called fine: quiet, not over the line")
    check([h["id"] for h in sv["held"]] == [HELD_RUN] and sv["held"][0]["sums"]["sus"] >= 100, "the held run, with its sum")
    check(sv["counts"] == {"held": 1, "reports": 0, "over": 3} and sv["waiting"] == 4, "the badge: 1 held + 3 over the line")
    check(len(sv["rules"]) == 7 and any("50 or more" in x for x in sv["rules"]), "the sum's rules in words")
    code, sv0 = call("/api/boards/suspicious")
    check(sv0["under"] == [], "under the line only with the switch")

    # -- the boards
    code, b = call("/api/boards?tab=short")
    TAB_IDS = ["daily", "online", "coop_daily", "short", "long", "marathon", "endless", "split", "style"]
    check([t["id"] for t in b["tabs"]] == TAB_IDS
          and [t["title"] for t in b["tabs"]] == ["DAILY", "ONLINE", "DAILY FOR TWO", "SHORT", "LONG", "MARATHON", "ENDLESS", "SPLIT SCREEN", "STYLE"],
          "the game's tabs, from configs/economy.json: ONLINE second, DAILY FOR TWO, SPLIT SCREEN where CO-OP was")
    no_economy = boards.Boards(None, None, None, TMP / "no-economy.json")
    check([t["id"] for t in no_economy.tabs()] == TAB_IDS and [c["id"] for c in no_economy.length_chips()] == ["", "short", "long", "marathon", "endless"],
          "the same tabs and lengths when configs/economy.json cannot be read")
    names = [r["name"] for r in b["rows"]]
    check(b["rows"][0]["name"] == "Vex" and b["rows"][0]["place"] == 1 and b["entries"] == 7, "the short board: Vex first, seven players")
    check(names.count("Honest6") == 1, "each player's best only")
    held = next((r for r in b["rows"] if r["id"] == HELD_RUN), None)
    check(held is not None and held["place"] is None and held["state"] == "held", "the held run greyed in its place, no number")
    bo = next((r for r in b["rows"] if r["id"] == BO_RUN), None)
    check(bo is not None and bo["state"] == "hidden" and bo["blocked"], "a blocked player's hidden run greyed too")
    check([r["place"] for r in b["rows"] if r["place"]] == list(range(1, 8)), "the places count only the runs on the boards")
    code, b2 = call("/api/boards?tab=short&greyed=0")
    check(all(r["place"] for r in b2["rows"]) and len(b2["rows"]) == 7, "the switch takes the held and hidden runs off")
    code, b3 = call("/api/boards?tab=short&every=1&greyed=0")
    check(b3["entries"] == 13 and [r["name"] for r in b3["rows"]].count("Honest6") == 2, "every run: both of Honest6's")
    code, b4 = call("/api/boards?tab=short&character=sheva&greyed=0")
    check({r["character"] for r in b4["rows"]} == {"sheva"} and b4["entries"] == 3 and b4["characters"] == ["chris", "sheva"], "the character filter")
    code, b5 = call("/api/boards?tab=short&version=0.3.9b")
    check(b5["entries"] == 0 and b5["versions"] == ["0.3.9g"], "the version filter")
    code, b6 = call("/api/boards?tab=daily")
    check(b6["period"] == "day" and b6["days"] == ["2026-12-18"] and b6["entries"] == 0, "the daily: today's (nobody yet), the days that have runs")
    code, b7 = call("/api/boards?tab=daily&day=2026-12-18")
    check(b7["entries"] == 6 and b7["rows"][0]["id"] == DAILY_TOP, "the daily of 2026-12-18: six, its top first")
    code, b8 = call("/api/boards?tab=endless")
    check([(r["place"], r["id"]) for r in b8["rows"]] == [(1, END_TOP), (None, END_HID), (2, END_RUN)] and b8["entries"] == 2,
          "the endless board: by points, not arenas; one place a person, their best under both their ids, and what is hidden above it")
    code, b8e = call("/api/boards?tab=endless&every=1&greyed=0")
    check([r["id"] for r in b8e["rows"]] == [END_TOP, END_RUN, END_AGAIN], "every run is still there with the switch")
    code, ev = call(f"/api/boards/run?id={END_AGAIN}")
    check(ev["place"] is None and ev["best_place"] == 2 and ev["best_id"] == END_RUN, "the second id's run: their best's place, under the first")
    code, ap = call(f"/api/boards/player?id={AGAIN}")
    check([(x["tab"], x["place"]) for x in ap["places"]] == [("endless", 2)], "the second id's page: the person's place")
    code, b9 = call("/api/boards?tab=coop")
    check(b9["tab"] == "split" and [(r["place"], r["id"], r["online"], r["pair_state"]) for r in b9["rows"]]
          == [(1, COOP_RUN, False, None), (2, KAI_SPLIT, False, None)] and b9["entries"] == 2,
          "CO-OP's id opens SPLIT SCREEN: the two-player runs that were not online")
    code, gv = call(f"/api/boards/run?id={PAIR_GUEST}")
    check(gv["place"] is None and gv["best_place"] == 1 and gv["best_id"] == PAIR_RUN, "the guest's own record: the pair's place")
    code, b9e = call("/api/boards?tab=split&every=1")
    check({r["id"] for r in b9e["rows"]} == {COOP_RUN, KAI_SPLIT}, "every split-screen run with the switch")
    code, b9o = call("/api/boards?tab=online&every=1&greyed=0")
    check({PAIR_RUN, PAIR_GUEST, PAIR_ALONE, ELI_RUN, GIL_RUN, DECK_RUN} <= {r["id"] for r in b9o["rows"]}, "every online record with the switch, a pair's guest's too")
    # WITH EM / WITHOUT EM (2026-12-24): each side its own places; a pair on WITH EM when either record says so.
    code, e1 = call("/api/boards?tab=short&em=with&greyed=0")
    check([(r["place"], r["id"], r["em"]) for r in e1["rows"]] == [(1, VEX_RUN, True)] and e1["entries"] == 1 and e1["em"] == "with",
          "WITH EM: Vex's run alone, first")
    code, e2 = call("/api/boards?tab=short&em=without&greyed=0")
    check(e2["entries"] == 6 and all(r["id"] != VEX_RUN and not r["em"] for r in e2["rows"]) and [r["place"] for r in e2["rows"]] == list(range(1, 7)),
          "WITHOUT EM: the six others, their own places")
    code, e3 = call("/api/boards?tab=short&em=nope&greyed=0")
    check(e3["entries"] == 7 and e3["em"] == "", "anything else: every run")
    code, e4 = call("/api/boards?tab=online&em=with")
    check([(r["place"], r["id"], r["em"]) for r in e4["rows"]] == [(1, PAIR_RUN, True)] and e4["entries"] == 1,
          "the pair whose guest had Enhanced Movement: WITH EM, tagged so")
    code, e5 = call("/api/boards?tab=split&em=without")
    check([(r["place"], r["id"]) for r in e5["rows"]] == [(1, COOP_RUN), (2, KAI_SPLIT)] and e5["entries"] == 2, "WITHOUT EM's split-screen board")
    code, pv = call(f"/api/boards/run?id={PAIR_RUN}")
    check(pv["place"] == 1 and pv["em"] is False, "the host's own record says no: its place is still the pair's, on WITH EM")

    # -- ONLINE, SPLIT SCREEN and DAILY FOR TWO (the Online leaderboards workshop, 2026-12-24; board_view5)
    code, ob = call("/api/boards?tab=online&greyed=0")
    orow = {r["id"]: r for r in ob["rows"]}
    print("     ONLINE:", [(r["place"], r["name"], r.get("partner_name"), r["pair_state"], r["total"]) for r in ob["rows"]])
    code, sb = call("/api/boards?tab=split&greyed=0")
    check(ob["tab"] == "online" and all(r["online"] for r in ob["rows"]) and orow.get(REX_RUN, {}).get("pair_state", "x") is None
          and not {COOP_RUN, KAI_SPLIT} & set(orow) and {r["id"] for r in sb["rows"]} == {COOP_RUN, KAI_SPLIT}
          and not any(r["online"] for r in sb["rows"]), "ONLINE has the online records (one from before the pair too), SPLIT SCREEN the rest")
    check([r["place"] for r in ob["rows"]] == list(range(1, 13)) and ob["entries"] == 12, "ONLINE: twelve rows, places in order")
    check(orow.get(PAIR_ALONE, {}).get("pair_state") == "lone" and orow[PAIR_ALONE]["place"] == 1 and "partner" not in orow[PAIR_ALONE],
          "a record whose partner's never came shows at once, alone (it names no one)")
    lena = orow.get(LENA_RUN, {})
    check((lena.get("pair_state"), lena.get("partner"), lena.get("partner_name"), lena.get("place")) == ("lone", HONEST[5], "Honest6", 5),
          "a lone record names its partner when the desk knows them")
    check(DANA_RUN in orow and ELI_RUN not in orow and orow[DANA_RUN]["pair_state"] == "lone" and "partner" not in orow[DANA_RUN],
          "two records of one run that do not pair: one row, the host's (the guest's came first, naming someone else)")
    check(FAY_RUN in orow and GIL_RUN not in orow, "two guests' records and no host's: one row, the first to come")
    check(not {HAL_RUN, IVY_RUN, JO_RUN, BO_ONLINE} & set(orow), "a run one of whose records is hidden, or whose player is blocked, stays off")
    code, obg = call("/api/boards?tab=online")
    check(any(r["id"] == IVY_RUN and r["place"] is None for r in obg["rows"]) and all(r["id"] != HAL_RUN for r in obg["rows"]),
          "greyed: the hidden record in its place, its partner's not a row")
    oso, two = orow.get(OSO_RUN, {}), orow.get(PC_RUN, {})
    check((oso.get("pair_state"), oso.get("name"), oso.get("partner"), oso.get("partner_name")) == ("both", "Oso", None, None),
          "one player in both seats (the record names its own player): one row, BOTH SEATS, no partner")
    check((two.get("pair_state"), two.get("name"), two.get("partner"), two.get("partner_name"), two.get("place")) == ("both", "Two Ids", None, None, 3)
          and DECK_RUN not in orow and [r["name"] for r in ob["rows"]].count("Two Ids") == 1,
          "two ids of one person, one in each seat: one row, the name once, BOTH SEATS")
    # The partner a lone record names is not credited with it (a record could name anyone; the second read, 2026-12-25); a lone
    # record naming another id of its own person is both seats.
    B = bugdesk.BOARDS
    lone_info = {"guest": None, "partner": HONEST[5], "state": "lone", "em": False}
    check(B.people(B.runs[LENA_RUN], lone_info) == {B.person(LENA)}
          and not B.theirs({"player": LENA, "partner": HONEST[5], "pair_state": "lone"}, HONEST[5])
          and B.theirs({"player": LENA, "partner": HONEST[5], "pair_state": "pair"}, HONEST[5]),
          "a lone record is its own player's: the partner it names is not credited")
    solo_pc = {**B.runs[PC_RUN], "id": -1, "run_id": "online_pc_alone"}
    check(B.online_rows([solo_pc], set()).get(-1, {}).get("state") == "both", "a lone record naming another id of its person: both seats")
    code, dv = call(f"/api/boards/run?id={DECK_RUN}")
    check(dv["tab"] == "online" and dv["place"] is None and dv["best_id"] == PC_RUN, "the Deck id's record: its person's row")
    # The length filter (the game's RT), on ONLINE and SPLIT SCREEN only.
    check(ob["length"] == "" and [(c["id"], c["title"]) for c in ob["lengths"]]
          == [("", "ALL LENGTHS"), ("short", "SHORT"), ("long", "LONG"), ("marathon", "MARATHON"), ("endless", "ENDLESS")],
          "ONLINE's lengths: ALL LENGTHS first, then each length and ENDLESS")
    code, l1 = call("/api/boards?tab=online:long&greyed=0")
    check((l1["tab"], l1["length"]) == ("online", "long") and [(r["place"], r["id"]) for r in l1["rows"]] == [(1, PC_RUN), (2, LENA_RUN), (3, DANA_RUN)],
          "ONLINE, LONG: the long runs, their own places")
    code, l2 = call("/api/boards?tab=online:endless&greyed=0")
    code, l3 = call("/api/boards?tab=online:short&greyed=0")
    check([r["id"] for r in l2["rows"]] == [KAI_END] and KAI_END not in {r["id"] for r in l3["rows"]} and len(l3["rows"]) == 7,
          "ENDLESS: the endless run alone; SHORT: not it")
    check([r["id"] for r in bugdesk.BOARDS.board_view("split", length="long", greyed=False)["rows"]] == [COOP_RUN]
          and [r["id"] for r in call("/api/boards?tab=split:short&greyed=0")[1]["rows"]] == [KAI_SPLIT], "SPLIT SCREEN's lengths")
    code, l4 = call("/api/boards?tab=online:nope&greyed=0")
    code, l5 = call("/api/boards?tab=short:long")
    check(l4["length"] == "" and l4["entries"] == 12 and l5["length"] == "" and l5["lengths"] == [] and l5["entries"] == 7,
          "an unknown length: ALL LENGTHS; a solo tab has no length filter")
    # DAILY FOR TWO: the day's co-op daily runs (on ONLINE too, as the server's).
    code, c1 = call("/api/boards?tab=coop_daily&greyed=0")
    check((c1["period"], c1["day"], c1["days"]) == ("day", DAY0, [DAY0, DAY1])
          and [(r["place"], r["id"], r.get("partner_name"), r["pair_state"]) for r in c1["rows"]] == [(1, MO_RUN, "Ned", "pair"), (2, PIA_RUN, None, "lone")],
          "DAILY FOR TWO: today's, a pair and a lone record")
    code, c2 = call(f"/api/boards?tab=coop_daily&day={DAY1}&greyed=0")
    check([r["id"] for r in c2["rows"]] == [QUIN_RUN] and {MO_RUN, PIA_RUN, QUIN_RUN} <= set(orow), "DAILY FOR TWO yesterday; every co-op daily on ONLINE")
    code, mv = call(f"/api/boards/run?id={MO_RUN}")
    code, nv = call(f"/api/boards/run?id={NED_RUN}")
    check((mv["tab"], mv["tab_title"], mv["place"]) == ("coop_daily", "DAILY FOR TWO", 1) and (nv["place"], nv["best_id"]) == (None, MO_RUN),
          "a co-op daily's run page: its place on DAILY FOR TWO, the guest's the pair's")
    # Honest6's record of Lena's run comes: the two are the one row.
    H6_GUEST = online(HONEST[5], 15000, "online_7", "2026-12-13T09:00:05+00:00", False, LENA, length="long")
    code, ob2 = call("/api/boards?tab=online&greyed=0")
    check([(r["id"], r["place"], r.get("partner_name"), r["pair_state"]) for r in ob2["rows"] if r["id"] in (LENA_RUN, H6_GUEST)]
          == [(LENA_RUN, 5, "Honest6", "pair")] and ob2["entries"] == 12, "the partner's record comes: one row for the two, its place kept")
    code, b10 = call("/api/boards?tab=short&period=season")
    check("season" in b10["periods"] and b10["period"] == "season" and b10["season"]["name"] == "Winter" and b10["entries"] == 7, "this season, from runs_page")
    code, b11 = call("/api/boards?tab=short&period=week")
    check(b11["period"] == "week", "this week")
    code, b12 = call("/api/boards?tab=nope&period=nope")
    check(b12["tab"] == "daily" and b12["period"] == "day", "an unknown tab: the first")

    # -- a run's page, a player's page, the players
    code, rv = call(f"/api/boards/run?id={VEX_RUN}")
    a1 = rv["arena_list"][0]
    check(code == 200 and rv["sus"] == 100 and rv["tab"] == "short" and rv["place"] == 1 and rv["band"] == "A0" and rv["arenas"] == 5,
          "Vex's run: its sum, its board and place, its arenas cleared")
    check(round(a1["ppk"]) == 2000 and a1["pack"] and a1["pack"]["x_ppk"] > 1.9 and a1["pack"]["players"] >= 5 and round(a1["kpm"]) == 60,
          "its arenas: points a kill and kills a minute against the other players'")
    check(rv["arena_list"][4]["boss"] and rv["arena_list"][4]["pack"] is None, "a boss arena is not compared")
    code, nm = call(f"/api/boards/run?id={NM_RUN}")
    check(nm["arena_list"][0]["nightmare"] and nm["arena_list"][0]["ceiling"] == 2 * 14125 + 2 * 3000 and not nm["arena_list"][0]["over_ceiling"], "a Nightmare's ceiling")
    code, old = call(f"/api/boards/run?id={[r['id'] for r in RUNS if r['player_id'] == HONEST[5] and r['board'] == 'runs'][1]}")  # the later of two alike
    check(old["place"] is None and old["best_place"] is not None, "a run that is not its player's best: their best's place")
    code, nope = call("/api/boards/run?id=1")
    check(code == 400 and "no such run" in nope["error"], "an unknown run: said")
    code, pv = call(f"/api/boards/player?id={HONEST[3]}")
    check(code == 200 and pv["name"] == "Honest4" and pv["count"] == 11 and any(p["tab"] == "long" for p in pv["places"]), "a player's page: runs and places")
    check(pv["untouched"][1] > 0 and pv["versions"] == [{"version": "0.3.9g", "runs": 11}], "untouched share and versions")
    code, pl = call("/api/boards/players")
    check(pl["rows"][0]["name"] in ("Vex", "Honest1", "Honest5") and pl["rows"][0]["flagged"] == 1, "the players: those over the line first")
    code, pl2 = call("/api/boards/players?q=hank")
    check([p["name"] for p in pl2["rows"]] == ["Held Hank"], "a search by name")
    code, pl3 = call("/api/boards/players?q=rm-00001")
    check([p["name"] for p in pl3["rows"]] == ["Honest2"], "a search by tag")
    code, hd = call("/api/boards/head")
    check(hd["waiting"] == 4 and "rows" not in hd, "the badge's counts alone")

    # -- the buttons
    CALLS.clear()
    code, out = call("/api/season/review_fine", {"id": CEIL_RUN})
    check(code == 200 and out["review"] == "fine" and any(c.get("action") == "review_fine" and c["body"]["id"] == CEIL_RUN for c in CALLS), "Fine: the service's review_fine")
    code, sv2 = call("/api/boards/suspicious")
    check(all(r["id"] != CEIL_RUN for r in sv2["over"]) and any(r["id"] == CEIL_RUN for r in sv2["quiet"]), "a run called fine leaves the list at once")
    code, out = call("/api/season/review_hold", {"id": DAILY_TOP, "why": "  a daily far over everyone's  "})
    check(code == 200 and out["review"] == "held" and any(c.get("action") == "review_hold" and c["body"].get("why") == "a daily far over everyone's" for c in CALLS),
          "Hold for a look: the service's review_hold, with why")
    code, sv3 = call("/api/boards/suspicious")
    check(any(h["id"] == DAILY_TOP for h in sv3["held"]) and all(r["id"] != DAILY_TOP for r in sv3["over"]), "a held run moves to Held for a look")
    code, b13 = call("/api/boards?tab=daily&day=2026-12-18")
    check(next(r for r in b13["rows"] if r["id"] == DAILY_TOP)["place"] is None and b13["rows"][0]["place"] is None, "greyed on its board, in its place")
    code, out = call("/api/season/review_hold", {"id": DAILY_TOP})
    check(code == 400 and "off the boards already" in out["error"], "holding a held run: said in words")
    code, out = call("/api/season/review_fine", {"id": HELD_RUN})
    check(code == 400 and "Approve puts it back" in out["error"], "Fine on a held run: approve it instead")
    code, out = call("/api/season/review_fine", {"id": "x"})
    check(code == 400 and "not a run id" in out["error"], "a bad run id: refused before the service")
    code, out = call("/api/season/review_block", {"player": VEX})
    code, b14 = call("/api/boards?tab=short")
    vx = next(r for r in b14["rows"] if r["id"] == VEX_RUN)
    check(vx["state"] == "blocked" and vx["place"] is None and next(r for r in b14["rows"] if r["place"])["name"] != "Vex",
          "a blocked player's runs leave the boards' places")
    call("/api/season/review_unblock", {"player": VEX})

    # -- an incremental read after a full one
    CALLS.clear()
    boards_obj = bugdesk.BOARDS
    last = boards_obj.last_id
    new = add_run(HONEST[0], [arena(1, score=30000)], created="2026-12-19T09:00:00+00:00")
    code, b15 = call("/api/boards?tab=short&every=1")
    pages = [c["body"] for c in CALLS if c.get("action") == "runs_page"]
    check(pages and pages[0]["after"] == last and any(r["id"] == new for r in b15["rows"]), "a read of what is new: runs_page after the last id")

    # -- runs_page not deployed: the public boards and the review list
    MODE["runs_page"] = "missing"
    NEW_HELD = add_run(HELD, [arena(1, "Village", kills=30, score=99000)], review="held", why="arena 1: 3,300 points a kill, the most is 3,000",
                       created="2026-12-19T10:00:00+00:00")
    code, p1 = call("/api/boards/suspicious?refresh=1")
    check(p1["source"] == "public" and "runs_page" in p1["source_why"] and p1["problem"] is None, "no runs_page: the public boards, said why")
    check(any(h["id"] == NEW_HELD and h["sums"] and not h["sums"]["record"] for h in p1["held"]), "a run held since: from the review list, no record to sum")
    check(any(h["id"] == HELD_RUN and h["sums"]["record"] for h in p1["held"]), "a run held before: its record kept from the earlier read")
    code, rv2 = call(f"/api/boards/run?id={NEW_HELD}")
    check(rv2["record"] is False and rv2["arena_list"] == [] and rv2["state"] == "held", "its page says it has no record")
    code, p2 = call("/api/boards?tab=short&greyed=0")
    check(all(r["id"] not in (HELD_RUN, NEW_HELD) for r in p2["rows"]) and p2["rows"][0]["name"] == "Vex", "the board: the runs the game shows")
    code, p2b = call("/api/boards?tab=short")
    check(all(r["id"] != NEW_HELD for r in p2b["rows"]) and any(r["id"] == HELD_RUN and r["place"] is None for r in p2b["rows"]),
          "greyed: the held run whose record is known; one without a record has no board")
    # A desk that starts with runs_page missing (the live desk until the function is deployed).
    fresh = boards.Boards(bugdesk.boards_call, bugdesk.boards_review, bugdesk.boards_rest, HERE.parents[1] / "configs" / "economy.json")
    fv = fresh.suspicious_view()
    fb = fresh.board_view("short")
    check(fv["source"] == "public" and fv["runs"] == sum(1 for r in RUNS if not r["hidden"] and not PLAYERS[r["player_id"]]["blocked"])
          + sum(1 for r in RUNS if r["review"] == "held"), "from scratch: the runs on the boards and the review list's held runs")
    check("season" not in fb["periods"] and fb["rows"][0]["name"] == "Vex", "from scratch: no season start known, no season filter")
    check(next(r for r in fv["held"] if r["id"] == HELD_RUN)["sums"]["record"] is False, "from scratch: the held runs have no record")
    rest_calls = [c for c in CALLS if c.get("rest") == "/rest/v1/runs"]
    check(rest_calls and all(c["apikey"] == PUBLISHABLE for c in rest_calls), "the public read uses the game's own key")
    MODE["runs_page"] = "down"
    code, p3 = call("/api/boards?tab=short&refresh=1")
    check(p3["source"] == "public" and "could not be read" in p3["source_why"], "the service down: the public boards")
    MODE["rest"] = "down"
    code, p4 = call("/api/boards?tab=short&refresh=1")
    check(p4["problem"] and "could not be read" in p4["problem"] and p4["entries"] > 0, "both down: said, the runs read before kept")
    MODE.update(runs_page="on", rest="on")
    code, p5 = call("/api/boards?tab=short&refresh=1")
    check(p5["source"] == "service" and p5["problem"] is None, "back up: runs_page again")

    # -- everything once a day, what is new otherwise (the user, 2026-12-21: "high egress usage lately, fix")
    check(bugdesk.boards_keep() is None, "a pretend service's runs are kept in no file")
    kept = bugdesk.BOARDS_KEEP = TMP / "user-logs" / "boards.json"
    asked = lambda n: [c["body"].get("after") for c in CALLS[n:] if c.get("action") == "runs_page"]  # noqa: E731
    desk_of = lambda: boards.Boards(bugdesk.boards_call, bugdesk.boards_review, bugdesk.boards_rest, HERE.parents[1] / "configs" / "economy.json",  # noqa: E731
                                    bugdesk.boards_keep)
    top = max(r["id"] for r in RUNS)
    n = len(CALLS)
    d1 = desk_of()
    v1 = d1.suspicious_view()
    check(asked(n) == [0] and kept.is_file(), f"the first desk reads everything and keeps it ({asked(n)})")
    n = len(CALLS)
    d1.suspicious_view(refresh=True)
    check(asked(n) == [top], f"Refresh within the hour: only what is new ({asked(n)})")
    d1.full_at -= boards.FULL_AGAIN + 1
    n = len(CALLS)
    d1.suspicious_view()
    d1.suspicious_view(refresh=True)
    check(asked(n) == [top, 0], f"an hour on: the page's own reads stay small, Refresh reads everything ({asked(n)})")
    d1.full_at -= boards.FULL_EVERY + 1
    n = len(CALLS)
    d1.suspicious_view()
    check(asked(n) == [0], f"a day on: everything ({asked(n)})")
    n = len(CALLS)
    d2 = desk_of()
    v2 = d2.suspicious_view()
    same = lambda v: {k: v[k] for k in ("over", "held", "runs", "players_known", "counts", "source")}  # noqa: E731
    check(asked(n) == [top] and same(v2) == same(v1), f"a desk that starts again reads only what is new and shows the same ({asked(n)})")
    check(d2.board_view("short")["rows"] == d1.board_view("short")["rows"] and d2.seasons == d1.seasons, "... its board and seasons too")
    late = add_run(HONEST[0], [arena(1, "Docks", kills=10, score=12000)], length="long", created="2026-12-20T10:00:00+00:00")
    HELD_LATE = next(r for r in RUNS if r["id"] == VEX_RUN)
    was = dict(HELD_LATE)
    HELD_LATE.update(review="held", hidden=True, review_why="held elsewhere", reviewed_at="2026-12-20T11:00:00+00:00")
    n = len(CALLS)
    d2.suspicious_view()
    check(asked(n) == [top] and late in d2.runs and d2.runs[VEX_RUN]["review"] == "held", "a new run and an old run's hold come without reading everything")
    HELD_LATE.update(was)
    check(json.loads(kept.read_text(encoding="utf-8"))["last_id"] == top, "the file is not written again for each new run")
    d2.kept_at -= boards.KEEP_EVERY
    add_run(HONEST[1], [arena(1, "Docks", kills=10, score=11000)], length="long", created="2026-12-20T10:05:00+00:00")
    d2.suspicious_view()
    check(json.loads(kept.read_text(encoding="utf-8"))["last_id"] == max(r["id"] for r in RUNS), "... but after ten minutes")
    MODE["runs_page"] = "down"
    n = len(CALLS)
    v3 = d2.suspicious_view()
    check(v3["source"] == "service" and "could not be read" in v3["problem"] and v3["runs"] == len(RUNS) and not any(c.get("rest") for c in CALLS[n:]),
          "a hiccup of the service: said, the runs kept, the public boards not read in its place")
    MODE["runs_page"] = "on"
    for what, text in (("cut short", kept.read_text(encoding="utf-8")[:-40]), ("another shape", '{"shape": 0}'), ("not an object", "[]"),
                       ("no runs", json.dumps({"shape": boards.KEEP_SHAPE, "full_at": 1.0, "last_id": 5, "runs": [], "players": {}, "seasons": []}))):
        kept.write_text(text, encoding="utf-8")
        n = len(CALLS)
        d = desk_of()
        d.suspicious_view()
        check(asked(n) == [0] and d.problem is None and len(d.runs) == len(RUNS), f"a file {what}: everything read again")
    check(not list(kept.parent.glob("*.tmp")), "no part of the file is left")
    bugdesk.BOARDS_KEEP = None

    # -- the page's wiring
    page = (HERE / "index.html").read_text(encoding="utf-8")
    for want in ('data-sec="boards"', 'id="boardcount"', 'id="sec-boards"', 'data-bv="suspicious"', 'id="bdlist"', 'id="bdside"',
                 "$('#sec-boards').hidden = sec !== 'boards';", "if (h === 'boards' || h.startsWith('boards/'))", '<script src="/boards.js"></script>',
                 "if (S.sec === 'boards') return loadBoards(true);", "boards: '#bdlist'", "boards: 'Boards'", "const reRender ="):
        check(want in page, f"the page has {want!r}")
    js = (HERE / "boards.js").read_text(encoding="utf-8")
    for want in ("'BOTH SEATS'", "partner\\'s record to come", "sel('length', 'Length'", "`${BD.tab}:${BD.length}`", "'/api/boards/head'", "/api/boards/suspicious", "/api/boards/run?id=", "/api/boards/player?id=", "'review_fine'", "'review_hold'",
                 "'Hold for a look…'", "'Fine'", "'Every run'", "'Held and hidden'", "'How the sum works'", "'Over the line'", "'Called fine'",
                 "S.sec === 'boards' && !BD.loading) loadBoards(false); }, 60000)", "body.m-detail #bdlist { display: none; }"):
        check(want in js, f"boards.js has {want!r}")
    code, raw = 0, b""
    with urllib.request.urlopen(BASE + "/boards.js", timeout=10) as r:
        code, raw = r.status, r.read()
    check(code == 200 and raw.startswith(b"'use strict';"), "the desk serves /boards.js")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"\n{'ALL PASS' if not FAILS else str(len(FAILS)) + ' FAILED'}")
sys.exit(1 if FAILS else 0)
