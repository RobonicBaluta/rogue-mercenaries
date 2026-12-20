#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rmre5::online_survivors {

// RE5 allows a partner to rescue a player on zero HP before the actual die
// action. Only commit a fall on a confirmed death or the couch timeout.
struct Falls {
    std::array<double, 2> at{-1., -1.};
    std::uint8_t mask = 0;

    bool Observe(int seat, int hp, bool died, double now) {
        if (seat < 0 || seat > 1 || hp < 0 || !std::isfinite(now) || (mask & (1u << seat))) return false;
        if (hp > 0 && !died) { at[seat] = -1.; return false; }
        if (at[seat] < 0) at[seat] = now;
        if (!died && now - at[seat] < 60.) return false;
        mask |= static_cast<std::uint8_t>(1u << seat);
        return true;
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
inline int HeldExecution(int eventPlayer, const ExecutionSide& owner, const ExecutionSide& peer) {
    if (!owner.present || !peer.present) return -1;
    const ExecutionSide* sides[2] = {&owner, &peer};
    int victim = -1;
    if (eventPlayer >= 0) {
        for (int i = 0; i < 2; ++i)
            if (sides[i]->number == eventPlayer) victim = i;
    } else {
        for (int i = 0; i < 2 && victim < 0; ++i)
            if (!sides[i]->Standing()) victim = i;
    }
    if (victim < 0) return -1;
    return sides[1 - victim]->Standing() ? victim : -1;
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
