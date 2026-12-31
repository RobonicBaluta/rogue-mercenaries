#pragma once

// MOD SETTINGS > GAME, desk some-qol. These are preferences of this PC. Never put them in the run or on the wire.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace rmre5::gameplay {

enum class Tint { Original, Soft, Neutral };
struct Options {
    int field = 0;
    int aim = 0;
    Tint tint = Tint::Original;
    bool walk = false;
    bool operator==(const Options&) const = default;
};

inline constexpr int kStep = 2;
// RE5's projection uses vertical degrees. Zero follows the game, including any dynamic zoom.
// The first test build stored offsets from the normal 40 degree view. The ranges do not overlap.
inline constexpr int kFirst = 40;
inline constexpr int kLast = 60;
inline constexpr int kViews = 2 + (kLast - kFirst) / kStep;
inline int Degrees(int n) { return n >= kFirst && n <= kLast ? n / kStep * kStep : 0; }
inline int ViewIndex(int degrees) { return degrees ? 1 + (degrees - kFirst) / kStep : 0; }
inline int ViewAt(int index) { return index ? kFirst + (index - 1) * kStep : 0; }
inline std::string Label(int degrees) {
    return degrees ? std::to_string(degrees) + "\xC2\xB0" : "ORIGINAL";
}
inline const char* Key(Tint t) { return t == Tint::Soft ? "soft" : t == Tint::Neutral ? "neutral" : "original"; }

// Load one field at a time so a bad preference can't prevent the rest of the menu file from loading.
template <class Json>
void Load(const Json& j, Options& out) {
    const auto read = [&](const char* name, int& value) {
        const auto n = j.find(name);
        if (n == j.end() || !n->is_number_integer() || *n < 0 || *n > kLast) return;
        const int saved = n->template get<int>();
        if (saved <= 20) {
            const int offset = saved / kStep * kStep;
            value = offset ? kFirst + offset : 0;
        } else if (saved >= kFirst) value = Degrees(saved);
    };
    read("field_of_view", out.field);
    read("aim_view", out.aim);
    if (const auto t = j.find("colour_tint"); t != j.end()) {
        if (*t == "soft") out.tint = Tint::Soft;
        else if (*t == "neutral") out.tint = Tint::Neutral;
        else if (*t == "original") out.tint = Tint::Original;
    }
    if (const auto w = j.find("move_while_aiming"); w != j.end() && w->is_boolean()) out.walk = w->template get<bool>();
}
template <class Json>
void Save(Json& j, const Options& o) {
    j["field_of_view"] = Degrees(o.field);
    j["aim_view"] = Degrees(o.aim);
    j["colour_tint"] = Key(o.tint);
    j["move_while_aiming"] = o.walk;
}

// GameWork +0x58 (the results resources at 007D4F8B). 1 is Versus.
inline bool Playing(int mode) { return mode == 0 || (mode >= 2 && mode <= 5); }
inline bool LocalControl(int control) { return control == 0; }

// The same setting drives regular RE5 and every Rogue run. A loaded EM still counts for the
// boards even when its own hooks declined to start and the built-in walk can take over.
struct Movement {
    bool walk;
    bool withEm;
};
inline Movement MovementFor(bool wanted, bool ready, bool emLoaded, bool emControls) {
    const bool walk = wanted && ready && !emControls;
    return {walk, walk || emLoaded || emControls};
}

enum class Action { Other, Travel, Aim, Reload, Pickup };
// Player table 0113AF80. Several otherwise identical handlers also run for knives and gun emplacements.
inline constexpr std::array<int, 4> kWeaponActions{0x1b, 0x1c, 0x1e, 0x1f};
inline Action Classify(int id) {
    // Both halves of item_get and item_get_use, including the first frame after input is taken away.
    if (id >= 0x57 && id <= 0x5a) return Action::Pickup;
    if (id == 0x1f) return Action::Reload;
    if (id == 0x1b || id == 0x1c || id == 0x1e || id == 0x21) return Action::Aim;
    if ((id >= 0 && id <= 9) || id == 0x1d || id == 0x20 || id == 0x67 || id == 0x68) return Action::Travel;
    return Action::Other;
}
inline bool FreeStance(unsigned state) {
    return !(state & 0x4500u);  // wall crouch, wall stick, mounted gun
}
inline bool InputOpen(unsigned flags, unsigned requests, bool idle, bool blocked, bool frozen, bool sampled = false) {
    // RE5 can mark the movement command idle even with the free stick held. Only trust a fresh pair of
    // samples in that case. Scripted holds and a dying partner can leave both previous vectors in place.
    return !(flags & 0x10001600u) && !(requests & 0x800000u) && (!idle || sampled) && !blocked && !frozen;
}
inline float View(float base, int field, int aim, Action action, bool scope) {
    if (!(base > 1.0f && base < 179.0f) || scope || action == Action::Other) return base;
    const int angle = action == Action::Aim ? aim : field;
    return angle ? static_cast<float>(angle) : base;
}
inline float ProjectionScale(float before, float after) {
    constexpr float halfRadians = 0.00872664626f;
    return before == after ? 1.0f : std::tan(before * halfRadians) / std::tan(after * halfRadians);
}

using Colour = std::array<float, 3>;
// Stage contrast, saturation, colour gain, brightness and levels each have a separate control per channel.
// Keep the average intensity. Do not change hue rotations, unknown operations, fog, exposure or bonus filters.
inline Colour Balance(Colour rgb, Tint tint) {
    if (tint == Tint::Original || (rgb[0] == rgb[1] && rgb[0] == rgb[2])) return rgb;
    const float grey = (rgb[0] + rgb[1] + rgb[2]) / 3.0f;
    if (!std::isfinite(grey)) return rgb;
    for (float& c : rgb) c = tint == Tint::Soft ? (c + grey) * 0.5f : grey;
    return rgb;
}
inline bool ColourStep(unsigned index, unsigned type) {
    return index < 4 && (type == 2 || type == 4 || type == 5 || type == 6 || type == 7 || type == 8 || type == 10 || type == 12);
}

struct Axes { float right = 0, forward = 0; };
inline Axes WalkStick(int layout, bool zoom, Axes left, Axes right) {
    if (layout < 0 || layout > 3) return {};
    const bool aimRight = layout == 1 || layout == 3;
    Axes move = aimRight ? left : right;
    if (zoom) move.forward = 0;  // 00B86EF3 consumes this axis for the scope
    return move;
}
struct Step { float x = 0, z = 0; };
// Same camera basis as Twin Fury. One game unit is one cm. Limit a single step on slow frames, including a hitch.
inline Step Stride(Axes input, float fx, float fz, float seconds) {
    const float len = std::sqrt(fx * fx + fz * fz);
    const float magnitude = std::sqrt(input.right * input.right + input.forward * input.forward);
    if (!(seconds > 0 && seconds <= 0.25f && len > 0.001f && len < 1.0e6f && magnitude > 0.01f && magnitude < 3)) return {};
    const float factor = 95.0f * std::min(seconds, 0.05f) / (len * std::max(magnitude, 1.0f));
    return {factor * (fx * input.forward - fz * input.right), factor * (fz * input.forward + fx * input.right)};
}

// Send the last collision-resolved position, never the displacement we are about to attempt. Limit a held
// walk to ten samples per second. A release must send even for a one-frame tap.
struct PositionClock {
    float elapsed = 0;
    bool pending = false;
    bool Due(bool moving, float seconds) {
        if (pending) elapsed += seconds;
        const bool send = pending && (!moving || elapsed >= 0.09999f);
        if (send) elapsed = 0;
        pending = moving;
        return send;
    }
};

struct Foot { float x, up, z; };
// Accumulate the displacement left after RE5's collision pass. Fade into a turn or a stop over several
// frames. Ignore teleports. The local weapon action retains control of everything above the legs.
struct Gait {
    float phase = 0, weight = 0;
    Step direction;
    void Advance(Step resolved, float seconds) {
        const float distance = std::hypot(resolved.x, resolved.z);
        const float blend = std::min(1.0f, seconds * 12.0f);
        if (!(distance > 0.01f && distance < 8)) {
            weight = std::max(0.0f, weight - blend);
            if (!weight) phase = 0;
            return;
        }
        const float turn = weight ? blend : 1.0f;
        direction.x += (resolved.x / distance - direction.x) * turn;
        direction.z += (resolved.z / distance - direction.z) * turn;
        weight = std::min(1.0f, weight + blend);
        phase = std::fmod(phase + distance, 52.0f);
    }
};
// A 26 cm planted half travels straight back at walking speed. The other foot swings forward.
inline Foot FootOffset(float phase, Step direction, bool other) {
    const float at = std::fmod(phase + (other ? 26.0f : 0.0f), 52.0f);
    if (at < 26.0f) return {direction.x * (13 - at), 0, direction.z * (13 - at)};
    const float t = (at - 26) / 26;
    const float reach = 26 * t * t * (3 - 2 * t) - 13;
    const float lift = 4 * t * (1 - t);
    return {direction.x * reach, 7.0f * lift * lift, direction.z * reach};
}

}  // namespace rmre5::gameplay
