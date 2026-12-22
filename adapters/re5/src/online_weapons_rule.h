#pragma once

// Wesker's Test online (2026-12-22, card E, "Online: the rest of the run"; the user's "whatever is left from the solo so it is
// more like it"). Solo's rule (weapons_rule.h) takes what it does not allow out of the grid until the clear and lays it back
// after. Online each PC's bag is the online inventory's to lay out (the agreed start, the shop, crates and chests, the map
// carry, the mid-fight CONTINUE), so the guns stay in the bag: what the rule does not allow, this PC's hands do not hold
// (mod.cpp DriveOnlineWeaponsRule: back to a gun the rule allows, else the knife, as solo's hands go) and the knife's flash
// grenades come on solo's clock through the crates' grant. The host's heartbeat's stop block says the rule to both PCs while
// its arena runs (netprobe::ArenaStop::rule); the host's run pays the clear as solo's (rm::ArenaResult::rule_done: its Naira
// split with own wallets, its perk for both players) and the clear's detail says it to both PCs (netprobe::kRuleDetail). No
// engine here.

#include <cstdint>
#include <string>

#include "rm/stops.h"
#include "weapons_rule.h"

namespace rmre5::online_rule {

using weaponsrule::Rule;

// The stop block's and the clear detail's byte: 0 none, 1 the knife's, 2 the handguns'.
inline std::uint8_t Wire(Rule r) { return r == Rule::Knife ? 1 : r == Rule::Handguns ? 2 : 0; }
inline Rule FromWire(std::uint8_t w) { return w == 1 ? Rule::Knife : w == 2 ? Rule::Handguns : Rule::None; }

// The rule's card and its stage end line, from this PC's own stops.json (both PCs play the same, the stops by their place in
// it): the stop's online choice whose next arena has the rule. `perkName` gives a perk's name from its id. The guns stay in the
// bag (Terms::kept).
template <class PerkName>
weaponsrule::Terms OnlineTerms(const rm::StopsConfig& stops, Rule rule, PerkName&& perkName) {
    weaponsrule::Terms t;
    t.rule = rule;
    t.kept = true;
    if (rule == Rule::None) return t;
    const std::string want = rule == Rule::Knife ? "knife" : "handguns";
    for (const rm::StopDef& def : stops.stops) {
        const rm::StopDef online = rm::OnlineVersion(def);
        for (const rm::StopChoice& choice : online.choices) {
            for (const rm::StopOutcome* o : {&choice.win, &choice.lose}) {
                if (o->next.weapons != want) continue;
                t.title = def.title;
                t.naira = o->next.clear_naira;
                t.perk = o->next.clear_perk.empty() ? std::string() : std::string(perkName(o->next.clear_perk));
                t.flash_every = o->next.flash_every;
                t.flash_most = o->next.flash_most;
                return t;
            }
        }
    }
    return t;
}

// This PC's side of the rule in an arena: the flash grenades' clock (solo's weaponsrule::FlashDue) and one owed while the
// grant waits (busy hands, a grid changing), each grant a revision of its own; whether its toast was said.
struct Arena {
    std::uint64_t epoch = 0;
    weaponsrule::FlashClock clock;
    int flashes = 0;       // flash grenades in the grid at the last look (the card)
    int granted = 0;       // flash grenades given this arena (the next grant's revision)
    bool owed = false;     // the clock said one is due, not given yet
    double owedSince = -1.0;
    double tickAt = -1.0;
    bool told = false;
    int bounces = 0;       // times the hands were sent off a gun the rule does not allow (the log's count)

    // A new arena: all from the start.
    bool At(std::uint64_t now) {
        if (epoch == now) return false;
        *this = {};
        epoch = now;
        return true;
    }
    // One look at `held` flash grenades with `dt` seconds of play: whether to give one now (one owed is tried again until
    // `giveUp` seconds pass, then dropped: the clock goes on).
    bool FlashNow(double now, double dt, int held, double every, int most, double giveUp = 5.0) {
        flashes = held;
        if (owed && now - owedSince >= giveUp) owed = false;
        if (!owed && weaponsrule::FlashDue(clock, dt, held, every, most)) {
            owed = true;
            owedSince = now;
        }
        return owed;
    }
    void Given(int count) {
        owed = false;
        ++granted;
        flashes += count > 0 ? count : 0;
    }
};

// Whether the flash grenades in the hands take one more on their own record (`count` now, `most` its stack's size): the
// online grant never changes the record in the hands, so a player who keeps a flash grenade ready would get none (as solo's
// GiveItem tops that stack up).
inline bool HeldTakesOne(int count, int most) { return count >= 0 && count < most; }

// The grant's revision for this arena's `n`th flash grenade: past the chests' (their sites, 1..64) and the crates' (0x100 on).
inline std::uint32_t FlashRevision(int n) { return 0x400u + static_cast<std::uint32_t>(n < 0 ? 0 : n); }

}  // namespace rmre5::online_rule
