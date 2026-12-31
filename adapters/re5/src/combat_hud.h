#pragma once

#include <algorithm>

namespace rmre5::combathud {

inline constexpr double ChainSeconds = 3.5;
inline constexpr double DpsWindow = 5.0;

// Native subtraction can report far more damage than the health actually removed.
// Cap a hit at its own observed subtraction if nested damage also changed the target.
constexpr int HealthRemoved(int before, int after, int applied) {
    const int remaining = std::max(0, after);
    return before > remaining && applied > 0 ? std::min(applied, before - remaining) : 0;
}

// Bosses and champions report a one-based current phase. Red pips count the
// current phase and those still to come. A single phase needs no row.
constexpr int LitPhasePips(int phase, int phases) {
    return phases > 1 ? phases - std::clamp(phase, 1, phases) + 1 : 0;
}

// A run has one keyring. If just one build consumes keys, only its owner
// needs the count. Otherwise both players read the shared strip at the divider.
enum class KeyLocation { Hidden, Team, First, Second };
constexpr KeyLocation Keys(bool first, bool second) {
    if (first && second) return KeyLocation::Team;
    if (first) return KeyLocation::First;
    return second ? KeyLocation::Second : KeyLocation::Hidden;
}

struct Box { float x, y, width, height; };
enum class Strip { Team, First, Second };

// ImGui uses the physical render surface, independent of window DPI. Work in
// the same fitted 1280x720 play area as RE5, including letter/pillarboxing.
inline Box Place(Strip strip, float displayWidth, float displayHeight, float width, float height) {
    const float k = std::min(displayWidth / 1280.f, displayHeight / 720.f);
    if (k <= 0) return {};
    const float ox = (displayWidth - 1280.f * k) * .5f;
    const float oy = (displayHeight - 720.f * k) * .5f;
    const float w = std::min(width, 1232.f);
    const float x = strip == Strip::Team ? (1280.f - w) * .5f : 1252.f - w;
    const float y = strip == Strip::Team ? 360.f - height * .5f :
                    strip == Strip::First ? 18.f : 378.f;
    return {ox + x*k, oy + y*k, w*k, height*k};
}

inline float CompactFont(int size) { return 15.f + 2.f * std::clamp(size, 0, 2); }

} // namespace rmre5::combathud
