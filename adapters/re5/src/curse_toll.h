#pragma once

// What a player's shots cost them under a curse (the Frailty Rework workshop, 2026-12-20,
// https://claude.ai/artifact/VGyJ8FRVN9NVD2tXx5ApFx; the user: "Frailty is more of a buff and is what enables people to reach
// very high stages in endless"). The picks: Frailty "Shooting takes your blood" at half a percent of the full health for every
// 1,000 damage, "At a sliver, as today" (never the last of it), Empty Pockets "Only takes too" (10 Naira for every 100), and
// "See what it takes": the cost rises off the health ring in red and the CURSED tag blinks with it. Guns use their ammo as
// always. What a hit costs is the run's (rm::RunController::GunDamageToll); this is which hits count, how the health comes off
// whole points at a time, what the HUD shows of it, and the number the host sends the guest online (online_supply.h).
// No engine or drawing here.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "rm/content.h"

namespace rmre5::cursetoll {

/// A player's hit that costs: a gun's. Not a kick's, a punch's or the knife's (`melee`: the player's action), nor the stun
/// rod's; a thrown grenade, a mine and a character skill never come as the player's own gun hit. `rocket`: the hit is the
/// rocket launcher's (RocketHit), thrown away as it fired.
inline bool Costs(bool melee, const rm::WeaponBaseDef* held, bool rocket = false) {
    return !melee && (rocket || (held != nullptr && held->category != rm::WeaponCategory::Melee));
}

/// Whether a hit is a rocket's whose launcher has left the hands (it is thrown away as it fires: the blast finds another gun,
/// the rod or nothing held): the launcher was held within the rocket's flight, and the hands hold no gun that could have
/// made it, or the hit is as big as a blast's edge. `raw`: the game's damage, before the mod's multipliers and the arena's
/// toughness.
inline constexpr int kRocketEdge = 1000;
inline bool RocketHit(bool heldLately, const rm::WeaponBaseDef* held, int raw) {
    return heldLately && (held == nullptr || raw >= kRocketEdge);
}

/// A player's health owed, as a share of the full health. Take() says how many whole points come off now and keeps the rest.
struct Blood {
    double owed = 0.0;
    void Add(double share) {
        if (std::isfinite(share) && share > 0.0) owed += share;
    }
    /// `least`: the health it never goes under (the game's dying line). At it nothing is owed: shooting is free there, and a
    /// heal later is not eaten by what was shot meanwhile.
    int Take(int hp, int max, int least) {
        if (max <= 0 || hp <= least) {
            owed = 0.0;
            return 0;
        }
        const int whole = static_cast<int>(std::floor(owed * max + 1e-6));
        if (whole <= 0) return 0;
        owed = std::max(0.0, owed - static_cast<double>(whole) / max);
        const int take = std::min(whole, hp - least);
        if (take < whole) owed = 0.0;
        return take;
    }
};

// ---- what the HUD shows ---------------------------------------------------------------------------------------------------
/// The number beside the health ring: the shots of one burst add up in it while they keep coming, then it rises and fades.
inline constexpr double kPopHold = 0.9, kPopRise = 0.9, kPopFade = 0.45;  // the hold: a pistol's next shot, the guest's next message
inline constexpr float kPopLift = 30.0f;  // how far it rises (the HUD's units)
/// The CURSED tag's blink: one swell of red a cost, never more than two a second however fast the gun fires.
inline constexpr double kBlink = 0.45, kBlinkEvery = 0.5;

struct Pop {
    double share = 0.0;      // what the burst cost, a share of the full health
    double lastAt = -100.0;  // its last cost
    double blinkAt = -100.0;

    void Add(double cost, double now) {
        if (!(cost > 0.0)) return;
        if (now - lastAt > kPopHold) share = 0.0;  // it was rising away: a new number
        share += cost;
        lastAt = now;
        Touch(now);
    }
    /// The tag's blink alone (Empty Pockets' Naira: the counter shows the rest).
    void Touch(double now) {
        if (now - blinkAt >= kBlinkEvery) blinkAt = now;
    }
    /// The number's opacity and how far it has risen at `now`; opacity 0: nothing to draw.
    struct Look {
        float alpha = 0.0f;
        float lift = 0.0f;
    };
    [[nodiscard]] Look At(double now) const {
        Look l;
        const double age = now - lastAt - kPopHold;
        if (share <= 0.0 || now < lastAt || age >= kPopRise) return l;
        const double t = std::clamp(age / kPopRise, 0.0, 1.0);
        l.lift = static_cast<float>(1.0 - (1.0 - t) * (1.0 - t)) * kPopLift;
        l.alpha = static_cast<float>(std::clamp((kPopRise - age) / kPopFade, 0.0, 1.0));
        return l;
    }
    /// The tag's red, 1 as a cost lands down to 0.
    [[nodiscard]] float Blink(double now) const {
        return now < blinkAt ? 0.0f : static_cast<float>(std::clamp(1.0 - (now - blinkAt) / kBlink, 0.0, 1.0));
    }
};

/// "-0.4%", "-2%", "-12%": a tenth below ten percent, never "-0%".
inline std::string Text(double share) {
    const double percent = share * 100.0;
    char t[24];
    if (percent >= 9.95) {
        std::snprintf(t, sizeof(t), "-%d%%", static_cast<int>(std::lround(percent)));
        return t;
    }
    const int tenths = std::max(1, static_cast<int>(std::lround(percent * 10.0)));
    if (tenths % 10 == 0) std::snprintf(t, sizeof(t), "-%d%%", tenths / 10);
    else std::snprintf(t, sizeof(t), "-%d.%d%%", tenths / 10, tenths % 10);
    return t;
}

/// "+10%", "+2.5%": a heal's number, as Text's (G-Virus Surge's heals rise off the ring in green with the same Pop: the Sherry
/// surge rework, 2026-12-27).
inline std::string HealText(double share) {
    std::string t = Text(share);
    t[0] = '+';
    return t;
}

// ---- online: the guest's cost, counted by the host ------------------------------------------------------------------------
/// The host's game settles both players' hits, so it counts what the guest's guns cost and sends the arena's total so far, in
/// hundredths of a percent of the full health (two bytes: 655 percent an arena, over a million damage; it stops there).
inline constexpr double kWireUnit = 1.0e-4;
inline std::uint16_t ToWire(double share) {
    if (!std::isfinite(share) || share <= 0.0) return 0;
    return static_cast<std::uint16_t>(std::min(65535.0, std::floor(share / kWireUnit + 1e-6)));
}

/// The guest's side: what is new in a total. The arena's first one heard is where it starts (this PC came back into an arena
/// under way: what it paid before is paid); a lost message loses nothing, the next total has it.
struct Heard {
    bool any = false;
    std::uint16_t total = 0;
    double Fresh(std::uint16_t now) {
        const std::uint16_t before = any ? total : now;
        any = true;
        total = std::max(before, now);
        return (total - before) * kWireUnit;
    }
};

/// The host's side: the health a player's curse is about to take. The host reads both players' health and takes a drop for a
/// hit (HostSession::ObserveHealth: the rating, the no-hit contracts, the charms a hit ends); the curse's drop is none. What
/// was charged in the last kExpectFor seconds explains a drop no bigger than it (and a point: the part of one the player's PC
/// still carried); a bigger one is a hit, and the charge stays for the drop that is still to come.
inline constexpr double kExpectFor = 6.0;
struct Expected {
    std::vector<std::pair<double, double>> owed;  // when, the share
    void Add(double share, double now) {
        if (std::isfinite(share) && share > 0.0) owed.emplace_back(now, share);
    }
    bool Explains(int points, int max, double now) {
        owed.erase(std::remove_if(owed.begin(), owed.end(), [&](const auto& o) { return now - o.first > kExpectFor; }), owed.end());
        if (points <= 0 || max <= 0 || owed.empty()) return false;
        double sum = 0.0;
        for (const auto& o : owed) sum += o.second;
        if (points > sum * max + 1.0) return false;
        double left = static_cast<double>(points) / max;
        while (!owed.empty() && left > 0.0) {
            const double part = std::min(left, owed.front().second);
            left -= part;
            owed.front().second -= part;
            if (owed.front().second > 1e-9) break;
            owed.erase(owed.begin());
        }
        return true;
    }
};

}  // namespace rmre5::cursetoll
