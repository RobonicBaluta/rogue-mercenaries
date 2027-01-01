// Hooks another mod checks before it hooks (shared_hooks.h; a player's report, 2026-12-01: RE5 Photo Mode said its game
// signatures did not match with Rogue Mercenaries installed).
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include "../adapters/re5/src/code_pages.h"
#endif
#include "../adapters/re5/src/re5_layout.h"
#include "../adapters/re5/src/shared_hooks.h"

using namespace rmre5::sharedhooks;

TEST_CASE("a signature past another mod's jump: its first bytes wildcarded, the rest kept", "[compat]") {
    CHECK(WildcardPrefix("A1 A4 40 23 01 F7 80 34", 5) == "?? ?? ?? ?? ?? F7 80 34");
    CHECK(WildcardPrefix("55 8B EC", 0) == "55 8B EC");
    CHECK(WildcardPrefix("55 8B EC", 8) == "?? ?? ??");
    CHECK(WildcardPrefix("  55  8B ", 1) == "?? 8B");
    CHECK(WildcardPrefix("", 3).empty());
}

TEST_CASE("RE5 Photo Mode's log says when its checks are over", "[compat]") {
    CHECK_FALSE(PhotoModeChecked(""));
    CHECK_FALSE(PhotoModeChecked("Waiting for signature camera view builder @ 0x00835c20\nGame running; patching now\n"));
    CHECK(PhotoModeChecked("Game running; patching now\nSignature camera view builder @ 0x00835c20: ok\nHook installed @ 0x00841ce0\n"));
    CHECK(PhotoModeChecked("Signature native pause update @ 0x00a308c0: mismatch\nHook installation skipped because signatures did not match\n"));
    CHECK(PhotoModeChecked("Game entry point not reached; disabled (no patch before the integrity check)\n"));
}

TEST_CASE("Enhanced Movement's log says when its checks are over", "[compat]") {
    CHECK_FALSE(EnhancedMovementChecked(""));
    CHECK_FALSE(EnhancedMovementChecked("Waiting for unpacked game code; no hooks are installed yet.\nStartup pending validation = 0x00000014\n"));
    CHECK(EnhancedMovementChecked("Runtime ready after checks = 0x00000005\nHooks installed successfully. .131 uses native interpolation\n"));
    CHECK(EnhancedMovementChecked("Runtime ready after checks = 0x00000005\nERROR: hook install failed; rollback attempted.\n"));
}

TEST_CASE("Enhanced Movement sees the original walk functions until it finishes startup", "[compat]") {
    // 0.4.0l, Discord 1588410390658683023. The DLL and private archive were ready, the hooks were not.
    const auto& em = kCheckers[1];
    const std::string pending = "ASSET248: private ARC ready\nWaiting for unpacked game code; no hooks are installed yet.\n"
                                "Startup pending validation = 0x0000000C\n";
    CHECK_FALSE(em.checked(pending));
    CHECK(em.waitMs > 120000);  // the old 60 s fallback could still interrupt the last minute of EM's checks
    CHECK(kCheckers[0].waitMs == 60000);
    CHECK(kCheckers[2].waitMs == 60000);
    CHECK(em.checked(pending + "Hooks installed successfully.\n"));
    CHECK(em.checked(pending + "ERROR: compatible runtime did not become ready within 120 seconds; nothing patched.\n"));

    using namespace re5::addr;
    for (const auto target : {kFnLocalInput, kFnReadyLoop, kFnFireUpdate, kFnReloadUpdate}) {
        CAPTURE(target);
        CHECK(Checks(em, target));
        CHECK(Checks(kCheckers[0], target));  // Photo Mode still waits on all late hooks
        CHECK_FALSE(Checks(kCheckers[2], target));  // RE3Controls only checks prompts
    }
    for (const auto target : {kFnCameraProjection, kFnStickDeadZone, kFnReadyBegin, kFnLegSolve}) {
        CAPTURE(target);
        CHECK_FALSE(Checks(em, target));
    }
}

TEST_CASE("RE3Controls' log says when its checks are over", "[compat]") {
    // Its start (v1.9's lines, from its source): nothing hooked yet, its first hooks, then the action prompts' check last.
    CHECK_FALSE(Re3ControlsChecked(""));
    CHECK_FALSE(Re3ControlsChecked("[12:54:01.100] RE3Controls v1.9 loading (pid 4242)\n[12:54:01.600] game code decrypted (+500 ms)\n"
                                   "[12:54:08.000] hooking the game now (+6900 ms, 41 pad polls so far)\n"
                                   "[12:54:08.010] hook PlayerPad::Update at 00c6e150\n"));
    CHECK(Re3ControlsChecked("[12:54:08.011] hook ActionSlot::Check at 00766f00\n"));
    CHECK(Re3ControlsChecked("[12:54:08.011] hook ActionSlot::Check: signature mismatch at 00766f00 - unsupported game version?\n"));
    CHECK(Re3ControlsChecked("[12:56:01.100] game code NOT detected (unknown exe build?) - the mod stays off\n"));
}

TEST_CASE("RE3Controls keeps only the action prompts' check, and is known by its log", "[compat]") {
    const Checker* re3 = nullptr;
    for (const Checker& c : kCheckers) {
        if (std::string(c.name) == "RE3Controls") re3 = &c;
        // A file name other mods and Windows have too (xinput1_3.dll) must not count as the mod by itself.
        CHECK(c.byLog == (std::wstring(c.module) == L"xinput1_3.dll"));
    }
    REQUIRE(re3 != nullptr);
    CHECK(std::wstring(re3->log) == L"RE3Controls.log");
    CHECK(Checks(*re3, 0x00766F00));
    CHECK_FALSE(Checks(*re3, 0x00835C20));
    CHECK_FALSE(Checks(*re3, 0x00A308C0));
}

TEST_CASE("each checking mod keeps only the hooks it checks", "[compat]") {
    const Checker& photo = kCheckers[0];
    const Checker& em = kCheckers[1];
    CHECK(std::wstring(photo.module) == kPhotoModeModule);
    CHECK(std::wstring(em.module) == std::wstring(rmre5::pluginmods::kEmDll));
    CHECK(std::wstring(em.log) == std::wstring(rmre5::pluginmods::kEmLog));
    // Of these three, only the camera view is also checked by Enhanced Movement.
    for (const std::uintptr_t target : {std::uintptr_t{0x00835C20}, std::uintptr_t{0x009F1020}, std::uintptr_t{0x00A308C0}}) {
        CHECK(Checks(photo, target));
    }
    CHECK(Checks(em, 0x00835C20));
    CHECK_FALSE(Checks(em, 0x009F1020));
    CHECK_FALSE(Checks(em, 0x00A308C0));
}

// ---- a hook on a code page another program holds without execute (code_pages.h; Discord "Low fps during split screen",
// 1582396284608974959: seven hooks refused at start-up as MH_ERROR_NOT_EXECUTABLE, so no split screen run's arena began)
#ifdef _WIN32

namespace {

// A page the test drives: its protection, which the "hook" (MinHook's own test) is refused on while it cannot run code.
struct FakePage {
    std::uint32_t protect = PAGE_READWRITE;
    std::uint64_t clock = 0;
    std::uint64_t executableAt = UINT64_MAX;  // another program restores it then
    int executableAfterReads = -1;            // ... or once the wait has read the protection this many times
    int reads = 0;
    int otherFailureAt = -1;                  // the attempt that fails for another reason
    int attempts = 0;
    std::vector<std::uint32_t> reprotects;

    std::uint32_t Now() const {
        const bool back = clock >= executableAt || (executableAfterReads >= 0 && reads >= executableAfterReads);
        return back ? PAGE_EXECUTE_READ : protect;
    }
    rmre5::codepages::Waited Wait(bool mayGiveExecute, std::uint32_t waitMs = rmre5::codepages::kWaitMs) {
        return rmre5::codepages::WaitForCode(
            [&] {
                if (attempts++ == otherFailureAt) return 2;
                return rmre5::codepages::Executable(Now()) ? 0 : 1;
            },
            [&] {
                ++reads;
                return Now();
            },
            mayGiveExecute,
            [&](std::uint32_t p) {
                reprotects.push_back(p);
                protect = p;
                return true;
            },
            [&](std::uint32_t ms) { clock += ms; }, [&] { return clock; }, waitMs);
    }
};

}  // namespace

TEST_CASE("a code page's protection with execute added keeps its read and write", "[compat]") {
    using namespace rmre5::codepages;
    CHECK(ExecutableTwin(PAGE_READWRITE) == PAGE_EXECUTE_READWRITE);
    CHECK(ExecutableTwin(PAGE_READONLY) == PAGE_EXECUTE_READ);
    CHECK(ExecutableTwin(PAGE_WRITECOPY) == PAGE_EXECUTE_WRITECOPY);
    // Nothing to give, or someone's purpose: already executable, no access, a guard page, a caching modifier.
    CHECK(ExecutableTwin(PAGE_EXECUTE_READ) == 0);
    CHECK(ExecutableTwin(PAGE_EXECUTE_READWRITE) == 0);
    CHECK(ExecutableTwin(PAGE_NOACCESS) == 0);
    CHECK(ExecutableTwin(PAGE_READWRITE | PAGE_GUARD) == 0);
    CHECK(ExecutableTwin(PAGE_READWRITE | PAGE_NOCACHE) == 0);
    CHECK(Executable(PAGE_EXECUTE_READ));
    CHECK(Executable(PAGE_EXECUTE_READWRITE | PAGE_GUARD));
    CHECK_FALSE(Executable(PAGE_READWRITE));
    CHECK(std::string(ProtectName(PAGE_READWRITE)) == "PAGE_READWRITE");
    CHECK(std::string(ProtectName(PAGE_EXECUTE_READ | PAGE_GUARD)) == "PAGE_EXECUTE_READ");
}

TEST_CASE("a hook refused for a page another program holds a moment is made once the page runs code again", "[compat]") {
    FakePage page;
    page.executableAt = 3;  // the other program restores the page 3 ms on
    const auto w = page.Wait(true);
    CHECK(w.made);
    CHECK_FALSE(w.gaveExecute);
    CHECK(w.protectSeen == PAGE_READWRITE);
    CHECK(w.waitedMs == 3);
    CHECK(page.reprotects.empty());  // the mod changed nothing of the page
}

TEST_CASE("the game's own code left without execute gets it back after the wait, its write kept", "[compat]") {
    FakePage page;  // never restored
    const auto w = page.Wait(true);
    CHECK(w.made);
    CHECK(w.gaveExecute);
    CHECK(w.waitedMs >= rmre5::codepages::kWaitMs);
    REQUIRE(page.reprotects.size() == 1);
    CHECK(page.reprotects[0] == PAGE_EXECUTE_READWRITE);
}

TEST_CASE("a page that is not the game's code (or DEP is on), or not one to touch, is left as it is and the hook stays refused",
          "[compat]") {
    FakePage notGame;
    auto w = notGame.Wait(false);
    CHECK_FALSE(w.made);
    CHECK(w.refused);
    CHECK(notGame.reprotects.empty());

    FakePage guarded;
    guarded.protect = PAGE_READWRITE | PAGE_GUARD;
    w = guarded.Wait(true);
    CHECK_FALSE(w.made);
    CHECK(w.refused);
    CHECK(guarded.reprotects.empty());

    FakePage noAccess;
    noAccess.protect = PAGE_NOACCESS;
    w = noAccess.Wait(true);
    CHECK_FALSE(w.made);
    CHECK(noAccess.reprotects.empty());
}

TEST_CASE("a page put back between the wait's last try and its last look is tried once more, nothing changed", "[compat]") {
    FakePage page;
    page.executableAfterReads = 2;  // the first look (at the refusal), then the one after the wait: back by then
    const auto w = page.Wait(true);
    CHECK(w.made);
    CHECK_FALSE(w.gaveExecute);
    CHECK(page.reprotects.empty());

    FakePage notGame;  // the same for a page the mod may not touch
    notGame.executableAfterReads = 2;
    CHECK(notGame.Wait(false).made);
}

TEST_CASE("another failure during the wait ends it at once", "[compat]") {
    FakePage page;
    page.otherFailureAt = 2;
    const auto w = page.Wait(true);
    CHECK_FALSE(w.made);
    CHECK_FALSE(w.refused);
    CHECK(page.attempts == 3);
    CHECK(w.waitedMs < rmre5::codepages::kWaitMs);
    CHECK(page.reprotects.empty());
}

TEST_CASE("a real page: one byte's protection change is the page's, the wait sees another thread restore it", "[compat]") {
    using namespace rmre5::codepages;
    auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ));
    REQUIRE(page != nullptr);
    auto protectionOf = [](const void* p) {
        MEMORY_BASIC_INFORMATION mi{};
        VirtualQuery(p, &mi, sizeof(mi));
        return static_cast<std::uint32_t>(mi.Protect);
    };
    void* target = page + 0x7C0;
    auto attempt = [&] { return Executable(protectionOf(target)) ? 0 : 1; };
    auto reprotect = [&](std::uint32_t p) {
        DWORD old = 0;
        return VirtualProtect(target, 1, p, &old) != FALSE;
    };
    auto sleep = [](std::uint32_t ms) { Sleep(ms); };
    auto now = [] { return GetTickCount64(); };

    // Another program's patch: the whole page without execute while it writes, put back 20 ms on.
    DWORD old = 0;
    REQUIRE(VirtualProtect(page + 0x10, 4, PAGE_READWRITE, &old));
    CHECK(protectionOf(target) == PAGE_READWRITE);
    std::thread other([&] {
        Sleep(20);
        DWORD was = 0;
        VirtualProtect(page + 0x10, 4, PAGE_EXECUTE_READ, &was);
    });
    auto w = WaitForCode(attempt, [&] { return protectionOf(target); }, true, reprotect, sleep, now, 2000);
    other.join();
    CHECK(w.made);
    CHECK_FALSE(w.gaveExecute);
    CHECK(protectionOf(target) == PAGE_EXECUTE_READ);

    // Left without execute for good: given it back after a short wait, writable as it was left.
    REQUIRE(VirtualProtect(page + 0x10, 4, PAGE_READWRITE, &old));
    w = WaitForCode(attempt, [&] { return protectionOf(target); }, true, reprotect, sleep, now, 30);
    CHECK(w.made);
    CHECK(w.gaveExecute);
    CHECK(protectionOf(page) == PAGE_EXECUTE_READWRITE);
    VirtualFree(page, 0, MEM_RELEASE);
}

#endif  // _WIN32
