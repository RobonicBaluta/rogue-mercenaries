#pragma once

// Every hook the mod makes on code (the game's, d3d9's, its input DLLs') goes through here: MH_CreateHook, and when MinHook
// refuses the page as not executable, a wait for it and a second try (code_pages.h: another program changing the page's
// protection at that moment). The DllMain-time kernel32 hooks (resource_heap.cpp) and the by-name API hooks
// (MH_CreateHookApiEx) stay MinHook's own: the first may not wait under the loader lock, the second hook pages no mod patches.

#include <MinHook.h>

#include <filesystem>

namespace rmre5 {

/// As MH_CreateHook; a target whose page cannot run code right now is waited for (code_pages.h kWaitMs at most, from the
/// thread that makes the hook) and tried again, and a page of the game's own code that stays so gets execute back where DEP
/// is off for the game. Not for a hook made on the game's thread during play (Bingo's): the wait would hitch the game. Logs
/// each wait. Not from DllMain.
MH_STATUS CreateHookWaiting(LPVOID target, LPVOID detour, LPVOID* original);

/// How many hooks waited for their page this session, and how many of those were made in the end (the start-up summary).
int HooksThatWaited();
int HooksMadeAfterWaiting();

/// A test (`test_hook_pages.txt` in the mod's data folder): the mod plays the other program on a PC that never meets one.
/// From the start-up thread just before the combat and Mercenaries hooks are made, it takes execute off the page of
/// uCharacter::SubHp (put back 60 ms on by a thread of its own: a moment's patch) and off cMercs::UpdateCountdown's (left
/// so: a patch never put back). Only where DEP is off for the game, as on the player's PC (with it on, the game's code on
/// those pages would stop the game). Logs what it did; does nothing without the file.
void TestOtherProgramsPatch(const std::filesystem::path& dataDir);

}  // namespace rmre5
