// A call that a fault cannot take the game down with (adapters/re5/src/fault_guard.cpp). MrPatriot's 0.3.9 crashed at every
// start (Discord #bug-reports "Crash" 1582151661479010445, 2026-12-14): the resource heap's start-up watch called kernel32's
// GetTickCount while its page could not be executed, `first-chance exception 0xC0000005 at 75E02640 (KERNEL32.DLL+0x22640)
// info=[00000008 75E02640]`. The same fault, on a page of the test's own: caught, and the call works once the page may run.
#include <catch_amalgamated.hpp>

#include <windows.h>

#include <string>

#include "../adapters/re5/src/fault_guard.h"

using namespace rmre5;

namespace {

void CallCode(void* code) { reinterpret_cast<void (*)()>(code)(); }

int g_ran = 0;
void Count(void*) { ++g_ran; }

void Raise(void*) { RaiseException(0xE0001234u, 0, 0, nullptr); }

// Another exception goes on to whoever handles it (here: this function's own handler).
bool OtherExceptionPassesThrough() {
    __try {
        RunCatchingFaults(&Raise, nullptr, nullptr);
        return false;
    } __except (GetExceptionCode() == 0xE0001234u ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return true;
    }
}

}  // namespace

TEST_CASE("a call into code that may not run for a moment is caught, not the game's end (MrPatriot's 0.3.9 start-up)") {
    auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    REQUIRE(page != nullptr);
    page[0] = 0xC3;  // ret

    // As kernel32's GetTickCount was: its page held without execute (DEP on for the process).
    FaultNote note;
    CHECK_FALSE(RunCatchingFaults(&CallCode, page, &note));
    CHECK(note.code == 0xC0000005u);
    CHECK(note.kind == 8u);
    CHECK(std::string(FaultKindText(note.kind)) == "executing");
    CHECK(note.address == reinterpret_cast<std::uintptr_t>(page));

    // The page given back: the same call runs.
    DWORD old = 0;
    REQUIRE(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old));
    FaultNote none;
    CHECK(RunCatchingFaults(&CallCode, page, &none));
    CHECK(none.code == 0u);

    // A read of nothing too (the watch reads the game's memory while the packer writes it).
    FaultNote read;
    CHECK_FALSE(RunCatchingFaults([](void*) { (void)*static_cast<volatile int*>(nullptr); }, nullptr, &read));
    CHECK(read.code == 0xC0000005u);
    CHECK(read.kind == 0u);
    CHECK(read.target == 0u);

    VirtualFree(page, 0, MEM_RELEASE);
}

TEST_CASE("a call without a fault runs once and says so; other exceptions are not swallowed") {
    g_ran = 0;
    CHECK(RunCatchingFaults(&Count, nullptr, nullptr));
    CHECK(g_ran == 1);
    CHECK(OtherExceptionPassesThrough());
}

TEST_CASE("the call-free clock keeps pace with GetTickCount (the watch's measure while a page is held)") {
    const std::uint32_t clock0 = QuietClockMs();
    const DWORD tick0 = GetTickCount();
    Sleep(300);
    const std::uint32_t clock = QuietClockMs() - clock0;
    const DWORD tick = GetTickCount() - tick0;
    CHECK(clock >= 250u);
    CHECK(clock <= tick + 50u);
    CHECK(tick <= clock + 50u);
}
