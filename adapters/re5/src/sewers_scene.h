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

// A part of the stage's collision, as the game switches them (re5_layout.h kFnStageCollisionPart): its mesh (0 sNNNh_scr, what
// characters stand on and climb; 1 sNNNh_eff, what shots hit) and its number (the id an object of that mesh carries).
struct StagePart {
    std::uint8_t mesh = 0;
    std::uint8_t part = 0;
    bool operator==(const StagePart& o) const { return mesh == o.mesh && part == o.part; }
};

// Each press's parts as the scene hands them to it (re5_layout.h kS705PressParts; the presses' set ids 11 to 14 in order, at
// 1236 -2002, -1502 -1401, -998 447 and 1199 1545). Read from s705.arc's two meshes (2026-12-17): A is the press standing on
// its cell's floor (a 6 m square, its top 1 m up, and posts at the corners), B a wall across the cell's front 4.3 m wide, C
// the rubble a broken press leaves; for shots A and C again. The press switches its own: standing A on, rising B, broken
// A and C. Nothing else of the stage uses 1 to 12 (the scene's own switch is part 13, a gate).
inline constexpr std::array<std::array<StagePart, 5>, 4> kSewersPressParts = {{
    {{{0, 5}, {0, 6}, {0, 11}, {1, 3}, {1, 11}}},
    {{{0, 3}, {0, 4}, {0, 10}, {1, 2}, {1, 10}}},
    {{{0, 1}, {0, 2}, {0, 9}, {1, 1}, {1, 9}}},
    {{{0, 7}, {0, 8}, {0, 12}, {1, 4}, {1, 12}}},
}};

// What stays of a press the map hides (Discord "Invisible Platform (Sewers)" 1583166767172419714, MrPatriot, 0.3.9d): the model
// is not built, but its parts are the stage's own collision and stay on with no press to switch them, so each cell held an
// invisible floor 1 m up (both the player and the Majini climbed it, or were put on it when they spawned in the cell) and,
// across most of its front, an invisible wall (it could be climbed "just on the left side", and the Majini on it could not
// get down). After each update, every part of each press the scene did not find goes off: the cell is the open floor it
// looks. Its walk mesh too (SewersEmptyCell). A press that is there switches its own (the map editor can show them; the
// campaign has all four).
inline std::array<bool, 4> SewersPressesGone(const SewersScene& scene) {
    std::array<bool, 4> gone{};
    for (std::size_t i = 0; i < gone.size(); ++i) gone[i] = scene.presses[i] == 0;
    return gone;
}

// A box of the walk mesh a press switches (re5_layout.h kFnWalkMeshBox): its centre and half extents, axis-aligned (the four
// stand unturned), and whether a cell with no press leaves its triangles' links open.
struct WalkMeshBox {
    float x = 0, y = 0, z = 0;
    float halfX = 0, halfY = 0, halfZ = 0;
    bool open = false;
};

// The presses' bases, their set positions (s705.arc's set 40, ids 11 to 14; the press keeps it at +0x1990), in the order of
// kSewersPressParts.
struct SewersPressBase {
    float x, y, z;
};
inline constexpr std::array<SewersPressBase, 4> kSewersPressBases = {{
    {1235.6f, 0.0f, -2002.4f},
    {-1502.5f, 0.0f, -1401.6f},
    {-998.2f, 0.0f, 447.0f},
    {1199.4f, 0.0f, 1544.5f},
}};

// The two boxes of a press's cell as a cell without it should be: the press's top (110 up, 310 100 310; the level 1.2 m up the
// walk mesh has for it, with the climbs on to the walkways overhead) shut, and the floor under it (290 40 290) open. The
// press itself opens the top and shuts the floor as it stands (0x00B33560); nothing switches either with no press built.
inline std::array<WalkMeshBox, 2> SewersEmptyCell(std::size_t press) {
    const SewersPressBase& b = kSewersPressBases[press];
    return {{{b.x, b.y + 110.0f, b.z, 310.0f, 100.0f, 310.0f, false}, {b.x, b.y, b.z, 290.0f, 40.0f, 290.0f, true}}};
}

// What stage_fixes.cpp keeps between the scene's updates for it: the scene it was for, and per press whether the log has it
// and whether its cell's walk mesh is set (once a match: that switch goes through every triangle in the box).
struct SewersPressFix {
    std::uintptr_t scene = 0;
    std::array<bool, 4> told{};
    std::array<bool, 4> walked{};
};

// What to do after one of the scene's updates (only once it looked for its presses: not while the game holds the screens).
struct SewersPressPlan {
    std::array<bool, 4> partsOff{};  // switch that press's five parts off (each update while it is gone: one byte each)
    std::array<bool, 4> tell{};      // the log names it (once a match)
    std::array<bool, 4> walk{};      // set its cell's walk mesh as an empty cell's (once a match, when the walk mesh is loaded)
    int hidden = 0;                  // presses gone
};

// `newMatch`: the match's first update, or a match ended since the last one (the same scene can serve the next). `walkReady`
// is asked only when a cell still needs its walk mesh: true once the stage's is loaded.
template <typename WalkReady>
SewersPressPlan SewersPressStep(SewersPressFix& fix, std::uintptr_t scene, const SewersScene& now, bool newMatch, WalkReady&& walkReady) {
    if (newMatch || fix.scene != scene) {
        fix.scene = scene;
        fix.told = {};
        fix.walked = {};
    }
    SewersPressPlan plan;
    const std::array<bool, 4> gone = SewersPressesGone(now);
    bool needWalk = false;
    for (std::size_t i = 0; i < gone.size(); ++i) {
        if (!gone[i]) continue;
        ++plan.hidden;
        plan.partsOff[i] = true;
        plan.tell[i] = !fix.told[i];
        fix.told[i] = true;
        needWalk = needWalk || !fix.walked[i];
    }
    if (needWalk && walkReady()) {
        for (std::size_t i = 0; i < gone.size(); ++i) {
            if (!gone[i] || fix.walked[i]) continue;
            plan.walk[i] = true;
            fix.walked[i] = true;
        }
    }
    return plan;
}

}  // namespace rmre5
