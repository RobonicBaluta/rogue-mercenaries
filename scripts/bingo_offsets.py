"""Read a Project Bingo download (re4_enemies.dll, or the zip it comes in) and print what bingo_units.cpp needs from it.

    python -I scripts/bingo_offsets.py "E:\\Descargas\\RE4 Enemies V3 1326 3 ....zip"
    python -I scripts/bingo_offsets.py path\\to\\re4_enemies.dll

Desk project-bingo-v3-check-it-before-it-join (the user's pick, 2026-12-18: each new version is checked before El Gigante
comes with it). Its DLL keeps the names of its own functions and data (a MinGW build with its COFF symbols), so the places
are found by name:

- the six places of adapters/re5/src/bingo_versions.h, its stamp and its size, and the row to paste there if it is new;
- the climb check's first bytes, up to the first address in it (relocated at load, so not compared);
- the game's code it patches (each address its _ensure_runtime gives _patch_gigante_presentation, and whether it writes a
  call or a jump there), and which of them fall in the bytes our own start-up check reads (re5_layout.h kSignatures): such a
  one needs `shared` there (V3: 0x00B73B50);
- every other use of an address in those bytes, as its other functions may write the game's code without that call: its
  calls of game functions and its reads of the game's bytes only counted, the rest listed. V2 lists 7 and V3 12, none a
  write: segment_hit in its own check of the game's bytes (_install_chainsaw_hooks' table, _ensure_runtime's _in_image),
  enemy_change_action as the old value of a class table's slot _em10_patch_probe swaps (0x00F71A0C, not its code),
  addresses loaded for later; V3's five more are its player_equip_cell patch (the start, the resume at +6, a compare).

It reads the file as data only (run it with -I). What it cannot say: whether his climb, his Cut and his death still work as
the mod expects. That is read in the code (research/re5-engine-map.md "Project Bingo"), and then played.
"""
import pathlib
import re
import struct
import sys
import zipfile

REPO = pathlib.Path(__file__).resolve().parent.parent
GAME_BASE = 0x400000
NAMES = {  # bingo_versions.h's fields, by the names its DLL keeps
    "climbCheck": "_validate_gigante_climb",
    "parasiteHit": "_gigante_plaga_amount",
    "parasiteTable": "_mount_plaga_table",
    "activeMount": "_active_mount",
    "giantVtable": "_gigante_actor_vtable",
    "selectPlayer": "_gigante_select_player",
    "giantDraw": "_gigante_palette",  # its Giant's table +0x64 (bingo_units.cpp GiantDrawDetour)
}
FAR_LIMIT = bytes.fromhex("F9021550")  # 1e10f: its only one in .rdata
# Its reaches of the game's two functions Enhanced Movement takes calls of too (adapters/re5/src/em_bingo_chain.h): each an
# `add eax, imm32` with the function's offset from the game's base, in the functions named here (bingo_versions.h's
# messageReach, then cameraReaches in this order).
REACHES = (
    ("messageReach", 0x3D6C80, ("_gigante_prompt_message",)),
    ("cameraReaches", 0x437D30, ("@update_mount_view@12", "@warning_view@12")),
)


def read_dll(path):
    path = pathlib.Path(path)
    if path.suffix.lower() == ".zip":
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if n.lower().endswith("re4_enemies.dll")]
            if len(names) != 1:
                sys.exit(f"{path.name}: {len(names)} re4_enemies.dll in it")
            return z.read(names[0])
    return path.read_bytes()


class Pe:
    def __init__(self, d):
        self.d = d
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        if d[pe:pe + 4] != b"PE\0\0":
            sys.exit("not a PE file")
        _, nsec, self.stamp, symptr, nsym, optsz = struct.unpack_from("<HHIIIH", d, pe + 4)
        opt = pe + 24
        self.base = struct.unpack_from("<I", d, opt + 28)[0]
        self.image = struct.unpack_from("<I", d, opt + 56)[0]
        reloc_rva, reloc_size = struct.unpack_from("<II", d, opt + 96 + 5 * 8)
        strtab = symptr + nsym * 18
        self.secs = []
        for i in range(nsec):
            nm, vsz, va, rsz, rptr = struct.unpack_from("<8sIIII", d, opt + optsz + i * 40)
            nm = nm.rstrip(b"\0").decode("latin1")
            if nm.startswith("/"):
                nm = self.cstr(strtab + int(nm[1:]))
            self.secs.append((nm, va, vsz, rptr, rsz))
        self.syms = {}
        i = 0
        while symptr and i < nsym:
            e = d[symptr + i * 18:symptr + i * 18 + 18]
            nm = self.cstr(strtab + struct.unpack_from("<I", e, 4)[0]) if e[:4] == b"\0\0\0\0" else e[:8].rstrip(b"\0").decode("latin1")
            val, sec, _, _, aux = struct.unpack_from("<IhHBB", e, 8)
            if sec > 0:
                self.syms.setdefault(nm, self.secs[sec - 1][1] + val)
            i += 1 + aux
        self.relocs = set()
        at = self.off(reloc_rva) if reloc_size else None
        end = at + reloc_size if at is not None else 0
        while at is not None and at < end:
            page, size = struct.unpack_from("<II", d, at)
            if size < 8:
                break
            for k in range((size - 8) // 2):
                w = struct.unpack_from("<H", d, at + 8 + 2 * k)[0]
                if w >> 12 == 3:
                    self.relocs.add(page + (w & 0xFFF))
            at += size

    def cstr(self, o):
        return self.d[o:self.d.index(b"\0", o)].decode("latin1")

    def sec(self, name):
        return next(s for s in self.secs if s[0] == name)

    def off(self, rva):
        for _, va, vsz, rptr, rsz in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return rptr + rva - va
        return None


def signatures():
    """re5_layout.h's start-up check: ([(name, va, length, shared, its bytes)], [names whose address it could not read])."""
    text = (REPO / "adapters/re5/src/re5_layout.h").read_text(encoding="utf-8")
    consts = {m[1]: int(m[2], 16) for m in re.finditer(r"constexpr std::uintptr_t (k\w+) = (0x[0-9A-Fa-f]+);", text)}
    out, unread = [], []
    entry = (r'\{"(\w+)",\s*(?:addr::)?(k\w+|0x[0-9A-Fa-f]+)(?:\s*([+-])\s*(0x[0-9A-Fa-f]+|\d+))?,'
             r'\s*((?:"[0-9A-F? ]+"\s*)+)(?:,\s*(\d+))?\}')
    for m in re.finditer(entry, text):
        va = int(m[2], 16) if m[2].startswith("0x") else consts.get(m[2])
        if va is None:
            unread.append(m[1])
            continue
        if m[3]:
            va += int(m[4], 0) if m[3] == "+" else -int(m[4], 0)
        sig = " ".join(re.findall(r'"([^"]*)"', m[5])).split()
        out.append((m[1], va, len(sig), int(m[6] or 0), sig))
    # An entry this reader's pattern does not take at all (a new way of writing one) is named too, never skipped quietly.
    table = text[text.find("kSignatures"):]
    taken = {s[0] for s in out} | set(unread)
    unread += [n for n in re.findall(r'^\s*\{"(\w+)",', table, re.M) if n not in taken]
    return out, unread


def disassembler():
    """capstone's 32-bit x86 decoder, or None. -I leaves out the user's own site-packages, where capstone is: that one
    folder is added back (never the download's or the working folder)."""
    try:
        import capstone
    except ImportError:
        import site
        sys.path.append(site.getusersitepackages())
        try:
            import capstone
        except ImportError:
            return None
    return capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)


def function_of(pe, rva):
    """(name, start) of the named function this code address lies in (the nearest name at or before it in .text)."""
    _, tva, tvsz, _, _ = pe.sec(".text")
    best = None
    for name, at in pe.syms.items():
        if tva <= at <= rva and (best is None or at > best[1]):
            best = (name, at)
    return best


def reaches(pe, code, tva):
    """{field: [its add eax, imm32's RVAs]} in the named functions (in REACHES' order), or {field: None} when a name is
    missing. Found as bytes (05 and the offset) inside each function, up to the next name."""
    starts = sorted(at for at in pe.syms.values() if tva <= at < tva + len(code))
    out = {}
    for field, offset, names in REACHES:
        found = []
        for name in names:
            at = pe.syms.get(name)
            if at is None:
                found = None
                break
            end = next((s for s in starts if s > at), tva + len(code))
            body = code[at - tva:end - tva]
            found += [at + m.start() for m in re.finditer(re.escape(b"\x05" + struct.pack("<I", offset)), body)]
        out[field] = found
    return out


def known_rows():
    text = (REPO / "adapters/re5/src/bingo_versions.h").read_text(encoding="utf-8")
    return [(m[1].replace('\\"', '"'), int(m[2], 16), int(m[3], 16)) for m in
            re.finditer(r'\{"((?:[^"\\]|\\.)*)", (0x[0-9A-Fa-f]+), (0x[0-9A-Fa-f]+),', text)]


def patch_sites(pe, code, tva, cs):
    """({game VA: the opcode it writes there (0xE8 a call, 0xE9 a jump; None: not found)}, [calls whose address was not
    read]): the address (eax) and the opcode (ecx) handed to each call of _patch_gigante_presentation. With capstone they
    are the last `mov eax/ecx, imm32` decoded from the start of the calling function up to the call; without it, the last
    B8/B9 byte before the call, which may be a byte inside another instruction (then said so)."""
    patch = pe.syms.get("_patch_gigante_presentation")
    sites, unread = {}, []
    if patch is None:
        return sites, unread
    for m in re.finditer(rb"\xE8", code):
        if m.start() + 5 > len(code) or tva + m.start() + 5 + struct.unpack_from("<i", code, m.start() + 1)[0] != patch:
            continue
        call = tva + m.start()
        fn = function_of(pe, call)
        if cs is not None and fn is not None:
            eax = ecx = None
            reached = False
            for ins in cs.disasm(code[fn[1] - tva:m.start() + 5], pe.base + fn[1]):
                if ins.address - pe.base == call:
                    reached = True
                    break
                if ins.mnemonic == "mov" and ins.op_str.startswith(("eax, 0x", "ecx, 0x")) and "[" not in ins.op_str:
                    value = int(ins.op_str.split(", ")[1], 16)
                    if ins.op_str.startswith("eax"):
                        eax = value
                    else:
                        ecx = value
                elif ins.mnemonic in ("call", "ret", "jmp"):
                    eax = ecx = None  # what it held before is not what this call is handed
            if reached and eax is not None and 0x1000 <= eax < 0xC00000:
                sites[GAME_BASE + eax] = ecx if ecx in (0xE8, 0xE9) else None
            else:
                unread.append(f"0x{pe.base + call:08X} in {fn[0]}")
            continue
        window = code[max(0, m.start() - 0x40):m.start()]
        imms = [struct.unpack_from("<I", window, k.start() + 1)[0] for k in re.finditer(rb"\xB8", window) if k.start() + 5 <= len(window)]
        imms = [x for x in imms if 0x1000 <= x < 0xC00000]
        ops = [window[k.start() + 1] for k in re.finditer(rb"\xB9[\xE8\xE9]\x00\x00\x00", window)]
        if imms:
            sites[GAME_BASE + imms[-1]] = ops[-1] if ops else None
        else:
            unread.append(f"0x{pe.base + call:08X}")
    return sites, unread


def direct_refs(pe, code, tva, sigs, cs):
    """Its other uses of addresses in the bytes our start-up check reads, as absolute addresses or from the game's base
    (its code adds them to the base it reads at run time): its other functions (chainsaws, the Giant's combat, the depth
    pass, its runtime) may write the game's code without _patch_gigante_presentation. With capstone each named function
    is decoded and each use sorted: ({check: calls}, {check: reads}, [(game VA, the instruction's VA, the function, the
    check, how)]): a call of a game function (its address loaded with mov, add or lea, then `call reg`) and a read of the
    game's bytes (V3: its own check of the game's code) are only counted; a write, an address handed to one of its own
    functions or stored, and one loaded and never called are listed. Without capstone every 32-bit word is listed."""
    checked = {}
    for name, sva, length, _, _ in sigs:
        for va in range(sva, sva + length):
            checked.setdefault(va, name)

    def hits(v):
        v &= 0xFFFFFFFF
        return [va for va in ((v, GAME_BASE + v) if 0x1000 <= v < 0xC00000 else (v,)) if va in checked]

    calls, reads, other = {}, {}, []
    if cs is None:
        for k in range(len(code) - 3):
            if tva + k not in pe.relocs:
                for va in hits(struct.unpack_from("<I", code, k)[0]):
                    fn = function_of(pe, tva + k)
                    other.append((va, pe.base + tva + k, fn[0] if fn else "?", checked[va], "a word in its code"))
        return calls, reads, other
    from capstone import x86
    cs.detail = True
    _, _, tvsz, _, _ = pe.sec(".text")
    starts = sorted({at for at in pe.syms.values() if tva <= at < tva + tvsz})
    names = {at: n for n, at in pe.syms.items()}
    loads = ("mov", "add", "lea")
    for i, start in enumerate(starts):
        end = starts[i + 1] if i + 1 < len(starts) else tva + min(tvsz, len(code))
        pending = {}  # register: (game VA, instruction) its address was loaded into, not yet called

        def flush(reg, how):
            if reg in pending:
                va, ins = pending.pop(reg)
                other.append((va, ins.address, names[start], checked[va], f"{ins.mnemonic} {ins.op_str}: {how}"))

        for ins in cs.disasm(code[start - tva:end - tva], pe.base + start):
            ops = ins.operands
            branch = ins.mnemonic in ("call", "jmp") and len(ops) == 1
            if branch and ops[0].type == x86.X86_OP_REG and ops[0].reg in pending:
                va, _ = pending.pop(ops[0].reg)
                calls[checked[va]] = calls.get(checked[va], 0) + 1
                continue
            if branch and ops[0].type == x86.X86_OP_IMM:
                if hits(ops[0].imm):
                    name = checked[hits(ops[0].imm)[0]]
                    calls[name] = calls.get(name, 0) + 1
                    continue
                if ins.mnemonic == "call":  # one of its own: eax, edx, ecx are its first arguments (regparm)
                    target = names.get(ops[0].imm - pe.base, f"0x{ops[0].imm:08X}")
                    for reg in (x86.X86_REG_EAX, x86.X86_REG_EDX, x86.X86_REG_ECX):
                        flush(reg, f"handed to {target}")
                    continue
            if ins.mnemonic == "call":
                for reg in (x86.X86_REG_EAX, x86.X86_REG_EDX, x86.X86_REG_ECX):
                    flush(reg, "loaded, then another call")
            found = []
            for op in ops:
                if op.type == x86.X86_OP_IMM:
                    found += [(va, op) for va in hits(op.imm)]
                elif op.type == x86.X86_OP_MEM:
                    found += [(va, op) for va in hits(op.mem.disp)]
            dest = ops[0].reg if ops and ops[0].type == x86.X86_OP_REG else None
            for reg in ins.regs_access()[1]:
                if reg != dest or not found:
                    flush(reg, "loaded, never called")
            if not found:
                continue
            va, op = found[0]
            if ins.mnemonic in loads and dest is not None and op is ops[-1] and (op.type == x86.X86_OP_IMM or ins.mnemonic == "lea"):
                flush(dest, "loaded, never called")
                pending[dest] = (va, ins)
            elif op.type == x86.X86_OP_MEM and op.access & capstone_write():
                other.append((va, ins.address, names[start], checked[va], f"{ins.mnemonic} {ins.op_str}: WRITES the game's code"))
            elif op.type == x86.X86_OP_MEM:
                reads[checked[va]] = reads.get(checked[va], 0) + 1
            else:
                other.append((va, ins.address, names[start], checked[va], f"{ins.mnemonic} {ins.op_str}: stored or handed on"))
        for reg in list(pending):
            flush(reg, "loaded, never called")
    return calls, reads, other


def capstone_write():
    import capstone
    return capstone.CS_AC_WRITE


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    pe = Pe(read_dll(sys.argv[1]))
    print(f"stamp {pe.stamp:08X}  image {pe.image:X}  names {len(pe.syms)}")
    if not pe.syms:
        sys.exit("no names in it: read it in Ghidra (research/re5-engine-map.md \"Project Bingo\") and stop here")
    places, missing = {}, []
    for field, name in NAMES.items():
        if name in pe.syms:
            places[field] = pe.syms[name]
            print(f"  {field:14} {pe.syms[name]:#08x}  {name}")
        else:
            missing.append(name)
    _, rva, vsz, rptr, rsz = pe.sec(".rdata")
    data = pe.d[rptr:rptr + min(vsz, rsz)]
    hits = [rva + m.start() for m in re.finditer(re.escape(FAR_LIMIT), data)]
    _, tva, tvsz, trptr, trsz = pe.sec(".text")
    code = pe.d[trptr:trptr + min(tvsz, trsz)]
    if len(hits) == 1:
        places["farLimit"] = hits[0]
        reads = code.count(struct.pack("<I", pe.base + hits[0]))
        print(f"  {'farLimit':14} {hits[0]:#08x}  1e10 in .rdata, read {reads} times (V2 and V3: 40)")
    else:
        missing.append(f"the 1 km float (found {len(hits)} times)")
    climb = None
    if "climbCheck" in places:
        start = pe.off(places["climbCheck"])
        n = next((k for k in range(1, 40) if places["climbCheck"] + k in pe.relocs), 24)
        climb = " ".join(f"{b:02X}" for b in pe.d[start:start + n])
        print(f"  climb check's first bytes, up to its first address: {climb}")
    select = None
    if "selectPlayer" in places:
        start = pe.off(places["selectPlayer"])
        n = next((k for k in range(1, 40) if places["selectPlayer"] + k in pe.relocs), 24)
        select = " ".join(f"{b:02X}" for b in pe.d[start:start + n])
        print(f"  select player's first bytes, up to its first address: {select} (V2, V3: 55 57 56 53 83 EC 4C 8B 35, a plain ret)")

    cs = disassembler()
    sites, unread_calls = patch_sites(pe, code, tva, cs)
    sigs, unread_sigs = signatures()
    if unread_sigs:
        print(f"NOT READ from re5_layout.h's start-up check ({len(unread_sigs)}), compare these by hand: {', '.join(unread_sigs)}")
    if cs is None:
        print("capstone is not installed: each patched address below is the last B8 byte before its call, which can be a byte "
              "of another instruction; check them in Ghidra")
    print(f"the game's code it patches through _patch_gigante_presentation ({len(sites)}):")
    for va in sorted(sites):
        op = sites[va]
        note = f"  {'a call' if op == 0xE8 else 'a jump' if op == 0xE9 else 'opcode not found'}"
        for name, sva, length, shared, sig in sigs:
            if not (sva < va + 5 and va < sva + length):
                continue
            if va == sva and op == 0xE9 and shared >= 5:
                verdict = "passes (its jump is in the shared bytes)"
            elif va + 1 >= sva + length and op is not None and sig[va - sva] == f"{op:02X}":
                verdict = "passes (only its opcode is in our bytes, and it stays the same)"
            else:
                verdict = "NEEDS LOOKING AT: our check would see it changed"
            note += f"; in our check '{name}' (0x{sva:08X}, {length} bytes, shared {shared}): {verdict}"
        print(f"  0x{va:08X}{note}")
    for c in unread_calls:
        print(f"  NEEDS LOOKING AT: the call at {c}: its address was not read")
    calls, reads, refs = direct_refs(pe, code, tva, sigs, cs)
    refs = [r for r in refs if not r[4].endswith("handed to _patch_gigante_presentation")]  # listed above
    count = lambda d: ", ".join(f"{n} x{c}" for n, c in sorted(d.items(), key=lambda kv: -kv[1]))  # noqa: E731
    if calls:
        print(f"game functions of our start-up check it calls ({sum(calls.values())} calls, nothing written): {count(calls)}")
    if reads:
        print(f"our checked bytes it reads ({sum(reads.values())} reads, nothing written): {count(reads)}")
    print(f"its other uses of addresses in our start-up check's bytes ({len(refs)}; any of them may be a patch written "
          f"without that call: read each in Ghidra):")
    for va, at, fn, name, how in refs:
        print(f"  0x{va:08X} at 0x{at:08X} in {fn}: {how}; our check '{name}'")

    found = reaches(pe, code, tva)
    for field, offset, names in REACHES:
        rvas = found[field]
        print(f"  {field:14} " + ("NOT FOUND (a name is missing: " + ", ".join(names) + ")" if rvas is None else
                                   ", ".join(f"{r:#x}" for r in rvas) + f"  add eax, {offset:#x} in " + " and ".join(names)))
    good = found["messageReach"] is not None and len(found["messageReach"]) == 1 and \
        found["cameraReaches"] is not None and len(found["cameraReaches"]) == 4
    if not good:
        print("  the reaches are not one and four (V2, V3): read them by hand (em_bingo_chain.h); without them Enhanced Movement "
              "keeps the calls both change")

    rows = known_rows()
    known = next((r for r in rows if r[1] == pe.stamp and r[2] == pe.image), None)
    if known:
        print(f"bingo_versions.h knows it: {known[0]}")
    elif missing:
        print("not found by name: " + ", ".join(missing) + ": read it by hand before it goes in bingo_versions.h")
    else:
        f = places
        reach = (f'0x{found["messageReach"][0]:X}, {{{", ".join(f"0x{r:X}" for r in found["cameraReaches"])}}}' if good
                 else "0 /* messageReach: read by hand */, {0, 0, 0, 0}")
        print("new to bingo_versions.h; its row, once its climb, Cut and death are read and the same:")
        print(f'    {{"V?", 0x{pe.stamp:08X}, 0x{pe.image:X}, 0x{f["climbCheck"]:X}, 0x{f["parasiteHit"]:X}, 0x{f["parasiteTable"]:X}, '
              f'0x{f["activeMount"]:X}, 0x{f["giantVtable"]:X}, 0x{f["farLimit"]:X},\n     "{climb}", {reach}, 0x{f["selectPlayer"]:X},\n     "{select}", 0x{f["giantDraw"]:X}}},')


if __name__ == "__main__":
    main()
