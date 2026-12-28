#pragma once

// The chest card online (the QoL Ideas workshop's card, 2026-12-14) with what solo's card shows (mod.cpp ChestCard), since
// 2026-12-28 (the "Online: the next batch" workshop, desk next-things-for-online: solo's chests and the Lab Bench): the gun a
// chest held in its tier's border and tag, the gun it refined ("<NAME> TO <TIER>", tagged REFINED), the charm that made it hold
// a gun (the Fidelity Card) in its note. Each PC makes its own player's card from what the host's chest said (its own ChestLoot
// on the host, online_chest::State on the guest), the names from its own content (the gameplay files are in the handshake's
// content hash, so both PCs name the same). Pure: online_arena_chests.inc pushes it.
#include <cstdint>
#include <string>

#include "intermission_screens.h"
#include "loot_cards.h"
#include "online_chest_codec.h"
#include "rm/content.h"
#include "rm/economy.h"
#include "rm/rarity.h"

namespace rmre5::online_chest {

// What a chest held, as the host's chest says it.
struct Contents {
    std::uint16_t item = 0;  // a consumable's bundle, or one gun
    std::uint32_t count = 0;
    std::uint8_t gunTier = 0;  // the gun's rarity plus one
    std::uint16_t refinedItem = 0;
    std::uint8_t refinedTier = 0;
    bool charm = false;
};
inline Contents ContentsOf(const State& s) { return {s.item, s.count, s.gunTier, s.refinedItem, s.refinedTier, s.charm}; }

// "rare" for a tier plus one; "" none.
inline std::string TierName(std::uint8_t tier) {
    return tier && tier <= kTiers ? std::string(rm::RarityName(rm::kAllRarities[tier - 1u])) : std::string();
}
inline const rm::WeaponBaseDef* GunOf(const rm::Content& content, std::uint16_t item) {
    for (const rm::WeaponBaseDef& w : content.weapons())
        if (item && w.game_item == item) return &w;
    return nullptr;
}
// The charm whose chests hold a gun (rm::CharmDef::chest_weapon_every; the Fidelity Card), by its name; "" none.
inline std::string ChestCharmName(const rm::Content& content) {
    for (const rm::CharacterDef& c : content.characters())
        for (const rm::SkinDef& s : c.skins)
            for (const rm::CharmDef& charm : s.build.charms)
                if (charm.chest_weapon_every > 0) return charm.name;
    return {};
}

// `received`: what reached the opener's grid of `c.count`; the rest is in its storage (`stored`) or sold. `supplies`: the Naira
// this player got of it.
inline lootcard::Card Card(const rm::Content& content, const Contents& c, std::uint32_t received, std::int64_t supplies, bool stored) {
    using intermission::PlainText;
    using intermission::UpperText;
    lootcard::Card card;
    card.title = "CHEST";
    const bool gun = c.count && Gun(c.item);
    if (c.charm) card.note = UpperText(PlainText(ChestCharmName(content)));
    if (gun) {
        // As solo's card: the gun whatever became of it (the note says where it went when not in the bag).
        lootcard::Part part;
        part.item = c.item;
        const rm::WeaponBaseDef* base = GunOf(content, c.item);
        part.name = UpperText(PlainText(base ? base->name : std::string("GUN")));
        part.tag = UpperText(TierName(c.gunTier));
        part.argb = intermission::RarityColour(TierName(c.gunTier));
        card.parts.push_back(std::move(part));
    } else if (received) {
        for (const auto& e : content.loadouts().equipment) {
            if (e.game_item != c.item) continue;
            lootcard::Part part;
            part.item = static_cast<std::uint32_t>(e.game_item);
            part.name = UpperText(PlainText(e.name));
            part.count = lootcard::Count(static_cast<int>(received));
            card.parts.push_back(std::move(part));
            break;
        }
    }
    if (c.refinedItem && c.refinedTier) {
        lootcard::Part refined;
        refined.item = c.refinedItem;
        const rm::WeaponBaseDef* base = GunOf(content, c.refinedItem);
        refined.name = UpperText(PlainText(base ? base->name : std::string("GUN"))) + " TO " + UpperText(TierName(c.refinedTier));
        refined.tag = "REFINED";
        refined.argb = intermission::RarityColour(TierName(c.refinedTier));
        card.parts.push_back(std::move(refined));
    }
    if (supplies > 0) {
        lootcard::Part naira;
        naira.naira = true;
        naira.name = rm::NairaText(supplies);
        card.parts.push_back(std::move(naira));
    }
    if (received < c.count) {
        const std::string where = stored ? "IN YOUR STORAGE" : "SOLD";
        const std::string went = gun ? where : std::to_string(c.count - received) + " " + where;
        card.note += (card.note.empty() ? "" : "   ") + went;
    }
    return card;
}

// The card's words for the log: "RARE M92F, REFINED M3 TO EPIC, ₦1,400, FIDELITY CARD".
inline std::string CardLine(const lootcard::Card& card) {
    std::string line;
    for (const lootcard::Part& p : card.parts) {
        std::string part = p.tag.empty() ? p.name : p.tag + " " + p.name;
        if (!p.count.empty()) part += " " + p.count;
        line += (line.empty() ? "" : ", ") + part;
    }
    if (!card.note.empty()) line += (line.empty() ? "" : ", ") + card.note;
    return line.empty() ? std::string("nothing") : line;
}

}  // namespace rmre5::online_chest
