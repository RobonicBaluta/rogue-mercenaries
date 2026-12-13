"""Rogue Desk's Moves view, end to end, on a desk of its own (the card moves-previewed-on-the-real-model, 2026-12-13).

A second desk runs in this process on a free port with RM_MOVES_ROOT in a temporary folder holding two clips as
scripts/move_clip.py writes them (TAG.mp4, TAG.jpg, TAG.json), one facts file without its video and a stray file. The
test talks to it over HTTP as the page does: the list (newest first, facts kept, the half clip left out), the video and
poster with their types and byte ranges, names outside the folder refused, Remove (only with the page's header). The
real desk and build/moves are not touched.

    python tools/bugdesk/test_moves.py          prints each check; exit 0 when all pass
"""
from __future__ import annotations

import json
import os
import socket
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
TMP = Path(tempfile.mkdtemp(prefix="rm-moves-test-"))
os.environ["RM_MOVES_ROOT"] = str(TMP)  # before bugdesk is imported
sys.path.insert(0, str(HERE))
import bugdesk  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def clip(tag: str, made: str, title: str, video: bool = True) -> bytes:
    facts = {"tag": tag, "title": title, "character": "Wesker", "model": "pawn\\pl\\pl15\\model\\pl1500",
             "arc": "uPl03WeskerCos1.arc", "list": "pawn\\pl\\pl00\\motion\\pl03action", "motions": [10],
             "names": [title], "frames": [96], "seconds": 1.6, "fps": 30, "fit": [1.0], "leg_miss_cm": 0.0,
             "camera": "fixed", "travel_m": 0.4, "size": [480, 480], "arm": None, "made": made,
             "command": f"python scripts/move_clip.py wesker 0x0a --name {tag}", "render_seconds": 6.0,
             "checks": [["x.check00.jpg", 0]]}
    (TMP / f"{tag}.json").write_text(json.dumps(facts), encoding="utf-8")
    body = b"\x00\x00\x00\x18ftypmp42" + bytes(range(256)) * 8
    if video:
        (TMP / f"{tag}.mp4").write_bytes(body)
        (TMP / f"{tag}.jpg").write_bytes(b"\xff\xd8\xff\xe0" + b"jpeg")
    return body


VIDEO = clip("wesker-pl03action-0a", "2026-12-13T10:00:00", "Panther Fang")
clip("wesker-pl03action-12", "2026-12-13T11:00:00", "Cobra Strike")
clip("half-made", "2026-12-13T12:00:00", "No video yet", video=False)
(TMP / "notes.txt").write_text("not a clip", encoding="utf-8")
(TMP.parent / "outside.mp4").write_bytes(b"outside")

with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    PORT = s.getsockname()[1]
bugdesk.CHATS_DIR = TMP / "chats"
bugdesk.albums_start = lambda: None  # the real desk converts songs at its start: not this one
threading.Thread(target=bugdesk.serve, args=(None, PORT, False), daemon=True).start()
BASE = f"http://127.0.0.1:{PORT}"
for _ in range(100):
    try:
        urllib.request.urlopen(BASE + "/api/moves", timeout=2)
        break
    except (urllib.error.URLError, OSError):
        time.sleep(0.1)


def get(path: str, headers: dict | None = None) -> tuple[int, bytes, dict]:
    req = urllib.request.Request(BASE + path, headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, r.read(), dict(r.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read(), dict(e.headers)


def post(path: str, body: dict, page: bool = True) -> tuple[int, dict]:
    h = {"Content-Type": "application/json", **({"X-Bugdesk": "1"} if page else {})}
    req = urllib.request.Request(BASE + path, data=json.dumps(body).encode(), headers=h, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        raw = e.read()
        try:
            return e.code, json.loads(raw or b"{}")
        except ValueError:
            return e.code, {"text": raw.decode("utf-8", "replace")}


try:
    code, raw, _ = get("/api/moves")
    view = json.loads(raw)
    tags = [c["tag"] for c in view["clips"]]
    check(code == 200 and tags == ["wesker-pl03action-12", "wesker-pl03action-0a"],
          f"the list: both clips, newest first, the one without a video left out ({tags})")
    first = view["clips"][1]
    check(first["title"] == "Panther Fang" and first["motions"] == [10] and first["poster"] is True and first["kb"] == 2,
          "a clip keeps its facts, says it has a poster and its size")
    check("checks" not in first and "command" in first, "only the facts the page shows go out (the command, not the stills)")

    code, raw, headers = get("/api/moves/file/wesker-pl03action-0a.mp4")
    check(code == 200 and raw == VIDEO and headers.get("Content-Type") == "video/mp4", "the video, whole, as video/mp4")
    code, raw, headers = get("/api/moves/file/wesker-pl03action-0a.mp4", {"Range": "bytes=12-27"})
    check(code == 206 and raw == VIDEO[12:28] and headers.get("Content-Range") == f"bytes 12-27/{len(VIDEO)}",
          "a byte range (the player seeks and loops with them)")
    code, raw, headers = get("/api/moves/file/wesker-pl03action-0a.jpg")
    check(code == 200 and headers.get("Content-Type") == "image/jpeg", "the poster as image/jpeg")
    for bad in ("half-made.json", "notes.txt", "..%2Foutside.mp4", "../outside.mp4", "Wesker.mp4", "half-made.mp4", ".mp4"):
        code, _, _ = get("/api/moves/file/" + bad)
        check(code == 404, f"{bad!r} is refused (404)")

    code, raw, _ = get("/")
    page = raw.decode("utf-8")
    check('data-view="moves"' in page and "function renderMoves" in page and "'moves'" in page,
          "the page has the Moves view on the roadmap's bar")

    code, j = post("/api/moves/remove", {"tag": "wesker-pl03action-12"}, page=False)
    check(code == 403 and (TMP / "wesker-pl03action-12.mp4").exists(), "Remove without the page's header is refused")
    code, j = post("/api/moves/remove", {"tag": "../outside"})
    check(code == 400 and (TMP.parent / "outside.mp4").exists(), "Remove of a name outside the folder is refused")
    code, j = post("/api/moves/remove", {"tag": "wesker-pl03action-12"})
    gone = [p.name for p in TMP.iterdir() if p.name.startswith("wesker-pl03action-12")]
    check(code == 200 and [c["tag"] for c in j["clips"]] == ["wesker-pl03action-0a"] and not gone,
          "Remove deletes the clip's files and answers with the list left")
finally:
    (TMP.parent / "outside.mp4").unlink(missing_ok=True)

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
