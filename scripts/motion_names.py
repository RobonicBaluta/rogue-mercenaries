"""The community's RE5 motion lists (the "Animation (.lmt) List" thread, 2011-2013) joined to the game's own motion ids.
Usage: python scripts/motion_names.py [LISTS] [OUT]
  LISTS  the lists cut out of the saved thread (default re5-tools/animation/Animation lmt List (Wayback)/lists.txt)
  OUT    the table (default research/motion-lists.md)
The thread numbers a list's motions 1, 2, 3 ... as Wilsonso's LMT tool splits them: only the slots that hold a motion,
in order. A list's slots have gaps (pl03action's 0x00-0x09, 0x1D, 0x1E, ...), so number n is the n-th used slot, not
a fixed offset; that slot is the motion id's low byte (research/re5-engine-map.md "Motion id"). Every list's used-slot
count equals the thread's count (Wesker's 118, Chris's 111, Jill's 108, the boss Wesker's 98 ...). Reads the player's
own game archives (G below) and writes a Markdown table; a developer's tool, nothing of it ships.
"""
import os
import struct
import sys
import zlib

G = r'G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LISTS = os.path.join(ROOT, 're5-tools', 'animation', 'Animation lmt List (Wayback)', 'lists.txt')
OUT = os.path.join(ROOT, 'research', 'motion-lists.md')

# Where each list is read from (any archive holding it has the same list).
SOURCES = {
    'pl03action': ('uPl03WeskerCos1.arc', r'pawn\pl\pl00\motion\pl03action'),
    'pl00action': ('s100.arc', r'pawn\pl\pl00\motion\pl00action'),
    'pl00damage': ('s500.arc', r'pawn\pl\pl00\motion\pl00damage'),
    'pl02action': ('uPl02JillCos1.arc', r'pawn\pl\pl01\motion\pl02action'),
    'em80': ('uEm80.arc', r'pawn\em\em80\motion\em80'),
    'em84atk': ('uEm84.arc', r'pawn\em\em84\motion\em84atk'),
    'em84act': ('uEm84.arc', r'pawn\em\em84\motion\em84act'),
    'em83dmg': ('uEm83.arc', r'pawn\em\em83\motion\em83dmg'),
    'em20': ('uEm20.arc', r'pawn\em\em20\motion\em20'),
    'pl00wp22': ('uWp22.arc', r'pawn\pl\pl00\motion\pl00wp22'),
    'pl00wp02': ('s202.arc', r'pawn\pl\pl00\motion\pl00wp02'),
    'wp05': ('uWp05.arc', r'pawn\wp\wp05\motion\wp05'),
    'pl01wp05': ('uWp05.arc', r'pawn\pl\pl01\motion\pl01wp05'),
    'pl00wp0a': ('uWp0a.arc', r'pawn\pl\pl00\motion\pl00wp0a'),
    'pl00wp0d': ('uWp0d.arc', r'pawn\pl\pl00\motion\pl00wp0d'),
}


def read_lmt(arc, path):
    data = open(os.path.join(G, arc), 'rb').read()
    for i in range(struct.unpack_from('<H', data, 6)[0]):
        o = 8 + i * 80
        if data[o:o + 64].split(b'\0')[0].decode('latin1') != path:
            continue
        packed, start = struct.unpack_from('<I', data, o + 68)[0], struct.unpack_from('<I', data, o + 76)[0]
        b = zlib.decompress(data[start:start + packed])
        if b[:4] == b'LMT\0':
            return b
    raise SystemExit(f'{path} not in {arc}')


def slots(b):
    """(slot, frames) of each used slot, in order."""
    out = []
    for k in range(struct.unpack_from('<H', b, 6)[0]):
        h = struct.unpack_from('<I', b, 8 + 4 * k)[0]
        if h:
            out.append((k, struct.unpack_from('<I', b, h + 8)[0]))
    return out, struct.unpack_from('<H', b, 6)[0]


def read_lists(path):
    """{list: {'main': (who, date, what, {n: name}), 'notes': [...]}} in file order."""
    lists, cur = {}, None
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\r\n')
        if line.startswith('# '):
            lst, role, who, date, what = [p.strip() for p in line[2:].split(' | ')]
            cur = {}
            lists.setdefault(lst, {'main': None, 'notes': []})
            if role == 'main':
                lists[lst]['main'] = (who, date, what, cur)
            else:
                lists[lst]['notes'].append((who, date, what, cur))
        elif line.strip():
            n, name = line.split('\t', 1)
            cur[int(n)] = name
    return lists


def cell(s):
    return s.replace('|', '/').strip() or '(blank in the post)'


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else LISTS
    out_path = sys.argv[2] if len(sys.argv) > 2 else OUT
    lists = read_lists(src)
    md = ['# RE5 motion lists by name', '',
          'Made by `scripts/motion_names.py` from the "Animation (.lmt) List, post your findings!" thread (invisionfree RE4/RE5',
          'modding forum, 2011-2013; saved from the Wayback Machine 2026-12-12 into `re5-tools/animation/Animation lmt List',
          '(Wayback)/`) and the game\'s own lists. Names are the posters\' (credited per list), kept as they wrote them, guesses',
          'and all; ids and frames are read from the game.', '',
          '**id** is the motion\'s slot in its list: the motion id\'s low byte (`slot << 8 | index`, research/re5-engine-map.md',
          '"Motion id"). The thread\'s number n is the n-th *used* slot, so the "0x09 + number" rule for the player\'s action',
          'lists holds only up to their first gap (pl03action: numbers 1-19, ids 0x0A-0x1C; number 20 is 0x1F). **frames** at',
          '60 a second.', '',
          'Only page 1 (40 posts) and the last page of the thread were archived: the posts in between (Sheva\'s list was',
          'promised there) are lost.', '']
    summary = ['| list | archive | slots | used | thread\'s count |', '|---|---|---|---|---|']
    body = []
    for lst, parts in lists.items():
        arc, path = SOURCES[lst]
        used, count = slots(read_lmt(arc, path))
        who, date, what, names = parts['main']
        summary.append(f'| {lst} | {arc} | {count} | {len(used)} | {max(names)} |')
        if max(names) > len(used):
            raise SystemExit(f'{lst}: the thread numbers {max(names)} motions, the list holds {len(used)}')
        notes = parts['notes']
        credit = f'{who}, {date}' + ''.join(f'; {w} ({d}): {t}' for w, d, t, _ in notes)
        body += [f'## {lst}: {what}', '', f'`{path}` in {arc}. {credit}.', '']
        head = '| # | id | frames | name |' + ''.join(f' {w} |' for w, _, _, _ in notes)
        body += [head, '|' + '---|' * (4 + len(notes))]
        for n in range(1, len(used) + 1):
            if n not in names and not any(n in nn for _, _, _, nn in notes):
                continue
            slot, frames = used[n - 1]
            row = f'| {n} | 0x{slot:02X} | {frames} | {cell(names.get(n, "")) if n in names else ""} |'
            row += ''.join(f' {cell(nn[n]) if n in nn else ""} |' for _, _, _, nn in notes)
            body.append(row)
        body.append('')
    md += summary + [''] + body
    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(md))
    print(f'{out_path}: {len(lists)} lists')


if __name__ == '__main__':
    main()
