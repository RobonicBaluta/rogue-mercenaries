# A "ROGUE: RUN" row on the in-match pause screen (uIdPause00)

Static research, 2026-12-09, Steam build 11465250 (dump `build\dump\re5dx9_mem.exe`, Ghidra headless). Every fact below is
**verified-static** and names the function or data it was read from; what needs a run is listed at the end.

## Answer in short

Feasible without new code paths in the game. Recommended: **append a fifth row whose page id is 4** (the campaign-only
END CO-OP PLAY page, never in a Mercenaries row table) from the existing `uIdPause00::move` hook, relabel messages 1842/1843
(`0x732`/`0x733`) to "ROGUE: RUN" and its help line while a run's pause is open, and catch "page became 4" right after
the original move and turn it into page 1 (RESUME), so the game closes the screen by itself. One small extra hook,
`0x00A2D7F0` (the pause's mouse-map setter), swaps the mouse map so the mouse sees five rows instead of four plus Back.
Fallback with no new hook: relabel RESTART (page 2) instead (b).

## Objects

`uIdPause00` (`this` of move `0x00A308C0`):

| Offset | Meaning | Source |
|---|---|---|
| `+0x14` u8 | state: 0 closed (waits for the pause button), 1 open | move `0x00A308C0` |
| `+0x3C` u8 | open (the draw `0x00A306E0` returns while 0) | open `0x00A2F4B0`, close `0x00A2DDE0`, draw `0x00A306E0` |
| `+0x44` i32 | number of active player panels (**not** the row table) | open `0x00A2F4B0` |
| `+0x48 + seat*0x68` | four player panels (seat 0..3) | open `0x00A2F4B0` (`memset(this+0x48, 0, 0x1A0)`), builder `0x00A2DED0` |
| `+0x1F6` u8 | per-pad bit mask; when non-zero, decide on pages 1..4 and 7 is refused | main page `0x00A2E0F0` (code `0x00A2E2B4`) |

A panel (`P = this + 0x48 + seat*0x68`):

| Offset | Meaning | Source |
|---|---|---|
| `+0x00` u8 | active (builder writes 1) | `0x00A2DED0`, dispatch `0x00A302D0` |
| `+0x01` u8 | close request: when set after the panel's page ran, `0x00A302D0` returns 1 and move closes the screen (`0x00A2DDE0`, state 0) | `0x00A302D0`, move `0x00A308C0` |
| `+0x02` u8 | "decided" (the chosen row blinks; step 2 then switches page) | `0x00A2E0F0` |
| `+0x04` u8 | panel finished: dispatch skips it | `0x00A302D0` |
| `+0x08` i32 | seat; `+0x0C` pad (game work `+0x490 + seat*4`) | `0x00A2DED0` |
| `+0x14` / `+0x18` u32 | pressed / repeat buttons, rewritten each frame (`0x009E3420` / `0x009E3480`) | `0x00A302D0` |
| `+0x1C`..`+0x30` | viewport, size; `+0x2C` half height, `+0x30` row size | `0x00A2DED0`, `0x00A302D0` |
| `+0x34` i32 | **page** (0 = main list) | `0x00A2DED0`, `0x00A2E0F0`, `0x00A302D0` |
| `+0x38` i32 | previous page (set when the main page switches) | `0x00A2E0F0` |
| `+0x3C` i32 | **cursor** (row index, 0 at open) | `0x00A2DED0`, `0x00A2E0F0` |
| `+0x40` i32 | **row count** | `0x00A2DED0` (only writer, `0x00A2DFC7`..`0x00A2E0BB`) |
| `+0x44` i32[5] | **rows**: the page each row opens; room for 5 (`+0x44`..`+0x57`) | `0x00A2DED0` memcpy, `0x00A2E0F0` |
| `+0x58` u8 | step of the current page; `+0x59` sub-step; `+0x5C` f32 timer; `+0x60` yes/no result | page functions |
| `+0x64` ptr | sub-screen object of OPTIONS / CONTROLLER / KEYBOARD pages | `0x00A2D5B0`, `0x00A2D660`, `0x00A2D740` |

No code in the pause screen (`0x00A2CE00`..`0x00A30960`, full disassembly searched) reads or writes panel `+0x54` other
than as row 4 (`[ESI + EAX*4 + 0x44]`), so with four rows the fifth slot is free.

## 1. How the row list is built

- move `0x00A308C0`, state 0: `0x00A2D0C0` (pause button) then `0x00A2F4B0` (open) then state 1. The open clears the
  panels and calls the builder `0x00A2DED0(seat)` for every local seat (`0x00C42B90`). Callers: the builder only from
  `0x00A2F4B0`; `0x00A2F4B0` from move and from END CO-OP's page `0x00A2FBA0`.
- The builder picks a static table and a count, `memcpy(P+0x44, table, count*4)`, sets cursor `+0x3C` = 0, page `+0x34` =
  0, active = 1 (`0x00A2E0A7`..`0x00A2E0E1`). Tables (writable `.data`, section `0x010CA000`..`0x012B3000`, flags
  `0xC0000040`):

| Table | Rows (pages) | Count | When (game work = `[[0x012340A4]+0x1042C]`, mode `+0x58`) |
|---|---|---|---|
| `0x0112C224` | 1 RESUME, 2 RESTART, 5 OPTIONS, 3 QUIT | 4 | Mercenaries (mode 2/5) offline seat 0; Mercenaries online host (`+0x56C` set, `+0x574 == +0x578`); campaign offline own seat |
| `0x0112C234` / `0x0112C244` | 1, 6 CONTROLLER SETTINGS, 8 KEYBOARD/MOUSE, 9 EXIT SPLIT-SCREEN | 4 | Mercenaries offline seat != 0 (split screen); campaign other seat |
| `0x0112C254` | 1, 2, 5, 4 END CO-OP PLAY, 3 | 5 | campaign (mode 0/3/4) online host only |
| `0x0112C268` | 1, 5, 3 | 3 | online guest (Mercenaries too) |
| `0x0112C274` | 1, 5 | 2 | modes other than 0/2/3/4/5 |
| `0x0112C27C` | 1, 0xD PAD TYPE, 3 | 3 | app `+0x10434 & 2` (overrides all) |

So in every Mercenaries case the panel has at most 4 rows and page 4 never appears. Rogue runs are Mercenaries matches
(the mod never writes the game mode; `re5_layout.h` `kGameMode`).

## 2. How a row's text is produced and drawn

- Draw: slot 9 `0x00A306E0` → page 0 → `0x00A2EED0`. For each row: label message = `u16 [0x0112C2A4 + page*2]`
  (code `0x00A2F0E6`: `movzx ebp, word [eax*2 + 0x0112C2A4]`), drawn by `0x00A2D8B0` → `0x007DE3F0` (a message-id text,
  centred, cursor row full size, others 86 %). Page 0xD instead draws an ASCII string from `[0x0112C29C + padType*4]`
  ("PAD TYPE: STANDARD"/"SHOOTER", `0x00FA8254`/`0x00FA8268`) through `0x00A2DB30` → `0x007DDB90`.
- Help line under the list = label + 1, except page 0xD → 1358 (`0x54E`) and page 2 in modes 2/5 → 1869 (`0x74D`)
  (`0x00A2EED0`). Title = label[0] = 1862 "MENU". Vertical layout from the count: first row y = (height − (count+3)·rowSize)/2,
  so five rows are laid out like the campaign host's five (`0x00A2EED0`).
- Label table `0x0112C2A4` (u16 × 10, pages 0..9): `0746 0729 072B 0737 0732 0730 073C 073E 08A4 073E`. Texts from
  `etc\message\mes_system_e` (MsgResource_e.arc, decoded): 0 MENU, 1 RESUME (help "Resume game."), 2 RESTART, 3 QUIT,
  4 END CO-OP PLAY (help 1843 "End the current co-op session."), 5 OPTIONS, 6 CONTROLLER SETTINGS, 7 and 9 EXIT
  SPLIT-SCREEN, 8 KEYBOARD/MOUSE SETTINGS. Spanish matches (CONTINUAR, REINICIAR, OPCIONES, SALIR, FINALIZAR JUEGO
  COOPERATIVO). Entry 10 onward is other data (`0x010BB030`...), so a page id above 9 has no valid label.
- Rows are not sub-objects: only pages 5, 6, 8 create sub-screens (`0x00A23C40`, `0x00A240D0`, `0x00A258C0`, at panel
  `+0x64`). (The engine map's "rows drawn by sub-objects" is not right.)
- Message 1842/1843 (`0x732`/`0x733`) are used only by this table: no other `mes_system` table or immediate found (the
  `0x732` immediates at `0x0073DAB2`/`0x0073DBCB` are a struct offset; `push 0x732; push 7` at `0x00C1CB2A` is file 7).
- Glyphs: the Latin font has a colon, code `0x20`, width 35 (`mes_system_e` 390 "BSAA Coins:", 1028 "Last Save Data:";
  same in Spanish). The engine map's "no `:` glyph" is wrong; `native_menu.cpp` `GlyphFor` lacks the mapping.

So a row's text can be changed either by redirecting the message pointer cell `[rMessage+0x60] + id*4` (as
`native_menu.cpp` does) or by writing the u16 label table cell (writable data).

## 3. Cursor and decide on the main page (`0x00A2E0F0`, thiscall(pause, panel), ret 4; only caller `0x00A302D0`)

- Step 0: timer = 0.25 s (`0x010BCA6C`), step 1.
- Step 1: sets the mouse map (`0x00A2D7F0(map, 0)`: offline/Mercenaries 0x5A, online guest 0xE6, campaign host 0xE1,
  mode 1 0x58); after the timer, decide = `P+0x14 & [[0x01249C40]+0x5B4]` or mouse click on areas 0..count−1
  (`0x007B5750`). Then `page = rows[cursor]` (`0x00A2E29F`); refused (sound `0x009E4AC0`) for pages 1..4 and 7 when
  pause `+0x1F6` ≠ 0, page 8 when the seat is not `[[0x01249C40]+0x614]` (by its use, the keyboard's seat), page 9
  when mode ≠ 0 (so EXIT SPLIT-SCREEN is always refused in Mercenaries). Otherwise a sound by page (jump table
  `0x00A2E494`/`0x00A2E4A8`: 1 → `0x009E4A90`, 2 and 3 → `0x009E4AC0`, 13 → `0x009E4AA0`, all others including **4** →
  `0x009E4A70` decide), step 2, `P+0x02` = 1, timer 0.25 s. Cancel (`[pad+0x5B8] | 8`, or mouse Back) → step 2 with
  `P+0x02` = 0. Navigation: `0x009E35D0(pressed, repeat, cursor, count)` (wraps), mouse hover `0x007B5870(cur, count)`.
- Step 2 (`0x00A2E369`): when the timer ends: decided → `P+0x38 = P+0x34; P+0x34 = rows[cursor]; step 0` (page 0xD
  toggles the pad type instead); not decided → step 0x5A → next frame `P+0x01 = 1` (close, same as cancel).
- Dispatch `0x00A302D0` runs the new page on the **next** move: 1 → `P+0x01 = 1` (RESUME closes), 2/3 `0x00A2F660`,
  4 `0x00A2FBA0` (END CO-OP: yes → `0x00791130(2,0)`), 5 `0x00A2D5B0`, 6 `0x00A2D660`, 7 `0x00A2E770`, 8 `0x00A2D740`,
  9 `0x00A2EC50`, 10 `0x00A2E4C0`, 11 `0x00A2D710`, 12 `0x00A2EA10`; any other page does nothing (and the draw draws
  nothing for it).

A hook sees "row N chosen" as: after `0x00A2E0F0` (or after the whole move), `P+0x34` changed from 0 to `rows[N]`
(with `P+0x38` = 0); one frame earlier, `P+0x58` = 2 and `P+0x02` = 1 with `P+0x3C` = N.

## Mouse maps (`id\jpn\menu`, type `sId::rIdMapList`, in CoreResource.arc / Core2Resource.arc)

`0x00A2D7F0` → sId (`[0x011B20C4]`) `0x007B4370(map, pad)`; hit tests need sId's loaded map (`+0x60`) to equal the
requested one (`+0x48`) (`0x007B5240`, `0x007B5750`, `0x007B5870`). Parsed from the XFS file (233 maps):

| Map | Name | Areas |
|---|---|---|
| 0x5A | ID_MAP_PAUSE_TOP | rows 0..3 (x 487..806, y 269..415), area 4 = Back (1044,618)-(1184,648) |
| 0xE1 | ID_MAP_PAUSE_TOP_HOST | rows 0..4 (y 252..432), area 5 = Back |
| 0xE6 | ID_MAP_PAUSE_TOP_GUEST | rows 0..2, area 3 = Back |
| 0x58 | ID_MAP_PAUSE_TOP_GUEST_VERSUS | rows 0..1, area 2 = Back |

With five rows on map 0x5A, area 4 (Back) would be taken as row 4: hovering Back moves the cursor to it and clicking Back
would choose it. 0x5A and 0xE6 are passed only by the main page (other pages pass 0x5B, 0xE2, 3), and in Mercenaries the
main page never passes 0xE1 (`0x00715B00` = "mode 0/3/4"). So "5 rows → 0xE1, 4 rows on a guest → 0x5A" matches the
vanilla pairing exactly.

## 4. Ways to get a "ROGUE: RUN" choice

### (a) Append a row with page 4 — recommended

All in `PauseMoveDetour` (`match_ui.cpp`), after `g_origMove`, while a Rogue run is on:

1. Append: for each panel with `P+0x00` set, `P+0x34 == 0`, `1 <= P+0x40 <= 4` and no row equal to 4:
   `rows[count] = 4; P+0x40 = count + 1`. Idempotent each frame; the open frame already ran the builder and the main
   page's step 0 inside the same move, so the first drawn frame shows five rows. Only `0x00A2DED0` writes the count.
2. Label: lend `mes_system` 1842 (`0x732`) = "ROGUE: RUN" and 1843 (`0x733`) = its help line (pointer cells, restore on
   close, as `native_menu.cpp` ApplyTexts/RestoreTexts). Needs `':'` → glyph `0x20` in `GlyphFor`.
3. Choice: for each panel, if `P+0x34 == 4` → the player chose ROGUE: RUN: write `P+0x34 = 1` (RESUME). The next move's
   dispatch sets `P+0x01`, `0x00A302D0` returns 1, move closes the screen (`0x00A2DDE0`, state 0). Open the card when
   state is 0 again (the detour already keeps the pause shut while a mod screen is open). Page 4's own code
   (`0x00A2FBA0`, END CO-OP) never runs: it would only run on the following move.
4. Mouse: hook `0x00A2D7F0` (ECX ignored and overwritten, two stack args `(map, pad)`, `ret 8`): when rows were appended,
   map 0x5A → 0xE1 and 0xE6 → 0x5A, then call the original. Not in RE5 Photo Mode's checked list
   (`research/photo_mode_signatures.txt`).

Behaviour: decide plays the normal decide sound (page 4 → `0x009E4A70`), the row blinks 0.25 s, the screen closes like
RESUME. Refused like RESUME/QUIT while pause `+0x1F6` is set. Works for every Mercenaries table (4 → 5 rows, the online
guest's 3 → 4), each seat can get it or not.

Why page 4: pages 0..9 are the only ones with labels; 1, 2, 3, 5 are in the Mercenaries tables; 6, 8, 9 in the split
seat's; 7's label (1854) is shared with page 9; 0xD's decide toggles the pad type at once, its label is the ASCII
pointer table and its help 1358 is also pushed by another screen (`0x00A59F8D`). Page 4 is campaign-online-only.

### (b) Relabel RESTART (page 2) — no new hook

Lend 1835 (`0x72B`, "RESTART") and 1869 (`0x74D`, its Mercenaries help, chosen by the draw for mode 2/5) instead; after
the move, `P+0x34 == 2` (from page 0) → `P+0x34 = 1`. No count or mouse change (map 0x5A fits four rows). Costs:
RESTART is gone during runs (today it suspends the run and returns to the title, `mod.cpp` WatchArenaMatch, the same end
as QUIT); decide plays `0x009E4AC0` (QUIT's sound); only panels whose table has page 2 get it (solo seat 0 and the
online host; not the online guest or the split seat). The draw's page-2 help rule means 0x72C is not the help to lend.

### (c) Not feasible statically

Not the case: both (a) and (b) use only the game's own paths.

## Signatures (leading bytes, no rel32 call targets)

| Name | VA | Bytes |
|---|---|---|
| pause_move (exists) | `0x00A308C0` | `A1 A4 40 23 01 F7 80 34 04 01 00 00 05 00 00 56 8B F1 75 67` |
| pause_mouse_map (new hook) | `0x00A2D7F0` | `8B 44 24 04 8B 0D C4 20 1B 01 56 8B 74 24 0C 56 50 E8` |
| pause_row_decide (check: `+0x3C`, `+0x44`, page-4 refusal, `+0x1F6`) | `0x00A2E29F` | `8B 46 3C 8B 44 86 44 85 C0 7E 13 83 F8 04 7E 05 83 F8 07 75 09 80 BF F6 01 00 00 00` |
| pause_row_switch (check: step 2 sets page from the row) | `0x00A2E369` | `80 7E 02 00 74 7F 8B 56 3C 8D 44 96 44 C6 46 02 00 83 38 0D 74 15 8B 4E 34 89 4E 38 8B 10` |
| pause_row_label (check: the label table) | `0x00A2F0E1` | `83 F8 0D 74 36 0F B7 2C 45 A4 C2 12 01` |
| pause_label_table (data) | `0x0112C2A4` | `46 07 29 07 2B 07 37 07 32 07 30 07 3C 07 3E 07 A4 08 3E 07` |
| pause_rows_merc (data) | `0x0112C224` | `01 00 00 00 02 00 00 00 05 00 00 00 03 00 00 00` |
| main page (only if hooked instead) | `0x00A2E0F0` | `56 8B 74 24 08 8A 46 58 57 8B F9 0F B6 C8 83 F9 5A 0F 87` |
| row builder (only if hooked instead) | `0x00A2DED0` | `56 57 8B 7C 24 0C 8B C7 6B C0 68 8D 74 08 48 89 7E 08 8B 15 A4 40 23 01` |

Main page map pushes: `0x00A2E14B` `6A 5A`, `0x00A2E187` `6A 58`, `0x00A2E16A` `68 E1 00 00 00`, `0x00A2E18B` `68 E6 00 00 00`.

## Needs a runtime check

- That the draw (`0x00A306E0`) never runs between the move that set page 4 and the detour's rewrite (they look sequential;
  at worst page 4's "Are you sure?" `0x00A2FED0` shows for one frame).
- Map 0xE1's rectangles line up with the appended fifth row at the PC's resolutions (vanilla pairs them only in campaign
  online host), and sId loads the swapped map (`+0x60` follows `+0x48`).
- That the lent 1842/1843 are not shown anywhere else during a run (no other static user was found).
- Online Duo: whether the guest (3 → 4 rows) should get the row; the online pause does not stop the game (`+0x3D`).
- What app `+0x10434 & 2` is (the PAD TYPE table); appending still works there.
