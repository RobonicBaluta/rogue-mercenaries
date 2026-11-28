"""Find the DTI, GetDTI function and vtable of game classes by name (raw search in the memory dump).
Usage: python -I scripts/find_vtables.py NAME [NAME...]
Prints, per class: its DTI, GetDTI and vtable with the first 12 slots (an action class: slot 6 (+0x18) its start,
slot 7 (+0x1C) its update). Reads build/dump/re5dx9_mem.exe directly (no Ghidra)."""
import struct
import sys

b = open(r'G:\Projects\re5mod\build\dump\re5dx9_mem.exe', 'rb').read()
BASE = 0x400000


def va(off):
    return off + BASE


def off(v):
    return v - BASE


def find_all(needle, align=1):
    out = []
    i = b.find(needle)
    while i >= 0:
        if i % align == 0:
            out.append(i)
        i = b.find(needle, i + 1)
    return out


for name in sys.argv[1:]:
    strs = [va(o) for o in find_all(b'\x00' + name.encode() + b'\x00')]
    strs = [s + 1 for s in strs]
    print(f"== {name}: strings {[hex(s) for s in strs]}")
    for s in strs:
        for r in find_all(struct.pack('<I', s), 4):
            dti = va(r) - 4
            getters = [va(o) for o in find_all(b'\xB8' + struct.pack('<I', dti) + b'\xC3')]
            for gfn in getters:
                slots = [va(o) for o in find_all(struct.pack('<I', gfn), 4)]
                for sl in slots:
                    vt = sl - 0x10
                    words = struct.unpack_from('<12I', b, off(vt))
                    print(f"  DTI {dti:08X} GetDTI {gfn:08X} slot at {sl:08X} -> vtable {vt:08X}: " + ' '.join(f"{w:08X}" for w in words))
