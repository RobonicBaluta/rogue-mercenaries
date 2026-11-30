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
