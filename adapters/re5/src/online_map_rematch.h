#pragma once

#include "online_maps.h"
#include <cstdint>

namespace rmre5::online_maps {

// The native Duo session must survive replay, but the game work and players
// have to belong to a newly observed match before restoring a run.
enum class Transfer { OldMatch, Loading, NewMatch, WrongSession, WrongStage, TimedOut };
struct Replay {
    std::uintptr_t session;
    int previousGeneration;
    int destination;
    double deadline;
    int origin = -1;  // the stage being left (-1: unknown)
    int setups = -1;  // RE5's Mercenaries match setups counted as the travel began (host::MatchSetups; -1: not counted)

    Transfer Observe(std::uintptr_t live, bool inMatch, int generation, int stage, double now) const {
        if (now >= deadline) return Transfer::TimedOut;
        if (live && live != session) return Transfer::WrongSession;
        if (!inMatch || !live) return Transfer::Loading;
        if (generation == previousGeneration) return Transfer::OldMatch;
        if (stage != destination || generation != previousGeneration + 1) return Transfer::WrongStage;
        return Transfer::NewMatch;
    }

    // A newer match on the stage being left, for another destination, is that match coming back as it ends (2026-11-30
    // 11:56:44: its countdown read 58.9 s again with its players still there, and the change to Public Assembly stopped,
    // "Duo loaded a different arena than the route vote"): the change waits on with that match as its base. True when so.
    bool StaleOrigin(int generation, int stage) {
        if (origin < 0 || origin == destination || stage != origin || generation == previousGeneration) return false;
        previousGeneration = generation;
        return true;
    }

    // A newer match with no match setup since the travel began is not the next map either: every map RE5 loads goes
    // through its Mercenaries match setup first (host.cpp's SetupDetour, "host: match setup chose stage ..."). 2026-12-11
    // 10:29:08 (the Deck, as guest): a match came back for 64 ms, its countdown at 23.2 s, 34 s into the travel and with no
    // setup since; the run stopped ("Duo loaded a different arena than the route vote") 36 s before both PCs' setups ran
    // for the voted map. The change waits on with that match as its base. True when so.
    bool NoSetupSince(int generation, int setupsNow) {
        if (setups < 0 || setupsNow != setups || generation == previousGeneration) return false;
        previousGeneration = generation;
        return true;
    }
};

// The match's end message that a player down would hold back (hooks_combat.cpp's MercEndDetour) passes as the travel's,
// while a travel is armed: on each PC once it asks for the end itself (ending); on the guest also the host's (a sender of 0
// or more: the match's message dispatch; -1 is this PC's own game) from the moment it armed the travel, since the host's
// native time-up comes before the guest's own fallback (2026-12-11 10:28:33, the Deck as guest: the PC's player was down,
// the host's end message was held back, both games waited 35 s and fell out of the match, and the run stopped before
// arena 4). The guest's own fall-made end stays held until it asks.
inline bool TravelEndPasses(bool host, bool armed, bool ending, int sender) {
    return armed && (ending || (!host && sender >= 0));
}

// The partner's game gone during a trip between arenas (2026-12-23, lobby 109775244189015183: the guest's game gave the
// match up and left 12 s into the trip; the host's Steam lobby held only the host from then on, the host loaded the arena
// with the guest frozen in it and stopped 4 s later on "a different arena"). Seen once RE5 removed the other member since
// the trip began, or the Steam lobby, seen holding both during this trip, holds this player alone for kAloneSeconds while
// the partner's game says nothing (a whole trip keeps both in it: the 0.3.9o logs' two trips that went on never changed
// its count; a lobby left at one by an earlier Steam flap whose partner was kept is not "gone").
struct PartnerGone {
    static constexpr double kAloneSeconds = 1.0;
    double aloneSince = -1.0;
    bool together = false;  // the lobby held both players during this trip
    // members: the Steam lobby's count (-1 not known); removed: RE5 removed the other member since the trip began;
    // partnerTalks: the partner's game spoke within kAloneSeconds.
    bool Seen(int members, bool removed, bool partnerTalks, double now) {
        if (removed) return true;
        if (members >= 2) together = true;
        if (members != 1 || !together || partnerTalks) {
            aloneSince = -1.0;
            return false;
        }
        if (aloneSince < 0.0) aloneSince = now;
        return now - aloneSince >= kAloneSeconds;
    }
};
}
