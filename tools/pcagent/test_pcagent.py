"""Rogue PC Agent's package reader: a by-hand ZIP installs with Fluffy Mod Manager's modinfo.ini at its root (since
d4076b6 every by-hand ZIP has one; 2026-12-10, 0.3.7f's install on the PC was refused with "'modinfo.ini' is not a file of
the by-hand package"), the ini is never written into the game, and any other stray root file is still refused.

    python tools/pcagent/test_pcagent.py   prints each check; exit 0 when all pass
"""
from __future__ import annotations

import hashlib
import io
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import pcagent  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def package(extra: dict[str, bytes]) -> zipfile.ZipFile:
    files = {"dinput8.dll": b"MZ dll", "RogueMercenaries/configs/economy.json": b"{}"}
    sums = "".join(f"{hashlib.sha256(b).hexdigest()} *{n}\n" for n, b in files.items())
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for n, b in {**files, pcagent.SUMS: sums.encode(), **extra}.items():
            z.writestr(n, b)
    buf.seek(0)
    return zipfile.ZipFile(buf)


def refused(z: zipfile.ZipFile, name: str) -> str:
    try:
        pcagent.read_package(z, name)
    except pcagent.AgentError as e:
        return str(e)
    return ""


ini = b"name=Rogue Mercenaries 0.3.7f Tester\nversion=0.3.7f\n"
for name in ("RogueMercenaries-0.3.7f-TesterBuild.zip", "RogueMercenaries-0.3.7f-TesterBuild-unlocked.zip",
             "RogueMercenaries-0.3.7f.zip"):
    pkg = pcagent.read_package(package({"modinfo.ini": ini}), name)
    check(set(pkg["files"]) == {"dinput8.dll", "RogueMercenaries/configs/economy.json", pcagent.SUMS},
          f"{name}: modinfo.ini at the root is read past and never installed")
check(pcagent.read_package(package({}), "RogueMercenaries-0.3.7e.zip")["version"] == "0.3.7e",
      "a ZIP from before modinfo.ini still reads")
check("is not a file of the by-hand package" in refused(package({"evil.dll": b"x"}), "RogueMercenaries-0.3.7f.zip"),
      "another root file is still refused")
check("is not a file of the by-hand package" in refused(package({"x/modinfo.ini": b"x"}), "RogueMercenaries-0.3.7f.zip"),
      "modinfo.ini is skipped at the root only")
check("SHA256SUMS" in refused(package({"RogueMercenaries/extra.txt": b"x"}), "RogueMercenaries-0.3.7f.zip"),
      "a file missing from SHA256SUMS.txt is still refused")

# Who asks: a Tailscale still starting at logon gives this PC's names but not its owner. The next read (30 s on) must
# still happen when the owner's login comes, though the name is known by then (desktop-rjc1qut, 2026-12-19 to 12-23).
class FakeStatus:
    def __init__(self, owner: bool) -> None:
        user = {"8321": {"LoginName": "Owner@Example.com"}} if owner else {}
        doc = {"Self": {"HostName": "DESKTOP-TEST", "DNSName": "desktop-test.tail0.ts.net.", "UserID": 8321 if owner else 0,
                        "TailscaleIPs": ["100.1.2.3", "fd7a::1"]}, "User": user}
        self.stdout = __import__("json").dumps(doc).encode()


real_run, statuses = pcagent.subprocess.run, []
pcagent.subprocess.run = lambda *a, **k: statuses.pop(0)
try:
    host = f"desktop-test:{pcagent.PORT}"
    net = pcagent.Tailnet()
    net.owners.clear()  # RM_AGENT_LOGINS on the machine running the tests must not count
    statuses[:] = [FakeStatus(owner=False)]
    check(not net.allows(host, "owner@example.com") and "desktop-test" in net.names and not net.owners,
          "a Tailscale still starting: the names are read, no owner yet, refused")
    net.read_at -= 31
    statuses[:] = [FakeStatus(owner=True)]
    check(net.allows(host, "owner@example.com"), "30 s on, the owner's login reads Tailscale again and is let in")
    check(not net.allows(host, "stranger@example.com") and not statuses, "another login is still refused")
    check(not net.allows(f"evil.example:{pcagent.PORT}", "owner@example.com"), "a name not this PC's is still refused")
    check(not net.allows("desktop-test:80", "owner@example.com"), "another port is still refused")
finally:
    pcagent.subprocess.run = real_run

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
