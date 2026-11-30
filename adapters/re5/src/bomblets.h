#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// A cluster grenade's bomblets (Squad Tactics, HUNK's Umbrella Cleaner): where and when each goes off.
// The user, 2026-11-30: "HUNK grenades seem normal with umbrella cleaner, it doesn't 'burst into four bomblets', if it does,
// it needs some delay or something", then "there has to be a delay and then the next explosions near the first one",
// "nades coming out of nades 'racimo'". They fell inside what the grenade had just cleared a quarter second after it, and
// their look played only on a live enemy in reach: four went off on nobody and showed nothing (the Deck's log, 17:23). Now,
// after a moment, they go off one after another around the first blast, on what it hit (the bodies of those it killed or
// those it left standing: the game starts effects on units), the farthest from its centre first so they burst outward.
namespace rmre5::bomblets {

struct Candidate {
    std::uintptr_t enemy = 0;    // a unit the grenade hit (dead or alive)
    std::array<float, 3> pos{};  // where it was hit
};

struct Plan {
    double delay = 0.0;          // seconds after the grenade's blast
    std::uintptr_t target = 0;   // the unit it goes off on (0: none, it falls at `pos` and shows nothing)
    std::array<float, 3> pos{};  // where: its unit's place when planned, else on a ring around the blast
};

constexpr double kFirstDelay = 0.5;  // the first goes off this long after the grenade's blast ...
constexpr double kEvery = 0.3;       // ... the others one after another, this far apart
constexpr float kRingNear = 200.0f;  // without a unit to go off on it falls 2 ...
constexpr float kRingFar = 350.0f;   // ... to 3.5 m out
constexpr float kLookScale = 0.7f;   // its blast's look, of the grenade's size

// `count` bomblets for a blast at `centre`, `hit` the units it hit: the first goes off on the one farthest from the centre,
// the next on the next farthest, round again when there are fewer units than bomblets; with none, on a ring kRingNear..
// kRingFar out (`spin` turns it). The k-th goes off kFirstDelay + k * kEvery after the blast.
inline std::vector<Plan> PlanBomblets(const std::array<float, 3>& centre, int count, std::vector<Candidate> hit, std::uint32_t spin) {
    std::vector<Plan> out;
    if (count <= 0) return out;
    const auto away = [&centre](const Candidate& c) {
        const float dx = c.pos[0] - centre[0], dz = c.pos[2] - centre[2];
        return dx * dx + dz * dz;
    };
    std::stable_sort(hit.begin(), hit.end(), [&](const Candidate& a, const Candidate& b) { return away(a) > away(b); });
    out.reserve(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        Plan p;
        p.delay = kFirstDelay + kEvery * k;
        if (!hit.empty()) {
            const Candidate& c = hit[static_cast<std::size_t>(k) % hit.size()];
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
