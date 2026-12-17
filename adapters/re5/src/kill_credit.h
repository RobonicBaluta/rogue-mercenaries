// Whose a kill is when no hit of the player's own made it (rm::KillEvent). The user's style run on the Deck, 2026-12-03
// (HUNK, adapter.log 07:08-07:23): 26 kills of his hand grenades came in as hits by the grenade (`by=uWp06`), nobody's,
// so the style gauge, the score and the missions never saw them ("killing with nades doesn't work, killing with nades
// doesn't count for multiple weapon kills"); and his neck snaps from behind ended without a hit, counted at zero health
// but neither as melee nor from behind ("melee from behind doesn't count (like neck snapper)").
#pragma once

#include <string_view>

namespace rmre5::killcredit {

/// A player's thrown or placed explosive: a hand grenade (uWp06, item 0x0106), an incendiary (uWp07), a flash grenade
/// (uWp08), a proximity bomb (uWp0a). Only players have them; a Majini's dynamite is another class (uWp6d), and so are the
/// stage's barrels (uOm...).
inline bool ThrownExplosive(std::string_view cls) {
    return cls == "uWp06" || cls == "uWp07" || cls == "uWp08" || cls == "uWp0a";
}

/// An enemy held in a player's move: its action is the enemy's side of it. The game has two (its class names):
/// cEmAction_pl_act_attack_neck, the neck snap from behind (Excella's finisher too, up to 440 frames), and
/// cEmAction_pl_act_attack_throw. The game ends it by setting the enemy's health, with no hit.
struct Hold {
    bool held = false;
    bool back = false;  // the move from behind
};
inline Hold HoldOf(std::string_view enemyAction) {
    Hold h;
    h.held = enemyAction.rfind("cEmAction_pl_act_", 0) == 0;
    h.back = enemyAction == "cEmAction_pl_act_attack_neck";
    return h;
}

/// The seat whose grenade it was: the one that had a grenade in hand last (`grenadeAt`, a time per seat; a style run keeps
/// them), the first when none did (solo has only that one).
inline int ThrowerSeat(const double* grenadeAt, int seats) {
    int best = 0;
    for (int seat = 1; seat < seats; ++seat) {
        if (grenadeAt[seat] > grenadeAt[best]) best = seat;
    }
    return best;
}

/// Online, the host: whose grenade or bomb of class `cls` it was, -1 nobody's known. A grenade is the player's who had one in
/// hand last (`grenadeAt`), a proximity bomb the one's who had a bomb in hand last (`bombAt`; a time per seat, below 0 never),
/// else the first whose build is the Mine Layer's (`mines`, a bit a seat), as offline.
inline int ExplosiveSeat(std::string_view cls, const double (&grenadeAt)[2], const double (&bombAt)[2], unsigned mines) {
    if (!ThrownExplosive(cls)) return -1;
    const double (&at)[2] = cls == "uWp0a" ? bombAt : grenadeAt;
    const int seat = ThrowerSeat(at, 2);
    if (at[seat] >= 0.0) return seat;
    if (cls != "uWp0a") return -1;
    return (mines & 1u) ? 0 : (mines & 2u) ? 1 : -1;
}

/// Whose kill it is for the run's perks: the seat it runs in, and whether that seat's perks fire (Field Medic's heal, the
/// on-kill Naira and items). The hitter's (`hitter`, -1 no player's hit); a proximity bomb's owner; a thrown grenade's
/// thrower; else, split screen, the player who last hurt it (`lastHurt`, -1 none), and with none of those nobody's, no
/// perks (the user's split-screen run with a friend, 2026-12-05: "Field Medic's ability is activated even when the other
/// player is the one making the killing": a barrel's three kills healed player 1). Solo: the player's, perks and all.
struct KillSeat {
    int seat = 0;
    bool perks = true;
};
inline KillSeat KillerSeat(int hitter, int bombSeat, int thrownSeat, int lastHurt, bool split) {
    int seat = hitter >= 0 ? hitter : bombSeat >= 0 ? bombSeat : thrownSeat;
    if (seat < 0 && split) seat = lastHurt;
    return KillSeat{seat < 0 ? 0 : seat, seat >= 0 || !split};
}

/// A unit's own death action: the Uroboros' cEm40ActDead and cEm42ActDead (Aheri), Popokarimu's cEm44ActDie, the
/// Ndesu/Gatling's cEm84ActDieNormal and cEm83ActDieNormal. Never an attack that kills (Wesker's knife-hand ends in
/// cEm80ActAtkSyutoDie) and never a damage reaction (Uroboros Wesker's cEm82DmgLastPinionDie, the mod's own fall for him).
/// A boss in one of these with health left died by the game's own rule: the rocket launcher's one shot took Uroboros Aheri
/// from 32767 of 32767 straight into cEm42ActDead (a tester's run, 2026-12-03).
inline bool OwnDeath(std::string_view action) {
    if (action.find("Atk") != std::string_view::npos) return false;
    return action.find("ActDead") != std::string_view::npos || action.find("ActDie") != std::string_view::npos;
}

}  // namespace rmre5::killcredit
