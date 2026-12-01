"""Our hooks on game functions RE5 Photo Mode checks (research/photo_mode_signatures.txt): each hook target (a re5::addr::k...
constant passed to a hook call in adapters/re5/src) whose first bytes fall in one of its checked ranges. Such a hook must go
through latehooks::Queue (late_hooks.h), or Photo Mode leaves out all its hooks. Exit code 1 when one does not.

    python scripts/photo_mode_overlap.py
"""
import glob
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SRC = os.path.join(ROOT, 'adapters', 're5', 'src')

layout = open(os.path.join(SRC, 're5_layout.h'), encoding='utf-8').read()
consts = {n: int(v, 16) for n, v in re.findall(r'constexpr\s+std::uintptr_t\s+(k\w+)\s*=\s*(0x[0-9A-Fa-f]+)', layout)}

checked = []
for line in open(os.path.join(ROOT, 'research', 'photo_mode_signatures.txt'), encoding='utf-8'):
    if line.startswith('#') or not line.strip():
        continue
    addr, length, name = line.rstrip('\n').split('\t', 2)
    checked.append((int(addr, 16), int(length), name))

hooks = []  # (constant, late, file)
for path in glob.glob(os.path.join(SRC, '*.cpp')) + glob.glob(os.path.join(SRC, '*.inc')):
    text = open(path, encoding='utf-8', errors='replace').read()
    for m in re.finditer(r'((?:\w+::)*\w*(?:Hook|Queue|Detour)\w*)\s*\(\s*(?:reinterpret_cast<[^>]+>\()?\s*re5::addr::(k\w+)', text):
        hooks.append((m.group(2), m.group(1).startswith('latehooks::'), os.path.basename(path)))

bad = 0
for name, late, where in sorted(set(hooks)):
    a = consts.get(name)
    if a is None:
        continue
    for s_addr, s_len, s_name in checked:
        if a < s_addr + s_len and s_addr < a + 5:
            state = 'late, fine' if late else 'FIRST: Photo Mode will stop'
            print(f'{name} 0x{a:08X} ({where}) is in Photo Mode\'s "{s_name}" 0x{s_addr:08X}+{s_len}: {state}')
            bad += 0 if late else 1
print(f'{len(set(hooks))} hook targets, {len(checked)} Photo Mode signatures, {bad} hooked first')
sys.exit(1 if bad else 0)
