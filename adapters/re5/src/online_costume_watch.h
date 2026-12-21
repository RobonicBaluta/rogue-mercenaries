#pragma once

// Each player's costume in RE5's ready lobby stays the one READY wore (2026-12-20, the Online: what broke workshop). The
// user's DAILY FOR TWO of 20 Dec: READY as Jill (slot 6) at 16:40:47, the partner in at 16:43:05, and both PCs loaded Chris
// (slot 2) at 16:43:25, so the start was refused and the player was sent back to ONLINE CO-OP. Two causes:
//
// - RE5's status of the partner's seat (lobby +0x670) is 0 while nobody sits there, 1 choosing, 2 ready. The mod read 0 as a
//   partner, so every host's costume went out four times in an empty lobby and never once the partner had come (and the
//   host's card said NO ROGUE MOD six seconds into every lobby, with nobody in it).
// - RE5 puts a seat back to a costume of its own (the host's read slot 2 on both PCs as the partner came in), and nothing
//   looked again.
//
// So the seat is read every frame, put back when RE5 changed it, and sent to a partner from the moment they are there; the
// host's start waits for both seats; and the match's own setup gets both seats' costumes once more (host.cpp). No game memory
// here.
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "re5_layout.h"

namespace rmre5::online_costume {

// The partner's seat as RE5's lobby has it (+0x670). State: 1 choosing, 2 ready; -1 nobody.
constexpr bool PartnerHere(int seatStatus) { return seatStatus > 0; }
constexpr int PartnerState(int seatStatus) { return PartnerHere(seatStatus) ? seatStatus : -1; }

// The host's start waits this long after its own last pick: the partner's match setup goes by the pick as published in the
// Steam lobby, which came 0.5 to 0.8 s after RE5's own seat message in the logs.
inline constexpr double kPickSettles = 1.5;

// What the lobby's frame does with this player's own seat: nothing; Again: the costume sent (1, 3, 5 and 7 s after the latest
// of the partner's coming, READY and the last pick worn); Repeat: sent again while both wait (every 5 s, said once);
// PutBack: RE5 gave the seat another costume, so the player's goes back on it and out to the partner.
enum class Send { No, Again, Repeat, PutBack };

class Watch {
public:
    // `tick` in milliseconds; `worn` the costume slot this player's pick put on the seat (-1: none yet), `seatNow` the one
    // RE5's lobby holds for that seat now (-1: not read).
    Send Step(std::uint32_t tick, bool partnerHere, bool ready, int worn, int seatNow) {
        if (worn < 0) {
            *this = {};
            return Send::No;
        }
        if (!started_ || (partnerHere && !partner_) || (ready && !ready_) || worn != worn_) {
            from_ = tick;
            sends_ = 0;
        }
        started_ = true;
        partner_ = partnerHere;
        ready_ = ready;
        worn_ = worn;
        if (seatNow >= 0 && seatNow != worn && (!putBacks_ || tick - putBackAt_ >= kPutBackEveryMs)) {
            ++putBacks_;
            putBackAt_ = tick;
            return Send::PutBack;
        }
        if (!partnerHere) return Send::No;
        if (sends_ < kSends) {
            if (tick - from_ < 1000u + 2000u * static_cast<std::uint32_t>(sends_)) return Send::No;
            ++sends_;
            last_ = tick;
            return Send::Again;
        }
        if (tick - last_ < kRepeatMs) return Send::No;
        last_ = tick;
        return Send::Repeat;
    }
    int sends() const { return sends_; }
    int putBacks() const { return putBacks_; }

    static constexpr int kSends = 4;
    static constexpr std::uint32_t kRepeatMs = 5000;
    static constexpr std::uint32_t kPutBackEveryMs = 250;

private:
    bool started_ = false, partner_ = false, ready_ = false;
    int worn_ = -1, sends_ = 0, putBacks_ = 0;
    std::uint32_t from_ = 0, last_ = 0, putBackAt_ = 0;
};

// Whether the host's start waits for the two seats to hold what the two players readied: the host's own costume, then the
// partner's as they published it (-1: not known, nothing to wait for). DAILY FOR TWO waits as long as it takes, since its run
// is refused with another character; any other run waits kSeatWaitSeconds once both are READY and then starts as it is.
enum class Hold { None, Own, Partner };
inline constexpr double kSeatWaitSeconds = 12.0;
constexpr Hold StartHold(int worn, int seatNow, int partnerPick, int partnerNow, bool daily, double bothReadyFor) {
    if (!daily && bothReadyFor >= kSeatWaitSeconds) return Hold::None;
    if (worn >= 0 && seatNow >= 0 && seatNow != worn) return Hold::Own;
    if (partnerPick >= 0 && partnerNow != partnerPick) return Hold::Partner;
    return Hold::None;
}

// The costume a seat loads the match with: the player's own where it is known and the seat holds another (-1: as it is).
constexpr int SetupCostume(int wanted, int seatNow) { return wanted >= 0 && wanted <= 31 && wanted != seatNow ? wanted : -1; }

// A Duo match's two seats at its setup, from game work's slots: +0x574 is this PC's player slot, +0x578 the host's
// (research/re5-engine-map.md, "A computer player online"). `ok` false when they do not make a two-player match this PC's
// role fits (a guest's own slot is never the host's). The 2026-12-20 setup read the two the other way round: a guest wrote
// its own costume on the host's seat and the host's on its own, so its startup took the host's body for its own and the
// host stopped arena 1 ("Peer selection or per-player profile is unsupported", the Deck's try of 2026-12-21).
struct SetupSeats {
    bool ok = false;
    int local = -1;
    int partner = -1;
};
constexpr SetupSeats SeatsAtSetup(int ownSlot, int hostSlot, bool host) {
    if (ownSlot < 0 || ownSlot > 1 || hostSlot < 0 || hostSlot > 1 || host != (ownSlot == hostSlot)) return {};
    return {true, ownSlot, 1 - ownSlot};
}
// The same from game work itself: `read(offset)` reads an int32 at game work + offset (host.cpp: ReadOr).
template <class Read>
SetupSeats SeatsAtSetupIn(Read&& read, bool host) {
    return SeatsAtSetup(read(re5::off::kGameOwnSlot), read(re5::off::kGameHostSlot), host);
}

}  // namespace rmre5::online_costume
