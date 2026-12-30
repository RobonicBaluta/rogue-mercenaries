#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace rmre5::online_survivors {

inline constexpr const char* WipeReason(int players) {
    return players > 2 ? "All players fell. The Rogue run is over." : "Both players fell. The Rogue run is over.";
}

// RE5 allows a partner to rescue a player on zero HP before the actual die
// action. Only commit a fall on a confirmed death or the couch timeout.
struct Falls {
    std::array<double, 4> at{-1., -1., -1., -1.};
    std::uint8_t mask = 0;
    int players = 2;

    bool Wiped() const { return players >= 2 && players <= 4 && mask == (1u << players) - 1; }

    bool Observe(int seat, int hp, bool died, double now) {
        if (seat < 0 || seat >= players || seat >= 4 || hp < 0 || !std::isfinite(now) || (mask & (1u << seat))) return false;
        if (hp > 0 && !died) { at[seat] = -1.; return false; }
        if (at[seat] < 0) at[seat] = now;
        if (!died && now - at[seat] < 60.) return false;
        mask |= static_cast<std::uint8_t>(1u << seat);
        return true;
    }
};

// One of the two online players' death as this PC can see it (hooks_combat.cpp ReadOnlineDeathGroup, the host's ObserveFalls).
//
// A boss's scripted kill (U-8's cEm43ActCatchKill; 2026-12-21, the user: "U-8 got player 2 and killed him with the instakill
// attack and then I couldn't move anymore") sets the victim's second death word (uPlayer +0x2D98 bit 1, the game's "in
// death") as it begins, on both PCs. The game's game-over check sees a player in death and freezes the match for everyone.
// The kill's end gives the death mark (+0x2D7C bit 1) on the victim's own PC only: its action leaves the other PC's copy out
// (control 2, 0x008D1872), which keeps the kill's action, never a die action, and gets the health 0 its owner sends. So that
// PC never took the partner for fallen, and its player stayed frozen until they left.
struct DeathSigns {
    int hp = 0;
    bool mark = false;       // the death mark
    bool inDeath = false;    // the second death word
    bool dieAction = false;  // a cPlAction_pl_act_die* action
    bool killAction = false; // in a scripted move of the enemy's (cEm43ActCatchKill_Pl), read at health 0
    // At health 0 the word alone is not enough: one left over from a kill that was broken off would make an ordinary fall,
    // which the partner may still rescue, a death at once.
    bool Dead() const { return mark || (hp <= 0 && ((inDeath && killAction) || dieAction)); }
    bool Standing() const { return hp > 0 && !Dead(); }
    // A scripted kill plays on them, and its end is not here yet.
    bool BeingKilled() const { return inDeath && Standing(); }
};

// An action of the player's own (walking, shooting, waiting), by its name: not an enemy's scripted move on them (named for
// the enemy), not a scene's (cPlAction_pl_act_setEventAct_wait, a kill's first moment), not dying.
inline bool OrdinaryAction(std::string_view action) {
    constexpr std::string_view kOwn = "cPlAction_pl_act_";
    return action.substr(0, kOwn.size()) == kOwn && action.substr(kOwn.size(), 3) != "die" && action.find("Event") == std::string_view::npos;
}

// The second death word left on a player who lives: the kill never came to its end (the boss died in it, now that the other
// player fights on). The game would keep the match frozen for it. Two seconds of the player's own actions, alive and not
// marked, say so.
struct LeftoverDeath {
    static constexpr double kFor = 2.0;
    double since = -1.0;
    bool Due(const DeathSigns& signs, bool ordinary, double now) {
        if (!signs.inDeath || signs.mark || signs.hp <= 0 || !ordinary) {
            since = -1.0;
            return false;
        }
        if (since < 0.0) since = now;
        if (now - since < kFor) return false;
        since = -1.0;
        return true;
    }
};

// The two, on this PC: `owner` its own player, `peer` its partner's copy.
struct DeathPair {
    bool valid = false;
    DeathSigns owner, peer;
    // One of them stands and the other is down for good: the match goes on for the one standing. The partner caught in a
    // scripted kill counts from its start, as the freeze does; only while this PC's own player stands, so a mark left on a
    // partner who lives never makes this player's own fall the end for both.
    bool PeerFell() const { return valid && owner.Standing() && (peer.Dead() || peer.BeingKilled()); }
    bool OwnerFell() const { return valid && owner.Dead() && peer.Standing(); }
    bool Survivor() const { return PeerFell() || OwnerFell(); }
};

// The hook's binding lists this PC first. Hide each confirmed fall independently while a teammate stands.
// For a remote scripted kill the victim's death mark can reach this PC late or never arrive.
struct DeathGroup {
    std::array<DeathSigns, 4> signs{};
    int players = 0;
    unsigned Hidden() const {
        if (players < 2 || players > 4) return 0;
        if (players == 2) {
            const DeathPair pair{true, signs[0], signs[1]};
            return pair.OwnerFell() ? 1u : pair.PeerFell() ? 2u : 0u;
        }
        unsigned fallen = 0, standing = 0;
        for (int i = 0; i < players; ++i) {
            const auto& s = signs[i];
            if (s.Dead() || (i && s.BeingKilled())) fallen |= 1u << i;
            else if (s.Standing()) standing |= 1u << i;
        }
        return standing ? fallen : 0;
    }
};

// One of the two online players as the game's death event finds them (hooks_combat.cpp DeathEventDetour).
struct ExecutionSide {
    bool present = false;  // this machine's player list holds it, as the pair was bound
    int number = -1;       // uPlayer's number, which the event names
    int hp = 0;
    bool marked = false;   // the death mark
    bool Standing() const { return present && hp > 0 && !marked; }
};

// The death event (a player's execution: a chainsaw's head cut, every enemy kill move) starts the death camera that hands
// every viewport the victim's own camera and ends in the game over. Online it fired for the host's Wesker in a Chainsaw
// Majini's head cut (2026-12-09 tester logs, both PCs: app flags 0x200 from the cut to the arena's end, the camera on the
// dead player, the survivor's player moving under it): the victim was in the enemy's kill move at 0 health with no die
// action yet, which the pair's own "fallen" needs, so the hold let it through. The event is itself the execution: the side
// it names (or, for -1, the game's first one down) falls; when the other side stands it is held back as a fall. Returns
// the held side (0 this machine's, 1 the peer's) or -1: the event goes to the game (both down, or a player not of the pair).
inline int HeldExecution(int eventPlayer, const std::array<ExecutionSide, 4>& sides, int players) {
    if (players < 2 || players > 4) return -1;
    int victim = -1;
    for (int i = 0; i < players; ++i) {
        if (!sides[i].present) return -1;
        if (eventPlayer >= 0 ? sides[i].number == eventPlayer : victim < 0 && !sides[i].Standing()) victim = i;
    }
    if (victim < 0) return -1;
    for (int i = 0; i < players; ++i)
        if (i != victim && sides[i].Standing()) return victim;
    return -1;
}
inline int HeldExecution(int eventPlayer, const ExecutionSide& owner, const ExecutionSide& peer) {
    return HeldExecution(eventPlayer, {owner, peer}, 2);
}

// `savedMax`: the maximum the saved health was of (0: not known). An outfit's or a perk's larger one is not on the new match's
// player yet (online_max_health.h puts it on as the arena runs, keeping the share), so the health comes as its share of it.
inline int RestoredHp(bool fallen, int saved, int maximum, double fraction, int savedMax = 0) {
    if (maximum <= 0 || !std::isfinite(fraction)) return 0;
    if (fallen) return std::max(1, static_cast<int>(std::lround(maximum * std::clamp(fraction, 0., 1.))));
    if (saved > 0 && savedMax > maximum)
        return std::clamp(static_cast<int>(std::lround(static_cast<double>(saved) * maximum / savedMax)), 1, maximum);
    return saved > 0 ? std::min(saved, maximum) : 0;
}
} // namespace rmre5::online_survivors
