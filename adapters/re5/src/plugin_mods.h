#pragma once

// Enhanced Movement beside Rogue Mercenaries (the user, 2026-12-04: "People still have problems with Enhanced Movement,
// how do I make it so people understand easily what to do and that it works so I don't ask them to do something that
// will not solve their issues"). Enhanced Movement (Nutelcio, Nexus 1142; 3.5 read statically, re5-tools) is three parts:
//   - its dinput8.dll, only Wesky's "Resident Evil 5 Plugin Loader" (version info; it loads plugins\*.dll and ends the
//     game when one fails: "Error loading plugin {}. Exiting process.");
//   - the mod, plugins\RE5EnhancedMovement.dll with RE5EnhancedMovement.ini, which it finds beside itself
//     (GetModuleFileNameW, GetPrivateProfileIntW);
//   - 66 motion files, nativePC_MT\pawn\pl\pl00|pl01|pl02\motion\*.lmt, loose files the game itself does not have (its
//     DLL names them: "pawn\pl\pl00\motion\pl00wp00").
// One rule for players: its download goes into RogueMercenaries\mods\Enhanced Movement as it comes, like a skin's. The
// mod unpacks it there, starts the plugin from there when the game starts (plugin_host.cpp), and the game reads the motion
// files from there (a folder redirect, file_redirect.h). Installed the way its own page says works as before. MOD
// SETTINGS says whether it runs, or the one thing that would make it run (Judge), from what is there, never a guess.
#include <cwctype>
#include <string>
#include <string_view>

namespace rmre5::pluginmods {

inline constexpr std::wstring_view kEmDll = L"RE5EnhancedMovement.dll";
inline constexpr std::wstring_view kEmIni = L"RE5EnhancedMovement.ini";
inline constexpr std::wstring_view kEmDropFolder = L"Enhanced Movement";  // RogueMercenaries\mods\Enhanced Movement
// The ProductName of the scene's plugin loader (Enhanced Movement's dinput8.dll, LuBuCake / Sr. Wesky 2021).
inline constexpr std::wstring_view kLoaderProduct = L"Resident Evil 5 Plugin Loader";
// The game's opens of its motion files (relative or full: "...\nativePC_MT\pawn\pl\pl00\motion\pl00wp00.lmt") read from
// a copy's own nativePC_MT\pawn\pl when the file is there (the game's own otherwise).
inline constexpr std::wstring_view kMotionTail = L"pawn\\pl\\";

inline bool SameText(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

inline bool HasText(std::wstring_view text, std::wstring_view part) {
    if (part.empty() || part.size() > text.size()) return part.empty();
    for (std::size_t at = 0; at + part.size() <= text.size(); ++at) {
        if (SameText(text.substr(at, part.size()), part)) return true;
    }
    return false;
}

/// A file's name: what follows the last slash.
inline std::wstring_view FileName(std::wstring_view path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring_view::npos ? path : path.substr(slash + 1);
}

/// The folder a copy of the mod stands in: "<root>\plugins\RE5EnhancedMovement.dll" is <root> (its nativePC_MT beside
/// that plugins folder); a DLL in a folder of another name, that folder. No slash at the end.
inline std::wstring CopyRoot(std::wstring_view dllPath) {
    std::size_t slash = dllPath.find_last_of(L"\\/");
    if (slash == std::wstring_view::npos) return {};
    std::wstring_view folder = dllPath.substr(0, slash);
    slash = folder.find_last_of(L"\\/");
    if (slash != std::wstring_view::npos && SameText(folder.substr(slash + 1), L"plugins")) folder = folder.substr(0, slash);
    return std::wstring(folder);
}

/// Its log (RE5EnhancedMovement.log beside its DLL), written as it starts.
inline constexpr std::wstring_view kEmLog = L"RE5EnhancedMovement.log";

/// What its log says of its hooks: it checks the first bytes of the game functions it needs, then hooks them all, or, when
/// one differs, none ("ERROR: hook install failed; rollback attempted."; the user's Deck, 2026-12-04 10:51: our camera
/// view hook, area_cameras.cpp, had gone on first; shared_hooks.h now keeps it until EM has checked).
enum class EmHooks {
    Unknown,    // nothing yet (still starting, or a version that says it otherwise)
    Installed,  // "Hooks installed successfully."
    Off,        // it left everything out: "hook install failed", "... nothing patched."
};

inline EmHooks EmHookState(std::string_view log) {
    // This start's part: from its last "Waiting for unpacked game code" on, when the file holds more than one start.
    if (const std::size_t at = log.rfind("Waiting for unpacked game code"); at != std::string_view::npos) log = log.substr(at);
    if (log.find("Hooks installed successfully") != std::string_view::npos) return EmHooks::Installed;
    if (log.find("hook install failed") != std::string_view::npos || log.find("nothing patched") != std::string_view::npos) {
        return EmHooks::Off;
    }
    return EmHooks::Unknown;
}

/// What the mod sees of Enhanced Movement.
struct Facts {
    bool running = false;          // its DLL is loaded in the game (from anywhere)
    EmHooks hooks = EmHooks::Unknown;  // what its log says of its hooks this start
    bool foundAtStart = false;     // a copy was where the game's start looks (plugin_host.cpp FindEnhancedMovement)
    bool foundNow = false;         // a copy is there now (a download unpacked since the start)
    unsigned long startError = 0;  // the start's LoadLibrary error for a copy that did not load (0: none)
    bool loaderOnly = false;       // its dinput8.dll (the plugin loader) or its .ini is about, but no copy of the mod itself
    bool unpacking = false;        // a download in mods\Enhanced Movement is being unpacked
    std::string unpackProblem;     // why a download there could not be unpacked, in a player's words ("" none)
    int moves = 0;                 // its motion files the game reads (the game folder's, or a copy's own)
};

/// MOD SETTINGS' line for it: shown only when something of Enhanced Movement is there.
struct Status {
    bool show = false;
    bool problem = false;  // something to do (the main menu's MOD SETTINGS says so too)
    std::string value;     // after "ENHANCED MOVEMENT   "
    std::string help;      // what it means, and the one thing to do
};

inline Status Judge(const Facts& f) {
    Status s;
    s.show = true;
    s.problem = true;
    if (f.running) {
        if (f.hooks == EmHooks::Off) {
            // Loaded, but it turned all its changes off: no step of the player's would help; its log says which function.
            s.value = "TURNED ITSELF OFF";
            s.help = "It started, then turned itself off: another\nmod had changed game code it needs. Send its\n"
                     "RE5EnhancedMovement.log and the adapter.log.";
            return s;
        }
        if (f.moves > 0) {
            s.problem = false;
            s.value = "RUNNING";
            s.help = "Enhanced Movement runs with Rogue Mercenaries.\nIts own page is in the game's OPTIONS menu.";
        } else {
            s.value = "MOVES MISSING";
            s.help = "It runs, but its moves are missing. Put its\nwhole download into mods\\Enhanced Movement.";
        }
        return s;
    }
    if (f.foundNow && !f.foundAtStart) {
        s.value = "RESTART THE GAME";
        s.help = "It is there now. Restart the game to start it.";
        return s;
    }
    if (f.foundAtStart) {
        s.value = "COULD NOT START";
        s.help = f.startError != 0 ? "It did not start (error " + std::to_string(f.startError) +
                                         "). Send the\nadapter.log from the logs folder."
                                   : "It is there but did not start. Send the\nadapter.log from the logs folder.";
        return s;
    }
    if (f.unpacking) {
        s.value = "UNPACKING";
        s.help = "Its download is being unpacked. Then restart\nthe game to start it.";
        return s;
    }
    if (!f.unpackProblem.empty()) {
        s.value = "NOT UNPACKED";
        s.help = "Its download could not be unpacked:\n" + f.unpackProblem +
                 ".\nExtract it into mods\\Enhanced Movement yourself.";
        return s;
    }
    if (f.loaderOnly) {
        s.value = "NOT INSTALLED";
        s.help = "Only part of it is here, not the mod itself. Put\nits whole download into mods\\Enhanced Movement.";
        return s;
    }
    return {};
}

}  // namespace rmre5::pluginmods
