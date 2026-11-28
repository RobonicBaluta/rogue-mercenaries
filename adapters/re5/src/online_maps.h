#pragma once

#include <array>

namespace rmre5::online_maps {

struct Stage { int key; const char* name; };
// Native Duo stages that carry the Town Majini used by the network director.
inline constexpr std::array<Stage, 5> kStages{{
    {0, "Public Assembly"}, {1, "The Mines"}, {5, "Missile Area"}, {6, "Ship Deck"}, {7, "Prison"}
}};
constexpr bool Supported(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return true;
    return false;
}
constexpr int NativeStage(int key) { return Supported(key) ? 400 + key : -1; }
constexpr int FromNativeStage(int stage) {
    for (const auto& candidate : kStages) if (stage == 400 + candidate.key) return candidate.key;
    return -1;
}

constexpr const char* Name(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return stage.name;
    return "Unknown arena";
}

} // namespace rmre5::online_maps
