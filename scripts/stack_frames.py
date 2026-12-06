"""Stack frames of the mod's DLL: every function that asks for more than a page of stack, biggest first.

The game's thread has little stack left where the mod's hooks run (about 56 KB where the menus build at an arena's end: a
0.3.6 log, 2026-12-04 18:19:47, the stack probe of a 53,744-byte frame faulting at its end, with Enhanced Movement at
240 fps). A frame over the budget fails this check unless it is listed in ALLOWED with the thread it runs on.

    python -I scripts/stack_frames.py [DLL] [--budget BYTES] [--top N]

DLL defaults to build/win32/adapters/re5/Release/dinput8.dll; its .pdb beside it names the functions. dumpbin comes from
the Visual Studio Build Tools. A probe far past its label (more than 0x40 bytes) is in a function dumpbin left unnamed
(a lambda, an inlined helper's own copy): it is shown as "after LABEL".
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_DLL = os.path.join(ROOT, "build", "win32", "adapters", "re5", "Release", "dinput8.dll")
DEFAULT_BUDGET = 16 * 1024

# Functions allowed a bigger frame, each with why it is safe: none runs on the game's thread.
ALLOWED = {
    "?ComputeIdentity@online@rmre5@@": "once at the mod's start, on the thread that loads it (the process's 2 MB stack)",
    "?ExtractStreams20@@": "UnRAR, on the mods folder's unpacking thread",
    "?ExtractACL20@@": "UnRAR, on the mods folder's unpacking thread",
    "?DoGetComment@Archive@@": "UnRAR, on the mods folder's unpacking thread",
    "?ReadSubData@Archive@@": "UnRAR, on the mods folder's unpacking thread",
}


def dumpbin():
    found = sorted(glob.glob(r"C:\Program Files (x86)\Microsoft Visual Studio\2022\*\VC\Tools\MSVC\*\bin\Hostx64\x86\dumpbin.exe"))
    if not found:
        sys.exit("dumpbin.exe not found (Visual Studio 2022 Build Tools)")
    return found[-1]


def frames(dll):
    text = subprocess.run([dumpbin(), "-nologo", "-disasm:nobytes", dll], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", check=True).stdout
    # The probe by its code too (push ecx; lea ecx,[esp+4]; sub ecx,eax; sbb eax,eax), for a DLL without its .pdb.
    lines = text.splitlines()
    probes = set()
    for i in range(len(lines) - 3):
        seq = [re.sub(r"^\s+[0-9A-F]{8}: ", "", lines[i + k]).split() for k in range(4)]
        if [" ".join(s) for s in seq] == ["push ecx", "lea ecx,[esp+4]", "sub ecx,eax", "sbb eax,eax"]:
            probes.add(lines[i].split(":")[0].strip())
    label, label_at, recent, out = "?", 0, [], []
    for line in lines:
        if line and not line[0].isspace() and line.endswith(":"):
            label, label_at, recent = line[:-1], None, []
            continue
        m = re.match(r"\s+([0-9A-F]{8}): (.*)", line)
        if not m:
            continue
        at, ins = int(m.group(1), 16), m.group(2)
        if label_at is None:
            label_at = at
        if ins.startswith("call") and ("__alloca_probe" in ins or "__chkstk" in ins or ins.split()[-1] in probes):
            size = next((int(s.group(1), 16) for s in (re.search(r"mov\s+eax,([0-9A-F]+)h", r) for r in reversed(recent[-4:])) if s), 0)
            where = label if at - label_at <= 0x40 else f"after {label}"
            out.append((size, at, where))
        recent.append(ins)
    return sorted(out, reverse=True)


def main():
    args = sys.argv[1:]
    budget, top = DEFAULT_BUDGET, 12
    if "--budget" in args:
        i = args.index("--budget"); budget = int(args[i + 1], 0); del args[i:i + 2]
    if "--top" in args:
        i = args.index("--top"); top = int(args[i + 1], 0); del args[i:i + 2]
    dll = args[0] if args else DEFAULT_DLL
    rows = frames(dll)
    bad = []
    for size, at, where in rows[:top]:
        allowed = next((why for key, why in ALLOWED.items() if where.startswith(key)), None)
        mark = "ok" if size <= budget else ("allowed: " + allowed if allowed else "OVER BUDGET")
        print(f"{size:7d}  {at:08X}  {where[:110]}  [{mark}]")
    for size, at, where in rows:
        if size > budget and not any(where.startswith(key) for key in ALLOWED):
            bad.append((size, at, where))
    print(f"{len(rows)} frames over a page; budget {budget} bytes; {len(bad)} over it")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
