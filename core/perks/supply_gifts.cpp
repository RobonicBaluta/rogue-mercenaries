#include "rm/supply_gifts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <utility>

namespace rm {

std::int64_t ItemAsGameItem(const SkinBuild& build, std::int64_t item) {
    for (const auto& [from, to] : build.items_as) {
        if (from == item) return to;
    }
    return item;
}

PerkGun PerkGunFor(const Content& content, const SkinBuild& build, std::int64_t item) {
    PerkGun out;
    const auto& all = content.weapons();
    const auto gun = std::find_if(all.begin(), all.end(), [item](const WeaponBaseDef& w) { return w.game_item >= 0 && w.game_item == item; });
    if (gun == all.end()) return out;
    out.listed = &*gun;
    const auto usable = [&build](const WeaponBaseDef& w) {
        return build.usable_weapons.Empty() || build.usable_weapons.Allows(w.id, WeaponCategoryName(w.category));
    };
    if (usable(*gun)) {
        out.given = out.listed;
        return out;
    }
    for (const std::string& id : build.usable_weapons.ids) {
        const WeaponBaseDef* w = content.FindWeapon(id);
        if (out.given == nullptr && w != nullptr && w->category == gun->category && w->game_item >= 0) out.given = w;
    }
    for (const WeaponBaseDef& w : all) {
        if (out.given == nullptr && w.category == gun->category && w.game_item >= 0 && !w.build_only && usable(w)) out.given = &w;
    }
    return out;
}

bool FavouredKind(const SkinBuild& build, const WeaponBaseDef& gun) {
    const auto favoured = build.category_damage.find(std::string(WeaponCategoryName(gun.category)));
    return favoured != build.category_damage.end() && favoured->second > 0.0;
}

std::vector<const EffectDef*> StartItemEffects(const PerkDef& perk, std::string_view skin_id) {
    const auto own = perk.skin_effects.find(skin_id);
    const std::vector<EffectDef>& effects = own != perk.skin_effects.end() ? own->second : perk.effects;
    std::vector<const EffectDef*> out;
    for (const EffectDef& ef : effects) {
        if (ef.kind == EffectKind::ItemOnRunStart) out.push_back(&ef);
    }
    return out;
}

const SupplyGift* SupplyGifts::Gun() const {
    for (const SupplyGift& g : items) {
        if (g.gun != nullptr) return &g;
    }
    return nullptr;
}

SupplyGifts SupplyGiftsFor(const Content& content, const PerkDef& perk, const SkinBuild& build, std::string_view skin_id, int stacks) {
    SupplyGifts out;
    for (const EffectDef* ef : StartItemEffects(perk, skin_id)) {
        const EffectParams p = ef->AtStacks(stacks);
        SupplyGift gift;
        gift.game_item = ItemAsGameItem(build, static_cast<std::int64_t>(std::lround(p.game_item)));
        gift.count = std::max(1, static_cast<int>(std::lround(p.amount)));
        const PerkGun gun = PerkGunFor(content, build, gift.game_item);
        if (gun.listed != nullptr) {
            if (gun.given == nullptr) {
                out.nothing = true;  // rounds for a gun the player never holds: none of it comes
                gift.listed = gun.listed;
            } else {
                if (gun.given != gun.listed) gift.listed = gun.listed;
                gift.gun = gun.given;
                gift.game_item = gun.given->game_item;
                gift.count = 1;
            }
        }
        out.items.push_back(gift);
    }
    return out;
}

bool GivesGun(const Content& content, const PerkDef& perk) {
    if (perk.category != PerkCategory::Supply) return false;
    const SkinBuild none;
    if (SupplyGiftsFor(content, perk, none, "").Gun() != nullptr) return true;
    return std::any_of(perk.skin_effects.begin(), perk.skin_effects.end(),
                       [&](const auto& s) { return SupplyGiftsFor(content, perk, none, s.first).Gun() != nullptr; });
}

namespace {

// "a" or "an" before a gun's name: a vowel, or an initialism read with a vowel sound ("an M93R", "an S and W M500", "an
// H and K PSG-1"; "a VZ61").
std::string Article(std::string_view name) {
    if (name.empty()) return "a";
    const char first = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    if (std::string_view("AEIOU").find(first) != std::string_view::npos) return "an";
    const std::string_view word = name.substr(0, name.find(' '));
    const bool initialism = word.size() == 1 || std::all_of(word.begin(), word.end(), [](char c) {
                                return std::isupper(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) ||
                                       c == '-' || c == '&';
                            });
    return initialism && std::string_view("FHLMNRSX").find(first) != std::string_view::npos ? "an" : "a";
}

// "6 magnum rounds", "12 shotgun shells", "1 handgun round": the item's loadouts.json name ("Magnum Ammo" reads "magnum
// rounds").
std::string ItemWords(const Content& content, std::int64_t item, int count) {
    std::string name = "rounds";
    for (const EquipmentDef& e : content.loadouts().equipment) {
        if (e.game_item == item) {
            name = e.name;
            break;
        }
    }
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() > 5 && name.compare(name.size() - 5, 5, " ammo") == 0) name.replace(name.size() - 5, 5, " rounds");
    if (count == 1 && !name.empty() && name.back() == 's') name.pop_back();
    return std::to_string(count) + " " + name;
}

// A gun's name as the rows write it: "H&K MP5" reads "H and K MP5", as "H and K PSG-1" does (the menu font has no '&').
std::string GunName(const WeaponBaseDef& gun) {
    std::string out;
    for (const char c : gun.name) out += c == '&' ? std::string(" and ") : std::string(1, c);
    return out;
}

std::string Capital(std::string_view s) {
    std::string out(s);
    if (!out.empty()) out.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(out.front())));
    return out;
}

// What a skin's gifts come to, in three forms.
struct GiftWords {
    std::string row;    // after "<who> starts with ": "a Lightning Hawk and 6 magnum rounds"
    std::string shop;   // the SHOP's short form: "a Lightning Hawk"
    std::string start;  // the start line: "Lightning Hawk + 6 magnum rounds"
    std::string none;   // nothing comes: the gun the build cannot hold ("an Ithaca M37")
    bool restocks = false;  // the gun is back at every arena (weapons.json "restocks": HUNK's rocket launcher)
};

std::string Rounds(const Content& content, const SupplyGifts& gifts, const char* joiner) {
    std::string out;
    for (const SupplyGift& g : gifts.items) {
        if (g.gun != nullptr) continue;
        out += (out.empty() ? "" : joiner) + ItemWords(content, g.game_item, g.count);
    }
    return out;
}

// All empty when the perk hands this build no gun.
GiftWords Words(const Content& content, const PerkDef& perk, std::string_view possessive, std::string_view skin_id,
                const SkinBuild& b, int stacks = 1) {
    GiftWords w;
    const SupplyGifts gifts = SupplyGiftsFor(content, perk, b, skin_id, stacks);
    if (gifts.nothing) {
        for (const SupplyGift& g : gifts.items) {
            if (g.listed != nullptr && w.none.empty()) w.none = Article(GunName(*g.listed)) + " " + GunName(*g.listed);
        }
        w.row = w.shop = "nothing";
        return w;
    }
    const SupplyGift* gift = gifts.Gun();
    if (gift == nullptr) return w;
    const WeaponBaseDef& gun = *gift->gun;
    const std::string name = GunName(gun);
    w.restocks = gun.restocks;
    const std::string rounds = Rounds(content, gifts, " and ");
    const std::string his = possessive.empty() ? std::string("their") : std::string(possessive);
    const bool own = b.starting_weapon == gun.id ||
                     std::find(b.more_starting_weapons.begin(), b.more_starting_weapons.end(), gun.id) != b.more_starting_weapons.end();
    if (own) {
        // RunController::SettleStartingGuns: the build's own gun becomes the better one, rare, or epic for its favoured kind,
        // never worse than it starts.
        const Rarity from = b.starting_weapon == gun.id ? ParseRarity(b.starting_weapon_rarity).value_or(Rarity::Common) : Rarity::Common;
        const Rarity to = FavouredKind(b, gun) ? Rarity::Epic : Rarity::Rare;
        if (static_cast<int>(to) > static_cast<int>(from)) {
            const std::string made = Capital(RarityName(to));
            w.row = his + " " + name + " made " + made + (rounds.empty() ? "" : ", and " + rounds);
            w.shop = his + " " + name + " made " + made;
            w.start = name + " made " + made + (rounds.empty() ? "" : " + " + rounds);
        } else {
            w.row = rounds.empty() ? his + " " + name : rounds + " more for " + his + " " + name;
            w.shop = rounds.empty() ? his + " " + name : rounds + " more";
            w.start = rounds.empty() ? name : rounds;
        }
        return w;
    }
    w.row = Article(name) + " " + name + (rounds.empty() ? "" : " and " + rounds);
    w.shop = Article(name) + " " + name;
    w.start = name + (rounds.empty() ? "" : " + " + rounds);
    return w;
}

GiftWords Words(const Content& content, const PerkDef& perk, const CharacterDef& character, const SkinDef& skin) {
    return Words(content, perk, character.possessive, skin.id, skin.build);
}

std::string ShortName(const CharacterDef& character) { return character.short_name.empty() ? character.name : character.short_name; }

// Whether the perk's gift differs between the character's skins (its rows then name the skin).
bool DiffersBySkin(const Content& content, const PerkDef& perk, const CharacterDef& character) {
    std::string first;
    for (std::size_t i = 0; i < character.skins.size(); ++i) {
        const std::string row = Words(content, perk, character, character.skins[i]).row;
        if (i == 0) first = row;
        else if (row != first) return true;
    }
    return false;
}

}  // namespace

std::string SupplyGunText(const Content& content, const PerkDef& perk, const CharacterDef& character, const SkinDef& skin) {
    if (!GivesGun(content, perk)) return {};
    const GiftWords w = Words(content, perk, character, skin);
    if (w.row.empty()) return {};
    const std::string who = DiffersBySkin(content, perk, character) ? skin.name + " " + ShortName(character) : ShortName(character);
    if (!w.none.empty()) return who + " cannot hold " + w.none + " or another gun of its kind, so nothing comes.";
    return who + " starts with " + w.row + "." + (w.restocks ? " It is back at every arena." : "");
}

std::string SupplyGunShopText(const Content& content, const PerkDef& perk) {
    if (!GivesGun(content, perk) || perk.characters.size() != 1) return {};
    const CharacterDef* character = content.FindCharacter(perk.characters.front());
    if (character == nullptr || character->skins.empty()) return {};
    // The gift most of the skins get (the first skin's on a tie), then each other one with its skins.
    std::vector<std::pair<GiftWords, std::vector<std::string>>> groups;
    for (const SkinDef& skin : character->skins) {
        const GiftWords w = Words(content, perk, *character, skin);
        const auto it = std::find_if(groups.begin(), groups.end(), [&w](const auto& g) { return g.first.row == w.row; });
        if (it == groups.end()) groups.push_back({w, {skin.name}});
        else it->second.push_back(skin.name);
    }
    std::stable_sort(groups.begin(), groups.end(), [](const auto& a, const auto& b) { return a.second.size() > b.second.size(); });
    if (groups.empty() || groups.front().first.row.empty()) return {};
    std::string out = ShortName(*character) + " starts with " + groups.front().first.row + "." +
                      (groups.front().first.restocks ? " It is back at every arena." : "");
    for (std::size_t i = 1; i < groups.size(); ++i) {
        std::string skins;
        const auto& names = groups[i].second;
        for (std::size_t n = 0; n < names.size(); ++n) skins += (n == 0 ? "" : n + 1 == names.size() ? " or " : ", ") + names[n];
        out += " As " + skins + ", " + groups[i].first.shop + ".";
    }
    return out;
}

std::string SupplyStartLine(const Content& content, const PerkDef& perk, const SkinBuild& build, std::string_view skin_id, int stacks) {
    return Words(content, perk, "", skin_id, build, stacks).start;
}

}  // namespace rm
