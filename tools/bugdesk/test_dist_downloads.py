"""Rogue Desk's package downloads (Package view's files, /api/dist/<name>): every zip the desk lists for a version downloads,
the tester builds' -TesterBuild zips included (2026-12-09: the user's "file wasn't available on site" for 0.3.7b, whose capital
letters the download check refused), and nothing else in or outside dist/ does. Runs on a dist/ folder of its own.

    python tools/bugdesk/test_dist_downloads.py   prints each check; exit 0 when all pass
"""
from __future__ import annotations

import shutil
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import bugdesk  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def downloads(name: str) -> bool:
    try:
        path, _ = bugdesk.dist_download(name)
        return path.name == name
    except bugdesk.DeskError:
        return False


tmp = Path(tempfile.mkdtemp(prefix="rm-dist-test-"))
try:
    dist = tmp / "dist"
    dist.mkdir()
    (tmp / "outside.zip").write_bytes(b"PK")
    bugdesk.DIST = dist
    made = ["RogueMercenaries-0.3.7a.zip", "RogueMercenaries-0.3.7a-unlocked-plugin.zip", "RogueMercenaries-0.3.7a-installer.zip",
            "RogueMercenaries-0.3.7b-TesterBuild.zip", "RogueMercenaries-0.3.7b-TesterBuild-plugin.zip",
            "RogueMercenaries-0.3.7b-TesterBuild-unlocked.zip", "RogueMercenaries-0.3.7b-TesterBuild-unlocked-plugin.zip",
            "RogueMercenaries-0.3.7b-tests.txt", "RogueMercenaries-0.3.7b-tests-dev.md"]
    for n in made:
        (dist / n).write_bytes(b"PK\x05\x06" + b"\0" * 18)
    others = ["RogueMercenaries-0.3.7b-TesterBuild.zip.exe", "RogueMercenaries-0.3.7b-Tester_Build.zip", "notes.txt",
              "RogueMercenaries-0.3.7b-notes.txt"]
    for n in others:
        (dist / n).write_bytes(b"x")

    listed = [d["name"] for d in bugdesk.package_downloads("0.3.7b")]
    check(set(listed) == {n for n in made if "0.3.7b" in n}, f"0.3.7b's downloads are its four zips and two lists: {listed}")
    for n in made:
        check(downloads(n), f"{n} downloads")
    for n in others + ["../outside.zip", "RogueMercenaries-0.3.7B-TesterBuild.zip", "RogueMercenaries-0.3.7c-TesterBuild.zip", ""]:
        check(not downloads(n), f"{n or '(no name)'} is refused")
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print(f"{'all passed' if not FAILS else str(len(FAILS)) + ' failed'}")
sys.exit(1 if FAILS else 0)
