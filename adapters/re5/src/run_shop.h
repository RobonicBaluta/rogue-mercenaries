#pragma once

// The run's shop between arenas as shelves (nativemenu::RunShop; the user's Refine shop answers, 2026-12-25,
// https://claude.ai/artifact/MfGeA7arCKLo9W8FPx9JLj): "tabs don't seem to make sense based on the amount of things offered.
// Leave, refresh, all that seem to be the same as getting items". Each offer goes on one of three shelves, always in this
// order: UPGRADES (a gun's upgrade, a refine, the skill's next level), GUNS, SUPPLIES (the heal, ammo, grenades, herbs, the
// reroll token); its square's top line says what it is (UPGRADE, REFINE · EPIC, GUN · EPIC, AMMO, HEALING, TOKEN), a stripe
// in its rarity's colour runs down its left edge, its change sits in green at its foot and its price on a chip. A square you
// can't afford says how much is short; ammo for a gun you carry with less than one magazine says LOW. Solo (mod.cpp) and online
// (online_stage_ui.h) fill an Offer each and take the squares and the order from here, so their items and their choices agree.

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "native_menu.h"
#include "rm/economy.h"

namespace rmre5::runshop {

enum class Shelf { Upgrades = 0, Guns = 1, Supplies = 2 };

inline const std::vector<std::string>& ShelfNames() {
    static const std::vector<std::string> names{"UPGRADES", "GUNS", "SUPPLIES"};
    return names;
}

inline constexpr const char* kDot = " \xC2\xB7 ";  // " · " between a kind and its rarity

// One offer as the run gives it.
struct Offer {
    std::string kind;            // rm::OfferView::kind: "upgrade", "refine", "skill", "weapon", "heal", "reroll", "item", "perk"
    std::string name;            // its square's name (SquareName: "SIG 556", not "UPGRADE SIG 556")
    std::string icon;            // its icon (intermission::OfferIcon): an item's "ammo", "herb", "grenade", "fire"...
    std::string rarity;          // "common".."exotic" (any case)
    std::uint32_t rarityArgb = 0;  // its colour (intermission::RarityColour; 0 none)
    std::int64_t price = 0;
    bool bought = false;
    std::string change;          // "LV 2 > 3", "RARE > EPIC" ("" none)
    std::string gun;             // the strip's gun it is for (RunShop::Gun::key; "" none)
    std::uint32_t ammo = 0;      // an ammo offer's item (0x0201...): the guns that take it
    int quantity = 0;            // an item's count ("x12": +12 RDS on its gun)
    bool restricted = false;     // a gun the character's build cannot use: not for sale
};

// A gun carried, as the strip and the LOW rule read it.
struct Carried {
    std::string key;
    std::uint32_t ammo = 0;  // the rounds it takes (0x0201...; 0 none)
    int rounds = -1;         // in it and in the grid (-1 not known)
    int magazine = 0;        // its full magazine (0 not known)
};

inline std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    return s;
}

inline Shelf ShelfOf(const std::string& kind) {
    if (kind == "upgrade" || kind == "refine" || kind == "skill" || kind == "perk") return Shelf::Upgrades;
    if (kind == "weapon") return Shelf::Guns;
    return Shelf::Supplies;  // heal, reroll, item, supplies
}

// An item's kind by its icon (intermission_item_icons.h EquipmentIcon / CategoryIcon).
inline std::string ItemKind(const std::string& icon) {
    if (icon == "ammo") return "AMMO";
    if (icon == "herb" || icon == "medkit" || icon == "heal" || icon == "syringe" || icon == "egg") return "HEALING";
    if (icon == "grenade" || icon == "fire" || icon == "flash") return "GRENADE";
    if (icon == "mine") return "MINE";
    return "ITEM";
}

// Its square's top line: what it is, and the rarity where it says something (a gun for sale, a refine's tier, a perk).
inline std::string KindLine(const Offer& o) {
    const std::string rarity = Upper(o.rarity);
    const bool shown = !rarity.empty() && rarity != "COMMON";
    if (o.kind == "upgrade") return "UPGRADE";
    if (o.kind == "refine") return shown ? "REFINE" + std::string(kDot) + rarity : "REFINE";
    if (o.kind == "skill") return "SKILL";
    if (o.kind == "weapon") return shown ? "GUN" + std::string(kDot) + rarity : "GUN";
    if (o.kind == "perk") return shown ? "PERK" + std::string(kDot) + rarity : "PERK";
    if (o.kind == "heal") return "HEALING";
    if (o.kind == "reroll") return "TOKEN";
    if (o.kind == "supplies") return "NAIRA";
    return ItemKind(o.icon);
}

// A square's name: what it is for, the top line saying what it is ("UPGRADE" over "SIG 556", "REFINE · EPIC" over "VZ61",
// "GUN · RARE" over "M93R"). `title` the offer's own ("Upgrade SIG 556 to Lv 3", "Refine VZ61", "M93R (rare)", "Quick Shot to
// Lv 2"); the reroll token is the REROLL TOKEN (the user's answers: "the token becomes REROLL TOKEN").
inline std::string SquareName(const std::string& kind, const std::string& title, const std::string& rarity) {
    std::string t = title;
    const auto drop = [&t](const std::string& prefix) {
        if (t.size() > prefix.size() && t.compare(0, prefix.size(), prefix) == 0) t.erase(0, prefix.size());
    };
    const auto cutLevel = [&t] {
        if (const auto at = t.rfind(" to Lv "); at != std::string::npos && at > 0) t.erase(at);
    };
    if (kind == "reroll") return "REROLL TOKEN";
    if (kind == "upgrade") {
        drop("Upgrade ");
        cutLevel();
    } else if (kind == "skill") {
        cutLevel();
    } else if (kind == "refine") {
        drop("Refine ");
    } else if (kind == "weapon" && !rarity.empty()) {
        const std::string tail = " (" + rarity + ")";
        if (t.size() > tail.size() && t.compare(t.size() - tail.size(), tail.size(), tail) == 0) t.erase(t.size() - tail.size());
    }
    return Upper(t);
}

// The order the squares are shown in: by shelf (UPGRADES, GUNS, SUPPLIES), each shelf as the run lists it. By position, the
// offer's index.
inline std::vector<int> Order(const std::vector<Offer>& offers) {
    std::vector<int> order;
    for (int shelf = 0; shelf < 3; ++shelf) {
        for (int i = 0; i < static_cast<int>(offers.size()); ++i) {
            if (static_cast<int>(ShelfOf(offers[static_cast<std::size_t>(i)].kind)) == shelf) order.push_back(i);
        }
    }
    return order;
}

// Ammo under one magazine for a gun carried (the user's quick pick "LOW on ammo you need"): the guns that take it, all of them
// with fewer rounds than a full magazine. False when nothing carried takes it or a count is not known.
inline bool Low(const Offer& o, const std::vector<Carried>& carried) {
    if (o.ammo == 0 || o.bought) return false;
    bool any = false;
    for (const Carried& g : carried) {
        if (g.ammo != o.ammo || g.rounds < 0 || g.magazine <= 0) continue;
        if (g.rounds >= g.magazine) return false;
        any = true;
    }
    return any;
}

// The guns an offer lights in the strip: an upgrade's or a refine's gun; ammo's, each gun that takes it.
inline std::vector<std::string> GunsOf(const Offer& o, const std::vector<Carried>& carried) {
    std::vector<std::string> out;
    if (!o.gun.empty()) out.push_back(o.gun);
    if (o.ammo != 0) {
        for (const Carried& g : carried) {
            if (g.ammo == o.ammo && std::find(out.begin(), out.end(), g.key) == out.end()) out.push_back(g.key);
        }
    }
    return out;
}

// The squares, in Order(offers)'s order. `money` the Naira the player has; `tokens` / `tokenMax` the reroll tokens (-1: not
// known, no "YOU HAVE" line).
inline std::vector<nativemenu::RunShop::Square> Squares(const std::vector<Offer>& offers, const std::vector<int>& order, std::int64_t money,
                                                        const std::vector<Carried>& carried, int tokens, int tokenMax) {
    std::vector<nativemenu::RunShop::Square> out;
    for (const int index : order) {
        if (index < 0 || index >= static_cast<int>(offers.size())) continue;
        const Offer& o = offers[static_cast<std::size_t>(index)];
        nativemenu::RunShop::Square sq;
        sq.shelf = static_cast<int>(ShelfOf(o.kind));
        sq.kind = KindLine(o);
        sq.name = o.name;
        sq.rarity = o.rarityArgb & 0x00FFFFFFu;
        sq.change = o.change;
        sq.bought = o.bought;
        sq.price = o.bought ? std::string() : o.price > 0 ? rm::NairaText(o.price) : std::string("FREE");
        sq.afford = o.bought || (o.price <= money && !o.restricted);
        sq.low = Low(o, carried);
        if (o.restricted && !o.bought) {
            sq.note = "CAN'T USE";
            sq.noteShort = true;
        } else if (!sq.afford) {
            sq.note = "SHORT " + rm::NairaText(o.price - money);  // short already past ten thousand: "₦32.6K"
            sq.noteShort = true;
        } else if (o.kind == "reroll" && tokens >= 0 && tokenMax > 0) {
            sq.note = "YOU HAVE " + std::to_string(tokens) + " OF " + std::to_string(tokenMax);
        }
        sq.guns = GunsOf(o, carried);
        if (!o.change.empty()) sq.gunChange = o.change;
        else if (o.ammo != 0 && o.quantity > 0) sq.gunChange = "+" + std::to_string(o.quantity) + " RDS";
        out.push_back(std::move(sq));
    }
    return out;
}

// A refine's change: its tier now and after ("RARE > EPIC"), from rm::RarityName's words.
inline std::string TierChange(const std::string& from, const std::string& to) {
    if (from.empty() || to.empty()) return {};
    return Upper(from) + " > " + Upper(to);
}

}  // namespace rmre5::runshop
