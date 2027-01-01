#pragma once

// MOD SETTINGS > GAME > AIMING. Two local seats, regardless of controller type or network slot.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rmre5::aim {

enum class Shape { Cross, Dot, Ring, Chevron };
enum class Sight { Original, Crosshair, Laser, Both };
using Rgb = std::array<int, 3>;
inline constexpr Rgb kSwatches[] = {{255,255,255}, {255,56,48}, {255,139,46}, {255,239,60},
                                   {178,255,60}, {99,250,255}, {84,142,255}, {255,103,204}};
inline constexpr int kCustom = 8;
struct Colour {
    int index;
    Rgb custom;
    Rgb Value() const { return index >= 0 && index < kCustom ? kSwatches[index] : custom; }
    bool operator==(const Colour&) const = default;
};
struct Options {
    bool free = false, pointer = false;
    Sight sight = Sight::Original;
    Shape shape = Shape::Cross;
    int size = 12, thickness = 2, gap = 5, dot = 3;
    Colour colour{5, kSwatches[5]}, laser{1, kSwatches[1]};
    bool Custom() const { return sight != Sight::Original; }
    bool Cross() const { return sight == Sight::Crosshair || sight == Sight::Both; }
    bool Beam() const { return sight == Sight::Laser || sight == Sight::Both; }
    bool operator==(const Options&) const = default;
};
using Profiles = std::array<Options, 2>;

template<class Json> void Load(const Json& j, Profiles& profiles) {
    auto root = j.find("aiming");
    if (root == j.end() || !root->is_array()) return;
    for (std::size_t i = 0; i < profiles.size() && i < root->size(); ++i) {
        const auto& row = (*root)[i];
        if (!row.is_object()) continue;
        auto& o = profiles[i];
        const auto number = [&](const char* key, int fallback, int low, int high) {
            const auto v = row.find(key);
            if (v == row.end() || !v->is_number_integer() || *v < low || *v > high) return fallback;
            return v->template get<int>();
        };
        const auto colour = [&](const char* key, const char* rgb, Colour& c) {
            c.index = number(key, c.index, 0, kCustom);
            auto it = row.find(rgb);
            if (it == row.end() || !it->is_array() || it->size() != 3) return;
            for (const auto& channel : *it) if (!channel.is_number_integer() || channel < 0 || channel > 255) return;
            c.custom = it->template get<Rgb>();
        };
        o.free = row.contains("free") && row["free"] == true;
        o.pointer = row.contains("pointer") && row["pointer"] == true;
        o.sight = static_cast<Sight>(number("sight", 0, 0, 3));
        o.shape = static_cast<Shape>(number("shape", 0, 0, 3));
        o.size = number("size", o.size, 4, 32);
        o.thickness = number("thickness", o.thickness, 1, 8);
        o.gap = number("gap", o.gap, 1, 20);
        o.dot = number("dot", o.dot, 1, 12);
        colour("colour", "rgb", o.colour);
        colour("laser", "laser_rgb", o.laser);
    }
}
template<class Json> void Save(Json& j, const Profiles& profiles) {
    auto& a = j["aiming"] = Json::array();
    for (const auto& o : profiles) {
        a.push_back({{"free", o.free}, {"pointer", o.pointer}, {"sight", static_cast<int>(o.sight)},
                     {"shape", static_cast<int>(o.shape)}, {"size", o.size}, {"thickness", o.thickness},
                     {"gap", o.gap}, {"dot", o.dot}, {"colour", o.colour.index}, {"rgb", o.colour.custom},
                     {"laser", o.laser.index}, {"laser_rgb", o.laser.custom}});
    }
}

// Leave a 15% turning strip on each side. The gun uses the rest. Consume only excess travel,
// so a stationary sight at the boundary never spins the camera.
inline constexpr float kReach = 0.70f;
inline constexpr float kRad = 0.01745329252f;
inline float Extent(float vertical, float aspect) {
    return std::atan(kReach * aspect * std::tan(vertical * kRad * .5f)) / kRad;
}
inline float Spill(float& position, float limit) {
    const float before = position;
    position = std::clamp(position, -limit, limit);
    return before - position;
}
struct Cursor {
    float x = 0, y = 0;
    bool operator==(const Cursor&) const = default;
};
inline Cursor MouseMotion(Cursor motion, int inversion, bool pointer) {
    if (!pointer && inversion >= 0 && inversion <= 3) {
        if (inversion & 2) motion.x = -motion.x;
        if (inversion & 1) motion.y = -motion.y;
    }
    return motion;
}
inline bool RecentDraw(std::uint32_t now, std::uint32_t last) {
    return last != 0 && now - last < 150;
}
struct Sweep {
    Cursor cursor;
    Cursor Move(Cursor delta, bool direct, float dt) {
        if (!std::isfinite(delta.x) || !std::isfinite(delta.y) || !(dt > 0 && dt <= .25f)) return {};
        // Pointer mode consumes pixels one for one. Steering mode limits fast flicks to a turn rate.
        const float maxStep = direct ? 2.0f : 2.4f * dt;
        cursor.x += std::clamp(delta.x, -maxStep, maxStep);
        cursor.y += std::clamp(delta.y, -maxStep, maxStep);
        return {Spill(cursor.x, kReach), Spill(cursor.y, kReach)};
    }
};
// Player pitch is a fraction of the current weapon's up/down limits. Keep the camera inside those limits.
inline float Follow(float camera, float gun, float limit) {
    return gun - std::clamp(gun - camera, -limit, limit);
}
inline bool WithEm(const Profiles& p, bool ready, bool split) {
    return ready && (p[0].free || (split && p[1].free));
}
}  // namespace rmre5::aim
