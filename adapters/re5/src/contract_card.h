#pragma once

// A "?" stop's contract (The Bounty Board, configs/stops.json; rm/stops.h StopArenaMods::contract) as the player sees it: a
// card on the arena's HUD while it runs (what it asks, what it pays, how far it is, met or broken) and a line on the stage's
// end (paid, or failed and the deposit lost). Bug report 2026-12-11 (MrPatriot, "Betting Event has no follow up"): "after the
// match is over, I should know If I got the extra money or failed ... it would be cool to have a little challenge text just
// to know it's on". The run decides it (rm::ArenaResult::contract_done). Online (since 2026-12-20, desk next-online-work's
// fixes) the host's heartbeat says its kind, count and target, and each PC reads what it pays from its own stops.json
// (OnlineTerms). No engine or drawing here (hud_modules.inc draws the card).

#include <algorithm>
#include <cstdint>
#include <string>

#include "native_menu.h"
#include "rm/economy.h"
#include "rm/rarity.h"
#include "rm/stops.h"

namespace rmre5::contract {

enum class State { Open, Met, Broken };

// What the stop's choice set (StopArenaMods' contract part).
struct Terms {
    std::string kind;          // "melee", "no_hit"; anything else: none
    int target = 0;            // the melee kills it asks for
    std::int64_t naira = 0;    // paid when met
    std::string reward;        // the pick's rarity when met ("epic")
    std::int64_t deposit = 0;  // paid when it was taken, lost when it fails
    [[nodiscard]] bool Any() const { return kind == "melee" || kind == "no_hit"; }
};

inline Terms From(const rm::StopArenaMods& m) {
    return Terms{m.contract, m.contract_target, m.contract_naira, m.contract_reward, m.contract_deposit};
}

// An online arena's contract (2026-12-20, desk next-online-work's fixes: online it was a line of text, never solo's card):
// the host's heartbeat names only its kind and a melee one's target, so its pay comes from this PC's own stops (both PCs
// have the same file: the handshake's content hash), the online version of the choice that sets that contract; its deposit
// is that choice's cost, as the run takes it (RunController::ChooseStop). None found: the kind and target with no pay.
inline Terms OnlineTerms(const rm::StopsConfig& stops, const std::string& kind, int target) {
    Terms t;
    t.kind = kind;
    t.target = kind == "melee" ? target : 0;
    for (const rm::StopDef& def : stops.stops) {
        const rm::StopDef online = rm::OnlineVersion(def);
        for (const rm::StopChoice& choice : online.choices) {
            for (const rm::StopOutcome* outcome : {&choice.win, &choice.lose}) {
                const rm::StopArenaMods& next = outcome->next;
                if (next.contract != kind || (kind == "melee" && next.contract_target != target)) continue;
                t.naira = next.contract_naira;
                t.reward = next.contract_reward;
                t.deposit = choice.cost_naira;
                return t;
            }
        }
    }
    return t;
}

inline std::string Upper(std::string s) {
    for (char& ch : s)
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    return s;
}

// "12 MELEE KILLS", "NO HITS".
inline std::string Goal(const Terms& t) {
    if (t.kind == "melee") return std::to_string(t.target) + (t.target == 1 ? " MELEE KILL" : " MELEE KILLS");
    return "NO HITS";
}

// The pick's rarity as a word ("Epic"); empty without one.
inline std::string RewardWord(const std::string& reward) {
    const auto r = rm::ParseRarity(reward);
    if (!r) return {};
    std::string w(rm::RarityName(*r));
    if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - 'a' + 'A');
    return w;
}

// "a" or "an" before a word.
inline const char* Article(const std::string& word) {
    return !word.empty() && std::string("AEIOUaeiou").find(word[0]) != std::string::npos ? "an" : "a";
}

// What it pays: "+N8,000  EPIC PICK" (the Naira sign).
inline std::string Pay(const Terms& t) {
    std::string pay = t.naira > 0 ? "+" + rm::NairaText(t.naira) : std::string();
    const std::string r = Upper(RewardWord(t.reward));
    if (!r.empty()) pay += (pay.empty() ? "" : "  ") + r + " PICK";
    return pay;
}

// Where it stands: `melee` the team's melee kills so far, `hits` the hits it took so far.
inline State Now(const Terms& t, int melee, int hits) {
    if (t.kind == "melee") return melee >= t.target ? State::Met : State::Open;
    return hits > 0 ? State::Broken : State::Open;
}

// The arena's card (a stop's weapons rule draws its own on it too: weapons_rule.h, its head the stop's name).
struct Card {
    std::string head = "CONTRACT";
    std::string goal, pay, status;
    int progress = 0, target = 0;  // a melee contract's count
    State state = State::Open;
};

inline Card Live(const Terms& t, int melee, int hits) {
    Card c;
    c.goal = Goal(t);
    c.pay = Pay(t);
    c.state = Now(t, melee, hits);
    if (t.kind == "melee") {
        c.target = std::max(0, t.target);
        c.progress = std::clamp(melee, 0, c.target);
        c.status = c.state == State::Met ? "DONE  PAID AT THE END" : std::to_string(c.progress) + " OF " + std::to_string(c.target);
    } else {
        c.status = c.state == State::Broken ? "BROKEN  YOU WERE HIT" : "UNTOUCHED SO FAR";
    }
    return c;
}

// The arena's end: met or not, and what it paid or cost. `hits` < 0: not known.
struct End {
    bool done = false;
    std::string label;  // "CONTRACT DONE", "CONTRACT FAILED"
    std::string sub;    // the line under it
    std::string toast;  // one line for the messages
    std::int64_t naira = 0;
};

// `pick`: a reward screen follows (none after the run's last arena), where a met contract's pick takes the usual one's place.
inline End Settle(const Terms& t, bool done, int melee, int hits, bool cut, bool pick) {
    End e;
    e.done = done;
    e.naira = done ? std::max<std::int64_t>(0, t.naira) : 0;
    e.label = done ? "CONTRACT DONE" : "CONTRACT FAILED";
    const std::string reward = pick ? RewardWord(t.reward) : std::string();
    std::string what;
    if (t.kind == "melee") {
        what = "Melee kills: " + std::to_string(std::max(0, melee)) + " of " + std::to_string(std::max(0, t.target)) + ".";
    } else if (done) {
        what = "Not hit once.";
    } else if (hits > 0) {
        what = hits == 1 ? "Hit once." : "Hit " + std::to_string(hits) + " times.";
    } else {
        what = "You were hit.";
    }
    if (cut && !done && t.kind == "no_hit") what = "The arena was ended early.";  // a melee one counts its kills even so
    const std::string lost = t.deposit > 0 ? "The " + rm::NairaText(t.deposit) + " deposit is lost." : std::string("No pay.");
    if (done) {
        e.sub = what + (reward.empty() ? std::string() : " Next, " + std::string(Article(reward)) + " " + reward + " pick.");
        e.toast = "Contract done";
        if (e.naira > 0) e.toast += ": +" + rm::NairaText(e.naira);
        if (!reward.empty()) e.toast += std::string(e.naira > 0 ? " and " : ": ") + Article(reward) + " " + reward + " pick";
    } else {
        e.sub = what + " " + lost;
        e.toast = "Contract failed: " + (t.deposit > 0 ? "the " + rm::NairaText(t.deposit) + " deposit is lost" : std::string("no pay"));
    }
    return e;
}

// The stage's end's line: met, its Naira counting up (or DONE); failed, FAILED.
inline nativemenu::StageClear::Line ClearLine(const End& e) {
    using Line = nativemenu::StageClear::Line;
    if (e.done && e.naira > 0) return Line{e.label, e.sub, "", "+", e.naira, -1, true};
    return Line{e.label, e.sub, e.done ? "DONE" : "FAILED", "", -1, -1, false};
}

}  // namespace rmre5::contract
