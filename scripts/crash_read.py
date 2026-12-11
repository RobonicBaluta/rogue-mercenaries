"""Read a crash dump the mod wrote (crash-<time>.dmp beside the logs; adapters/re5/src/crash.cpp) and name its addresses.

The Next Improvements workshop (2026-12-10, T1 "the crash reader first"): on a crash the mod writes a small minidump (every
thread's stack and registers, the module list, no heap). This names the crashing thread's calls: the mod's own by function,
file and line (its PDB, through dbghelp), the game's by the Ghidra project's function names (and re5_layout.h's kFn names),
other modules by name and offset. The stack is scanned, not unwound: a value counts as a return address only when the bytes
before it are a call (checked in the module's own bytes: the stored DLL, the dumped game), so what's left is short and real.

    python -I scripts/crash_read.py DUMP [--threads] [--report]     the crash, its calls; --report drafts the desk report
    python -I scripts/crash_read.py --store [DLL]                   keep a build's DLL + PDB in build/symbols (build_core does)
    python scripts/crash_read.py --export-game-names                the Ghidra project's functions -> build/symbols (pyghidra)

A tester's dump (rogue logs upload, Discord) matches its DLL by the PDB's GUID: every build made here is kept in
build/symbols/dinput8/<GUID><age>/ by build_core.ps1, so a dump from an older build still names its functions.
"""
import argparse
import bisect
import ctypes
import datetime
import os
import re
import shutil
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def shown(path):
    """A path as the messages print it: from the repo's root when it can be. Not across drives: on desktop-rjc1qut G: is a
    subst of D:\\Proyectos, and a worktree's main checkout (the merge gate's symbol store) comes back on D:."""
    try:
        return os.path.relpath(path, ROOT)
    except ValueError:
        return path


def main_checkout(repo):
    """From a git worktree (the desk's merge gate builds in one), the main checkout: one symbol store for every build."""
    git = os.path.join(repo, ".git")
    if os.path.isfile(git):
        m = re.match(r"gitdir:\s*(.+)", open(git, encoding="utf-8").read().strip())
        if m:
            gitdir = os.path.normpath(os.path.join(repo, m.group(1).strip()))
            parent = os.path.dirname(gitdir)
            if os.path.basename(parent) == "worktrees" and os.path.basename(os.path.dirname(parent)) == ".git":
                return os.path.dirname(os.path.dirname(parent))
    return repo


SYMBOLS = os.path.join(main_checkout(ROOT), "build", "symbols")
DEFAULT_DLL = os.path.join(ROOT, "build", "win32", "adapters", "re5", "Release", "dinput8.dll")
GAME_IMAGE = os.path.join(ROOT, "build", "dump", "re5dx9_mem.exe")  # the game as it runs, 1:1 (research/ghidra.md)
GAME_NAMES = os.path.join(SYMBOLS, "re5dx9_functions.tsv")
LAYOUT = os.path.join(ROOT, "adapters", "re5", "src", "re5_layout.h")
GAME_CODE = (0x00401000, 0x00F4A000)
OUR_DLLS = ("dinput8.dll", "roguemercenaries.asi", "roguemercenaries.dll")

EXCEPTIONS = {
    0xC0000005: "access violation", 0xC000001D: "illegal instruction", 0xC0000096: "privileged instruction",
    0xC00000FD: "stack overflow", 0xC0000094: "integer divide by zero", 0xC000008C: "array bounds exceeded",
    0xC0000409: "stack buffer overrun (fast fail)", 0xE06D7363: "C++ exception", 0x80000003: "breakpoint",
    0xE0000F47: "the game's fatal error (its message box; the mod's made-up code)",
}


# ---- the minidump ------------------------------------------------------------------------------------------------------------
class Dump:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        if d[:4] != b"MDMP":
            raise SystemExit(f"{path}: not a minidump")
        _, _, count, rva, _, stamp, _ = struct.unpack_from("<IIIIIIQ", d, 0)
        self.time = datetime.datetime.fromtimestamp(stamp)
        self.streams = {}
        for i in range(count):
            kind, size, at = struct.unpack_from("<III", d, rva + 12 * i)
            self.streams.setdefault(kind, (at, size))
        self.modules = self._modules()
        self.threads = self._threads()
        self.memory = self._memory()
        self.exception = self._exception()
        self.arch = struct.unpack_from("<H", d, self.streams[7][0])[0] if 7 in self.streams else None

    def string(self, rva):
        n = struct.unpack_from("<I", self.data, rva)[0]
        return self.data[rva + 4:rva + 4 + n].decode("utf-16-le", "replace")

    def _modules(self):
        out = []
        if 4 not in self.streams:
            return out
        at = self.streams[4][0]
        n = struct.unpack_from("<I", self.data, at)[0]
        for i in range(n):
            m = at + 4 + 108 * i
            base, size, _, stamp, name_rva = struct.unpack_from("<QIIII", self.data, m)
            cv_size, cv_rva = struct.unpack_from("<II", self.data, m + 24 + 52)
            path = self.string(name_rva)
            guid = age = pdb = None
            cv = self.data[cv_rva:cv_rva + cv_size]
            if cv[:4] == b"RSDS" and len(cv) >= 24:
                g = cv[4:20]
                guid = "%08X%04X%04X%s" % (struct.unpack_from("<IHH", g) + (g[8:].hex().upper(),))
                age = struct.unpack_from("<I", cv, 20)[0]
                pdb = cv[24:].split(b"\0")[0].decode("utf-8", "replace")
            out.append({"base": base, "size": size, "stamp": stamp, "path": path, "name": os.path.basename(path.replace("\\", "/")),
                        "guid": guid, "age": age, "pdb": pdb})
        out.sort(key=lambda m: m["base"])
        return out

    def _threads(self):
        out = {}
        if 3 not in self.streams:
            return out
        at = self.streams[3][0]
        n = struct.unpack_from("<I", self.data, at)[0]
        for i in range(n):
            t = at + 4 + 48 * i
            tid, _, _, _, teb, stack_start, stack_size, stack_rva, ctx_size, ctx_rva = struct.unpack_from("<IIIIQQIIII", self.data, t)
            out[tid] = {"id": tid, "stack": (stack_start, stack_size, stack_rva), "context": self.context(ctx_rva, ctx_size)}
        return out

    def context(self, rva, size):
        if size < 0xCC:
            return {}
        names = {"edi": 0x9C, "esi": 0xA0, "ebx": 0xA4, "edx": 0xA8, "ecx": 0xAC, "eax": 0xB0, "ebp": 0xB4, "eip": 0xB8, "esp": 0xC4}
        return {k: struct.unpack_from("<I", self.data, rva + off)[0] for k, off in names.items()}

    def _memory(self):
        out = []
        if 5 in self.streams:
            at = self.streams[5][0]
            n = struct.unpack_from("<I", self.data, at)[0]
            for i in range(n):
                start, size, rva = struct.unpack_from("<QII", self.data, at + 4 + 16 * i)
                out.append((start, size, rva))
        for t in self.threads.values():
            out.append(t["stack"])
        out.sort()
        return out

    def read_u32(self, address):
        for start, size, rva in self.memory:
            if start <= address and address + 4 <= start + size:
                return struct.unpack_from("<I", self.data, rva + address - start)[0]
        return None

    def _exception(self):
        if 6 not in self.streams:
            return None
        at = self.streams[6][0]
        tid = struct.unpack_from("<I", self.data, at)[0]
        code, flags, _, address, nparams = struct.unpack_from("<IIQQI", self.data, at + 8)
        params = struct.unpack_from("<15Q", self.data, at + 8 + 32)[:nparams]
        ctx_size, ctx_rva = struct.unpack_from("<II", self.data, at + 8 + 152)
        return {"thread": tid, "code": code, "address": address, "params": params, "context": self.context(ctx_rva, ctx_size)}

    def module_at(self, address):
        for m in self.modules:
            if m["base"] <= address < m["base"] + m["size"]:
                return m
        return None


# ---- a module's own bytes (to check that a return address follows a call) ----------------------------------------------------
class Image:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        count, opt = struct.unpack_from("<H", self.data, pe + 6)[0], struct.unpack_from("<H", self.data, pe + 20)[0]
        self.base = struct.unpack_from("<I", self.data, pe + 24 + 28)[0]
        self.sections = []
        for i in range(count):
            _, vsize, va, rsize, raw = struct.unpack_from("<8sIIII", self.data, pe + 24 + opt + 40 * i)
            self.sections.append((va, max(vsize, rsize), raw, rsize))

    def byte_at(self, rva):
        for va, size, raw, rsize in self.sections:
            if va <= rva < va + size:
                return self.data[raw + rva - va] if rva - va < rsize else 0
        return None

    def follows_call(self, rva):
        b = [self.byte_at(rva - k) for k in range(8)]  # b[k] = the byte k before the return address
        if any(x is None for x in b[1:8]):
            return False
        if b[5] == 0xE8:
            return True  # call rel32
        for k in (2, 3, 4, 6, 7):
            if b[k] != 0xFF:
                continue
            modrm = b[k - 1]
            mod, reg, rm = modrm >> 6, (modrm >> 3) & 7, modrm & 7
            if reg != 2:
                continue
            length = 2 + (1 if rm == 4 and mod != 3 else 0) + {0: 4 if rm == 5 else 0, 1: 1, 2: 4, 3: 0}[mod]
            if mod == 0 and rm == 4 and (b[k - 2] & 7) == 5:
                length += 4  # SIB with no base: disp32
            if length == k:
                return True
        return False


# ---- names ---------------------------------------------------------------------------------------------------------------------
class OurSymbols:
    """The mod's DLL by its PDB, through dbghelp (System32's, which reads a 32-bit PDB from 64-bit Python)."""

    def __init__(self, module, folder):
        self.ok = False
        self.folder = folder
        try:
            self.dh = ctypes.WinDLL(os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "dbghelp.dll"))
        except OSError:
            return
        dh = self.dh
        dh.SymSetOptions.restype = ctypes.c_uint32
        dh.SymInitializeW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_bool]
        dh.SymLoadModuleExW.restype = ctypes.c_uint64
        dh.SymLoadModuleExW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.c_uint64,
                                        ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]
        dh.SymFromAddrW.argtypes = [ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64), ctypes.c_void_p]
        dh.SymGetLineFromAddrW64.argtypes = [ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint32), ctypes.c_void_p]
        self.process = ctypes.c_void_p(0x52C5)  # any unique value: no live process
        dh.SymSetOptions(0x2 | 0x10 | 0x200 | 0x400)  # UNDNAME, LOAD_LINES, FAIL_CRITICAL_ERRORS, EXACT_SYMBOLS
        if not dh.SymInitializeW(self.process, folder, False):
            return
        dll = os.path.join(folder, module["name"])
        if not os.path.exists(dll):
            dll = os.path.join(folder, "dinput8.dll")
        self.ok = dh.SymLoadModuleExW(self.process, None, dll, None, module["base"], module["size"], None, 0) != 0

    def name(self, address):
        if not self.ok:
            return None, None
        class Info(ctypes.Structure):
            _fields_ = [("SizeOfStruct", ctypes.c_uint32), ("TypeIndex", ctypes.c_uint32), ("Reserved", ctypes.c_uint64 * 2),
                        ("Index", ctypes.c_uint32), ("Size", ctypes.c_uint32), ("ModBase", ctypes.c_uint64),
                        ("Flags", ctypes.c_uint32), ("Value", ctypes.c_uint64), ("Address", ctypes.c_uint64),
                        ("Register", ctypes.c_uint32), ("Scope", ctypes.c_uint32), ("Tag", ctypes.c_uint32),
                        ("NameLen", ctypes.c_uint32), ("MaxNameLen", ctypes.c_uint32), ("Name", ctypes.c_wchar * 1024)]
        class Line(ctypes.Structure):
            _fields_ = [("SizeOfStruct", ctypes.c_uint32), ("Key", ctypes.c_void_p), ("LineNumber", ctypes.c_uint32),
                        ("FileName", ctypes.c_wchar_p), ("Address", ctypes.c_uint64)]
        info = Info()
        info.SizeOfStruct = 88  # sizeof(SYMBOL_INFOW) on x64, its one-letter name included
        info.MaxNameLen = 1023
        disp = ctypes.c_uint64(0)
        text = None
        if self.dh.SymFromAddrW(self.process, address, ctypes.byref(disp), ctypes.byref(info)):
            text = f"{info.Name}+0x{disp.value:X}" if disp.value else info.Name
        line = Line()
        line.SizeOfStruct = ctypes.sizeof(Line)
        ldisp = ctypes.c_uint32(0)
        where = None
        if self.dh.SymGetLineFromAddrW64(self.process, address, ctypes.byref(ldisp), ctypes.byref(line)):
            path = line.FileName or ""
            norm = path.replace("\\", "/")
            root = ROOT.replace("\\", "/")
            if norm.lower().startswith(root.lower() + "/"):
                norm = norm[len(root) + 1:]
            where = f"{norm}:{line.LineNumber}"
        return text, where


class GameNames:
    """The game's functions: build/symbols/re5dx9_functions.tsv (--export-game-names), the mod's own names from re5_layout.h."""

    def __init__(self):
        self.starts, self.ends, self.names = [], [], []
        self.layout = {}
        if os.path.exists(LAYOUT):
            for m in re.finditer(r"constexpr\s+std::uintptr_t\s+(k\w+)\s*=\s*(0x[0-9A-Fa-f]+)", open(LAYOUT, encoding="utf-8").read()):
                self.layout.setdefault(int(m.group(2), 16), m.group(1))
        if os.path.exists(GAME_NAMES):
            rows = []
            for line in open(GAME_NAMES, encoding="utf-8"):
                parts = line.rstrip("\n").split("\t")
                if len(parts) >= 3:
                    rows.append((int(parts[0], 16), int(parts[1], 16), parts[2]))
            rows.sort()
            self.starts = [r[0] for r in rows]
            self.ends = [r[1] for r in rows]
            self.names = [r[2] for r in rows]

    def name(self, address):
        i = bisect.bisect_right(self.starts, address) - 1
        if i >= 0 and address <= self.ends[i]:
            start, name = self.starts[i], self.names[i]
            ours = self.layout.get(start)
            label = f"{name} ({ours})" if ours and ours not in name else name
            return f"{label}+0x{address - start:X}" if address != start else label
        # No table (or outside every function): the nearest of the mod's own names below, within 4 KB.
        below = [a for a in self.layout if a <= address and address - a < 0x1000 and GAME_CODE[0] <= a < GAME_CODE[1]]
        if below:
            a = max(below)
            return f"near {self.layout[a]} (0x{a:08X})+0x{address - a:X}"
        return None


# ---- the symbol store ----------------------------------------------------------------------------------------------------------
def pe_codeview(path):
    """(GUID, age) of a PE's RSDS debug record."""
    img = Image(path)
    data = img.data
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    dirs = pe + 24 + (96 if magic == 0x10B else 112)
    rva, size = struct.unpack_from("<II", data, dirs + 6 * 8)
    for i in range(size // 28):
        entry_rva = rva + 28 * i
        off = next((raw + entry_rva - va for va, sz, raw, rs in img.sections if va <= entry_rva < va + sz), None)
        if off is None:
            continue
        kind = struct.unpack_from("<I", data, off + 12)[0]  # IMAGE_DEBUG_DIRECTORY: Type at 12, PointerToRawData at 24
        raw_off = struct.unpack_from("<I", data, off + 24)[0]
        if kind == 2 and data[raw_off:raw_off + 4] == b"RSDS":
            g = data[raw_off + 4:raw_off + 20]
            guid = "%08X%04X%04X%s" % (struct.unpack_from("<IHH", g) + (g[8:].hex().upper(),))
            return guid, struct.unpack_from("<I", data, raw_off + 20)[0]
    return None, None


def store(dll):
    pdb = os.path.splitext(dll)[0] + ".pdb"
    if not (os.path.exists(dll) and os.path.exists(pdb)):
        sys.exit(f"store: {dll} and its .pdb are needed")
    guid, age = pe_codeview(dll)
    if not guid:
        sys.exit(f"store: {dll} has no PDB record")
    folder = os.path.join(SYMBOLS, "dinput8", f"{guid}{age:X}")
    os.makedirs(folder, exist_ok=True)
    for f in (dll, pdb):
        shutil.copy2(f, os.path.join(folder, os.path.basename(f)))
    print(f"crash_read: {os.path.basename(dll)} kept in {shown(folder)}")


def find_symbols(module):
    if not module.get("guid"):
        return None
    folder = os.path.join(SYMBOLS, "dinput8", f"{module['guid']}{module['age']:X}")
    if os.path.exists(os.path.join(folder, "dinput8.pdb")):
        return folder
    if os.path.exists(DEFAULT_DLL) and pe_codeview(DEFAULT_DLL) == (module["guid"], module["age"]):
        return os.path.dirname(DEFAULT_DLL)
    return None


def export_game_names():
    os.environ.setdefault("GHIDRA_INSTALL_DIR", r"G:\tools\ghidra-dl\ghidra_12.2_PUBLIC")
    os.environ.setdefault("JAVA_HOME", r"C:\Program Files\Eclipse Adoptium\jdk-25.0.5.8-hotspot")
    import pyghidra  # noqa: needs the Ghidra project closed (the MCP server holds its lock)
    pyghidra.start()
    os.makedirs(SYMBOLS, exist_ok=True)
    count = 0
    with pyghidra.open_program(GAME_IMAGE, project_location=r"G:\tools\ghidra-proj", project_name="re5", analyze=False,
                               nested_project_location=False) as flat:
        fm = flat.getCurrentProgram().getFunctionManager()
        with open(GAME_NAMES + ".tmp", "w", encoding="utf-8", newline="\n") as out:
            for fn in fm.getFunctions(True):
                body = fn.getBody()
                out.write(f"{fn.getEntryPoint().getOffset():08X}\t{body.getMaxAddress().getOffset():08X}\t{fn.getName()}\n")
                count += 1
    os.replace(GAME_NAMES + ".tmp", GAME_NAMES)
    print(f"crash_read: {count} game functions -> {shown(GAME_NAMES)}")


# ---- the reading -----------------------------------------------------------------------------------------------------------------
def read(path, all_threads, report):
    dump = Dump(path)
    if dump.arch not in (None, 0):
        print(f"note: this dump's processor architecture is {dump.arch} (0 = x86 expected)")
    # The mod's DLL, not Windows' own dinput8.dll (the mod loads that one too, to pass input on).
    ours = next((m for m in dump.modules if m["name"].lower() in OUR_DLLS and m["guid"]
                 and not re.search(r"[\\/]windows[\\/](system32|syswow64)[\\/]", m["path"], re.I)), None)
    sym_folder = find_symbols(ours) if ours else None
    our_syms = OurSymbols(ours, sym_folder) if sym_folder else None
    our_image = Image(os.path.join(sym_folder, "dinput8.dll")) if sym_folder and os.path.exists(os.path.join(sym_folder, "dinput8.dll")) else None
    game_image = Image(GAME_IMAGE) if os.path.exists(GAME_IMAGE) else None
    game = GameNames()

    def describe(address):
        m = dump.module_at(address)
        if not m:
            return "?", None, None
        where = f"{m['name']}+0x{address - m['base']:X}"
        if m is ours and our_syms:
            fn, line = our_syms.name(address)
            return where, fn, line
        if m["name"].lower() == "re5dx9.exe":
            return where, game.name(address), None
        return where, None, None

    def plausible(address):
        m = dump.module_at(address)
        if not m:
            return False
        if m is ours:
            return our_image.follows_call(address - m["base"]) if our_image else True
        if m["name"].lower() == "re5dx9.exe":
            if not (GAME_CODE[0] <= address < GAME_CODE[1]):
                return False
            return game_image.follows_call(address - game_image.base) if game_image else True
        return False  # system modules: no bytes to check against, and their frames are rarely the story

    def calls(thread, context, limit=40):
        out = [context["eip"]] if context.get("eip") else []
        start, size, _ = thread["stack"]
        esp = context.get("esp", start)
        at = max(esp, start)
        while at + 4 <= start + size and at < esp + 0x10000 and len(out) < limit:
            value = dump.read_u32(at)
            if value and plausible(value) and (not out or out[-1] != value):
                out.append(value)
            at += 4
        return out

    lines = []
    say = lines.append
    say(f"{os.path.basename(path)}: written {dump.time:%Y-%m-%d %H:%M:%S}")
    if ours:
        state = f"symbols {shown(sym_folder)}" if sym_folder else "NO SYMBOLS for this build (not in build/symbols)"
        say(f"the mod: {ours['path']} (PDB {ours['guid']}{ours['age']:X}; {state})")
    if not game.starts:
        say("the game's names: re5_layout.h only (run --export-game-names once for the Ghidra project's)")
    ex = dump.exception
    if ex:
        code = ex["code"]
        what = EXCEPTIONS.get(code, "")
        if code == 0xC0000005 and len(ex["params"]) >= 2:
            what += f", {['reading', 'writing', '', '', '', '', '', '', 'executing'][ex['params'][0]] if ex['params'][0] in (0, 1, 8) else 'touching'} 0x{ex['params'][1]:08X}"
        where, fn, line = describe(ex["address"])
        say(f"exception 0x{code:08X} ({what}) at {ex['address']:08X} = {where}" + (f" = {fn}" if fn else "") + (f" ({line})" if line else ""))
        c = ex["context"]
        if c:
            say("registers: " + " ".join(f"{k}={c[k]:08X}" for k in ("eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp", "eip")))
    order = [ex["thread"]] if ex and ex["thread"] in dump.threads else []
    if all_threads:
        order += [t for t in dump.threads if t not in order]
    frames_text = []
    for tid in order:
        t = dump.threads[tid]
        context = ex["context"] if ex and tid == ex["thread"] and ex["context"] else t["context"]
        say("")
        say(f"thread {tid}" + (" (the crash)" if ex and tid == ex["thread"] else "") + ": its calls, newest first (a stack scan: return addresses after a call)")
        for i, address in enumerate(calls(t, context, 40 if tid == order[0] else 12)):
            where, fn, line = describe(address)
            if i > 0 and not our_image and dump.module_at(address) is ours:
                fn = "(unchecked: this build's DLL is not in build/symbols, so this may be data, not a call)"
            text = f"  #{i:<2} {address:08X} {where:<26} {fn or ''}" + (f"  {line}" if line else "")
            say(text.rstrip())
            if tid == order[0]:
                frames_text.append(text.strip())
    say("")
    say("modules: " + ", ".join(f"{m['name']}@{m['base']:08X}" for m in dump.modules if m["name"].lower() in OUR_DLLS + ("re5dx9.exe",))
        + f" (+{len(dump.modules)} in all)")
    others = [m["name"] for m in dump.modules if m["name"].lower().endswith((".asi",)) or "plugins" in m["path"].lower()]
    if others:
        say("other mods loaded: " + ", ".join(others))
    print("\n".join(lines))
    if report:
        first_ours = next((f for f in frames_text if "dinput8.dll" in f), None)
        print("\n--- desk report draft ---")
        title = "Crash"
        if ex:
            title += f": {EXCEPTIONS.get(ex['code'], hex(ex['code']))} in {describe(ex['address'])[0]}"
        print(f"**{title}** ({os.path.basename(path)})")
        if first_ours:
            print(f"- The mod's newest frame: `{first_ours}`")
        print("- Calls (newest first):")
        for f in frames_text[:12]:
            print(f"  - `{f}`")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("dump", nargs="?")
    ap.add_argument("--threads", action="store_true", help="every thread, not only the crashing one")
    ap.add_argument("--report", action="store_true", help="draft the desk report")
    ap.add_argument("--store", nargs="?", const=DEFAULT_DLL, metavar="DLL", help="keep a build's DLL and PDB in build/symbols")
    ap.add_argument("--export-game-names", action="store_true", help="the Ghidra project's function names (needs pyghidra)")
    a = ap.parse_args()
    if a.store:
        store(a.store)
    elif a.export_game_names:
        export_game_names()
    elif a.dump:
        read(a.dump, a.threads, a.report)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()
