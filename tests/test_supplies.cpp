// The supplies economy by the numbers (the user, 2026-11-11: "my friend was able to get basically all
// guns, upgrade them and still have supplies on a marathon"; scripts/economy_math.py works out what a
// run earns). Per-kill amounts add up exactly, a sale pays half the shop price, and so does what has
// no room.
#include <memory>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/content.h"
#include "rm/run_controller.h"
#include "rm/weapons.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

KillOutcome Kill(RunController& rc, int i, const char* weapon = nullptr, bool melee = false) {
    KillEvent k;
    k.now = 1.0 + i;
    k.by_player = true;
    k.was_melee = melee;
    k.enemy_id = "e" + std::to_string(i);
    if (weapon != nullptr) k.weapon_id = weapon;
    return rc.OnEnemyKilled(k);
}

}  // namespace

TEST_CASE("a kill's supplies add up exactly, with no rounding per kill", "[economy]") {
    const auto content = test::Load(test::EditFixture([](json&, json&, json&, json&, json& eco) { eco["supplies"]["per_kill"] = 1.25; }));
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());  // the starting route pays x1.0
    std::vector<std::int64_t> paid;
    for (int i = 0; i < 4; ++i) paid.push_back(Kill(h.rc, i).supplies_awarded);
    CHECK(paid == std::vector<std::int64_t>{1, 1, 1, 2});  // 1.25, 2.5, 3.75, 5: four kills pay 5, not 4 (or 8)
}

TEST_CASE("a perk's and a gun's supplies per kill may be fractions, paid exactly", "[economy]") {
    const auto content = test::Load(test::EditFixture([](json& perks, json&, json& characters, json&, json&) {
        perks["perks"].push_back(json{{"id", "trickle"}, {"name", "Trickle"}, {"category", "style"}, {"rarity", "common"},
                                      {"effects", {{{"kind", "supplies_on_kill"}, {"amount", 0.5}}}}});
        characters["characters"][0]["starting_passive"] = "trickle";
    }));
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    std::vector<std::int64_t> paid;
    for (int i = 0; i < 4; ++i) paid.push_back(Kill(h.rc, i).supplies_awarded);
    CHECK(paid == std::vector<std::int64_t>{2, 3, 2, 3});  // 2 a kill, and the perk's 0.5 every other kill

    // A gun's +0.5 supplies per kill: one supply every other kill made with it.
    test::Harness g;
    REQUIRE(g.rc.StartRun("alpha", 3).ok());
    REQUIRE(g.rc.BeginArena(0.0).ok());
    WeaponInstance looter = MakeStartingWeapon("pistol", "w_loot");
    looter.affixes.push_back(Affix{AffixKind::SuppliesOnKill, 0.5, 0, ""});
    REQUIRE(g.rc.DevGrantWeapon(looter).ok());
    std::vector<std::int64_t> affix;  // the fixture arena's 5 enemies: 4 kills, all paying
    for (int i = 0; i < 4; ++i) affix.push_back(Kill(g.rc, i, "pistol").supplies_awarded - 2);
    CHECK(affix == std::vector<std::int64_t>{0, 1, 0, 1});
    CHECK(DescribeAffix(looter.affixes[0]) == std::string("+") + kNairaSign + "0.5 per kill");
    CHECK(DescribeAffix(Affix{AffixKind::SuppliesOnKill, 1.0, 0, ""}) == std::string("+") + kNairaSign + "1 per kill");
}

TEST_CASE("a sale is worth half the shop price", "[economy]") {
    const auto content = test::Load(test::EditFixture([](json&, json& weapons, json&, json&, json&) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "pistol") w["game_item"] = 0x0102;
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;
            if (w["id"] == "rifle") w["game_item"] = 0x011C;
        }
    }));
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    WeaponInstance rifle = MakeStartingWeapon("rifle", "w_r");
    rifle.rarity = Rarity::Legendary;
    REQUIRE(h.rc.DevGrantWeapon(rifle).ok());
    const auto& price = content->economy().shop.weapon_price;  // the fixture's: 10 common .. 50 legendary
    CHECK(h.rc.SaleValue(0x011C, 1) == price[RarityIndex(Rarity::Legendary)] / 2);  // the run's legendary rifle
    CHECK(h.rc.SaleValue(0x0102, 30) == price[RarityIndex(Rarity::Common)] / 2);    // its rounds do not count
    CHECK(h.rc.SaleValue(0x0102, 0) == price[RarityIndex(Rarity::Common)] / 2);
    CHECK(h.rc.SaleValue(0x0104, 1) == price[RarityIndex(Rarity::Common)] / 2);     // not the run's: as a common one
    CHECK(h.rc.SaleValue(262, 2) == 5);   // grenades: 10 for a bundle of 2
    CHECK(h.rc.SaleValue(262, 3) == 7);   // 7.5, the whole part
    CHECK(h.rc.SaleValue(772, 1) == 10);  // a spray: 20 for one
    CHECK(h.rc.SaleValue(0x0999, 5) == 0);  // nothing the shop prices
    CHECK(h.rc.SaleValue(262, 0) == 0);
}

// The user, 2026-11-28: a rotten egg and a mix of green herbs "sell for 0 so it won't let you sell them": a recovery item the
// catalog does not list sells for economy shop.unlisted_sale a unit; anything else unlisted still for nothing.
TEST_CASE("a recovery item the catalog does not list sells for the unlisted price", "[economy]") {
    const auto content = test::Load(test::EditFixture([](json&, json&, json&, json&, json& economy) { economy["shop"]["unlisted_sale"] = 4; }));
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    CHECK(h.rc.SaleValue(0x030B, 1) == 4);  // an egg, say
    CHECK(h.rc.SaleValue(0x0307, 3) == 12);
    CHECK(h.rc.SaleValue(772, 1) == 10);    // the catalog's spray keeps its own price
    CHECK(h.rc.SaleValue(0x0999, 5) == 0);  // not a recovery item
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    CHECK(shipped.content->economy().shop.unlisted_sale > 0);
}

// The user, 2026-12-07: "they are weird, like the rotten egg is 0, the heal spray is cheaper then a mixed herb... do the same
// with all the other items": an item the shop never sells but loadouts.json values prices sells for half its worth, and is
// never offered; a value for an item the catalog prices already is refused.
TEST_CASE("an item the shop never sells sells for half its worth", "[economy]") {
    ContentSources sources = test::FixtureSources();
    sources.loadouts = R"({"schema_version": 1, "equipment": [{"id": "spray", "name": "Spray", "cost": 1, "game_item": 772, "price": 20}],
                           "values": [{"game_item": 310, "name": "Rotten Egg", "price": 30}]})";
    const auto content = test::Load(sources);
    REQUIRE(content->loadouts().FindValue(310) != nullptr);
    test::Harness h(content);
    REQUIRE(h.rc.StartRun("alpha", 3).ok());
    CHECK(h.rc.SaleValue(310, 1) == 15);  // a weapon-category item (0x0136): before, nothing
    CHECK(h.rc.SaleValue(310, 3) == 45);
    CHECK(h.rc.SaleValue(772, 1) == 10);
    CHECK(content->loadouts().FindEquipment("Rotten Egg") == nullptr);  // not in the catalog: never offered

    sources.loadouts = R"({"schema_version": 1, "equipment": [{"id": "spray", "name": "Spray", "cost": 1, "game_item": 772, "price": 20}],
                           "values": [{"game_item": 772, "name": "Spray", "price": 30}]})";
    const ContentLoadResult twice = Content::LoadFromStrings(sources);
    CHECK_FALSE(twice.ok());
}

// The shipped prices in order: heals by the health they give back (the game's item records: green herb 250, G+G 600, G+R and
// the spray 1000, eggs 200/500/1000), a mix what its herbs cost, the spray above the mix; every item a run can hold sells.
TEST_CASE("the shipped item prices make sense side by side", "[economy]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const LoadoutConfig& l = r.content->loadouts();
    const auto unit = [&l](std::int64_t game_item) -> std::int64_t {
        for (const EquipmentDef& e : l.equipment) {
            if (e.game_item == game_item && e.price > 0) return e.price / e.bundle;
        }
        const ItemValueDef* v = l.FindValue(game_item);
        return v != nullptr ? v->price : 0;
    };
    const std::int64_t green = unit(0x0305), red = unit(0x0306), gg = unit(0x0307), gr = unit(0x0309), spray = unit(0x0304);
    CHECK(green == 1000);              // the game's own
    CHECK(gg == 2 * green);            // a mix costs what its herbs do
    CHECK(gr == green + red);
    CHECK(spray > gr);                 // the spray: never cheaper than the mixed herb
    CHECK(gr > gg);                    // a full heal over 600
    CHECK(unit(0x013C) < unit(0x013D));  // eggs: white, brown, gold by what they heal
    CHECK(unit(0x013D) < unit(0x013E));
    CHECK(unit(0x013E) == gr);         // the gold egg heals all, as the G+R mix
    CHECK(unit(0x0136) == unit(0x0106));  // the rotten egg is thrown: a hand grenade's
    CHECK(unit(0x0301) == green);      // the world's herbs are the same herbs
    CHECK(unit(0x0302) == red);
    // Every item a Mercenaries run can hold has a worth: grenades, bombs, eggs, every round, every heal.
    for (const std::int64_t item : {0x0106, 0x0107, 0x0108, 0x010A, 0x0136, 0x013C, 0x013D, 0x013E, 0x0201, 0x0202, 0x0203,
                                    0x0204, 0x0206, 0x0207, 0x0208, 0x0209, 0x020E, 0x020F, 0x0210, 0x0301, 0x0302, 0x0304,
                                    0x0305, 0x0306, 0x0307, 0x0309}) {
        INFO(item);
        CHECK(ItemSaleValue(*r.content, item, 1, Rarity::Common) > 0);
    }
}

// Naira at the game's values (the user, 2026-11-28: "values based on the games values too, so it makes sense, no to have guns that
// are bought for 50 naira"): 1 Naira is one of the game's gold; a gun's price follows the game's own (its shop table), eased past
// 10000, by rarity; the catalog's items are the game's unit prices times the bundle.
TEST_CASE("the shipped economy: Naira at the game's prices", "[economy]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const EconomyConfig& eco = c.economy();
    CHECK(eco.supplies.per_kill == Catch::Approx(125.0));
    CHECK(WeaponPrice(eco, c.FindWeapon("h_and_k_p8"), Rarity::Common) == 4000);    // the game's 4000
    CHECK(WeaponPrice(eco, c.FindWeapon("m92f"), Rarity::Common) == 2000);          // the game's 2000
    CHECK(WeaponPrice(eco, c.FindWeapon("l_hawk"), Rarity::Common) == 5000);
    CHECK(WeaponPrice(eco, c.FindWeapon("grenade_launcher"), Rarity::Common) == 10000);
    CHECK(WeaponPrice(eco, c.FindWeapon("m500"), Rarity::Common) == 17300);        // 30000 eased: 10000 x sqrt(3)
    CHECK(WeaponPrice(eco, c.FindWeapon("gatling"), Rarity::Common) == 22350);     // 50000 eased
    CHECK(WeaponPrice(eco, c.FindWeapon("h_and_k_p8"), Rarity::Legendary) == 14000);
    CHECK(WeaponPrice(eco, c.FindWeapon("m92f"), Rarity::Legendary) == 7000);
    for (const WeaponBaseDef& w : c.weapons()) {
        INFO(w.id);
        CHECK(w.game_price > 0);  // every gun has the game's price (or a near one's)
    }
    const EquipmentDef* grenades = c.loadouts().FindEquipment("hand_grenade");
    REQUIRE(grenades != nullptr);
    CHECK(grenades->price == 2500 * grenades->bundle);  // the game's 2500 a grenade
    const EquipmentDef* herb = c.loadouts().FindEquipment("green_herb");
    REQUIRE(herb != nullptr);
    CHECK(herb->price == 1000);
    // A fixture economy without a reference price keeps its table for every gun.
    const auto fixture = test::LoadFixture();
    CHECK(WeaponPrice(fixture->economy(), &c.weapons().front(), Rarity::Common) == fixture->economy().shop.weapon_price[0]);
}

TEST_CASE("Naira as players read it: K and M past 10000, rounded down", "[economy]") {
    CHECK(FormatNaira(0) == "0");
    CHECK(FormatNaira(9999) == "9999");
    CHECK(FormatNaira(10000) == "10K");
    CHECK(FormatNaira(12500) == "12.5K");
    CHECK(FormatNaira(12599) == "12.5K");
    CHECK(FormatNaira(125400) == "125K");
    CHECK(FormatNaira(1250000) == "1.2M");
    CHECK(FormatNaira(-15000) == "-15K");
    // With its sign before the amount (the user, 2026-11-29: "Make naira the actual symbol instead of the name").
    CHECK(NairaText(2000) == std::string(kNairaSign) + "2000");
    CHECK(NairaText(12500) == std::string(kNairaSign) + "12.5K");
    CHECK(NairaText(-150) == std::string("-") + kNairaSign + "150");
    CHECK(std::string(kNairaSign) == "\xE2\x82\xA6");  // U+20A6 in UTF-8
}
