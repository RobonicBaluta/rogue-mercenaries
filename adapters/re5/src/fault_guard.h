#pragma once

// A call that a fault cannot take the game down with: for the mod's own optional work that runs while other programs may
// hold a page for a moment. MrPatriot's 0.3.9 crashed at every start (Discord #bug-reports "Crash" 1582151661479010445,
// 2026-12-14): about 230 ms after the mod loaded, the resource heap's start-up watch called kernel32's GetTickCount while
// its page could not be executed (`info=[00000008 75E02640]`: DEP on for the game there, something holding that page; Avast's
// aswhook.dll was in the game). The game's own threads never met it; the watch, calling it millions of times a second, did.

#include <cstdint>

namespace rmre5 {

struct FaultNote {
    std::uint32_t code = 0;      // the exception (0xC0000005: an access violation); 0 when nothing was caught
    std::uintptr_t address = 0;  // where it happened
    std::uintptr_t kind = 0;     // an access violation's kind: 0 reading, 1 writing, 8 executing
    std::uintptr_t target = 0;   // and the address it touched
};

// Runs fn(arg). A fault in it (an access violation, an in-page error, a guard page, an illegal or privileged instruction)
// ends the call where it happened: false, with `note` filled (when given). Any other exception goes on as before. Only for
// work that may stop half way: nothing it holds is released or undone, so the caller puts back what it took.
bool RunCatchingFaults(void (*fn)(void*), void* arg, FaultNote* note);

// "executing", "reading", "writing" for an access violation's kind.
const char* FaultKindText(std::uintptr_t kind);

// Milliseconds from the system's interrupt time, read from the page Windows (and Wine) keeps at 0x7FFE0000 in every process
// (KUSER_SHARED_DATA.InterruptTime): no call, so it can be read while a system DLL's page is held. Its steps are the clock's
// tick (about 16 ms).
std::uint32_t QuietClockMs();

}  // namespace rmre5
