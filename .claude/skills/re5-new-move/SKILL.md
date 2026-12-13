---
name: re5-new-move
description: Give a Rogue Mercenaries character a new move - a motion played from code (borrowed from another character's or a boss's motion list), its button, its hit and the enemy's reaction, its preload, the hold that keeps the game from cancelling it, the partner's copy online and Photo Mode's rule. Use for every skill or move card (character skills, Wesker's moves, a pose at the stage clear) before writing the code.
---

# Giving a character a move

Midnight Wesker's moves are the worked example (`wesker_moves.h`, `mod.cpp` `BossSteps` / `StartBossMove` /
`StepBossMove`); Jill's dual SMGs and Krauser's arm sweep borrow the same way. Read `research/re5-engine-map.md`
"Motions" (lists, slots, ids, layers, the motion call, the player hold) and use re5-reverse-engineering before touching
a game function. HUNK's Neck Snap is a melee execute, not a played motion.

## 1. Pick the motion (look before picking)

- A motion lives in a motion list (`rMotionList`) of some archive; its id is `slot << 8 | index`. Find candidates with
  `scripts/motion_sheet.py` (stick-figure sheets; `desk/guides/motion-sheet.md`) and the named lists:
  `research/motion-lists.md` (Wilsonso's thread: each number with its id and frames; Wesker, Chris, Jill, the boss Wesker,
  the boss Jill, the Executioner, some guns) and `desk/guides/lmt-lists-hitboxes.md`. A list's number n is its n-th
  used slot, not 0x09 + n past the first gap. Never pick by guess (the Uroboros "weird dash" was one: research/re5-modding-tools.md).
- Show the user the move before building it when the look is the question: a clip on the real model
  (`python scripts/move_clip.py CHARACTER SLOT [--list ARC@LIST]`, desk guide move-clips; a borrowed motion's clip
  also prints its fit), or a stick sheet to compare many slots at once.

## 2. The pieces

| Piece | Where | The rule |
|---|---|---|
| The archive loaded | `UpdatePreloads()` (`mod.cpp`), `BossArchiveForRun()`; `resources::SetRunExtras` | Loaded with the stage, behind its loading screen. Never on demand: a missing file crashes the game ("Failed open file"). Add the archive when the run's character or skin can use the move, and when the online partner plays it |
| The list on the player | `engine::LoadedMotionList(path)` (looks up only, returns a held reference: release it), `engine::BindMotionList(unit, list)` (the slot already holding it, or the highest free slot; -1 none free) | Bind at the move's start; check the slot still holds the same list each tick |
| The fit | `engine::CheckMotion`, `kBossMotionMinFit = 0.95f` in `StartBossMove` | At least 95% of the motion's body tracks (bone ids under 64) must reach a joint of the player's model, or the move is refused (a borrowed motion on the wrong skeleton tears the model). Only a step that changes the model, or uses that model's own list, skips it |
| Playing it | `engine::PlayMotion(unit, slot, index, blend, speed)` (layer 0, play once), `kBossMotionBlend = 10` | Needs `engine::Caps().motions`; returns false without the motion or on a fault (which turns the capability off for the session) |
| The hold | `engine::StartAction(local, kPlActHold, "cPlAction_pl_act_test")` after `EnsureHoldStartClearsDone`; `ClearActionDone`; `EndBossMove` | The player's own action would end the motion at once; the hold keeps the player in an action with no motion of its own. Retry it briefly (0.05 s steps, 0.4 s), stop after 8 s at most, and always end back to relax (or wait) |
| Steps and the hit | `BossStep` (index, speed, list, arm motion, form change, `lands` share, effects, `until`), `BossStepLands` | The hit fires when the frame passes `lands * frames`; a step ends at `until` |
| The hit on enemies | `StrikeEnemy(enemy, damage, reaction, now)` | Damage through `director::Damage`; a survivor gets a reaction the mod already starts (`kEm10DmgHead` 0x6D, `kEm10DmgFlyoff` 0x73, `kEm10DmgYoroke` 0x7C; `ReactionClass`); only classes with tested reactions get one (`mod.cpp` near `StrikeEnemy`) |
| The button | `settings.h` bindings (special LB+RB, special2 LB+RS, special3 LB+LS, form slots LB+A/X/B/Y), `OwnedFor` / `SetOwnedInputs` (the game doesn't see the combo), `DriveSpecial` -> `PressSpecial` -> `StartSpecial` | A press during the move is kept for its end (`wesker::Kept`) |
| Its recharge | `FormMoveSeconds`, the skill's meter (the skills workshop decides time, kills or both per skill) | |

## 3. Online: the partner's copy

The partner's PC must play the same move on your character, or they see you standing still:
- add it to `wesker::Move` (and `kLastMove`), `BossMoveName` / `MoveOf`, and `online_specials::Move`; map its kind in
  `SpecialsMoveOf` and its log name in `SpecialsMoveName` (`mod.cpp`);
- `StartBossMove` sets the look's move and bumps its serial; the guest sends it in the specials message, the host in the
  heartbeat's look block; `StepPartnerLook` -> `StartPartnerMove` plays it on the partner's unit (its lists bound there,
  so the partner's PC must preload the archive too);
- the hit: a guest's hit goes to the host (`QueueOnlineSpecialHit`), which applies it (`ApplyGuestSpecials`); its
  reaction must be in `OnlineSpecialReaction`'s list.
Then run re5-online-check.

## 4. Photo Mode

RE5 Photo Mode checks 112 game functions' bytes before hooking them, among them the motion resource lookup
(`kFnResourceGet` 0x00448B70) and model set motion (`kFnModelSetMotion` 0x0059E880). Calling them is fine. A new hook on
any function in `research/photo_mode_signatures.txt` goes through `latehooks::Queue` with `Signature::shared`, and
`python -I scripts/photo_mode_overlap.py` must pass (memory: photo-mode-compat).

## 5. Tests and the hand-over

- Pure pieces get Catch2 tests (`tests/test_wesker_moves.cpp`: chains, kept presses, lengths, the look's names, the look
  in the specials message and the heartbeat). A new move adds its name, its wire round trip, and its length.
- The game part can't be unit tested: log the start (`special: ...` with the list, the fit share, the slot), the hit
  (enemies hit, damage, reaction) and the end, and refusals once each (not loaded, fit too low, no free slot).
- The user's checks: press the button, what the character does, what an enemy hit does, the partner's view online.
