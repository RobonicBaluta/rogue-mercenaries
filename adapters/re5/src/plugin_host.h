#pragma once

// The plugin host (2026-11-22, the user: "can we make it that the releases is just one, and it a
// dinput8 that uses the plugin things so people can just add whatever other mod they are using to
// the plugins"). As the game's dinput8.dll, Rogue Mercenaries loads the other RE5 mods the way the
// scene's dinput8.dll loaders do (Wesky's "Resident Evil 5 - Plugin Loader": every DLL in plugins\
// at launch; ASI loaders: the .asi files): another mod's dinput8.dll moved into plugins\ keeps
// working, and when it has DirectInput8Create (an input fix that wraps the devices), the game's
// DirectInput goes through it.

#include <windows.h>

#include <unknwn.h>

#include <string>
#include <vector>

namespace rmre5::plugins {

// One file the host looked at.
struct Entry {
    std::wstring path;
    bool loaded = false;
    bool skipped = false;      // left out on purpose (why)
    DWORD error = 0;           // LoadLibrary's error (or an exception code) when it failed
    bool directInput = false;  // it exports DirectInput8Create (another mod's dinput8.dll)
    bool chained = false;      // the game's DirectInput goes through it (every such plugin, in load order)
    bool loader = false;       // left out: the scene's plugin loader (Enhanced Movement's dinput8.dll is one)
    const char* why = "";
};

// Loads every .dll and then every .asi of <gameDir>\plugins, then of each folder in it (a mod's own
// folder as it comes) its dinput8.dll and its .asi, and the .dll and .asi of its own plugins folder when it
// has one (Enhanced Movement's folder as it comes), then every .asi next to the game, each in name order
// (case-insensitive); any name will do, dinput8.dll too, and a plugin's own DLLs are found next to it. Leaves out this DLL
// itself, copies of Rogue Mercenaries (RogueMercenaries.dll or .asi: the plugin download of earlier versions) and the
// scene's plugin loader under any name (it would load plugins\ again, and it ends the game when one of them fails). Called
// once, from DllMain, only when this DLL is the game's dinput8.dll (the other mods' own load time).
void LoadAll(HMODULE self, const std::wstring& gameDir);
[[nodiscard]] const std::vector<Entry>& Entries();

// Whether the DLL at `path` is the scene's plugin loader (its version info's ProductName, plugin_mods.h kLoaderProduct).
bool IsPluginLoader(const std::wstring& path);

// Enhanced Movement's plugin (RE5EnhancedMovement.dll) where players put it, the one to use first: the game's plugins\,
// a folder in plugins\ as it comes (its plugins\ or itself), RogueMercenaries\mods\Enhanced Movement (up to two folders
// down: its download unpacked there), then a folder at the mods folder's top (one down: a download dropped there).
std::vector<std::wstring> FindEnhancedMovement(const std::wstring& gameDir);

// Enhanced Movement from where players put it when plugins\ itself has none: the first copy FindEnhancedMovement lists,
// unless it runs already. Called from DllMain either way (this DLL as the game's dinput8.dll after LoadAll, or as another
// loader's plugin): the plugin starts at the game's start, as its own loader would start it.
void LoadEnhancedMovement(const std::wstring& gameDir);

using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
// DirectInput8Create through every plugin that has one, in load order: the game's call to the first; a
// call that comes back into this DLL while one runs (it loaded "dinput8.dll" by name and got this one)
// to the next, and after the last to `fallback` (the system's), never round again.
HRESULT DirectInput8Create(CreateFn fallback, HINSTANCE instance, DWORD version, REFIID riid, LPVOID* out, LPUNKNOWN outer);

}  // namespace rmre5::plugins
