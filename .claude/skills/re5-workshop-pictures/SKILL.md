---
name: re5-workshop-pictures
description: Make the pictures a workshop page or a desk card needs, from the player's own RE5 files - enemy, boss and character renders (Blender + Albam), map pictures, item and gun pictures, busts, stick-figure move sheets - and check the page on a phone. Use whenever a workshop page (re5-workshop) shows something the game has, before reaching for a drawn mockup.
---

# Pictures for pages

The user's pick (the Next Improvements workshop, 2026-12-10, "a pictures skill for pages": "game models rendered in
Blender, map pictures, busts and stick sheets: one recipe for every workshop"). Real pictures from the game beat drawn
mockups wherever the question is about something the game has. They are made from the player's own game files on this PC
and only shown on the user's private pages and the desk: never shipped, never committed (they go beside the page in
`build/workshops/<desk id>/img/`, which is git-ignored).

The game folder on this PC: `G:\SteamLibrary\steamapps\common\Resident Evil 5` (archives in `nativePC_MT\Image\Archive`).
Blender 5.1 with Albam 0.5.0: `G:\Blender\blender.exe` (memory: blender-albam-gun-pictures).

## Which picture for which question

| The question shows | Make it with |
|---|---|
| An enemy, a boss, a character's model | `scripts/workshop_pictures/enemy_render.py` (Blender + Albam, below) |
| A map or arena | `scripts/workshop_pictures/map_pictures.py` (the menu picture from `configs/map_pictures.json`) |
| A gun, an item | `scripts/gun_pictures` (README there), `scripts/item_pictures.py`, `scripts/charm_pictures.py` |
| A character's face (bust) | `configs/portraits/<skin id>.png` (MrPatriot's busts: credit him), the character select's pictures |
| A move or animation | `scripts/move_clip.py` (a looping clip on the character's own model, below); `scripts/motion_sheet.py` for stick figures of many slots at once |
| A screen of the mod | an HTML mockup in the Kijuju Heat look (see `build/workshops/smaller-improvements/page.html`), or a Design canvas for a whole screen |

## Enemy and character renders

    "G:/Blender/blender.exe" -b --python scripts/workshop_pictures/enemy_render.py -- OUT_DIR 640 \
        reaper="<game>/nativePC_MT/Image/Archive/uEm34.arc" chainsaw="<game>/nativePC_MT/Image/Archive/uEm22.arc#20"

- `TAG=ARC[@MODEL][#YAW]`: `@MODEL` picks a model when the archive has several (part of its path), `#YAW` turns the
  camera (default 35 degrees off the front). It prints `MODELS`, `BBOX` and `RENDER wrote` per job.
- Enemy archives are `uEm<class>.arc` (uEm34 Reaper, uEm20 Executioner, uEm22 Chainsaw, uEm23 Gatling, uEm13 Big Man,
  uEm30 dogs: each class `configs/economy.json`'s `enemy_threat` lists has its `uEm<class>.arc`); bosses and players
  have their own archives (`research/re5-engine-map.md` names them).
- Two traps, both handled in the script: Albam's materials take alpha from the texture, so every Principled BSDF's
  Alpha is forced to 1 (or the model renders nearly invisible); and the light energy scales with the model's size
  (55/60/10 x r^2), so a small dog and a Reaper both come out lit. A model that still comes out white or black: check
  the lights first, then the materials.
- Rest pose only; a move on the model is a clip (below).
- Run it in the background (`run_in_background`): a few seconds a model on the CPU.

## Move clips

    python scripts/move_clip.py wesker "Cobra Strike" --out build/workshops/<desk id>/img [--name cobra] [--sheet]

From the repo root (desk guide `desk/guides/move-clips.md` has every option). Albam loads the character's model, the
motion's tracks pose it frame by frame (`scripts/workshop_pictures/lmt_read.py`: the bone map, the legs' IK), Blender
(EEVEE) writes `TAG.mp4` (H.264, 50-200 KB), `TAG.jpg` (its poster) and `TAG.json`; 5-20 s a clip. Several motions
chain (`0x16 0x17 0x18`), a borrowed one takes `--list ARC@LIST` (the fit warns under 95%), Uroboros Wesker's arm
`--arm em8c_atk:SLOT`. Without `--out` the clip goes to `build/moves`, where the desk's Roadmap > Moves view plays it.

- On a page: `<video src="img/TAG.mp4" poster="img/TAG.jpg" autoplay muted loop playsinline>` (muted and playsinline
  or phones will not autoplay it), published with the page's other files.
- Check a clip without playing it: `--sheet` writes `TAG.sheet.jpg`, six stills; look at it before it goes on a page.
- `--slots CHARACTER` lists a list's slots with frames, fit and Wilsonso's names (research/motion-lists.md).

## Map pictures

    python -I scripts/workshop_pictures/map_pictures.py OUT_DIR 1 105 113 [--game "<RE5 folder>"] [--size 720]

From the repo root. Writes `s<stage>.jpg` for each stage key `configs/map_pictures.json` has (the user's picks:
memory map-pictures-board).

## On the page

- Put pictures in `img/` beside `index.html` and publish the folder with `publish_files` (every file listed with its
  `as` path). JPG for photos and maps (quality 80-85), PNG for renders with a transparent background.
- Keep each under about 200 KB: 640 px renders, 720 px maps, 480 px clips (a long travelling move can pass 200 KB:
  `--frames` trims it).
- Check the page on a phone before publishing: `python scripts/workshop_pictures/page_phone.py file:///<path>/index.html
  OUT.png` (not `-I`: it needs websocket-client). It prints the page width, its scroll width and every element past the
  right edge; scroll width must equal 390. Look at OUT.png.
- Say where each picture came from in its caption when it isn't obvious ("the Reaper, from uEm34.arc").
