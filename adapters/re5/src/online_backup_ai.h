#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rmre5::backup_ai {

// The game has four uPlayer entries. Only the helpers beyond that limit need
// their own movement, target selection and firing. Coordinates are in cm.
constexpr bool Independent(int players, int which) {
    return (players == 3 && which == 1) || (players == 4 && (which == 0 || which == 1));
}
using Point = std::array<float, 3>;
inline bool InBounds(const Point& p) {
    return std::all_of(p.begin(), p.end(), [](float v) { return std::isfinite(v) && std::abs(v) <= 131068.0f; });
}
inline float Distance(const Point& a, const Point& b) {
    return std::hypot(a[0] - b[0], a[2] - b[2]);
}
enum class Action : std::uint8_t { None, Aim, Run, Reload };
struct State {
    Point at{};
    float yaw = 0.0f;
    Action action = Action::Aim;
    std::uint8_t shots = 0;
};

// One pose per helper in the existing group heartbeat. No new send loop.
// Four cm per signed coordinate, one turn per byte, two action and six shot bits.
using Pose = std::array<std::uint8_t, 8>;
constexpr float kTurn = 6.28318530718f;
inline Pose Pack(const State& state) {
    Pose p{};
    if (!InBounds(state.at) || !std::isfinite(state.yaw) || state.action == Action::None) return p;
    for (int i = 0; i < 3; ++i) {
        const auto v = static_cast<std::uint16_t>(std::lround(state.at[i] * 0.25f));
        p[i * 2] = static_cast<std::uint8_t>(v);
        p[i * 2 + 1] = static_cast<std::uint8_t>(v >> 8);
    }
    p[6] = static_cast<std::uint8_t>(std::lround(std::remainder(state.yaw, kTurn) * (256.0f / kTurn)));
    p[7] = static_cast<std::uint8_t>((static_cast<unsigned>(state.action) << 6) | (state.shots & 63));
    return p;
}
inline std::optional<State> Unpack(const Pose& p) {
    if (!(p[7] >> 6)) return std::nullopt;
    State s;
    for (int i = 0; i < 3; ++i) {
        const int v = p[i * 2] | (p[i * 2 + 1] << 8);
        s.at[i] = static_cast<float>(v >= 32768 ? v - 65536 : v) * 4.0f;
    }
    if (!InBounds(s.at)) return std::nullopt;
    s.yaw = p[6] * (kTurn / 256.0f);
    s.action = static_cast<Action>(p[7] >> 6);
    s.shots = p[7] & 63;
    return s;
}

struct Fighter {
    State state;
    double nextShot = 0.0, reloadUntil = 0.0, blockedSince = -1.0;
    std::uint8_t rounds = 10;

    // Take a checked step toward the caller or back away from a nearby attacker.
    // A turn in place by the caller never turns or translates this actor.
    template<class Walk>
    bool Move(const Point& caller, const std::optional<Point>& target, float elapsed, double now, Walk walk,
              const std::optional<Point>& teammate = std::nullopt) {
        state.action = Action::Aim;
        if (now < reloadUntil) {
            state.action = Action::Reload;
            return false;
        }
        const float gap = Distance(state.at, caller);
        const bool follow = gap > (target ? 600.0f : 260.0f);
        // Step clear even when Josh stops on top of us, or two calls land in the same doorway.
        const Point* avoid = nullptr;
        if (gap < 95.0f) avoid = &caller;
        else if (teammate && Distance(state.at, *teammate) < 95.0f) avoid = &*teammate;
        else if (target && Distance(state.at, *target) < 150.0f && gap < 450.0f) avoid = &*target;
        if (!follow && !avoid) {
            blockedSince = -1.0;
            return false;
        }
        const Point& goal = avoid ? *avoid : caller;
        const float angle = std::atan2(goal[0] - state.at[0], goal[2] - state.at[2]) + (avoid ? kTurn * 0.5f : 0.0f);
        const float step = std::clamp(elapsed, 0.0f, 0.2f) * 420.0f;
        for (const float turn : {0.0f, 0.85f, -0.85f}) {
            const float yaw = angle + turn;
            const auto to = walk(state.at, std::sin(yaw), std::cos(yaw), step);
            if (!to || !InBounds(*to) || Distance(state.at, *to) < 1.0f) continue;
            state.at = *to;
            state.yaw = yaw;
            state.action = Action::Run;
            blockedSince = -1.0;
            return true;
        }
        if (blockedSince < 0.0) blockedSince = now;
        return false;
    }

    template<class Damage>
    bool Fire(const Point& target, double now, Damage damage) {
        if (state.action != Action::Aim) return false;
        state.yaw = std::atan2(target[0] - state.at[0], target[2] - state.at[2]);
        if (now < nextShot || now < reloadUntil) return false;
        nextShot = now + 0.25;
        if (!damage()) return false;
        state.shots = (state.shots + 1) & 63;
        nextShot = now + 1.25;
        if (!--rounds) {
            reloadUntil = now + 2.2;
            rounds = 10;
        }
        return true;
    }
};

}  // namespace rmre5::backup_ai
