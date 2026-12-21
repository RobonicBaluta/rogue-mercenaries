// What a player's build does to what they throw or plant (rm::SkinBuild: Grenade Pouch, Squad Tactics and Umbrella Cleaner's
// cluster bomblets, Fire Pouch, Safari Chris's bombs). Solo and split screen: whose grenade it is is not known, so the best of
// the players' builds (Add each); online the thrower's alone (2026-12-21, the "Online: the next steps" workshop: "kills by a
// player's own grenades count for their perks", and their grenades hit as in solo).
#pragma once

#include <algorithm>

#include "rm/characters.h"

namespace rmre5::throwntraits {

struct Traits {
    // A hand grenade (uWp06): this much more damage, a wider blast, bomblets around it. Distances in the game's units (cm).
    double grenadeBonus = 0.0, grenadeRadius = 0.0, grenadeFraction = 0.0;
    int bomblets = 0;
    double bombletFraction = 0.0, bombletRadius = 0.0;
    bool incendiaryBurns = false;  // an incendiary grenade's (uWp07)
    // A proximity bomb (uWp0a).
    double mineBonus = 0.0, mineRadius = 0.0, mineFraction = 0.0;

    void Add(const rm::SkinBuild& b) {
        grenadeBonus = std::max(grenadeBonus, b.grenade_damage);
        if (b.grenade_blast_m * 100.0 > grenadeRadius && b.grenade_blast_fraction > 0.0) {
            grenadeRadius = b.grenade_blast_m * 100.0;
            grenadeFraction = b.grenade_blast_fraction;
        }
        if (b.cluster_bomblets > bomblets) {
            bomblets = b.cluster_bomblets;
            bombletFraction = b.cluster_damage_fraction;
            bombletRadius = b.cluster_radius_m * 100.0;
        }
        incendiaryBurns = incendiaryBurns || b.incendiary_burns;
        mineBonus = std::max(mineBonus, b.mine_damage);
        if (b.mine_blast_m * 100.0 > mineRadius && b.mine_blast_fraction > 0.0) {
            mineRadius = b.mine_blast_m * 100.0;
            mineFraction = b.mine_blast_fraction;
        }
    }
    [[nodiscard]] bool Grenade() const { return grenadeBonus > 0.0 || grenadeRadius > 0.0 || bomblets > 0; }
    [[nodiscard]] bool Mine() const { return mineBonus > 0.0 || mineRadius > 0.0; }
};

}  // namespace rmre5::throwntraits
