"""Several Ghidra queries in one JVM session (one start-up for many queries; scripts/ghidra_query.py does one).
Usage: python scripts/ghidra_batch.py COMMANDS_FILE > out.txt   (needs pyghidra: run without -I)
Each line: words ADDR N | decompile ADDR [MAXLINES] | xrefs ADDR | disasm ADDR N | vtableof DTIADDR | slot VTABLE OFFSET [MAXLINES]
"""
import os
import sys

os.environ.setdefault("GHIDRA_INSTALL_DIR", r"G:\tools\ghidra-dl\ghidra_12.2_PUBLIC")
os.environ.setdefault("JAVA_HOME", r"C:\Program Files\Eclipse Adoptium\jdk-25.0.5.8-hotspot")
import pyghidra  # noqa: E402

pyghidra.start()
lines = [l.strip() for l in open(sys.argv[1]) if l.strip() and not l.startswith('#')]
with pyghidra.open_program(r"G:\Projects\re5mod\build\dump\re5dx9_mem.exe", project_location=r"G:\tools\ghidra-proj", project_name="re5",
                           analyze=False, nested_project_location=False) as flat:
    program = flat.getCurrentProgram()
    from ghidra.app.decompiler import DecompInterface
    from ghidra.util.task import ConsoleTaskMonitor
    monitor = ConsoleTaskMonitor()
    fm = program.getFunctionManager()
    listing = program.getListing()
    refs = program.getReferenceManager()
    mem = program.getMemory()
    space = program.getAddressFactory().getDefaultAddressSpace()
    d = DecompInterface()
    d.openProgram(program)

    def addr(v):
        return space.getAddress(v if isinstance(v, int) else int(v, 16))

    def fname(a):
        f = fm.getFunctionContaining(a)
        return f"{f.getName()}@{f.getEntryPoint()}" if f else "?"

    def word(a):
        return mem.getInt(addr(a)) & 0xFFFFFFFF

    def decompile(a, limit=200):
        f = fm.getFunctionContaining(addr(a))
        if f is None:
            from ghidra.app.cmd.function import CreateFunctionCmd
            CreateFunctionCmd(addr(a)).applyTo(program, monitor)
            f = fm.getFunctionContaining(addr(a))
        if f is None:
            print("// no function at", hex(a) if isinstance(a, int) else a)
            return
        r = d.decompileFunction(f, 120, monitor)
        text = r.getDecompiledFunction().getC() if r.decompileCompleted() else "FAILED " + str(r.getErrorMessage())
        ls = text.splitlines()
        print(f"// {f.getName()} @ {f.getEntryPoint()} ({len(ls)} lines)")
        print("\n".join(ls[:limit]))

    for line in lines:
        parts = line.split()
        cmd, args = parts[0], parts[1:]
        print(f"===== {line}")
        try:
            if cmd == "words":
                a = int(args[0], 16)
                for i in range(int(args[1], 0)):
                    v = word(a + i * 4)
                    f = fm.getFunctionAt(addr(v))
                    print(f"{a + i * 4:08X} +{i * 4:03X} {v:08X} {f.getName() if f else ''}")
            elif cmd == "decompile":
                decompile(int(args[0], 16), int(args[1]) if len(args) > 1 else 200)
            elif cmd == "slot":
                v = word(int(args[0], 16) + int(args[1], 16))
                print(f"slot {args[1]} of {args[0]} = {v:08X}")
                decompile(v, int(args[2]) if len(args) > 2 else 200)
            elif cmd == "callers":
                f = fm.getFunctionContaining(addr(args[0]))
                for c in f.getCallingFunctions(monitor): print(c.getName(), c.getEntryPoint())
            elif cmd == "xrefs":
                for r in refs.getReferencesTo(addr(args[0])):
                    print(r.getFromAddress(), fname(r.getFromAddress()), r.getReferenceType())
            elif cmd == "disasm":
                ins = listing.getInstructionAt(addr(args[0])) or listing.getInstructionAfter(addr(args[0]))
                n = int(args[1]) if len(args) > 1 else 40
                while ins is not None and n > 0:
                    print(ins.getAddress(), ins)
                    ins = ins.getNext()
                    n -= 1
            elif cmd == "find32":
                # find32 VALUE: every aligned dword equal to VALUE in the image (vtables naming a function)
                v = int(args[0], 16)
                b = bytes([(v >> (8 * k)) & 0xFF for k in range(4)])
                start = mem.getMinAddress()
                found = 0
                at = mem.findBytes(start, b, None, True, monitor)
                while at is not None and found < 40:
                    print(at, fname(at))
                    found += 1
                    at = mem.findBytes(at.add(1), b, None, True, monitor)
        except Exception as e:  # keep going
            print("ERROR", e)
