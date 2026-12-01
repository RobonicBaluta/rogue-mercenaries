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
