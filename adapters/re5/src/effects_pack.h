#pragma once

#include <filesystem>
#include <string_view>

#include "settings.h"

// The mod's own effects (rm/effects.h): <data>\generated\rmEffects.arc, rmEffectsFlame.arc and rmEffectsPlague.arc
// (rm::fx::kEffectArchives), built from the player's own uWp21.arc and coreEff.arc (read, never written) on a thread of its
// own at start, and kept while those are unchanged. The game reads each as Image\Archive\<name>.arc (a file redirect) with a
// run's loads, so its effects are in memory like the game's own.
namespace rmre5::effectspack {

/// Starts the build (or the check that the built one is current).
void Start(const Paths& paths);
/// The archive `name` (one of rm::fx::kEffectArchives) once all three are there; empty before, or when they could not be built.
std::filesystem::path Ready(std::string_view name);

}  // namespace rmre5::effectspack
