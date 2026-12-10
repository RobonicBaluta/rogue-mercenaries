"""The merge gate: a desk chat's work lands on main only after it is built and tested with exactly what main has.

The Next Improvements workshop (2026-12-10, T2 "Merge with a gate"): "Before a chat's work lands, the desk builds it
together with what's already there and runs the tests. A failing merge goes back to that chat, not to you." Desk chats
share the main checkout (and some work in a worktree of their own), so a change can pass its build there only because
another chat's unfinished edit sits beside it, or stop applying because main moved. The gate builds in a worktree of its
own (.claude/worktrees/gate, its build folders kept, so a build is incremental): main's HEAD, plus this chat's change and
nothing else, then scripts/build_core.ps1 (both trees, every test, the stack frames). Green: it commits (or fast-forwards
main). Red: nothing lands, and the chat that ran it gets the failure to fix. One landing at a time (gate.lock).

    python tools/bugdesk/gate.py land -m "message" PATH...   files changed in the main checkout: tested on main alone, then
                                                             committed (only these paths; other chats' edits stay as they are)
    python tools/bugdesk/gate.py land --from REV             a worktree's commits (main..REV): put on main's HEAD, tested,
                                                             then main moves to them (fast-forward)
    python tools/bugdesk/gate.py status                      who holds the gate, and the last landing
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(os.path.abspath(__file__)).parent


def main_checkout(repo: Path) -> Path:
    """Run from a git worktree, the main checkout (bugdesk.py's own rule)."""
    git = repo / ".git"
    if git.is_file():
        m = re.match(r"gitdir:\s*(.+)", git.read_text(encoding="utf-8").strip())
        if m:
            gitdir = Path(m.group(1).strip())
            gitdir = gitdir if gitdir.is_absolute() else (repo / gitdir).resolve()
            if gitdir.parent.name == "worktrees" and gitdir.parent.parent.name == ".git":
                return gitdir.parent.parent.parent
    return repo

REPO = main_checkout(HERE.parents[1])
GATE = REPO / ".claude" / "worktrees" / "gate"
# In the main checkout, whichever copy of gate.py runs (a worktree's own copy too): one gate, one lock.
LOCK = REPO / "tools" / "bugdesk" / "gate.lock"
LAST = REPO / "tools" / "bugdesk" / "gate.last.json"
LOG = GATE / "build" / "gate.log"
TRIES = 3  # main moved under a landing: it is tried again on the new HEAD


class GateError(Exception):
    pass


def git(*args: str, cwd: Path = REPO, check: bool = True) -> str:
    r = subprocess.run(["git", *args], cwd=str(cwd), capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and r.returncode != 0:
        raise GateError(f"git {' '.join(args)}: {(r.stderr or r.stdout).strip()[:800]}")
    return r.stdout.strip()


def say(text: str) -> None:
    print(f"gate: {text}", flush=True)


# ---- one at a time ---------------------------------------------------------------------------------------------------------
def pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    if os.name == "nt":
        import ctypes
        h = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not h:
            return False
        code = ctypes.c_ulong(0)
        ctypes.windll.kernel32.GetExitCodeProcess(h, ctypes.byref(code))
        ctypes.windll.kernel32.CloseHandle(h)
        return code.value == 259  # STILL_ACTIVE
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def take_lock(what: str) -> None:
    told = False
    mine = LOCK.with_name(f"gate.lock.{os.getpid()}")
    unreadable_since = 0.0
    while True:
        # Written whole, then renamed into place (a rename onto a file that exists fails on Windows): a waiter never
        # reads a half-written lock.
        mine.write_text(json.dumps({"pid": os.getpid(), "what": what, "since": time.strftime("%Y-%m-%d %H:%M:%S")}),
                        encoding="utf-8")
        try:
            os.rename(mine, LOCK)
            return
        except FileExistsError:
            mine.unlink(missing_ok=True)
            try:
                text = LOCK.read_text(encoding="utf-8")
                held = json.loads(text)
                unreadable_since = 0.0
            except FileNotFoundError:
                continue  # dropped just now
            except (OSError, ValueError):
                # Unreadable for a minute: a lock from an older gate.py, or a broken one.
                unreadable_since = unreadable_since or time.time()
                if time.time() - unreadable_since > 60:
                    LOCK.unlink(missing_ok=True)
                time.sleep(2)
                continue
            if not pid_alive(int(held.get("pid", 0))):
                # Its landing died with its process; still the same lock (not a new one another waiter just took)?
                try:
                    if LOCK.read_text(encoding="utf-8") == text:
                        LOCK.unlink(missing_ok=True)
                except OSError:
                    pass
                continue
            if not told:
                say(f"waiting: {held.get('what', 'another landing')} holds the gate since {held.get('since', '?')}")
                told = True
            time.sleep(10)


def drop_lock() -> None:
    try:
        held = json.loads(LOCK.read_text(encoding="utf-8"))
        if held.get("pid") == os.getpid():
            LOCK.unlink()
    except (OSError, ValueError):
        pass


# ---- the gate's own worktree -----------------------------------------------------------------------------------------------
def gate_at(rev: str) -> None:
    if not (GATE / ".git").exists():
        GATE.parent.mkdir(parents=True, exist_ok=True)
        say(f"making its worktree {GATE.relative_to(REPO)} (its first build is a whole one)")
        git("worktree", "add", "--detach", str(GATE), rev)
    git("cherry-pick", "--abort", cwd=GATE, check=False)
    git("checkout", "--detach", "--force", rev, cwd=GATE)
    git("clean", "-fdq", cwd=GATE)  # what main doesn't have goes; the ignored build folders stay


def build() -> tuple[bool, str]:
    LOG.parent.mkdir(parents=True, exist_ok=True)
    started = time.time()
    with open(LOG, "w", encoding="utf-8", errors="replace") as log:
        r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(GATE / "scripts" / "build_core.ps1")],
                           cwd=str(GATE), stdout=log, stderr=subprocess.STDOUT)
    text = LOG.read_text(encoding="utf-8", errors="replace")
    keep = [l for l in text.splitlines() if any(k in l for k in ("error C", "error LNK", "FAILED", "tests failed", "failed:",
                                                                     "REQUIRE", "CHECK", "with expansion", "===", "over budget"))]
    summary = "\n".join(keep[-60:])
    say(f"build and tests {'passed' if r.returncode == 0 else 'FAILED'} in {int(time.time() - started)} s (log {LOG})")
    return r.returncode == 0, summary


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else "gone"


def remember(entry: dict) -> None:
    entry["at"] = time.strftime("%Y-%m-%d %H:%M:%S")
    LAST.write_text(json.dumps(entry, indent=1), encoding="utf-8")


# ---- landing files changed in the main checkout ------------------------------------------------------------------------------
def land_paths(paths: list[str], message: str) -> int:
    rel = []
    for p in paths:
        full = (REPO / p).resolve() if not os.path.isabs(p) else Path(p).resolve()
        try:
            r = full.relative_to(REPO.resolve()).as_posix()
        except ValueError:
            raise GateError(f"{p} is not in the main checkout {REPO}")
        if full.is_dir():
            raise GateError(f"{p} is a folder: name its files")
        rel.append(r)
    for attempt in range(1, TRIES + 1):
        base = git("rev-parse", "HEAD")
        gate_at(base)
        tested = {}
        for r in rel:
            src, dst = REPO / r, GATE / r
            if src.is_file():
                dst.parent.mkdir(parents=True, exist_ok=True)
                # A plain copy, its time now: MSBuild rebuilds by time, and the chat's file may be older than the gate's
                # objects of main's version (copy2 kept its time: a change that was never compiled could land).
                shutil.copyfile(src, dst)
                os.utime(dst, None)
            elif dst.exists():
                dst.unlink()
            tested[r] = digest(src)
        changed = git("status", "--porcelain", "--", *rel, cwd=GATE)
        if not changed:
            say("these files are the same as main's: nothing to land")
            return 0
        say(f"main {base[:7]} + {len(rel)} file(s): building and testing (try {attempt})")
        ok, summary = build()
        if not ok:
            remember({"result": "failed", "paths": rel, "base": base, "message": message})
            print(summary)
            say("NOT LANDED: fix what failed above (it fails on main's HEAD with only your files), then land again")
            return 1
        if git("rev-parse", "HEAD") != base:
            say("main moved during the build: again on the new HEAD")
            continue
        moved = [r for r in rel if digest(REPO / r) != tested[r]]
        if moved:
            raise GateError(f"changed again during the build (land again when they're done): {', '.join(moved)}")
        git("add", "-A", "--", *rel)
        git("commit", "-q", "-m", message, "--only", "--", *rel)
        head = git("rev-parse", "--short", "HEAD")
        remember({"result": "landed", "commit": head, "paths": rel, "base": base, "message": message.splitlines()[0]})
        say(f"landed {head}: {message.splitlines()[0]}")
        return 0
    raise GateError(f"main kept moving: {TRIES} tries")


# ---- landing a worktree's commits ----------------------------------------------------------------------------------------------
def land_from(rev: str) -> int:
    tip = git("rev-parse", rev)
    for attempt in range(1, TRIES + 1):
        base = git("rev-parse", "HEAD")
        commits = git("rev-list", "--reverse", f"{base}..{tip}").split()
        if not commits:
            say(f"{rev} has nothing main lacks")
            return 0
        gate_at(base)
        if git("merge-base", base, tip) != base:
            r = subprocess.run(["git", "cherry-pick", *commits], cwd=str(GATE), capture_output=True, text=True, encoding="utf-8",
                               errors="replace")
            if r.returncode != 0:
                clash = git("diff", "--name-only", "--diff-filter=U", cwd=GATE, check=False)
                git("cherry-pick", "--abort", cwd=GATE, check=False)
                remember({"result": "clash", "from": rev, "base": base, "files": clash.split()})
                say(f"NOT LANDED: {len(commits)} commit(s) of {rev} don't apply on main {base[:7]}; they clash in: {clash or '?'}")
                say("merge main into your work (or redo the change on main's HEAD), then land again")
                return 1
        else:
            git("checkout", "--detach", "--force", tip, cwd=GATE)
        say(f"main {base[:7]} + {len(commits)} commit(s) of {rev}: building and testing (try {attempt})")
        ok, summary = build()
        if not ok:
            remember({"result": "failed", "from": rev, "base": base})
            print(summary)
            say("NOT LANDED: fix what failed above (your commits on main's HEAD), then land again")
            return 1
        if git("rev-parse", "HEAD") != base:
            say("main moved during the build: again on the new HEAD")
            continue
        landed = git("rev-parse", "HEAD", cwd=GATE)
        r = subprocess.run(["git", "merge", "--ff-only", landed], cwd=str(REPO), capture_output=True, text=True, encoding="utf-8",
                           errors="replace")
        if r.returncode != 0:
            raise GateError("main's checkout could not move (an edit there in the same files?): " + (r.stderr or r.stdout).strip()[:600])
        head = git("rev-parse", "--short", "HEAD")
        remember({"result": "landed", "commit": head, "from": rev, "base": base, "commits": len(commits)})
        say(f"landed: main is {head} ({len(commits)} commit(s) of {rev})")
        return 0
    raise GateError(f"main kept moving: {TRIES} tries")


def status() -> int:
    if LOCK.exists():
        try:
            held = json.loads(LOCK.read_text(encoding="utf-8"))
            alive = pid_alive(int(held.get("pid", 0)))
            say(f"held by {held.get('what')} since {held.get('since')}" + ("" if alive else " (its process is gone)"))
        except (OSError, ValueError):
            say("a lock file that can't be read")
    else:
        say("free")
    if LAST.exists():
        say("last: " + LAST.read_text(encoding="utf-8").replace("\n", " "))
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    land = sub.add_parser("land", help="build and test a change on main's HEAD alone, then land it")
    land.add_argument("paths", nargs="*")
    land.add_argument("-m", "--message", help="the commit message (files mode)")
    land.add_argument("--from", dest="rev", help="a branch or commit whose commits since main land (worktree mode)")
    sub.add_parser("status")
    a = ap.parse_args()
    if a.cmd == "status":
        return status()
    if bool(a.rev) == bool(a.paths):
        ap.error("land takes PATHs with -m, or --from REV")
    if a.paths and not a.message:
        ap.error("land PATH... needs -m \"message\"")
    what = f"{a.rev or ', '.join(a.paths[:3]) + ('...' if len(a.paths) > 3 else '')} (pid {os.getpid()})"
    take_lock(what)
    try:
        return land_from(a.rev) if a.rev else land_paths(a.paths, a.message)
    except GateError as e:
        say(f"NOT LANDED: {e}")
        return 1
    finally:
        drop_lock()


if __name__ == "__main__":
    sys.exit(main())
