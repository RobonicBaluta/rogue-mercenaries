#pragma once

// Project Bingo (RE4 Enemies) beside Rogue Mercenaries (desk project-bingo-re4-enemies, the user's answers of 2026-12-15,
// install "one": its download goes in RogueMercenaries\mods\Enemies\Project Bingo as it comes, ROGUE starts it from there, and
// MOD SETTINGS says RUNNING or the one thing to do). Cixon64's mod (Nexus 1326; V2 "Build 177" and V3, read statically) is
// plugins\re4_enemies.dll and its archives in mods\re4 enemies beside that plugins folder. Its page asks for the MT Framework
// Extender to load it; the DLL is an ordinary plugin (KERNEL32, msvcrt, USER32), so this mod loads it itself.
// It builds every path (its archives, its ini files, its logs) from one call, GetModuleFileNameW(NULL): for a copy in our mods
// folder that import answers with the copy's own folder, so it reads its archives there and nothing is copied into the game.
// Its message box becomes a line here (a box over the full-screen game would look like a hang), and its Ctrl hotkeys (the
// mod maker's own debug keys) are never seen pressed. Nothing of the mod's is changed on disk, and none of it is in our package.
#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "plugin_mods.h"

namespace rmre5::bingoplugin {

inline constexpr std::wstring_view kDll = L"re4_enemies.dll";
inline constexpr std::wstring_view kDropFolder = L"Project Bingo";     // RogueMercenaries\mods\Enemies\Project Bingo
inline constexpr std::wstring_view kArchives = L"mods\\re4 enemies\\";  // beside its plugins folder

/// Its archives, under kArchives; what each is for.
struct Archive {
    const wchar_t* path;
    const char* part;  // rm::bingo's kCult, kSisters, kGiant
};
inline constexpr Archive kArchiveList[] = {
    {L"cultist\\zealot.arc", "cult"},
    {L"cultist\\zealot-weapons.arc", "cult"},
    {L"bellasisters\\Sister_TypeA.arc", "sisters"},
    {L"bellasisters\\Sister_TypeB.arc", "sisters"},
    {L"bellasisters\\Redchainsaw.arc", "sisters"},
    {L"gigante\\uEm45.arc", "giant"},
};

/// Its path buffer is MAX_PATH long: a copy's folder with its longest file must fit.
inline constexpr std::size_t kLongestFile = 70;
inline bool RootFits(std::wstring_view root) { return root.size() + 1 + kLongestFile < MAX_PATH; }

/// The copies there are, the one to use first: the game's plugins folder (installed its own page's way), a folder in plugins\
/// as it comes, then mods\Enemies\Project Bingo (its download unpacked there, up to three folders down).
std::vector<std::wstring> Find(const std::wstring& gameDir);

/// Starts the first copy found that starts. From DllMain, after the other plugins (one that is loaded already only gets its
/// message box and hotkeys taken): the thread it makes cannot run before DllMain returns, so its imports are ours by then.
void Load(const std::wstring& gameDir);

/// What the last Load did.
struct State {
    HMODULE module = nullptr;
    std::wstring path;        // the DLL that runs
    std::wstring root;        // the folder its archives are read under (no slash at the end)
    bool fromMods = false;    // a copy of our mods folder: its own path answered for it
    bool found = false;       // a copy was there
    bool tooLong = false;     // it was there, in a folder whose name is too long for it
    DWORD error = 0;          // LoadLibrary's (or the exception's code) when it did not start
    bool imports = false;     // its message box (and for a copy of ours its path) are ours
    bool observer = false;    // its exception observer is not told of this mod's own guarded reads
};
const State& Now();

/// The exported helpers this mod uses; null when a version does not have them.
using SetSpawnProfileFn = int(__cdecl*)(int);
using ActorProfileFn = int(__cdecl*)(void*);
SetSpawnProfileFn SetSpawnProfile();
ActorProfileFn ActorProfile();

/// Its archives missing under `root`, for `part` (empty: for any).
std::vector<std::wstring> MissingArchives(const std::wstring& root, std::string_view part);

/// What its message box would have said ("" nothing yet).
std::string Complaint();

/// For MOD SETTINGS.
struct Facts {
    bool running = false;
    bool supported = true;       // its class lookup and helpers are where this mod knows them (checked once the game runs)
    bool giantSupported = true;  // ... and it is a version whose Giant this mod knows (bingo_versions.h)
    bool foundAtStart = false;
    bool foundNow = false;
    bool tooLong = false;
    unsigned long startError = 0;
    bool archivesMissing = false;
    bool loaderOnly = false;     // only the MT Framework Extender was put there
    bool unpacking = false;
    std::string unpackProblem;
    bool lowMemory = false;      // an arena went without it this session: not enough of the game's 2 GB left
    bool largeAddress = false;   // the 4GB patch is on
    std::string complaint;       // its own words about a file it could not read
};
pluginmods::Status Judge(const Facts& f);

/// Whether a fault at this address is this module's own (the mod's guarded reads: no crash).
bool OurFault(const void* at);

// For the test (rm_plugin_host_test): the address a module imports `name` from `dll` through; null when it does not.
void** ImportSlot(HMODULE module, const char* dll, const char* name);

}  // namespace rmre5::bingoplugin
