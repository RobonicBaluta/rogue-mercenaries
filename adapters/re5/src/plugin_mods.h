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
// From 4.0 (2026-11-25; the user's PC, 2026-12-10) its moves are one archive instead, nativePC_MT\Image\Archive\
// RE5EM_Legs.arc beside its plugins folder, which it opens itself at its start and says so in its log ("ASSET248: private
// ARC ready", "... private ARC missing; native animations retained.", "... invalid private ARC; ..."): nothing for the
// game to redirect, and no loose .lmt files, which until then read as MOVES MISSING while it ran with all its moves.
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
inline constexpr std::wstring_view kEmFixDll = L"RE5EnhancedMovement_FpsFix.dll";
inline constexpr std::wstring_view kEmFixDropFolder = L"EM FPS Fix";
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
// EM retries validation for 120 s. Both the shared hooks and the Bingo watch allow it to finish and write its log.
inline constexpr unsigned kEmLimitMs = 125000;

/// What its log says of its hooks: it checks the first bytes of the game functions it needs, then hooks them all, or, when
/// one differs, none ("ERROR: hook install failed; rollback attempted."; the user's Deck, 2026-12-04 10:51: our camera
/// view hook, area_cameras.cpp, had gone on first; shared_hooks.h now keeps it until EM has checked).
enum class EmHooks {
    Unknown,    // no log yet, or a version that says it otherwise
    Pending,    // this start's log explicitly says it is waiting
    Installed,  // "Hooks installed successfully."
    Off,        // it left everything out: "hook install failed", "... nothing patched."
};

inline bool EmFinished(EmHooks state) { return state == EmHooks::Installed || state == EmHooks::Off; }

inline EmHooks EmHookState(std::string_view log) {
    // This start's part: from its last "Waiting for unpacked game code" on, when the file holds more than one start.
    const auto at = log.rfind("Waiting for unpacked game code");
    if (at != std::string_view::npos) log = log.substr(at);
    if (log.find("Hooks installed successfully") != std::string_view::npos) return EmHooks::Installed;
    if (log.find("hook install failed") != std::string_view::npos || log.find("nothing patched") != std::string_view::npos) {
        return EmHooks::Off;
    }
    return at != std::string_view::npos ? EmHooks::Pending : EmHooks::Unknown;
}

/// Its moves archive from 4.0 on: RE5EM_*.arc (RE5EM_Legs.arc in 4.0) in nativePC_MT\Image\Archive beside its plugins.
inline bool IsEmMoveArchive(std::wstring_view name) {
    constexpr std::wstring_view prefix = L"RE5EM_", ext = L".arc";
    return name.size() > prefix.size() + ext.size() && SameText(name.substr(0, prefix.size()), prefix) &&
           SameText(name.substr(name.size() - ext.size()), ext);
}

/// What its log says of that archive (4.0 on; older versions say nothing of it). 4.0 empties its log at each start
/// (CREATE_ALWAYS) and writes this as its first line.
enum class EmArc {
    NoLog,    // no log of this start to read
    Unsaid,   // a log without it: a version before 4.0 (whose moves are loose .lmt files, not an archive)
    Ready,    // "ASSET248: private ARC ready"
    Missing,  // "private ARC missing" or "invalid private ARC": it runs with the game's own animations only
};

inline EmArc EmArcState(std::string_view log) {
    if (log.empty()) return EmArc::NoLog;
    // The last word counts, when the file holds more than one start. Its first line, so within the start of the file.
    const std::size_t ready = log.rfind("private ARC ready");
    std::size_t missing = log.rfind("private ARC missing");
    if (const std::size_t invalid = log.rfind("invalid private ARC");
        invalid != std::string_view::npos && (missing == std::string_view::npos || invalid > missing)) {
        missing = invalid;
    }
    if (ready == std::string_view::npos && missing == std::string_view::npos) return EmArc::Unsaid;
    if (missing == std::string_view::npos) return EmArc::Ready;
    if (ready == std::string_view::npos) return EmArc::Missing;
    return ready > missing ? EmArc::Ready : EmArc::Missing;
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
    bool moveArchive = false;      // its moves archive (4.0 on) beside the copy that runs
    EmArc arc = EmArc::NoLog;      // what its log says of that archive this start
    // Rogue's limits in runs (em_limits.h; the Enhanced Movement in runs workshop, 2026-12-23): its code read, a version Rogue
    // was not checked with, and what of it a run cannot limit ("" none).
    bool limitsRead = false;
    bool newVersion = false;
    std::string notLimited;
    bool limitsDrone = true;  // its drone was found (3.5 has none)
};

/// `text` in lines of at most `width` characters, broken at spaces (MOD SETTINGS' help draws each line as it is).
inline std::string WrapHelp(const std::string& text, std::size_t width) {
    std::string out, line, word;
    const auto flush = [&] {
        if (word.empty()) return;
        if (!line.empty() && line.size() + 1 + word.size() > width) {
            out += (out.empty() ? "" : "\n") + line;
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
        word.clear();
    };
    for (const char c : text) {
        if (c == ' ') {
            flush();
        } else {
            word += c;
        }
    }
    flush();
    if (!line.empty()) out += (out.empty() ? "" : "\n") + line;
    return out;
}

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
        if (f.hooks == EmHooks::Pending) {
            s.problem = false;
            s.value = "STARTING";
            s.help = "Enhanced Movement is checking the game.\nIts OPTIONS page appears when it is ready.";
            return s;
        }
        if (f.hooks == EmHooks::Off) {
            // Loaded, but it turned all its changes off: no step of the player's would help; its log says which function.
            s.value = "TURNED ITSELF OFF";
            s.help = "It started, then turned itself off: another\nmod had changed game code it needs. Send its\n"
                     "RE5EnhancedMovement.log and the adapter.log.";
            return s;
        }
        // Its own word on its archive comes first (4.0 on): it either opened it or runs without its moves. The archive file
        // counts only when there is no log to ask: beside a version before 4.0 (its log says nothing of it) it is a
        // leftover that version never reads.
        const bool moves = f.arc == EmArc::Ready || f.moves > 0 || (f.arc == EmArc::NoLog && f.moveArchive);
        if (f.arc != EmArc::Missing && moves) {
            s.problem = false;
            s.value = "RUNNING";
            s.help = "Enhanced Movement runs with Rogue Mercenaries.\nIts own page is in the game's OPTIONS menu.";
            // In a run its dodge, gun and speed changes and drone are off (the user's answers, 2026-12-23); a version Rogue was
            // not checked with is limited as far as its switches are found. What could not be found comes first, for any version.
            const std::string what = f.limitsDrone ? "its dodge, gun and speed changes and drone are off" : "its dodge, gun and speed changes are off";
            if (f.limitsRead && !f.notLimited.empty()) {
                s.problem = true;
                s.value = f.newVersion ? "NEW VERSION" : "NOT ALL LIMITED";
                s.help = WrapHelp(std::string(f.newVersion ? "A version Rogue was not checked with. " : "") + "In Rogue runs " + f.notLimited +
                                      " could not be turned off. Send the adapter.log from the logs folder.",
                                  46);
            } else if (f.limitsRead && f.newVersion) {
                s.value = "NEW VERSION";
                s.help = WrapHelp("A version Rogue was not checked with. In ranked runs " + what + " as before.", 46);
            } else if (f.limitsRead) {
                // UNRANKED (the Unranked runs for mods workshop, 2026-12-24): limited in ranked runs only.
                s.value = "LIMITED IN RUNS";
                s.help = WrapHelp("It runs. In ranked runs " + what + ". UNRANKED runs (RUN LENGTH) keep all of it.", 46);
            }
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
