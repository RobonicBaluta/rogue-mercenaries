"""Rogue Desk's checks proved by the testers' logs (the Online: The Next Level workshop, T6 "desk", 2026-12-10).

"Each upload is read for the checks its logs prove, and the desk card shows PROVED BY LOGS with the sessions. A failed one
shows FAILED IN LOGS with the line. A check can pass by the logs while the player saw something odd; their DIDN'T still
wins." A pretend tester-logs service runs in this process with uploads whose ZIPs carry `test proof:` lines (as the test
build writes them), a second desk on a free port reads them with a guide of its own, and the test checks: the lines found
in every log of a ZIP once, an older start's lines carried again by a later upload credited only once, each session's
upload itself a LOGS SENT pass, the tallies per check (PROVED BY LOGS with the sessions, FAILED IN LOGS with the line, a
tester's DIDN'T over both), the session rows' proofs, the lines kept in proofs.json and read back by a fresh desk, a ZIP
from another host never fetched, SESSION.md's and Send to Claude's words, and tests-config merging the guide's fields into
the checks. The real desk, its chats, the service and the repo's user-logs are not touched.

    python tools/bugdesk/test_check_proofs.py     prints each check; exit 0 when all pass
"""
from __future__ import annotations

import contextlib
import datetime as dt
import io
import json
import os
import shutil
import socket
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
TMP = Path(tempfile.mkdtemp(prefix="rm-proofs-test-"))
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


def proof(at: str, key: str, verdict: str, detail: str, tid: bool = True) -> str:
    """A line as the adapter's log writes it (log.cpp: the time, the level, the thread, the message)."""
    return f"2026-12-10 {at} [INFO ] " + ("[t01234] " if tid else "") + f"test proof: {key} {verdict} {detail}"


# ---- the pretend service: one lobby played twice by Bob (host) and Ann (guest), a crash, a ZIP on another host
NOW = dt.datetime.now(dt.timezone.utc).replace(microsecond=0)
ago = lambda **kw: (NOW - dt.timedelta(**kw)).isoformat()  # noqa: E731
LOBBY = "109775241234567890"
PUBLISHABLE, KEY = "sb_publishable_pretend", "desk-key-right"
SVC = free_port()
SVC_BASE = f"http://127.0.0.1:{SVC}"

BOB_FIRST = [proof("20:01:02.345", "boss_stage_both", "pass", "the host's arena 4 is Uroboros (stage 103), the guest's the same"),
             proof("20:01:40.002", "relay_measuring", "pass", "Steam's relay network measuring (ok)", tid=False),
             proof("20:01:41.000", "made_up_key", "pass", "a key no check names: not tallied")]
ANN_FIRST = [proof("20:01:03.100", "boss_moves_guest", "fail", "the guest's Uroboros stood still 15 s (seen standing)"),
             proof("20:01:03.100", "boss_moves_guest", "fail", "the guest's Uroboros stood still 15 s (seen standing)"),  # the same line twice
             "2026-12-10 20:01:04.000 [INFO ] [t01234] test proof: Bad Key pass not a proof line",
             "2026-12-10 20:01:05.000 [INFO ] [t01234] the boss bar shows on the guest's screen"]
BOB_SECOND = [proof("20:30:00.500", "boss_stage_both", "pass", "the host's arena 4 is U-8 (stage 304), the guest's the same")]
CRASH = [proof("19:00:00.000", "more_enemies_guest", "fail", "only Majini (uEm10) on the guest's screen after 60 s")]


def upload(uid, code, created, steam, install, kind="session", role="", partner="", lobby="", tests=()):
    return {"id": uid, "code": code, "created_at": created, "install": install, "steam": steam, "version": "0.3.7d",
            "dll": "e1b09e38aabbccdd", "kind": kind, "role": role, "partner": partner, "lobby": lobby, "ended": "the run was won",
            "arenas": 4, "tests": [{"id": i, "mark": m} for i, m in tests], "size": 0}


UPLOADS = [
    upload("u-bob1", "K7Q2", ago(minutes=40), "Bob", "inst-bob", role="host", partner="Ann", lobby=LOBBY,
           tests=[("online-bosses#1", "worked")]),
    upload("u-ann1", "M3XP", ago(minutes=39), "Ann", "inst-ann", role="guest", partner="Bob", lobby=LOBBY,
           tests=[("online-bosses#1", "didnt"), ("online-bosses#2", "worked")]),
    upload("u-crash", "Z9Z9", ago(minutes=30), "Cid", "inst-cid", kind="crash"),
    upload("u-bob2", "P4P4", ago(minutes=10), "Bob", "inst-bob", role="host", partner="Ann", lobby=LOBBY),
    upload("u-far", "FAR1", ago(minutes=5), "Eve", "inst-eve", kind="button"),  # its address is another host's
]
ZIPS: dict[str, bytes] = {}


def zipped(files: dict[str, list[str]]) -> bytes:
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        for name, lines in files.items():
            z.writestr(name, "\r\n".join(["Rogue Mercenaries 0.3.7d", *lines, "the end"]) + "\r\n")
        z.writestr("rm_events.jsonl", '{"e":"run_start","why":"test proof: boss_beaten pass not in a .log"}\n')
    return b.getvalue()


ZIPS["u-bob1"] = zipped({"adapter.log": BOB_FIRST, "adapter.prev.log": []})
ZIPS["u-ann1"] = zipped({"adapter.log": ANN_FIRST})
ZIPS["u-crash"] = zipped({"adapter.log": CRASH})
ZIPS["u-bob2"] = zipped({"adapter.log": BOB_SECOND, "adapter.prev.log": BOB_FIRST})  # the first session's lines again
ZIPS["u-far"] = zipped({"adapter.log": [proof("20:40:00.000", "logs_sent", "pass", "never read")]})
FETCHED: list[str] = []


class Service(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code: int, body: bytes, ctype: str = "application/json") -> None:
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):  # noqa: N802
        url = urllib.parse.urlparse(self.path)
        if url.path == "/functions/v1/tester-logs":
            if self.headers.get("apikey") != PUBLISHABLE or self.headers.get("x-desk-key") != KEY:
                return self.send(401, b'{"error":"unauthorized"}')
            out = [{**u, "size": len(ZIPS[u["id"]]),
                    "url": ("https://elsewhere.example/far.zip" if u["id"] == "u-far"
                            else f"{SVC_BASE}/storage/v1/object/sign/tester-logs/{u['id']}.zip?token=signed")} for u in UPLOADS]
            return self.send(200, json.dumps({"uploads": out}).encode())
        if url.path.startswith("/storage/v1/object/sign/tester-logs/"):
            uid = url.path.rsplit("/", 1)[1][:-4]
            FETCHED.append(uid)
            return self.send(200, ZIPS[uid], "application/zip") if uid in ZIPS else self.send(404, b"{}")
        self.send(404, b"{}")


threading.Thread(target=ThreadingHTTPServer(("127.0.0.1", SVC), Service).serve_forever, daemon=True).start()

# ---- the desk, its folders all in TMP, with a guide of its own
BOT = TMP / "bot"
BOT.mkdir()
(TMP / "leaderboard.h").write_text(f'inline constexpr const char* kHost = "example.invalid";\n'
                                   f'inline constexpr const char* kPublishableKey = "{PUBLISHABLE}";\n', encoding="utf-8")
ROADMAP_DOC = {"items": [
    {"id": "online-bosses", "title": "Bosses online", "area": "online", "stage": "testing", "priority": "now", "rank": 1,
     "checks": [{"text": "Arena 4 is the boss on both screens", "result": ""},
                {"text": "On the guest's screen the boss moves and attacks", "result": ""}]},
    {"id": "online-browse-hosts", "title": "Browse Hosts", "area": "online", "stage": "testing", "priority": "now", "rank": 2,
     "checks": [{"text": "No Runtime Error entering online", "result": ""}]},
    {"id": "online-work", "title": "Online work", "area": "tools", "stage": "building", "priority": "next", "rank": 1,
     "checks": [{"text": "Other enemies than Majini", "result": ""}, {"text": "LOGS SENT and a code", "result": ""},
                {"text": "A check the guide does not cover", "result": ""}]},
], "workshops": [], "milestones": [], "packages": [{"version": "0.3.7e", "state": "asked"}]}
(TMP / "roadmap.json").write_text(json.dumps(ROADMAP_DOC), encoding="utf-8")
GUIDE = {"about": "the test's guide", "checks": {
    "online-bosses#1": {"moment": "boss", "proof": "boss_stage_both"},
    "online-bosses#2": {"moment": "boss", "proof": "boss_moves_guest", "eyes": True, "step": "{boss} moves and attacks on both screens"},
    "online-browse-hosts#1": {"moment": "lobby", "proof": "relay_measuring"},
    "online-work#1": {"moment": "arena", "proof": "more_enemies_guest", "eyes": True, "step": "Other enemies than Majini"},
    "online-work#2": {"moment": "menus", "proof": "logs_sent"},
    "online-gone#1": {"moment": "nowhere", "proof": "Bad Key", "eyes": "yes", "step": 7},  # every field wrong: left out
    "not an id": {"moment": "boss", "proof": "boss_beaten"},
}}
(TMP / "check_guide.json").write_text(json.dumps(GUIDE), encoding="utf-8")
bugdesk.CHECK_GUIDE = TMP / "check_guide.json"
bugdesk.ROADMAP, bugdesk.ROADMAP_LOCK = TMP / "roadmap.json", TMP / "roadmap.lock"
bugdesk.TESTER_KEY_FILE = BOT / "rm_tester_logs_key.txt"
bugdesk.TESTER_KEY_FILE.write_text(KEY + "\n", encoding="utf-8")
bugdesk.LEADERBOARD_H = TMP / "leaderboard.h"
bugdesk.TESTER_API = f"{SVC_BASE}/functions/v1/tester-logs"
bugdesk.TESTER_OUT = TMP / "user-logs" / "testers"
bugdesk.TESTS_JSON = TMP / "configs" / "tests.json"
bugdesk.CHATS_DIR = TMP / "chats"
SENT: list[tuple] = []
bugdesk.albums_start = lambda: None
bugdesk.hand_to_claude = lambda prompt, title, ref: (SENT.append((prompt, title, ref)), {"prompt": prompt, "opened": True, "chat": None})[1]

PORT = free_port()
threading.Thread(target=bugdesk.serve, args=(None, PORT, False), daemon=True).start()
BASE = f"http://127.0.0.1:{PORT}"
for _ in range(100):
    try:
        urllib.request.urlopen(BASE + "/api/roadmap", timeout=2)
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
        return e.code, json.loads(e.read() or b"{}")


def read_all() -> dict:
    """The view once the background reader has read every upload it can."""
    call("/api/testers")
    t = bugdesk.TESTERS.proof_thread
    if t:
        t.join(20)
    return call("/api/testers")[1]


def session(v: dict, key: str) -> dict:
    return next((s for s in v.get("sessions", []) if s["key"] == key), {})


try:
    # -- the guide: each field checked, a bad entry's fields left out
    g = bugdesk.load_guide()
    check(g.get("online-bosses#2") == {"moment": "boss", "proof": "boss_moves_guest", "eyes": True, "step": "{boss} moves and attacks on both screens"},
          f"the guide reads a check's moment, proof, eyes and step ({g.get('online-bosses#2')})")
    check(g.get("online-gone#1") == {} and "not an id" not in g, "a wrong moment, key, eyes or step is left out; a bad id is no check")
    check(bugdesk.load_guide(TMP / "missing.json") == {}, "no guide file: no guide")
    check(bugdesk.proof_keys(g).get("logs_sent") == ["online-work#2"], "each proof key names its checks")

    # -- the lines in a ZIP: every .log, each line once, only real proof lines
    got = bugdesk.proofs_in_zip(ZIPS["u-ann1"])
    check([(p["key"], p["pass"]) for p in got] == [("boss_moves_guest", False)],
          f"a line twice counts once; a bad key, a plain line and a .jsonl's words are not proofs ({[(p['key'], p['pass']) for p in got]})")
    check(got[0]["at"] == "2026-12-10 20:01:03.100" and got[0]["detail"] == "the guest's Uroboros stood still 15 s (seen standing)"
          and got[0]["line"].startswith("2026-12-10 20:01:03.100 [INFO ] [t01234] test proof: boss_moves_guest fail"),
          "a proof's time, detail and whole line (its CRLF gone)")
    got = bugdesk.proofs_in_zip(ZIPS["u-bob2"])
    check([p["key"] for p in got] == ["boss_stage_both", "boss_stage_both", "relay_measuring", "made_up_key"],
          f"adapter.log and adapter.prev.log both read; a line without its thread still read ({[p['key'] for p in got]})")
    path = TMP / "one.zip"
    path.write_bytes(ZIPS["u-crash"])
    check([p["key"] for p in bugdesk.proofs_in_zip(path)] == ["more_enemies_guest"], "a ZIP on disk reads as its bytes do")

    # -- the desk: the uploads read in the background, the far one never fetched
    v = read_all()
    check(v["problem"] is None and v["count"] == 5, f"the service read ({v['count']} uploads)")
    check(sorted(FETCHED) == ["u-ann1", "u-bob1", "u-bob2", "u-crash"], f"each upload's ZIP fetched once, the other host's never ({sorted(FETCHED)})")
    check(v.get("logs") == {"read": 4, "waiting": 1}, f"the view counts the logs read and waiting ({v.get('logs')})")
    check("u-far" in bugdesk.TESTERS.proof_failed and "not the tester-logs service's address" in bugdesk.TESTERS.proof_failed["u-far"][1],
          "another host's address is refused before any request")
    text = json.dumps(v)
    check("signed" not in text and KEY not in text, "the page gets no key and no signed address")

    # -- the tallies: PROVED BY LOGS with the sessions, FAILED IN LOGS with the line, a tester's DIDN'T over both
    t = v["tallies"]
    b1 = t.get("online-bosses#1", {})
    check(b1.get("proved") == 2 and b1.get("proved_sessions") == [LOBBY, f"{LOBBY}-2"] and b1.get("failed") == 0,
          f"#1 proved in both sessions; Bob's second upload carries the first session's line again but it counts once ({b1})")
    check(b1.get("didnt") == 1 and b1.get("verdict") == "didnt", f"#1: Ann's DIDN'T wins over the logs' pass ({b1.get('verdict')})")
    b2 = t.get("online-bosses#2", {})
    check(b2.get("failed") == 1 and b2.get("verdict") == "failed" and b2.get("worked") == 1
          and "test proof: boss_moves_guest fail" in b2.get("failed_lines", [{}])[0].get("line", "")
          and b2["failed_lines"][0]["side"] == "guest" and b2["failed_lines"][0]["steam"] == "Ann",
          f"#2: Ann marked worked but her log failed it: FAILED IN LOGS with the line and the side ({b2.get('verdict')})")
    bh = t.get("online-browse-hosts#1", {})
    check(bh == {"version": "0.3.7d", "worked": 0, "didnt": 0, "not_tried": 0, "testers": 0, "proved": 1, "proved_sessions": [LOBBY],
                 "failed": 0, "failed_lines": [], "verdict": "proved"}, f"a check no tester marked, proved by the logs alone ({bh})")
    w1 = t.get("online-work#1", {})
    check(w1.get("failed") == 1 and w1["failed_lines"][0]["session"] == "Z9Z9" and w1["failed_lines"][0]["side"] == "crash",
          f"a crash upload's line counts, credited to its own row ({w1.get('failed_lines')})")
    w2 = t.get("online-work#2", {})
    check(w2.get("proved") == 3 and w2.get("proved_sessions") == [LOBBY, f"{LOBBY}-2", "FAR1"] and w2.get("verdict") == "proved",
          f"LOGS SENT: each session's upload and SEND LOGS NOW's is itself the proof (the service holds it, read or not); a crash's is not ({w2})")
    check("online-work#3" not in t and not any("made_up_key" in json.dumps(x) for x in t.values()),
          "a check without a guide entry and a key no check names: no tally")

    # -- the session rows
    s1 = session(v, LOBBY)
    check(s1.get("proved") == 3 and s1.get("failed") == 1, f"the first session: 3 checks proved, 1 failed ({s1.get('proved')}, {s1.get('failed')})")
    rows = [(r["check"], r["pass"], r["side"]) for r in s1.get("proofs", [])]
    check(rows == [("online-bosses#1", True, "host"), ("online-bosses#2", False, "guest"), ("online-browse-hosts#1", True, "host"),
                   ("online-work#2", True, "host"), ("online-work#2", True, "guest")], f"its proofs by check, each side named ({rows})")
    s2 = session(v, f"{LOBBY}-2")
    check([(r["check"], r["pass"]) for r in s2.get("proofs", [])] == [("online-bosses#1", True), ("online-work#2", True)],
          "the second session: only its own new line and its upload")
    check(bugdesk.check_verdict({"didnt": 1, "failed": 1, "proved": 3}) == "didnt" and bugdesk.check_verdict({"failed": 1, "proved": 3}) == "failed"
          and bugdesk.check_verdict({"proved": 1, "worked": 2}) == "proved" and bugdesk.check_verdict({"worked": 1}) == "worked"
          and bugdesk.check_verdict({}) == "", "the verdict: didn't, then failed, then proved, then worked")

    # -- kept in proofs.json; a fresh desk reads it back and fetches nothing
    kept = json.loads((bugdesk.TESTER_OUT / "proofs.json").read_text(encoding="utf-8"))
    check(sorted(kept["uploads"]) == ["u-ann1", "u-bob1", "u-bob2", "u-crash"] and kept["uploads"]["u-crash"][0]["key"] == "more_enemies_guest",
          "the lines kept in user-logs/testers/proofs.json, by upload")
    n = len(FETCHED)
    fresh = bugdesk.TesterLogs()
    fresh.merge(fresh.get(), True)
    check(fresh.unread() == [] or [u["id"] for u in fresh.unread()] == ["u-far"], "a fresh desk: only the far upload is still unread")
    check(bugdesk.tester_tallies(fresh.all(), fresh.credited(), bugdesk.load_guide()) == t and len(FETCHED) == n,
          "the same tallies from the kept lines, nothing fetched again")
    old = bugdesk.tester_tallies(fresh.all())
    check(old.get("online-bosses#1") == {"version": "0.3.7d", "worked": 1, "didnt": 1, "not_tried": 0, "testers": 2},
          "without proofs the tally is the marks alone, as before")

    # -- each ZIP fetched once (the user, 2026-12-21: "high egress usage lately, fix"): the reader's copy serves the Download
    zips = bugdesk.TESTER_OUT / "zips"
    check(sorted(p.name for p in zips.iterdir()) == ["u-ann1.zip", "u-bob1.zip", "u-bob2.zip", "u-crash.zip"],
          f"the reader keeps the ZIPs it fetched ({sorted(p.name for p in zips.iterdir())})")
    n = len(FETCHED)
    code, j = call("/api/testers/download", {"key": f"{LOBBY}-2"})
    check(code == 200 and len(j["files"]) == 1 and not j["notes"] and len(FETCHED) == n and not (zips / "u-bob2.zip").exists(),
          f"a Download takes the kept copy, nothing fetched ({j.get('files')}, {FETCHED[n:]})")
    (zips / "u-crash.zip").write_bytes(b"PK cut short")
    code, j = call("/api/testers/download", {"key": "Z9Z9"})
    check(code == 200 and j["files"][0]["files"] == 2 and FETCHED[n:] == ["u-crash"], f"a kept copy of another size is fetched again ({FETCHED[n:]})")
    os.utime(zips / "u-ann1.zip", (time.time() - bugdesk.ZIP_KEEP - 60,) * 2)
    bugdesk.TESTERS.drop_old_zips()
    check(not (zips / "u-ann1.zip").exists() and (zips / "u-bob1.zip").exists(), "a kept ZIP nobody downloaded in a week goes, a newer one stays")
    check(not list(bugdesk.TESTER_OUT.rglob("*.part")), "no part of a fetch is left")
    late = bugdesk.TesterLogs()
    late.merge(late.get(), True)
    late.whole = time.time() - 2 * 3600
    late.url_at = {k: 0 for k in late.url_at}
    check(late.whole_due(), "an unread upload whose address ran out: everything read again after an hour")
    late.proofs["u-far"] = []
    check(not late.whole_due(), "... and with every upload read, not before 6 hours")
    fresh.proof_thread = None
    fresh.tried = 0
    fresh.view(read=False)
    check(fresh.proof_thread is None, "the terminal's list starts no reader")

    # -- SESSION.md and Send to Claude
    code, j = call("/api/testers/download", {"key": LOBBY})
    md = (bugdesk.TESTER_OUT / s1["folder"] / "SESSION.md").read_text(encoding="utf-8")
    check(code == 200 and "## What the logs prove" in md and "`online-bosses#2` FAILED IN LOGS (guest, Ann)" in md
          and "test proof: boss_moves_guest fail" in md and "`online-bosses#1` PROVED BY LOGS (host, Bob)" in md,
          "SESSION.md lists each proof with its side and line")
    code, j = call("/api/testers/send", {"key": LOBBY})
    prompt = SENT[-1][0]
    check(code == 200 and "The logs failed online-bosses#2 (guest:" in prompt and "stood still 15 s" in prompt,
          "Send to Claude names the check the logs failed and its line")

    # -- tests-config: the guide's fields with each check, a check it does not cover left plain
    out_file = TMP / "out" / "tests.json"
    with contextlib.redirect_stdout(io.StringIO()):
        code = bugdesk.main(["tests-config", "--out", str(out_file)])
    cfg = {c["id"]: c for c in json.loads(out_file.read_text(encoding="utf-8"))["checks"]}
    check(code == 0 and cfg["online-bosses#2"].get("moment") == "boss" and cfg["online-bosses#2"].get("proof") == "boss_moves_guest"
          and cfg["online-bosses#2"].get("eyes") is True and cfg["online-bosses#2"].get("step") == "{boss} moves and attacks on both screens",
          "tests-config: a guided check carries its moment, proof, eyes and step")
    check(set(cfg["online-work#3"]) == {"id", "card", "label", "text", "since"} and "eyes" not in cfg["online-bosses#1"],
          "a check the guide does not cover has no guide fields; no eyes unless the guide says so")

    # -- an answer stands until a build changes that part (the user's R1 "once", 2026-12-20): each check's "since"
    def since(version: str) -> dict[str, str]:
        with contextlib.redirect_stdout(io.StringIO()):
            assert bugdesk.main(["tests-config", "--version", version]) == 0
        return {c["id"]: c["since"] for c in json.loads(bugdesk.TESTS_JSON.read_text(encoding="utf-8"))["checks"]}

    def card(cid: str) -> dict:
        return bugdesk.rm_find(bugdesk.load_roadmap(), cid)

    clock = [dt.datetime(2099, 1, 1, tzinfo=dt.timezone.utc)]

    def tick() -> str:  # each time asked, a minute on: what came before what is never the same second
        clock[0] += dt.timedelta(minutes=1)
        return clock[0].isoformat(timespec="seconds")
    bugdesk.now_iso = tick

    first = since("0.9.1")
    check(set(first.values()) == {"0.9.1"}, f"the first sheet: every check since its own version ({first})")
    check(json.loads(bugdesk.TESTS_JSON.read_text(encoding="utf-8")).get("made", "").startswith("2099-01-01T"), "the sheet says when it was made")
    for cid in ("online-bosses", "online-work"):  # the package's notes come after its sheet, and no note at all is no change either
        bugdesk.claude_work(cid, "testing", "In 0.9.1", version="0.9.1")
    second = since("0.9.1a")
    check(set(second.values()) == {"0.9.1"}, f"nothing built: a new package keeps every since ({second})")
    bugdesk.claude_work("online-work", "testing", "the enemies' fix", commit="abc1234")
    third = since("0.9.1b")
    check(all(v == ("0.9.1b" if k.startswith("online-work#") else "0.9.1") for k, v in third.items()),
          f"a card built again asks its checks again, the others stand ({third})")
    check(since("0.9.1b") == third, "written twice for one version: the same")
    with contextlib.redirect_stdout(io.StringIO()) as said:
        code = bugdesk.main(["reask", "online-bosses#2", "--version", "0.9.1c"])
    check(code == 0 and "asked again from 0.9.1c" in said.getvalue() and card("online-bosses")["checks"][1].get("again") == "0.9.1c",
          "reask: another card's build changes what a check looks at")
    fourth = since("0.9.1c")
    check(fourth["online-bosses#2"] == "0.9.1c" and fourth["online-bosses#1"] == "0.9.1" and fourth["online-work#1"] == "0.9.1b",
          f"only that check is asked again ({fourth})")

    texts = [c["text"] for c in card("online-bosses")["checks"]]
    bugdesk.claude_work("online-bosses", "testing", "the same checks handed over again", tests=texts)
    check([c.get("again") for c in card("online-bosses")["checks"]] == [None, "0.9.1c"] + [None] * (len(texts) - 2),
          "a card's checks written again keep their reask")

    def reword(doc):
        bugdesk.rm_find(doc, "online-bosses")["checks"][0]["text"] += " (both PCs)"
    bugdesk.change_roadmap(reword)
    check(since("0.9.1d")["online-bosses#1"] == "0.9.1d", "a check whose words changed is a new question")
    with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        try:
            code = bugdesk.main(["reask", "online-bosses#99"])
        except SystemExit as e:
            code = e.code
    check(code not in (0, None), "reask refuses a check that isn't there")

    # -- the page: the words it shows
    page = (HERE / "index.html").read_text(encoding="utf-8")
    check("PROVED BY LOGS" in page and "FAILED IN LOGS" in page and "a tester's DIDN'T wins" in page and "function tProofs" in page,
          "the page shows PROVED BY LOGS, FAILED IN LOGS and that a DIDN'T wins")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"\n{'ALL PASS' if not FAILS else str(len(FAILS)) + ' FAILED'}")
sys.exit(1 if FAILS else 0)
