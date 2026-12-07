# Costume mods for skins (web survey, 2026-11-30)

The user asked for content the mod could take in ("scour the internet for possible additions that I can get for
content"). Sources read on 2026-11-30: Nexus's RE5 Gold Edition pages through its public GraphQL API (the pages refuse
direct fetches; archive names and byte sizes are from each file's preview index), GameBanana's API, and the 33 pages of
the residentevilmodding.boards.net "Re5 Model Modification" board. ModDB refused; Reddit had nothing. The 30 picks are
on the Character Workshop page (https://claude.ai/artifact/7Bc5Rog9XPegmFcpZc3MB4, store `answers/find_<id>`).

## Archives and the costume each replaces

| Character | Archive -> costume |
|---|---|
| Chris | `uPl00ChrisNormal` BSAA, `Cos1` Safari, `Cos2` S.T.A.R.S., `Cos3` Warrior, `Cos4` Heavy Metal |
| Sheva | `uPl01ShebaNormal` BSAA, `Cos1` Tribal, `Cos2` Clubbin', `Cos3` Business, `Cos4` Fairy Tale |
| Jill | `uPl02JillCos1` BSAA, `Cos2` Battle Suit, `Cos3` Desperate Escape, `Cos4` Lost in Nightmares BSAA |
| Wesker | `uPl03WeskerCos1` Midnight, `Cos2` S.T.A.R.S. |
| Josh | `uPl04JoshCos2` (Reunion and Desperate Escape) |
| Excella, Barry, Rebecca | `uPl05ExcellaNormal`, `uPl06BarryNormal`, `uPl07RebeccaNormal` |

This matches configs/characters.json's mod skins. `ChrisPlain`, `ShebaPlain`, `ArmorA/B/F` and `ChrisEp1` are story-only;
`event/evfplNN.arc` are cutscene heads.

## What to watch for when a find becomes a skin

- A man's model on a woman's slot (or the other way) breaks moves: the Ultimate Trainer's page says so, Super Jill
  (Nexus 452) says a male partner's weapon moves load as female, Krauser's Sheva versions are Mercenaries-only.
- Some downloads also replace global archives (`GameResource_e`, `Msg2Resource_e`, `MerceResource`,
  `Merce2Resource`): language and version specific (the February 2023 Steam update, v1.2.0 "Split-Screen", has its own
  builds of UI mods). A skin should take only its costume archive.
- Voices come two ways: new folders the costume names (`clredfield`, `mod/ashley`, `w4`, `grimrose`: the mod's
  `folders`), or files in the game's own folders (Ada Nexus 5 writes `sound/bgm/dlc/exc_voice`, Excella's).
- Archives sit under `nativePC/`, `nativepc/` or the zip root; one is lower-case (`upl00chriscos2.arc`); some downloads
  hold several same-named variants (2B has six).
- Re-uploads, not the authors: Nexus 3, 4, 5, 10, 11, 24, 828. Pre-2015 forum mods predate the Steam Gold Edition.

## Mods that clash with Rogue Mercenaries

- RE5 Wardrobe (Nexus 1284, 2026-11-23: costume mods in their own folder, picked in game) and MT Framework Extender
  (Nexus 1277, 2026-11-29, its own MTFE/Mods override folder) each ship a `dinput8.dll`.
- Mercenaries map replacements change the arenas' ground: RE4 Castle (1105, s404 Experimental Facility), RE4 Village
  (1067, s406 Ship Deck), RE1 Mansion (1058, s403 Ancient Ruins). Their spawn points (maps.json) would be wrong.
- Big archives (Luis Sera, Nexus 399, 310 MB) and the texture packs ask for the 4GB patch on `re5dx9.exe`.
- Enemy and weapon reskins (Nemesis over `uEm23`, a Licker over `uEm32`, HD textures) only change looks.

## Two players in one costume slot (2026-12-07)

The user's online match (PC as Piers, a mod in Barry's slot 16; Deck as Barry): each machine showed both players in its own
player's look. A costume slot is one class (`uPl06BarryNormal`) and one archive: its body model has one path
(`pawn\pl\pl1c\model\pl1c00`), and the mod's archive stands in for the game's on the machine wearing it, so one machine
holds one look for that slot. The archives (scratchpad listings of the game's 18 and the Piers pack):

- Each costume archive holds one body model under `pawn\pl\` (Josh's story class under `pawn\em\`; Excella's also has
  `pawn\em\em40\model\em4001`, Sheva Fairy Tale's and others effect models under `effect\mod\`), and one face motion list
  (`pawn\pl\plXX\face\face`, `face03` for Jill's Cos3/Cos4). The class archive is named by the slot (rm/costume_looks.h
  `CostumeArchive`, matching every mod skin's file name in characters.json).
- A mod keeps the body's path but names its own textures (Piers: `pawn\pl\pl10\mode4\pl1000_*`, 36 of them; Barry's 26 under
  `pawn\pl\pl1c\model\`) and its own face list (Piers 90 KB, Barry 47 KB) and may change motions (Piers's "Custom Melee"
  `pl06action`, `pl00damage`).
- The model's texture table is the weapons' layout (MOD 0x19C, count +0x20, table +0x34, 64-byte paths).

The build (rm/costume_looks.h, adapter look_pack + mod.cpp DriveLooks): on each machine the first player of a slot (its own
player online, player 1 on a split screen) wears the slot's archive as before; a later player in that slot in another skin
gets `<data>\generated\looks\<skin>.arc`, built from their skin's archive (the mod's, or the game's own read past the
redirect), holding the body model, the textures it names and the face list under `pawn\pl\rm\l<hash>\`, redirected as
`Image\Archive\rmLook_<skin>.arc` and loaded with the stage. In the match their body takes that model (`engine::SetModel`, as
the player copies and Uroboros Wesker's body do) while it wears the slot's own, and the face slot (the motion list slot
holding the slot's face) takes their face list (`engine::SetMotionListAt`, the game's setter 0x005CCDD0). Their body
motions stay the slot's (the class's lists). The core no longer refuses two outfits of one slot (`AddSeat`), and the menu's
`SkinsClash` lets player 2 take one once the model calls are verified.
