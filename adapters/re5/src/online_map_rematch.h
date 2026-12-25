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

// The match being left, still up (Transfer::OldMatch), is over for the trip: this PC asked its end (`ending`), it ended
// here (`left`), or, on the guest, the host's end came in (the partner's end messages passed since the trip was armed,
// hooks' PartnerMatchEndsPassed, moved). Its shop and readiness are not ticked after that: the game is taking the match
// down, the inventory session with it (2026-12-25 14:23:43, the Deck as guest on the trip to arena 4 with the host's player
// down: the host's end passed at 43.651; 0.6 s later, the match still up, the shop read "inventory session changed" and
// the guest stopped the run with "The destination could not be confirmed by both players." 8 ms before its match ended;
// the host, already past both readies, saw its partner leave the Duo session as the next arena loaded). The host does not
// go by the partner's end: its own end comes first, and leaving before it is the host's stop (Transfer::Loading).
inline bool OldMatchOver(bool host, bool ending, bool left, std::uint32_t partnerEndsAtArm, std::uint32_t partnerEndsNow) {
    return ending || left || (!host && partnerEndsNow != partnerEndsAtArm);
}

// A fall hidden as a trip ends the match stays hidden until the match's old stage is gone (Discord 1585811167731912746,
// MrPatriot on 0.4.0a, 2026-12-25 00:00:18, 00:19:35, 00:26:54 and 00:40:32; 0.4.0 at 16:37:57; the 2026-12-11 host at
// 10:28:34). The online pair let go the moment the match ended ("co-op: a fallen player ends the match"), with the old
// stage and its players still up for a few seconds. The fallen player's own update asks for the game over every frame
// (0x00B64B90), the game-over check (0x00719F10) then takes the match to the death handler's "you died, continue?" screen
// in place of the results screen Duo's way to the next arena needs. RE5 dropped the session 11 to 95 s later ("The host's
// game left the Duo session while the next arena loaded"). Bound(): each tick the pair is bound in a match, with `trip`
// (the mod is ending this match: the next arena, an arena loading again or the way back to the menus) and `hidden` (a fall
// hidden then: one down, the other standing). Keep(): each tick it is not: true while the fall stays hidden. It starts in
// that match from a fall hidden then or now, and goes on while `onTrip` (the match is over, or its trip still armed: a STOP
// while the match is on lets go, so the stop's own end is the game's) and both players are still in the game's list in
// their slots (`listed`). A match coming back as it ends (Replay::StaleOrigin: a new generation, the same players) does not
// let go. Once let go, not again until bound.
struct EndFallHold {
    int generation = -1;       // the match the pair was last bound in while the mod ended it for a trip (-1: none)
    bool hiddenBound = false;  // ... and a fall was hidden at that tick
    bool holding = false;
    void Bound(int generationNow, bool trip, bool hidden) {
        generation = trip ? generationNow : -1;
        hiddenBound = trip && hidden;
        holding = false;
    }
    bool Keep(int generationNow, bool onTrip, bool hidden, bool listed) {
        if (holding) holding = onTrip && listed;
        else holding = generation >= 0 && generationNow == generation && onTrip && listed && (hidden || hiddenBound);
        if (!holding) {
            generation = -1;
            hiddenBound = false;
        }
        return holding;
    }
};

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
