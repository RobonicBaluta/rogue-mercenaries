#pragma once

// A look's numbers against what the game mixed for this frame (rm::EconomyConfig::MapLooks: night, fog). No game pointers, so
// it is tested (tests/test_map_looks.cpp); scene_look.cpp reads and writes the game's picture.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "rm/economy.h"

namespace rmre5::scenelook {

// What the game's light areas give a view each frame (re5_layout.h off::kView*), the parts a look changes.
struct Picture {
    float midGray = 0.45f;  // the picture is 1 / (midGray x the scene's light): more is darker
    float leastLight = 0.0f, mostLight = 0.0f;  // the scene's light is held between these
    float fogStart = 0.0f, fogEnd = 0.0f;
    std::array<float, 4> fog{};  // its colour (in the scene's light units), then the most it hides (0: no fog)
    bool operator==(const Picture&) const = default;
};

// One of the picture's sixteen colour steps (off::kCorrector*): the game drives 0-3, 10 and 11; the look's are the last ones.
struct Step {
    std::uint32_t type = 0;  // 0: off
    std::array<float, 3> factor{};
    bool operator==(const Step&) const = default;
};
inline constexpr std::uint32_t kStepSaturation = 4;  // toward the grey of its three colours: 0.5 as it is, 0 grey
inline constexpr std::uint32_t kStepMultiply = 8;    // each colour times the factor
inline constexpr int kFirstStep = 12;                // the look's: 12 and 13
using Steps = std::array<Step, 2>;

inline float Mix(float own, double look, float t) { return own + (static_cast<float>(look) - own) * t; }

inline bool Sane(const Picture& p) {
    for (const float v : {p.midGray, p.leastLight, p.mostLight, p.fogStart, p.fogEnd, p.fog[0], p.fog[1], p.fog[2], p.fog[3]}) {
        if (!std::isfinite(v)) return false;
    }
    return p.midGray > 0.0f && p.leastLight >= 0.0f && p.mostLight >= 0.0f;
}

/// The game's picture with the look over it, `t` of the way in (0: the game's own, 1: the look whole).
inline Picture Apply(const Picture& own, const rm::EconomyConfig::MapLooks::Look& look, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (!Sane(own) || t <= 0.0f) return own;
    Picture out = own;
    out.midGray = own.midGray / std::max(0.01f, Mix(1.0f, look.light, t));
    out.leastLight = Mix(own.leastLight, std::max<double>(own.leastLight, look.least_light), t);
    out.mostLight = std::max(own.mostLight, out.leastLight);
    // The fog's light: the map's own fog's share, its floor at least (a map with a black or no fog).
    const double brightness = std::max(look.fog_least, look.fog_share * (0.2126 * own.fog[0] + 0.7152 * own.fog[1] + 0.0722 * own.fog[2]));
    const bool had = own.fog[3] > 0.0f;  // no fog of its own: the look's thickens in place
    for (std::size_t i = 0; i < 3; ++i) {
        const double to = look.fog_color[i] * brightness;
        out.fog[i] = had ? Mix(own.fog[i], to, t) : static_cast<float>(to);
    }
    out.fog[3] = Mix(had ? own.fog[3] : 0.0f, look.fog_most, t);
    out.fogStart = had ? Mix(own.fogStart, look.fog_start, t) : static_cast<float>(look.fog_start);
    out.fogEnd = had ? Mix(own.fogEnd, look.fog_end, t) : static_cast<float>(look.fog_end);
    return out;
}

/// The look as it is on a map: its tint times the map's dim (its last colour step, after the game's exposure, which would
/// brighten a darker light back).
inline rm::EconomyConfig::MapLooks::Look OnMap(const rm::EconomyConfig::MapLooks::Look& look, int map) {
    rm::EconomyConfig::MapLooks::Look out = look;
    const double dim = look.DimOn(map);
    for (double& c : out.tint) c *= dim;
    return out;
}

/// The look's colour steps, `t` of the way in.
inline Steps StepsOf(const rm::EconomyConfig::MapLooks::Look& look, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= 0.0f) return {};
    Steps out;
    const float saturation = 0.5f * Mix(1.0f, look.saturation, t);
    out[0] = {kStepSaturation, {saturation, saturation, saturation}};
    out[1] = {kStepMultiply, {Mix(1.0f, look.tint[0], t), Mix(1.0f, look.tint[1], t), Mix(1.0f, look.tint[2], t)}};
    return out;
}

/// The look's code in the arena heartbeat (online_arena_codec.h): its place in economy.json's list, from 1; 0: none.
inline std::uint8_t CodeOf(const rm::EconomyConfig::MapLooks& looks, const rm::EconomyConfig::MapLooks::Look* look) {
    if (look == nullptr) return 0;
    for (std::size_t i = 0; i < looks.looks.size() && i < rm::EconomyConfig::MapLooks::kMost; ++i) {
        if (looks.looks[i].id == look->id) return static_cast<std::uint8_t>(i + 1);
    }
    return 0;
}
inline const rm::EconomyConfig::MapLooks::Look* FromCode(const rm::EconomyConfig::MapLooks& looks, std::uint8_t code) {
    return looks.enabled && code > 0 && code <= looks.looks.size() ? &looks.looks[code - 1u] : nullptr;
}

}  // namespace rmre5::scenelook
