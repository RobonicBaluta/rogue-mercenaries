#pragma once

// The online stand-in (2026-12-21, the "Online: the next steps" workshop's T1, the user's pick "guest": "A stand-in on the Deck,
// you play the test PC"). The user tests online alone on two machines, and every screen between arenas waits for both players.
// With dev "online_stand_in" in a machine's adapter.json, that machine answers those screens by itself, as a press of its
// player's would (online_stage_ui::Model::StandInTurn): the stage clear goes on, the first reward is taken, the shop is left (a
// refined gun's element first: the first one offered), a route or a "?" stop gets the partner's vote, a pick takes its first
// choice. In a fight it does nothing (online_local_invulnerable keeps that player alive). Pure: the view in, the row out.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "online_intermission_messages.h"

namespace rmre5::stand_in {

// A screen shown this long before the stand-in answers it, so the player sees what it did.
constexpr double kDelay = 1.5;
// A vote that has waited this long for the partner's: the first open choice (the partner may be waiting for this one).
constexpr double kPartnerWait = 60.0;
// A screen's answers that did not go through (held back on this machine: a "?" stop's choice that hands over an item it does
// not hold; or refused by the host: a stale view) are tried again; a choice that failed this often is passed over, and after
// kMostSends sends on one screen it is left to the player.
constexpr int kFailsToSkip = 2;
constexpr int kMostSends = 6;

// The answers on one screen that did not go through, by kind and choice.
class Tries {
public:
    void Fail(online_intermission::Kind kind, std::uint8_t choice) {
        for (std::size_t i = 0; i < count_; ++i)
            if (items_[i].kind == kind && items_[i].choice == choice) { ++items_[i].fails; return; }
        if (count_ < items_.size()) items_[count_++] = {kind, choice, 1};
    }
    bool Skips(online_intermission::Kind kind, std::uint8_t choice) const {
        for (std::size_t i = 0; i < count_; ++i)
            if (items_[i].kind == kind && items_[i].choice == choice) return items_[i].fails >= kFailsToSkip;
        return false;
    }
private:
    struct Item {
        online_intermission::Kind kind = online_intermission::Kind::Purchase;
        std::uint8_t choice = 0;
        int fails = 0;
    };
    std::array<Item, 8> items_{};
    std::size_t count_ = 0;
};

namespace detail {
// A row the stand-in may send: open, and not passed over after failing.
inline bool Open(const online_intermission::Row& row, const Tries& tries) { return row.enabled && !tries.Skips(row.kind, row.choice); }
inline int First(const online_intermission::View& view, const Tries& tries, bool (*want)(online_intermission::Kind)) {
    for (int i = 0; i < view.count && i < static_cast<int>(view.rows.size()); ++i)
        if (Open(view.rows[static_cast<std::size_t>(i)], tries) && want(view.rows[static_cast<std::size_t>(i)].kind)) return i;
    return -1;
}
inline int WithChoice(const online_intermission::View& view, const Tries& tries, online_intermission::Kind kind, int choice) {
    for (int i = 0; i < view.count && i < static_cast<int>(view.rows.size()); ++i) {
        const auto& row = view.rows[static_cast<std::size_t>(i)];
        if (Open(row, tries) && row.kind == kind && row.choice == choice) return i;
    }
    return -1;
}
// The partner's vote on this view (-1: none yet): a route's from the view, a stop's from its block.
inline int PartnerVote(const online_intermission::View& view, int localSeat) {
    if (view.phase == online_intermission::Phase::Route) return view.partnerVote;
    const int seat = localSeat == 1 ? 0 : 1;
    return view.stop.votes[static_cast<std::size_t>(seat)] ? view.stop.votes[static_cast<std::size_t>(seat)] - 1 : -1;
}
}  // namespace detail

// The view's row the stand-in sends (-1: nothing to send: not its screen, its answer already in, or still waiting for the
// partner's vote). `localSeat` is this machine's seat (0 or 1); `partnerWaited` how long this vote has waited for the partner's;
// `tries` the screen's answers that did not go through.
inline int Row(const online_intermission::View& view, int localSeat, double partnerWaited, const Tries& tries = {}) {
    using online_intermission::Kind;
    using online_intermission::Phase;
    switch (view.phase) {
        case Phase::Shop: {
            // A gun refined to Epic takes its element first, in the shop's own phase (online_intermission_run.h).
            const int element = detail::First(view, tries, [](Kind k) { return k == Kind::ChooseElement; });
            return element >= 0 ? element : detail::First(view, tries, [](Kind k) { return k == Kind::LeaveShop; });
        }
        case Phase::Pick:
            return detail::First(view, tries, [](Kind k) { return k == Kind::ChooseElement || k == Kind::PickStop; });
        case Phase::Route:
        case Phase::Stop: {
            const Kind kind = view.phase == Phase::Route ? Kind::VoteRoute : Kind::VoteStop;
            const auto isVote = view.phase == Phase::Route ? +[](Kind k) { return k == Kind::VoteRoute; }
                                                           : +[](Kind k) { return k == Kind::VoteStop; };
            const int open = detail::First(view, tries, isVote);
            if (open < 0) return -1;  // this seat's vote is in (a stop's rows close), or none is open
            const int theirs = detail::PartnerVote(view, localSeat);
            if (theirs >= 0) {
                const int same = detail::WithChoice(view, tries, kind, theirs);
                return same >= 0 ? same : open;  // the partner's pick is closed to this seat (a stop's cost): the first open
            }
            return partnerWaited >= kPartnerWait ? open : -1;
        }
        default:
            return -1;  // Waiting, Chosen, the run's end: nothing to answer (the end's RETURN is the player's)
    }
}

// What the stand-in did with `row`, for the log.
inline std::string Said(const online_intermission::View& view, int localSeat, int row) {
    using online_intermission::Kind;
    if (row < 0 || row >= view.count || row >= static_cast<int>(view.rows.size())) return {};
    const auto& r = view.rows[static_cast<std::size_t>(row)];
    const int theirs = detail::PartnerVote(view, localSeat);
    switch (r.kind) {
        case Kind::LeaveShop: return "left the shop";
        case Kind::ChooseElement: return "took the first element offered: " + r.title;
        case Kind::PickStop: return "took the stop's first pick: " + r.title;
        case Kind::VoteRoute:
        case Kind::VoteStop:
            return std::string(r.kind == Kind::VoteRoute ? "voted for the route " : "voted for the stop's choice ") + r.title +
                   (theirs == r.choice ? " (the partner's vote)"
                    : theirs >= 0      ? " (the first open one: the partner's pick can't be taken here)"
                                       : " (the first open one: no partner's vote after a minute)");
        default: return "sent " + r.title;
    }
}

}  // namespace rmre5::stand_in
