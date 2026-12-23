"""Rogue PC Agent (tools/pcagent): lets Rogue Desk, running on another of the user's PCs, install a Rogue Mercenaries
package on this PC's Resident Evil 5 over the tailnet (the user, 2026-12-10: "make so I can be connected from the
http://desktop-ejb6m8p:8765/ to this pc in order to install packages"). Windows has no Tailscale SSH and the PCs' shares
want a password, so the desk talks to this small server instead (tools/bugdesk/pcs.py is the desk's side).

    python tools/pcagent/pcagent.py                   serve on 127.0.0.1:8766 (pythonw at logon: the log is build/pcagent/)
    python tools/pcagent/pcagent.py setup             start it at every logon, start it now, and bring it to the tailnet
    python tools/pcagent/pcagent.py setup --undo      no more logon start and no tailnet address (a running one stays)
    python tools/pcagent/pcagent.py status            this PC's game, what is installed and the last installs
    python tools/pcagent/pcagent.py install ZIP [--package-adapter]   the same install from a zip on this PC
    python tools/pcagent/pcagent.py restore BACKUP    put back what an install replaced (its folder in build/backups/)

The desk also runs this same file on the Steam Deck over Tailscale SSH (pcs.py sends it on stdin each time): there it
finds the game in Steam's library folders, backs up to ~/rm-backups/before-<v>-<time>/, and answers with --json:

    python3 pcagent.py status --json
    python3 pcagent.py install-stdin NAME SIZE SHA256 [--package-adapter] [--by WHO] --json   (the zip on stdin)
    python3 pcagent.py restore BACKUP [--by WHO] --json

An install takes the by-hand package, RogueMercenaries-<v>.zip or -unlocked.zip (dinput8.dll, plugins/,
RogueMercenaries/). Every file is checked against the package's SHA256SUMS.txt before anything is touched; the game must
be closed; each file it replaces is copied first to build/backups/pc-before-<v>[-unlocked]-<time>/, whose backup.json
says what was replaced and what was new. This PC's RogueMercenaries/adapter.json is kept byte for byte unless the
package's is asked for (the unlocked package differs from the normal one only there). Mod downloads in
RogueMercenaries/mods/ are never touched (the package brings only its folder notes). Every written file's hash is checked;
a failure part way puts back what was written.

It listens on 127.0.0.1 only: `tailscale serve --bg --http 8766 http://127.0.0.1:8766` is the way in, for the tailnet's
devices. It answers only to its own names; from the tailnet only to the tailnet owner's login (the
Tailscale-User-Login header that serve sets); its API only with the X-RM-Agent header, which another site's page cannot
send.
"""
from __future__ import annotations

import contextlib
import datetime as dt
import hashlib
import json
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
import urllib.parse
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(os.path.abspath(__file__)).parent  # not resolve(): it turns G: (a subst drive) into D:\Proyectos
REPO = HERE.parents[1]
HOME = Path(os.environ["RM_AGENT_HOME"]) if os.environ.get("RM_AGENT_HOME") else None  # tests: a scratch folder
WORK = Path(os.environ["RM_AGENT_WORK"]) if os.environ.get("RM_AGENT_WORK") else HOME / "pcagent" if HOME else REPO / "build" / "pcagent"
BACKUPS = (Path(os.environ["RM_AGENT_BACKUPS"]) if os.environ.get("RM_AGENT_BACKUPS")  # the Deck: ~/rm-backups
           else HOME / "backups" if HOME else REPO / "build" / "backups")
WINDOWS = os.name == "nt"
PREFIX = "pc-before" if WINDOWS else "before"
STATE = WORK / "state.json"
PORT = int(os.environ.get("RM_AGENT_PORT", "8766"))
PROTOCOL = 1
HOST = platform.node().lower()

MAX_ZIP = 512 << 20
MAX_FILES = 5000
MAX_UNPACKED = 1 << 30
ZIP_NAME = re.compile(r"RogueMercenaries-(\d+\.\d+\.\d+[a-z]?)((?:-[a-z]+)*)\.zip", re.I)
ROOTS = ("dinput8.dll", "plugins", "RogueMercenaries")
ADAPTER = "RogueMercenaries/adapter.json"
SUMS = "RogueMercenaries/SHA256SUMS.txt"
# Root files of a by-hand ZIP that are not the game's: Fluffy Mod Manager's modinfo.ini (package_release.ps1 since
# d4076b6). Fluffy never copies it into the game folder; an install here leaves it out too.
SKIPPED = ("modinfo.ini",)
ADAPTER_FLAGS = ("everything_unlocked", "developer_mode", "test_build", "map_editor", "test_character")
BACKUP_NAME = re.compile(r"(?:pc-)?before-[A-Za-z0-9.\-]{1,100}")
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
RUN_VALUE = "Rogue PC Agent"
TAILSCALE = r"C:\Program Files\Tailscale\tailscale.exe"
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
WORKING = threading.Lock()  # one install or restore at a time


class AgentError(Exception):
    pass


class Server(ThreadingHTTPServer):
    """The port is this agent's alone. HTTPServer sets SO_REUSEADDR, which on Windows lets a second agent bind the same
    port without an error and take requests meant for the first; SO_EXCLUSIVEADDRUSE makes the second one fail."""

    allow_reuse_address = not WINDOWS

    def server_bind(self) -> None:
        if WINDOWS and hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()


def now_iso() -> str:
    return dt.datetime.now().astimezone().isoformat(timespec="seconds")


LOG_FILE: Path | None = None  # --json runs (the Deck): the log goes to a file, stdout carries only the answer


def log(text: str) -> None:
    line = f"{now_iso()} {text}"
    if LOG_FILE is None:
        print(line, flush=True)
        return
    with contextlib.suppress(OSError):
        LOG_FILE.parent.mkdir(parents=True, exist_ok=True)
        with open(LOG_FILE, "a", encoding="utf-8") as fh:
            fh.write(line + "\n")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def tailscale_exe() -> str:
    return TAILSCALE if os.path.exists(TAILSCALE) else "tailscale"


# ---------------------------------------------------------------------------------------------------------------- the game

def find_game() -> Path | None:
    """This PC's Resident Evil 5 (RM_GAME_DIR, or Steam's library folders): the one with the mod in it first."""
    if os.environ.get("RM_GAME_DIR"):
        game = Path(os.environ["RM_GAME_DIR"])
        return game if (game / "re5dx9.exe").is_file() else None
    roots: list[Path] = []
    try:
        if WINDOWS:
            import winreg  # noqa: PLC0415 - Windows only
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
                steams = [Path(winreg.QueryValueEx(k, "SteamPath")[0])]
        else:  # SteamOS / Linux
            steams = [Path.home() / ".local" / "share" / "Steam", Path.home() / ".steam" / "steam"]
        for steam in steams:
            roots.append(steam)
            vdf = steam / "steamapps" / "libraryfolders.vdf"
            if vdf.is_file():
                for m in re.finditer(r'"path"\s+"([^"]+)"', vdf.read_text(encoding="utf-8", errors="replace")):
                    roots.append(Path(m.group(1).replace("\\\\", "\\")))
    except OSError:
        pass
    games = [r / "steamapps" / "common" / "Resident Evil 5" for r in roots]
    games = [g for g in games if (g / "re5dx9.exe").is_file()]
    return next((g for g in games if (g / "RogueMercenaries").is_dir()), games[0] if games else None)


def game_running() -> bool | None:
    """Whether re5dx9.exe runs; None when it cannot tell (then nothing is installed)."""
    if not WINDOWS:  # Proton: the game's process carries the exe's name; /proc, so no shell line can match itself
        try:
            for proc in Path("/proc").iterdir():
                if proc.name.isdigit() and proc.name != str(os.getpid()):
                    with contextlib.suppress(OSError):
                        if (proc / "comm").read_text().strip().lower() == "re5dx9.exe":
                            return True
                        argv0 = (proc / "cmdline").read_bytes().split(b"\0")[0].replace(b"\\", b"/").lower()
                        if argv0.endswith(b"/re5dx9.exe") or argv0 == b"re5dx9.exe":
                            return True
        except OSError:
            return None
        return False
    try:
        # bytes: tasklist answers in the console's code page (850 on a Spanish Windows), not UTF-8
        r = subprocess.run(["tasklist", "/FI", "IMAGENAME eq re5dx9.exe", "/NH"], capture_output=True, timeout=10,
                           creationflags=NO_WINDOW)
    except (OSError, subprocess.SubprocessError):
        return None
    return b"re5dx9.exe" in (r.stdout or b"").lower() if r.returncode == 0 else None


def check_closed() -> None:
    running = game_running()
    if running is None:
        raise AgentError(f"could not tell whether Resident Evil 5 runs on {HOST}, so nothing was touched")
    if running:
        raise AgentError(f"Resident Evil 5 is running on {HOST}: close it first")


_DLL_CACHE: dict[tuple, dict] = {}


def dll_info(path: Path) -> dict:
    """The DLL's SHA-256 and the version it carries (kModVersion sits just before the game build's tag)."""
    st = path.stat()
    key = (str(path), st.st_size, st.st_mtime_ns)
    if key not in _DLL_CACHE:
        data = path.read_bytes()
        m = re.search(rb"(\d+\.\d+\.\d+[a-z]?)\x00+re5-\d+-", data)
        _DLL_CACHE[key] = {"sha256": hashlib.sha256(data).hexdigest().upper(), "version": m.group(1).decode() if m else ""}
    return _DLL_CACHE[key]


def installed(game: Path | None) -> dict:
    """What the game has: the mod's version and DLL hash, plugins copies that differ, adapter.json's switches."""
    if game is None:
        return {}
    out = {"version": "", "dll": "", "dll_sha256": "", "plugins_differ": [], "adapter": None, "running": game_running()}
    dll = game / "dinput8.dll"
    if dll.is_file():
        info = dll_info(dll)
        out.update(version=info["version"], dll=info["sha256"][:16], dll_sha256=info["sha256"])
        for rel in ("plugins/RogueMercenaries.dll", "plugins/RogueMercenaries.asi"):
            p = game / rel
            if p.is_file() and dll_info(p)["sha256"] != info["sha256"]:
                out["plugins_differ"].append(rel)
    adapter = game / ADAPTER
    if adapter.is_file():
        raw = adapter.read_bytes()
        try:
            cfg = json.loads(raw.decode("utf-8-sig"))
        except ValueError:
            cfg = None
        flags = {k: cfg.get(k) for k in ADAPTER_FLAGS if isinstance(cfg, dict) and k in cfg}
        out["adapter"] = {"bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest().upper()[:16],
                          "readable": isinstance(cfg, dict), **flags}
    return out


# ---------------------------------------------------------------------------------------------------------------- state

def load_state() -> dict:
    try:
        st = json.loads(STATE.read_text(encoding="utf-8"))
        return st if isinstance(st, dict) else {}
    except (OSError, ValueError):
        return {}


def add_history(entry: dict) -> None:
    st = load_state()
    st["history"] = (st.get("history") or [])[-49:] + [entry]
    WORK.mkdir(parents=True, exist_ok=True)
    tmp = STATE.with_suffix(".tmp")
    tmp.write_text(json.dumps(st, indent=1), encoding="utf-8")
    os.replace(tmp, STATE)


def mark_restored(backup: str, at: str) -> None:
    st = load_state()
    for h in st.get("history") or []:
        if h.get("action") == "install" and h.get("backup") == backup:
            h["restored"] = at
    WORK.mkdir(parents=True, exist_ok=True)
    tmp = STATE.with_suffix(".tmp")
    tmp.write_text(json.dumps(st, indent=1), encoding="utf-8")
    os.replace(tmp, STATE)


def status() -> dict:
    game = find_game()
    return {"agent": PROTOCOL, "host": HOST, "game": str(game) if game else "", "installed": installed(game),
            "busy": WORKING.locked(), "history": list(reversed((load_state().get("history") or [])[-10:]))}


# ---------------------------------------------------------------------------------------------------------------- install

def read_package(z: zipfile.ZipFile, name: str) -> dict:
    """The by-hand package's files, each checked against its SHA256SUMS.txt; anything else is refused."""
    m = ZIP_NAME.fullmatch(name)
    if not m:
        raise AgentError(f"{name!r} is not a package's name (RogueMercenaries-<version>.zip or -unlocked.zip)")
    kinds = [k for k in m.group(2).lower().split("-") if k]
    if "plugin" in kinds:
        raise AgentError("that is the plugin package (for an ASI loader): this game runs the mod as dinput8.dll; "
                         "install RogueMercenaries-<version>.zip or -unlocked.zip")
    if "installer" in kinds:
        raise AgentError("that is the installer zip (Install.bat): install RogueMercenaries-<version>.zip or -unlocked.zip")
    files: dict[str, zipfile.ZipInfo] = {}
    seen: set[str] = set()
    total = 0
    for info in z.infolist():
        if info.is_dir():
            continue
        rel = info.filename.replace("\\", "/")
        parts = rel.split("/")
        if rel.lower() in SKIPPED:
            continue
        if (rel.startswith("/") or ":" in rel or any(p in ("", ".", "..") for p in parts) or parts[0] not in ROOTS
                or (parts[0] == "dinput8.dll") != (len(parts) == 1)):
            raise AgentError(f"{rel!r} is not a file of the by-hand package")
        if rel.lower() in seen:
            raise AgentError(f"{rel!r} is in the zip twice")
        seen.add(rel.lower())
        files[rel] = info
        total += info.file_size
    if len(files) > MAX_FILES or total > MAX_UNPACKED:
        raise AgentError("the zip is far bigger than a package")
    if "dinput8.dll" not in files:
        raise AgentError("there is no dinput8.dll in it")
    if SUMS not in files:
        raise AgentError(f"there is no {SUMS} in it")
    sums: dict[str, str] = {}
    for line in z.read(SUMS).decode("utf-8-sig", "replace").splitlines():
        bits = line.strip().split(None, 1)
        if len(bits) == 2:
            sums[bits[1].lstrip("*").replace("\\", "/")] = bits[0].lower()
    hashes: dict[str, str] = {}
    for rel, info in files.items():
        h = hashlib.sha256()
        with z.open(info) as fh:
            for chunk in iter(lambda: fh.read(1 << 20), b""):
                h.update(chunk)
        hashes[rel] = h.hexdigest()
        if rel == SUMS:
            continue
        if rel not in sums:
            raise AgentError(f"{rel} is not in the package's SHA256SUMS.txt")
        if sums[rel] != hashes[rel]:
            raise AgentError(f"{rel} does not match the package's SHA256SUMS.txt (a broken download?)")
    return {"version": m.group(1), "kind": "-".join(kinds), "files": files, "hashes": hashes}


def write_file(dst: Path, src) -> None:
    """Next to it first, then over it: a file is either the old one or the whole new one."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(dst.name + ".rm-new")
    try:
        with open(tmp, "wb") as out:
            shutil.copyfileobj(src, out, 1 << 20)
        os.replace(tmp, dst)
    finally:
        with contextlib.suppress(OSError):
            tmp.unlink()


def install(zip_path: Path, name: str, package_adapter: bool = False, by: str = "") -> dict:
    if not WORKING.acquire(blocking=False):
        raise AgentError(f"{HOST} is installing or putting back something already")
    try:
        game = find_game()
        if game is None:
            raise AgentError(f"no Resident Evil 5 found on {HOST}")
        check_closed()
        try:
            z = zipfile.ZipFile(zip_path)
        except (zipfile.BadZipFile, OSError) as e:
            raise AgentError(f"{name} is not a zip that opens ({e})") from None
        with z:
            try:
                pkg = read_package(z, name)
            except (zipfile.BadZipFile, EOFError) as e:
                raise AgentError(f"{name} is broken inside ({e})") from None
            before = installed(game)
            writes: list[tuple[str, Path, bool]] = []
            unchanged, adapter = 0, "package's"
            for rel in pkg["files"]:
                dst = game.joinpath(*rel.split("/"))
                if rel == ADAPTER and dst.is_file() and not package_adapter:
                    adapter = "kept"
                    continue
                if dst.is_dir():
                    raise AgentError(f"{rel} is a folder in the game")
                if dst.is_file() and sha256_file(dst) == pkg["hashes"][rel]:
                    unchanged += 1
                    continue
                writes.append((rel, dst, dst.is_file()))
            label = pkg["version"] + (f"-{pkg['kind']}" if pkg["kind"] else "")
            result = {"action": "install", "at": now_iso(), "by": by, "package": name, "version": pkg["version"],
                      "kind": pkg["kind"], "adapter": adapter, "unchanged": unchanged,
                      "before": {"version": before.get("version", ""), "dll": before.get("dll", "")}}
            if not writes:
                result.update(already=True, written=0, new=0, backup="", dll=before.get("dll", ""))
                log(f"install {name} by {by or 'this PC'}: already there")
                return result
            stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
            bdir = BACKUPS / f"{PREFIX}-{label}-{stamp}"
            n = 2
            while bdir.exists():
                bdir = BACKUPS / f"{PREFIX}-{label}-{stamp}-{n}"
                n += 1
            replaced = [rel for rel, _, existed in writes if existed]
            new = [rel for rel, _, existed in writes if not existed]
            for rel in replaced:
                to = bdir.joinpath(*rel.split("/"))
                to.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(game.joinpath(*rel.split("/")), to)
            manifest = {**result, "game": str(game), "replaced": replaced,
                        "new": [{"path": rel, "sha256": pkg["hashes"][rel]} for rel in new]}
            bdir.mkdir(parents=True, exist_ok=True)
            (bdir / "backup.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
            done: list[str] = []
            try:
                for rel, dst, _existed in writes:
                    with z.open(pkg["files"][rel]) as src:
                        write_file(dst, src)
                    done.append(rel)
                    if sha256_file(dst) != pkg["hashes"][rel]:
                        raise AgentError(f"{rel} reads back different from the package")
            except Exception as e:
                for rel in done:  # put back what was written
                    with contextlib.suppress(OSError):
                        if rel in replaced:
                            with open(bdir.joinpath(*rel.split("/")), "rb") as src:
                                write_file(game.joinpath(*rel.split("/")), src)
                        else:
                            game.joinpath(*rel.split("/")).unlink()
                manifest["failed"] = f"{type(e).__name__}: {e}"
                (bdir / "backup.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
                log(f"install {name} by {by or 'this PC'} FAILED: {e}; put back {len(done)} file(s)")
                raise AgentError(f"the install stopped ({e}); the {len(done)} file(s) it had written were put back") from e
        after = installed(game)
        result.update(written=len(writes), new=len(new), backup=bdir.name, dll=after.get("dll", ""),
                      installed_version=after.get("version", ""))
        add_history(result)
        log(f"install {name} by {by or 'this PC'}: {len(writes)} written ({len(new)} new), {unchanged} unchanged, "
            f"adapter.json {adapter}, DLL {result['dll']}, backup {bdir.name}")
        return result
    finally:
        WORKING.release()


def receive(stream, name: str, n: int, want: str) -> Path:
    """The zip from a stream (the desk's request, or ssh's stdin on the Deck) into WORK/incoming, its SHA-256 checked
    against the desk's: the caller deletes it."""
    if not ZIP_NAME.fullmatch(name or ""):
        raise AgentError(f"{name!r} is not a package's name")
    if not 0 < n <= MAX_ZIP:
        raise AgentError("the zip is empty or far bigger than a package")
    incoming = WORK / "incoming"
    incoming.mkdir(parents=True, exist_ok=True)
    part = incoming / f"{name}.{os.getpid()}.{threading.get_ident()}.part"
    h = hashlib.sha256()
    try:
        with open(part, "wb") as out:
            left = n
            while left > 0:
                chunk = stream.read(min(1 << 20, left))
                if not chunk:
                    raise AgentError("the zip stopped coming part way")
                h.update(chunk)
                out.write(chunk)
                left -= len(chunk)
        if want and h.hexdigest() != want.lower():
            raise AgentError("the zip arrived different from the desk's (SHA-256)")
    except BaseException:
        with contextlib.suppress(OSError):
            part.unlink()
        raise
    return part


def restore(backup: str, by: str = "") -> dict:
    if not BACKUP_NAME.fullmatch(backup or ""):
        raise AgentError(f"{backup!r} is not an install's backup")
    bdir = BACKUPS / backup
    try:
        manifest = json.loads((bdir / "backup.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        raise AgentError(f"{backup} has no backup.json (only installs made by the agent can be put back)") from None
    if not WORKING.acquire(blocking=False):
        raise AgentError(f"{HOST} is installing or putting back something already")
    try:
        game = Path(manifest.get("game") or "")
        if not (game / "re5dx9.exe").is_file():
            raise AgentError(f"the game folder of that install is gone: {game}")
        check_closed()
        put, removed, left = 0, 0, []
        for rel in manifest.get("replaced") or []:
            with open(bdir.joinpath(*rel.split("/")), "rb") as src:
                write_file(game.joinpath(*rel.split("/")), src)
            put += 1
        for n in manifest.get("new") or []:
            p = game.joinpath(*str(n.get("path", "")).split("/"))
            if not p.is_file():
                continue
            if sha256_file(p) == n.get("sha256"):
                p.unlink()
                removed += 1
            else:
                left.append(n.get("path"))  # changed since: someone's own file now, kept
        at = now_iso()
        manifest["restored"] = at
        (bdir / "backup.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
        after = installed(game)
        result = {"action": "restore", "at": at, "by": by, "backup": backup, "package": manifest.get("package", ""),
                  "put_back": put, "removed": removed, "left": left, "dll": after.get("dll", ""),
                  "installed_version": after.get("version", "")}
        mark_restored(backup, at)
        add_history(result)
        log(f"restore {backup} by {by or 'this PC'}: {put} put back, {removed} removed, {len(left)} left, DLL {result['dll']}")
        return result
    finally:
        WORKING.release()


# ---------------------------------------------------------------------------------------------------------------- who asks

class Tailnet:
    """This PC's names on the tailnet and its owner's login, read again (at most every 30 s) when a request comes in
    under a name it does not know yet or from a login that is not an owner yet: at logon the agent may start before
    Tailscale is up, and a Tailscale still starting can give this PC's names without its owner (desktop-rjc1qut's agent,
    started at logon on 2026-12-19, refused the desk with 403 for four days: it had the names, so it never read again)."""

    def __init__(self) -> None:
        self.names: set[str] = set()
        self.owners: set[str] = {x.strip().lower() for x in os.environ.get("RM_AGENT_LOGINS", "").split(",") if x.strip()}
        self.read_at = 0.0
        self.lock = threading.Lock()

    def read(self) -> None:
        with self.lock:
            if time.time() - self.read_at < 30:
                return
            self.read_at = time.time()
            try:
                r = subprocess.run([tailscale_exe(), "status", "--json", "--self", "--peers=false"], capture_output=True,
                                   timeout=10, creationflags=NO_WINDOW)
                doc = json.loads(r.stdout.decode("utf-8", "replace"))
            except (OSError, ValueError, subprocess.SubprocessError):
                return
            me = doc.get("Self") or {}
            names = {str(me.get("HostName") or "").lower(), str(me.get("DNSName") or "").rstrip(".").lower()}
            long = str(me.get("DNSName") or "").rstrip(".").lower()
            if "." in long:
                names.add(long.split(".")[0])
            names |= {ip.lower() for ip in me.get("TailscaleIPs") or [] if "." in ip}
            self.names |= {n for n in names if n}
            user = (doc.get("User") or {}).get(str(me.get("UserID"))) or {}
            if user.get("LoginName"):
                self.owners.add(str(user["LoginName"]).lower())

    def allows(self, host: str, login: str) -> bool:
        name, _, port = host.rpartition(":")
        if port != str(PORT):
            return False
        if name not in self.names or login.lower() not in self.owners:
            self.read()
        return name in self.names and login.lower() in self.owners


TAILNET = Tailnet()


def serve() -> None:
    local = {f"127.0.0.1:{PORT}", f"localhost:{PORT}"}

    class Handler(BaseHTTPRequestHandler):
        server_version = "rm-pcagent"

        def log_message(self, fmt, *args):  # quiet: the installs log themselves
            pass

        def caller(self) -> str | None:
            """Who asks, or None for a request to refuse: this PC under its local names, or the tailnet's owner through
            tailscale serve (which sets Tailscale-User-Login and drops one sent by the client)."""
            host = self.headers.get("Host", "").lower()
            if host in local:
                return "this PC"
            login = self.headers.get("Tailscale-User-Login", "")
            if not login or not TAILNET.allows(host, login):
                return None
            return self.headers.get("X-RM-From", "")[:80] or login

        def reply(self, code: int, data) -> None:
            body = json.dumps(data).encode("utf-8") if not isinstance(data, bytes) else data
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8" if not isinstance(data, bytes)
                             else "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.wfile.write(body)

        def run(self, fn) -> None:
            try:
                data, code = fn(), 200
            except AgentError as e:
                data, code = {"error": str(e)}, 400
            except Exception as e:  # noqa: BLE001 - the desk shows it instead of a dead request
                log(f"error: {type(e).__name__}: {e}")
                data, code = {"error": f"{type(e).__name__}: {e}"}, 500
            self.reply(code, data)

        def do_GET(self):  # noqa: N802
            who = self.caller()
            if who is None:
                return self.reply(403, b"forbidden")
            path = urllib.parse.urlparse(self.path).path
            if path == "/":
                s = status()
                inst = s["installed"]
                text = (f"Rogue PC Agent on {HOST}: Rogue Desk installs packages here (its Package view, Install on your PCs).\n"
                        f"Game: {s['game'] or 'not found'}\n"
                        f"Installed: {inst.get('version') or '-'} (DLL {inst.get('dll') or '-'})"
                        f"{'; RE5 is running' if inst.get('running') else ''}\n")
                return self.reply(200, text.encode("utf-8"))
            if self.headers.get("X-RM-Agent") != "1":
                return self.reply(403, b"forbidden")
            if path == "/api/status":
                return self.run(status)
            self.reply(404, {"error": "not found"})

        def do_POST(self):  # noqa: N802
            # The custom header: another site's page cannot send it without a CORS answer this server never gives.
            who = self.caller()
            if who is None or self.headers.get("X-RM-Agent") != "1":
                return self.reply(403, b"forbidden")
            url = urllib.parse.urlparse(self.path)
            q = urllib.parse.parse_qs(url.query)
            if url.path == "/api/install":
                return self.run(lambda: self.install(q, who))
            if url.path == "/api/restore":
                return self.run(lambda: restore(str(self.json_body().get("backup", "")), who))
            self.reply(404, {"error": "not found"})

        def json_body(self) -> dict:
            n = int(self.headers.get("Content-Length") or 0)
            if n > 64 << 10:
                raise AgentError("request too large")
            try:
                data = json.loads(self.rfile.read(n) or b"{}")
            except ValueError:
                raise AgentError("bad request") from None
            return data if isinstance(data, dict) else {}

        def install(self, q: dict, who: str) -> dict:
            """The zip is the body, with its name, SHA-256 and the adapter.json choice in the query."""
            try:
                n = int(self.headers.get("Content-Length") or "")
            except ValueError:
                raise AgentError("the zip must come with its length") from None
            name = (q.get("name") or [""])[0]
            part = receive(self.rfile, name, n, (q.get("sha256") or [""])[0])
            try:
                return install(part, name, (q.get("adapter") or [""])[0] == "package", who)
            finally:
                with contextlib.suppress(OSError):
                    part.unlink()

    try:
        server = Server(("127.0.0.1", PORT), Handler)
    except OSError as e:
        log(f"port {PORT} is taken ({e}): is the agent already running?")
        raise SystemExit(1) from None
    TAILNET.read()
    log(f"Rogue PC Agent on http://127.0.0.1:{PORT}/ (pid {os.getpid()}); game: {find_game() or 'not found'}")
    short = next((n for n in sorted(TAILNET.names) if "." not in n), "")
    if short:
        log(f"  from the tailnet (with tailscale serve --bg --http {PORT} http://127.0.0.1:{PORT}): http://{short}:{PORT}/")
    with contextlib.suppress(KeyboardInterrupt):
        server.serve_forever()


# ---------------------------------------------------------------------------------------------------------------- setup

def pythonw() -> str:
    exe = Path(sys.executable)
    w = exe.with_name("pythonw.exe")
    return str(w if w.is_file() else exe)


def setup(undo: bool) -> int:
    import winreg  # noqa: PLC0415 - Windows only
    ts = tailscale_exe()
    if undo:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as k, contextlib.suppress(OSError):
            winreg.DeleteValue(k, RUN_VALUE)
        r = subprocess.run([ts, "serve", f"--http={PORT}", "off"], capture_output=True, text=True, creationflags=NO_WINDOW)
        print(f"logon start removed; tailscale serve --http={PORT} off: {(r.stdout + r.stderr).strip() or 'done'}")
        print("A running agent stays until it is ended (Task Manager: pythonw.exe) or the PC signs out.")
        return 0
    # The script's real path (G: is a subst made at sign-in by another Run value, maybe after this one starts).
    script = Path(__file__).resolve()
    command = f'"{pythonw()}" "{script}"'
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as k:
        winreg.SetValueEx(k, RUN_VALUE, 0, winreg.REG_SZ, command)
    print(f"logon start: HKCU Run \"{RUN_VALUE}\" = {command}")
    r = subprocess.run([ts, "serve", "--bg", "--http", str(PORT), f"http://127.0.0.1:{PORT}"], capture_output=True, text=True,
                       creationflags=NO_WINDOW)
    print(f"tailscale serve: {(r.stdout + r.stderr).strip() or 'done'}")
    if r.returncode:
        print("tailscale serve failed: run that line in a terminal as this user (an administrator one if it asks).")
    up = False
    with contextlib.suppress(OSError):
        with socket.create_connection(("127.0.0.1", PORT), timeout=1):
            up = True
    if up:
        print(f"the agent already answers on 127.0.0.1:{PORT} (restart it to run changed code)")
    else:
        subprocess.Popen([pythonw(), str(script)], cwd=str(REPO), creationflags=getattr(subprocess, "DETACHED_PROCESS", 0)
                         | getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0), close_fds=True)
        print("the agent is starting")
    TAILNET.read()
    short = next((n for n in sorted(TAILNET.names) if "." not in n), HOST)
    print(f"Rogue Desk reaches it at http://{short}:{PORT}/ (owner logins: {', '.join(sorted(TAILNET.owners)) or 'none read'})")
    return 1 if r.returncode else 0


# ---------------------------------------------------------------------------------------------------------------- terminal

def print_status() -> None:
    s = status()
    inst = s["installed"]
    print(f"{HOST}: game {s['game'] or 'not found'}")
    if inst:
        a = inst.get("adapter") or {}
        flags = ", ".join(k for k in ADAPTER_FLAGS if a.get(k)) or "none"
        print(f"  installed {inst.get('version') or '?'}  DLL {inst.get('dll') or '-'}"
              f"{'  (plugins differ: ' + ', '.join(inst['plugins_differ']) + ')' if inst.get('plugins_differ') else ''}"
              f"  adapter.json {a.get('bytes', '-')} bytes, on: {flags}{'  RE5 RUNNING' if inst.get('running') else ''}")
    for h in s["history"]:
        what = (f"install {h.get('package')}  ({h.get('written', 0)} written, adapter.json {h.get('adapter')}, backup "
                f"{h.get('backup') or '-'}{', put back ' + h['restored'] if h.get('restored') else ''})"
                if h.get("action") == "install" else f"put back {h.get('backup')}")
        print(f"  {h.get('at')}  {what}  by {h.get('by') or 'this PC'}")


def main(argv: list[str]) -> int:
    if sys.stdout is None or sys.stderr is None:  # pythonw at logon: no console, so a log
        WORK.mkdir(parents=True, exist_ok=True)
        out = open(WORK / "pcagent.log", "a", encoding="utf-8", buffering=1)  # noqa: SIM115 - open while it runs
        sys.stdout = sys.stdout or out
        sys.stderr = sys.stderr or out
    for stream in (sys.stdout, sys.stderr):
        with contextlib.suppress(AttributeError, ValueError):
            stream.reconfigure(errors="replace")
    global LOG_FILE
    args = list(argv)
    as_json, own = "--json" in args, "--package-adapter" in args
    args = [a for a in args if a not in ("--json", "--package-adapter")]
    by = "this PC"
    if "--by" in args:
        i = args.index("--by")
        by = (args[i + 1] if i + 1 < len(args) else by)[:80]
        del args[i:i + 2]
    if as_json:
        LOG_FILE = WORK / "pcagent.log"

    def answer(result: dict) -> None:  # with --json: one line, the result and the game as it is now
        print(json.dumps({"result": result, "status": status()}) if as_json else json.dumps(result, indent=1), flush=True)

    try:
        if not args or args[0] == "serve":
            serve()
        elif args[0] == "setup":
            return setup("--undo" in args)
        elif args[0] == "status":
            if as_json:
                print(json.dumps(status()), flush=True)
            else:
                print_status()
        elif args[0] == "install" and len(args) == 2:
            zip_path = Path(args[1])
            answer(install(zip_path, zip_path.name, own, by))
        elif args[0] == "install-stdin" and len(args) == 4 and args[2].isdigit():
            name = args[1]
            part = receive(sys.stdin.buffer, name, int(args[2]), args[3])
            try:
                answer(install(part, name, own, by))
            finally:
                with contextlib.suppress(OSError):
                    part.unlink()
        elif args[0] == "restore" and len(args) == 2:
            answer(restore(args[1], by))
        else:
            print(__doc__)
            return 2
    except AgentError as e:
        if as_json:
            print(json.dumps({"error": str(e)}), flush=True)
        else:
            print(f"pcagent: {e}", file=sys.stderr)
        return 1
    except Exception as e:  # noqa: BLE001 - with --json the desk shows it instead of a traceback it cannot read
        if not as_json:
            raise
        print(json.dumps({"error": f"{type(e).__name__}: {e}"}), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
