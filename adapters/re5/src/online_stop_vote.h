#pragma once

// "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next": online stops come next; N3 "vote": "Every
// choice at a stop is one vote for both, and a split vote is drawn."). The vote at one stop between the two seats, and what
// of a choice's outcome goes to each player (their own copy) and what once to the team. No engine, network or session here:
// HostSession (online_run_session.h) holds one and settles the stop with the core's ChooseStop.
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "rm/routes.h"
#include "rm/stops.h"

namespace rmre5::online_stops {

// The seats an online run has room for (desk 4-player-online-coop, 2026-12-29): the host's and up to three guests'. A pair's run
// uses the first two.
inline constexpr int kMaxSeats = 4;

// Why a vote was not taken.
enum class Refusal { None, NotOpen, Settled, AlreadyVoted, NoSuchChoice, ChoiceClosed };

inline const char* RefusalText(Refusal r) {
    switch (r) {
        case Refusal::None: return "taken";
        case Refusal::NotOpen: return "that stop's vote is not open";
        case Refusal::Settled: return "the stop's vote is already settled";
        case Refusal::AlreadyVoted: return "this player already voted";
        case Refusal::NoSuchChoice: return "no such choice at this stop";
        case Refusal::ChoiceClosed: return "that choice cannot be taken (its Naira, its item or an open loan)";
    }
    return "refused";
}

// A loan at a stop online with one purse for both (2026-12-28): online plays its choices' online version, whose lines say each
// player gets the Naira and owes it whole (RunController::LoanEach), true only with each player's own Naira. A run saved
// before own wallets (2026-12-21) and continued has one purse: the core would lend and collect it once for the team while the
// lines promise each, so the choice is closed there (the vote refused, the row greyed with why). Refuse stays open.
inline bool SharedPurseLoan(const rm::StopChoice& c, bool ownWallets) {
    return !ownWallets && (c.win.loan.Any() || c.lose.loan.Any() || c.fight_win.loan.Any());
}
inline constexpr const char* kSharedPurseLoanText = "Not in this saved run: one purse for you both";

// One stop's vote. A stop is named by its serial (the run's stops met so far): a vote for another one is late and refused.
class StopVote {
public:
    // How many seats vote (2 to kMaxSeats; HostSession's run): every one of them before it settles.
    void SetSeats(int seats) { seats_ = seats < 2 ? 2 : seats > kMaxSeats ? kMaxSeats : seats; }
    [[nodiscard]] int Seats() const { return seats_; }
    // The stop met now: a new one opens with no votes; the same one keeps them.
    void Open(std::uint32_t serial) {
        if (open_ && serial == serial_) return;
        open_ = true;
        serial_ = serial;
        Clear();
    }
    // A player left mid-vote (M11b B9: the run goes on later): the stop comes back with its offers and no votes.
    void Reset() { Clear(); }
    // The stop is behind the players (its result applied, or the arena begun).
    void Close() {
        open_ = false;
        Clear();
    }

    // `seat`'s vote for `choice` of `choices` at stop `serial`. `allowed`: whether that seat may take it (its cost from the
    // shared Naira, its item in that player's hands). Settles once every seat's is in: the same pick goes, else the most votes,
    // a tie drawn among the tied (rm::ResolveRouteVote, the route vote's and couch co-op's).
    Refusal Record(int seat, std::uint32_t serial, int choice, int choices, bool allowed) {
        if (seat < 0 || seat >= seats_ || !open_ || serial != serial_) return Refusal::NotOpen;
        if (resolved_ >= 0) return Refusal::Settled;
        if (votes_[static_cast<std::size_t>(seat)] >= 0) return Refusal::AlreadyVoted;
        if (choice < 0 || choice >= choices) return Refusal::NoSuchChoice;
        if (!allowed) return Refusal::ChoiceClosed;
        votes_[static_cast<std::size_t>(seat)] = choice;
        const std::span<const int> cast(votes_.data(), static_cast<std::size_t>(seats_));
        const int resolved = rm::ResolveRouteVote(cast);
        if (resolved >= 0) {
            resolved_ = resolved;
            // Drawn: more than one choice had the most votes (a pair that disagrees, two against two).
            std::ptrdiff_t most = 0;
            for (const int v : cast) most = std::max(most, std::count(cast.begin(), cast.end(), v));
            int top = 0;
            for (int c = 0; c < choices; ++c) top += std::count(cast.begin(), cast.end(), c) == most ? 1 : 0;
            drawn_ = top > 1;
        }
        return Refusal::None;
    }
    // A settled vote the core refused (its cost no longer there): both vote again.
    void Unsettle() { Clear(); }

    [[nodiscard]] bool IsOpen() const { return open_; }
    [[nodiscard]] std::uint32_t Serial() const { return serial_; }
    [[nodiscard]] std::optional<int> Vote(int seat) const {
        if (seat < 0 || seat >= seats_ || votes_[static_cast<std::size_t>(seat)] < 0) return std::nullopt;
        return votes_[static_cast<std::size_t>(seat)];
    }
    [[nodiscard]] std::optional<int> Resolved() const { return resolved_ < 0 ? std::nullopt : std::optional<int>(resolved_); }
    [[nodiscard]] bool Drawn() const { return resolved_ >= 0 && drawn_; }
    // Every seat's vote, -1 for none (and for the seats past Seats()).
    [[nodiscard]] const std::array<int, kMaxSeats>& Votes() const { return votes_; }

private:
    void Clear() {
        votes_.fill(-1);
        resolved_ = -1;
        drawn_ = false;
    }
    bool open_ = false;
    std::uint32_t serial_ = 0;
    int seats_ = 2;
    std::array<int, kMaxSeats> votes_{-1, -1, -1, -1};
    int resolved_ = -1;
    bool drawn_ = false;
};

// Who hands over a choice's item (the soldier's spray): a seat that voted the settled choice and held it when voting, the
// host's first; -1 when nobody did.
inline int Giver(const std::array<int, kMaxSeats>& votes, int resolved, const std::array<bool, kMaxSeats>& holds) {
    for (int seat = 0; seat < kMaxSeats; ++seat) {
        if (votes[static_cast<std::size_t>(seat)] == resolved && holds[static_cast<std::size_t>(seat)]) return seat;
    }
    return -1;
}

// What of an outcome is the team's (once) and what each player's (their own copy).
struct OutcomeSplit {
    // Once for the team: the shared Naira (a cost paid, a gain), the run's Credits, the next arena's changes, a flag kept.
    std::int64_t cost = 0;
    std::int64_t naira = 0;
    std::int64_t credits = 0;
    bool nextArena = false;
    bool remember = false;
    bool handOver = false;  // one item handed over, by one player (Giver)
    // Each player's own: a perk, a curse, items, ammo for their own guns, healing, a hurt, reroll tokens, a pick, an element
    // to choose again.
    bool perk = false, curse = false, items = false, ammo = false, heal = false, hurt = false, rerollTokens = false,
         pick = false, element = false;
    // A loan (Irving's Loan online, 2026-12-28): its Naira whole to each player now and owed whole by each (own wallets:
    // RunController::LoanEach), so `naira` is each player's then, not the team's.
    std::int64_t loan = 0;

    [[nodiscard]] bool AnyShared() const { return cost || naira || credits || nextArena || remember || handOver; }
    [[nodiscard]] bool AnyPersonal() const { return perk || curse || items || ammo || heal || hurt || rerollTokens || pick || element || loan; }
};

inline OutcomeSplit Split(const rm::StopChoice& choice, const rm::StopOutcome& o) {
    OutcomeSplit s;
    s.cost = choice.cost_naira;
    if (o.loan.Any()) s.loan = o.naira;
    else s.naira = o.naira;
    s.credits = o.credits;
    s.nextArena = o.next.Any();
    s.remember = !o.remember.empty();
    s.handOver = choice.needs_item >= 0;
    s.perk = !o.perk.empty() || o.perk_offer > 0;
    s.curse = !o.curse.empty();
    s.items = !o.items.empty();
    s.ammo = o.ammo_all || o.ammo_in_hand;
    s.heal = o.heal > 0.0;
    s.hurt = o.hurt > 0.0;
    s.rerollTokens = o.reroll_tokens > 0;
    s.pick = o.OffersPick();
    s.element = o.element_pick;
    return s;
}

// The split in words, for the log: "team: ...; each player: ..." ("nothing" for an empty side).
inline std::string Describe(const OutcomeSplit& s) {
    std::string team, each;
    const auto add = [](std::string& to, const std::string& what) { to += (to.empty() ? "" : ", ") + what; };
    if (s.cost) add(team, "pays " + std::to_string(s.cost) + " Naira");
    if (s.naira) add(team, std::to_string(s.naira) + " Naira");
    if (s.credits) add(team, std::to_string(s.credits) + " Credits");
    if (s.nextArena) add(team, "the next arena's change");
    if (s.remember) add(team, "a flag kept");
    if (s.handOver) add(team, "one item handed over");
    if (s.perk) add(each, "a perk");
    if (s.curse) add(each, "a curse");
    if (s.items) add(each, "items");
    if (s.ammo) add(each, "ammo for their own guns");
    if (s.heal) add(each, "healing");
    if (s.hurt) add(each, "a hurt");
    if (s.rerollTokens) add(each, "reroll tokens");
    if (s.pick) add(each, "a pick of their own");
    if (s.element) add(each, "an element to choose again");
    if (s.loan) add(each, std::to_string(s.loan) + " Naira lent (their own loan, theirs to pay back)");
    return "team: " + (team.empty() ? std::string("nothing") : team) + "; each player: " + (each.empty() ? std::string("nothing") : each);
}

}  // namespace rmre5::online_stops
