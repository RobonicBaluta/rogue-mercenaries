#pragma once

#include <optional>

#include "rm/economy.h"

// Night and fog on a stage of the game (the New Maps and Arenas workshop, 2026-12-15). Every frame the game mixes the light
// areas around each view (its exposure, colours, fog) and hands the mix to that view's picture through one function
// (addr::kFnLightApply); the mix is made anew each frame, so the look is laid over it there and nothing has to be put back but
// the two colour steps the game leaves alone. research/re5-engine-map.md "A stage's light and fog".
namespace rmre5::scenelook {

/// Queues the hook (needs engine::Caps().sceneLook).
bool Install();
bool Ready();
/// The look from now on (nullptr: the game's own), coming or going over `fade` seconds (0: at once). From one look to
/// another it changes at once. Game thread.
void Set(const rm::EconomyConfig::MapLooks::Look* look, double fade);
/// Each tick, game thread: a picture still dressed after the look went and the game stopped mixing light (the match's end)
/// is given back as the game had it.
void Settle();

}  // namespace rmre5::scenelook
