# Weapon Workshop data: RE5 weapon-look mods on Nexus

Survey of 2026-12-01 for the Weapon Workshop page. Source: Nexus Mods public GraphQL metadata (mod details and file contents lists; nothing downloaded). Machine-readable: `weapon_mods.json` (kept mods), `dropped.json` (dropped mods), `units.json` (every uWp unit).

- Checked: 178 mods (keyword hits on name/summary, minus 98 plain non-weapon hits, plus character and texture packs that might carry guns).
- Kept: 114 (108 verified from their file lists, 6 unverified: no contents on Nexus or nested archives). Dropped: 64 (50 without any uWp archive, 14 with uWp archives but no look change).
- Kind: **model** = a new gun model; **recolor** = texture only; **tweak** = the stock model edited (hidden, box removed, an effect); **unclear** = ships a uWp archive without saying what it changes.
- A gun's unit: weapons.json `game_item` -> item_pictures.json `models` folder wpNN = unit uWpNN. A look "(guess)" is inferred (by class, or from a pack that does not say which look sits where).
- File column: file id, file name, category, size. Only current files (MAIN, OPTIONAL, MISCELLANEOUS, UPDATE) unless only old ones carry the unit ("old:").

## Data gaps

- Nexus has no file contents for mods uploaded from 21 Oct 2026 on: 1165, 1167, 1169, 1174, 1175, 1204, 1206, 1235, 1272. Their units come from their pages (or they are dropped by their description).
- `details.py` steps its offset by 100 while the API returns at most 80 rows a page, so the det files miss 20 of every 100 paths; the .arc lists were therefore re-listed with arcs.py's per-extension query, paged (weapons_ws/arcs_full.py; complete lists in nexus/det/<id>.arcs.json for the newly fetched mods and weapons_ws/arcfull/ for 11 earlier ones whose arcs.py list stopped at 80). Every kept or dropped mod's .arc list is complete; loose .lmt/sound counts in "other" can still be short for big mods.
- Nested archives hide their contents: mod 55 (17 .rar), mod 798 (one entry "Rev" without extension), mod 825 (a .rar in an archived file).
- Only mods picked by name/summary (plus those already in nexus/det) were fetched; a costume mod that ships a gun without saying so in its name or summary would be missed.
- Which look sits on which gun is stated for most mods; where a pack does not say (196 RE4 VR, 770 Nutelcio, 772 main file, 821 Requiem, 1029 Dante, 571) the look is generic or a guess.

## Looks per gun

| Gun | id | unit (item) | model | recolor | tweak/unclear | unverified |
|---|---|---|---|---|---|---|
| M92F | `m92f` | uWp02 (0x0102) | 12 | 3 | 0 | 1 |
| H&K P8 | `h_and_k_p8` | uWp10 (0x0110) | 7 | 2 | 0 | 1 |
| SIG P226 | `sig_p226` | uWp11 (0x0111) | 7 | 3 | 0 | 1 |
| Ithaca M37 | `ithaca_m37` | uWp04 (0x0104) | 9 | 4 | 0 | 1 |
| M3 | `m3` | uWp16 (0x0116) | 9 | 2 | 0 | 0 |
| VZ61 | `vz61` | uWp03 (0x0103) | 12 | 2 | 1 | 0 |
| H&K MP5 | `h_and_k_mp5` | uWp13 (0x0113) | 7 | 4 | 2 | 1 |
| SIG 556 | `sig556` | uWp09 (0x0109) | 7 | 3 | 0 | 1 |
| S75 | `s75` | uWp05 (0x0105) | 7 | 2 | 0 | 2 |
| Lightning Hawk | `l_hawk` | uWp1a (0x011A) | 6 | 4 | 0 | 1 |
| Px4 | `px4` | uWp1f (0x011F) | 4 | 4 | 2 | 0 |
| Samurai Edge | `samurai_edge` | uWp29 (0x0129) | 1 | 2 | 0 | 0 |
| S and W M29 | `m29` | uWp0b (0x010B) | 7 | 3 | 0 | 0 |
| S and W M500 | `m500` | uWp1b (0x011B) | 9 | 4 | 0 | 2 |
| Hydra | `hydra` | uWp19 (0x0119) | 4 | 3 | 0 | 2 |
| Jail Breaker | `jail_breaker` | uWp17 (0x0117) | 5 | 4 | 0 | 0 |
| AK-74 | `ak74` | uWp1d (0x011D) | 6 | 3 | 1 | 2 |
| H and K PSG-1 | `psg1` | uWp1c (0x011C) | 4 | 3 | 0 | 0 |
| Dragunov SVD | `dragunov` | uWp20 (0x0120) | 4 | 3 | 0 | 1 |
| Gatling Gun | `gatling` | uWp15 (0x0115) | 3 | 4 | 1 | 0 |
| Longbow | `longbow` | uWp0f (0x010F) | 7 | 3 | 1 | 0 |
| M93R | `m93r` | uWp1e (0x011E) | 4 | 2 | 0 | 0 |
| Stun Rod | `stun_rod` | uWp22 (0x0122) | 6 | 2 | 0 | 0 |
| Grenade Launcher | `grenade_launcher` | uWp0c + rounds uWp25-27, 39-3b (0x0125) | 7 | 4 | 0 | 1 |
| Rocket Launcher | `rocket_launcher` | uWp0d (0x010D) | 8 | 3 | 1 | 0 |
| Flamethrower | `flamethrower` | uWp21 (0x0121) | 2 | 2 | 0 | 0 |

Counts are mods (a mod with three variants of one gun counts once). The two HD texture packs (321, 737) are in every gun's recolor count.

## Per gun

### M92F (`m92f`) - uWp02, item 0x0102

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4's plain Handgun (its uWp02.arc's textures wep_002_handGun_*; checked 2026-12-07) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Handgun Over M92f | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [627](https://www.nexusmods.com/residentevil5goldedition/mods/627) Gears of War pack | model | Snub pistol (guess) | 1413 "Gears of War - Weapons" (MAIN, 28.9 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | Samurai Edge (with a laser variant) / custom handgun | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB); 1867 "Samurai Edge over M92F Handgun" (MAIN, 24.0 MB) |
| [325](https://www.nexusmods.com/residentevil5goldedition/mods/325) Samurai Edge Costume and Gatling Gun RE2 Remake | model | RE2 Remake Samurai Edge | 634 "Samurai Edge Costume RE2 Remake" (MAIN, 6.0 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [552](https://www.nexusmods.com/residentevil5goldedition/mods/552) RE2 Classic Claire Redfield And Weapons Plus VOice | model | RE2 Remake JMB Hp3 handgun | 1215 "RE2 CLaire Classic More Weapons and voice" (MAIN, 41.2 MB) |
| [537](https://www.nexusmods.com/residentevil5goldedition/mods/537) Billy Coen And Weapons | model | Billy's Colt (over the M92F) | 1201 "Colt M92F" (OPTIONAL, 13.3 MB) |
| [1029](https://www.nexusmods.com/residentevil5goldedition/mods/1029) Dante Weapons Pack | model | Devil May Cry gun (Ebony or Ivory?) (guess) | 2427 "Dante Weapons Pack" (MAIN, 51.4 MB) |
| [571](https://www.nexusmods.com/residentevil5goldedition/mods/571) Project Super Medic Casual New Weapons And Sounds | model | new weapon (not named) | 1245 "Super Medic Pack" (MAIN, 50.8 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Billy Gun; Re0 Billys Custom Handgun | 2685 "Re0 Billy Gun" (MAIN, 1.3 MB); 2686 "Re0 Billys Custom Handgun" (MAIN, 1.5 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Samurai Edge | 2719 "Re1 Samurai Edge" (MAIN, 1.3 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [1027](https://www.nexusmods.com/residentevil5goldedition/mods/1027) Samurai edge For 92fs | recolor | Samurai Edge reskin of the M92F | 2425 "Samurai Edge For Beretta 92f" (MAIN, 2.0 MB) |
| [1235](https://www.nexusmods.com/residentevil5goldedition/mods/1235) Samurai Edge over M92F | model, UNVERIFIED | Samurai Edge (guess) | 2910 "Samurai Edge Over M92F" (MAIN, 1.6 MB) |

### H&K P8 (`h_and_k_p8`) - uWp10, item 0x0110

| Mod | Kind | Look | File |
|---|---|---|---|
| [221](https://www.nexusmods.com/residentevil5goldedition/mods/221) Regina From Dino Crisis | model | Regina's silver M1911 | 401 "M1911" (OPTIONAL, 2.7 MB) |
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | an RE4 VR handgun (Blacktail, Punisher or Red9?) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [141](https://www.nexusmods.com/residentevil5goldedition/mods/141) Zoey (Left 4 Dead) | model | Colt M1911 (Left 4 Dead) | 258 "Weapon Pack" (MAIN, 6.4 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | REV1 Handgun Over HkP8 Handgun | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [1029](https://www.nexusmods.com/residentevil5goldedition/mods/1029) Dante Weapons Pack | model | Devil May Cry gun (Ebony or Ivory?) (guess) | 2427 "Dante Weapons Pack" (MAIN, 51.4 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Barry Samurai Edge | 2733 "Re1 Barry Samurai Edge" (MAIN, 1.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | H&K SMG (from "HKPistoletchangeaHKSMG") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### SIG P226 (`sig_p226`) - uWp11, item 0x0111

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | the Red9 (its uWp11.arc's textures wep0300_*, and the pack's own item picture in the P226's cut is the broom-handle Mauser; checked 2026-12-07: the mod's `red9` unique is the SIG P226's) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [109](https://www.nexusmods.com/residentevil5goldedition/mods/109) M1911 Silenced | model | M1911 silenced | 195 "M1911-Silenced" (MAIN, 2.1 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE2 Remake Claire´s Revolver OVer Sig Handgun | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [785](https://www.nexusmods.com/residentevil5goldedition/mods/785) STI Eagle 6.0 | model | STI Eagle 6.0 (with or without scope) | 2123 "STI Eagle 6.0" (MAIN, 6.4 MB); 2124 "STI Eagle 6.0 (Without Scope)" (MAIN, 6.5 MB) |
| [1028](https://www.nexusmods.com/residentevil5goldedition/mods/1028) Glock 18 Genesis | model | Glock 18 Genesis | 2426 "Glock 18 Genesis" (MAIN, 9.1 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Rebeccas Custom Samurai Edge; Re0 Rebeccas Samurai Edge | 2693 "Re0 Rebeccas Custom Samurai Edge" (MAIN, 1.6 MB); 2694 "Re0 Rebeccas Samurai Edge" (MAIN, 1.5 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [177](https://www.nexusmods.com/residentevil5goldedition/mods/177) SIG P226 - White with Black and Brown | recolor | white with black and brown | 347 "Sig P226 - White with Black and Brown" (MAIN, 0.8 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | Skorpion SMG or a "powerful rifle" (two P226 variants) (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### Ithaca M37 (`ithaca_m37`) - uWp04, item 0x0104

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably RE4's Shotgun (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | The Last Of Us Short Shotgun Over IThaca; The Last Of Us Short Shotgun Over IThaca / Custom ANimations | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [627](https://www.nexusmods.com/residentevil5goldedition/mods/627) Gears of War pack | model | Gnasher shotgun (guess) | 1413 "Gears of War - Weapons" (MAIN, 28.9 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [1026](https://www.nexusmods.com/residentevil5goldedition/mods/1026) W-870 Police Shotgun | model | W-870 police shotgun (no stock / with stock) | 2420 "W-870 Police (No Stock)" (MAIN, 7.4 MB); 2421 "W-870 Police (With Stock)" (MISCELLANEOUS, 7.5 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Hunting Gun | 2688 "Re0 Hunting Gun" (MAIN, 1.5 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Shotgun | 2716 "Re1 Shotgun" (MAIN, 1.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [191](https://www.nexusmods.com/residentevil5goldedition/mods/191) Ithaca M37 - White and Green | recolor | white and green | 362 "Ithaca M37 - White and Green" (MAIN, 1.0 MB) |
| [190](https://www.nexusmods.com/residentevil5goldedition/mods/190) Ithaca M37 - Black and Yellow | recolor | black and yellow | 361 "Ithaca M37 - Black and Yellow" (MAIN, 1.0 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | pistol ("REmplaceIthicaFusilaPompeAvecpistolet") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### M3 (`m3`) - uWp16, item 0x0116

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Riot Gun (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | SPAR12 Over M3; Spa12 Black Over M3 | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [314](https://www.nexusmods.com/residentevil5goldedition/mods/314) C9 Revolver and Combat Shotgun SHO | model | Combat Shotgun SHO | 610 "Combat Shotgun SHO" (MAIN, 3.8 MB) |
| [828](https://www.nexusmods.com/residentevil5goldedition/mods/828) REHD costumes | model | REHD shotgun / REHD assault shotgun (two files) | 2029 "Normal Shotgun" (MAIN, 1.1 MB); 2030 "Assault Shotgun" (MAIN, 1.4 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [998](https://www.nexusmods.com/residentevil5goldedition/mods/998) M3 Shotgun - Franchi SPAS-12 | model | Franchi SPAS-12 (folded, extended, extended with handle) | 2349 "Franchi SPAS-12" (MAIN, 17.6 MB); 2350 "Franchi SPAS 12 (No Custom Sounds)" (MAIN, 17.8 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Shotgun | 2697 "Re0 Shotgun" (MAIN, 1.4 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Richards Assault Shotgun | 2721 "Re1 Richards Assault Shotgun" (MAIN, 1.4 MB) |
| [1043](https://www.nexusmods.com/residentevil5goldedition/mods/1043) RE3R - M3 Shotgun (Full Upgrade) | model | RE3 Remake M3 (fully upgraded / no shell holder) | 2448 "RE3R - M3 Shotgun (Fully Upgraded)" (MAIN, 10.6 MB); 2449 "RE3R - M3 Shotgun (No Shell Holder)" (MAIN, 10.6 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |

### VZ61 (`vz61`) - uWp03, item 0x0103

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the TMP (RE4's compact SMG) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [111](https://www.nexusmods.com/residentevil5goldedition/mods/111) Mass Effect N7 Suit and M-8 Avenger | model | M-8 Avenger (Mass Effect) | 198 "Mass Effect N7 Suit and M-8 Avenger" (MAIN, 122.7 MB) |
| [141](https://www.nexusmods.com/residentevil5goldedition/mods/141) Zoey (Left 4 Dead) | model | Uzi (Left 4 Dead) | 258 "Weapon Pack" (MAIN, 6.4 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | REV1 Weapon Over Vz61 | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [378](https://www.nexusmods.com/residentevil5goldedition/mods/378) HUNK Pack - Resident Evil Revelations | model | HUNK's gun (RE Revelations pack; which gun is not said) | 782 "Hunk Revelations Pack" (MAIN, 40.2 MB) |
| [768](https://www.nexusmods.com/residentevil5goldedition/mods/768) VZ61 - HK UMP-45 | model | H&K UMP-45 | 1860 "VZ61 - HK UMP-45" (MAIN, 5.0 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [552](https://www.nexusmods.com/residentevil5goldedition/mods/552) RE2 Classic Claire Redfield And Weapons Plus VOice | model | RE2 Remake MQ 11 | 1215 "RE2 CLaire Classic More Weapons and voice" (MAIN, 41.2 MB) |
| [648](https://www.nexusmods.com/residentevil5goldedition/mods/648) PDR Replaces VZ61 | model | PDR | 1451 "Replaces VZ61" (MAIN, 4.2 MB) |
| [571](https://www.nexusmods.com/residentevil5goldedition/mods/571) Project Super Medic Casual New Weapons And Sounds | model | new weapon (not named) | 1245 "Super Medic Pack" (MAIN, 50.8 MB) |
| [565](https://www.nexusmods.com/residentevil5goldedition/mods/565) 500_Revolver_Replace_VZ61_Machine_Gune | model | S&W Model 500 revolver (over the VZ61) | 1234 "SyW_Model_500_Revolver_Replace_VZ61_Machine_Gune" (MAIN, 2.2 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [418](https://www.nexusmods.com/residentevil5goldedition/mods/418) VZ61-Skin-Sonido-Mod--VZ61-Arco-Sheva | unclear | a VZ61 "skin" with sound, and an "Arco Sheva" variant | 870 "VZ61-Skin-Sonido-Mod--VZ61-Arco-Sheva" (MAIN, 1.9 MB) |

### H&K MP5 (`h_and_k_mp5`) - uWp13, item 0x0113

| Mod | Kind | Look | File |
|---|---|---|---|
| [114](https://www.nexusmods.com/residentevil5goldedition/mods/114) Ultimate HUNK Pack | model | RE2 Remake MP5 | 207 "Ultimate HUNK Pack" (MAIN, 64.4 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE0 SMG Over H&KP5 Machine Gun; RE2 RMK MP5 + SIlencier | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [1011](https://www.nexusmods.com/residentevil5goldedition/mods/1011) MP5A3 - HK416C | model | HK416C (default, integral suppressor, no suppressor) | 2375 "HK 416C" (MAIN, 8.4 MB); 2376 "HK 416C Integral Supressor" (MAIN, 8.6 MB); 2377 "HK 416C No Supressor" (MAIN, 8.3 MB) |
| [561](https://www.nexusmods.com/residentevil5goldedition/mods/561) New Weapons Special | model | new SMG (not named) | 1224 "New Weapons" (MAIN, 3.5 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Sub Machinegun | 2698 "Re0 Sub Machinegun" (MAIN, 1.6 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [288](https://www.nexusmods.com/residentevil5goldedition/mods/288) Rebecca Chambers - Wrestling Diva | recolor, NSFW | MP5A3 skin | 556 "Weapon Skins" (OPTIONAL, 16.4 MB) |
| [179](https://www.nexusmods.com/residentevil5goldedition/mods/179) HK MP5A3 - Blue and Silver | recolor | blue and silver | 349 "HK MP5A3 - Blue and Silver" (MAIN, 1.2 MB) |
| [478](https://www.nexusmods.com/residentevil5goldedition/mods/478) Revelations Wetsuits | unclear | costume companion MP5 (and a restore copy) | 1025 "Revelations Wetsuits" (MAIN, 33.9 MB) |
| [926](https://www.nexusmods.com/residentevil5goldedition/mods/926) Umbrella Researchers -- OUTBREAK | unclear | costume companion MP5 (and a restore copy) | 2228 "Outbreak Umbrella Researchers" (MAIN, 109.7 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | Tron-style SMG ("HKSMG-change-a-SMGTRON") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### SIG 556 (`sig556`) - uWp09, item 0x0109

| Mod | Kind | Look | File |
|---|---|---|---|
| [234](https://www.nexusmods.com/residentevil5goldedition/mods/234) Halo Pack - Master Chief Suit - Energy Sword - Assault Rifle | model | MA5 Assault Rifle (Halo) | 449 "Assault Rifle" (OPTIONAL, 3.6 MB) |
| [212](https://www.nexusmods.com/residentevil5goldedition/mods/212) LVOA-C Silenced | model | LVOA-C silenced | 389 "LVOA-C-Silenced" (MAIN, 28.9 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | Assault rifle Rev1 Over SIg Machine Gun | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [627](https://www.nexusmods.com/residentevil5goldedition/mods/627) Gears of War pack | model | Lancer assault rifle (guess) | 1413 "Gears of War - Weapons" (MAIN, 28.9 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [756](https://www.nexusmods.com/residentevil5goldedition/mods/756) Resident Evil 3 (1999) Assault Rifle Reimagined | model | RE3 (1999) assault rifle | 2401 "RE3(1999) Assault Rifle Reimagined v2.0" (MAIN, 10.8 MB); 2402 "RE3(1999) Assault Rifle - Angled Foregrip" (MAIN, 16.9 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | Chicago Typewriter (file 1869); the main file's SIG 556 look is not named | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB); 1869 "Chicago Typewriter" (MISCELLANEOUS, 1.0 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [176](https://www.nexusmods.com/residentevil5goldedition/mods/176) SIG 556 - Silver and Blue | recolor | silver and blue | 346 "sig 556 - silver and blue" (MAIN, 1.0 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | Dragunov ("REmplace556avecDragonov") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### S75 (`s75`) - uWp05, item 0x0105

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the bolt-action Rifle (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [141](https://www.nexusmods.com/residentevil5goldedition/mods/141) Zoey (Left 4 Dead) | model | Hunting Rifle (Left 4 Dead) | 258 "Weapon Pack" (MAIN, 6.4 MB) |
| [627](https://www.nexusmods.com/residentevil5goldedition/mods/627) Gears of War pack | model | Longshot sniper rifle (guess) | 1413 "Gears of War - Weapons" (MAIN, 28.9 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [1116](https://www.nexusmods.com/residentevil5goldedition/mods/1116) S75 faster running instant aiming quicker reloading no firing delay for females | model | RE6 sniper rifle (Alister's model) | 2633 "S75 To RE6 Sniper Rifle" (MAIN, 3.2 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [1165](https://www.nexusmods.com/residentevil5goldedition/mods/1165) Muramasa replaces S75 | model, UNVERIFIED | Muramasa (RE Revelations) (guess) | 2806 "Muramasa" (MAIN, 6.1 MB) |
| [1206](https://www.nexusmods.com/residentevil5goldedition/mods/1206) REVELATIONS LEGENDARY WEAPONS PACK | model, UNVERIFIED | Muramasa (guess) | 2842 "REVlegendary" (MAIN, 9.5 MB) |

### Lightning Hawk (`l_hawk`) - uWp1a, item 0x011A

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Killer7 (RE4's semi-auto magnum) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Hokshot Graplin GUn Ada OVer Lighting WK | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [320](https://www.nexusmods.com/residentevil5goldedition/mods/320) MOD Weapon IMI desert Eagle and AWP Costume | model | IMI Desert Eagle | 619 "IMI DESERT Eagle" (MAIN, 11.0 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 L.Hawk; Re0 Magnum Revolver  (L.HAWK) | 2691 "Re0 L.Hawk" (MAIN, 1.1 MB); 2703 "Re0 Magnum Revolver  (L.HAWK)" (MAIN, 1.1 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Self Defense Gun; Re1 Magnum Revolver (L.Hawk) | 2717 "Re1 Self Defense Gun" (MAIN, 1.4 MB); 2723 "Re1 Magnum Revolver (L.Hawk)" (MAIN, 1.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [183](https://www.nexusmods.com/residentevil5goldedition/mods/183) L. Hawk - Silver with Blue and Black | recolor | silver with blue and black | 354 "L. Hawk - Silver with Blue and Black" (MAIN, 0.9 MB) |
| [1123](https://www.nexusmods.com/residentevil5goldedition/mods/1123) L.Hawk Gold Engraved | recolor | gold engraved | 2667 "L.Hawk Gold Engraved" (MAIN, 9.2 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | SMG ("RemplaceLHawkavecSMG") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### Px4 (`px4`) - uWp1f, item 0x011F

| Mod | Kind | Look | File |
|---|---|---|---|
| [135](https://www.nexusmods.com/residentevil5goldedition/mods/135) Jill HDR Casual | model | RE3 Samurai Edge (Jill's) | 250 "Jill's Samurai Edge" (MAIN, 3.5 MB) |
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | an RE4 VR handgun (Blacktail, Punisher or Red9?) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 REmake Punisher Over PX4 | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Samurai Edge (Px4) | 2718 "Re1 Samurai Edge (Px4)" (MAIN, 1.5 MB) |
| [70](https://www.nexusmods.com/residentevil5goldedition/mods/70) Resident Evil 5 Remastered - Beauty And Aesthetics | recolor | overhauled (HD) Px4 textures | 1989 "Resident Evil 5 Remastered" (MAIN, 13961.2 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [387](https://www.nexusmods.com/residentevil5goldedition/mods/387) Excella the Experimenter | recolor | Excella-themed Px4 retexture | 799 "Excella the Experimenter" (MAIN, 30.5 MB) |
| [1091](https://www.nexusmods.com/residentevil5goldedition/mods/1091) Cixon's Ada Bundle (sheva) | unclear | not said (ships with the Ada costumes) | 2711 "CHAR I Ada Bundle Sheva v3" (MAIN, 142.9 MB) |
| [1079](https://www.nexusmods.com/residentevil5goldedition/mods/1079) Ada Wong RE4 over Jill | unclear | not said (ships with the Ada costumes) | 2707 "Ada Wong (2 COSTUMES)" (MAIN, 46.7 MB) |

### Samurai Edge (`samurai_edge`) - uWp29, item 0x0129

uWp29 is S.T.A.R.S. Wesker's Samurai Edge (0x0129, the one in weapons.json). Barry's (uWp12, 0x0112) is listed under "Other player units".

| Mod | Kind | Look | File |
|---|---|---|---|
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Wesker´s Beretta Over Samurai Edge | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |

### S and W M29 (`m29`) - uWp0b, item 0x010B

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Broken Butterfly (mod 834 calls this pack's M29/M500 models revolvers) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Broken Butterfly Over 29Revolver | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [314](https://www.nexusmods.com/residentevil5goldedition/mods/314) C9 Revolver and Combat Shotgun SHO | model | C9 revolver | 609 "C9 Revolver" (MAIN, 4.8 MB) |
| [537](https://www.nexusmods.com/residentevil5goldedition/mods/537) Billy Coen And Weapons | model | "Lightning Killer" revolver | 1199 "Lightning Killer" (OPTIONAL, 11.7 MB) |
| [834](https://www.nexusmods.com/residentevil5goldedition/mods/834) Walking Dead style revolver firing - one handed shooting for magnum revolvers | model | RE4 VR revolver (mod 196's), one-handed firing | 2208 "Walking Dead style revolver firing Faster Firing v" (MAIN, 39.3 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Magnum Revolver | 2692 "Re0 Magnum Revolver" (MAIN, 1.5 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [197](https://www.nexusmods.com/residentevil5goldedition/mods/197) SW M29 - Black and Gold | recolor | black and gold | 367 "SW M29 - Black and Gold" (MAIN, 1.0 MB) |

### S and W M500 (`m500`) - uWp1b, item 0x011B

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Handcannon (revolver) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | Scoped Revolver (44 Magnum) Over S&W 500 Revolver | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | S&W Model 500 revolver (one file adds FanboyDeker's nitrogen gas effect) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB); 1935 "SW Model 500 Revolver with nitrogen gas effect" (MAIN, 4.2 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [914](https://www.nexusmods.com/residentevil5goldedition/mods/914) Barry's Silver Serpent Model | model | Barry's Silver Serpent (Colt Python) | 2206 "Barrys Colt Re5 V1" (MAIN, 1.0 MB) |
| [834](https://www.nexusmods.com/residentevil5goldedition/mods/834) Walking Dead style revolver firing - one handed shooting for magnum revolvers | model | RE4 VR revolver (mod 196's), one-handed firing | 2208 "Walking Dead style revolver firing Faster Firing v" (MAIN, 39.3 MB) |
| [1030](https://www.nexusmods.com/residentevil5goldedition/mods/1030) RE9 - Requiem | model | RE9 Requiem Leon's magnum | 2428 "Requiem Magnum" (MAIN, 24.4 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Magnum Revolver | 2722 "Re1 Magnum Revolver" (MAIN, 1.5 MB) |
| [1160](https://www.nexusmods.com/residentevil5goldedition/mods/1160) Pale Rider replaces SW M500 | model | Pale Rider (RE Revelations) | 2786 "PaleRider" (MAIN, 7.2 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [185](https://www.nexusmods.com/residentevil5goldedition/mods/185) SW M500 - Silver with Crosslet pattern | recolor | silver with a crosslet pattern | 356 "SW M500 - Silver with Crosslet pattern" (MAIN, 1.1 MB) |
| [1132](https://www.nexusmods.com/residentevil5goldedition/mods/1132) M500 Gold Engraved | recolor | gold engraved | 2702 "M500 Gold Engraved" (MAIN, 1.9 MB) |
| [1206](https://www.nexusmods.com/residentevil5goldedition/mods/1206) REVELATIONS LEGENDARY WEAPONS PACK | model, UNVERIFIED | Pale Rider (guess) | 2842 "REVlegendary" (MAIN, 9.5 MB) |
| [798](https://www.nexusmods.com/residentevil5goldedition/mods/798) MAGNUM Nitrogen gas effect | tweak, UNVERIFIED | nitrogen gas shot effect (guess) | 1929 "MAGNUM Nitrogen gas effect" (MAIN, 17.1 MB) |

### Hydra (`hydra`) - uWp19, item 0x0119

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | the Striker (its uWp19.arc's textures wep0800_*; checked 2026-12-07) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | Skull SHaker Over Hydra | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [1029](https://www.nexusmods.com/residentevil5goldedition/mods/1029) Dante Weapons Pack | model | Devil May Cry shotgun (Coyote-A?) (guess) | 2427 "Dante Weapons Pack" (MAIN, 51.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [181](https://www.nexusmods.com/residentevil5goldedition/mods/181) Hydra - Red and Black | recolor | red and black | 352 "Hydra - Red and Black" (MAIN, 0.9 MB) |
| [1204](https://www.nexusmods.com/residentevil5goldedition/mods/1204) Drake replaces Hydra | model, UNVERIFIED | Drake (RE Revelations) (guess) | 2838 "Drake" (MAIN, 6.3 MB) |
| [1206](https://www.nexusmods.com/residentevil5goldedition/mods/1206) REVELATIONS LEGENDARY WEAPONS PACK | model, UNVERIFIED | Drake (guess) | 2842 "REVlegendary" (MAIN, 9.5 MB) |

### Jail Breaker (`jail_breaker`) - uWp17, item 0x0117

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4's Riot Gun, not the Striker (that one is the Hydra's, uWp19; checked 2026-12-07) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | BEAR COMMANDER OVER STRIKER | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [561](https://www.nexusmods.com/residentevil5goldedition/mods/561) New Weapons Special | model | new shotgun (not named) | 1224 "New Weapons" (MAIN, 3.5 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [288](https://www.nexusmods.com/residentevil5goldedition/mods/288) Rebecca Chambers - Wrestling Diva | recolor, NSFW | "Striker Shotgun" skin | 556 "Weapon Skins" (OPTIONAL, 16.4 MB) |
| [178](https://www.nexusmods.com/residentevil5goldedition/mods/178) Jail Breaker - Black with Green and Silver | recolor | black with green and silver | 348 "Jail Breaker - Black with Green and Silver" (MAIN, 0.9 MB) |

### AK-74 (`ak74`) - uWp1d, item 0x011D

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Chicago Typewriter (RE4's other machine gun) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [16](https://www.nexusmods.com/residentevil5goldedition/mods/16) RE5 GE - PKM - AK74 Replacer | model | PKM (the mounted machine gun of chapter 2-2) | 34 "PKM replacer" (MAIN, 2.8 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | AK-74 RE6 Over Ak-74 | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [401](https://www.nexusmods.com/residentevil5goldedition/mods/401) Project SCARLET - Phase I | tweak | AK-74 shooting animations for Ada (no new model said) | 946 "Project SCARLET - Phase I (Crossbow Version)" (MAIN, 189.8 MB); 964 "Project SCARLET - Phase I (Compound Bow Version)" (MAIN, 192.4 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [1157](https://www.nexusmods.com/residentevil5goldedition/mods/1157) High Roller replaces AK-74 | model | High Roller (RE Revelations) | 2782 "HighRoller" (MAIN, 6.1 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [184](https://www.nexusmods.com/residentevil5goldedition/mods/184) AK-74 - Red and Black | recolor | red and black | 355 "AK-74 - Red and Black" (MAIN, 1.0 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | anti-materiel rifle / "serious" SMG / MP5 / bullpup machine gun (four AK-74 variants) (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |
| [1206](https://www.nexusmods.com/residentevil5goldedition/mods/1206) REVELATIONS LEGENDARY WEAPONS PACK | model, UNVERIFIED | High Roller (guess) | 2842 "REVlegendary" (MAIN, 9.5 MB) |

### H and K PSG-1 (`psg1`) - uWp1c, item 0x011C

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Semi-Auto Rifle (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Stingray Over PSG Rifle | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [953](https://www.nexusmods.com/residentevil5goldedition/mods/953) RE4R Stingray | model | RE4 Remake Stingray | 2260 "Stingray" (MAIN, 10.8 MB) |
| [51](https://www.nexusmods.com/residentevil5goldedition/mods/51) Anti-Materiel Rifle | model | Anti-Materiel Rifle (RE6, Piers) | 86 "Anti-Materiel Rifle" (MAIN, 3.6 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [180](https://www.nexusmods.com/residentevil5goldedition/mods/180) PSG-1 - White with Black and Purple | recolor | white with black and purple | 351 "PSG-1 - White with Black and Purple" (MAIN, 1.1 MB) |

### Dragunov SVD (`dragunov`) - uWp20, item 0x0120

| Mod | Kind | Look | File |
|---|---|---|---|
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | FOrtnite Storm Scout Sniper Over Dragunov | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [320](https://www.nexusmods.com/residentevil5goldedition/mods/320) MOD Weapon IMI desert Eagle and AWP Costume | model | AWP sniper rifle | 618 "AWP Csotume" (MAIN, 12.4 MB) |
| [571](https://www.nexusmods.com/residentevil5goldedition/mods/571) Project Super Medic Casual New Weapons And Sounds | model | new weapon (not named) | 1245 "Super Medic Pack" (MAIN, 50.8 MB) |
| [1129](https://www.nexusmods.com/residentevil5goldedition/mods/1129) RE9 Automatic Rifle | model | RE9 automatic rifle | 2678 "RE9 Automatic Rifle" (MAIN, 15.9 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [192](https://www.nexusmods.com/residentevil5goldedition/mods/192) Dragunov SVD - Black with Redish Wood | recolor | black with reddish wood | 363 "Dragunov SVD - Black with Redish Wood" (MAIN, 1.1 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | rifle-pistol ("RemplaceDragonovavecPistoletdeFusil") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### Gatling Gun (`gatling`) - uWp15, item 0x0115

| Mod | Kind | Look | File |
|---|---|---|---|
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [325](https://www.nexusmods.com/residentevil5goldedition/mods/325) Samurai Edge Costume and Gatling Gun RE2 Remake | model | RE2 Remake gatling gun | 635 "Gatling Gun RE2 Remake" (MAIN, 7.3 MB) |
| [535](https://www.nexusmods.com/residentevil5goldedition/mods/535) The Terminator Gatling Gun | model | Terminator gatling (minigun) | 1195 "Gatling gun" (MAIN, 1.5 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [198](https://www.nexusmods.com/residentevil5goldedition/mods/198) Gatling Gun - No Box and Black with Red Skull paint | recolor | black with a red skull, no box | 368 "Gatling Gun - No Box and Black with Red Skull pain" (MAIN, 1.0 MB) |
| [236](https://www.nexusmods.com/residentevil5goldedition/mods/236) RESKIN PACK FOR CHRIS HM AND GATLING | recolor | 7 metallic colours (bronze, black, blue, camo, grey, red, white), one per costume folder | 454 "Reskin pack de Chris HM y Gatling" (MAIN, 61.4 MB) |
| [850](https://www.nexusmods.com/residentevil5goldedition/mods/850) Gatling Gun No Box and Faster Running and Walking | tweak | no ammo box (+ faster movement) | 2083 "Gatling Gun No Box and Faster Running and Walking" (MAIN, 4.1 MB) |

### Longbow (`longbow`) - uWp0f, item 0x010F

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | an RE4 VR look for the bow (not said) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [112](https://www.nexusmods.com/residentevil5goldedition/mods/112) Jack Krauser Reimagined | model | Krauser's bow | 467 "Jack Krauser Reimagined" (MAIN, 633.2 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | The last of us Bow Over SHeva´s LOngbow | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [401](https://www.nexusmods.com/residentevil5goldedition/mods/401) Project SCARLET - Phase I | model | Ada's RE6 crossbow (Crossbow Version) or a compound bow (Longbow Version) | 946 "Project SCARLET - Phase I (Crossbow Version)" (MAIN, 189.8 MB); 964 "Project SCARLET - Phase I (Compound Bow Version)" (MAIN, 192.4 MB) |
| [980](https://www.nexusmods.com/residentevil5goldedition/mods/980) PSE Stinger ATK | model | PSE Stinger ATK compound bow (black, red or camo) | 2317 "PSE Stinger ATK Black" (MAIN, 27.8 MB); 2318 "PSE Stinger ATK Red" (MAIN, 30.6 MB); 2319 "PSE Stinger ATK Camo" (MAIN, 31.2 MB) |
| [760](https://www.nexusmods.com/residentevil5goldedition/mods/760) SLINGSHOT | model | slingshot | 2355 "SLINGSHOT 2.0" (MAIN, 44.3 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [68](https://www.nexusmods.com/residentevil5goldedition/mods/68) Sheva Tribal - Warrior of Light | recolor | golden "Warrior of Light" bow reskin | 110 "Bow reskin" (MAIN, 2.0 MB) |
| [353](https://www.nexusmods.com/residentevil5goldedition/mods/353) U.B.C.S Sheva | unclear | not said (ships with the costume) | 740 "U.B.C.S Sheva" (MAIN, 43.5 MB) |

### M93R (`m93r`) - uWp1e, item 0x011E

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | probably the Matilda (both burst pistols; mod 916 credits this pack's M93R model) (guess) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [916](https://www.nexusmods.com/residentevil5goldedition/mods/916) M93R Full Auto and faster running | model | RE4 VR M93R model (mod 196's), full auto | 2211 "M93R Full Auto and faster running" (MAIN, 8.8 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |

### Stun Rod (`stun_rod`) - uWp22, item 0x0122

| Mod | Kind | Look | File |
|---|---|---|---|
| [234](https://www.nexusmods.com/residentevil5goldedition/mods/234) Halo Pack - Master Chief Suit - Energy Sword - Assault Rifle | model | Energy Sword (Halo) | 450 "Energy Sword" (OPTIONAL, 3.8 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [813](https://www.nexusmods.com/residentevil5goldedition/mods/813) tomahawk | model | tomahawk (over the stun rod) | 1988 "tomahawk stunrod" (OPTIONAL, 1.0 MB) |
| [1038](https://www.nexusmods.com/residentevil5goldedition/mods/1038) Zack fair | model | Buster Sword (over the stun rod) | 2439 "Bustersword Over Stunrod" (OPTIONAL, 7.3 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Stungun | 2715 "Re1 Stungun" (MAIN, 1.3 MB) |
| [1150](https://www.nexusmods.com/residentevil5goldedition/mods/1150) Photon Blade replaces Stun Rod | model | Photon Blade (Blackout: Revival) | 2783 "PhotonBlade (Alt SFX)" (OPTIONAL, 5.7 MB); 2784 "PhotonBladeV2" (MAIN, 5.7 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |

### Grenade Launcher (`grenade_launcher`) - uWp0c, uWp25, uWp26, uWp27, uWp39, uWp3a, uWp3b, item 0x0125

A run of the mod loads uWp25 (0x0125, explosive rounds); uWp0c is the 0x010C record's archive; each round type has its own archive (26 acid, 27 nitrogen, 39 flame, 3a flash, 3b electric), all with the same wp0c model. The [..] in the Look column lists the archives a mod covers.

| Mod | Kind | Look | File |
|---|---|---|---|
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | [25 26 27 3a 3b] BEAR Commander Over Grenade Launcher ( Explosive ); P.R.L Re4 OVer Grenade Launcher MULTI REPLACEMENT Rounds / P.R.L Re4 For Re5 MULTI REPLACEMENT / Grenade Launcher Explosive; P.R.L Re4 OVer Grenade Launcher MULTI REPLACEMENT Rounds / P.R.L Re4 For Re5 MULTI REPLACEMENT / Grenade Launcher Acid; P.R.L Re4 OVer Grenade Launcher MULTI REPLACEMENT Rounds / P.R.L Re4 For Re5 MULTI REPLACEMENT / Grenade Launcher Nitrogen; Fortnite Shotgun WaterGun oVer GRenade Launcher ( Flash ); P.R.L Re4 OVer Grenade Launcher MULTI REPLACEMENT Rounds / P.R.L Re4 For Re5 MULTI REPLACEMENT / Grenade Launcher Flash; P.R.L Re4 OVer Grenade Launcher MULTI REPLACEMENT Rounds / P.R.L Re4 For Re5 MULTI REPLACEMENT / Grenade Launcher Eletric; RE Remake Grenade Launcher RBG ( ELetric ) | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | [0c 25 26 27 39 3a 3b] a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [552](https://www.nexusmods.com/residentevil5goldedition/mods/552) RE2 Classic Claire Redfield And Weapons Plus VOice | model | [0c 25] RE3 Remake grenade launcher | 1215 "RE2 CLaire Classic More Weapons and voice" (MAIN, 41.2 MB) |
| [562](https://www.nexusmods.com/residentevil5goldedition/mods/562) PRL Re4 | model | [25 26 27 3a 3b] P.R.L. 412 (RE4) | 1225 "PRL RE4 OG" (MAIN, 5.0 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | [25 26 27 3a 3b] Re0 Grenade Launcher | 2687 "Re0 Grenade Launcher" (MAIN, 5.8 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | [25 26 27 3a 3b] Re1 Grenade Launcher | 2728 "Re1 Grenade Launcher" (MAIN, 5.7 MB) |
| [556](https://www.nexusmods.com/residentevil5goldedition/mods/556) GM 79 Grenade Launcher Nam Era Love | model | [26] M79 grenade launcher (acid rounds only) | 1220 "Grenade Launcher" (MAIN, 3.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | [0c 25 26 27 39 3a 3b] HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | [0c 25 26 27 39 3a 3b] 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [387](https://www.nexusmods.com/residentevil5goldedition/mods/387) Excella the Experimenter | recolor | [0c 25] flame and acid rounds retexture | 799 "Excella the Experimenter" (MAIN, 30.5 MB) |
| [182](https://www.nexusmods.com/residentevil5goldedition/mods/182) Grenade Launcher - Gold and Black | recolor | [0c 25 26 27 39 3a 3b] gold and black | 353 "grenade launcher - gold and black" (MAIN, 7.0 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | [0c] L.T.D. rocket launcher ("RemplaceLancegrenadeavecLanceroquetteLTD") (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

### Rocket Launcher (`rocket_launcher`) - uWp0d, item 0x010D

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR rocket launcher (mod 739 reuses it) | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | RE4 Remake Rocket Launcher OVer Rocket | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack | model | a verdugo7/izacky model (not named on the page) | 1868 "Cond3mned and verdugo7 Gun Pack" (MAIN, 52.1 MB) |
| [739](https://www.nexusmods.com/residentevil5goldedition/mods/739) Instant Fire Rockets | model | RE4 VR rocket launcher (instant fire, faster run) | 1734 "Instant Fire Rockets" (MAIN, 6.2 MB) |
| [173](https://www.nexusmods.com/residentevil5goldedition/mods/173) Magnum pistol appearance over Rocket launcher | model | a magnum pistol (which magnum is not said) | 333 "Magnum pistol appearance over RL" (MAIN, 1.1 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Rocket Launcher | 2696 "Re0 Rocket Launcher" (MAIN, 1.5 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Rocket Launcher; Re1 Brads Rocket Launcher | 2720 "Re1 Rocket Launcher" (MAIN, 1.7 MB); 2732 "Re1 Brads Rocket Launcher" (MAIN, 1.4 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |
| [186](https://www.nexusmods.com/residentevil5goldedition/mods/186) Rocket Launcher - Gold with Red and Black | recolor | gold with red and black | 357 "Rocket Launcher - Gold with Red and Black" (MAIN, 1.0 MB) |
| [326](https://www.nexusmods.com/residentevil5goldedition/mods/326) Invisible Rocket Launcher | tweak | invisible | 639 "Invisible RL v2" (UPDATE, 0.9 MB) |

### Flamethrower (`flamethrower`) - uWp21, item 0x0121

| Mod | Kind | Look | File |
|---|---|---|---|
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Flamethrower | 2729 "Re1 Flamethrower" (MAIN, 1.3 MB) |
| [321](https://www.nexusmods.com/residentevil5goldedition/mods/321) Weapons HD Textures | recolor | HD (upscaled) textures | 1343 "Weapons HD Textures" (MAIN, 216.8 MB) |
| [737](https://www.nexusmods.com/residentevil5goldedition/mods/737) 4K Texture Pack AI-Enhanced | recolor | 4x AI-upscaled textures | 1727 "Part 1" (MAIN, 13124.3 MB) |

## Other player units (not guns in weapons.json)

The texture packs 321 and 737 cover all of these too and are left out below.

### Barry's Samurai Edge

**uWp12** (0x0112): Barry's Samurai Edge (item 0x0112, whose item text is only "dummy wp12"; its own model wp12 on the M92F's motions). Barry's by mod 537's file "Colt To Barry's Samurai Edge" and mod 105 (Wesker's and Barry's Samurai Edge). Not in weapons.json: the mod's samurai_edge is 0x0129 / uWp29 (Wesker's)

| Mod | Kind | Look | File |
|---|---|---|---|
| [537](https://www.nexusmods.com/residentevil5goldedition/mods/537) Billy Coen And Weapons | model | Billy's Colt (over Barry's Samurai Edge) | 1200 "Colt" (OPTIONAL, 7.6 MB) |

### Knives

**uWp01** (0x0101): Knife 0x0101 (Chris-skeleton motions; mod.cpp: every character's knife)

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR knife | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [112](https://www.nexusmods.com/residentevil5goldedition/mods/112) Jack Krauser Reimagined | model | Krauser's knife | 467 "Jack Krauser Reimagined" (MAIN, 633.2 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [781](https://www.nexusmods.com/residentevil5goldedition/mods/781) Pyramid Head Homecoming for Chris BSAA | model | Pyramid Head's Great Knife (assumed) | 1888 "Chris BSAA - Pyramid Head Homecoming" (MAIN, 24.4 MB) |
| [813](https://www.nexusmods.com/residentevil5goldedition/mods/813) tomahawk | model | tomahawk | 1987 "tomahawk" (MAIN, 0.7 MB) |
| [1038](https://www.nexusmods.com/residentevil5goldedition/mods/1038) Zack fair | model | Buster Sword (over Chris's knife) | 2437 "Bustersword Over Chris Knife" (OPTIONAL, 7.0 MB) |
| [1100](https://www.nexusmods.com/residentevil5goldedition/mods/1100) CS2 - knives for Chris and Sheva | model | CS2 karambit or butterfly knife | 2596 "Karambit Knife For Chris And Sheva" (MAIN, 17.9 MB); 2597 "Butterfly Knife For Chris And Sheva" (MAIN, 25.2 MB); 2598 "Karambit Knife For Chris Only" (MAIN, 14.1 MB); +1 more |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Knife (Chris) | 2689 "Re0 Knife (Chris)" (MAIN, 1.1 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Chris Knife | 2731 "Re1 Chris Knife" (MAIN, 1.0 MB) |

**uWp0e** (0x010E): Knife 0x010E (Sheva's kukri; Sheva-skeleton motions; mod.cpp: Excella's)

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR knife | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [112](https://www.nexusmods.com/residentevil5goldedition/mods/112) Jack Krauser Reimagined | model | Krauser's knife | 467 "Jack Krauser Reimagined" (MAIN, 633.2 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [354](https://www.nexusmods.com/residentevil5goldedition/mods/354) Sheva's Deadly Teddy Bear | model | teddy bear | 741 "Sheva's Deadly Teddy Bear" (MAIN, 3.0 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [724](https://www.nexusmods.com/residentevil5goldedition/mods/724) HOT DOGGER KNIFE | model | Hot Dogger (Fortnite) | 1689 "HOT DOGGER" (MAIN, 2.7 MB) |
| [1100](https://www.nexusmods.com/residentevil5goldedition/mods/1100) CS2 - knives for Chris and Sheva | model | CS2 karambit or butterfly knife | 2596 "Karambit Knife For Chris And Sheva" (MAIN, 17.9 MB); 2597 "Butterfly Knife For Chris And Sheva" (MAIN, 25.2 MB); 2600 "Karambit Knife For Sheva Only" (MAIN, 4.4 MB); +1 more |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Knife (Sheva) | 2690 "Re0 Knife (Sheva)" (MAIN, 1.0 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Jill Knife Over Shevas; Re1 Dagger | 2724 "Re1 Jill Knife Over Shevas" (MAIN, 0.9 MB); 2730 "Re1 Dagger" (MAIN, 1.0 MB) |

**uWp14** (0x0114): Knife, dummy item 0x0114 (the wp24 model, knife motions): mods 555 and 1053 call it Rebecca's / the Reunion knife

| Mod | Kind | Look | File |
|---|---|---|---|
| [1053](https://www.nexusmods.com/residentevil5goldedition/mods/1053) DILDO REPLACE KNIFE | model, NSFW | a dildo (NSFW) | 2461 "DILDO REPLACE KNIFE" (MAIN, 4.1 MB) |
| [555](https://www.nexusmods.com/residentevil5goldedition/mods/555) Super Dragon Katana and New Animation | model | Super Dragon katana | 1219 "Super Dragon Katana New Animation" (MAIN, 12.2 MB) |

**uWp24** (0x0124): Knife 0x0124 (mod.cpp: "the others'"): mods 572, 724 and 1137 call it Jill's (and Rebecca's) knife

| Mod | Kind | Look | File |
|---|---|---|---|
| [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds | model | Krauser´s Knife From RE4 Remake To JIll and Rebecca´s Knife | 1247 "Super Weapon Pack" (MAIN, 103.6 MB) |
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1861 "custom weapons PACK" (MAIN, 331.9 MB); 1864 "separated weapons" (MAIN, 351.7 MB) |
| [724](https://www.nexusmods.com/residentevil5goldedition/mods/724) HOT DOGGER KNIFE | model | Hot Dogger (Fortnite) | 1689 "HOT DOGGER" (MAIN, 2.7 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Jill Knife Over Jills | 2725 "Re1 Jill Knife Over Jills" (MAIN, 0.9 MB) |

### Grenades and the proximity bomb

**uWp06** (0x0106): Hand grenade 0x0106

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR hand grenade | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Grenades (RE5 Colours); Re1 Grenades (RE1 Colours) | 2726 "Re1 Grenades (RE5 Colours)" (MAIN, 4.6 MB); 2727 "Re1 Grenades (RE1 Colours)" (MAIN, 4.6 MB) |
| [862](https://www.nexusmods.com/residentevil5goldedition/mods/862) T417Z Ultimate Wesker Pack - Wesker's Inventory | recolor | virus grenade (green) | 2106 "Virus Grenades - GREEN" (MAIN, 1.0 MB) |

**uWp07** (0x0107): Incendiary grenade 0x0107

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR incendiary grenade | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [1130](https://www.nexusmods.com/residentevil5goldedition/mods/1130) RE0 Weapon Pack | model | Re0 Molotov Cocktail | 2695 "Re0 Molotov Cocktail" (MAIN, 0.7 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Grenades (RE5 Colours); Re1 Grenades (RE1 Colours) | 2726 "Re1 Grenades (RE5 Colours)" (MAIN, 4.6 MB); 2727 "Re1 Grenades (RE1 Colours)" (MAIN, 4.6 MB) |
| [862](https://www.nexusmods.com/residentevil5goldedition/mods/862) T417Z Ultimate Wesker Pack - Wesker's Inventory | recolor | virus grenade (red) | 2108 "Virus Grenades - RED" (MAIN, 1.1 MB) |

**uWp08** (0x0108): Flash grenade 0x0108

| Mod | Kind | Look | File |
|---|---|---|---|
| [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack | model | RE4 VR flash grenade | 366 "RE4 VR Weapons Project" (MAIN, 98.6 MB) |
| [821](https://www.nexusmods.com/residentevil5goldedition/mods/821) REQUIEM COLLECTION | model | RE9 Requiem look (which per gun is not said) | 2039 "REQUIEM COLLECTION" (MAIN, 193.4 MB) |
| [1137](https://www.nexusmods.com/residentevil5goldedition/mods/1137) re1hd weapon pack | model | Re1 Grenades (RE5 Colours); Re1 Grenades (RE1 Colours) | 2726 "Re1 Grenades (RE5 Colours)" (MAIN, 4.6 MB); 2727 "Re1 Grenades (RE1 Colours)" (MAIN, 4.6 MB) |
| [862](https://www.nexusmods.com/residentevil5goldedition/mods/862) T417Z Ultimate Wesker Pack - Wesker's Inventory | recolor | virus grenade (blue) | 2107 "Virus Grenades - BLUE" (MAIN, 1.0 MB) |
| [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack | model, UNVERIFIED, NSFW | jewel flash grenade (guess) | 92 "RE5--ArmesMutants" (MAIN, 153.1 MB) |

**uWp0a** (0x010A): Proximity bomb 0x010A

| Mod | Kind | Look | File |
|---|---|---|---|
| [575](https://www.nexusmods.com/residentevil5goldedition/mods/575) Krausers Explosive Spiders Re4 | model | Krauser's explosive spider (RE4) | 1265 "Explosive Spiders" (MAIN, 0.8 MB) |
| [862](https://www.nexusmods.com/residentevil5goldedition/mods/862) T417Z Ultimate Wesker Pack - Wesker's Inventory | recolor | drone proximity mine | 2109 "Drone Proximity Mine" (MAIN, 0.7 MB) |

### The bow's arrow, the L.T.D. and other player items

**uWp45** (0x0145): the longbow's arrow (longbow textures)

| Mod | Kind | Look | File |
|---|---|---|---|
| [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio | model | a Nutelcio pack look (the page does not say which look each gun gets) | 1864 "separated weapons" (MAIN, 351.7 MB) |
| [980](https://www.nexusmods.com/residentevil5goldedition/mods/980) PSE Stinger ATK | model | its arrow | 2317 "PSE Stinger ATK Black" (MAIN, 27.8 MB); 2318 "PSE Stinger ATK Red" (MAIN, 30.6 MB); 2319 "PSE Stinger ATK Camo" (MAIN, 31.2 MB) |
| [760](https://www.nexusmods.com/residentevil5goldedition/mods/760) SLINGSHOT | model | its shot | 2355 "SLINGSHOT 2.0" (MAIN, 44.3 MB) |

**uWp34** (0x0134): L.T.D. 0x0134 (the satellite laser designator)

| Mod | Kind | Look | File |
|---|---|---|---|
| [387](https://www.nexusmods.com/residentevil5goldedition/mods/387) Excella the Experimenter | recolor | L.T.D. retexture | 799 "Excella the Experimenter" (MAIN, 30.5 MB) |

### Enemy weapons

Enemy units (uWp50 and up) by unit; none is a player gun.

| Unit | What | Mods |
|---|---|---|
| uWp58 | enemy weapon: the Executioner's giant axe | [631](https://www.nexusmods.com/residentevil5goldedition/mods/631) ROTTEN MAJINIS PACK (model); [553](https://www.nexusmods.com/residentevil5goldedition/mods/553) DBD - William Birkin Mutaded (model); [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp5b | enemy weapon: the Chainsaw Majini's chainsaw | [631](https://www.nexusmods.com/residentevil5goldedition/mods/631) ROTTEN MAJINIS PACK (model); [709](https://www.nexusmods.com/residentevil5goldedition/mods/709) RE4 VR Doutor Salvador (model) |
| uWp5d | enemy weapon: the Gatling Majini's gun (on the player Gatling model wp15) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp5f | enemy weapon "Spear" (hit effect wp_blds) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp60 | enemy weapon "Shield" (hit effect wp_shot) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp62 | enemy weapon "Bow" (hit effect wp_hand) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp64 | enemy weapon: Morning star (uEm24, the big Majini: mods 879, 1013, 1099 put their bosses over it) | [879](https://www.nexusmods.com/residentevil5goldedition/mods/879) USTANAK ENEMY (model); [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor); [1013](https://www.nexusmods.com/residentevil5goldedition/mods/1013) VERDUGO - DEFINITIVE EDITION (tweak); [1099](https://www.nexusmods.com/residentevil5goldedition/mods/1099) Garrador RE4 (tweak) |
| uWp6f | enemy weapon "Spear" (hit effect wp_blds) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp74 | enemy weapon "Bomb" (hit effect wp_firl) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp77 | enemy weapon: a big blade (uEm26, an Executioner kind) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp7b | enemy weapon: a big blade (uEm27) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |
| uWp80 | enemy weapon (dummy item) (hit effect wp_firs) | [628](https://www.nexusmods.com/residentevil5goldedition/mods/628) BRUTAL ENEMIES PACK (recolor) |

## The eight named guns: plausible looks

**Red9** (base M92F, uWp02): 12 model looks on its base + 1 unverified (see the M92F section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: one of its RE4 VR handguns (M92F slot most likely) may be the Red9

**Broken Butterfly** (base S and W M29, uWp0b): 7 model looks on its base (see the S and W M29 section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: its M29 (uWp0b) is most likely the Broken Butterfly
- [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds: exact: "RE4 Remake Broken Butterfly Over 29Revolver" (uWp0b, the M29: the named gun's own base)
- [834](https://www.nexusmods.com/residentevil5goldedition/mods/834) Walking Dead style revolver firing - one handed shooting for magnum revolvers: guess: the RE4 VR revolver over the M29, as in mod 196

**Striker** (base Jail Breaker, uWp17): 5 model looks on its base (see the Jail Breaker section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: its Jail Breaker (uWp17) is most likely the Striker
- [288](https://www.nexusmods.com/residentevil5goldedition/mods/288) Rebecca Chambers - Wrestling Diva: its Jail Breaker skin is called the "Striker Shotgun" (a texture on the stock Jail Breaker, an Armsel Striker style gun)
- [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds: no: "BEAR COMMANDER OVER STRIKER" (uWp17) is on the Striker's base
- [561](https://www.nexusmods.com/residentevil5goldedition/mods/561) New Weapons Special: the author calls the Jail Breaker "Striker"; the new shotgun is not named

**Killer7** (base Lightning Hawk, uWp1a): 6 model looks on its base + 1 unverified (see the Lightning Hawk section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: its L. Hawk (uWp1a) is most likely the Killer7
- [320](https://www.nexusmods.com/residentevil5goldedition/mods/320) MOD Weapon IMI desert Eagle and AWP Costume: no: a Desert Eagle on the Killer7's base (the L. Hawk is RE5's Desert Eagle)
- [1123](https://www.nexusmods.com/residentevil5goldedition/mods/1123) L.Hawk Gold Engraved: no: a gold engraved Desert Eagle (L. Hawk) texture

**Blacktail** (base H&K P8, uWp10): 7 model looks on its base + 1 unverified (see the H&K P8 section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: one of its RE4 VR handguns (P8 slot?) may be the Blacktail

**Chicago Typewriter** (base H&K MP5, uWp13): 7 model looks on its base + 1 unverified (see the H&K MP5 section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: the Chicago Typewriter, if in the pack, is likely on the AK-74 (uWp1d) or VZ61 (uWp03), not the MP5
- [288](https://www.nexusmods.com/residentevil5goldedition/mods/288) Rebecca Chambers - Wrestling Diva: no: an MP5 texture skin on the Chicago Typewriter's base
- [770](https://www.nexusmods.com/residentevil5goldedition/mods/770) CUSTOM WEAPONS PACK by Nutelcio: possible: the pack credits a "TOMMY GUN" but not its slot (VZ61, MP5, SIG 556 or AK-74)
- [772](https://www.nexusmods.com/residentevil5goldedition/mods/772) Cond3mned and verdugo7 Gun Pack: exact name: a Chicago Typewriter, but over the SIG 556 (uWp09), not the MP5

**Longshot** (base H and K PSG-1, uWp1c): 4 model looks on its base (see the H and K PSG-1 section).

- [196](https://www.nexusmods.com/residentevil5goldedition/mods/196) RE4 VR Weapon Pack: guess: its PSG-1 (uWp1c) is likely RE4's Semi-Auto Rifle
- [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds: no: "RE4 Remake Stingray Over PSG Rifle" (uWp1c) is on the Longshot's base
- [627](https://www.nexusmods.com/residentevil5goldedition/mods/627) Gears of War pack: exact name: Gears of War's Longshot, but it replaces the S75 (uWp05), not the PSG-1
- [953](https://www.nexusmods.com/residentevil5goldedition/mods/953) RE4R Stingray: no: RE4 Remake's Stingray on the Longshot's base
- [51](https://www.nexusmods.com/residentevil5goldedition/mods/51) Anti-Materiel Rifle: a big sniper rifle on the Longshot's own base (PSG-1); not the Longshot

**Thunderclap** (base Grenade Launcher, uWp0c, uWp25, uWp26, uWp27, uWp39, uWp3a, uWp3b): 7 model looks on its base + 1 unverified (see the Grenade Launcher section).

- [572](https://www.nexusmods.com/residentevil5goldedition/mods/572) Super Weapon Pack And Sounds: no named match; launcher looks: Bear Commander (explosive), P.R.L. 412 (all rounds), RE Remake launcher (electric), a Fortnite water gun (flash)
- [182](https://www.nexusmods.com/residentevil5goldedition/mods/182) Grenade Launcher - Gold and Black: no named match; a gold-and-black launcher, the only recolor of all seven launcher archives
- [552](https://www.nexusmods.com/residentevil5goldedition/mods/552) RE2 Classic Claire Redfield And Weapons Plus VOice: no named match; an RE3 Remake grenade launcher on the explosive-rounds archive a run loads
- [562](https://www.nexusmods.com/residentevil5goldedition/mods/562) PRL Re4: no named match; RE4's P.R.L. 412 light cannon over five round types (not the flame rounds, uWp39)

## Magnums and revolvers

**S and W M29** (uWp0b): 196 RE4 VR Weapon Pack; 572 Super Weapon Pack And Sounds; 770 CUSTOM WEAPONS PACK by Nutelcio; 314 C9 Revolver and Combat Shotgun SHO; 537 Billy Coen And Weapons; 834 Walking Dead style revolver firing - one handed shooting for magnum revolvers; 1130 RE0 Weapon Pack; 321 Weapons HD Textures [recolor]; 737 4K Texture Pack AI-Enhanced [recolor]; 197 SW M29 - Black and Gold [recolor].

**S and W M500** (uWp1b): 196 RE4 VR Weapon Pack; 572 Super Weapon Pack And Sounds; 770 CUSTOM WEAPONS PACK by Nutelcio; 821 REQUIEM COLLECTION; 914 Barry's Silver Serpent Model; 834 Walking Dead style revolver firing - one handed shooting for magnum revolvers; 1030 RE9 - Requiem; 1137 re1hd weapon pack; 1160 Pale Rider replaces SW M500; 321 Weapons HD Textures [recolor]; 737 4K Texture Pack AI-Enhanced [recolor]; 185 SW M500 - Silver with Crosslet pattern [recolor]; 1132 M500 Gold Engraved [recolor]; 1206 REVELATIONS LEGENDARY WEAPONS PACK (unverified); 798 MAGNUM Nitrogen gas effect [tweak] (unverified).

**Lightning Hawk** (uWp1a): 196 RE4 VR Weapon Pack; 572 Super Weapon Pack And Sounds; 770 CUSTOM WEAPONS PACK by Nutelcio; 320 MOD Weapon IMI desert Eagle and AWP Costume; 1130 RE0 Weapon Pack; 1137 re1hd weapon pack; 321 Weapons HD Textures [recolor]; 737 4K Texture Pack AI-Enhanced [recolor]; 183 L. Hawk - Silver with Blue and Black [recolor]; 1123 L.Hawk Gold Engraved [recolor]; 55 RE5--Mutant Weapons Pack (unverified).

Magnum looks on other guns: 565 (S&W Model 500 revolver over the VZ61, uWp03); 173 (a magnum pistol over the rocket launcher, uWp0d); 798 (nitrogen gas shot effect for the M500, unverified).

## Unverified (kept, units from their pages)

- [55](https://www.nexusmods.com/residentevil5goldedition/mods/55) RE5--Mutant Weapons Pack: UNVERIFIED: Its one file holds 17 nested .rar archives (French names), whose contents Nexus does not list. Its units and looks are read from those .rar names (one .rar is a Sheva costume; the mod is flagged NSFW). Guessed: uWp10 H&K P8 (H&K SMG (from "HKPistoletchangeaHKSMG")), uWp13 H&K MP5 (Tron-style SMG ("HKSMG-change-a-SMGTRON")), uWp08 Flash grenade 0x0108 (jewel flash grenade), uWp09 SIG 556 (Dragunov ("REmplace556avecDragonov")), uWp04 Ithaca M37 (pistol ("REmplaceIthicaFusilaPompeAvecpistolet")), uWp1d AK-74 (anti-materiel rifle / "serious" SMG / MP5 / bullpup machine gun (four AK-74 variants)), uWp20 Dragunov SVD (rifle-pistol ("RemplaceDragonovavecPistoletdeFusil")), uWp1a Lightning Hawk (SMG ("RemplaceLHawkavecSMG")), uWp0c Grenade Launcher (L.T.D. rocket launcher ("RemplaceLancegrenadeavecLanceroquetteLTD")), uWp11 SIG P226 (Skorpion SMG or a "powerful rifle" (two P226 variants)).
- [798](https://www.nexusmods.com/residentevil5goldedition/mods/798) MAGNUM Nitrogen gas effect: UNVERIFIED: Its one file is a single 15.9 MB entry named "Rev" with no extension (likely a nested archive), so the contents are unknown; mod 770 ships the same effect on a uWp1b. Its gun and look are read from its page. Guessed: uWp1b S and W M500 (nitrogen gas shot effect).
- [1204](https://www.nexusmods.com/residentevil5goldedition/mods/1204) Drake replaces Hydra: UNVERIFIED: Nexus lists no file contents for it. Its gun and look are read from its page. Guessed: uWp19 Hydra (Drake (RE Revelations)).
- [1165](https://www.nexusmods.com/residentevil5goldedition/mods/1165) Muramasa replaces S75: UNVERIFIED: Nexus lists no file contents for it (uploaded 21 Oct 2026; no mod since then has contents indexed). Its gun and look are read from its page. Guessed: uWp05 S75 (Muramasa (RE Revelations)).
- [1206](https://www.nexusmods.com/residentevil5goldedition/mods/1206) REVELATIONS LEGENDARY WEAPONS PACK: UNVERIFIED: Nexus lists no file contents for it. Its gun and look are read from its page. Guessed: uWp05 S75 (Muramasa), uWp1d AK-74 (High Roller), uWp19 Hydra (Drake), uWp1b S and W M500 (Pale Rider).
- [1235](https://www.nexusmods.com/residentevil5goldedition/mods/1235) Samurai Edge over M92F: UNVERIFIED: Nexus lists no file contents for it; the direction (which model over which) is read from the title. Its gun and look are read from its page. Guessed: uWp02 M92F (Samurai Edge).

## Dropped

### No uWp archive at all

- [15](https://www.nexusmods.com/residentevil5goldedition/mods/15) REalistic Weapon Names Mod 5: UI text only: renames the weapons (Msg2Resource archives)
- [76](https://www.nexusmods.com/residentevil5goldedition/mods/76) Gold Edition Character Fixes: character fixes: costume, motion and voice archives (305 archives, none a weapon)
- [86](https://www.nexusmods.com/residentevil5goldedition/mods/86) Wesker Boss Pack Origin: Wesker boss pack: costume, effect and object archives plus loose files (13 archives, none a weapon)
- [105](https://www.nexusmods.com/residentevil5goldedition/mods/105) Two Samurai Edge from Mercenary and PX4: a stage archive (s115) that puts Wesker's and Barry's Samurai Edge and Jill's Px4 in the weapon case; no new look
- [113](https://www.nexusmods.com/residentevil5goldedition/mods/113) Modified Firepower Weapons: a stage archive (s118) with stronger guns placed in it
- [144](https://www.nexusmods.com/residentevil5goldedition/mods/144) La pistola de Excella Gionne: text only (Msg2Resource): names Excella's pistol
- [148](https://www.nexusmods.com/residentevil5goldedition/mods/148) Chris Western Gunslinger: Chris Safari costume only
- [223](https://www.nexusmods.com/residentevil5goldedition/mods/223) Leon RE4 Definitive Edition: Leon costumes and cutscene heads only (123 archives)
- [260](https://www.nexusmods.com/residentevil5goldedition/mods/260) Leon Mexican Roughrider: Leon over Josh costume only
- [261](https://www.nexusmods.com/residentevil5goldedition/mods/261) Barry the Godfather: Barry costume only
- [327](https://www.nexusmods.com/residentevil5goldedition/mods/327) Enemies HD Textures: enemy HD textures: enemy archives only (149, no weapon archive)
- [330](https://www.nexusmods.com/residentevil5goldedition/mods/330) RE 5 New Stages The Mercenaries Versus by GaBrIeL6065_Br: stages and UI only (238 archives)
- [374](https://www.nexusmods.com/residentevil5goldedition/mods/374) Mafia Leon over Josh: Leon Mafia over Josh: costume, cutscene and UI only (84 archives)
- [390](https://www.nexusmods.com/residentevil5goldedition/mods/390) Umbrella Agent: Jill costume plus dual-wield trainer settings
- [395](https://www.nexusmods.com/residentevil5goldedition/mods/395) Juliet lollipop chainsaw: Juliet costume only (no chainsaw archive)
- [399](https://www.nexusmods.com/residentevil5goldedition/mods/399) Luis Sera over Sheva Fairytale and Business: Luis costume, cutscene and UI archives only (the weapon animations it mentions are not in a weapon archive)
- [419](https://www.nexusmods.com/residentevil5goldedition/mods/419) RESKIN PARA SHEVA BSAA WARRIOR BY HATER20: Sheva BSAA reskin only
- [461](https://www.nexusmods.com/residentevil5goldedition/mods/461) BOSS REVENGE: Mercenaries stages only
- [480](https://www.nexusmods.com/residentevil5goldedition/mods/480) Leon Mafia Reimagined - Barry replaced by Leon: Leon Mafia over Barry: costume and cutscene only (59 archives)
- [500](https://www.nexusmods.com/residentevil5goldedition/mods/500) Ashley in a Bikini replaces Chris Warrior: Ashley costume and cutscene heads only
- [501](https://www.nexusmods.com/residentevil5goldedition/mods/501) Resident Evil 5 - Gold Edition_Full_Ultimate_Fusion_Mods_Remake_3.2: Chris costume archives; the rest is behind external links
- [511](https://www.nexusmods.com/residentevil5goldedition/mods/511) Girls of Resident Evil Ammo Pack: ammo box items (uIt) and UI only
- [543](https://www.nexusmods.com/residentevil5goldedition/mods/543) Re8 Chris Redfield Tactical Uniform: Chris Warrior costume only
- [548](https://www.nexusmods.com/residentevil5goldedition/mods/548) Ashley Krauser: Ashley costume only; the "Krauser's Bow" in its summary is not in its files
- [551](https://www.nexusmods.com/residentevil5goldedition/mods/551) RE4 Enemie Garrador: Garrador enemy (uEm27) only
- [574](https://www.nexusmods.com/residentevil5goldedition/mods/574) Nikita Created For Kill: Rebecca costume only
- [577](https://www.nexusmods.com/residentevil5goldedition/mods/577) NEMESIS RE3 REMAKE: Nemesis enemy (uEm23) only; the gatling is not in its files
- [633](https://www.nexusmods.com/residentevil5goldedition/mods/633) Bawkbasoup Ammo Pack: ammo box items (uIt) and UI only
- [639](https://www.nexusmods.com/residentevil5goldedition/mods/639) Mercenaries ReCreated Revived - Merc ReCreated: Mercenaries stages only (112 archives)
- [663](https://www.nexusmods.com/residentevil5goldedition/mods/663) Jill the Warrior Boss: Jill and Excella costumes only
- [698](https://www.nexusmods.com/residentevil5goldedition/mods/698) Ashley RE4 Definitive Edition - Ashley over Sheva pack: Ashley over Sheva costumes only (282 archives; v5 removed its custom weapon animations)
- [717](https://www.nexusmods.com/residentevil5goldedition/mods/717) Leon RE4 Definitive Edition Reimagined - Leon over Chris pack: Leon over Chris costumes only (181 archives)
- [721](https://www.nexusmods.com/residentevil5goldedition/mods/721) Resident Evil 5 DLCS HD Textures: DLC stage textures (s701-s706) only
- [722](https://www.nexusmods.com/residentevil5goldedition/mods/722) Re5 Silent Hill In Africa: overhaul stages and UI only (206 archives)
- [746](https://www.nexusmods.com/residentevil5goldedition/mods/746) Wesker Weapons Crash Fix: loose (unpacked) files for wp10 and wp29 (H&K P8, Samurai Edge) that fix a missing-file crash for Wesker; no archive, no new look
- [762](https://www.nexusmods.com/residentevil5goldedition/mods/762) Scary Cherries Ammo Pack: ammo box items (uIt) and UI only
- [763](https://www.nexusmods.com/residentevil5goldedition/mods/763) Chris operation wesker RE6 FACE: Chris costume only
- [825](https://www.nexusmods.com/residentevil5goldedition/mods/825) Resident Evil 5 PS2 Aesthetic And 4x3 Overhaul: graphics settings, button prompts, videos; no game archive
- [971](https://www.nexusmods.com/residentevil5goldedition/mods/971) LEON MAFIA - REIMAGINED: Leon Mafia over Chris S.T.A.R.S. costume only
- [992](https://www.nexusmods.com/residentevil5goldedition/mods/992) HK416 to Jill: Jill costume and cutscene events only (no gun despite the name: HK416 is a Girls' Frontline character)
- [1002](https://www.nexusmods.com/residentevil5goldedition/mods/1002) LISA TREVOR: Executioner enemies (uEm26, uEm27) only
- [1048](https://www.nexusmods.com/residentevil5goldedition/mods/1048) Cloud Strife: Chris Safari costume only (the Buster Sword over the knife is in mod 1038)
- [1078](https://www.nexusmods.com/residentevil5goldedition/mods/1078) Re5 Revisioned: overhaul stages and a patch only
- [1080](https://www.nexusmods.com/residentevil5goldedition/mods/1080) Nemesis - Operation Raccoon City: Gatling Majini enemy (uEm23) only
- [1139](https://www.nexusmods.com/residentevil5goldedition/mods/1139) Ada Wong EX Outfit Pack: Ada costumes only
- [1155](https://www.nexusmods.com/residentevil5goldedition/mods/1155) RE5 Clean HUD and Text: HUD and text only
- [1169](https://www.nexusmods.com/residentevil5goldedition/mods/1169) Resident Evil 5 infinite Bombs and DLC Weapons in Main Story: unverified, per its description a stage archive (s115.arc) adding infinite DLC weapons; Nexus lists no contents
- [1174](https://www.nexusmods.com/residentevil5goldedition/mods/1174) Resident Evil 5 infinite Bombs and DLC Weapons in Main Story (Re-Upload): unverified, a re-upload of 1169: a stage archive (s115.arc); Nexus lists no contents
- [1175](https://www.nexusmods.com/residentevil5goldedition/mods/1175) Desperate Escape Weapons with Infinite Ammo: unverified, per its description a stage archive (s702.arc) with infinite-ammo weapons; Nexus lists no contents
- [1272](https://www.nexusmods.com/residentevil5goldedition/mods/1272) The Punisher Chris: unverified, a costume (summary: "Replaces BSAA Outfit With The Punisher's Outfit"), no gun mentioned; Nexus lists no contents

### uWp archives but no look change

- [403](https://www.nexusmods.com/residentevil5goldedition/mods/403) Hydra shotgun one handed for Females: one-handed Hydra firing animations for female characters (description: "That's it")
- [581](https://www.nexusmods.com/residentevil5goldedition/mods/581) Male Longbow Animations (Early Concept): male animations for the stock longbow; its model only adjusted to fit male rigs ("early proof-of-concept")
- [679](https://www.nexusmods.com/residentevil5goldedition/mods/679) Resident Evil 5 Reimagined: an overhaul: only its old/archived files carry weapon archives: a near-stock-size Hydra (uWp19, no look described; an old file mentions "rapid fire weapons") and the rotten enemy reskins of mod 631 (uWp58, uWp5b)
- [753](https://www.nexusmods.com/residentevil5goldedition/mods/753) Ithaca M37 shotgun with one handed shooting and instant reloads and faster running: Ithaca one-handed firing, instant reloads, faster running (animations)
- [761](https://www.nexusmods.com/residentevil5goldedition/mods/761) RE4 Style Knives instant knife equip and bigger hitbox for knives: instant knife equip and bigger hitboxes on the stock knives (uWp01, 0e, 14, 23, 24)
- [802](https://www.nexusmods.com/residentevil5goldedition/mods/802) Stun Rod increased hitbox faster run quicker attack: Stun Rod hitbox, running and attack animations
- [830](https://www.nexusmods.com/residentevil5goldedition/mods/830) Grenade Radius Test: a hand grenade .hit radius test (uWp06)
- [841](https://www.nexusmods.com/residentevil5goldedition/mods/841) Rocket Explosion Radius Test: a rocket explosion .hit radius test (uWp44, the rocket)
- [915](https://www.nexusmods.com/residentevil5goldedition/mods/915) AK-74 with Rapid Fire and Quicker Reloads and Faster Running: AK-74 rapid fire and reload animations (motion indexes edited)
- [924](https://www.nexusmods.com/residentevil5goldedition/mods/924) Grenade Launcher with Faster Running: grenade launcher faster running animation (all seven launcher archives)
- [969](https://www.nexusmods.com/residentevil5goldedition/mods/969) One-Handed Weapons And Instant Equip: one-handed weapon animations for Chris and instant equip (20 guns, by class: handguns, rifles, shotguns, magnums, heavy, SMGs)
- [1142](https://www.nexusmods.com/residentevil5goldedition/mods/1142) ENHANCED MOVEMENT - BIG RE5 ENHANCE: movement while aiming (animations); only its first, old file carried weapon archives (52, every unit); later versions are a DLL
- [1148](https://www.nexusmods.com/residentevil5goldedition/mods/1148) ENHANCED MOVEMENT Alter - HD-compatible no green filter: movement while aiming and aim fixes (animations) across 52 weapon archives
- [1167](https://www.nexusmods.com/residentevil5goldedition/mods/1167) One-Handed Weapon Pack: unverified, summary: one-handed stance for Chris's magnum and handgun (animations); Nexus lists no contents

Also left out before fetching: 98 plain non-weapon keyword hits (character reskins, trainers, saves, stage and DLL mods), listed in excluded_by_summary.json.
