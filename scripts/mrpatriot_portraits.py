"""MrPatriot's skin portraits (2026-12-07, the user: "you have portraits made by MrPatriot (credit him for the portraits
from now on)"): 28 square busts on transparency, 512 x 512, one for each mod skin but Ada's Agent and Claire's
Degeneration. Copies them from the folder they came in (by their names there, "<Character> - <Skin>.png") into
configs/portraits as <skin id>.png, losslessly smaller; scripts/write_perks.py points each skin at its own.

    python scripts/mrpatriot_portraits.py [source folder]     (default: core/portraits)
"""
import os
import sys

from PIL import Image

# Their file names -> the skin each one shows.
PORTRAITS = {
    'Ada Wong - Assignment.png': 'ada_assignment',
    'Ada Wong - Damnation.png': 'ada_damnation',
    'Ada Wong - Red Dress.png': 'ada_red_dress',
    'Albert Wesker - Resident Evil 4.png': 'wesker_re4',
    'Chris Redfield - Resident Evil 6.png': 'chris_re6',
    'Chris Redfield - Western Gunslinger.png': 'chris_gunslinger',
    'Claire Redfield - Ultimate I.png': 'claire_ultimate',
    'Claire Redfield - Ultimate II.png': 'claire_ultimate_two',
    'Excella Gionne - Experimenter.png': 'excella_experimenter',
    'HUNK - MrDeath.png': 'hunk_death',
    'HUNK.png': 'hunk_re2r',
    'Jack Krauser.png': 'krauser_face_paint',
    'Jill Valentine - Classic.png': 'jill_classic',
    'Leon S. Kennedy - Darkside Chronicles.png': 'leon_dsc',
    'Leon S. Kennedy - Jacket.png': 'leon_jacket',
    'Piers Nivans.png': 'piers_asia',
    'Piers Nivans - Driver Blue.png': 'piers_driver_blue',
    'Piers Nivans - Driver Yellow.png': 'piers_driver_yellow',
    'Piers Nivans - Driver Elza Walker.png': 'piers_driver_elza',
    'Piers Nivans - Injured.png': 'piers_injured',
    'Piers Nivans - Retro.png': 'piers_retro',
    'Rebecca Chambers - Winter.png': 'rebecca_winter',
    'Sherry Birkin - Asia.png': 'sherry_asia',
    'Sherry Birkin - Edonia.png': 'sherry_edonia',
    'Sherry Birkin - Monitor.png': 'sherry_monitor',
    'Sherry Birkin - Schoolgirl.png': 'sherry_schoolgirl',
    'Sheva Alomar - Defence Force.png': 'sheva_andf',
    'Sheva Alomar - Hound Wolf Squad.png': 'sheva_hound_wolf',
}


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    source = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'core', 'portraits')
    target = os.path.join(root, 'configs', 'portraits')
    for name, skin in PORTRAITS.items():
        im = Image.open(os.path.join(source, name))
        im.load()
        if im.size != (512, 512):
            raise SystemExit(f'{name}: {im.size[0]} x {im.size[1]}, not 512 x 512')
        im = im.convert('RGBA')
        # Fully clear pixels carry no colour: black, so the file packs smaller (the mod draws them clear all the same).
        px = im.load()
        for y in range(im.height):
            for x in range(im.width):
                if px[x, y][3] == 0:
                    px[x, y] = (0, 0, 0, 0)
        out = os.path.join(target, skin + '.png')
        im.save(out, optimize=True)
        print(f'{skin}.png  {os.path.getsize(out) // 1024} KB  ({name})')


if __name__ == '__main__':
    main()
