"""Your PCs and Deck (the desk's Package view): each of the user's devices on the tailnet that can run the game, what its
game has, and installs of the desk's packages from dist/ there, each one a job the page follows (the user, 2026-12-10:
"make so I can be connected from the http://desktop-ejb6m8p:8765/ to this pc in order to install packages", then "can we
see each PC and deck status and install package directly on each (if connected)? and ask for the tailscale if needed").

- The desk's own PC: tools/pcagent/pcagent.py's install, in this process.
- The other Windows PCs: their Rogue PC Agent on port 8766 (tools/pcagent, `pcagent.py setup` once on each).
- The Steam Deck (an online Linux peer with Tailscale SSH whose name has "deck", or the names in RM_SSH_PCS):
  `ssh deck@<its 100.x address>` running the same pcagent.py, sent on stdin each time (it lands in ~/rm-staging/), with
  the backups in ~/rm-backups/. Tailscale SSH may first want the user's OK ("check" mode): the job puts the
  login.tailscale.com link on the page and waits up to 15 minutes for it.
- Devices that are offline are listed with when Tailscale last saw them.

    python tools/bugdesk/pcs.py                          every device: online or not, its game, its last installs
    python tools/bugdesk/pcs.py install PC ZIP [--package-adapter]   a package zip (a path or a name in dist/) to PC
    python tools/bugdesk/pcs.py restore PC BACKUP        put back what an install there replaced

PC is a tailnet name (desktop-rjc1qut, robodeck) or "this PC". By default each device keeps its own
RogueMercenaries/adapter.json; --package-adapter takes the package's (the unlocked package differs only there).
"""
from __future__ import annotations

import concurrent.futures
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
from pathlib import Path

HERE = Path(os.path.abspath(__file__)).parent
AGENT_FILE = HERE.parent / "pcagent" / "pcagent.py"
if str(AGENT_FILE.parent) not in sys.path:
    sys.path.insert(0, str(AGENT_FILE.parent))
import pcagent  # noqa: E402  (the desk's own PC installs in this process; the Deck runs the same file over SSH)

pcagent.LOG_FILE = pcagent.WORK / "pcagent.log"  # this PC's installs log where its agent would, not in the desk's output

AGENT_PORT = int(os.environ.get("RM_AGENT_PORT", "8766"))
TAILSCALE = r"C:\Program Files\Tailscale\tailscale.exe"
SSH = r"C:\Windows\System32\OpenSSH\ssh.exe" if os.path.exists(r"C:\Windows\System32\OpenSSH\ssh.exe") else "ssh"
SSH_USER = os.environ.get("RM_SSH_USER", "deck")
SSH_NAMES = [n.strip().lower() for n in os.environ.get("RM_SSH_PCS", "").split(",") if n.strip()]
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
THIS_PC = "this PC"
ZIP = re.compile(r"RogueMercenaries-(\d+\.\d+\.\d+[a-z]?)((?:-[a-z]+)*)\.zip", re.I)
APPROVE = re.compile(r"https://login\.tailscale\.com/a/[A-Za-z0-9_\-]+")
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))  # never through a proxy: tailnet names only
FROM = f"Rogue Desk on {os.environ.get('COMPUTERNAME', 'its PC').lower()}"
SSH_FRESH = 45  # seconds before the Deck's game is read again
APPROVE_WAIT = 15 * 60  # how long a job waits for the Tailscale OK

# A small start on the Deck: the agent's own file comes first on stdin (its length, a newline, its bytes), then the zip
# for install-stdin. No single quote in it: it goes in one, through the Deck's shell.
BOOT = ('import os,sys;b=sys.stdin.buffer;n=int(b.readline());s=b.read(n);d=os.path.expanduser("~/rm-staging");'
        'os.makedirs(d,exist_ok=True);p=os.path.join(d,"pcagent.py");open(p,"wb").write(s);'
        'os.environ.setdefault("RM_AGENT_BACKUPS",os.path.expanduser("~/rm-backups"));'
        'os.environ.setdefault("RM_AGENT_WORK",os.path.expanduser("~/rm-backups/.pcagent"));'
        'sys.argv=[p]+sys.argv[1:];exec(compile(s,p,"exec"),{"__name__":"__main__","__file__":p})')


class PcError(Exception):
    pass


# ---------------------------------------------------------------------------------------------------------------- tailnet

def tailnet() -> dict:
    """Tailscale on the desk's PC: whether it is connected, this PC's short name, and the devices that can take an
    install: Windows PCs (through their agent) and Decks (SSH), online or not."""
    exe = TAILSCALE if os.path.exists(TAILSCALE) else "tailscale"
    try:
        r = subprocess.run([exe, "status", "--json"], capture_output=True, timeout=10, creationflags=NO_WINDOW)
        doc = json.loads(r.stdout.decode("utf-8", "replace"))
    except (OSError, ValueError, subprocess.SubprocessError):
        return {"ok": False, "state": "not running", "me": "", "devices": []}

    def short(node: dict) -> str:
        dns = str(node.get("DNSName") or "").rstrip(".").lower()
        return dns.split(".")[0] if dns else str(node.get("HostName") or "").lower()

    devices = []
    for p in (doc.get("Peer") or {}).values():
        name, system = short(p), str(p.get("OS") or "").lower()
        if not re.fullmatch(r"[a-z0-9][a-z0-9\-]{0,62}", name):
            continue
        if system == "windows":
            kind = "agent"
        elif system == "linux" and p.get("sshHostKeys") and (name in SSH_NAMES or (not SSH_NAMES and "deck" in name)):
            kind = "ssh"
        else:
            continue
        seen = str(p.get("LastSeen") or "")
        devices.append({"name": name, "kind": kind, "online": bool(p.get("Online")), "last_seen": "" if seen.startswith("0001") else seen,
                        "ip": next((ip for ip in p.get("TailscaleIPs") or [] if "." in ip), "")})
    devices.sort(key=lambda d: (not d["online"], d["kind"] != "agent", d["name"]))
    state = str(doc.get("BackendState") or "")
    return {"ok": state == "Running", "state": state, "me": short(doc.get("Self") or {}), "devices": devices}


# ---------------------------------------------------------------------------------------------------------------- jobs

class Job:
    """An install, a put back or the Deck's status, in a thread: the page follows its step and, when Tailscale wants
    the user's OK first, shows `approve`, the link to give it."""

    FIELDS = ("id", "pc", "kind", "action", "label", "state", "step", "approve", "result", "error", "started", "ended")

    def __init__(self, pc: str, kind: str, action: str, label: str) -> None:
        self.id = uuid.uuid4().hex[:12]
        self.pc, self.kind, self.action, self.label = pc, kind, action, label
        self.state, self.step, self.approve = "running", "starting", ""
        self.result: dict | None = None
        self.error = ""
        self.started, self.ended = time.time(), 0.0

    def public(self) -> dict:
        return {k: getattr(self, k) for k in self.FIELDS}


JOBS: dict[str, Job] = {}
JOBS_LOCK = threading.Lock()
SSH_CACHE: dict[str, dict] = {}  # a Deck's last read: {"at", "status"} or {"at", "error"}


def start_job(pc: str, kind: str, action: str, label: str, fn) -> Job:
    with JOBS_LOCK:
        running = [j for j in JOBS.values() if j.pc == pc and j.state == "running"]
        if action == "status" and running:
            return running[0]  # it reads the game again when it ends
        if action != "status" and any(j.action != "status" for j in running):
            raise PcError(f"{pc} is busy: {next(j.label for j in running if j.action != 'status')}")
        job = Job(pc, kind, action, label)
        JOBS[job.id] = job
        for old in sorted((j for j in JOBS.values() if j.state != "running"), key=lambda j: j.ended)[:-40]:
            JOBS.pop(old.id, None)
    threading.Thread(target=run_job, args=(job, fn), daemon=True, name=f"pcs-{action}-{pc}").start()
    return job


def run_job(job: Job, fn) -> None:
    try:
        job.result = fn(job)
        job.state, job.step = "done", "done"
    except (PcError, pcagent.AgentError) as e:
        job.state, job.error = "failed", str(e)
    except Exception as e:  # noqa: BLE001 - the page shows it
        job.state, job.error = "failed", f"{type(e).__name__}: {e}"
    finally:
        job.approve = ""
        job.ended = time.time()


def jobs_view() -> list[dict]:
    """Running jobs and those that ended in the last ten minutes, newest first."""
    with JOBS_LOCK:
        keep = [j for j in JOBS.values() if j.state == "running" or time.time() - j.ended < 600]
    return [j.public() for j in sorted(keep, key=lambda j: j.started, reverse=True)]


def wait(job: Job) -> dict:
    """The command line's wait for a job, printing the Tailscale link when it asks."""
    shown = ""
    while job.state == "running":
        if job.approve and job.approve != shown:
            print(f"Tailscale asks for your OK to reach {job.pc}: open {job.approve}", flush=True)
            shown = job.approve
        time.sleep(0.5)
    if job.state == "failed":
        raise PcError(job.error)
    return job.result or {}


# ---------------------------------------------------------------------------------------------------------------- PCs with the agent

def call(pc: str, path: str, *, data=None, headers: dict | None = None, timeout: float = 10) -> dict:
    """One request to a PC's agent; its refusals come back as PcError with the agent's own words."""
    url = (f"http://127.0.0.1:{AGENT_PORT}" if pc == THIS_PC else f"http://{pc}:{AGENT_PORT}") + path
    head = {"X-RM-Agent": "1", "X-RM-From": FROM, **(headers or {})}
    req = urllib.request.Request(url, data=data, headers=head, method="POST" if data is not None else "GET")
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
        raise PcError(f"{pc} does not answer on port {AGENT_PORT} ({getattr(e, 'reason', e)})") from None
    except ValueError:
        raise PcError(f"{pc} answered something that is not the agent") from None


def probe(pc: str) -> dict:
    try:
        return {"ok": True, **call(pc, "/api/status", timeout=3)}
    except PcError as e:
        return {"ok": False, "error": str(e), "no_agent": "does not answer" in str(e)}


# ---------------------------------------------------------------------------------------------------------------- the Deck

def ssh_run(job: Job, dev: dict, args: list[str], payload: Path | None = None, timeout: float = APPROVE_WAIT + 600) -> dict:
    """pcagent.py on the Deck over Tailscale SSH, its answer (the last line of its output, JSON). When Tailscale wants
    the user's OK first, the link goes on the job and the connection waits for it."""
    script = AGENT_FILE.read_bytes()
    # Tests: RM_SSH_ENV="RM_GAME_DIR=/home/deck/x RM_AGENT_BACKUPS=..." points the Deck's agent at scratch folders.
    env = "".join(f"{k}={shlex.quote(v)} " for k, _, v in (kv.partition("=") for kv in shlex.split(os.environ.get("RM_SSH_ENV", "")))
                  if re.fullmatch(r"RM_[A-Z_]+", k))
    remote = f"{env}python3 -c {shlex.quote(BOOT)} " + " ".join(shlex.quote(a) for a in args)
    cmd = [SSH, "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=40", "-o", "StrictHostKeyChecking=accept-new",
           "-o", "ServerAliveInterval=20", "-o", "ServerAliveCountMax=9", f"{SSH_USER}@{dev['ip']}", remote]
    job.step = f"connecting to {dev['name']}"
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=NO_WINDOW)
    err: list[str] = []
    out = bytearray()

    def read_err() -> None:
        for raw in iter(p.stderr.readline, b""):
            line = raw.decode("utf-8", "replace").rstrip()
            err.append(line)
            m = APPROVE.search(line)
            if m:
                job.approve, job.step = m.group(0), "waiting for your OK in Tailscale"
            elif "Authentication checked" in line:
                job.approve, job.step = "", "Tailscale OK given"

    def read_out() -> None:
        out.extend(p.stdout.read())

    def write_in() -> None:
        try:
            p.stdin.write(b"%d\n" % len(script) + script)
            p.stdin.flush()
            if payload is not None:
                size, sent = payload.stat().st_size, 0
                with open(payload, "rb") as fh:
                    for chunk in iter(lambda: fh.read(1 << 20), b""):
                        p.stdin.write(chunk)
                        sent += len(chunk)
                        if not job.approve:
                            job.step = f"sending the zip to {dev['name']}: {sent * 100 // size}%"
                job.step = f"installing on {dev['name']}"
            p.stdin.close()
        except OSError:
            pass  # ssh ended; its own words say why

    threads = [threading.Thread(target=f, daemon=True) for f in (read_err, read_out, write_in)]
    for t in threads:
        t.start()
    try:
        p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()
        why = "the Tailscale OK was not given" if job.approve else "no answer"
        raise PcError(f"{dev['name']}: {why} in {int(timeout // 60)} minutes") from None
    for t in threads[:2]:
        t.join(5)
    text = out.decode("utf-8", "replace").strip()
    try:
        data = json.loads(text.splitlines()[-1]) if text else None
    except ValueError:
        data = None
    if isinstance(data, dict):
        if data.get("error"):
            raise PcError(f"{dev['name']}: {data['error']}")
        return data
    said = " / ".join(x for x in err if x and not x.startswith("#"))[-400:] or text[-400:] or f"ssh ended with {p.returncode}"
    raise PcError(f"{dev['name']} over SSH: {said}")


def ssh_status(dev: dict) -> Job:
    def fn(job: Job) -> dict:
        try:
            st = ssh_run(job, dev, ["status", "--json"], timeout=APPROVE_WAIT + 120)
        except PcError as e:
            SSH_CACHE[dev["name"]] = {"at": time.time(), "error": str(e)}
            raise
        SSH_CACHE[dev["name"]] = {"at": time.time(), "status": st}
        return {"status": st}

    return start_job(dev["name"], "ssh", "status", f"reading {dev['name']}'s game", fn)


# ---------------------------------------------------------------------------------------------------------------- the view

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
    out.sort(key=lambda z: (version_key(z["version"]), "unlocked" not in z["kind"], z["mtime"]), reverse=True)
    return out[:24]


def local_row(me: str) -> dict:
    row = {"name": me, "kind": "local", "online": True, "last_seen": ""}
    try:
        return {**row, "ok": True, **pcagent.status()}
    except Exception as e:  # noqa: BLE001
        return {**row, "ok": False, "error": f"{type(e).__name__}: {e}"}


def view(dist: Path, fresh: bool = False) -> dict:
    """Every device: the desk's own PC, the online PCs through their agent (asked at once), the Decks from their last
    read (read again in a job when it is older than SSH_FRESH, or on `fresh`), and the offline ones."""
    tn = tailnet()
    me = tn["me"] or os.environ.get("COMPUTERNAME", "").lower() or THIS_PC
    agents = [d["name"] for d in tn["devices"] if d["kind"] == "agent" and d["online"]]
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        probes = dict(zip(agents, pool.map(probe, agents)))
    rows = [local_row(me)]
    for d in tn["devices"]:
        row = {k: d[k] for k in ("name", "kind", "online", "last_seen")}
        if d["online"] and d["kind"] == "agent":
            row.update(probes[d["name"]])
        elif d["online"]:
            c = SSH_CACHE.get(d["name"])
            if fresh or c is None or time.time() - c["at"] > SSH_FRESH:
                ssh_status(d)
            if c and "status" in c:
                row.update({"ok": True, "read_at": c["at"], **c["status"]})
            else:
                row.update({"ok": False, "error": (c or {}).get("error", ""), "pending": c is None})
        rows.append(row)
    return {"tailscale": {"ok": tn["ok"], "state": tn["state"]}, "me": me, "port": AGENT_PORT, "pcs": rows,
            "zips": installable(dist), "jobs": jobs_view()}


# ---------------------------------------------------------------------------------------------------------------- install, put back

def target(pc: str) -> dict:
    """Only the desk's own PC or one of the user's devices on the tailnet, online: the desk never sends a zip elsewhere."""
    tn = tailnet()
    me = tn["me"] or os.environ.get("COMPUTERNAME", "").lower() or THIS_PC
    if pc in (THIS_PC, me):
        return {"name": me, "kind": "local"}
    for d in tn["devices"]:
        if d["name"] == pc:
            if not d["online"]:
                raise PcError(f"{pc} is offline (Tailscale does not see it now)")
            return d
    raise PcError(f"{pc!r} is not one of your PCs or Decks on the tailnet")


def zip_from(dist: Path, file: str) -> Path:
    path = Path(file)
    if path.is_file() and ZIP.fullmatch(path.name):
        return path
    if file in {z["name"] for z in installable(dist)}:
        return dist / file
    raise PcError(f"{file!r} is not a package zip in dist/")


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def install(dist: Path, pc: str, file: str, package_adapter: bool = False) -> Job:
    dev = target(pc)
    path = zip_from(dist, file)

    def fn(job: Job) -> dict:
        if dev["kind"] == "local":
            job.step = "installing on this PC"
            return {"result": pcagent.install(path, path.name, package_adapter, FROM), "status": pcagent.status()}
        job.step = "checking the zip"
        sha = sha256_of(path)
        if dev["kind"] == "agent":
            job.step = f"sending the zip to {dev['name']} and installing"
            q = urllib.parse.urlencode({"name": path.name, "sha256": sha, "adapter": "package" if package_adapter else "keep"})
            with open(path, "rb") as fh:
                r = call(dev["name"], f"/api/install?{q}", data=fh, timeout=600,
                         headers={"Content-Type": "application/zip", "Content-Length": str(path.stat().st_size)})
            return {"result": r}
        args = ["install-stdin", path.name, str(path.stat().st_size), sha, "--by", FROM, "--json"]
        data = ssh_run(job, dev, args + (["--package-adapter"] if package_adapter else []), payload=path)
        SSH_CACHE[dev["name"]] = {"at": time.time(), "status": data.get("status") or {}}
        return data

    return start_job(dev["name"], dev["kind"], "install", f"installing {path.name}", fn)


def restore(pc: str, backup: str) -> Job:
    dev = target(pc)

    def fn(job: Job) -> dict:
        job.step = f"putting back {backup}"
        if dev["kind"] == "local":
            return {"result": pcagent.restore(backup, FROM), "status": pcagent.status()}
        if dev["kind"] == "agent":
            return {"result": call(dev["name"], "/api/restore", data=json.dumps({"backup": backup}).encode("utf-8"),
                                   timeout=300, headers={"Content-Type": "application/json"})}
        data = ssh_run(job, dev, ["restore", backup, "--by", FROM, "--json"])
        SSH_CACHE[dev["name"]] = {"at": time.time(), "status": data.get("status") or {}}
        return data

    return start_job(dev["name"], dev["kind"], "restore", f"putting back {backup}", fn)


# ---------------------------------------------------------------------------------------------------------------- terminal

def print_view(v: dict) -> None:
    if not v["tailscale"]["ok"]:
        print(f"Tailscale on this PC: {v['tailscale']['state'] or 'not connected'}")
    for p in v["pcs"]:
        where = {"local": "this PC", "agent": "PC", "ssh": "Deck"}[p["kind"]]
        if not p["online"]:
            print(f"{p['name']} ({where}): offline, last seen {p.get('last_seen') or '?'}")
            continue
        if not p.get("ok"):
            print(f"{p['name']} ({where}): {p.get('error') or 'not read yet'}")
            continue
        inst = p.get("installed") or {}
        a = inst.get("adapter") or {}
        flags = ", ".join(k for k in ("everything_unlocked", "test_build", "developer_mode") if a.get(k)) or "none"
        print(f"{p['name']} ({where}): {p.get('game') or 'no game found'}")
        print(f"  {inst.get('version') or '?'}  DLL {inst.get('dll') or '-'}  adapter.json on: {flags}"
              f"{'  RE5 RUNNING' if inst.get('running') else ''}")
        for h in (p.get("history") or [])[:3]:
            print(f"  {h.get('at')}  {h.get('action')} {h.get('package') or h.get('backup')}  backup {h.get('backup') or '-'}")


def main(argv: list[str]) -> int:
    dist = Path(__file__).resolve().parents[2] / "dist"
    args = list(argv)
    own = "--package-adapter" in args
    args = [a for a in args if a != "--package-adapter"]
    try:
        if not args:
            v = view(dist, fresh=True)
            for j in [j for j in list(JOBS.values()) if j.state == "running"]:
                try:
                    wait(j)
                except PcError:
                    pass  # the listing says it
            print_view(view(dist) if JOBS else v)
            return 0
        if args[0] == "install" and len(args) == 3:
            print(json.dumps(wait(install(dist, args[1], args[2], own)).get("result"), indent=1))
            return 0
        if args[0] == "restore" and len(args) == 3:
            print(json.dumps(wait(restore(args[1], args[2])).get("result"), indent=1))
            return 0
        print(__doc__)
        return 2
    except PcError as e:
        print(f"pcs: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
