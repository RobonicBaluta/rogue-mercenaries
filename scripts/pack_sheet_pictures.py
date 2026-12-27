#!/usr/bin/env python3
"""Writes configs/guns/<id>.png for the named guns whose pack brings its own item picture sheet (RE4 VR's, Nexus 196, and
REVelations', 1206): each one's base gun's 102x102 cut of the pack's own sheet (id\\jpn\\cockpit\\cp05_360_NOMIP_BM in the
pack's ShopResource.arc), the pack maker's picture as the adapter reads it from the player's copy (mod.cpp ModSheetPicture).

Rogue Launcher hands out a pack's gun archives only, never its ShopResource.arc (tools/launcher/publish.py cmd_mods), so a
pack from the launcher brings no sheet: these files stand in for it (the user, 2026-12-27: "Chicago typewritter doesn't have
the correct icon, I still see the AK-47 one").

  python scripts/pack_sheet_pictures.py [--mods "<RogueMercenaries\\mods>"] [--game "<RE5 folder>"]

Reads the packs' sheets and the game's own (read only). A cut close to the game's own picture is never written: it is the
game's art re-saved with the pack's sheet (a mean difference of 1.5 to 3.9 out of 255 where a pack left the game's picture),
not the pack maker's (14.7 to 36.3 for the ten it repainted).
"""
import argparse
import json
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import re5tex  # noqa: E402

ENTRY = 'id\\jpn\\cockpit\\cp05_360_NOMIP_BM'
TEXTURE = 0x241f5deb  # rTexture
# Each pack's sheet, under the mods folder as its Nexus download unpacks.
PACKS = {
    '196': ('RE4 VR Weapons Project-196-1-0-1691889821', 'RE4 VR Weapons Project'),
    '1206': ('REVlegendary 1206 1 2026-10-27T18-17Z A6jHWvRHP', 'REVlegendary'),
}
ARCHIVE = ('nativePC_MT', 'Image', 'Archive', 'ShopResource.arc')
SIZE = (1760, 1024)  # the game's sheet, height and width (configs/item_pictures.json)
REPAINTED = 8.0  # the least mean difference from the game's own cut (0..255) that is the pack maker's picture

parser = argparse.ArgumentParser()
parser.add_argument('--game', default=r'G:\SteamLibrary\steamapps\common\Resident Evil 5')
parser.add_argument('--mods', default=None, help='default: <game>\\RogueMercenaries\\mods')
args = parser.parse_args()
mods = args.mods or os.path.join(args.game, 'RogueMercenaries', 'mods')


def sheet(arc_path):
    """The sheet's first level as RGBA (height, width, 4)."""
    data = open(arc_path, 'rb').read()
    assert data[:4] == b'ARC\0', f'{arc_path}: not an ARC file'
    count = struct.unpack('<H', data[6:8])[0]
    off = 8
    for _ in range(count):
        name = data[off:off + 64].split(b'\0')[0].decode('latin1')
        kind, packed, _size, start = struct.unpack('<IIII', data[off + 64:off + 80])
        off += 80
        if kind != TEXTURE or name.lower() != ENTRY.lower():
            continue
        raw = data[start:start + packed]
        try:
            body = zlib.decompress(raw)
        except zlib.error:
            body = raw
        # The first level's offset is the u32 at 0x28: 0x2C with one level (the game's), past the offsets of the others with
        # mipmaps (RE4 VR's sheet has 11 levels).
        first = struct.unpack_from('<I', body, 0x28)[0]
        rgba = re5tex.to_rgba(body[:re5tex.HEADER] + body[first:])
        if rgba.shape[:2] != SIZE:
            raise SystemExit(f'{arc_path}: the sheet is {rgba.shape[1]}x{rgba.shape[0]}, the game\'s {SIZE[1]}x{SIZE[0]}')
        return rgba
    raise SystemExit(f'{arc_path}: no {ENTRY}')


weapons = json.load(open(os.path.join(ROOT, 'configs', 'weapons.json'), encoding='utf-8'))
cuts = json.load(open(os.path.join(ROOT, 'configs', 'item_pictures.json'), encoding='utf-8'))['pictures']
items = {w['id']: w.get('game_item') for w in weapons['weapons']}
game = sheet(os.path.join(args.game, *ARCHIVE))
sheets = {}
written = 0
for n in weapons['named']:
    mod = n.get('mod') or {}
    if not mod.get('portrait'):
        continue
    pack = mod['url'].rstrip('/').rsplit('/', 1)[-1]
    if pack not in PACKS:
        raise SystemExit(f'{n["id"]}: its pack {pack} has no sheet listed here')
    if pack not in sheets:
        sheets[pack] = sheet(os.path.join(mods, *PACKS[pack], *ARCHIVE))
    x0, y0, x1, y1 = cuts[f'0x{items[n["base"]]:04X}']
    cut = sheets[pack][y0:y1, x0:x1]
    difference = float(np.abs(cut.astype(np.int16) - game[y0:y1, x0:x1].astype(np.int16)).mean())
    if difference < REPAINTED:
        raise SystemExit(f'{n["id"]}: pack {pack}\'s cut at {x0},{y0} is the game\'s own picture (mean difference {difference:.1f}): '
                         'not written')
    if n.get('picture') != n['id'] + '.png':
        raise SystemExit(f'{n["id"]}: weapons.json names picture {n.get("picture")!r}, not {n["id"]}.png (scripts/write_perks.py)')
    out = os.path.join(ROOT, 'configs', 'guns', n['picture'])
    Image.fromarray(cut, 'RGBA').save(out, optimize=True)
    written += 1
    print(f'{n["picture"]:24s} pack {pack:4s} {n["base"]:14s} cut {x0},{y0}, {difference:.1f} from the game\'s')
print(f'{written} picture(s) written to configs/guns')
