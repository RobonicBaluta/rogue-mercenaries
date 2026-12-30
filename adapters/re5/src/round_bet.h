#pragma once

// The Quartermaster's Bet (configs/stops.json "quartermaster"; rm/stops.h StopArenaMods::no_ammo_drops, no_herb_drops,
// round_pay). The Next Improvements workshop, 2026-12-10: "A BSAA quartermaster bets you can't get through the next arena on
// what you carry. He'll buy back every round you don't fire." Decided: "Take the bet: no ammo drops next arena, every round
// you keep pays 40"; "Double or nothing: no ammo and no herbs, every round pays 100"; "Not today: walk on". Its rules there:
// "In the next arena, nothing drops ammo: not kills, not crates. On Double or nothing, nothing drops herbs either." and "At
// the clear, every round in your guns and your bag is counted and paid."
//
// What a round is, which ground items the bet leaves out, and what the player sees: the arena's card ("Rounds kept 64 =
// 2,560 Naira", the workshop's HUD) and the stage's end line. The run pays (rm::RunController::CompleteArena, from the count
// NoteRoundsKept gets); world.cpp leaves the drops out. Online too since 2026-12-22 (online_round_bet.h: each PC its own drops
// and its own player's rounds, the host's run pays both). No engine or drawing here (hud_modules.inc draws the card).

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "native_menu.h"
#include "rm/economy.h"
#include "rm/stops.h"

namespace rmre5::roundbet {

// The game's item categories (id >> 8): 2 ammo (0x0201 handgun ammo .. 0x0211 the rocket launcher's round), 3 healing
// (herbs, the first aid spray, eggs).
inline bool IsAmmo(std::uint32_t id) { return (id >> 8) == 2; }
inline bool IsHealing(std::uint32_t id) { return (id >> 8) == 3; }

// Whether a ground item of `id` is left out while the bet's drops are off.
inline bool Blocks(bool noAmmo, bool noHealing, std::uint32_t id) {
    if (id == 0xFFFF) return false;
    return (noAmmo && IsAmmo(id)) || (noHealing && IsHealing(id));
}

// One record of a player's grid: its item, its count (a gun's: the rounds loaded), and for a gun the ammo item it takes
// (0: none, or not a gun: the knife, a grenade, the flamethrower's fuel, the rocket launcher's single rocket).
struct Held {
    std::uint32_t id = 0;
    int count = 0;
    std::uint32_t takes = 0;
    bool free = false;  // a gun that never runs out (its unique's or the build's infinite ammo)
};

// The rounds a grid holds: every ammo item by its count (the bag), and the rounds loaded in each gun that takes ammo. Grenades,
// healing items, the knife and a gun that takes none are no rounds. A gun that never runs out keeps its rounds for nothing:
// neither its own nor the bag's of the ammo it takes count (it could fire them all and still have them).
inline int Rounds(const std::vector<Held>& held) {
    std::vector<std::uint32_t> freeAmmo;
    for (const Held& h : held) {
        if (h.free && h.takes != 0) freeAmmo.push_back(h.takes);
    }
    const auto isFree = [&](std::uint32_t ammo) { return std::find(freeAmmo.begin(), freeAmmo.end(), ammo) != freeAmmo.end(); };
    int rounds = 0;
    for (const Held& h : held) {
        if (h.count <= 0 || h.free) continue;
        if (IsAmmo(h.id) ? !isFree(h.id) : h.takes != 0) rounds += h.count;
    }
    return rounds;
}

// Which drops are off this tick: while an arena runs, its own stop's (`arena`, null outside one); between arenas the next
// arena's (`next`: its stage's items are made as it loads, before the arena begins); nothing outside a run or once the mod
// is disabled. Online: online_bet::Watch.
struct DropBlock {
    bool ammo = false;
    bool healing = false;
};
inline DropBlock BlockNow(bool running, const rm::StopArenaMods* arena, bool arenaActive, const rm::StopArenaMods& next) {
    if (!running) return {};
    if (arena != nullptr) return {arena->no_ammo_drops, arena->no_herb_drops};
    if (arenaActive) return {};
    return {next.no_ammo_drops, next.no_herb_drops};
}

// What the stop put on the arena.
struct Terms {
    std::int64_t pay = 0;  // Naira a round kept
    bool noAmmo = false;
    bool noHealing = false;
    std::uint32_t shares = 1;  // split the total once, after counting all rounds
    bool receivesRemainder = false;
    [[nodiscard]] bool Any() const { return pay > 0 || noAmmo || noHealing; }
};

inline Terms From(const rm::StopArenaMods& m) { return Terms{m.round_pay, m.no_ammo_drops, m.no_herb_drops}; }

// "NO AMMO DROPS", "NO AMMO OR HERB DROPS"; empty when nothing is off.
inline std::string DropsOff(const Terms& t) {
    if (t.noAmmo && t.noHealing) return "NO AMMO OR HERB DROPS";
    if (t.noAmmo) return "NO AMMO DROPS";
    if (t.noHealing) return "NO HERB DROPS";
    return {};
}

// What `rounds` pay now.
inline std::int64_t Worth(const Terms& t, int rounds) {
    const auto total = std::max<std::int64_t>(0, t.pay) * std::max(0, rounds);
    const auto shares = std::max(1u, t.shares);
    return total / shares + (t.receivesRemainder ? total % shares : 0);
}

// The arena's card: THE BET and what a round pays, the rounds kept, what they are worth at the end and what is off.
struct Card {
    std::string title = "THE BET";
    std::string pay;     // "40 A ROUND"
    std::string goal;    // "64 ROUNDS KEPT"
    std::string status;  // "= +N2,560 AT THE END  NO AMMO DROPS"
    int rounds = 0;
};

inline Card Live(const Terms& t, int rounds) {
    Card c;
    c.rounds = std::max(0, rounds);
    if (t.pay > 0) {
        const auto shares = std::max(1u, t.shares);
        c.pay = (t.pay % shares ? std::to_string(t.pay) + "/" + std::to_string(shares) : std::to_string(t.pay / shares)) + " A ROUND";
    }
    c.goal = std::to_string(c.rounds) + (c.rounds == 1 ? " ROUND KEPT" : " ROUNDS KEPT");
    const std::string off = DropsOff(t);
    c.status = t.pay > 0 ? "= " + rm::NairaText(Worth(t, c.rounds)) + " AT THE END" : std::string();
    if (!off.empty()) c.status += (c.status.empty() ? "" : "  ") + off;
    return c;
}

// The stage's end: what the rounds kept paid. `rounds` < 0: never counted; `cut`: the arena was ended early (no pay).
struct End {
    std::string label = "THE BET";
    std::string sub;
    std::string toast;
    std::int64_t naira = 0;
};

inline End Settle(std::int64_t pay, int rounds, std::int64_t naira, bool cut) {
    End e;
    e.naira = std::max<std::int64_t>(0, naira);
    const int kept = std::max(0, rounds);
    const std::string count = std::to_string(kept) + (kept == 1 ? " round" : " rounds");
    if (cut) {
        e.sub = "The arena was ended early. No pay.";
        e.toast = "The bet: no pay, the arena was ended early";
    } else if (kept == 0) {
        e.sub = "No rounds left. Nothing to buy back.";
        e.toast = "The bet: no rounds left";
    } else {
        e.sub = count + (pay == e.naira / kept && e.naira % kept == 0 ? " kept, " + std::to_string(pay) + " Naira each." : " kept.");
        e.toast = "The bet: " + count + " kept, +" + rm::NairaText(e.naira);
    }
    return e;
}

// The stage's end's line: its Naira counting up, or NO PAY.
inline nativemenu::StageClear::Line ClearLine(const End& e) {
    using Line = nativemenu::StageClear::Line;
    if (e.naira > 0) return Line{e.label, e.sub, "", "+", e.naira, -1, true};
    return Line{e.label, e.sub, "NO PAY", "", -1, -1, false};
}

}  // namespace rmre5::roundbet
