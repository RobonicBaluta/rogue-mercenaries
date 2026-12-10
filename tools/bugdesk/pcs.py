"""Your PCs (the desk's Package view, "Install on your PCs"): the user's other PCs on the tailnet that run Rogue PC Agent
(tools/pcagent/pcagent.py), what each one's game has, and installs of the desk's packages from dist/ there (the user,
2026-12-10: "make so I can be connected from the http://desktop-ejb6m8p:8765/ to this pc in order to install
packages"). The desk finds them by asking every online Windows peer in `tailscale status` on the agent's port (and this
PC itself), then sends the zip it picked to that one's agent, which checks it, backs up and installs.

    python tools/bugdesk/pcs.py                          the PCs that answer, their game and last installs
    python tools/bugdesk/pcs.py install PC ZIP [--package-adapter]   a package zip (a path or a name in dist/) to PC
    python tools/bugdesk/pcs.py restore PC BACKUP        put back what an install there replaced

PC is a tailnet name (desktop-rjc1qut) or "this PC". By default the PC's own RogueMercenaries/adapter.json is kept;
--package-adapter takes the package's (the unlocked package differs from the normal one only there).
"""
from __future__ import annotations

import concurrent.futures
import hashlib
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

AGENT_PORT = int(os.environ.get("RM_AGENT_PORT", "8766"))
TAILSCALE = r"C:\Program Files\Tailscale\tailscale.exe"
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
THIS_PC = "this PC"
ZIP = re.compile(r"RogueMercenaries-(\d+\.\d+\.\d+[a-z]?)((?:-[a-z]+)*)\.zip", re.I)
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))  # never through a proxy: tailnet names only


class PcError(Exception):
    pass


def tailnet() -> tuple[str, list[str]]:
    """This PC's short tailnet name and the short names of the online Windows peers."""
    exe = TAILSCALE if os.path.exists(TAILSCALE) else "tailscale"
    try:
        r = subprocess.run([exe, "status", "--json"], capture_output=True, timeout=10, creationflags=NO_WINDOW)
        doc = json.loads(r.stdout.decode("utf-8", "replace"))
    except (OSError, ValueError, subprocess.SubprocessError):
        return "", []

    def short(node: dict) -> str:
        dns = str(node.get("DNSName") or "").rstrip(".").lower()
        return dns.split(".")[0] if dns else str(node.get("HostName") or "").lower()

    peers = [short(p) for p in (doc.get("Peer") or {}).values()
             if p.get("Online") and str(p.get("OS") or "").lower() == "windows"]
    return short(doc.get("Self") or {}), sorted(n for n in peers if re.fullmatch(r"[a-z0-9][a-z0-9\-]{0,62}", n))


def base_url(pc: str) -> str:
    return f"http://127.0.0.1:{AGENT_PORT}" if pc == THIS_PC else f"http://{pc}:{AGENT_PORT}"


def call(pc: str, path: str, *, data=None, headers: dict | None = None, timeout: float = 10) -> dict:
    """One request to a PC's agent; its refusals come back as PcError with the agent's own words."""
    head = {"X-RM-Agent": "1", "X-RM-From": f"Rogue Desk on {os.environ.get('COMPUTERNAME', 'its PC').lower()}",
            **(headers or {})}
    req = urllib.request.Request(base_url(pc) + path, data=data, headers=head, method="POST" if data is not None else "GET")
    try:
        with OPENER.open(req, timeout=timeout) as r:
            return json.loads(r.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        raw = e.read().decode("utf-8", "replace")
        try:
            msg = json.loads(raw).get("error") or raw
        except ValueError:
            msg = raw.strip() or e.reason
        if e.code == 403:
            msg = (f"{pc} refused the desk ({msg}): its agent answers only to the tailnet's owner through "
                   f"tailscale serve, and to its own names")
        raise PcError(str(msg)) from None
    except (urllib.error.URLError, OSError) as e:
        why = getattr(e, "reason", e)
        raise PcError(f"{pc} does not answer on port {AGENT_PORT} ({why})") from None
    except ValueError:
        raise PcError(f"{pc} answered something that is not the agent") from None


def probe(pc: str) -> dict:
    try:
        s = call(pc, "/api/status", timeout=4)
    except PcError as e:
        return {"name": pc, "ok": False, "error": str(e)}
    return {"name": pc, "ok": True, **s}


def version_key(v: str) -> tuple:
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)([a-z]?)", v)
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4)) if m else (0, 0, 0, "")


def installable(dist: Path) -> list[dict]:
    """dist/'s by-hand zips, the newest version first: the plugin and installer zips are for other setups."""
    out = []
    for p in dist.glob("RogueMercenaries-*.zip"):
        m = ZIP.fullmatch(p.name)
        kinds = [k for k in (m.group(2).lower().split("-") if m else []) if k]
        if not m or any(k in ("plugin", "installer") for k in kinds):
            continue
        st = p.stat()
        out.append({"name": p.name, "version": m.group(1), "kind": " ".join(kinds), "size": st.st_size, "mtime": st.st_mtime})
    out.sort(key=lambda z: (version_key(z["version"]), z["mtime"], z["name"]), reverse=True)
    return out[:24]


def view(dist: Path) -> dict:
    """Every PC whose agent answers (this one too, if it runs one), and those that are up but refuse or fail."""
    me, peers = tailnet()
    names = [THIS_PC] + peers
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        found = list(pool.map(probe, names))
    pcs = []
    for p in found:
        if p["ok"]:
            pcs.append(p)
        elif p["name"] != THIS_PC and "does not answer" not in p["error"]:
            pcs.append(p)  # up and refusing, or a broken agent: worth saying
    quiet = [p["name"] for p in found if not p["ok"] and p["name"] != THIS_PC and "does not answer" in p["error"]]
    return {"me": me, "port": AGENT_PORT, "pcs": pcs, "quiet": quiet, "zips": installable(dist)}


def known(pc: str) -> str:
    """Only this PC or a tailnet peer: the desk never sends a zip anywhere else."""
    if pc == THIS_PC:
        return pc
    me, peers = tailnet()
    if pc not in peers:
        raise PcError(f"{pc!r} is not an online Windows PC on the tailnet")
    return pc


def zip_from(dist: Path, file: str) -> Path:
    path = Path(file)
    if path.is_file() and ZIP.fullmatch(path.name):
        return path
    if file in {z["name"] for z in installable(dist)}:
        return dist / file
    raise PcError(f"{file!r} is not a package zip in dist/")


def install(dist: Path, pc: str, file: str, package_adapter: bool = False) -> dict:
    pc = known(pc)
    path = zip_from(dist, file)
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    q = urllib.parse.urlencode({"name": path.name, "sha256": h.hexdigest(), "adapter": "package" if package_adapter else "keep"})
    with open(path, "rb") as fh:
        r = call(pc, f"/api/install?{q}", data=fh, timeout=600,
                 headers={"Content-Type": "application/zip", "Content-Length": str(path.stat().st_size)})
    return {"pc": pc, **r}


def restore(pc: str, backup: str) -> dict:
    pc = known(pc)
    return {"pc": pc, **call(pc, "/api/restore", data=json.dumps({"backup": backup}).encode("utf-8"), timeout=300,
                             headers={"Content-Type": "application/json"})}


def main(argv: list[str]) -> int:
    dist = Path(__file__).resolve().parents[2] / "dist"
    args = list(argv)
    own = "--package-adapter" in args
    args = [a for a in args if a != "--package-adapter"]
    try:
        if not args:
            v = view(dist)
            for p in v["pcs"]:
                if not p["ok"]:
                    print(f"{p['name']}: {p['error']}")
                    continue
                inst = p.get("installed") or {}
                a = inst.get("adapter") or {}
                flags = ", ".join(k for k in ("everything_unlocked", "test_build", "developer_mode") if a.get(k)) or "none"
                print(f"{p['name']} ({p.get('host')}): {p.get('game') or 'no game found'}")
                print(f"  {inst.get('version') or '?'}  DLL {inst.get('dll') or '-'}  adapter.json on: {flags}"
                      f"{'  RE5 RUNNING' if inst.get('running') else ''}")
                for h in (p.get("history") or [])[:3]:
                    print(f"  {h.get('at')}  {h.get('action')} {h.get('package') or h.get('backup')}  backup {h.get('backup') or '-'}")
            if v["quiet"]:
                print(f"no agent on: {', '.join(v['quiet'])}")
            return 0
        if args[0] == "install" and len(args) == 3:
            print(json.dumps(install(dist, args[1], args[2], own), indent=1))
            return 0
        if args[0] == "restore" and len(args) == 3:
            print(json.dumps(restore(args[1], args[2]), indent=1))
            return 0
        print(__doc__)
        return 2
    except PcError as e:
        print(f"pcs: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
