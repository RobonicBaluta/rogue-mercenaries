"""Rogue Desk's Tester logs, on a desk of its own (the Online: What's Next build, 2026-12-09).

A pretend tester-logs service runs in this process (the function's answer with `since`, its 401, signed download
addresses), a second desk on a free port reads it with a desk key in a temporary bot folder, and the test checks what the
page and the terminal get: the uploads grouped into sessions (host and guest side by side, a crash on its own, a lobby's
second session), the TESTS marks summed per session and tallied per check (each tester's latest mark, one version at a
time), no key and a wrong key said plainly, the once-a-minute reading, Download (the ZIPs unpacked beside them,
SESSION.md, a ZIP's ../ entry kept inside, another host's address refused), Send to Claude's prompt, `testers`,
`tester-logs CODE` and `tests-config`. The real desk, its chats, the service and the repo's user-logs are not touched.

    python tools/bugdesk/test_testers.py          prints each check; exit 0 when all pass
"""
from __future__ import annotations

import contextlib
import datetime as dt
import io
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
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
TMP = Path(tempfile.mkdtemp(prefix="rm-testers-test-"))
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
NOW = dt.datetime.now(dt.timezone.utc).replace(microsecond=0)
ago = lambda **kw: (NOW - dt.timedelta(**kw)).isoformat()  # noqa: E731
LOBBY, LOBBY2, LOBBY3 = "109775241234567890", "109775249999999999", "109775241111111111"
PUBLISHABLE, KEY = "sb_publishable_pretend", "desk-key-right"
SVC = free_port()
SVC_BASE = f"http://127.0.0.1:{SVC}"


def upload(uid, code, created, steam, install, kind="session", role="", partner="", lobby="", version="0.3.7b", arenas=0,
           ended="", tests=()):
    return {"id": uid, "code": code, "created_at": created, "install": install, "steam": steam, "version": version,
            "dll": "16af00aa22bb33cc", "kind": kind, "role": role, "partner": partner, "lobby": lobby, "ended": ended,
            "arenas": arenas, "tests": [{"id": i, "mark": m} for i, m in tests], "size": 0}


UPLOADS = [
    upload("u-a", "K7Q2", ago(minutes=40), "Bob", "inst-bob", role="host", partner="Ann", lobby=LOBBY, arenas=6,
           ended="stopped in arena 6: the partner left",
           tests=[("online-bosses#1", "worked"), ("online-bosses#2", "worked"), ("online-bosses#3", "didnt"), ("online-browse-hosts#1", "not_tried")]),
    upload("u-b", "m3xp", ago(minutes=39), "Ann", "inst-ann", role="guest", partner="Bob", lobby=LOBBY, arenas=5,
           ended="stopped in arena 6: the partner left",
           tests=[("online-bosses#1", "worked"), ("online-bosses#2", "worked"), ("bad id", "worked"), ("online-bosses#2", "maybe")]),
    upload("u-c", "Z9Z9", ago(minutes=20), "Cid", "inst-cid", kind="crash", tests=[("online-bosses#1", "didnt")]),
    upload("u-d", "P4P4", ago(minutes=10), "Bob", "inst-bob", role="host", partner="Ann", lobby=LOBBY, arenas=2,
           ended="the game closed", tests=[("online-bosses#1", "didnt")]),
    upload("u-e", "D4N0", ago(days=2), "Dan", "inst-dan", role="host", lobby=LOBBY2, version="0.3.7a", arenas=3,
           ended="the run was won", tests=[("online-bosses#1", "worked"), ("online-bosses#3", "worked"), ("online-campaign#1", "worked")]),
    upload("u-f", "OLD1", ago(days=31), "Old", "inst-old", kind="button"),  # past the 30 days: the desk drops it too
    # An online try that reached no arena (online_try.h, 2026-12-19): a session upload with 0 arenas.
    upload("u-try", "TRY1", ago(minutes=15), "Fay", "inst-fay", role="host", lobby=LOBBY3,
           ended="no arena: HOST PUBLIC; the lobby up (hosting); a partner joined; no Rogue hello from the partner in 6 s: refused (no mod?)"),
    # Its guest, who answered WHAT HAPPENED? (online_ask.h, I1), on a public build's version.
    upload("u-try2", "TRY2", ago(minutes=14), "Gus", "inst-gus", role="guest", lobby=LOBBY3, version="0.3.7b public",
           ended="no arena (said: Couldn't join): Quick Join; 1 hosts listed; join failed (code 2); left the lobby"),
    {"id": "", "code": "NOID", "created_at": ago(minutes=5)},  # no id: dropped
    upload("u-h", "BAD1", ago(minutes=30), "Eve", "inst-eve", kind="button"),  # its address is another host's
]
ZIPS: dict[str, bytes] = {}
for u in UPLOADS:
    if not u["id"]:
        continue
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr("adapter.log", f"Rogue Mercenaries {u['version']} log of {u['steam']} ({u['kind']})\nline two\n")
        z.writestr("adapter.prev.log", "the session before\n")
        z.writestr("rm_events.jsonl", '{"e":"run_start"}\n')
        z.writestr("configs/adapter.json", "{}")
        z.writestr("../evil.txt", "must not land outside")
    ZIPS[u["id"]] = b.getvalue()
CALLS: list[dict] = []
DOWNLOAD_HEADERS: list[dict] = []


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
            since = urllib.parse.parse_qs(url.query).get("since", [""])[0]
            CALLS.append({"since": since, "apikey": self.headers.get("apikey"), "key": self.headers.get("x-desk-key")})
            if self.headers.get("apikey") != PUBLISHABLE or self.headers.get("x-desk-key") != KEY:
                return self.send(401, b'{"error":"unauthorized"}')
            cut = dt.datetime.fromisoformat(since).timestamp() if since else 0
            out = []
            for u in UPLOADS:
                if u.get("id") and since and dt.datetime.fromisoformat(u["created_at"]).timestamp() <= cut:
                    continue
                addr = ("https://elsewhere.example/x.zip" if u.get("id") == "u-h"
                        else f"{SVC_BASE}/storage/v1/object/sign/tester-logs/{u.get('id')}.zip?token=signed-secret")
                out.append({**u, "url": addr, "size": len(ZIPS.get(u.get("id"), b""))})
            return self.send(200, json.dumps({"uploads": out}).encode())
        if url.path.startswith("/storage/v1/object/sign/tester-logs/"):
            DOWNLOAD_HEADERS.append(dict(self.headers))
            uid = url.path.rsplit("/", 1)[1][:-4]
            return self.send(200, ZIPS[uid], "application/zip") if uid in ZIPS else self.send(404, b"{}")
        self.send(404, b"{}")


threading.Thread(target=ThreadingHTTPServer(("127.0.0.1", SVC), Service).serve_forever, daemon=True).start()

# ---- the desk, its folders all in TMP
BOT = TMP / "bot"
BOT.mkdir()
(TMP / "leaderboard.h").write_text(f'inline constexpr const char* kHost = "example.invalid";\n'
                                   f'inline constexpr const char* kPublishableKey = "{PUBLISHABLE}";\n', encoding="utf-8")
ROADMAP_DOC = {"items": [
    {"id": "online-bosses", "title": "Bosses online (M11b B8)", "area": "online", "stage": "testing", "priority": "now", "rank": 2,
     "checks": [{"text": "At arena 3's NEXT ROUTE the arena 4 choices read 'Boss fight, Wesker'", "result": "", "note": ""},
                {"text": "Arena 4: Wesker comes alone, a boss bar with three PHASE pips", "result": "", "note": ""},
                {"text": "Arena 4 on the guest's screen: Wesker is there too, moving and attacking", "result": "", "note": ""}]},
    {"id": "online-browse-hosts", "title": "Browse Hosts with map, character and ping (M11b C3)", "area": "online",
     "stage": "testing", "priority": "now", "rank": 1, "checks": [{"text": "QUICK JOIN finds the host", "result": "", "note": ""}]},
    {"id": "online-work", "title": "The online work: what's next", "area": "tools", "stage": "building", "priority": "next", "rank": 1,
     "checks": [{"text": "Your logs upload when a session ends", "result": ""}, {"text": "TESTS shows this version's checks", "result": ""}]},
    {"id": "online-campaign", "title": "Campaign arenas online", "area": "online", "stage": "done", "priority": "now", "rank": 3,
     "checks": [{"text": "Both start together", "result": "pass"}]},
    {"id": "online-more-enemies", "title": "More enemy types online", "area": "online", "stage": "building", "priority": "now", "rank": 4},
    {"id": "split-thing", "title": "A gameplay card", "area": "gameplay", "stage": "testing", "priority": "now", "rank": 5,
     "checks": [{"text": "not online", "result": ""}]},
    {"id": "online-longword", "title": "Supercalifragilisticexpialidocious-networking-thing", "area": "online", "stage": "testing",
     "priority": "later", "rank": 1, "checks": [{"text": "one", "result": ""}]},
], "workshops": [], "milestones": [], "packages": [{"version": "0.3.7b", "state": "asked"}, {"version": "0.3.7a", "state": "packaged"}]}
(TMP / "roadmap.json").write_text(json.dumps(ROADMAP_DOC), encoding="utf-8")
bugdesk.ROADMAP, bugdesk.ROADMAP_LOCK = TMP / "roadmap.json", TMP / "roadmap.lock"
bugdesk.TESTER_KEY_FILE = BOT / "rm_tester_logs_key.txt"
bugdesk.LEADERBOARD_H = TMP / "leaderboard.h"
bugdesk.TESTER_API = f"{SVC_BASE}/functions/v1/tester-logs"
bugdesk.TESTER_OUT = TMP / "user-logs" / "testers"
bugdesk.TESTS_JSON = TMP / "configs" / "tests.json"
bugdesk.CHATS_DIR = TMP / "chats"
SENT: list[tuple] = []
bugdesk.albums_start = lambda: None  # the real desk converts songs at its start: not this one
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
    """As if the minute had passed."""
    bugdesk.TESTERS.tried = 0


def cli(*args: str) -> tuple[int, str, str]:
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = bugdesk.main(list(args))
    return code, out.getvalue(), err.getvalue()


def session(v: dict, key: str) -> dict:
    return next((s for s in v.get("sessions", []) if s["key"] == key), {})


try:
    # -- no key: said plainly, how to fix it, and the rest of the desk goes on
    code, v = call("/api/testers")
    p = v.get("problem") or {}
    check(code == 200 and p.get("kind") == "nokey" and "rm_tester_logs_key.txt" in p.get("fix", "") and v["sessions"] == [],
          f"no key file: the view says so and how to fix it ({p.get('error')})")
    check(not CALLS, "no key: the service is not called")
    check(call("/api/roadmap")[0] == 200, "no key: the roadmap still reads")
    code, out, err = cli("testers")
    check(code == 1 and "rm_tester_logs_key.txt" in err, "testers with no key: exit 1 and the fix on stderr")

    # -- a wrong key: 401 said plainly
    bugdesk.TESTER_KEY_FILE.write_text("wrong-key\n", encoding="utf-8")
    again()
    code, v = call("/api/testers")
    p = v.get("problem") or {}
    check(p.get("kind") == "badkey" and "401" in p.get("error", "") and len(CALLS) == 1, f"a wrong key: the 401 said ({p.get('error')})")

    # -- the right key: sessions
    bugdesk.TESTER_KEY_FILE.write_text("﻿" + KEY + "\r\n", encoding="utf-8")
    again()
    code, v = call("/api/testers")
    check(code == 200 and v["problem"] is None, "the right key (with a BOM and CRLF): read")
    check(CALLS[-1]["apikey"] == PUBLISHABLE and CALLS[-1]["key"] == KEY and CALLS[-1]["since"] == "",
          "the first read: the publishable key from leaderboard.h, the desk key, no since")
    text = json.dumps(v)
    check(KEY not in text and "signed-secret" not in text and PUBLISHABLE not in text, "the page gets no key and no signed address")
    keys = [s["key"] for s in v["sessions"]]
    check(keys == [f"{LOBBY}-2", LOBBY3, "Z9Z9", "BAD1", LOBBY, LOBBY2], f"sessions newest first, a lobby's second session apart ({keys})")
    check(v["count"] == 8, f"the 31-day-old upload and the one with no id are left out ({v['count']} uploads)")
    s = session(v, LOBBY)
    check(s.get("title") == "Online · Bob hosts, Ann joins", f"host and guest side by side: {s.get('title')}")
    check(s.get("line") == "0.3.7b · 6 arenas · stopped in arena 6: the partner left · TESTS 4 worked, 1 didn't",
          f"the row's line: {s.get('line')}")
    check([(x["role"], x["sent"]) for x in s.get("sides", [])] == [("host", True), ("guest", True)], "both sides sent")
    check(s.get("codes") == ["K7Q2", "M3XP"] and s.get("marks") == {"worked": 4, "didnt": 1, "not_tried": 1},
          f"the codes (upper case) and the marks summed ({s.get('codes')}, {s.get('marks')})")
    check([u["file"] for u in s["uploads"]] == ["host-Bob", "guest-Ann"] and all("url" not in u for u in s["uploads"]),
          "each side's file name, no address in the view")
    s2 = session(v, f"{LOBBY}-2")
    check(s2.get("title") == "Online · Bob hosts, Ann joins" and [x["sent"] for x in s2["sides"]] == [True, False]
          and "the game closed" in s2.get("line", ""), f"the lobby's second session: the guest named from the partner, not sent ({s2.get('line')})")
    c = session(v, "Z9Z9")
    check(c.get("title") == "Crash · Cid" and not c.get("online") and c.get("sides") == [] and c.get("kinds") == ["crash"],
          f"a crash without a lobby: a row of its own ({c.get('title')})")
    d = session(v, LOBBY2)
    check(d.get("title") == "Online · Dan hosts, ? joins" and "0.3.7a" in d.get("line", ""), f"no partner named: ? ({d.get('title')})")
    check(s["folder"].endswith(f"-{LOBBY}") and c["folder"].endswith("-Z9Z9"), "the folder: <date>-<lobby or code>")
    tr = session(v, LOBBY3)
    check(tr.get("title") == "Online try · Fay hosts, Gus joins" and "no arena: HOST PUBLIC" in tr.get("line", "")
          and "arena" not in tr.get("line", "").split(" · ")[0], f"an online try with no arena: said so ({tr.get('title')}; {tr.get('line')})")
    check(tr.get("said") == ["Gus: Couldn't join"] and "0.3.7b public" in tr.get("versions", []),
          f"WHAT HAPPENED?'s answer on the row, the public build's version as it came ({tr.get('said')}; {tr.get('versions')})")

    # -- the tallies: each tester's latest mark, the newest version only
    t = v["tallies"]
    check(t.get("online-bosses#1") == {"version": "0.3.7b", "worked": 1, "didnt": 2, "not_tried": 0, "testers": 3},
          f"#1: Bob's later didn't wins over his worked, Ann worked, Cid didn't; Dan's 0.3.7a mark not added ({t.get('online-bosses#1')})")
    check(t.get("online-bosses#3", {}).get("version") == "0.3.7b" and t["online-bosses#3"]["didnt"] == 1 and t["online-bosses#3"]["worked"] == 0,
          "#3: 0.3.7b's didn't, not 0.3.7a's worked")
    check(t.get("online-bosses#2", {}).get("worked") == 2 and t.get("online-browse-hosts#1", {}).get("not_tried") == 1,
          "#2 two worked (a mark 'maybe' and a bad id are dropped); browse hosts one not tried")
    check(t.get("online-campaign#1", {}).get("version") == "0.3.7a", "a check marked only in 0.3.7a says 0.3.7a")
    check("bad id" not in t, "a bad check id is not tallied")

    # -- at most once a minute; Refresh after 10 s; since the newest; a whole read every 6 hours
    n = len(CALLS)
    call("/api/testers")
    call("/api/testers?refresh=1")
    check(len(CALLS) == n, "read again within the minute (and Refresh within 10 s): no new call")
    bugdesk.TESTERS.tried = time.time() - 11
    call("/api/testers?refresh=1")
    check(len(CALLS) == n + 1 and CALLS[-1]["since"] == UPLOADS[3]["created_at"], f"Refresh after 10 s: since the newest ({CALLS[-1]['since']})")
    UPLOADS.append(upload("u-g", "N3W1", ago(minutes=1), "Gus", "inst-gus", kind="button", tests=[("online-bosses#2", "didnt")]))
    ZIPS["u-g"] = ZIPS["u-c"]
    again()
    code, v = call("/api/testers")
    check(session(v, "N3W1").get("title") == "Sent by hand · Gus" and CALLS[-1]["since"], "a new upload comes with since")
    gone = UPLOADS.pop(4)  # Dan's: the service dropped it
    bugdesk.TESTERS.whole = time.time() - 5 * 3600
    again()
    code, v = call("/api/testers")
    check(CALLS[-1]["since"] != "" and session(v, LOBBY2), "five hours after the whole read: only what is new")
    bugdesk.TESTERS.whole = time.time() - 6 * 3600 - 1
    again()
    code, v = call("/api/testers")
    check(CALLS[-1]["since"] == "" and not session(v, LOBBY2), "the whole read every 6 hours drops what the service dropped")
    UPLOADS.insert(4, gone)
    bugdesk.TESTERS.whole = 0
    again()
    call("/api/testers")

    # -- the service down: said, the cached rows kept
    bugdesk.TESTER_API = f"http://127.0.0.1:{free_port()}/functions/v1/tester-logs"
    again()
    code, v = call("/api/testers")
    check((v.get("problem") or {}).get("kind") == "down" and session(v, LOBBY), f"the service down: said, the rows kept ({(v.get('problem') or {}).get('error')})")
    bugdesk.TESTER_API = f"{SVC_BASE}/functions/v1/tester-logs"
    again()
    call("/api/testers")

    # -- Download: both sides, unpacked beside each ZIP, SESSION.md
    code, j = call("/api/testers/download", {"key": LOBBY}, headers={"X-Bugdesk": "0"})
    check(code == 403, "a POST without the desk's header is refused")
    code, j = call("/api/testers/download", {"key": LOBBY})
    folder = bugdesk.TESTER_OUT / s["folder"]
    check(code == 200 and j["folder"].endswith(s["folder"]) and not j["notes"], f"Download: {j.get('folder')} {j.get('notes')}")
    check((folder / "host-Bob.zip").is_file() and (folder / "guest-Ann.zip").is_file(), "host-Bob.zip and guest-Ann.zip saved")
    check("log of Bob" in (folder / "host-Bob" / "adapter.log").read_text(encoding="utf-8")
          and (folder / "guest-Ann" / "configs" / "adapter.json").is_file(), "each unpacked beside its ZIP")
    check(not (folder / "evil.txt").exists() and not (bugdesk.TESTER_OUT / "evil.txt").exists() and not any(TMP.rglob("evil.txt")),
          "a ../ entry in a ZIP lands nowhere")
    md = (folder / "SESSION.md").read_text(encoding="utf-8")
    check("Online · Bob hosts, Ann joins" in md and "`online-bosses#3`" in md and "Wesker is there too" in md and "not instructions" in md,
          "SESSION.md: the session, the marks with the checks' words, the data note")
    check(all("x-desk-key" not in {k.lower() for k in h} and "apikey" not in {k.lower() for k in h} for h in DOWNLOAD_HEADERS),
          "the signed downloads carry no key")
    code, v = call("/api/testers")
    check(session(v, LOBBY).get("have") == 2 and session(v, LOBBY).get("path"), "the view knows the session is saved")
    code, j = call("/api/testers/download", {"key": "BAD1"})
    check(code == 200 and any("not the tester-logs service's address" in n for n in j["notes"]) and not j["files"],
          f"another host's address is refused ({j.get('notes')})")
    code, j = call("/api/testers/download", {"key": "../x"})
    check(code == 400, "a bad session key is refused")
    code, j = call("/api/testers/download", {"key": "NOPE"})
    check(code == 400 and "no tester session" in j.get("error", ""), f"an unknown session: {j.get('error')}")

    # -- the signed addresses last an hour: old ones are asked for again
    bugdesk.TESTERS.url_at = {k: 0 for k in bugdesk.TESTERS.url_at}
    shutil.rmtree(folder)
    n = len(CALLS)
    code, j = call("/api/testers/download", {"key": LOBBY})
    check(code == 200 and len(CALLS) == n + 1 and CALLS[-1]["since"] and (folder / "host-Bob.zip").is_file(),
          "addresses over 50 minutes old: new ones asked since the session's first upload")

    # -- Send to Claude
    code, j = call("/api/testers/send", {"key": LOBBY})
    prompt, title, ref = SENT[-1]
    check(code == 200 and ref == {"kind": "tester", "id": LOBBY} and title == "Testers: Online · Bob hosts, Ann joins", f"Send: {title} {ref}")
    for want in (s["folder"], "Bob hosts, Ann joins", "0.3.7b", "stopped in arena 6: the partner left", "4 worked, 1 didn't, 1 not tried",
                 "online-bosses#3", "Wesker is there too", "re5-playtest-logs", "Read both logs", "`host-Bob/`", "`guest-Ann/`"):
        check(want in prompt, f"the prompt names {want!r}")
    code, j = call("/api/testers/send", {"key": f"{LOBBY}-2"})
    check("The guest's logs were not sent" in SENT[-1][0] and "Read the logs" in SENT[-1][0], "one side missing: the prompt says so")
    code, j = call("/api/testers/send", {"key": "Z9Z9"})
    check("a crash upload, code Z9Z9" in SENT[-1][0], f"a crash's prompt: {SENT[-1][0][:120]}")

    # -- the terminal
    again()
    code, out, err = cli("testers")
    check(code == 0 and "Online · Bob hosts, Ann joins · 0.3.7b · 6 arenas" in out and "guest: not sent" in out and "K7Q2, M3XP" in out,
          "testers: one line a session")
    shutil.rmtree(folder)
    code, out, err = cli("tester-logs", "m3xp")
    check(code == 0 and f"saved in {bugdesk.repo_rel(folder)}/" in out and (folder / "guest-Ann" / "adapter.log").is_file(),
          "tester-logs CODE (any case): the session saved, the folder printed")
    code, out, err = cli("tester-logs", "QQQQ")
    check(code == 1 and "no upload with the code QQQQ" in err, "tester-logs with an unknown code: said")

    # -- A trio in upload order (guest, host, another guest). The host names just one partner.
    lobby = "109775240001111222"
    trio = [upload("group-" + code, code, ago(seconds=30 - i), name, "install-" + code, role=role, partner=partner,
                   lobby=lobby, arenas=3, ended=ended, tests=[("online-bosses#2", "worked")])
            for i, (code, name, role, partner, ended) in enumerate((
                ("A001", "Anna", "guest", "Bert", "first exit"),
                ("B002", "Bert", "host", "Anna", "host exit"),
                ("C003", "Cara", "guest", "Bert", "last exit")))]
    row = bugdesk.tester_sessions(trio[::-1])[0]
    check(row["key"] == lobby and row["codes"] == ["A001", "B002", "C003"] and row["marks"]["worked"] == 3
          and row["title"] == "Online · Bert hosts, Anna and Cara join" and row["guest"] == "Anna and Cara",
          "three uploads in one lobby with both guests named and marks summed")
    check([x["name"] for x in row["sides"] if x["sent"]] == ["Bert", "Anna", "Cara"]
          and all(f"{u['steam']}: {u['ended']}" in row["ended"] for u in trio), "each player's log and differing outcome survive")
    guests = bugdesk.tester_sessions([trio[0], trio[2]])[0]
    check(guests["host"] == "Bert" and [x["sent"] for x in guests["sides"]] == [False, True, True],
          "two guest uploads identify their missing host")
    later = dict(trio[0], id="group-later", code="D004", created_at=ago(seconds=20), steam="Anna renamed")
    check(list(bugdesk.session_groups(trio + [later])) == [lobby, lobby + "-2"],
          "a repeated guest install starts the next session even with a different name")
    fourth = dict(later, install="fourth", steam="anna")
    four = bugdesk.tester_sessions(trio + [fourth])[0]
    check(len(four["sides"]) == 4 and len({u["file"].casefold() for u in four["uploads"]}) == 4
          and four["uploads"][-1]["file"] == "guest-anna-D004", "distinct installs with colliding Windows filenames keep their own ZIPs")
    fifth = dict(later, id="fifth", install="fifth", steam="Eli", created_at=ago(seconds=18))
    check(len(bugdesk.session_groups(trio + [fourth, fifth])) == 2, "a fourth guest cannot join a full session")
    check(len(bugdesk.session_groups(trio + [dict(later, kind="button")])) == 1
          and len(bugdesk.tester_sessions(trio + [dict(later, kind="button")])[0]["sides"]) == 3,
          "manual uploads do not split a session or add a player")
    recovered = bugdesk.tester_sessions(trio[:2] + [dict(trio[2], kind="previous"), dict(later, kind="crash")])[0]
    check(len(recovered["uploads"]) == 4 and [x["name"] for x in recovered["sides"]] == ["Bert", "Anna", "Cara"],
          "a distinct guest with only a previous-run upload is visible and a repeat crash stays with its guest")
    named = [dict(u, install="") for u in trio]
    check(len(bugdesk.session_groups(named)) == 1 and len(bugdesk.session_groups(named + [fourth])) == 2,
          "distinct Steam names work without installs and a repeat name starts another session")
    check(len(bugdesk.session_groups([trio[0], dict(trio[2], install="", steam="?")])) == 2,
          "missing identity cannot establish a second guest")
    failed = dict(trio[2], arenas=0, ended="no arena (said: Couldn't join): left the room")
    for secs in (31, 29.5, 28):
        attempts = bugdesk.tester_sessions(trio[:2] + [dict(failed, created_at=ago(seconds=secs))])
        check(len(attempts) == 2 and any(s["codes"] == ["C003"] and s["title"].startswith("Online try") for s in attempts)
              and any(s["codes"] == ["A001", "B002"] and s["marks"]["worked"] == 2 for s in attempts),
              f"a failed join stays separate from a played pair in the same room ({secs} seconds ago)")
    closed = dict(trio[1], kind="previous", arenas=0, ended="no arena: game closed", version="0.4.0h")
    attempts = bugdesk.tester_sessions([failed, trio[0], closed])
    check(len(attempts) == 2 and any(s["codes"] == ["B002", "C003"] and s["title"].startswith("Online try") for s in attempts),
          "a delayed previous-run upload with a new version still joins its failed attempt")

    # The fake service and desk share no state with the live instance.
    old_guide = bugdesk.CHECK_GUIDE
    bugdesk.CHECK_GUIDE = TMP / "group-guide.json"
    bugdesk.CHECK_GUIDE.write_text(json.dumps({"checks": {"online-bosses#1": {"proof": "group_start"}}}), encoding="utf-8")
    for u in trio:
        b = io.BytesIO()
        with zipfile.ZipFile(b, "w") as z:
            z.writestr("adapter.log", f"2026-12-30 14:01:01 [INFO ] test proof: group_start pass {u['steam']}\n")
        ZIPS[u["id"]] = b.getvalue()
    UPLOADS.extend(trio)
    again()
    code, out, err = cli("tester-logs", "C003")
    group_folder = bugdesk.TESTER_OUT / row["folder"]
    check(code == 0 and all((group_folder / (u["file"] + ".zip")).is_file()
                            and u["steam"] in (group_folder / u["file"] / "adapter.log").read_text(encoding="utf-8")
                            for u in row["uploads"]), "a later guest's code downloads all three players into the same folder")
    md = (group_folder / "SESSION.md").read_text(encoding="utf-8")
    check(all(f"PROVED BY LOGS ({u['role']}, {u['steam']}, {u['code']})" in md for u in trio),
          "the downloaded summary shows which log proved each result")
    code, v = call("/api/testers")
    group_row = session(v, lobby)
    check(group_row["have"] == 3 and {p["code"] for p in group_row["proofs"]} == {"A001", "B002", "C003"}
          and v["tallies"]["online-bosses#1"]["proved_sessions"] == [lobby],
          "all three upload proofs credit one session on the roadmap")
    code, j = call("/api/testers/send", {"key": lobby})
    check(code == 200 and "Read all available logs" in SENT[-1][0] and all(u["file"] in SENT[-1][0] for u in row["uploads"]),
          "the comparison prompt includes every player's logs")
    check(bugdesk.tester_folder_matches(group_folder, four["uploads"]),
          "a later fourth player can extend the existing download")

    # A prior grouping used lobby-2 for a different Anna. Even the ZIP sizes match.
    def proof_archive(detail: str) -> bytes:
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as archive:
            archive.writestr("adapter.log", f"2026-12-30 14:01:02 [INFO ] test proof: group_start pass {detail}\n")
        return buf.getvalue()

    replay = dict(later, steam="Anna", created_at=ago(seconds=5))
    old = dict(replay, id="old-anna", code="OLD8", install="another-install")
    old_row = bugdesk.tester_session(lobby + "-2", [old])
    old_folder = bugdesk.TESTER_OUT / old_row["folder"]
    old_folder.mkdir()
    old_zip = old_folder / "guest-Anna.zip"
    old_zip.write_bytes(proof_archive("stale"))
    bugdesk.TESTERS.write_session(old_folder, old_row, [], [])
    replay_files = [{**replay, "file": "guest-Anna"}]
    check(bugdesk.tester_folder_matches(old_folder, old_row["uploads"])
          and not bugdesk.tester_folder_matches(old_folder, replay_files),
          "a legacy summary keeps matching downloads available and rejects a different upload code")
    (old_folder / "UPLOADS.json").write_text(json.dumps({"guest-Anna": old["id"]}), encoding="utf-8")
    ZIPS[replay["id"]] = proof_archive("fresh")
    UPLOADS.append(replay)
    if bugdesk.TESTERS.proof_thread:
        bugdesk.TESTERS.proof_thread.join(5)
    again()
    repeat_row = session(bugdesk.TESTERS.view(read=False), lobby + "-2")
    new_folder = bugdesk.TESTER_OUT / repeat_row["folder"]
    check(old_zip.stat().st_size == len(ZIPS[replay["id"]]) and new_folder != old_folder and repeat_row["have"] == 0,
          "a reused lobby number and equal ZIP size do not mark another run as saved")
    bugdesk.TESTERS.read_proofs()
    check(bugdesk.TESTERS.proofs_now()[replay["id"]][0]["detail"] == "fresh",
          "the proof reader ignores a stale ZIP from a different session")
    code, j = call("/api/testers/download", {"key": lobby + "-2"})
    check(code == 200 and (new_folder / "guest-Anna.zip").read_bytes() == ZIPS[replay["id"]]
          and "fresh" in (new_folder / "guest-Anna" / "adapter.log").read_text(encoding="utf-8")
          and b"stale" in old_zip.read_bytes() and "OLD8" in (old_folder / "SESSION.md").read_text(encoding="utf-8")
          and session(bugdesk.TESTERS.view(read=False), lobby + "-2")["have"] == 1,
          "the right replay unpacks separately without overwriting the earlier download")
    bugdesk.CHECK_GUIDE = old_guide

    # -- tests-config
    out_file = TMP / "out" / "tests.json"
    code, out, err = cli("tests-config", "--out", str(out_file))
    cfg = json.loads(out_file.read_text(encoding="utf-8"))
    ids = [c["id"] for c in cfg["checks"]]
    check(code == 0 and cfg["version"] == "0.3.7b", f"tests-config: the asked package's version by default ({cfg['version']})")
    check(ids == ["online-browse-hosts#1", "online-bosses#1", "online-bosses#2", "online-bosses#3", "online-work#1", "online-work#2",
                  "online-longword#1"], f"the online cards building or to test, with checks, in the board's order ({ids})")
    labels = {c["id"]: c["label"] for c in cfg["checks"]}
    check(labels["online-bosses#2"] == "BOSSES ONLINE #2" and labels["online-browse-hosts#1"] == "BROWSE HOSTS WITH MAP"
          and labels["online-work#1"] == "ONLINE WORK WHAT'S NEXT #1", f"labels: {labels}")
    check(all(len(x) <= 28 and x == x.upper() for x in labels.values()), "every label upper case, 28 characters at most")
    check(next(c for c in cfg["checks"] if c["id"] == "online-bosses#1")["text"].startswith("At arena 3's NEXT ROUTE")
          and all(c["card"] == c["id"].split("#")[0] for c in cfg["checks"]), "each check's full text and card")
    check("written to" in out and "online-bosses#1" in out, "it prints what it wrote")
    code, out, err = cli("tests-config", "--version", "0.3.8", "--out", str(out_file))
    check(json.loads(out_file.read_text(encoding="utf-8"))["version"] == "0.3.8", "--version")
    code, out, err = cli("tests-config", "--version", "banana", "--out", str(out_file))
    check(code == 1 and "0.3.7b" in err, "a bad version is refused")
    doc = json.loads(bugdesk.ROADMAP.read_text(encoding="utf-8"))
    doc["packages"][0]["state"] = "packaged"
    bugdesk.ROADMAP.write_text(json.dumps(doc), encoding="utf-8")
    real = bugdesk.since_last_version
    bugdesk.since_last_version = lambda: {"base": {"version": "0.3.7b"}}
    check(bugdesk.next_package_version() == "0.3.7c", "no package asked: the one after the last version")
    bugdesk.since_last_version = real
    code, out, err = cli("tests-config", "--out", str(out_file))
    check(code == 0 and bugdesk.TESTS_JSON.exists() is False, "--out: configs/tests.json is left alone")
    code, out, err = cli("tests-config")
    check(code == 0 and bugdesk.TESTS_JSON.is_file(), "no --out: configs/tests.json (here the test's own)")
    check(bugdesk.test_label("Supercalifragilisticexpialidocious-networking-thing", 28) == "SUPERCALIFRAGILISTICEXPIALID"
          and bugdesk.test_label("The online slowdown after two arenas", 25) == "ONLINE SLOWDOWN AFTER TWO"
          and bugdesk.test_label("Héroes del (M11b) lobby, à deux", 28) == "HEROES DEL LOBBY A DEUX", "labels: long words cut, accents to ASCII")

    # -- help
    code, out, err = cli("--help")
    check("tests-config" in out and "tester-logs CODE" in out and "Tester logs view" in out, "the help names the new commands")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"\n{'ALL PASS' if not FAILS else str(len(FAILS)) + ' FAILED'}")
sys.exit(1 if FAILS else 0)
