"""Rogue Desk's Season tab, on a desk of its own (the Season Shop and VIP workshop, 2026-12-10).

A pretend season-desk service runs in this process (server/supabase/SEASON.md's actions, its 401 and its refusals), a
second desk on a free port reads it with a desk key in a temporary bot folder, and the test checks what the page gets: the
held runs, the payments (unassigned first, no raw webhook body) and the supporters read together, the tiers and limits from
configs/season.json, no key, a wrong key and a service that is down said plainly (the rows read before kept), the 20-second
cache and Refresh, every button's route (decide, players, wipe, assign, refund, ignore, unclaim) with its checks and its
refusals in words, the review list of the Cheaters workshop (held runs, reports, the fortnight's decisions; Approve, Hide
run, Block player, Unblock, a report closed, the season checked again; a function without it said on its own part), and
the page's own wiring. The real desk, its chats, the service and the repo are not touched.

    python tools/bugdesk/test_season.py          prints each check; exit 0 when all pass
"""
from __future__ import annotations

import contextlib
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
TMP = Path(tempfile.mkdtemp(prefix="rm-season-test-"))
sys.path.insert(0, str(HERE))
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


# ---- the pretend service
PUBLISHABLE, KEY = "sb_publishable_pretend", "desk-key-right-0123456789abcdef0123456789"
SVC = free_port()
SVC_BASE = f"http://127.0.0.1:{SVC}"
ANN_WALLET, BOB_WALLET = "s:76561198000000001", "p:4f1c2a7e-0000-4000-8000-000000000002"


def held(rid, name, points, amount, created):
    return {"id": rid, "wallet": ANN_WALLET, "player": "4f1c2a7e-0000-4000-8000-000000000001", "name": name, "board": "runs",
            "total": points - 5000, "ranked": points, "points": points, "amount": amount, "character": "wesker", "length": "long",
            "online": True, "arenas_cleared": "12", "kills": 812, "seconds": 3725.4, "version": "0.3.8", "created_at": created,
            "receipt": {"arenas": [{"map": "Volcano", "boss": True}], "secret": "receipt-detail-not-for-the-page"}}


STATE: dict = {}


def reset_state() -> None:
    STATE.clear()
    STATE.update({
        "queue": [held(101, "Ann <b>", 1250000, 1375000, "2026-12-10T09:00:00Z"), held(102, "Ann", 1100000, 1100000, "2026-12-10T10:00:00Z"),
                  {"name": "no id"}],
        "payments": [
            {"id": "kofi-a", "at": "2026-12-10T08:00:00Z", "amount": 10, "currency": "EUR", "kind": "Donation", "monthly": False,
             "from_name": "Bob", "public": True, "message": "for RM-7K2QX", "tag": "RM-7K2QX", "wallet": BOB_WALLET, "status": "assigned",
             "raw": {"email": "bob@example.com"}, "decided_at": None},
            {"id": "kofi-b", "at": "2026-12-10T11:00:00Z", "amount": "5.00", "currency": "usd", "kind": "Subscription", "monthly": True,
             "from_name": "Cara", "public": False, "message": "keep going!\nlove the mod", "tag": None, "wallet": None, "status": "unassigned",
             "raw": {"email": "cara@example.com"}},
            {"id": "../evil", "status": "unassigned"},  # not an id: dropped
        ],
        "supporters": [
            {"wallet": BOB_WALLET, "names": ["Bob", 7], "tags": ["RM-7K2QX"], "eur": "10.00", "tier": "Silver", "discord_user": "100000000000000002"},
            {"wallet": ANN_WALLET, "names": ["Ann"], "tags": ["RM-ANN00", "RM-ANN01"], "eur": 25, "tier": {"id": "diamond"}, "discord_user": "<@1>"},
        ],
        "players": [
            {"wallet": ANN_WALLET, "names": ["Ann"], "tags": ["RM-ANN00"], "steam_id": "76561198000000001", "balance": 900000, "earned": 2500000,
             "lifetime": 2500000, "held": 2475000, "tier": "diamond", "blocked": False, "wiped": False},
            {"wallet": BOB_WALLET, "names": ["Bob"], "tags": ["RM-7K2QX"], "steam_id": None, "balance": 10, "earned": 10, "lifetime": 10,
             "held": 0, "tier": None, "blocked": False, "wiped": True},
            {"wallet": "not a wallet", "names": ["Bad"]},
        ],
        "claims": {"RM-7K2QX": "100000000000000002", "RM-ANN00": "100000000000000001"},
        "review": {
            "held": [{"id": 3280, "run_id": "run_0274", "board": "runs", "day": None, "total": 3458954, "created_at": "2026-12-17T10:37:16Z",
                      "hidden": True, "review": "held", "why": "arena 18: 3,029 points a kill, the most is 3,000", "reviewed_at": None,
                      "player": "4f1c2a7e-0000-4000-8000-000000000001", "name": "Ann <b>", "tag": "RM-ANN00", "blocked": False,
                      "receipt": {"secret": "receipt-detail-not-for-the-page"}},
                     {"id": "../x", "review": "held"}],
            "reports": [{"id": 1, "run": {"id": 3160, "run_id": "run_0261", "board": "runs", "total": 900, "review": None, "hidden": False,
                                          "player": "not a uuid", "name": "Bob"}, "reason": "reported from the game", "reporter": "Ann",
                         "created_at": "2026-12-17T02:17:33Z"}],
            "recent": [],
        },
        "tags": {"RM-7K2QX": BOB_WALLET, "RM-ANN00": ANN_WALLET, "RM-ANN01": ANN_WALLET},
    })


reset_state()
CALLS: list[dict] = []
BOARD_CALLS: list[dict] = []
BOARD = {"status": 0, "rows": [{"place": i + 1, "player": f"4f1c2a7e-0000-4000-8000-0000000001{i:02d}", "name": f"P{i + 1}", "amount": 1000 - i * 10, "mine": False}
                               for i in range(12)] + [{"place": 13, "name": "Zero", "amount": 0}, "not a row"]}
BOARD["rows"][0]["name"] = "Ann <b>"
MODE = {"status": 0, "refuse": "", "garbage": False}  # a forced status for every call; an action answered 400; a non-JSON answer


class Service(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code: int, body, ctype: str = "application/json") -> None:
        raw = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):  # noqa: N802
        CALLS.append({"method": "GET"})
        self.send(405, {"ok": False, "error": "POST only"})

    def do_POST(self):  # noqa: N802
        n = int(self.headers.get("Content-Length") or 0)
        try:
            b = json.loads(self.rfile.read(n) or b"{}")
        except ValueError:
            return self.send(400, {"ok": False, "error": "bad body"})
        if self.path == "/rest/v1/rpc/season_board":  # the public read: counted apart from the season-desk calls
            BOARD_CALLS.append({"body": b, "apikey": self.headers.get("apikey"), "key": self.headers.get("x-desk-key"), "ua": self.headers.get("User-Agent")})
            if BOARD["status"]:
                return self.send(BOARD["status"], {"message": "boom"})
            return self.send(200, BOARD["rows"])
        CALLS.append({"path": self.path, "action": b.get("action"), "body": b, "apikey": self.headers.get("apikey"),
                      "key": self.headers.get("x-desk-key"), "ctype": self.headers.get("Content-Type"), "ua": self.headers.get("User-Agent")})
        if self.path != "/functions/v1/season-desk":
            return self.send(404, {"ok": False})
        if self.headers.get("apikey") != PUBLISHABLE or self.headers.get("x-desk-key") != KEY:
            return self.send(401, {"ok": False, "error": "not a desk key"})
        if MODE["status"]:
            return self.send(MODE["status"], {"ok": False, "error": "boom"})
        if MODE["garbage"]:
            return self.send(200, b"<html>gateway</html>", "text/html")
        a = b.get("action")
        if a == MODE["refuse"]:
            return self.send(400, {"ok": False, "error": f"unknown action {a}"})
        if a in ("queue", "payments", "supporters"):
            return self.send(200, {"rows": STATE[a]})
        if a == "review_list":
            return self.send(200, STATE["review"])
        if a in ("review_approve", "review_hide"):
            row = next((r for r in STATE["review"]["held"] if r.get("id") == b.get("id")), None)
            if not row:
                return self.send(404, {"ok": False, "reason": "no such run"})
            STATE["review"]["held"].remove(row)
            row["review"] = "approved" if a == "review_approve" else "hidden"
            STATE["review"]["recent"].append(row)
            return self.send(200, {"id": row["id"], "review": row["review"], "bounty": 216000 if a == "review_approve" else 0,
                                   "taken": 0 if a == "review_approve" else 9000})
        if a in ("review_block", "review_unblock"):
            if b.get("player") != "4f1c2a7e-0000-4000-8000-000000000001":
                return self.send(404, {"ok": False, "reason": "no such player"})
            return self.send(200, {"player": b["player"], "blocked": a == "review_block", "hidden": 1, "taken": 0})
        if a == "report_close":
            rep = next((r for r in STATE["review"]["reports"] if r.get("id") == b.get("id")), None)
            if not rep:
                return self.send(404, {"ok": False, "reason": "no such report"})
            STATE["review"]["reports"].remove(rep)
            return self.send(200, {"id": rep["id"], "outcome": b.get("outcome")})
        if a == "review_recheck":
            return self.send(200, {"season": 1, "checked": 3300, "held": [{"id": 3280, "run_id": "run_0274", "why": "x"}]})
        if a == "players":
            q = str(b.get("q", "")).lower()
            return self.send(200, {"rows": [p for p in STATE["players"] if any(q in x.lower() for x in p.get("names", []) + p.get("tags", []))]})
        if a == "decide":
            row = next((r for r in STATE["queue"] if r.get("id") == b.get("id")), None)
            if not row:
                return self.send(404, {"ok": False, "error": "not held"})
            STATE["queue"].remove(row)
            return self.send(200, {"status": "paid" if b.get("ok") else "refused"})
        if a == "wipe":
            p = next((p for p in STATE["players"] if p["wallet"] == b.get("wallet")), None)
            if not p:
                return self.send(404, {"ok": False, "error": "no such wallet"})
            p["wiped"] = not b.get("undo")
            return self.send(200, {"wallet": p["wallet"], "rows": 3})
        if a in ("assign", "refund", "ignore"):
            row = next((r for r in STATE["payments"] if r.get("id") == b.get("id")), None)
            if not row:
                return self.send(404, {"ok": False, "error": "no such payment"})
            if a == "assign":
                if b.get("tag") not in STATE["tags"]:
                    return self.send(404, {"ok": False, "reason": "no such tag"})  # the real function's word for it
                row.update(status="assigned", tag=b["tag"], wallet=STATE["tags"][b["tag"]])
                return self.send(200, {"row": row})
            row["status"] = "refunded" if a == "refund" else "ignored"
            return self.send(200, row)  # the row itself: the desk takes either shape
        if a == "discord_unclaim":
            if b.get("tag") not in STATE["claims"]:
                return self.send(404, {"ok": False, "error": "not claimed"})
            del STATE["claims"][b["tag"]]
            return self.send(200, {"ok": True})
        return self.send(400, {"ok": False, "error": "bad action"})


threading.Thread(target=ThreadingHTTPServer(("127.0.0.1", SVC), Service).serve_forever, daemon=True).start()

# ---- the desk, its folders all in TMP
BOT = TMP / "bot"
BOT.mkdir()
(TMP / "leaderboard.h").write_text(f'inline constexpr const char* kHost = "example.invalid";\n'
                                   f'inline constexpr const char* kPublishableKey = "{PUBLISHABLE}";\n', encoding="utf-8")
REAL_SEASON = HERE.parents[1] / "configs" / "season.json"  # this checkout's (the desk itself reads the main checkout's)
season_doc = json.loads(REAL_SEASON.read_text(encoding="utf-8")) if REAL_SEASON.is_file() else {
    "currency": "BOUNTY", "rules": {"review_run": 1000000, "review_day": 3000000}, "tiers": bugdesk.SEASON_TIERS}
season_doc["tiers"] = season_doc["tiers"] + [{"id": "Bad Id", "name": "x", "eur": 1, "colors": ["#000000", "#111111", "#222222"]},
                                             {"id": "rust", "name": "Rust", "eur": 2, "colors": ["#000000", "red", "#222222"]}]
(TMP / "season.json").write_text(json.dumps(season_doc), encoding="utf-8")
bugdesk.TESTER_KEY_FILE = BOT / "rm_tester_logs_key.txt"
bugdesk.LEADERBOARD_H = TMP / "leaderboard.h"
bugdesk.SEASON_API = f"{SVC_BASE}/functions/v1/season-desk"
bugdesk.SEASON_BOARD_API = f"{SVC_BASE}/rest/v1/rpc/season_board"
bugdesk.SEASON_JSON = TMP / "season.json"
bugdesk.CHATS_DIR = TMP / "chats"
bugdesk.albums_start = lambda: None  # the real desk converts songs at its start: not this one

PORT = free_port()
threading.Thread(target=bugdesk.serve, args=(None, PORT, False), daemon=True).start()
BASE = f"http://127.0.0.1:{PORT}"
for _ in range(100):
    try:
        urllib.request.urlopen(BASE + "/", timeout=2)
        break
    except (urllib.error.URLError, OSError):
        time.sleep(0.1)


def call(path: str, body=None, headers=None) -> tuple[int, dict]:
    data = json.dumps(body).encode() if body is not None else None
    h = {"X-Bugdesk": "1", "Content-Type": "application/json"} if data is not None else {}
    req = urllib.request.Request(BASE + path, data=data, headers={**h, **(headers or {})}, method="POST" if data is not None else "GET")
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        raw = e.read()
        with contextlib.suppress(ValueError):
            return e.code, json.loads(raw or b"{}")
        return e.code, {"raw": raw.decode("utf-8", "replace")}


def again() -> None:
    """As if the 20 seconds had passed."""
    bugdesk.SEASON.tried = 0


def actions(since: int) -> list[str]:
    return sorted(c.get("action") or "" for c in CALLS[since:])


try:
    # -- the tag rule, as the bot's
    check(bugdesk.norm_tag("rm-7k2qx") == "RM-7K2QX" and bugdesk.norm_tag("7K2QO") == "RM-7K2Q0" and bugdesk.norm_tag("RM 1L1I1") == "RM-11111"
          and bugdesk.norm_tag("RM-RMABC") == "RM-RMABC", "tags: case, spaces, no RM-, O as 0, I and L as 1")
    check(bugdesk.norm_tag("RM-7K2QU") is None and bugdesk.norm_tag("RM-7K2Q") is None and bugdesk.norm_tag("") is None
          and bugdesk.norm_tag(None) is None, "tags: U, too short, nothing: refused")

    # -- no key: said plainly, how to fix it, no call, the rest of the desk goes on
    code, v = call("/api/season")
    p = v.get("problem") or {}
    check(code == 200 and p.get("kind") == "nokey" and "rm_tester_logs_key.txt" in p.get("fix", "") and "Season tab" in p.get("error", "")
          and v["queue"] == [] and v["payments"] == [] and v["supporters"] == [], f"no key file: the view says so and how to fix it ({p.get('error')})")
    check(not CALLS, "no key: the service is not called")
    check(urllib.request.urlopen(BASE + "/", timeout=5).status == 200, "no key: the page still loads")
    code, j = call("/api/season/decide", {"id": 101, "ok": True})
    check(code == 400 and "rm_tester_logs_key.txt" in j.get("error", "") and not CALLS, f"no key: a button says the fix ({j.get('error')})")

    # -- a wrong key: 401 said plainly
    bugdesk.TESTER_KEY_FILE.write_text("wrong-key\n", encoding="utf-8")
    again()
    code, v = call("/api/season")
    p = v.get("problem") or {}
    check(p.get("kind") == "badkey" and "401" in p.get("error", "") and "desk_keys" in p.get("fix", "") and len(CALLS) == 4,
          f"a wrong key: the 401 said, desk_keys named ({p.get('error')})")

    # -- the right key: one read is the three lists
    bugdesk.TESTER_KEY_FILE.write_text("﻿" + KEY + "\r\n", encoding="utf-8")
    again()
    n = len(CALLS)
    code, v = call("/api/season")
    check(code == 200 and v["problem"] is None, "the right key (with a BOM and CRLF): read")
    check(actions(n) == ["payments", "queue", "review_list", "supporters"], f"one read: queue, payments, supporters and the review list ({actions(n)})")
    c = CALLS[-1]
    check(all(x["path"] == "/functions/v1/season-desk" and x["apikey"] == PUBLISHABLE and x["key"] == KEY and x["ua"] == "rm-bugdesk"
              and x["ctype"] == "application/json" for x in CALLS[n:]), "each a POST of JSON with apikey, x-desk-key, User-Agent rm-bugdesk")
    check(c["body"] == {"action": c["action"]}, f"the body is {{action}} ({c['body']})")
    text = json.dumps(v)
    check(KEY not in text and PUBLISHABLE not in text, "the page gets no key")
    check("bob@example.com" not in text and "cara@example.com" not in text and '"raw"' not in text, "the payments' raw webhook body (e-mails) stays out")
    check("receipt-detail-not-for-the-page" not in text, "a held run's receipt stays out")

    # -- what the page gets
    q = v["queue"]
    check([r["id"] for r in q] == [101, 102], f"the held runs, oldest first; a row without an id dropped ({[r['id'] for r in q]})")
    r = q[0]
    check(r["name"] == "Ann <b>" and r["points"] == 1250000 and r["amount"] == 1375000 and r["arenas_cleared"] == 12 and r["seconds"] == 3725
          and r["online"] is True and r["character"] == "wesker" and r["version"] == "0.3.8" and r["board"] == "runs",
          f"a held run's fields, numbers as numbers ({r})")
    pays = v["payments"]
    check([x["id"] for x in pays] == ["kofi-b", "kofi-a"], f"payments: unassigned first, a bad id dropped ({[x['id'] for x in pays]})")
    b = pays[0]
    check(b["amount"] == 5.0 and b["currency"] == "USD" and b["monthly"] is True and b["public"] is False and b["tag"] is None
          and b["from_name"] == "Cara" and b["message"] == "keep going! love the mod", f"a payment's fields ({b})")
    sup = v["supporters"]
    check([s["tier"] for s in sup] == ["silver", "diamond"] and sup[0]["eur"] == 10 and sup[0]["names"] == ["Bob"]
          and sup[0]["discord_user"] == "100000000000000002" and sup[1]["discord_user"] is None,
          f"supporters: tiers in either shape, lower case; a Discord id that is not one dropped ({[(s['tier'], s['discord_user']) for s in sup]})")
    check(v["waiting"] == 2 and v["unassigned"] == 1, "the counts: 2 waiting, 1 without a tag")
    ids = [t["id"] for t in v["tiers"]]
    check(ids == ["bronze", "silver", "gold", "platinum", "diamond"] and v["tiers"][2]["colors"] == ["#6b4a06", "#d9a520", "#ffe28a"],
          f"the tiers and their colours from configs/season.json, bad ones dropped ({ids})")
    check(v["rules"] == {"review_run": 1000000, "review_day": 3000000} and v["currency"] == "BOUNTY" and v["every"] == 20,
          "the review limits and the currency for the page's words")

    # -- the cache: 20 seconds; Refresh reads now
    n = len(CALLS)
    call("/api/season")
    call("/api/season")
    check(len(CALLS) == n, "read again within 20 seconds: no call")
    call("/api/season?refresh=1")
    check(len(CALLS) == n + 4, "Refresh: read now")
    bugdesk.SEASON.tried = time.time() - 21
    call("/api/season")
    check(len(CALLS) == n + 8, "after 20 seconds: read again")

    # -- the POST rule
    code, _ = call("/api/season/decide", {"id": 101, "ok": True}, headers={"X-Bugdesk": "0"})
    check(code == 403, "a POST without the desk's header is refused")
    code, _ = call("/api/season/explode", {})
    check(code == 404, "an unknown season action: 404")

    # -- Pay it / Refuse
    n = len(CALLS)
    code, j = call("/api/season/decide", {"id": "../x", "ok": True})
    check(code == 400 and "not a run id" in j.get("error", "") and len(CALLS) == n, "a bad run id: refused, not sent")
    code, j = call("/api/season/decide", {"id": 101, "ok": "yes"})
    check(code == 400 and len(CALLS) == n, "ok must be true or false")
    code, j = call("/api/season/decide", {"id": 101, "ok": True})
    check(code == 200 and j == {"status": "paid"} and CALLS[-1]["body"] == {"id": 101, "ok": True, "action": "decide"},
          f"Pay it: decide {{id, ok: true}}, the id as the queue gave it ({CALLS[-1]['body']})")
    n = len(CALLS)
    code, v = call("/api/season")
    check(len(CALLS) == n + 4 and [r["id"] for r in v["queue"]] == [102] and v["waiting"] == 1, "after a button the next view reads again: the run is gone")
    code, j = call("/api/season/decide", {"id": 102, "ok": False})
    check(code == 200 and j == {"status": "refused"} and CALLS[-1]["body"]["ok"] is False, "Refuse: decide {id, ok: false}")
    code, j = call("/api/season/decide", {"id": 102, "ok": True})
    check(code == 400 and "not waiting any more" in j.get("error", "") and "404" in j.get("error", ""), f"a run decided already: said ({j.get('error')})")

    # -- Players
    n = len(CALLS)
    code, j = call("/api/season/players", {"q": "  "})
    check(code == 400 and len(CALLS) == n, "an empty search: refused, not sent")
    code, j = call("/api/season/players", {"q": "x" * 65})
    check(code == 400 and len(CALLS) == n, "a search over 64 characters: refused")
    code, j = call("/api/season/players", {"q": "ANN"})
    check(code == 200 and j["q"] == "ANN" and [p["wallet"] for p in j["rows"]] == [ANN_WALLET] and CALLS[-1]["body"] == {"q": "ANN", "action": "players"},
          "players {q}: the service's rows")
    a = j["rows"][0]
    check(a["balance"] == 900000 and a["earned"] == 2500000 and a["lifetime"] == 2500000 and a["held"] == 2475000 and a["tier"] == "diamond"
          and a["wiped"] is False and a["steam_id"] == "76561198000000001", f"a wallet's fields ({a})")
    code, j = call("/api/season/players", {"q": "a"})
    check([p["wallet"] for p in j["rows"]] == [ANN_WALLET], "a row whose wallet is not one is dropped")
    n = len(CALLS)
    call("/api/season")
    check(len(CALLS) == n + 4, "(the decide before had the next view read again)")
    call("/api/season/players", {"q": "bob"})
    n = len(CALLS)
    call("/api/season")
    check(len(CALLS) == n, "a search changes nothing: the next view comes from the cache")

    # -- Wipe this season / Undo wipe
    n = len(CALLS)
    code, j = call("/api/season/wipe", {"wallet": "s:../x"})
    check(code == 400 and len(CALLS) == n, "a bad wallet: refused, not sent")
    code, j = call("/api/season/wipe", {"wallet": ANN_WALLET})
    check(code == 200 and j == {"wallet": ANN_WALLET, "undo": False, "rows": 3} and CALLS[-1]["body"] == {"wallet": ANN_WALLET, "undo": False, "action": "wipe"},
          f"Wipe this season: wipe {{wallet, undo: false}} ({j})")
    code, j = call("/api/season/players", {"q": "ann"})
    check(j["rows"][0]["wiped"] is True, "the search shows it wiped")
    code, j = call("/api/season/wipe", {"wallet": ANN_WALLET, "undo": True})
    check(code == 200 and j["undo"] is True and CALLS[-1]["body"]["undo"] is True, "Undo wipe: wipe {wallet, undo: true}")
    code, j = call("/api/season/wipe", {"wallet": "s:76561198999999999"})
    check(code == 400 and "No such wallet" in j.get("error", ""), "an unknown wallet: said")

    # -- Assign, Refund, Ignore
    n = len(CALLS)
    code, j = call("/api/season/assign", {"id": "kofi-b", "tag": "RM-7K2QU"})
    check(code == 400 and "RM-" in j.get("error", "") and len(CALLS) == n, "assign with a tag that cannot be one: refused, not sent")
    code, j = call("/api/season/assign", {"id": "kofi-b", "tag": "RM-ZZZZZ"})
    check(code == 400 and "No player has that tag" in j.get("error", ""), f"assign to a tag nobody has: said ({j.get('error')})")
    code, j = call("/api/season/assign", {"id": "kofi-b", "tag": " rm 7k2qx "})
    check(code == 200 and CALLS[-1]["body"] == {"id": "kofi-b", "tag": "RM-7K2QX", "action": "assign"} and j["payment"]["status"] == "assigned"
          and j["payment"]["tag"] == "RM-7K2QX" and "raw" not in j["payment"], f"Assign: the tag written any way, sent as RM-XXXXX; the row back ({j})")
    code, v = call("/api/season")
    check(v["unassigned"] == 0 and all(x["status"] == "assigned" for x in v["payments"]), "after Assign: nothing waits for a tag")
    code, j = call("/api/season/refund", {"id": "kofi-a"})
    check(code == 200 and j["payment"]["status"] == "refunded" and CALLS[-1]["body"] == {"id": "kofi-a", "action": "refund"},
          "Refund: refund {id}; a row answered on its own is taken too")
    code, j = call("/api/season/ignore", {"id": "kofi-b"})
    check(code == 200 and j["payment"]["status"] == "ignored", "Ignore: ignore {id}")
    code, j = call("/api/season/ignore", {"id": "kofi-zzz"})
    check(code == 400 and "No such payment" in j.get("error", ""), "an unknown payment: said")
    code, j = call("/api/season/refund", {"id": True})
    check(code == 400 and "not a payment id" in j.get("error", ""), "a payment id that is not one: refused")

    # -- Unclaim
    code, j = call("/api/season/unclaim", {"tag": "rm-7k2qx"})
    check(code == 200 and j == {"tag": "RM-7K2QX"} and CALLS[-1]["body"] == {"tag": "RM-7K2QX", "action": "discord_unclaim"}, "Unclaim: discord_unclaim {tag}")
    code, j = call("/api/season/unclaim", {"tag": "RM-7K2QX"})
    check(code == 400 and "Nobody on Discord has claimed" in j.get("error", ""), "a tag nobody claimed: said")

    # -- the review list (the Cheaters workshop): read with the rest, its buttons, a function without it said on its own part
    reset_state()
    again()
    code, v = call("/api/season")
    rv = v["review"]
    check([r["id"] for r in rv["held"]] == [3280] and rv["held"][0]["why"].startswith("arena 18") and rv["held"][0]["name"] == "Ann <b>"
          and rv["held"][0]["review"] == "held" and rv["held"][0]["player"].startswith("4f1c2a7e"), f"the held runs, a bad id dropped ({rv['held']})")
    check("receipt-detail-not-for-the-page" not in json.dumps(v), "a held run's receipt stays out")
    check(len(rv["reports"]) == 1 and rv["reports"][0]["run"]["name"] == "Bob" and rv["reports"][0]["run"]["player"] == ""
          and rv["reports"][0]["reporter"] == "Ann", "a report with its run; a player id that is not one dropped")
    check(v["review_waiting"] == 2 and v["review_problem"] is None, "the review list's count: 1 held + 1 report")
    n = len(CALLS)
    code, j = call("/api/season/review_approve", {"id": "3280"})
    check(code == 400 and len(CALLS) == n, "Approve with an id that is not a number: refused, not sent")
    code, j = call("/api/season/review_hide", {"id": 3280, "why": "  scores\nthe rules can't give  "})
    check(code == 200 and CALLS[-1]["body"] == {"id": 3280, "why": "scores the rules can't give", "action": "review_hide"} and j["taken"] == 9000,
          f"Hide run: review_hide {{id, why}}, the why on one line ({CALLS[-1]['body']})")
    code, j = call("/api/season/review_approve", {"id": 3280})
    check(code == 400 and "gone" in j.get("error", ""), f"Approve a run that is not held: said ({j.get('error')})")
    STATE["review"]["held"].append({"id": 3281, "run_id": "run_0275", "review": "held"})
    code, j = call("/api/season/review_approve", {"id": 3281})
    check(code == 200 and j["bounty"] == 216000 and CALLS[-1]["body"] == {"id": 3281, "action": "review_approve"}, "Approve: review_approve {id}")
    code, j = call("/api/season/review_block", {"player": "Ann"})
    check(code == 400 and "not a player id" in j.get("error", ""), "Block with a name instead of an id: refused")
    code, j = call("/api/season/review_block", {"player": "4f1c2a7e-0000-4000-8000-000000000001"})
    check(code == 200 and j["blocked"] is True and j["hidden"] == 1, "Block player: review_block {player}")
    code, j = call("/api/season/review_unblock", {"player": "4f1c2a7e-0000-4000-8000-000000000001"})
    check(code == 200 and j["blocked"] is False, "Unblock: review_unblock {player}")
    code, j = call("/api/season/report_close", {"id": 1, "outcome": "maybe"})
    check(code == 400, "a report closes as fine, hidden or blocked only")
    code, j = call("/api/season/report_close", {"id": 1})
    check(code == 200 and CALLS[-1]["body"] == {"id": 1, "outcome": "fine", "action": "report_close"}, "Fine: report_close {id, outcome fine}")
    code, j = call("/api/season/review_recheck", {})
    check(code == 200 and j == {"checked": 3300, "held": 1}, f"Check the season again: how many runs, how many held ({j})")
    MODE["refuse"] = "review_list"
    again()
    code, v = call("/api/season")
    check(v["problem"] is None and "no review list yet" in (v["review_problem"] or "") and len(v["queue"]) == 2,
          f"a function without the review list: said on its own part, the rest read ({v['review_problem']})")
    MODE["refuse"] = ""

    # -- the service down, broken, or an older one: said, the rows read before kept
    reset_state()
    again()
    code, v = call("/api/season")
    check(len(v["queue"]) == 2, "(read again)")
    bugdesk.SEASON_API = f"http://127.0.0.1:{free_port()}/functions/v1/season-desk"
    again()
    code, v = call("/api/season")
    p = v.get("problem") or {}
    check(p.get("kind") == "down" and "Cannot reach" in p.get("error", "") and len(v["queue"]) == 2, f"the service down: said, the rows kept ({p.get('error')})")
    code, j = call("/api/season/decide", {"id": 101, "ok": True})
    check(code == 400 and "Cannot reach" in j.get("error", ""), "the service down: a button says so")
    bugdesk.SEASON_API = f"{SVC_BASE}/functions/v1/season-desk"
    MODE["status"] = 500
    again()
    code, v = call("/api/season")
    p = v.get("problem") or {}
    check(p.get("kind") == "down" and "500" in p.get("error", "") and len(v["queue"]) == 2, f"a 500: down, the rows kept ({p.get('error')})")
    MODE["status"] = 0
    MODE["garbage"] = True
    again()
    code, v = call("/api/season")
    check((v.get("problem") or {}).get("kind") == "down" and "not a JSON object" in v["problem"]["error"], "an answer that is not JSON: down")
    MODE["garbage"] = False
    MODE["refuse"] = "supporters"
    again()
    code, v = call("/api/season")
    p = v.get("problem") or {}
    check(p.get("kind") == "down" and "'supporters'" in p.get("error", "") and "season-desk" in p.get("fix", ""), f"an older function without an action: said ({p.get('error')})")
    MODE["refuse"] = ""
    again()
    code, v = call("/api/season")
    check(v["problem"] is None and v["read"], "back up: the problem goes")

    # -- the overview's season, from configs/season.json
    s = v.get("season") or {}
    doc_items = [i for i in season_doc.get("items", []) if i.get("season") == s.get("id")]
    want_sale = sum(1 for i in doc_items if not i.get("hidden") and i.get("kind") != "set" and (i.get("price") or 0) > 0)
    want_summit = max([i.get("price") or 0 for i in doc_items if i.get("kind") == "set"], default=0) or None
    check(bool(season_doc.get("seasons")) and s.get("name") == season_doc["seasons"][0]["name"] and s.get("ends", "").endswith("Z")
          and s.get("on_sale") == want_sale and s.get("summit") == want_summit,
          f"the season: its name, end, the items on sale (hidden ones and the summit set left out) and the summit's price ({s})")
    import datetime as _dt
    at = _dt.datetime(2027, 1, 1, tzinfo=_dt.timezone.utc)
    two = {"seasons": [{"id": 2, "name": "Spring", "year": 2027, "ends": "2027-06-01T00:00:00Z"}, {"id": 1, "name": "Winter", "ends": "2027-03-01T00:00:00Z"},
                       {"id": "x", "ends": "2027-02-01T00:00:00Z"}, {"id": 3, "ends": "not a date"}, "nope"],
           "items": [{"season": 1, "kind": "badge", "price": 5}, {"season": 1, "kind": "set", "price": 99}, {"season": 1, "kind": "title", "hidden": True},
                     {"season": 2, "kind": "badge", "price": 7}]}
    n1, n2 = bugdesk.season_now(two, at), bugdesk.season_now(two, _dt.datetime(2027, 4, 1, tzinfo=_dt.timezone.utc))
    n3 = bugdesk.season_now(two, _dt.datetime(2028, 1, 1, tzinfo=_dt.timezone.utc))
    check(n1["id"] == 1 and n1["name"] == "Winter" and n1["year"] is None and n1["on_sale"] == 1 and n1["summit"] == 99,
          f"season_now: the first season still on, bad rows skipped ({n1})")
    check(n2["id"] == 2 and n2["on_sale"] == 1 and n2["summit"] is None and n3["id"] == 2 and bugdesk.season_now({}, at) is None,
          "season_now: the next one after an end, the last one when all ended, none without seasons")

    # -- the top earners: the public season_board, the publishable key only, ten rows shown, every earner counted
    code, bv = call("/api/season/board")
    bc = BOARD_CALLS[-1] if BOARD_CALLS else {}
    check(code == 200 and len(BOARD_CALLS) == 1 and bc.get("body") == {"p_kind": "season", "p_limit": 100} and bc.get("apikey") == PUBLISHABLE
          and bc.get("key") is None and bc.get("ua") == "rm-bugdesk", f"the board: season_board {{p_kind season, p_limit 100}}, apikey only, no desk key ({bc})")
    check([r["place"] for r in bv["rows"]] == list(range(1, 11)) and bv["rows"][0] == {"place": 1, "name": "Ann <b>", "amount": 1000}
          and bv["players"] == 12 and bv["earned"] == sum(1000 - i * 10 for i in range(12)) and bv["more"] is False and bv["problem"] is None,
          f"ten rows shown (place, name, amount only), twelve earners counted, a 0 and a bad row dropped ({bv['players']}, {bv['earned']})")
    check(KEY not in json.dumps(bv) and "4f1c2a7e" not in json.dumps(bv), "the board gives the page no key and no player ids")
    call("/api/season/board")
    check(len(BOARD_CALLS) == 1, "read again within 60 seconds: no call")
    call("/api/season/board?refresh=1")
    check(len(BOARD_CALLS) == 2, "Refresh: read now")
    BOARD["status"] = 500
    code, bv = call("/api/season/board?refresh=1")
    check(code == 200 and "500" in (bv["problem"] or "") and len(bv["rows"]) == 10 and bv["read"], f"the board server down: said, the rows kept ({bv['problem']})")
    BOARD["status"] = 0
    code, bv = call("/api/season/board?refresh=1")
    check(bv["problem"] is None, "back up: the problem goes")

    # -- configs/season.json missing: the built-in tiers
    bugdesk.SEASON_JSON = TMP / "nope.json"
    code, v = call("/api/season")
    check([t["id"] for t in v["tiers"]] == ["bronze", "silver", "gold", "platinum", "diamond"] and v["rules"]["review_run"] == 1000000,
          "configs/season.json missing: the built-in tiers and limits")

    # -- the page: the tab, its route, its parts and words
    page = (HERE / "index.html").read_text(encoding="utf-8")
    for want in ('data-sec="season"', 'id="seasoncount"', 'id="sec-season"', "if (h === 'season') return openSeason();",
                 "$('#sec-season').hidden = sec !== 'season';", "if (S.sec === 'season') return loadSeason(true);",
                 "Takes back this season's Bounty and items and hides this season's runs. Past seasons stay.",
                 "'Runs to review'", "'Players'", "'Payments'", "'Supporters'", "'Pay it'", "'Refuse…'", "'Assign'", "'Refund…'", "'Ignore'",
                 "Unclaim", "'/api/season/players'", "S.sec === 'season') loadSeason(false); }, 60000)",
                 "'/api/season/board'", "'Nothing needs you'", "'Top earners'", "'Needs you'", 'data-sv="overview"', 'data-sv="held"',
                 "seasonView('held')", "seasonView('payments')", "'Approve'", "'Hide run…'", "'Block player…'",
                 "location.hash = 'boards/suspicious'"):
        check(want in page, f"the page has {want!r}")
    # Fair play moved to the Boards tab (the Interactive Leaderboard workshop, 2026-12-19): boards.js has its view.
    check('data-sv="fair"' not in page and "seasonView('fair')" not in page, "Fair play is no Season view any more")
    bjs = (HERE / "boards.js").read_text(encoding="utf-8")
    for want in ("'Check the season again'", "'Held for a look'", "'Reports'", "sFairRun(r)", "sReport(rep)", "'review_fine'", "'review_hold'"):
        check(want in bjs, f"boards.js has {want!r}")
    check(page.count('data-sec="') == 10 and "repeat(10, minmax(0, 1fr))" in page, "ten tabs, and the phone's tab bar is ten wide")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"\n{'ALL PASS' if not FAILS else str(len(FAILS)) + ' FAILED'}")
sys.exit(1 if FAILS else 0)
