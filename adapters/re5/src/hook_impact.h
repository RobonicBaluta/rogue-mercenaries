#pragma once

#include <array>
#include <cstdint>

#include "skill_cues.h"

namespace rmre5::hookimpact {

// One accent per swing and local seat. Online, a partner's observed contact gets two silent motes.
inline bool Connected(bool local, bool melee, int before, int after) {
    return local && melee && before > 0 && after < before;
}

inline constexpr double kLife = 0.17;
inline constexpr int kPartner = 4;
inline int Motes(int seat, int viewport, bool split) { return seat != kPartner && (!split || seat == viewport) ? 7 : 2; }

// Keep the existing wire format. A 10 cm instant, unflagged pulse is the smallest cosmetic
// impact. Older builds can draw it as a small ring. Full-sized shockwaves keep their own effect.
inline skillcue::Cue DustCue(const skillcue::Cue& last, const float at[3]) {
    return skillcue::Next(last, skillcue::Kind::Blast, at, 0, 0, 1);
}
inline bool IsDust(const skillcue::Cue& c) {
    return c.kind == skillcue::Kind::Blast && c.amount == 1 && !c.flags && !c.level && !c.tenths;
}

// The guest's Haymaker can reach two enemies. A receipt also covers refused requests.
// Require the guest's own damage counter to advance AND one of those targets to lose health.
struct Pending {
    struct Target {
        std::uint32_t use = 0, id = 0;
        int hp = 0;
    };
    std::array<Target, 2> targets{};
    std::uint32_t dealt = 0;
    double until = 0;
    void Watch(Target t, std::uint32_t damage, double now) {
        if (now >= until) {
            targets = {};
            dealt = damage;
            until = now + 0.30;
        }
        targets[targets[0].id ? 1 : 0] = t;
    }
    bool Ready(std::uint32_t ack, std::uint32_t damage, double now) const {
        return now < until && damage > dealt && ack >= targets[0].use;
    }
    bool LostHealth(std::uint32_t ack, std::uint32_t id, int after) const {
        for (const Target& t : targets) {
            if (t.id && t.id == id && ack >= t.use && t.hp > 0 && after < t.hp) return true;
        }
        return false;
    }
};

// The skill's hit can arrive on frame 20. Save a point, never a victim pointer. Let the fist catch up
// without moving the damage, and discard the accent if the swing was interrupted.
struct Contact {
    std::uintptr_t owner = 0;
    int generation = -1, motion = -1;
    double until = 0.0;
    float target[3] = {};
    bool Take(int match, std::uintptr_t player, int id, float frame, double now) {
        if (!owner) return false;
        if (match != generation || player != owner || id != motion || now >= until) {
            owner = 0;
            return false;
        }
        if (frame < 34.0f) return false;
        owner = 0;
        return true;
    }
};

struct Burst {
    int generation = -1;
    double born = 0.0;
    float spot[3] = {};

    bool Begin(int match, double now) {
        if (match == generation && now - born < 0.45) return false;
        generation = match;
        born = now;
        return true;
    }
    bool Visible(int match, double now) const { return generation == match && now >= born && now < born + kLife; }
};

}  // namespace rmre5::hookimpact
