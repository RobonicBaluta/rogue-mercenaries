#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/combo_hold.h"

using namespace rmre5;

namespace {
constexpr unsigned kL3 = 0x0040, kR3 = 0x0080, kLB = 0x0100, kRB = 0x0200;
constexpr unsigned kLbR3 = kLB | kR3;  // a skin's own special once its skill took LB+RB (Piers's dash), Wesker's burst
constexpr unsigned kLbL3 = kLB | kL3;  // Midnight Wesker's Uroboros
}  // namespace

TEST_CASE("the game's taunt (L3 + R3) reaches the game together past the mod's LB+R3 and LB+L3", "[combo_hold]") {
    SECTION("L3 first, then R3 (Piers): R3 is not held back") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kL3, combo::kXInputTaunt, h, 1000) == 0);
        CHECK(combo::Hide(kLbR3, kL3 | kR3, combo::kXInputTaunt, h, 1010) == 0);
        CHECK(combo::Hide(kLbR3, kL3 | kR3, combo::kXInputTaunt, h, 1020) == 0);  // and stays the game's while held
        CHECK(combo::Hide(kLbR3, 0, combo::kXInputTaunt, h, 1500) == 0);
        CHECK(h.pressedAt == 0);  // all up: free again
    }
    SECTION("R3 first, then L3: R3 waits, and goes with L3") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kR3, combo::kXInputTaunt, h, 1000) == kR3);
        bool forGame = false;
        CHECK(combo::Hide(kLbR3, kR3 | kL3, combo::kXInputTaunt, h, 1030, combo::kWindowMs, &forGame) == 0);
        CHECK(forGame);
    }
    SECTION("Midnight Wesker with his Uroboros: both stick clicks go through in the same poll") {
        combo::Hold burst, uroboros;
        const unsigned down = kL3 | kR3;
        CHECK((combo::Hide(kLbR3, down, combo::kXInputTaunt, burst, 1000, 250) |
               combo::Hide(kLbL3, down, combo::kXInputTaunt, uroboros, 1000, 250)) == 0);
    }
    SECTION("without the game's move (before the fix) R3 was held back while L3 was down") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kL3 | kR3, 0, h, 1010) == kR3);
    }
}

TEST_CASE("the mod's combos still work with the taunt's release in", "[combo_hold]") {
    SECTION("LB, then R3: the mod's, both hidden") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kLB, combo::kXInputTaunt, h, 1000) == kLB);
        CHECK(combo::Hide(kLbR3, kLB | kR3, combo::kXInputTaunt, h, 1050) == kLbR3);
        CHECK(combo::Hide(kLbR3, kLB | kR3 | kL3, combo::kXInputTaunt, h, 1060) == kLbR3);  // L3 on top: still the mod's
        CHECK(combo::Hide(kLbR3, kLB, combo::kXInputTaunt, h, 1100) == kLB);               // owned until all are up
    }
    SECTION("R3 alone: held for the window, then the game's") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kR3, combo::kXInputTaunt, h, 1000) == kR3);
        CHECK(combo::Hide(kLbR3, kR3, combo::kXInputTaunt, h, 1099) == kR3);
        CHECK(combo::Hide(kLbR3, kR3, combo::kXInputTaunt, h, 1100) == 0);
        CHECK(combo::Hide(kLbR3, kR3 | kLB, combo::kXInputTaunt, h, 1200) == kLbR3);  // LB after the window: the mod's too
    }
    SECTION("LB+RB untouched by the stick clicks") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kRB, kLB | kL3 | kR3, combo::kXInputTaunt, h, 1000) == kLB);
        CHECK(combo::Hide(kLB | kRB, kLB | kRB | kL3 | kR3, combo::kXInputTaunt, h, 1010) == (kLB | kRB));
    }
    SECTION("a binding of both stick clicks (adapter.json's special2_pad before 2026-11-30) stays the mod's") {
        combo::Hold h;
        CHECK(combo::Hide(kL3 | kR3, kR3, combo::kXInputTaunt, h, 1000) == kR3);
        CHECK(combo::Hide(kL3 | kR3, kL3 | kR3, combo::kXInputTaunt, h, 1020) == (kL3 | kR3));
    }
    SECTION("a DirectInput pad: the stick clicks' numbers from config.ini") {
        const unsigned ls = 1u << 8, rs = 1u << 9, lb = 1u << 4;
        combo::Hold h;
        CHECK(combo::Hide(lb | rs, ls | rs, ls | rs, h, 1000) == 0);
        combo::Hold unknown;
        CHECK(combo::Hide(lb | rs, ls | rs, 0, unknown, 1000) == rs);  // not named in config.ini: held as before
    }
}

TEST_CASE("a combo led by LB: its other buttons without LB are the game's at once", "[combo_hold]") {
    constexpr unsigned kA = 0x1000, kB = 0x2000;
    // Battle Suit Jill's stream on LB+A with her quarter-second window (the user's playtest, 2026-12-14: "the A (controller)
    // actions like reloading and turning 180 are blocked"); LB+B since.
    SECTION("A tapped alone: never held back, the tap reaches the game") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kA, kA, 0, h, 1000, 250, nullptr, kLB) == 0);
        CHECK(combo::Hide(kLB | kA, kA, 0, h, 1050, 250, nullptr, kLB) == 0);
        CHECK(combo::Hide(kLB | kA, 0, 0, h, 1080, 250, nullptr, kLB) == 0);
        CHECK(h.pressedAt == 0);  // all up: free again
    }
    SECTION("without a lead (before the fix) the same tap was held back to its release") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kA, kA, 0, h, 1000, 250) == kA);
        CHECK(combo::Hide(kLB | kA, kA, 0, h, 1050, 250) == kA);
    }
    SECTION("LB, then B: the mod's, both hidden") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kB, kLB, 0, h, 1000, 250, nullptr, kLB) == kLB);  // LB waits for the rest (the knife)
        CHECK(combo::Hide(kLB | kB, kLB | kB, 0, h, 1200, 250, nullptr, kLB) == (kLB | kB));
        CHECK(combo::Hide(kLB | kB, kB, 0, h, 1300, 250, nullptr, kLB) == kB);  // owned until every button is up
    }
    SECTION("LB alone past the window: the game's knife") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kB, kLB, 0, h, 1000, 250, nullptr, kLB) == kLB);
        CHECK(combo::Hide(kLB | kB, kLB, 0, h, 1250, 250, nullptr, kLB) == 0);
    }
    SECTION("RB held (aiming), then LB: RB stayed the game's until LB came, then the combo is the mod's as before") {
        combo::Hold h;
        CHECK(combo::Hide(kLB | kRB, kRB, 0, h, 1000, 100, nullptr, kLB) == 0);
        CHECK(combo::Hide(kLB | kRB, kRB | kLB, 0, h, 1400, 100, nullptr, kLB) == (kLB | kRB));
    }
    SECTION("the other combos' buttons too: R3 tapped without LB is the game's at once") {
        combo::Hold h;
        CHECK(combo::Hide(kLbR3, kR3, combo::kXInputTaunt, h, 1000, 250, nullptr, kLB) == 0);
    }
}
