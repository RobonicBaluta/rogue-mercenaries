#pragma once

// A "?" stop's weapons rule on an arena (Wesker's Test, configs/stops.json; rm/stops.h StopArenaMods::weapons), the Next
// Improvements workshop, 2026-12-10: "Prove him wrong: guns put away for the next arena, knife and a flash grenade every
// 15 s"; "Handguns only: no shotguns, rifles or magnums next arena; 8,000 Naira". What the rule holds, where held items go
// back at the arena's end, the flash grenades' clock, the arena's card on the HUD and the stage's end line. The run decides
// the prize (rm::ArenaResult::rule_done). Online since 2026-12-22 (card E, online_weapons_rule.h): the guns stay in the bag
// there and the hands keep off them (Terms::kept). No engine or drawing here: mod.cpp holds and gives back, hud_modules.inc
// draws the card.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "contract_card.h"
#include "native_menu.h"
#include "rm/economy.h"

namespace rmre5::weaponsrule {

enum class Rule { None, Knife, Handguns };

inline Rule Parse(std::string_view s) { return s == "knife" ? Rule::Knife : s == "handguns" ? Rule::Handguns : Rule::None; }

// The thrown items (re5-engine-map.md's inventory row): 0x0106 hand grenade, 0x0107 incendiary, 0x0108 flash, 0x010A
// proximity bomb.
constexpr std::uint32_t kFlashGrenade = 0x0108;
inline bool IsThrown(std::uint32_t id) { return id == 0x0106 || id == 0x0107 || id == kFlashGrenade || id == 0x010A; }

// A grid item as the rule reads it.
struct Item {
    std::uint32_t id = 0;
    bool gun = false;      // a weapon other than the knife and the thrown items (the stun rod and the longbow too)
    bool handgun = false;  // its category is the handguns'
};

// Whether the rule holds it until the arena's end: "knife" every gun and every thrown item but the flash grenade, "handguns"
// every gun that is not a handgun (thrown items stay: they are no guns).
inline bool Held(Rule rule, const Item& it) {
    switch (rule) {
        case Rule::Knife: return it.gun || (IsThrown(it.id) && it.id != kFlashGrenade);
        case Rule::Handguns: return it.gun && !it.handgun;
        case Rule::None: return false;
    }
    return false;
}

constexpr int kCells = 9;

// A grid cell (empty: id 0).
struct Cell {
    std::uint32_t id = 0;
    int count = 0;         // a gun's rounds, a stack's count
    std::string gun;       // the run's gun it is (a unique beside its base gun keeps to it)
    bool weapon = false;   // a gun (never stacked, never put aside for another)
    int stack_max = 0;     // a stack's most (0: a gun)
};
using Grid = std::array<Cell, kCells>;

// An item held for the arena: where it was (-1: not known, taken from the hands) and what it was.
struct HeldItem {
    int cell = -1;
    Cell what;
};

// Whether the run's gun `instance` is still the player's: one of their grid's records is it (`records`), the rule has it until
// the arena's end (`away`: HeldItem::what.gun), or the run's storage has it. The storage keeps no run id: its `stored` records
// of the item are the first of the base's guns (`guns`, the plain one first) that are neither in the grid nor away.
// The clear drops every gun that is not (RunController::PruneLostWeapons) before the held ones are given back. MrPatriot,
// 2026-12-15: "instead of giving back the beloved Thunderclap, he just gave me a normal Grenade Launcher".
inline bool StillTheirs(std::string_view instance, const std::vector<std::string>& guns, const std::vector<std::string>& records,
                        const std::vector<std::string>& away, int stored) {
    const auto in = [](const std::vector<std::string>& list, std::string_view id) {
        return std::any_of(list.begin(), list.end(), [id](const std::string& s) { return s == id; });
    };
    if (instance.empty()) return false;
    if (in(records, instance) || in(away, instance)) return true;
    for (const std::string& gun : guns) {
        if (in(records, gun) || in(away, gun)) continue;
        if (stored-- <= 0) return false;
        if (gun == instance) return true;
    }
    return false;
}

// Where the held items go back.
struct Return {
    Grid grid;                  // the grid with them
    std::vector<Cell> storage;  // what found no room (to the run's storage), held items or what a gun put aside
};

// The grid's end of the arena with the held items back: a gun to its own cell when free, else the first free one, else in
// place of what is in its cell (that to the run's storage; never another gun), else the storage; a stack tops up one of its
// own first, then its own cell, then a free one, else the storage.
inline Return PlanReturn(const Grid& now, const std::vector<HeldItem>& held) {
    Return r;
    r.grid = now;
    const auto freeCell = [&r]() -> int {
        for (int c = 0; c < kCells; ++c) {
            if (r.grid[static_cast<std::size_t>(c)].id == 0) return c;
        }
        return -1;
    };
    const auto own = [](int cell) { return cell >= 0 && cell < kCells ? cell : -1; };
    for (const HeldItem& h : held) {
        if (!h.what.weapon || h.what.id == 0) continue;
        const int mine = own(h.cell);
        int at = mine >= 0 && r.grid[static_cast<std::size_t>(mine)].id == 0 ? mine : freeCell();
        if (at < 0) {
            // A full grid: its own cell's stack goes to the storage, else any stack's.
            if (mine >= 0 && !r.grid[static_cast<std::size_t>(mine)].weapon) at = mine;
            for (int c = 0; at < 0 && c < kCells; ++c) {
                if (!r.grid[static_cast<std::size_t>(c)].weapon) at = c;
            }
            if (at >= 0) r.storage.push_back(r.grid[static_cast<std::size_t>(at)]);
        }
        if (at < 0) {
            r.storage.push_back(h.what);
            continue;
        }
        r.grid[static_cast<std::size_t>(at)] = h.what;
    }
    for (const HeldItem& h : held) {
        if (h.what.weapon || h.what.id == 0 || h.what.count <= 0) continue;
        int left = h.what.count;
        for (Cell& c : r.grid) {
            if (left <= 0) break;
            if (c.id != h.what.id || c.weapon) continue;
            const int room = std::max(0, std::max(c.stack_max, h.what.stack_max) - c.count);
            const int put = std::min(room, left);
            c.count += put;
            left -= put;
        }
        if (left <= 0) continue;
        const int mine = own(h.cell);
        const int at = mine >= 0 && r.grid[static_cast<std::size_t>(mine)].id == 0 ? mine : freeCell();
        Cell back = h.what;
        back.count = left;
        if (at < 0) r.storage.push_back(back);
        else r.grid[static_cast<std::size_t>(at)] = back;
    }
    return r;
}

// The flash grenades' clock: one at the arena's start, then one every `every` seconds of play while fewer than `most` are
// held. At `most` the clock waits from the start again, so a throw from a full hand brings the next one `every` later.
struct FlashClock {
    bool started = false;
    double owed = 0.0;  // seconds counted towards the next one
};

// One tick: `dt` seconds of play (0 while paused), `held` flash grenades now. True: give one now.
inline bool FlashDue(FlashClock& c, double dt, int held, double every, int most) {
    if (every <= 0.0 || most <= 0) return false;
    if (!c.started) {
        c.started = true;
        c.owed = 0.0;
        return held < most;
    }
    if (held >= most) {
        c.owed = 0.0;
        return false;
    }
    c.owed += std::max(0.0, dt);
    if (c.owed + 1e-9 < every) return false;
    c.owed = 0.0;
    return true;
}

// Whole seconds to the next one, rounded up.
inline int FlashSecondsLeft(const FlashClock& c, double every) {
    return std::max(0, static_cast<int>(std::ceil(std::max(0.0, every - c.owed) - 1e-9)));
}

// What the arena's card and the stage's end show.
struct Terms {
    Rule rule = Rule::None;
    std::string title;      // the stop's ("Wesker's Test")
    std::int64_t naira = 0; // the clear's Naira
    std::string perk;       // the clear's perk's name ("Wesker's Approval")
    double flash_every = 0.0;
    int flash_most = 0;
    bool kept = false;      // online: the guns stayed in the bag, the hands kept off them (online_weapons_rule.h)
};

// The menu fonts have no apostrophe or colon (mod.cpp's Plain): "Wesker's Test" shows as WESKERS TEST.
inline std::string Shown(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), '\''), s.end());
    for (char& ch : s) {
        if (ch == ':' || ch == ';') ch = ',';
    }
    return s;
}

inline std::string Goal(Rule rule) {
    return rule == Rule::Knife ? "KNIFE AND FLASHES ONLY" : rule == Rule::Handguns ? "HANDGUNS ONLY" : std::string();
}

// What it pays: "+N8,000", "WESKERS APPROVAL".
inline std::string Pay(const Terms& t) {
    std::string pay = t.naira > 0 ? "+" + rm::NairaText(t.naira) : std::string();
    if (!t.perk.empty()) pay += (pay.empty() ? "" : "  ") + contract::Upper(Shown(t.perk));
    return pay;
}

// The arena's card: the stop's name, the rule, its prize; with flash grenades, the next one's clock and its bar.
inline contract::Card Live(const Terms& t, const FlashClock& clock, int flashes_held) {
    contract::Card c;
    c.head = contract::Upper(Shown(t.title.empty() ? std::string("The rule") : t.title));
    c.goal = Goal(t.rule);
    c.pay = Pay(t);
    if (t.flash_every > 0.0 && t.flash_most > 0) {
        if (flashes_held >= t.flash_most) {
            c.status = "FLASH GRENADES FULL";
        } else {
            const int left = FlashSecondsLeft(clock, t.flash_every);
            char text[40];
            std::snprintf(text, sizeof(text), "NEXT FLASH %d:%02d", left / 60, left % 60);
            c.status = text;
            c.target = std::max(1, static_cast<int>(std::lround(t.flash_every * 10.0)));
            c.progress = std::clamp(static_cast<int>(std::lround(clock.owed * 10.0)), 0, c.target);
        }
    } else {
        c.status = t.kept ? "YOUR OTHER GUNS STAY IN THE BAG" : "YOUR GUNS COME BACK AT THE CLEAR";
    }
    return c;
}

// The stage's end: passed (the clear paid) or not (an arena ended early from the RUN card), and the line for the messages.
struct End {
    bool done = false;
    std::string label, sub, toast;
    std::int64_t naira = 0;
};

inline End Settle(const Terms& t, bool done) {
    End e;
    e.done = done;
    const std::string name = contract::Upper(Shown(t.title.empty() ? std::string("The rule") : t.title));
    e.label = name + (done ? " PASSED" : " FAILED");
    e.naira = done ? std::max<std::int64_t>(0, t.naira) : 0;
    const std::string what = t.rule == Rule::Knife ? "Knife and flash grenades only." : "Handguns only.";
    if (done) {
        e.sub = t.kept ? what : what + " Your guns are back.";
        if (!t.perk.empty()) e.sub += " " + Shown(t.perk) + " is yours.";
        e.toast = Shown(t.title) + " passed";
        if (e.naira > 0) e.toast += ", plus " + rm::NairaText(e.naira);
        if (!t.perk.empty()) e.toast += ", " + Shown(t.perk);
    } else {
        e.sub = t.kept ? "The arena was ended early. No prize." : "The arena was ended early. Your guns are back, no prize.";
        e.toast = Shown(t.title) + " failed, no prize";
    }
    return e;
}

inline nativemenu::StageClear::Line ClearLine(const End& e) {
    using Line = nativemenu::StageClear::Line;
    if (e.done && e.naira > 0) return Line{e.label, e.sub, "", "+", e.naira, -1, true};
    return Line{e.label, e.sub, e.done ? "DONE" : "FAILED", "", -1, -1, false};
}

}  // namespace rmre5::weaponsrule
