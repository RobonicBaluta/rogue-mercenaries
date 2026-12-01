#pragma once

// B, the reel of loot (the user's pick on the Loot Box Workshop, 2026-12-01: "closest to a Counter-Strike case"): a style
// stage's boxes as the cards of the roulette's reel. The reel lands on the boxes' best reward; the cards before it are
// drawn as the boxes draw (a gun, Naira or an item, by the rewards' weights) at the tiers of the stage's wheel (S+: the S
// wheel's), the same each time the screen is built (their own stream by the roulette's id). intermission_panel.cpp draws it.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "intermission_screens.h"
#include "native_menu.h"
#include "rm/content.h"
#include "rm/rarity.h"
#include "rm/rng.h"
#include "rm/run_state.h"

namespace rmre5::lootreel {

inline constexpr int kCards = 40;
inline constexpr int kStop = 34;
inline constexpr std::uint32_t kCommonArgb = 0xFFD9D9D9u;  // common: the grey of today's colours

inline std::string Caps(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

// A reward as a card: its picture (a gun's or an item's own, a perk's icon, Naira's sign), its name, its rarity line.
inline nativemenu::Roulette::Card Card(const rm::Content& content, const rm::OfferView& o) {
    nativemenu::Roulette::Card card;
    const std::uint32_t colour = intermission::RarityColour(o.rarity);
    card.argb = colour ? colour : kCommonArgb;
    card.gameItem = intermission::OfferGameItem(&content, o.kind, o.id);
    card.icon = intermission::OfferIcon(&content, o.kind, o.id);
    card.sub = Caps(o.rarity);
    if (o.kind == "weapon") {
        const std::size_t cut = o.title.rfind(" (");
        card.label = Caps(cut == std::string::npos ? o.title : o.title.substr(0, cut));
        card.named = o.named;
        card.namedGun = o.named_id;  // its own picture while its mod is found
        if (o.named) card.sub = "NAMED";
    } else if (o.kind == "supplies") {
        card.naira = true;
        card.label = rm::NairaText(o.amount);
    } else if (o.kind == "item") {
        const rm::EquipmentDef* e = content.loadouts().FindEquipment(o.id);
        card.label = Caps(e != nullptr ? e->name : o.title);
        card.sub = "X" + std::to_string(e != nullptr ? std::max(1, e->bundle) : 1);
    } else {
        if (o.kind == "perk") {
            if (const rm::PerkDef* perk = content.FindPerk(o.id); perk != nullptr && !perk->icon.empty()) card.icon = perk->icon;
        }
        card.label = Caps(o.title);
    }
    return card;
}

// What a reward is worth to the reel (it lands on the boxes' best): its rarity first, a named gun above its rarity, a gun
// or a perk over Naira over an item, more Naira over less.
inline double Worth(const rm::OfferView& o) {
    const auto rarity = rm::ParseRarity(o.rarity);
    double w = (rarity ? static_cast<double>(rm::RarityIndex(*rarity)) : 0.0) * 10.0;
    if (o.named) w += 5.0;
    if (o.kind == "weapon" || o.kind == "perk") w += 2.0;
    else if (o.kind == "supplies") w += 1.0 + static_cast<double>(o.amount) / 1.0e7;
    return w;
}

// The boxes' best reward (null: no loot).
inline const rm::OfferView* Best(const rm::RunSnapshot& s) {
    const rm::OfferView* best = nullptr;
    for (const auto& box : s.style_boxes) {
        for (const auto& o : box.loot) {
            if (best == nullptr || Worth(o) > Worth(*best)) best = &o;
        }
    }
    return best;
}

// The reel for a style stage's boxes onto `wheel` (its id set): kCards cards, the boxes' best at kStop. The cards going
// by show no gun still locked behind its Credits (`unlocked`: the profile's; none given: every priced gun is locked), as
// no box holds one (rewards.cpp OfferableWeapons).
inline void Fill(nativemenu::Roulette& wheel, const rm::RunSnapshot& s, const rm::Content& content,
                 const rm::StringSet* unlocked = nullptr) {
    wheel.reel.clear();
    wheel.reelStop = -1;
    const rm::OfferView* best = Best(s);
    if (best == nullptr) return;
    const rm::EconomyConfig& eco = content.economy();
    std::vector<int> tiers = s.style_wheel;
    if (tiers.empty()) {
        const auto& counts = eco.style.wheel[4];
        for (std::size_t tier = 0; tier < counts.size(); ++tier) {
            for (int i = 0; i < counts[tier]; ++i) tiers.push_back(static_cast<int>(tier));
        }
    }
    if (tiers.empty()) tiers.push_back(0);
    std::vector<const rm::WeaponBaseDef*> guns;
    for (const rm::WeaponBaseDef& w : content.weapons()) {
        const bool locked = w.unlock_cost_credits > 0 && (unlocked == nullptr || unlocked->find(w.id) == unlocked->end());
        if (w.enabled && !w.build_only && !locked && w.game_item > 0) guns.push_back(&w);
    }
    std::vector<const rm::EquipmentDef*> items;
    for (const rm::EquipmentDef& e : content.loadouts().equipment) {
        if (e.game_item > 0 && e.for_weapons.empty()) items.push_back(&e);
    }
    rm::Rng rng(static_cast<std::uint64_t>(wheel.id));
    const std::array<double, 3> kinds{eco.rewards.weapon_weight, eco.rewards.supplies_weight, eco.rewards.item_weight};
    for (int i = 0; i < kCards; ++i) {
        if (i == kStop) {
            wheel.reel.push_back(Card(content, *best));
            continue;
        }
        const int tier = tiers[rng.Index(tiers.size())];
        rm::OfferView o;
        o.rarity = tier >= 0 && tier < static_cast<int>(s.style_tiers.size()) ? s.style_tiers[static_cast<std::size_t>(tier)]
                                                                               : std::string("common");
        const std::size_t kind = rng.WeightedIndex(kinds);
        if (kind == 0 && !guns.empty()) {
            const rm::WeaponBaseDef* gun = guns[rng.Index(guns.size())];
            o.kind = "weapon";
            o.id = gun->id;
            o.title = gun->name;
            // A named gun of its base now and then, at the best tier (the boxes' named_chance).
            const auto rarity = rm::ParseRarity(o.rarity);
            if (rarity && *rarity >= rm::Rarity::Legendary && rng.Chance(eco.style.named_chance)) {
                for (const rm::NamedWeaponDef& n : content.named_weapons()) {
                    if (n.base != gun->id || n.needs_mod) continue;
                    o.named = true;
                    o.named_id = n.id;
                    o.title = n.name;
                    o.rarity = std::string(rm::RarityName(n.rarity));
                    break;
                }
            }
        } else if (kind == 2 && !items.empty()) {
            const rm::EquipmentDef* e = items[rng.Index(items.size())];
            o.kind = "item";
            o.id = e->id;
            o.rarity = "common";
        } else {
            o.kind = "supplies";
            const auto rarity = rm::ParseRarity(o.rarity);
            const double scale = 1.0 + 0.5 * static_cast<double>(rarity ? rm::RarityIndex(*rarity) : 0);
            o.amount = std::max<std::int64_t>(1, std::llround(static_cast<double>(eco.rewards.supplies_bundle) * scale));
        }
        wheel.reel.push_back(Card(content, o));
    }
    wheel.reelStop = kStop;
}

}  // namespace rmre5::lootreel
