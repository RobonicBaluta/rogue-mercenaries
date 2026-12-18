#pragma once

// A hook on a code page another program holds non-executable for a moment. Discord #bug-reports "Low fps during split
// screen" (1582396284608974959, Hemlok, 0.3.9b, 2026-12-17): with chainsaw_qol.dll beside Enhanced Movement, seven of the
// mod's hooks were refused at start-up as MH_ERROR_NOT_EXECUTABLE (cMercs::UpdateCountdown, uCharacter::SubHp, the area
// load's layout pass among them), with the hooks made just before and after them in the same 4 ms taking. So no run's
// arena ever began: three split screen runs played on as the plain Mercenaries match, its clock and its own enemies. Four of
// their twelve sessions lost one hook or more, a different function each time; no other player's log has the refusal. A
// thread changes a page's protection while the mod makes its hooks: MinHook only asks VirtualQuery whether the page can run
// code at that moment. The mod waits for it to again and makes the hook then; a page of the game's own code that stays
// without execute gets it back where DEP is off for the game, its read and write kept as the other program left them.

#include <windows.h>

#include <cstdint>

namespace rmre5::codepages {

/// Whether a page with this protection can run code (MinHook's own test).
constexpr bool Executable(std::uint32_t protect) {
    return (protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

/// `protect` with execute added and its read and write as they are; 0 for a page not to touch: already executable, no
/// access, a guard page or one with a caching modifier (someone set those on purpose).
constexpr std::uint32_t ExecutableTwin(std::uint32_t protect) {
    if ((protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE)) != 0) return 0;
    switch (protect) {
        case PAGE_READONLY: return PAGE_EXECUTE_READ;
        case PAGE_READWRITE: return PAGE_EXECUTE_READWRITE;
        case PAGE_WRITECOPY: return PAGE_EXECUTE_WRITECOPY;
        default: return 0;
    }
}

/// The protection's name for the log.
constexpr const char* ProtectName(std::uint32_t protect) {
    switch (protect & 0xFF) {
        case PAGE_NOACCESS: return "PAGE_NOACCESS";
        case PAGE_READONLY: return "PAGE_READONLY";
        case PAGE_READWRITE: return "PAGE_READWRITE";
        case PAGE_WRITECOPY: return "PAGE_WRITECOPY";
        case PAGE_EXECUTE: return "PAGE_EXECUTE";
        case PAGE_EXECUTE_READ: return "PAGE_EXECUTE_READ";
        case PAGE_EXECUTE_READWRITE: return "PAGE_EXECUTE_READWRITE";
        case PAGE_EXECUTE_WRITECOPY: return "PAGE_EXECUTE_WRITECOPY";
        default: return "another protection";
    }
}

/// How long a refused hook waits for its page before the mod gives the game's code its execute back.
constexpr std::uint32_t kWaitMs = 250;

/// What became of a hook the page refused.
struct Waited {
    bool made = false;            // the hook was made in the end
    bool gaveExecute = false;     // ... after the mod put execute back on the page
    bool refused = true;          // the last try was refused for the page (else it failed for another reason)
    std::uint32_t protectSeen = 0;  // the page's protection at the first refusal
    std::uint32_t waitedMs = 0;
};

/// After the first refusal. `attempt()` tries the hook again: 0 made, 1 refused for the page, 2 another failure (it stops
/// the wait); `protection()` is the page's protection now; `mayGiveExecute`: the target is in a code section of the game's
/// own image and DEP is off for the game (with DEP on, a page the game runs left without execute would stop it: someone
/// traps its code there on purpose, a trainer's breakpoints, and it is left so); `reprotect(p)` sets the page's protection
/// to `p` (true when it did); `sleep(ms)` and `now()` in ms.
template <class Attempt, class Protection, class Reprotect, class Sleep, class Now>
Waited WaitForCode(Attempt attempt, Protection protection, bool mayGiveExecute, Reprotect reprotect, Sleep sleep, Now now,
                   std::uint32_t waitMs = kWaitMs) {
    Waited w;
    w.protectSeen = protection();
    const auto start = now();
    auto waited = [&] { return static_cast<std::uint32_t>(now() - start); };
    while (waited() < waitMs) {
        sleep(1);
        const int r = attempt();
        if (r != 1) {
            w.made = r == 0;
            w.refused = false;
            w.waitedMs = waited();
            return w;
        }
    }
    w.waitedMs = waited();
    // Put back between the last try and now: one more try, nothing changed.
    const std::uint32_t current = protection();
    if (Executable(current)) {
        const int r = attempt();
        w.made = r == 0;
        w.refused = r == 1;
        return w;
    }
    if (!mayGiveExecute) return w;
    const std::uint32_t twin = ExecutableTwin(current);
    if (twin == 0 || !reprotect(twin)) return w;
    const int r = attempt();
    w.made = r == 0;
    w.refused = r == 1;
    w.gaveExecute = w.made;
    return w;
}

}  // namespace rmre5::codepages
