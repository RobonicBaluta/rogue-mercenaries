#pragma once

#include "crate_menus.h"

// Private fitting before approving a drop. These have no serial, ownership, price or profile writes.
// As soon as a finish enters a crate it leaves this list, even if its review numbers remain in the file.
namespace rmre5::review {
using Drop = rm::crates::Worn::Drop;
inline constexpr const char* kPrefix = "sample/";

inline bool Released(const rm::crates::Catalogue& cat, const std::string& id) {
    for (const auto& crate : cat.crates)
        if (std::find(crate.finishes.begin(), crate.finishes.end(), id) != crate.finishes.end()) return true;
    return false;
}

// Block the entire opening on a damaged install. Never silently change advertised odds.
inline bool Complete(const rm::crates::Catalogue& cat, const rm::crates::Crate& crate) {
    for (const auto& id : crate.finishes) {
        const auto* f = cat.FindFinish(id);
        if (!f || (f->paint.design && std::find(f->layers.begin(), f->layers.end(), nullptr) != f->layers.end())) return false;
    }
    return true;
}

struct Samples {
    std::map<std::string, Drop> choices;
    std::map<std::string, Drop> on;

    void Load(const rm::crates::Catalogue& cat, bool developer) {
        choices.clear();
        on.clear();
        if (!developer) return;
        for (const auto& f : cat.finishes) {
            if (f.review.empty() || !f.paint.design || Released(cat, f.id)) continue;
            for (int pattern : f.review) for (int wear = 0; wear < rm::crates::kWears; ++wear) {
                if (!f.layers[static_cast<std::size_t>(wear)]) continue;
                const auto key = kPrefix + rm::crates::DropFinishKey(f.id, pattern, wear);
                choices[key] = {f.guns.front(), f.id, pattern, wear};
            }
        }
    }

    void Toggle(const Drop& drop) {
        const auto it = on.find(drop.gun);
        if (it != on.end() && it->second == drop) on.erase(it);
        else on[drop.gun] = drop;
    }

    void Apply(rm::crates::Worn& worn) const {
        for (const auto& [gun, drop] : on) {
            const auto existing = std::find_if(worn.drops.begin(), worn.drops.end(), [&](const Drop& d) { return d.gun == gun; });
            if (existing == worn.drops.end()) worn.drops.push_back(drop);
            else *existing = drop;
        }
    }

    void Append(const rm::crates::Catalogue& cat, std::vector<shopshelf::Good>& goods) const {
        for (auto& g : goods) {
            const auto* gun = cat.GunOfItem(g.item.gameItem);
            if (!g.equipped || !gun || !on.count(gun->id)) continue;
            g.equipped = false;
            g.item.detail = g.square.chip = "COVERED";
            g.square.action = "Restore";
            g.item.help = "A restores this finish and ends the sample.";
        }
        for (const auto& [key, d] : choices) {
            const auto& gun = *cat.FindGun(d.gun);
            const auto& f = *cat.FindFinish(d.finish);
            auto& g = goods.emplace_back();
            g.item.key = key;
            g.item.gameItem = gun.item;
            g.item.label = namelook::Caps(f.name);
            g.item.namedGun = cratemenus::PictureKey(d.gun, d.finish, d.pattern, d.wear);
            g.item.icon = "handgun";
            g.item.color = cratemenus::RarityArgb(f.rarity);
            g.counted = false;
            g.equipped = on.count(d.gun) && on.at(d.gun) == d;
            g.square.line = g.item.detail = cratemenus::Grade(f, d.pattern, d.wear);
            g.square.rarity = g.item.color & 0xFFFFFFu;
            g.square.chip = g.equipped ? "TRYING" : "SAMPLE";
            g.square.action = g.equipped ? "Take off" : "Try on";
            g.square.who = gun.name + " / " + f.name + " / " + g.square.line;
            g.item.help = "PRIVATE SAMPLE   " + g.square.who +
                "\nA toggles this finish for the next arena. Your partner needs this build."
                "\nNo Credits spent. Your saved finish returns when you take this off or quit.";
        }
    }
};
}  // namespace rmre5::review
