#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// A cluster grenade's bomblets (Squad Tactics, HUNK's Umbrella Cleaner): which enemy each seeks and when it goes off.
// The user, 2026-11-30: "HUNK grenades seem normal with umbrella cleaner, it doesn't 'burst into four bomblets', if it
// does, it needs some delay or something". They fell 1.2 to 2 m from the blast's centre, inside what the grenade had just
// cleared, a quarter second after it, and their look played only on an enemy in reach: four went off on nobody and showed
// nothing (the Deck's log, 17:23). Now each seeks a live enemy near the blast, goes off on it (its look on that enemy:
// the game starts effects on units), and they come one after another, the first a moment after the grenade.
namespace rmre5::bomblets {

struct Candidate {
    std::uintptr_t enemy = 0;
    std::array<float, 3> pos{};
};

struct Plan {
    double delay = 0.0;          // seconds after the grenade's blast
    std::uintptr_t target = 0;   // the enemy it seeks (0: none in reach, it falls at `pos` and shows nothing)
    std::array<float, 3> pos{};  // where it falls: its target's place when planned, else on a ring around the blast
};

constexpr double kFirstDelay = 0.5;  // the first goes off this long after the grenade's blast ...
constexpr double kEvery = 0.3;       // ... the others one after another, this far apart
constexpr float kSeek = 700.0f;      // each seeks a live enemy within 7 m of the blast
constexpr float kRingNear = 300.0f;  // without one it falls 3 ...
constexpr float kRingFar = 450.0f;   // ... to 4.5 m out
constexpr float kLookScale = 0.7f;   // its blast's look, of the grenade's size

// `count` bomblets for a blast at `centre`, `candidates` the live enemies within kSeek of it, nearest first (EnemiesNear's
// order): the first seeks the nearest, the next the next, round again when there are fewer enemies than bomblets; with
// none, they fall on a ring kRingNear..kRingFar out (`spin` turns it). The k-th goes off kFirstDelay + k * kEvery after.
inline std::vector<Plan> PlanBomblets(const std::array<float, 3>& centre, int count, const std::vector<Candidate>& candidates,
                                      std::uint32_t spin) {
    std::vector<Plan> out;
    if (count <= 0) return out;
    out.reserve(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        Plan p;
        p.delay = kFirstDelay + kEvery * k;
        if (!candidates.empty()) {
            const Candidate& c = candidates[static_cast<std::size_t>(k) % candidates.size()];
            p.target = c.enemy;
            p.pos = c.pos;
        } else {
            spin = spin * 1664525u + 1013904223u;
            const double angle = (k + (spin >> 8) / 16777216.0 * 0.6) * 2.0 * 3.14159265358979 / count;
            const double reach = kRingNear + (spin & 0xFF) / 255.0 * (kRingFar - kRingNear);
            p.pos = {centre[0] + static_cast<float>(std::cos(angle) * reach), centre[1], centre[2] + static_cast<float>(std::sin(angle) * reach)};
        }
        out.push_back(p);
    }
    return out;
}

}  // namespace rmre5::bomblets
