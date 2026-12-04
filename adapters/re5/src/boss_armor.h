// The boss Jill (uEm84) flinches less (the user, 2026-12-04: "Can you make Jill (boss) flinch less? when you shoot at her she
// flinches enough to be easy, make it that one in X attacks are not broken by shooting at her, and next shots after the first
// one deal decreasingly less damage until she finishes her animation, except for the focused fire one, so the one the she
// directly points and shoots at you"). Her map's boss tuning (maps.json campaign_s309): armor_every, repeat_damage,
// repeat_damage_floor; mod.cpp DriveJill and the outgoing hits use these rules, hooks_combat.cpp refuses her hurt reactions.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace rmre5::bossarmor {

/// Her aimed fire: the stance she raises her guns at you in (ReadyBgn, Ready, ReadyTurn) and the shots (Fire). Always broken
/// by a hit and always hurt in full: the moment to punish her.
inline bool FocusedFire(std::string_view action) {
    return action == "cEm84ActReadyBgn" || action == "cEm84ActReady" || action == "cEm84ActReadyTurn" || action == "cEm84ActFire";
}

/// Her other attacks: the kicks, the slide and the grab (cEm84ActAtck...), the sweep (WideFire), the roll and burst
/// (RollFire), the fire from hanging (Hang_Fire) and the dash in (DashBgn, Dash).
inline bool Attack(std::string_view action) {
    return action.rfind("cEm84ActAtck", 0) == 0 || action == "cEm84ActWideFire" || action == "cEm84ActRollFire" ||
           action == "cEm84ActHang_Fire" || action == "cEm84ActDashBgn" || action == "cEm84ActDash";
}

/// What a hit puts her into: a hurt reaction (cEm84ActDmg...), or the roll the mod puts in its place and her own (Roll,
/// ReadyRoll). The animation a chain of hits began in goes on through these.
inline bool Reaction(std::string_view action) {
    return action.rfind("cEm84ActDmg", 0) == 0 || action == "cEm84ActRoll" || action == "cEm84ActReadyRoll";
}

/// A hurt reaction an armoured attack refuses: any cEm84ActDmg... (never a death).
inline bool HurtReaction(std::string_view action) { return action.rfind("cEm84ActDmg", 0) == 0; }

/// A step of the story's way to save her (the user, 2026-12-04: "can you remove the possibility to "talk" to jill (boss) and
/// "save" her?"; a tester's split-screen run, 16:27: a hit on the device on her chest staggered her (DmgCore), a player
/// caught her (Caught) and tore it off (DownStripped, DownStrippedAtk)): the stagger that opens the prompt, being caught or
/// pinned, and the device torn off. Her map's no_rescue refuses them all (hooks_combat ChangeAction).
inline bool RescueStep(std::string_view action) {
    return action == "cEm84ActDmgCore" || action == "cEm84ActCaught" || action.rfind("cEm84ActPinioned", 0) == 0 ||
           action.rfind("cEm84ActStripped", 0) == 0 || action.rfind("cEm84ActDownStripped", 0) == 0;
}

/// The share of its damage the `nth` hit of a chain deals: the first in full, each one after `each` of the one before, never
/// below `floor`.
inline double RepeatShare(int nth, double each, double floor) {
    if (nth <= 1) return 1.0;
    return std::max(floor, std::pow(std::clamp(each, 0.0, 1.0), nth - 1));
}

/// Whether an attack is armoured: one in `every`, by a roll in [0, 1). `every` under 1: none.
inline bool Armoured(double roll, double every) { return every >= 1.0 && roll < 1.0 / every; }

/// A chain of hits on her (the outgoing hits, under the mod's lock): the animation it began in and how many hits it had.
struct Chain {
    std::string first;
    int hits = 0;
};

/// The share of a gun's hit on her in `action`, and the chain after it. Her aimed fire: in full, no chain.
inline double TakeHit(Chain& c, std::string_view action, double each, double floor) {
    if (FocusedFire(action)) return 1.0;
    if (c.hits == 0) c.first = std::string(action);
    ++c.hits;
    return RepeatShare(c.hits, each, floor);
}

/// Whether the chain is over at `action`: she is on to something other than the animation it began in and the reactions to
/// its hits.
inline bool ChainOver(const Chain& c, std::string_view action) { return c.hits > 0 && action != c.first && !Reaction(action); }

}  // namespace rmre5::bossarmor
