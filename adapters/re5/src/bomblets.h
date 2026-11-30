#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// A cluster grenade's bomblets (Squad Tactics, HUNK's Umbrella Cleaner): grenades thrown out of the first one, each
// landing a moment later around it and going off there. The user, 2026-11-30: "HUNK grenades seem normal with umbrella
// cleaner, it doesn't 'burst into four bomblets', if it does, it needs some delay or something", "there has to be a delay
// and then the next explosions near the first one", "nades coming out of nades 'racimo' and all that", then "yes make the
// grenades fly out". They used to fall inside what the grenade had just cleared a quarter second after it and show only on
// a live enemy in reach (four went off on nobody, the Deck's log at 17:23). Now each flies out of the blast on an arc to a
// spot around it, lands one after another and goes off there with the hand grenade's own explosion (the adapter draws the
// grenade on its way and starts the look at the spot).
namespace rmre5::bomblets {

struct Plan {
    double flight = 0.0;          // seconds from the grenade's blast to its landing
    std::array<float, 3> land{};  // where it lands (the adapter shortens it before a wall or a drop)
};

constexpr double kFirstFlight = 0.55;  // the first lands this long after the grenade's blast ...
constexpr double kEvery = 0.15;        // ... the others one after another, this far apart
constexpr float kRingNear = 250.0f;    // they land 2.5 ...
constexpr float kRingFar = 400.0f;     // ... to 4 m from the blast
constexpr float kLaunchHeight = 40.0f; // they leave the blast this far above where it stood
constexpr float kGravity = 2000.0f;    // their arc's pull, a snappy one (cm a second squared)
constexpr float kLookScale = 0.8f;     // their explosion's look, of the grenade's size

// `count` bomblets for a blast at `centre`: spread around it (one to each part of the ring, `spin` turning and jittering
// them), the k-th landing kFirstFlight + k * kEvery after the blast.
inline std::vector<Plan> PlanBomblets(const std::array<float, 3>& centre, int count, std::uint32_t spin) {
    std::vector<Plan> out;
    if (count <= 0) return out;
    out.reserve(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        spin = spin * 1664525u + 1013904223u;
        const double angle = (k + (spin >> 8) / 16777216.0 * 0.6) * 2.0 * 3.14159265358979 / count;
        const double reach = kRingNear + (spin & 0xFF) / 255.0 * (kRingFar - kRingNear);
        Plan p;
        p.flight = kFirstFlight + kEvery * k;
        p.land = {centre[0] + static_cast<float>(std::cos(angle) * reach), centre[1], centre[2] + static_cast<float>(std::sin(angle) * reach)};
        out.push_back(p);
    }
    return out;
}

// Where a bomblet thrown from `from` to land on `to` after `seconds` is at `t` (0..seconds): straight across, up and down
// under kGravity.
inline std::array<float, 3> ArcAt(const std::array<float, 3>& from, const std::array<float, 3>& to, double seconds, double t) {
    if (seconds <= 0.0) return to;
    const double u = std::fmin(std::fmax(t / seconds, 0.0), 1.0);
    const double tt = u * seconds;
    const double vy = (to[1] - from[1] + 0.5 * kGravity * seconds * seconds) / seconds;
    return {static_cast<float>(from[0] + (to[0] - from[0]) * u), static_cast<float>(from[1] + vy * tt - 0.5 * kGravity * tt * tt),
            static_cast<float>(from[2] + (to[2] - from[2]) * u)};
}

}  // namespace rmre5::bomblets
