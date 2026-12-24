"""Where QOL Fixes' game switches write into RE5's code: the site table of adapters/re5/src/qol_limits.h.

QOL.dll ("Resident Evil 5 - QOL", the version of 26/10/31) reads QOL.ini once at the game's start and patches the game's code
then, from two functions its startup thread calls: 0x100066F0, then 0x100010E0. This runs both in an emulator (Unicorn) over the
game's memory dump with every switch off, then with each game switch on, and prints each place a switch changes: the game's own
bytes, QOL's with the switch on, and QOL's with it off when that is not the game's own (what a run puts back).

    python scripts/qol_switch_sites.py <QOL.dll> build/dump/re5dx9_mem.exe [--others]

--others also turns each of QOL's other switches on (1 and 2), alone and beside all six, and prints where one writes at the
six switches' places: such a place needs an `alt` pattern in qol_limits.h (UnitedTitleScreen at 0x007D4EB5 in 26/10/31).

Needs `pip install unicorn pefile` (the user site, so not `python -I`). QOL.dll is a download: keep it in a folder of its own
and pass its path; run this from the repository, never from that folder.
The switches' addresses in QOL.dll and the two functions are the 26/10/31 version's (its ini reader, 0x100085E0); another
version needs them read again (Ghidra: the GetPrivateProfileStringW calls and the bytes each key's value is stored to).
"""
import argparse
import struct
import sys

try:
    import pefile
    from unicorn import UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_32, Uc, UcError
    from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EIP, UC_X86_REG_ESP
except ImportError as e:
    sys.exit("needs unicorn and pefile (pip install unicorn pefile): %s" % e)

GAME_BASE = 0x400000  # the dump is the game's image laid out flat from here
STUBS = 0x7F000000    # every import of QOL's goes to a stub here
RETURN = 0x7F00FFF0   # where the emulated functions return to
ENTRIES = (0x100066F0, 0x100010E0)

# QOL.ini's keys and where QOL keeps each (26/10/31). Most are one byte; these are four.
SWITCHES = {
    'DisableInventoryReloads': 0x1002475F, 'SkipDyingState': 0x10024741, 'ProDyingBarOverride': 0x10024748,
    'InvertConfirmCancel': 0x1002475E, 'InvertBumperTrigger': 0x10024760, 'DisableInputNotification': 0x1002475D,
    'DisableHUDNames': 0x10024750, 'DisableGameVerText': 0x1002475C, 'CheapVsCharacters': 0x10024758,
    'UnlockMercs': 0x1002475B, 'UnlockPro': 0x1002475A, 'UnlockStoryCharacters': 0x10024759,
    'ExtraVoiceCommands': 0x10024740, 'ExtraGestureCommands': 0x10024733, 'ExtraAICommands': 0x10024731,
    'InventoryNameType': 0x10024744, 'InventoryNumberFontSize': 0x1002474D, 'TitleLogoOverride': 0x1002473C,
    'GoldLogoOverride': 0x10024738, 'SkipTitleVoiceDelay': 0x10024732, 'CustomFrameRate': 0x10024734,
    'ControllerIcons': 0x1002472C, 'UnitedTitleScreen': 0x10024742, 'RemoveLetterboxing': 0x10024764,
    'RemoveFilter': 0x10024754, 'RE4MercsScoring': 0x10024730, 'FourPlayerMercs': 0x1002474C,
    'RandomMinigameBGM': 0x10024763, 'HideReticles': 0x1002474F, 'LaserDotType': 0x1002474E,
    'AimDisablesMelee': 0x100246F9, 'ReloadAiming': 0x10024762, 'IgnoreMissingFiles': 0x1002472B,
    'SnWM29Fix': 0x1002472A, 'JailBreakerFix': 0x10024729, 'MissingVoiceLinesFix': 0x100246FB,
    'DamageAnimationsDLCFix': 0x10024743, 'TextFixes': 0x100246FA, 'HudIconFixes': 0x10024728,
    'ExtraHudTweaks': 0x10024761,
}
DWORD_SWITCHES = {'ProDyingBarOverride', 'DisableHUDNames', 'InventoryNameType', 'TitleLogoOverride', 'GoldLogoOverride',
                  'CustomFrameRate', 'ControllerIcons', 'RemoveFilter'}

# The game switches Rogue holds off in runs, each with the values it is tried with (ProDyingBarOverride has two choices).
GAME_SWITCHES = [
    ('SkipDyingState', [{'SkipDyingState': 1}]),
    ('ProDyingBarOverride', [{'ProDyingBarOverride': 1}, {'ProDyingBarOverride': 2}]),
    ('DisableInventoryReloads', [{'DisableInventoryReloads': 1}]),
    ('ExtraAICommands', [{'ExtraAICommands': 1}]),
    ('RE4MercsScoring', [{'RE4MercsScoring': 1}]),
    ('FourPlayerMercs', [{'FourPlayerMercs': 1}]),
]


class Qol:
    def __init__(self, dll_path, dump_path):
        self.pe = pefile.PE(dll_path)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.image = bytearray(self.pe.get_memory_mapped_image())
        self.game = open(dump_path, 'rb').read()

    def run(self, values):
        """The game's bytes after QOL's startup with these switch values (every other switch 0)."""
        mu = Uc(UC_ARCH_X86, UC_MODE_32)
        image = bytearray(self.image)
        stubs = {}
        n = 0
        for imp in self.pe.DIRECTORY_ENTRY_IMPORT:
            for e in imp.imports:
                at = STUBS + 16 * n
                n += 1
                stubs[at] = (e.name or b'#').decode()
                struct.pack_into('<I', image, e.address - self.base, at)
        for name, at in SWITCHES.items():
            v = values.get(name, 0)
            if name in DWORD_SWITCHES:
                struct.pack_into('<i', image, at - self.base, v)
            else:
                image[at - self.base] = v & 0xFF
        mu.mem_map(self.base, (len(image) + 0xFFF) & ~0xFFF)
        mu.mem_write(self.base, bytes(image))
        mu.mem_map(GAME_BASE, (len(self.game) + 0xFFF) & ~0xFFF)
        mu.mem_write(GAME_BASE, self.game)
        mu.mem_map(STUBS, 0x10000)
        mu.mem_write(STUBS, b'\xC3' * 0x10000)
        mu.mem_map(0x200000, 0x100000)  # the stack
        mu.mem_map(0x0, 0x1000)         # fs:[0] (the SEH chain) with a null segment base

        def on_import(mu, addr, size, user):
            if addr == RETURN:
                mu.emu_stop()
                return
            if addr not in stubs:
                return
            name = stubs[addr]
            sp = mu.reg_read(UC_X86_REG_ESP)
            args = struct.unpack('<6I', mu.mem_read(sp + 4, 24))
            pop = 0
            if name == 'VirtualProtect':
                if args[3]:
                    mu.mem_write(args[3], struct.pack('<I', 0x20))
                mu.reg_write(UC_X86_REG_EAX, 1)
                pop = 0x10
            elif name == 'memset':
                mu.mem_write(args[0], bytes([args[1] & 0xFF]) * args[2])
                mu.reg_write(UC_X86_REG_EAX, args[0])
            elif name in ('memcpy', 'memmove'):
                mu.mem_write(args[0], bytes(mu.mem_read(args[1], args[2])))
                mu.reg_write(UC_X86_REG_EAX, args[0])
            else:
                raise RuntimeError('QOL called %s, which this emulator does not do (a new version?)' % name)
            back = struct.unpack('<I', mu.mem_read(sp, 4))[0]
            mu.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            mu.reg_write(UC_X86_REG_EIP, back)

        mu.hook_add(UC_HOOK_CODE, on_import, begin=STUBS, end=STUBS + 0x10000)
        for entry in ENTRIES:
            esp = 0x2FF000 - 4
            mu.mem_write(esp, struct.pack('<I', RETURN))
            mu.reg_write(UC_X86_REG_ESP, esp)
            mu.reg_write(UC_X86_REG_EBP, 0)
            try:
                mu.emu_start(entry, RETURN, count=5_000_000)
            except UcError as e:
                sys.exit('the emulator stopped at %08X: %s' % (mu.reg_read(UC_X86_REG_EIP), e))
        return bytes(mu.mem_read(GAME_BASE, len(self.game)))

    def pattern(self, at, data):
        """Bytes as qol_limits.h writes them: J:<rva> for a jump or call into QOL.dll, P:<rva> for a pointer into it."""
        lo, hi = self.base + 0x1000, self.base + len(self.image)
        out, p = [], 0
        while p < len(data):
            if data[p] in (0xE8, 0xE9) and p + 5 <= len(data):
                to = (at + p + 5 + struct.unpack('<i', data[p + 1:p + 5])[0]) & 0xFFFFFFFF
                if lo <= to < hi:
                    out += ['%02X' % data[p], 'J:%05X' % (to - self.base)]
                    p += 5
                    continue
            if p + 4 <= len(data):
                v = struct.unpack('<I', data[p:p + 4])[0]
                if lo <= v < hi:
                    out.append('P:%05X' % (v - self.base))
                    p += 4
                    continue
            out.append('%02X' % data[p])
            p += 1
        return ' '.join(out)


def changed_runs(on, off, game):
    """[start, end) runs where `on` differs from both `off` and the game's own bytes, gaps of up to 3 bytes joined."""
    def differs(t):
        return on[t] != off[t] and on[t] != game[t]
    out, i, n = [], 0, len(on)
    while i < n:
        if not differs(i):
            i += 1
            continue
        j = i
        while True:
            nxt = next((t for t in range(j + 1, min(j + 5, n)) if differs(t)), None)
            if nxt is None:
                break
            j = nxt
        out.append((i, j + 1))
        i = j + 1
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('qol_dll')
    ap.add_argument('game_dump')
    ap.add_argument('--others', action='store_true', help="check QOL's other switches at the six switches' places")
    args = ap.parse_args()
    qol = Qol(args.qol_dll, args.game_dump)
    game = qol.game
    off = qol.run({})
    print('// every switch off: %d bytes of the game changed by QOL\'s fixes, look and controls' %
          sum(1 for a, b in zip(off, game) if a != b))
    sites = {}
    for name, tries in GAME_SWITCHES:
        for values in tries:
            on = qol.run(values)
            for s, e in changed_runs(on, off, game):
                if on[s:e] == game[s:e]:
                    continue
                at = GAME_BASE + s
                site = sites.setdefault(at, {'game': game[s:e], 'off': off[s:e], 'on': [], 'switches': []})
                pat = qol.pattern(at, on[s:e])
                if pat not in site['on']:
                    site['on'].append(pat)
                if name not in site['switches']:
                    site['switches'].append(name)
    for at in sorted(sites):
        s = sites[at]
        fields = ['0x%08X' % at, '"%s"' % s['game'].hex(' ').upper()] + ['"%s"' % p for p in s['on']]
        if s['off'] != s['game']:
            while len(fields) < 4:
                fields.append('{}')
            fields.append('"%s"' % qol.pattern(at, s['off']))
        print('    {%s},  // %s' % (', '.join(fields), ', '.join(s['switches'])))
    if args.others:
        game_names = [name for name, _ in GAME_SWITCHES]
        all_on = qol.run({name: 1 for name in game_names})
        for name in SWITCHES:
            if name in game_names:
                continue
            for v in (1, 2):
                alone = qol.run({name: v})
                both = qol.run(dict({n: 1 for n in game_names}, **{name: v}))
                for at in sorted(sites):
                    s, n = at - GAME_BASE, len(sites[at]['game'])
                    if alone[s:s + n] != off[s:s + n]:
                        print('// %s=%d writes at 0x%08X with the six off: "%s" (an alt for it; its byte at +0x%05X)' %
                              (name, v, at, qol.pattern(at, alone[s:s + n]), SWITCHES[name] - qol.base))
                    if both[s:s + n] != all_on[s:s + n]:
                        print('// %s=%d changes 0x%08X with the six on: "%s"' % (name, v, at, qol.pattern(at, both[s:s + n])))
        print('// --others: done')
    print('// A held-off pattern with P:<rva> is a pointer QOL also stores elsewhere in the game (qol_limits.h reads it from')
    print('// there with @<address>, which works for any version): the four bytes QOL leaves at 0x00A4B314 =',
          '%08X' % struct.unpack('<I', off[0xA4B314 - GAME_BASE:0xA4B314 - GAME_BASE + 4])[0])


if __name__ == '__main__':
    main()
