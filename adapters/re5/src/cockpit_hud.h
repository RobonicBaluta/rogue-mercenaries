#pragma once

// The game's in-match health rings (uIdCockpit00, re5_layout.h kFnCockpitGivenItem), read and, while the mod draws its own
// ring in their place, kept off the screen (the Custom UI workshop, 2026-12-20: "Everything you read in a fight"). Nothing of
// the game's state changes: only its ring's sprites are not drawn, the rest of its HUD (the grid, the prompts, what you are
// given, the money, the reticle) is.
//
// The hook reads both rings each time the game would draw them, so a ring that is not fresh means the game shows none: a
// cutscene, a pause, Photo Mode, its own fade. The mod's ring then goes too. The game's ring is hidden only while the mod
// says it draws its own (KeepHidden, every frame of the overlay): with no such word for kHideMs the game's is back.

#include <array>
#include <cstdint>
#include <optional>

namespace rmre5::cockpithud {

/// What a ring showed: its unit's health and the gun in its hands.
struct Ring {
    std::uintptr_t unit = 0;
    int hp = 0, max = 0;
    int lagging = 0;            ///< the health the game's gauge still shows after a hit, draining to `hp`
    int mood = 0;               ///< re5::addr::kCockpitRingMood: 1 READY, 2 HELP, 3 and 4 down
    double downSeconds = 0.0;   ///< down: what is left, of `downTotal`
    double downTotal = 0.0;
    std::uint32_t item = 0;     ///< the item in the hands (the ring's picture), 0 none
    int kind = 0;               ///< 0 no count, 2 a gun with rounds to load, else a count of its own
    bool gun = false, infinite = false, empty = false;
    int loaded = 0, capacity = 0, reserve = 0;
    bool heatOn = false, overheated = false;  ///< the gatling's and the laser's heat (the player's own ring only)
    double heat = 0.0;          ///< 0..1
};

struct View {
    std::uintptr_t player = 0;
    double alpha = 0.0;                        ///< the game's own fade, 0..1
    std::array<std::optional<Ring>, 2> rings;  ///< 0 the view's player, 1 their partner (none: no partner)
};

/// What the game's HUD shows now in `player`'s view (0: the view drawn last); none when it shows no rings.
std::optional<View> Now(std::uintptr_t player);

/// The mod draws its own ring (or would, under a menu of its own): the game's stays off for kHideMs more.
void KeepHidden();

bool Installed();
/// Queues the hook (engine::Caps().ownRings); false with a line in the log when it cannot.
bool Install();

}  // namespace rmre5::cockpithud
