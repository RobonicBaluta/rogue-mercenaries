// Hooks another mod checks before it hooks (shared_hooks.h; a player's report, 2026-12-01: RE5 Photo Mode said its game
// signatures did not match with Rogue Mercenaries installed).
#include <catch_amalgamated.hpp>

#include <string>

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
    // Photo Mode checks all three of ours queued through latehooks; Enhanced Movement only the camera view (0x00835C20).
    for (const std::uintptr_t target : {std::uintptr_t{0x00835C20}, std::uintptr_t{0x009F1020}, std::uintptr_t{0x00A308C0}}) {
        CHECK(Checks(photo, target));
    }
    CHECK(Checks(em, 0x00835C20));
    CHECK_FALSE(Checks(em, 0x009F1020));
    CHECK_FALSE(Checks(em, 0x00A308C0));
}
