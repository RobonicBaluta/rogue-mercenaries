#pragma once

// A player's max health share online (a "?" stop's Uroboros Strain, 2026-12-20; a perk's since the Custom UI workshop, so the
// partner's health shows against their real most on both PCs): what this PC writes on one unit, its own player or the
// partner's copy, from the host's heartbeat. The share is always of the game's own maximum, so hearing it again, or the same
// unit in the next arena, never adds it twice. Pure: mod.cpp reads and writes the unit.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rmre5::onlinemax {

// On entry a larger maximum keeps the player's share. A smaller one only caps their HP.
inline int InitialHp(int hp, int nativeMax, int maximum) {
    const int scaled = maximum > nativeMax ? static_cast<int>(std::lround(static_cast<double>(hp) * maximum / nativeMax)) : hp;
    return std::clamp(scaled, 1, maximum);
}

struct State {
    int generation = -1;
    int baseMax = 0;     // the game's own maximum this match
    int appliedMax = 0;  // what this PC made of it

    struct Write {
        int max = 0, hp = 0;
        bool maxToo = false;  // false: the health alone
        bool rebased = false;  // the game had changed the maximum itself: the share goes on from it
        int was = 0;          // ... from this one
    };

    /// The share is on the unit's maximum now.
    [[nodiscard]] bool Shared(int gen) const { return generation == gen && appliedMax != baseMax; }

    /// `hp`, `max` as the unit has them in match `gen`; `perMille` the share. What to write, none when nothing changes: a unit
    /// still loading or dead is left alone.
    std::optional<Write> Step(int gen, int hp, int max, std::uint16_t perMille) {
        if (max <= 0 || hp <= 0) return std::nullopt;
        bool first = false;
        if (generation != gen) {
            first = true;
            const int base = appliedMax > 0 && appliedMax != baseMax && max == appliedMax ? baseMax : max;
            *this = {gen, base, max};
        }
        Write w;
        if (max != appliedMax && max != baseMax) {
            w.rebased = true;
            w.was = appliedMax;
            baseMax = appliedMax = max;
        }
        const double share = std::clamp(perMille / 1000.0, 0.1, 4.0);
        w.max = std::clamp(static_cast<int>(std::lround(baseMax * share)), 1, 32767);
        appliedMax = w.max;
        if (max == w.max) {
            // Health past it (a heal reckoned against the game's maximum somewhere): back to it, as the game keeps its own.
            w.hp = std::min(hp, w.max);
            if (w.hp == hp && !w.rebased) return std::nullopt;
            return w;
        }
        w.maxToo = true;
        // More room comes filled; but the match's first raise keeps the health's share of the maximum: an outfit of 1,500 that
        // was at 900 goes into the next map's match at 600 of the game's 1,000 (online_survivors.h RestoredHp) and is at 900
        // again here, while a new run's full 1,000 is a full 1,500 (2026-12-20, the outfits' health online).
        w.hp = first ? InitialHp(hp, max, w.max) : std::clamp(hp + std::max(0, w.max - max), 1, w.max);
        return w;
    }
};

}  // namespace rmre5::onlinemax
