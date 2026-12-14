// The Season Shop in the Rogue menus (adapters/re5/src/season_menus.h and name_look.h; the user's answers on the Season Shop
// and VIP workshop, 2026-12-10): the SHOP's SEASON and WARDROBE rows from the server's state, the try-on, the gift, the
// season's two boards on LEADERBOARDS, CREDITS' supporters and MOD SETTINGS' rows, and a look resolved for drawing.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../adapters/re5/src/board_menus.h"
#include "../adapters/re5/src/season_menus.h"
#include "test_support.h"

using namespace rmre5;
using rm::season::Catalogue;
using rm::season::State;

namespace {

Catalogue RealCatalogue() {
    std::ifstream in(rm::test::ConfigDir() / "season.json", std::ios::binary);
    REQUIRE(in);
    std::ostringstream text;
    text << in.rdbuf();
    std::string error;
    const auto c = rm::season::LoadCatalogue(text.str(), &error);
    INFO(error);
    REQUIRE(c);
    return *c;
}

// Linked, 2,000,000 BOUNTY; owns the Kijuju Heat plate (worn), the Wolf badge (a gift, worn) and the Sun colour (not worn).
const char* kState = R"({
  "season": {"id": 1, "name": "Winter", "year": 2026, "starts_at": "2026-12-10T12:00:00Z", "ends_at": "2027-03-01T00:00:00Z", "test": true},
  "tag": "RM-7K2QD", "linked": true,
  "wallet": {"balance": 2000000, "earned": 2400000, "lifetime": 9400000, "held": 0, "today": 0, "day_full": 2000000},
  "tier": null,
  "look": {"plate": "w1-plate-heat", "title": null, "badge": "w1-badge-wolf", "colour": null},
  "owned": [{"item": "w1-plate-heat", "season": 1, "via": "buy"}, {"item": "w1-badge-wolf", "season": 1, "via": "gift"},
            {"item": "w1-colour-sun", "season": 1, "via": "buy"}],
  "shop": [{"item": "w1-summit", "kind": "set", "name": "Winter Summit", "price": 15000000, "season": 1, "sort": 90},
           {"item": "w1-plate-heat", "kind": "plate", "name": "Kijuju Heat", "price": 1500000, "season": 1, "sort": 30},
           {"item": "w1-badge-reaper", "kind": "badge", "name": "Reaper", "price": 150000, "season": 1, "sort": 1},
           {"item": "w1-plate-shimmer", "kind": "plate", "name": "Shimmer", "price": 6000000, "season": 1, "sort": 50},
           {"item": "w1-title-kijuju", "kind": "title", "name": "Kijuju", "price": 600000, "season": 1, "sort": 20}],
  "contracts": {"week": "2026-W50", "ends_at": "2026-12-14T00:00:00Z",
                "goals": [{"slot": 1, "text": "Clear 12 arenas as Sheva", "target": 12, "progress": 5, "done": false, "reward": 500000},
                          {"slot": 2, "text": "Beat Popokarimu", "target": 1, "progress": 1, "done": true, "reward": 500000}]},
  "gifts_left": 3
})";

State StateOf(const char* text = kState) {
    State s;
    std::string error;
    const bool ok = rm::season::ParseState(text, &s, &error);
    INFO(error);
    REQUIRE(ok);
    return s;
}

int IndexOf(const seasonmenus::ShopParts& parts, const std::string& key) {
    for (std::size_t i = 0; i < parts.items.size(); ++i)
        if (parts.items[i].key == key) return static_cast<int>(i);
    return -1;
}

seasonmenus::ShopInputs InputsOf(const Catalogue& c, const State& s) {
    seasonmenus::ShopInputs in;
    in.catalogue = &c;
    in.state = &s;
    in.fresh = true;
    in.now = "2026-12-12T12:00:00Z";
    in.name = "KIJUJU_KID";
    return in;
}

}  // namespace

TEST_CASE("Season menus: with no season known the SEASON tab is one locked row saying why", "[season]") {
    const Catalogue c = RealCatalogue();
    seasonmenus::ShopInputs in;
    auto parts = seasonmenus::SeasonShopItems(in);
    REQUIRE(parts.items.size() == 1);
    CHECK(parts.items[0].label == "NO SEASON");
    CHECK(parts.items[0].locked);
    CHECK(parts.items[0].category == seasonmenus::kSeasonTab);

    in.catalogue = &c;
    parts = seasonmenus::SeasonShopItems(in);
    REQUIRE(parts.items.size() == 2);  // and the WARDROBE's NO BANNER YET (no achievement earned)
    CHECK(parts.items[0].label == "ASKING THE SERVER");
    CHECK(parts.items[1].key == seasonmenus::kNoBannerKey);
    in.status = "POST A RUN TO THE LEADERBOARDS FIRST";
    CHECK(seasonmenus::SeasonShopItems(in).items[0].label == "POST A RUN TO THE LEADERBOARDS FIRST");

    State between;
    between.in_season = false;
    between.lifetime = 9400000;
    in.state = &between;
    parts = seasonmenus::SeasonShopItems(in);
    REQUIRE(parts.items.size() == 2);  // and NO BANNER YET
    CHECK(parts.items[0].label == "BETWEEN SEASONS");
    CHECK(parts.items[0].help.find("9,400,000 BOUNTY") != std::string::npos);
    CHECK(parts.items[1].key == seasonmenus::kNoBannerKey);
    // The lists stay the same length as the rows (the overlay reads them by row).
    CHECK(parts.looks.size() == 2);
    CHECK(parts.prices.size() == 2);
    CHECK(parts.gifts.size() == 2);
    CHECK(parts.bands.size() == 2);
}

TEST_CASE("Season menus: the week's contracts, then the whole catalogue in the server's order, priced in BOUNTY", "[season]") {
    const Catalogue c = RealCatalogue();
    const State s = StateOf();
    const auto parts = seasonmenus::SeasonShopItems(InputsOf(c, s));
    REQUIRE(parts.items.size() == parts.looks.size());
    REQUIRE(parts.items.size() == parts.prices.size());
    REQUIRE(parts.items.size() == parts.gifts.size());

    // The contracts first: locked rows with their progress.
    REQUIRE(parts.items.size() >= 2);
    CHECK(parts.items[0].key == "contract/1");
    CHECK(parts.items[0].locked);
    CHECK(parts.items[0].detail == "5 / 12");
    CHECK(parts.items[0].label == "CONTRACT: CLEAR 12 ARENAS AS SHEVA");
    CHECK(parts.items[1].detail == "DONE");
    CHECK(parts.items[1].help.find("done, paid") != std::string::npos);

    // Then the shop by its sort: Reaper 1, Kijuju 20, Kijuju Heat 30, Shimmer 50, the summit 90.
    std::vector<std::string> shop;
    for (const auto& item : parts.items)
        if (item.key.rfind(seasonmenus::kItemKey, 0) == 0) shop.push_back(item.key);
    CHECK(shop == std::vector<std::string>{"season/w1-badge-reaper", "season/w1-title-kijuju", "season/w1-plate-heat", "season/w1-plate-shimmer",
                                           "season/w1-summit"});

    const int reaper = IndexOf(parts, "season/w1-badge-reaper");
    REQUIRE(reaper >= 0);
    const auto r = static_cast<std::size_t>(reaper);
    CHECK_FALSE(parts.items[r].locked);
    CHECK(parts.items[r].detail == "150K");
    CHECK(parts.prices[r] == 150000);
    CHECK(parts.items[r].category == seasonmenus::kSeasonTab);
    // Its row wears it over the look worn: the Wolf badge gives way to the Reaper, the plate stays.
    CHECK(parts.looks[r].badge == "w1-badge-reaper");
    CHECK(parts.looks[r].plate == "w1-plate-heat");
    CHECK(parts.items[r].help.find("You have 2,000,000 BOUNTY.") != std::string::npos);

    const auto owned = static_cast<std::size_t>(IndexOf(parts, "season/w1-plate-heat"));
    CHECK(parts.items[owned].detail == "OWNED");
    CHECK(parts.items[owned].locked);
    CHECK(parts.prices[owned] == -1);

    const auto dear = static_cast<std::size_t>(IndexOf(parts, "season/w1-plate-shimmer"));
    CHECK(parts.items[dear].locked);
    CHECK(parts.items[dear].detail == "6M");
    CHECK(parts.items[dear].help.find("Short by 4,000,000 BOUNTY.") != std::string::npos);

    // The summit set puts all three of its pieces on.
    const auto summit = static_cast<std::size_t>(IndexOf(parts, "season/w1-summit"));
    CHECK(parts.items[summit].detail == "15M");
    CHECK(parts.looks[summit].plate == "w1-plate-sun");
    CHECK(parts.looks[summit].badge == "w1-badge-crown");
    CHECK(parts.looks[summit].title == "w1-title-summit");

    // No partner known: no gift.
    CHECK(std::none_of(parts.gifts.begin(), parts.gifts.end(), [](bool g) { return g; }));
}

TEST_CASE("Season menus: X gives to the last partner, never the summit set; buying needs the Steam link", "[season]") {
    const Catalogue c = RealCatalogue();
    State s = StateOf();
    auto in = InputsOf(c, s);
    in.partnerName = "Grindin";
    in.partnerPlayer = "0f2c7a4e-9b1d-4c3e-8a5f-6d7e8f901234";
    auto parts = seasonmenus::SeasonShopItems(in);
    const auto reaper = static_cast<std::size_t>(IndexOf(parts, "season/w1-badge-reaper"));
    const auto summit = static_cast<std::size_t>(IndexOf(parts, "season/w1-summit"));
    CHECK(parts.gifts[reaper]);
    // The Season Shop Rework: X gives inside Y's try-on (outside it X pins the goal).
    CHECK(parts.items[reaper].help.find("Y, then X: give it to Grindin") != std::string::npos);
    CHECK_FALSE(parts.gifts[summit]);
    CHECK(parts.items[summit].help.find("give it to") == std::string::npos);
    // Owned here, still given (the giver pays for the partner's).
    CHECK(parts.gifts[static_cast<std::size_t>(IndexOf(parts, "season/w1-plate-heat"))]);
    // Contracts and the WARDROBE are never given.
    CHECK_FALSE(parts.gifts[0]);

    s.linked = false;
    in.state = &s;
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "season/w1-badge-reaper"))].help.find("Steam account linked") != std::string::npos);
}

TEST_CASE("Season menus: the achievements' looks in the WARDROBE, slot by slot with the season's, NEW, DEV, between seasons too",
          "[season][looks]") {
    Catalogue c = RealCatalogue();
    // Two achievement looks as rm::looks::AddTo puts them (a title in gold, a banner), the PC's title worn over none.
    rm::season::Item title;
    title.id = "ach-feat-flawless-title";
    title.kind = rm::season::Kind::Title;
    title.text = "Ghost";
    title.name = "Ghost";
    title.hidden = true;
    title.metal = 3;
    c.items.push_back(title);
    rm::season::Item banner;
    banner.id = "ach-feat-perfect-banner";
    banner.kind = rm::season::Kind::Plate;
    banner.name = "Perfect";
    banner.colors = {0x1A120C, 0x3A2A1C, 0x1A120C};
    banner.picture = "perfect";
    banner.hidden = true;
    banner.metal = 4;
    c.items.push_back(banner);
    State s = StateOf();
    seasonmenus::ShopInputs in = InputsOf(c, s);
    in.achLooks = {{"ach-feat-flawless-title", "Flawless", false}, {"ach-feat-perfect-banner", "Perfectionist", true}};
    in.pcWorn.plate = "ach-feat-perfect-banner";
    in.newLooks = {"ach-feat-flawless-title", "w1-colour-sun"};
    auto parts = seasonmenus::SeasonShopItems(in);
    std::vector<std::string> wardrobe;
    for (const auto& item : parts.items)
        if (item.category == seasonmenus::kWardrobeTab) wardrobe.push_back(item.key);
    // Plate slot (the season's, then the achievements'), title, badge, colour.
    CHECK(wardrobe == std::vector<std::string>{"wear/w1-plate-heat", "wear/ach-feat-perfect-banner", "wear/ach-feat-flawless-title",
                                               "wear/w1-badge-wolf", "wear/w1-colour-sun"});
    const auto heat = static_cast<std::size_t>(IndexOf(parts, "wear/w1-plate-heat"));
    const auto perfect = static_cast<std::size_t>(IndexOf(parts, "wear/ach-feat-perfect-banner"));
    const auto ghost = static_cast<std::size_t>(IndexOf(parts, "wear/ach-feat-flawless-title"));
    const auto sun = static_cast<std::size_t>(IndexOf(parts, "wear/w1-colour-sun"));
    CHECK(parts.items[heat].detail == "PLATE");  // the achievement's banner is worn over it: one look a slot
    CHECK(parts.items[perfect].detail == "WEARING");
    CHECK(parts.items[ghost].detail == "TITLE");
    CHECK(parts.items[ghost].label == "GHOST");
    CHECK(parts.items[ghost].badge == "NEW");
    CHECK(parts.items[sun].badge == "NEW");
    CHECK(parts.items[heat].badge.empty());
    CHECK(parts.items[ghost].help.find("TITLE, from Flawless.") == 0);
    CHECK(parts.items[ghost].color == (0xFF000000u | 0xFFD34Du));  // gold ink
    CHECK(parts.kinds[perfect] == "BACKGROUNDS");
    CHECK(parts.kinds[heat] == "BACKGROUNDS");
    CHECK(parts.kinds[ghost] == "TITLES");
    // Its band inside BACKGROUNDS (2026-12-14, "Banners first, inside Backgrounds"); a banner is had: no NO BANNER YET.
    CHECK(parts.bands[perfect] == "BANNERS");
    CHECK(parts.bands[heat] == "PLATES");
    CHECK(parts.bands[ghost].empty());
    CHECK(IndexOf(parts, seasonmenus::kNoBannerKey) < 0);
    CHECK(parts.lines[perfect] == "BANNER");
    CHECK(parts.lines[heat] == "PLATE");
    CHECK(parts.looks[ghost].title == "ach-feat-flawless-title");  // its row shows it on, over the banner worn
    CHECK(parts.looks[ghost].plate == "ach-feat-perfect-banner");
    CHECK(parts.looks[heat].plate == "w1-plate-heat");
    // Developer mode's: DEV until worn.
    in.pcWorn = {};
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "wear/ach-feat-perfect-banner"))].detail == "DEV");
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "wear/w1-plate-heat"))].detail == "WEARING");
    // Between seasons (and with no state at all) the achievements' looks are still worn from here.
    s.in_season = false;
    in.state = &s;
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(IndexOf(parts, "wear/ach-feat-flawless-title") >= 0);
    CHECK(IndexOf(parts, "wear/w1-plate-heat") < 0);
    in.state = nullptr;
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(IndexOf(parts, "wear/ach-feat-flawless-title") >= 0);
    CHECK(parts.items.size() == parts.lines.size());
    CHECK(IndexOf(parts, seasonmenus::kNoBannerKey) < 0);
    // No banner had: BACKGROUNDS' BANNERS band says NO BANNER YET (2026-12-14, q3 C "Only the ones you have"), in a season
    // and out of one.
    in.achLooks = {{"ach-feat-flawless-title", "Flawless", false}};
    for (const bool season : {true, false}) {
        INFO(season);
        s.in_season = season;
        in.state = &s;
        parts = seasonmenus::SeasonShopItems(in);
        const int none = IndexOf(parts, seasonmenus::kNoBannerKey);
        REQUIRE(none >= 0);
        CHECK(parts.items[static_cast<std::size_t>(none)].label == "NO BANNER YET");
        CHECK(parts.kinds[static_cast<std::size_t>(none)] == "BACKGROUNDS");
        CHECK(parts.bands[static_cast<std::size_t>(none)] == "BANNERS");
        CHECK(parts.items.size() == parts.bands.size());
    }
}

TEST_CASE("Season menus: the WARDROBE lists what is owned by slot, the worn ones WEARING", "[season]") {
    const Catalogue c = RealCatalogue();
    State s = StateOf();
    auto parts = seasonmenus::SeasonShopItems(InputsOf(c, s));
    std::vector<std::string> wardrobe;
    for (const auto& item : parts.items)
        if (item.category == seasonmenus::kWardrobeTab) wardrobe.push_back(item.key);
    // Plate, title, badge, colour: the slots' order (NO BANNER YET after the plates, under BACKGROUNDS alone).
    CHECK(wardrobe == std::vector<std::string>{"wear/w1-plate-heat", seasonmenus::kNoBannerKey, "wear/w1-badge-wolf", "wear/w1-colour-sun"});
    const auto plate = static_cast<std::size_t>(IndexOf(parts, "wear/w1-plate-heat"));
    const auto wolf = static_cast<std::size_t>(IndexOf(parts, "wear/w1-badge-wolf"));
    const auto sun = static_cast<std::size_t>(IndexOf(parts, "wear/w1-colour-sun"));
    CHECK(parts.items[plate].detail == "WEARING");
    CHECK(parts.items[wolf].detail == "WEARING");
    CHECK(parts.items[wolf].help.find("a gift") != std::string::npos);
    CHECK(parts.items[sun].detail == "NAME COLOUR");
    CHECK(parts.looks[sun].colour == "w1-colour-sun");  // its row shows it on
    CHECK(parts.looks[plate].colour.empty());
    CHECK(seasonmenus::ItemOfKey("wear/w1-colour-sun") == "w1-colour-sun");
    CHECK(seasonmenus::ItemOfKey("season/w1-summit") == "w1-summit");
    CHECK(seasonmenus::ItemOfKey("contract/1").empty());
    CHECK(seasonmenus::ItemOfKey("weapon/m92f").empty());

    s.owned.clear();
    parts = seasonmenus::SeasonShopItems(InputsOf(c, s));
    const int none = IndexOf(parts, "wear/none");
    REQUIRE(none >= 0);
    CHECK(parts.items[static_cast<std::size_t>(none)].label == "NOTHING YET");
    CHECK(parts.items[static_cast<std::size_t>(none)].locked);
}

TEST_CASE("Season menus: the last press's outcome shows on its own row; Y's try-on stays under every row", "[season]") {
    const Catalogue c = RealCatalogue();
    const State s = StateOf();
    auto in = InputsOf(c, s);
    in.note = "NOT ENOUGH BOUNTY.";
    in.noteKey = "season/w1-plate-shimmer";
    in.tried = namelook::Wearing(c, {}, "w1-title-kijuju");
    in.tryOn = true;
    const auto parts = seasonmenus::SeasonShopItems(in);
    const auto dear = static_cast<std::size_t>(IndexOf(parts, "season/w1-plate-shimmer"));
    const auto reaper = static_cast<std::size_t>(IndexOf(parts, "season/w1-badge-reaper"));
    CHECK(parts.items[dear].help.rfind("NOT ENOUGH BOUNTY.\n", 0) == 0);
    CHECK(parts.items[reaper].help.find("NOT ENOUGH BOUNTY.") == std::string::npos);
    // The tried title under the Reaper's row, and the Shimmer plate's row keeps it too.
    CHECK(parts.looks[reaper].title == "w1-title-kijuju");
    CHECK(parts.looks[reaper].badge == "w1-badge-reaper");
    CHECK(parts.looks[dear].title == "w1-title-kijuju");
    CHECK(parts.looks[dear].plate == "w1-plate-shimmer");
}

// The Season Shop Rework (desk card seasonal-shop, 2026-12-11): 9,000,000 BOUNTY; owns the Gold M92F (worn) and the Chrome
// Knife (not worn); the Chrome M92F out the day before (NEW), the Gold L.Hawk in the February drop.
const char* kFinishState = R"({
  "season": {"id": 1, "name": "Winter", "year": 2026, "starts_at": "2026-12-10T12:00:00Z", "ends_at": "2027-03-01T00:00:00Z", "test": true},
  "tag": "RM-7K2QD", "linked": true,
  "wallet": {"balance": 9000000, "earned": 9000000, "lifetime": 9000000, "held": 0, "today": 0, "day_full": 2000000},
  "tier": null,
  "look": {"plate": null, "title": null, "badge": null, "colour": null, "finishes": {"m92f": "w1-fin-m92f-gold"}},
  "owned": [{"item": "w1-fin-m92f-gold", "season": 1, "via": "buy"}, {"item": "w1-fin-knife-chrome", "season": 1, "via": "earned"}],
  "shop": [{"item": "w1-badge-reaper", "kind": "badge", "name": "Reaper", "price": 600000, "season": 1, "sort": 1},
           {"item": "w1-fin-m92f-chrome", "kind": "finish", "name": "Chrome M92F", "price": 8000000, "season": 1, "sort": 40,
            "gun": "m92f", "finish": "chrome", "from": "2026-12-11T00:00:00Z"},
           {"item": "w1-fin-m92f-gold", "kind": "finish", "name": "Gold M92F", "price": 32000000, "season": 1, "sort": 41,
            "gun": "m92f", "finish": "gold", "from": "2026-12-11T00:00:00Z"},
           {"item": "w1-fin-lhawk-gold", "kind": "finish", "name": "Gold L.Hawk", "price": 32000000, "season": 1, "sort": 42,
            "gun": "lhawk", "finish": "gold", "from": "2027-02-01T00:00:00Z"},
           {"item": "w1-summit", "kind": "set", "name": "Winter Summit", "price": 100000000, "season": 1, "sort": 90}],
  "contracts": {"week": "2026-W50", "ends_at": "2026-12-14T00:00:00Z", "goals": []},
  "gifts_left": 3
})";

TEST_CASE("Season menus: the gun finishes in their own FINISHES tab, each tile's rarity, a drop NEW and a later drop locked", "[season]") {
    const Catalogue c = RealCatalogue();
    const State s = StateOf(kFinishState);
    const auto parts = seasonmenus::SeasonShopItems(InputsOf(c, s));
    REQUIRE(parts.items.size() == parts.rarity.size());
    REQUIRE(parts.items.size() == parts.goals.size());
    REQUIRE(parts.items.size() == parts.pins.size());
    std::vector<std::string> season, finishes;
    for (const auto& item : parts.items) {
        if (item.category == seasonmenus::kSeasonTab) season.push_back(item.key);
        if (item.category == seasonmenus::kFinishTab) finishes.push_back(item.key);
    }
    // The finishes out of the SEASON tab (the Credits SHOP's own GUNS tab is another).
    CHECK(season == std::vector<std::string>{"season/w1-badge-reaper", "season/w1-summit"});
    CHECK(finishes == std::vector<std::string>{"season/w1-fin-m92f-chrome", "season/w1-fin-m92f-gold", "season/w1-fin-lhawk-gold"});
    CHECK(std::string(seasonmenus::kFinishTab) != "GUNS");
    CHECK(seasonmenus::SeasonTab("FINISHES"));
    CHECK_FALSE(seasonmenus::SeasonTab("GUNS"));

    const auto chrome = static_cast<std::size_t>(IndexOf(parts, "season/w1-fin-m92f-chrome"));
    const auto gold = static_cast<std::size_t>(IndexOf(parts, "season/w1-fin-m92f-gold"));
    const auto hawk = static_cast<std::size_t>(IndexOf(parts, "season/w1-fin-lhawk-gold"));
    const auto reaper = static_cast<std::size_t>(IndexOf(parts, "season/w1-badge-reaper"));
    const auto summit = static_cast<std::size_t>(IndexOf(parts, "season/w1-summit"));
    // A finish's tile: the gun's own picture, painted ("finish:<item>"), its price, NEW the day after its drop.
    CHECK(parts.items[chrome].gameItem == 0x0102);
    CHECK(parts.items[chrome].namedGun == "finish:w1-fin-m92f-chrome");
    CHECK(parts.items[chrome].detail == "8M");
    CHECK(parts.items[chrome].badge == "NEW");
    CHECK(parts.items[chrome].icon == "handgun");
    CHECK_FALSE(parts.items[chrome].locked);
    CHECK(parts.items[chrome].help.find("GUN FINISH: your M92F in Chrome") != std::string::npos);
    CHECK(parts.looks[chrome].Plain());  // no name look to try on: Y shows its picture large
    // Owned: OWNED, never pinned.
    CHECK(parts.items[gold].detail == "OWNED");
    CHECK_FALSE(parts.pins[gold]);
    // February's drop: locked until its day, its date in place of its price.
    CHECK(parts.items[hawk].detail == "FROM 1 FEB");
    CHECK(parts.items[hawk].locked);
    CHECK(parts.items[hawk].badge.empty());
    CHECK(parts.items[hawk].help.find("On sale from 1 FEB") != std::string::npos);
    // The rarity by price: blue, red, gold.
    CHECK(parts.rarity[reaper] == 0x4B69FFu);
    CHECK(parts.rarity[chrome] == 0xC8402Cu);
    CHECK(parts.rarity[hawk] == 0xFFC74Du);
    CHECK(parts.rarity[summit] == 0xFFC74Du);
    CHECK(parts.rarity[0] == parts.rarity[reaper]);  // the first row is the Reaper (no contracts this week)
    // X pins a tile not owned; none is the goal yet.
    CHECK(parts.pins[chrome]);
    CHECK(parts.pins[summit]);
    CHECK(std::all_of(parts.goals.begin(), parts.goals.end(), [](float g) { return g < 0.0f; }));
    CHECK(parts.items[chrome].help.find("X: set it as your goal") != std::string::npos);
}

TEST_CASE("Season menus: X's goal shows GOAL and its bar; the WARDROBE wears one finish a gun", "[season]") {
    const Catalogue c = RealCatalogue();
    const State s = StateOf(kFinishState);
    auto in = InputsOf(c, s);
    in.goal = "w1-fin-lhawk-gold";
    auto parts = seasonmenus::SeasonShopItems(in);
    const auto hawk = static_cast<std::size_t>(IndexOf(parts, "season/w1-fin-lhawk-gold"));
    CHECK(parts.items[hawk].badge == "GOAL");
    CHECK(parts.goals[hawk] == Catch::Approx(9.0 / 32.0));
    CHECK(parts.items[hawk].help.find("Your goal: X unpins it.") != std::string::npos);
    // An owned goal is met: no bar.
    in.goal = "w1-fin-m92f-gold";
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(parts.goals[static_cast<std::size_t>(IndexOf(parts, "season/w1-fin-m92f-gold"))] < 0.0f);

    // The WARDROBE: the owned finishes after the name looks, by gun; the worn one WEARING.
    std::vector<std::string> wardrobe;
    for (const auto& item : parts.items)
        if (item.category == seasonmenus::kWardrobeTab) wardrobe.push_back(item.key);
    CHECK(wardrobe == std::vector<std::string>{seasonmenus::kNoBannerKey, "wear/w1-fin-m92f-gold", "wear/w1-fin-knife-chrome"});
    const auto worn = static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-m92f-gold"));
    const auto knife = static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-knife-chrome"));
    CHECK(parts.items[worn].detail == "WEARING");
    CHECK(parts.items[worn].namedGun == "finish:w1-fin-m92f-gold");
    CHECK(parts.items[knife].detail == "KNIFE");
    CHECK(parts.items[knife].gameItem == 0x0101);
    CHECK(parts.items[knife].help.find("earned") != std::string::npos);
    CHECK(seasonmenus::ItemOfKey("wear/w1-fin-knife-chrome") == "w1-fin-knife-chrome");
    // Wearing a finish puts it on its gun in place of the one there.
    const rm::season::Look look = namelook::Wearing(c, s.look, "w1-fin-m92f-chrome");
    CHECK(look.finishes == std::vector<std::string>{"w1-fin-m92f-chrome"});
}

TEST_CASE("Season menus: developer mode lists every gun finish in the WARDROBE, worn on this PC alone", "[season]") {
    const Catalogue c = RealCatalogue();
    // No season known (the unlocked package never asks the server): the WARDROBE's finishes all the same.
    seasonmenus::ShopInputs in;
    in.catalogue = &c;
    in.developer = true;
    in.devFinishes = {"w1-fin-knife-gold"};
    auto parts = seasonmenus::SeasonShopItems(in);
    REQUIRE(parts.items.size() == parts.rarity.size());
    CHECK(parts.items[0].label == "ASKING THE SERVER");
    int rows = 0;
    for (const auto& item : parts.items)
        if (item.category == seasonmenus::kWardrobeTab) ++rows;
    CHECK(rows == 18);  // 16 on sale, the earned Uroboros M92F and NO BANNER YET
    const auto knife = static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-knife-gold"));
    const auto night = static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-m92f-nightops"));
    CHECK(parts.items[knife].detail == "WEARING");
    CHECK(parts.items[night].detail == "DEV");
    CHECK(parts.items[night].help.find("DEVELOPER MODE") != std::string::npos);
    CHECK_FALSE(parts.items[night].locked);

    // Off: no finish rows without a season (the status line and NO BANNER YET alone).
    in.developer = false;
    CHECK(seasonmenus::SeasonShopItems(in).items.size() == 2);
    // In a season, the owned ones are the server's (not DEV); the rest DEV.
    const State s = StateOf(kFinishState);
    in = InputsOf(c, s);
    in.developer = true;
    parts = seasonmenus::SeasonShopItems(in);
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-m92f-gold"))].detail == "WEARING");
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-knife-chrome"))].detail == "KNIFE");
    CHECK(parts.items[static_cast<std::size_t>(IndexOf(parts, "wear/w1-fin-ak74-arctic"))].detail == "DEV");
}

TEST_CASE("Season looks resolve to what is drawn: an unknown id drops out, the tier is the metal", "[season]") {
    const Catalogue c = RealCatalogue();
    rm::season::Look look;
    look.plate = "w1-plate-heat";
    look.badge = "w1-hat-odd";  // a newer partner's item this install lacks
    look.title = "w1-badge-wolf";  // an item in the wrong slot
    look.tier = "gold";
    const namelook::Look r = namelook::Resolve(c, look);
    CHECK(r.plate);
    CHECK(r.colors.size() >= 2);
    CHECK(r.badge.empty());
    CHECK(r.title.empty());
    CHECK(r.metalName == "GOLD");
    CHECK(r.metal.size() == 3);
    CHECK_FALSE(r.Plain());
    CHECK(namelook::Resolve(c, {}).Plain());

    const rm::season::Look summit = namelook::Wearing(c, {}, "w1-summit");
    const namelook::Look s = namelook::Resolve(c, summit);
    CHECK(s.plate);
    CHECK(s.badge == c.Find("w1-badge-crown")->icon);
    CHECK(s.title == namelook::Caps(c.Find("w1-title-summit")->text));
    CHECK(namelook::Wearing(c, summit, "no-such-item") == summit);
}

TEST_CASE("Season menus: LEADERBOARDS' SEASON, LIFETIME and ACHIEVEMENTS boards after the others", "[season]") {
    std::vector<nativemenu::Item> items(3);  // three rows of the other boards
    nativemenu::BoardTable table;
    table.tabs.resize(4);
    table.rows.resize(3);
    std::vector<rm::season::BoardRow> rows;
    const auto add = [&](std::int64_t place, std::string player, std::string name, std::int64_t amount, bool mine = false) {
        rm::season::BoardRow r;
        r.place = place;
        r.player = std::move(player);
        r.name = std::move(name);
        r.amount = amount;
        r.mine = mine;
        rows.push_back(std::move(r));
    };
    add(1, "p-1", "BSAA_GHOST", 12480330);
    add(2, "p-2", "Kijuju_Kid", 9100000, true);
    add(12, "p-12", "Grindin", 400000);
    std::vector<rm::season::BoardRow> points;
    {
        rm::season::BoardRow r;
        r.place = 1;
        r.player = "p-2";
        r.name = "Kijuju_Kid";
        r.amount = 1240;
        r.mine = true;
        points.push_back(r);
    }
    std::array<seasonmenus::SeasonBoardInput, seasonmenus::kSeasonBoards> boards;
    boards[0].rows = &rows;
    boards[1].error = "answer 500";
    boards[2].rows = &points;
    const State s = StateOf();
    int looked = 0;
    seasonmenus::AddSeasonBoards(items, table, 4, boards, &s, "2026-12-12T12:00:00Z", "", seasonmenus::Same,
                                 [&](const std::string& player) {
                                     ++looked;
                                     return player == "p-1" ? std::make_shared<const namelook::Look>(namelook::Look{true}) : nullptr;
                                 });
    REQUIRE(table.tabs.size() == 7);
    CHECK(table.tabs[4].title == "SEASON");
    CHECK(table.tabs[4].count == "3 PLAYERS");
    CHECK(table.tabs[4].youTitle == "YOU, 2ND");
    CHECK(table.tabs[4].youLine == "9,100,000 BOUNTY.");
    CHECK(table.tabs[5].title == "LIFETIME");
    CHECK(table.tabs[5].status == "NO ANSWER");
    REQUIRE(items.size() == table.rows.size());
    REQUIRE(items.size() == 3 + 3 + 1 + 1);
    CHECK(items[3].key == "lb/4/p-1");
    CHECK(items[3].category == "SEASON");
    CHECK(table.rows[3].tab == 4);
    CHECK(table.rows[3].score == "12,480,330");
    CHECK(table.rows[3].look != nullptr);
    CHECK(table.rows[4].look == nullptr);
    CHECK(looked == 4);
    CHECK(table.rows[4].mine);
    CHECK(items[4].color == 0xFFE8B54Au);
    CHECK(table.canJump);
    CHECK(table.rows[5].gapBefore);  // 2nd, then 12th
    CHECK(table.rows[5].sub == "12TH THIS SEASON");
    CHECK_FALSE(table.rows[3].gapBefore);
    // LIFETIME did not answer: its one placeholder, pressed to ask again.
    CHECK(items[6].key == "lb/5");
    CHECK(items[6].label == "NO ANSWER");
    CHECK_FALSE(table.rows[6].entry);
    CHECK(boardmenus::TabOfKey(items[6].key) == 5);
    // ACHIEVEMENTS: the server-checked achievements' points, the player's own place on it.
    CHECK(table.tabs[6].title == "ACHIEVEMENTS");
    CHECK(table.tabs[6].count == "1 PLAYER");
    CHECK(table.tabs[6].youTitle == "YOU, 1ST");
    CHECK(table.tabs[6].youLine == "1,240 POINTS.");
    CHECK(items[7].key == "lb/6/p-2");
    CHECK(items[7].category == "ACHIEVEMENTS");
    CHECK(table.rows[7].score == "1,240");
    CHECK(table.rows[7].sub == "1ST IN ACHIEVEMENTS");
    CHECK(table.rows[7].stats.back().label == "POINTS");

    // Loading and empty boards.
    std::vector<nativemenu::Item> more;
    nativemenu::BoardTable t2;
    std::vector<rm::season::BoardRow> none;
    std::array<seasonmenus::SeasonBoardInput, seasonmenus::kSeasonBoards> b2;
    b2[0].rows = &none;
    b2[2].rows = &none;
    seasonmenus::AddSeasonBoards(more, t2, 0, b2, nullptr, "", "");
    REQUIRE(more.size() == 3);
    CHECK(more[0].label == "NO BOUNTY YET");
    CHECK(more[1].label == "LOADING");
    CHECK(more[2].label == "NO POINTS YET");
    CHECK(t2.tabs[0].youTitle == "YOU");
    CHECK(t2.tabs[1].status == "LOADING");
}

TEST_CASE("Season menus: places read as ordinals", "[season]") {
    CHECK(seasonmenus::detail::Ordinal(1) == "1ST");
    CHECK(seasonmenus::detail::Ordinal(2) == "2ND");
    CHECK(seasonmenus::detail::Ordinal(3) == "3RD");
    CHECK(seasonmenus::detail::Ordinal(4) == "4TH");
    CHECK(seasonmenus::detail::Ordinal(11) == "11TH");
    CHECK(seasonmenus::detail::Ordinal(12) == "12TH");
    CHECK(seasonmenus::detail::Ordinal(13) == "13TH");
    CHECK(seasonmenus::detail::Ordinal(21) == "21ST");
    CHECK(seasonmenus::detail::Ordinal(112) == "112TH");
    CHECK(seasonmenus::detail::Ordinal(1001) == "1001ST");
}

TEST_CASE("Season menus: CREDITS' supporters, MOD SETTINGS' SEASON TAG and STEAM LINK, the profile's lines", "[season]") {
    const Catalogue c = RealCatalogue();
    std::vector<rm::season::Supporter> supporters{{"Kijuju_Kid", "gold"}, {"Someone", "wood"}};
    const auto rows = seasonmenus::SupporterItems(supporters, &c, 40);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].key == "line/40");
    CHECK(rows[1].key == "line/41");
    CHECK(rows[0].label == "KIJUJU_KID");
    CHECK(rows[0].detail == "GOLD SUPPORTER");
    CHECK(rows[0].color == (0xFF000000u | c.FindTier("gold")->colors[1]));
    CHECK(rows[1].detail == "SUPPORTER");  // a tier this install doesn't know
    CHECK(rows[0].help.find("buys nothing") != std::string::npos);

    const State s = StateOf();
    const auto tag = seasonmenus::TagRow(&s, "");
    CHECK(tag.label == "SEASON TAG   RM-7K2QD");
    CHECK_FALSE(tag.locked);
    const auto noTag = seasonmenus::TagRow(nullptr, "THE LEADERBOARDS ARE OFFLINE");
    CHECK(noTag.locked);
    CHECK(noTag.help == "THE LEADERBOARDS ARE OFFLINE");

    CHECK(seasonmenus::SteamLinkRow(&s).label == "STEAM LINK   LINKED");
    CHECK(seasonmenus::SteamLinkRow(&s).locked);
    State unlinked = s;
    unlinked.linked = false;
    CHECK(seasonmenus::SteamLinkRow(&unlinked).label == "STEAM LINK   NOT LINKED");
    CHECK_FALSE(seasonmenus::SteamLinkRow(&unlinked).locked);
    CHECK(seasonmenus::SteamLinkRow(nullptr).locked);

    rm::season::ProfileCard p;
    p.lifetime = 13930330;
    p.seasons = {{1, "Winter", 2026, 13930330, true}, {2, "Spring", 2027, 0, false}};
    CHECK(seasonmenus::LifetimeLine(p) == "LIFETIME 13,930,330 BOUNTY");
    CHECK(seasonmenus::SeasonMarks(p) == std::vector<std::string>{"WINTER 2026  SUMMIT", "SPRING 2027"});
}
