// What a supply perk hands each skin, and the words its PERKS and SHOP rows say (rm/supply_gifts.h). The user's Wesker
// Supply Perk workshop (2026-12-09), every pick A: each skin's supply gun is one it can hold, the rows name it per skin,
// a skin that already starts with the gun gets it better, Gunslinger Chris and Classic Jill get a gun they can hold. Its
// promise: "a test over every supply perk on every skin, which fails if what comes isn't what the row says or a skin gets
// nothing".

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/supply_gifts.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

bool Contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

// The rows write "H&K" as "H and K" (the menu font has no '&').
std::string RowName(const WeaponBaseDef& gun) {
    std::string out;
    for (const char c : gun.name) out += c == '&' ? std::string(" and ") : std::string(1, c);
    return out;
}

bool Usable(const SkinBuild& build, const WeaponBaseDef& gun) {
    return build.usable_weapons.Empty() || build.usable_weapons.Allows(gun.id, WeaponCategoryName(gun.category));
}

// The menu font's letters (write_perks.py checks the descriptions the same way): letters, digits, space, comma, period,
// hyphen; the start line (the HUD font) has '+' too.
bool MenuFont(std::string_view text, std::string_view more = "") {
    return std::all_of(text.begin(), text.end(), [more](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || std::string_view(" ,.-").find(c) != std::string_view::npos ||
               more.find(c) != std::string_view::npos;
    });
}

StringSet ModSkins(const Content& content) {
    StringSet out;
    for (const CharacterDef& c : content.characters()) {
        for (const SkinDef& s : c.skins) {
            if (s.mod) out.insert(s.id);
        }
    }
    return out;
}

const CharacterDef& Character(const Content& content, std::string_view id) {
    const CharacterDef* c = content.FindCharacter(id);
    REQUIRE(c != nullptr);
    return *c;
}

const SkinDef& Skin(const CharacterDef& c, std::string_view id) {
    const SkinDef* s = FindSkin(c, id);
    REQUIRE(s != nullptr);
    return *s;
}

}  // namespace

TEST_CASE("Every gun supply perk hands every skin a gun it can hold, and its row says which", "[supply]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& content = *r.content;
    Profile open;
    UnlockEverything(open, content);
    const StringSet mods = ModSkins(content);
    int perks = 0, checked = 0;
    for (const PerkDef& perk : content.perks()) {
        if (!perk.enabled || !GivesGun(content, perk)) continue;
        ++perks;
        for (const std::string& characterId : perk.characters) {
            const CharacterDef& character = Character(content, characterId);
            for (const SkinDef& skin : character.skins) {
                INFO(perk.id << " on " << skin.id);
                ++checked;
                // Something comes, and the gun is one the skin holds.
                const SupplyGifts gifts = SupplyGiftsFor(content, perk, skin.build, skin.id);
                CHECK_FALSE(gifts.nothing);
                const SupplyGift* gift = gifts.Gun();
                REQUIRE(gift != nullptr);
                CHECK(Usable(skin.build, *gift->gun));

                // The row names that gun (never the one it stands in for) and each of the rounds, in the menu's letters.
                const std::string row = SupplyGunText(content, perk, character, skin);
                INFO(row);
                CHECK(Contains(row, RowName(*gift->gun)));
                if (gift->listed != nullptr) CHECK_FALSE(Contains(row, RowName(*gift->listed)));
                for (const SupplyGift& g : gifts.items) {
                    if (g.gun == nullptr) CHECK(Contains(row, std::to_string(g.count) + " "));
                }
                CHECK(MenuFont(row));

                // A run as that skin hands over exactly those items, and holds the gun.
                test::Harness h(r.content, open);
                h.rc.SetInstalledModSkins(mods);
                REQUIRE(h.rc.EquipPerk(characterId, perk.id).ok());
                const Status started = h.rc.StartRun(characterId, 7, skin.id);
                INFO(started.message);
                REQUIRE(started.ok());
                const RunState& s = h.rc.state();
                std::vector<std::pair<std::int64_t, int>> granted, said;
                for (const ItemGrant& g : s.item_grants) {
                    if (g.source == perk.id) granted.emplace_back(g.game_item, g.count);
                }
                for (const SupplyGift& g : gifts.items) said.emplace_back(g.game_item, g.count);
                CHECK(granted == said);
                CHECK(std::any_of(s.weapons.begin(), s.weapons.end(), [&](const WeaponInstance& w) { return w.base_id == gift->gun->id; }));

                // The first arena's start line names it too (the HUD font has '+').
                const std::string line = SupplyStartLine(content, perk, s.character.build, s.skin_id);
                INFO(line);
                CHECK(Contains(line, RowName(*gift->gun)));
                CHECK(MenuFont(line, "+"));
            }
        }
        const std::string shop = SupplyGunShopText(content, perk);
        INFO(perk.id << " SHOP: " << shop);
        CHECK_FALSE(shop.empty());
        CHECK(MenuFont(shop));
    }
    CHECK(perks >= 12);  // every character's gun supply perk
    CHECK(checked >= 40);
}

TEST_CASE("The supply rows say what each skin gets", "[supply]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& content = *r.content;
    const auto row = [&](std::string_view perk, std::string_view character, std::string_view skin) {
        const PerkDef* p = content.FindPerk(perk);
        REQUIRE(p != nullptr);
        const CharacterDef& c = Character(content, character);
        return SupplyGunText(content, *p, c, Skin(c, skin));
    };
    // Q1 and Q3: each Wesker's own magnum, RE4's made Epic (magnums are his kind).
    CHECK(row("wesker_magnum", "wesker", "wesker_midnight") == "Midnight Wesker starts with an S and W M500 and 6 magnum rounds.");
    CHECK(row("wesker_magnum", "wesker", "wesker_stars") == "STARS Wesker starts with a Lightning Hawk and 6 magnum rounds.");
    CHECK(row("wesker_magnum", "wesker", "wesker_re4") == "RE4 Wesker starts with his Lightning Hawk made Epic, and 6 magnum rounds.");
    // Q4: Gunslinger Chris's M93R, Classic Jill's Ithaca M37.
    CHECK(row("chris_shotgun", "chris", "chris_gunslinger") == "Western Gunslinger Chris starts with an M93R and 30 handgun rounds.");
    CHECK(row("chris_shotgun", "chris", "chris_bsaa") == "BSAA Chris starts with an Ithaca M37 and 12 shotgun shells.");
    CHECK(row("jill_smg", "jill", "jill_classic") == "Classic Jill starts with an Ithaca M37 and 12 shotgun shells.");
    CHECK(row("jill_smg", "jill", "jill_bsaa") == "BSAA Jill starts with an H and K MP5 and 60 machine gun rounds.");
    // Q3: the skins that start with the perk's gun get it better, Epic for their favoured kind, else Rare.
    CHECK(row("chris_shotgun", "chris", "chris_warrior") == "Warrior Chris starts with his Ithaca M37 made Epic, and 12 shotgun shells.");
    CHECK(row("sheva_smg", "sheva", "sheva_business") == "Business Sheva starts with her VZ61 made Epic, and 60 machine gun rounds.");
    CHECK(row("rebecca_rifle", "rebecca", "rebecca_winter") ==
          "Winter Rebecca starts with her H and K PSG-1 made Epic, and 10 rifle rounds.");
    CHECK(row("claire_launcher", "claire", "claire_ultimate") ==
          "Ultimate Claire starts with her Grenade Launcher made Rare, and 3 explosive rounds.");
    // The same gift on every skin: no skin named. A gun that is back at every arena says so.
    CHECK(row("hunk_rocket", "hunk", "hunk_re2r") == "HUNK starts with a Rocket Launcher. It is back at every arena.");
    CHECK(row("piers_rifle", "piers", "piers_asia") == "Piers starts with an S75 and 10 rifle rounds.");

    // The SHOP, where no skin is worn yet: what most skins get, then each other one.
    const auto shop = [&](std::string_view perk) {
        const PerkDef* p = content.FindPerk(perk);
        REQUIRE(p != nullptr);
        return SupplyGunShopText(content, *p);
    };
    CHECK(shop("wesker_magnum") ==
          "Wesker starts with an S and W M500 and 6 magnum rounds. As STARS, a Lightning Hawk. As RE4, his Lightning Hawk made Epic.");
    CHECK(shop("chris_shotgun") ==
          "Chris starts with an Ithaca M37 and 12 shotgun shells. As Warrior, his Ithaca M37 made Epic. As Western Gunslinger, an M93R.");
    CHECK(shop("jill_smg") == "Jill starts with an H and K MP5 and 60 machine gun rounds. As Classic, an Ithaca M37.");
    CHECK(shop("hunk_rocket") == "HUNK starts with a Rocket Launcher. It is back at every arena.");
    // No gun: no generated row (its own description stands).
    CHECK(shop("krauser_quiver").empty());
    CHECK(shop("supply_grenades").empty());

    // Q2: the first arena's start line.
    const PerkDef* hand = content.FindPerk("wesker_magnum");
    REQUIRE(hand != nullptr);
    const CharacterDef& wesker = Character(content, "wesker");
    CHECK(SupplyStartLine(content, *hand, Skin(wesker, "wesker_stars").build, "wesker_stars") == "Lightning Hawk + 6 magnum rounds");
    CHECK(SupplyStartLine(content, *hand, Skin(wesker, "wesker_re4").build, "wesker_re4") == "Lightning Hawk made Epic + 6 magnum rounds");
    CHECK(SupplyStartLine(content, *hand, Skin(wesker, "wesker_midnight").build, "wesker_midnight") == "S and W M500 + 6 magnum rounds");
}

// The rounds of a gun the skin cannot hold never come alone (an Ithaca M37 for a skin that holds no shotgun), and the
// row says nothing comes.
TEST_CASE("A supply gun a skin cannot hold and has no stand-in for gives nothing, and the row says so", "[supply]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& content = *r.content;
    PerkDef licence = *content.FindPerk("chris_shotgun");
    licence.skin_effects.clear();  // Gunslinger Chris without his own: the Ithaca M37
    const CharacterDef& chris = Character(content, "chris");
    const SkinDef& gunslinger = Skin(chris, "chris_gunslinger");
    const SupplyGifts gifts = SupplyGiftsFor(content, licence, gunslinger.build, gunslinger.id);
    CHECK(gifts.nothing);
    CHECK(SupplyGunText(content, licence, chris, gunslinger) ==
          "Western Gunslinger Chris cannot hold an Ithaca M37 or another gun of its kind, so nothing comes.");
    CHECK(SupplyStartLine(content, licence, gunslinger.build, gunslinger.id).empty());
}

TEST_CASE("skin_effects and the characters' pronouns are checked when loading", "[supply][content]") {
    const auto errors = [](const std::function<void(json& perks, json& chars)>& edit) {
        const ContentLoadResult r = Content::LoadFromStrings(test::EditFixture([&](json& perks, json&, json& chars, json&, json&) {
            edit(perks, chars);
        }));
        CHECK_FALSE(r.ok());
        for (const std::string& e : r.errors) UNSCOPED_INFO("got: " << e);
        return r.errors;
    };
    const auto has = [](const std::vector<std::string>& all, std::string_view needle) {
        return std::any_of(all.begin(), all.end(), [&](const std::string& e) { return Contains(e, needle); });
    };
    const json start = json::array({json{{"kind", "item_on_start"}, {"game_item", 0x0104}, {"amount", 1}}});
    const auto perk = [](json& perks, std::string_view id) -> json& {
        for (json& p : perks["perks"]) {
            if (p["id"].get<std::string>() == id) return p;
        }
        FAIL("no perk " << id);
        return perks;
    };
    CHECK(has(errors([&](json& perks, json&) { perk(perks, "alpha_only")["skin_effects"] = json{{"alpha_base", start}}; }),
              "skin_effects are for supply perks"));
    CHECK(has(errors([&](json& perks, json&) {
                  json& p = perk(perks, "stocker");
                  p["characters"] = json::array({"alpha"});
                  p["skin_effects"] = json{{"nobody_skin", start}};
              }),
              "skin_effects names 'nobody_skin', not a skin of the perk's characters"));
    CHECK(has(errors([&](json& perks, json&) {
                  perk(perks, "stocker")["skin_effects"] =
                      json{{"alpha_base", json::array({json{{"kind", "heal_on_kill"}, {"amount_fraction_of_max", 0.02}}})}};
              }),
              "a skin's effects are item_on_start only"));
    CHECK(has(errors([&](json& perks, json&) { perk(perks, "stocker")["skin_effects"] = json{{"alpha_base", json::array()}}; }),
              "must be a non-empty array of effects"));
    CHECK(has(errors([](json&, json& chars) { chars["characters"][0]["possessive"] = "its"; }),
              "field 'possessive' must be his, her or their"));
}

// Every gun supply perk's rows, to read them (hidden: rm_tests "[.supply-rows]").
TEST_CASE("Print the supply rows", "[.supply-rows]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& content = *r.content;
    for (const PerkDef& perk : content.perks()) {
        if (!perk.enabled || !GivesGun(content, perk)) continue;
        std::printf("%s SHOP: %s\n", perk.id.c_str(), SupplyGunShopText(content, perk).c_str());
        for (const std::string& id : perk.characters) {
            const CharacterDef& c = Character(content, id);
            for (const SkinDef& s : c.skins) {
                std::printf("  %-20s %s | %s\n", s.id.c_str(), SupplyGunText(content, perk, c, s).c_str(),
                            SupplyStartLine(content, perk, s.build, s.id).c_str());
            }
        }
    }
}
