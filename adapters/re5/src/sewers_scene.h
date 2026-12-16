#pragma once

#include <array>
#include <cstdint>

// The Sewers' own scene (aS705, stage 705), game-free: what stage_fixes.cpp changes in it before each of its updates
// (0x00761550, re5_layout.h kFnS705Update). Discord "instan crash 3.9.c" 1582702395186614273 and "Crash on the new Sewers
// map?" 1582721704793481246 (2026-12-16, 0.3.9c): "My game crashes instantly when I try to start a 4-arena run."
namespace rmre5 {

struct SewersScene {
    // The four spiked presses as the scene's last update found them (0: that one is not in the stage).
    std::array<std::uintptr_t, 4> presses{};
    std::uint8_t pressStep = 0;  // its count of the enemies a press crushes, which only pays points
    std::uint8_t introStep = 0;  // the story's way in: both players play a motion of getting up
};

// The steps the scene's update is to start from.
struct SewersSteps {
    std::uint8_t press = 0;
    std::uint8_t intro = 0;
    bool pressHeld = false;
    bool introSkipped = false;
};

inline constexpr std::uint8_t kSewersPressStart = 0;   // looks whether the four presses are there, then goes on either way
inline constexpr std::uint8_t kSewersIntroStart = 2;   // the last step before the motion has started
inline constexpr std::uint8_t kSewersIntroNone = 10;   // what the scene itself writes when the story enters another room

// The map hides the presses (maps.json "hide_models"), and the count's steps after the first read all four without a check:
// the game crashed two frames into the arena (0x00761F42). With one missing it starts over each update, so it never gets
// there. The way in is the story's: with two players in a Mercenaries match it would play over the fight's start.
inline SewersSteps SewersStepsFor(const SewersScene& scene, bool mercenaries) {
    SewersSteps steps{scene.pressStep, scene.introStep, false, false};
    bool missing = false;
    for (const std::uintptr_t press : scene.presses) missing = missing || press == 0;
    if (missing && scene.pressStep != kSewersPressStart) {
        steps.press = kSewersPressStart;
        steps.pressHeld = true;
    }
    if (mercenaries && scene.introStep <= kSewersIntroStart) {
        steps.intro = kSewersIntroNone;
        steps.introSkipped = true;
    }
    return steps;
}

}  // namespace rmre5
