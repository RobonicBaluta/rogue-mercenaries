#!/usr/bin/env python3
"""The HUD's character names (the weapon rings and the inventory tabs) for characters that wear
another one's costume slots: the game draws "Chris" and "Sheva" from the cockpit texture
id\\eng\\cockpit\\cp03 (top left strip) and "Jill" and "Wesker" from the item picture sheet
id\\jpn\\cockpit\\cp05, so Leon, Ada, Sherry, Piers and the others need their own art in the same
style (a flared serif in brushed silver, bevelled, with a dark outline); Barry's (which Piers wears) is in
the Gold edition's id\jpn\cockpit\cp26. The adapter writes a name's tile over the game's while a run plays as
that character, and a second player on the same base character's in that base's spare spot (hud_names.cpp).

  python scripts/hud_names.py compare CP03_PNG OUT_PNG      fonts side by side with the original
  python scripts/hud_names.py build TEX_DIR OUT_DIR          the tiles and fingerprints in configs/hud_names
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONTS = r'C:\Windows\Fonts'
# The game's two names in cp03 (pixels, 4-aligned so a tile is whole DXT blocks): "Chris" is
# the first player's base character, "Sheva" the second's.
SLOTS = {
    'chris': (0, 0, 128, 56),  # the game's glyphs: x 4..123, y 5..48 ("HELP" starts at y 59)
    'sheva': (128, 0, 264, 56),  # x 133..258 (the orange digits start at x 266)
}
# Characters that wear Chris's or Sheva's costume slots (configs/characters.json), and their names (2026-11-30, the user:
# "Krauser is named sheva and hunk chris in game menu and all that, we did it for ada and leon, make it for all the others").
NAMES = {'leon': 'Leon', 'ada': 'Ada', 'hunk': 'HUNK', 'ladyhunk': 'Lady HUNK', 'krauser': 'Krauser', 'claire': 'Claire'}
# Characters on Jill's or Wesker's slots only (Claire's Ultimate skins are Jill's too): their text names (LABELS_ONLY), and
# their pictures in cp05's boxes (ITEM_NAMES, below).
LABELS_ONLY = {'sherry': 'Sherry', 'piers': 'Piers'}
# cp05, the item picture sheet (1024 x 1760, the same in every language): "Jill" and "Wesker", which the life HUD's sprites
# 1p_jill_birth and 1p_wesker_birth (cp_life_360(_dc).lsp, every language's) draw centred from its image rects
# (800, 918)-(920, 970) and (816, 972)-(976, 1022). 2026-11-30, the user: "sherry appears as Jill": cp03 has only Chris's
# and Sheva's names, so Sherry, Piers and Claire over Jill kept the game's. The boxes are those rects grown to whole 4x4
# blocks; the game's glyphs stand 42 px tall on baselines 44 and 45 px into them.
ITEM_SLOTS = {'jill': (800, 916, 920, 972), 'wesker': (816, 972, 976, 1024)}
ITEM_BASELINES = {'jill': 44, 'wesker': 45}
# The rows of each box the game draws (its image rect's, in box rows): a name stays inside them, its baseline moved from
# the game's only as far as it must (Sherry's y, Claire's l).
ITEM_ROWS = {'jill': (2, 53), 'wesker': (0, 49)}
# The characters over Jill's or Wesker's slots and their box (Latin in every language, as the game's own there).
ITEM_NAMES = {'sherry': ('Sherry', 'jill'), 'claire': ('Claire', 'jill')}
# cp26, the Gold edition's Reunion names (512 x 512, one for every language): "Barry", which the life HUD's sprites
# 1p_barry_birth and the others draw from (0, 306)-(124, 360); his glyphs stand on rows 306..356 ("y" included), left with
# a 1 px margin. Piers wears Barry's slot (the Piers Nivans Pack, 2026-12-02): his name goes there (2026-12-06, the user:
# fix it in the same work; Mercenaries' cockpit shows these sprites since the adapter's cockpit_layout_mode fix).
REUNION_SLOTS = {'barry': (0, 304, 124, 360)}
REUNION_BASELINES = {'barry': 44}
REUNION_ROWS = {'barry': (2, 52)}
REUNION_NAMES = {'piers': ('Piers', 'barry')}
# The game's image rect of each base's name on the rings (cp_life_360(_dc).lsp, every ring and state alike).
RECTS = {'chris': (0, 1, 128, 51), 'sheva': (130, 1, 260, 51), 'jill': (800, 918, 920, 970),
         'wesker': (816, 972, 976, 1022), 'barry': (0, 306, 124, 360)}
# Two players on one base character (2026-12-06, the user: "own picture per player"): the second one's name goes in the
# base's spare spot, a box of the same sheet the same size as the box whose tiles fill it, and that player's ring sprites
# show it (their image rect moved to `rect`). Chris's and Sheva's are each other's boxes (cp03 has no room besides), used
# only when no one stands on the base they borrow; Barry's is Excella's ("Excella" right of "Barry"; Rebecca's ascenders
# close under it). Jill's and Wesker's are empty spots of cp05 (no item picture or charm there: lsp/used_cp05).
SPARES = {
    'chris': {'box': (128, 0, 256, 56), 'rect': (128, 1, 256, 51), 'tiles': 'chris', 'borrows': ['sheva']},
    'sheva': {'box': (0, 0, 128, 56), 'rect': (0, 1, 128, 51), 'tiles': 'chris', 'borrows': ['chris']},
    'jill': {'box': (484, 1636, 604, 1692), 'rect': (484, 1638, 604, 1690), 'tiles': 'jill'},
    'wesker': {'box': (612, 1636, 772, 1688), 'rect': (612, 1636, 772, 1686), 'tiles': 'wesker'},
    'barry': {'box': (128, 304, 252, 360), 'rect': (128, 306, 252, 360), 'tiles': 'barry', 'borrows': ['excella', 'rebecca']},
}
FONT = 'pala.ttf'
SIZE = 55          # Palatino's ascenders then stand as tall as the game's (about 40 px)
CONDENSE = 0.85    # the game's face is narrower
BASELINE = 47
SCALE = 4  # supersampling


def render(text, size, font_file, box_w, box_h, baseline, condense=CONDENSE, center=False, rows=None):
    """The name as RGBA in the game's style, its baseline at `baseline` px, left-aligned with a
    4 px margin like the game's (`center`: centred, as cp05's names are), condensed like its face
    and shrunk to fit the box. `rows` (first, last): the glyphs and their outline stay inside
    those rows, the baseline moved only as far as needed."""
    S = SCALE
    font = ImageFont.truetype(os.path.join(FONTS, font_file), size * S)
    left, top, right, bottom = font.getbbox(text, anchor='ls')
    width = (right - left) * condense
    room = (box_w - 10) * S
    if width > room:
        font = ImageFont.truetype(os.path.join(FONTS, font_file), int(size * S * room / width))
        left, top, right, bottom = font.getbbox(text, anchor='ls')
    # Drawn wide, then squeezed to the box: the glyphs come out `condense` as wide.
    if rows is not None:
        margin = 3  # the outline and its blur
        lowest = rows[0] + margin - top / S      # the baseline at least this low (the top inside)
        highest = rows[1] - margin - bottom / S  # ... and at most this (the descenders inside)
        baseline = min(max(baseline, lowest), highest)
    wide = Image.new('L', (int(box_w * S / condense), box_h * S), 0)
    x = ((box_w * S / condense) - (right - left)) / 2 - left if center else 5 * S / condense - left
    ImageDraw.Draw(wide).text((x, baseline * S), text, fill=255, font=font, anchor='ls')
    mask = wide.resize((box_w * S, box_h * S), Image.LANCZOS)
    m = np.asarray(mask, dtype=np.float32) / 255.0
    # Bevel: light from the upper left on the blurred glyphs' slope.
    blur = np.asarray(mask.filter(ImageFilter.GaussianBlur(1.6 * S)), dtype=np.float32) / 255.0
    gy, gx = np.gradient(blur)
    light = (-gx - gy) * 6.0 * S
    # Brushed silver: mid grey, lighter at the top of the glyphs, darker below the middle.
    rows = np.linspace(0.0, 1.0, box_h * S)[:, None]
    base = 166.0 - 34.0 * np.clip((rows - 0.45) * 2.2, 0.0, 1.0) + 18.0 * np.clip(0.45 - rows, 0.0, 1.0) * 2.0
    grey = np.clip(base + light * 70.0, 60.0, 235.0)
    fill = np.stack([grey - 3.0, grey - 1.0, grey + 5.0], axis=-1)
    # The outline: the glyphs grown by about 2 px, near black.
    grow = 2 * S
    outline = np.asarray(mask.filter(ImageFilter.MaxFilter(grow * 2 + 1)), dtype=np.float32) / 255.0
    outline = np.asarray(Image.fromarray((outline * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.7 * S)),
                         dtype=np.float32) / 255.0
    dark = np.array([18.0, 18.0, 22.0])
    rgb = fill * m[..., None] + dark * (1.0 - m[..., None])
    alpha = np.clip(np.maximum(m, outline), 0.0, 1.0)
    img = np.concatenate([rgb, alpha[..., None] * 255.0], axis=-1)
    big = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), 'RGBA')
    return big.resize((box_w, box_h), Image.LANCZOS)


def on_bg(img):
    bg = Image.new('RGBA', img.size, (70, 40, 40, 255))
    bg.alpha_composite(img)
    return bg.convert('RGB')


def measure(cp03):
    """The original names' cap height and baseline, to size ours alike."""
    a = np.asarray(cp03)[:, :, 3]
    rows = np.where(a[0:64, 0:120].max(axis=1) > 64)[0]
    return rows.min(), rows.max()


def compare(cp03_path, out):
    """The game's names, ours for Chris and Sheva in the same boxes (to match the style), and the
    new names."""
    cp03 = Image.open(cp03_path).convert('RGBA')
    width = SLOTS['sheva'][2]
    height = SLOTS['chris'][3]
    rows = [on_bg(cp03.crop((0, 0, width, height)))]
    for pair in (('Chris', 'Sheva'), ('Leon', 'Ada'), ('HUNK', 'Krauser'), ('HUNK', 'Claire')):
        row = Image.new('RGBA', (width, height))
        for text, (x0, y0, x1, y1) in zip(pair, SLOTS.values()):
            row.alpha_composite(render(text, SIZE, FONT, x1 - x0, y1 - y0, BASELINE), (x0, y0))
        rows.append(on_bg(row))
    sheet = Image.new('RGB', (width, height * len(rows)))
    for i, r in enumerate(rows):
        sheet.paste(r, (0, height * i))
    sheet.resize((width * 3, height * 3 * len(rows)), Image.NEAREST).save(out)
    print(out)


def fingerprint(tex):
    """FNV-1a 64 of the raw DXT5 blocks under both name boxes (block rows by block rows), as the
    adapter reads them from the loaded texture to know it is a cp03 and which language's."""
    width = struct.unpack_from('<H', tex, 0x0C)[0]
    x1, y1 = SLOTS['sheva'][2], SLOTS['chris'][3]
    pitch = width // 4 * 16
    h = 0xcbf29ce484222325
    for by in range(y1 // 4):
        row = tex[0x2C + by * pitch: 0x2C + by * pitch + x1 // 4 * 16]
        for b in row:
            h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f'{h:016x}'


def item_fingerprint(tex):
    """FNV-1a 64 of cp05's raw DXT5 blocks under Jill's box, then Wesker's (block rows by block
    rows), as the adapter reads them: only these, the mod writing its charms' pictures elsewhere
    in the sheet."""
    width = struct.unpack_from('<H', tex, 0x0C)[0]
    pitch = width // 4 * 16
    h = 0xcbf29ce484222325
    for x0, y0, x1, y1 in ITEM_SLOTS.values():
        for by in range(y0 // 4, y1 // 4):
            row = tex[0x2C + by * pitch + x0 // 4 * 16: 0x2C + by * pitch + x1 // 4 * 16]
            for b in row:
                h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f'{h:016x}'


def reunion_fingerprint(tex):
    """FNV-1a 64 of cp26's raw DXT5 blocks under Barry's box (block rows by block rows), as the adapter reads them."""
    width = struct.unpack_from('<H', tex, 0x0C)[0]
    pitch = width // 4 * 16
    h = 0xcbf29ce484222325
    for x0, y0, x1, y1 in REUNION_SLOTS.values():
        for by in range(y0 // 4, y1 // 4):
            row = tex[0x2C + by * pitch + x0 // 4 * 16: 0x2C + by * pitch + x1 // 4 * 16]
            for b in row:
                h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f'{h:016x}'


# The Russian HUD names its characters in Cyrillic.
NAMES_RUS = {'leon': 'Леон', 'ada': 'Ада', 'hunk': 'ХАНК', 'ladyhunk': 'Леди ХАНК', 'krauser': 'Краузер', 'claire': 'Клэр'}


def build(tex_dir, out_dir):
    """tex_dir: every language's cp03, the cp05 and the cp26 extracted by arc_extract.py (id_<lang>_cockpit_cp03_...,
    id_jpn_cockpit_cp05_..., id_jpn_cockpit_cp26_...)."""
    os.makedirs(out_dir, exist_ok=True)
    fingerprints = {}
    item_fingerprints = {}
    reunion_fingerprints = {}
    for f in sorted(os.listdir(tex_dir)):
        if 'cockpit_cp05_360' in f:
            item_fingerprints[item_fingerprint(open(os.path.join(tex_dir, f), 'rb').read())] = 'latin'
        if 'cockpit_cp26_360' in f:
            reunion_fingerprints[reunion_fingerprint(open(os.path.join(tex_dir, f), 'rb').read())] = 'latin'
        if 'cockpit_cp03_360' not in f:
            continue
        lang = f.split('_')[1]
        fingerprints[fingerprint(open(os.path.join(tex_dir, f), 'rb').read())] = 'rus' if lang == 'rus' else 'latin'
    assert item_fingerprints, 'no cp05 in ' + tex_dir
    assert reunion_fingerprints, 'no cp26 in ' + tex_dir
    names = {}
    for script, table in (('latin', NAMES), ('rus', NAMES_RUS)):
        for cid, name in table.items():
            for slot, (x0, y0, x1, y1) in SLOTS.items():
                tile = render(name, SIZE, FONT, x1 - x0, y1 - y0, BASELINE)
                file = f'{cid}_{slot}' + ('' if script == 'latin' else f'_{script}') + '.png'
                tile.save(os.path.join(out_dir, file))
                names.setdefault(cid, {}).setdefault(script, {})[slot] = file
    for cid, (name, slot) in ITEM_NAMES.items():
        x0, y0, x1, y1 = ITEM_SLOTS[slot]
        tile = render(name, SIZE, FONT, x1 - x0, y1 - y0, ITEM_BASELINES[slot], center=True, rows=ITEM_ROWS[slot])
        file = f'{cid}_{slot}.png'
        tile.save(os.path.join(out_dir, file))
        names.setdefault(cid, {}).setdefault('latin', {})[slot] = file
    for cid, (name, slot) in REUNION_NAMES.items():
        x0, y0, x1, y1 = REUNION_SLOTS[slot]
        tile = render(name, SIZE, FONT, x1 - x0, y1 - y0, REUNION_BASELINES[slot], rows=REUNION_ROWS[slot])
        file = f'{cid}_{slot}.png'
        tile.save(os.path.join(out_dir, file))
        names.setdefault(cid, {}).setdefault('latin', {})[slot] = file
    boxes = {**SLOTS, **ITEM_SLOTS, **REUNION_SLOTS}
    for base, spare in SPARES.items():
        w, h = spare['box'][2] - spare['box'][0], spare['box'][3] - spare['box'][1]
        t = boxes[spare['tiles']]
        assert (w, h) == (t[2] - t[0], t[3] - t[1]), base + "'s spare is not its tiles' box's size"
    meta = {
        'about': 'The HUD names of characters that wear another one\'s costume slots, written over the game\'s '
                 '"Chris" and "Sheva" in the cockpit texture cp03, "Jill" and "Wesker" in the item picture sheet '
                 'cp05 and "Barry" in the Reunion names\' cp26, and in each base\'s spare spot for a second player on '
                 'it (scripts/hud_names.py).',
        'boxes': {k: list(v) for k, v in boxes.items()},
        'rects': {k: list(v) for k, v in RECTS.items()},
        'spares': {k: {**v, 'box': list(v['box']), 'rect': list(v['rect'])} for k, v in SPARES.items()},
        'fingerprints': fingerprints,
        'item_fingerprints': item_fingerprints,
        'reunion_fingerprints': reunion_fingerprints,
        'names': names,
        # The inventory tabs and a cockpit label print the name as text (the executable's ASCII tables
        # at 0x011341E8 and 0x01123460); these stand in for "Chris" and "Sheva" there.
        'labels': {**NAMES, **LABELS_ONLY},
    }
    open(os.path.join(out_dir, 'hud_names.json'), 'w', encoding='utf-8', newline='\n').write(
        json.dumps(meta, indent=2, ensure_ascii=False) + '\n')
    print('built', sorted(names), 'fingerprints', len(fingerprints), len(item_fingerprints), len(reunion_fingerprints))


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'compare':
        compare(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'build':
        build(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        sys.exit(2)
