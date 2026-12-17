"""Rogue Launcher on the desk (roadmap a-mod-launcher; the user's answer on the "A mod launcher" workshop, 2026-12-17:
"publish: a button on the desk"). The Package view's Rogue Launcher section: what the launcher's server lists, a package
from dist/ sent to the testers or to everyone (tools/launcher/publish.py as a job the page follows), and the testers'
launchers (who has what, from the server's check-ins).

The server is read over SSH, as the publisher reaches it: its HTTPS address may be closed while the VM's cloud firewall
is (the desk still works). The check-ins come from the server's /api/admin/testers on the VM itself, the desk's key going
over SSH's stdin (G:/Projects/re5modbot/rm_launcher_desk_key.txt, never in the repo).
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

import pcs  # its Job and run_job: the jobs here follow the same steps, in a list of their own

HERE = Path(__file__).resolve().parent
LAUNCHER = HERE.parent / "launcher"
sys.path.insert(0, str(LAUNCHER))
import publish as P  # noqa: E402  (the server's place, its lists, the zips' names)

PC = "launcher server"
ZIP = re.compile(r"RogueMercenaries-(\d+\.\d+\.\d+[a-z]{0,3})(-TesterBuild)?\.zip")
SSH_NOISE = re.compile(r"post-quantum|store now|server may need|openssh\.com/pq|^\*\* ")

JOBS: dict[str, pcs.Job] = {}
JOBS_LOCK = threading.Lock()
CACHE: dict = {"at": 0.0, "data": None}
CACHE_LOCK = threading.Lock()


class LauncherError(Exception):
    pass


def packages(dist: Path) -> list[dict]:
    """The versions dist/ has a normal zip of, newest first: a -TesterBuild one goes to the testers, a plain one to everyone
    (publish.py reads the six zips of the kind the list wants)."""
    out = []
    for p in dist.glob("RogueMercenaries-*.zip"):
        if m := ZIP.fullmatch(p.name):
            out.append({"version": m.group(1), "channel": "tester" if m.group(2) else "public", "at": p.stat().st_mtime})
    return sorted(out, key=lambda v: (P.version_key(v["version"]), v["channel"] == "public"), reverse=True)[:12]


def desk_key() -> str:
    f = Path(P.SECRETS) / "rm_launcher_desk_key.txt"
    return f.read_text(encoding="utf-8").strip() if f.is_file() else ""


def read_server() -> dict:
    remote = P.SshRemote()
    ch = P.read_channels(remote)
    out = {"public": ch["public"], "tester": ch["tester"], "launcher": (ch.get("launcher") or {}).get("version"),
           "packs": [{"title": m.get("title"), "author": m.get("author")} for m in ch.get("mods", [])],
           "testers": [], "signed_in": 0, "testers_error": ""}
    key = desk_key()
    if not key:
        out["testers_error"] = "no desk key (G:/Projects/re5modbot/rm_launcher_desk_key.txt): run server/launcher/deploy.sh"
        return out
    try:
        raw = remote.run("curl -s -m 8 -H @- http://127.0.0.1:8790/api/admin/testers", f"x-desk-key: {key}\n".encode())
        got = json.loads(raw.decode("utf-8", "replace") or "{}")
        if "testers" not in got:
            raise LauncherError(got.get("error") or "the server did not answer")
        out["testers"], out["signed_in"] = got["testers"][:200], int(got.get("signedIn") or 0)
    except (P.PublishError, LauncherError, ValueError) as e:
        out["testers_error"] = str(e)
    return out


def view(dist: Path, fresh: bool = False) -> dict:
    """The section's data: the server's lists (read at most every 30 s unless `fresh`), dist/'s packages and the jobs."""
    with CACHE_LOCK:
        if fresh or CACHE["data"] is None or time.time() - CACHE["at"] > 30:
            try:
                CACHE["data"], CACHE["error"] = read_server(), ""
            except P.PublishError as e:
                CACHE["error"] = str(e)
            CACHE["at"] = time.time()
        server, error = CACHE["data"], CACHE.get("error", "")
    return {"server": server, "error": error, "packages": packages(dist), "jobs": jobs_view(), "url": P.PUBLIC_URL}


def jobs_view() -> list[dict]:
    with JOBS_LOCK:
        keep = [j for j in JOBS.values() if j.state == "running" or time.time() - j.ended < 900]
    return [j.public() for j in sorted(keep, key=lambda j: j.started, reverse=True)]


def send(dist: Path, version: str, channel: str) -> pcs.Job:
    """publish.py version VERSION --channel CHANNEL as a job (one at a time); its lines are the job's steps."""
    if channel not in ("tester", "public"):
        raise LauncherError("the list is tester or public")
    if not P.VERSION_RE.match(version or ""):
        raise LauncherError(f"{version!r} is not a version")
    if not any(p["version"] == version and p["channel"] == channel for p in packages(dist)):
        raise LauncherError(f"dist/ has no {P.zip_name(version, channel == 'tester', 0)}")
    label = f"{version} to {'the testers' if channel == 'tester' else 'everyone'}"
    with JOBS_LOCK:
        if running := [j for j in JOBS.values() if j.state == "running"]:
            raise LauncherError(f"the launcher's server is busy: {running[0].label}")
        job = pcs.Job(PC, "launcher", "publish", label)
        JOBS[job.id] = job

    def run(job: pcs.Job) -> dict:
        cmd = [sys.executable, str(LAUNCHER / "publish.py"), "version", version, "--channel", channel, "--dist", str(dist)]
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        lines = []
        for line in proc.stdout:
            line = line.rstrip()
            if line and not SSH_NOISE.search(line):
                lines.append(line)
                job.step = line[:240]
        if proc.wait() != 0:
            raise pcs.PcError(lines[-1] if lines else "publish.py failed")
        with CACHE_LOCK:
            CACHE["at"] = 0.0  # the lists changed: read them again
        return {"lines": lines[-12:]}

    threading.Thread(target=pcs.run_job, args=(job, run), daemon=True, name=f"launcher-publish-{version}").start()
    return job
