#!/usr/bin/env python3
"""The game's own item picture of an item: its 102 x 102 cut of the item picture sheet (configs/item_pictures.json) read
from the player's ShopResource.arc, as a PNG for fit_pose.py and tone.py (it stays on this PC: nothing of the game ships).

  python scripts/gun_pictures/game_picture.py ITEM OUT_PNG [--game "<RE5 folder>"]     (ITEM: 0x0102)
"""
import argparse
import json
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import re5tex  # noqa: E402

TEXTURE = 0x241F5DEB


def entry(path, name):
    data = open(path, 'rb').read()
    count = struct.unpack('<H', data[6:8])[0]
    for i in range(count):
        o = 8 + i * 80
        if data[o:o + 64].split(b'\0')[0].decode('latin1') != name:
            continue
        kind, packed, _size, start = struct.unpack('<IIII', data[o + 64:o + 80])
        if kind == TEXTURE:
            return zlib.decompress(data[start:start + packed])
    raise SystemExit(f'{name} is not in {path}')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('item')
    ap.add_argument('out')
    ap.add_argument('--game', default='G:/SteamLibrary/steamapps/common/Resident Evil 5')
    a = ap.parse_args()
    pictures = json.load(open(os.path.join(ROOT, 'configs', 'item_pictures.json')))
    item = f'0x{int(a.item, 16):04X}'
    x0, y0, x1, y1 = pictures['pictures'][item]
    tex = entry(os.path.join(a.game, 'nativePC_MT', 'Image', 'Archive', 'ShopResource.arc'), pictures['texture'])
    first = struct.unpack_from('<I', tex, 0x28)[0]  # the first level's offset (one level in the game's own sheet)
    rgba = re5tex.to_rgba(tex[:0x2C] + tex[first:])
    Image.fromarray(rgba[y0:y1, x0:x1].astype(np.uint8), 'RGBA').save(a.out)
    print(f'{a.out}: the game\'s picture of {item} ({x1 - x0}x{y1 - y0})')


if __name__ == '__main__':
    main()
