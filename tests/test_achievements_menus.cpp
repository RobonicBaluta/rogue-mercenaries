// ACHIEVEMENTS in the Rogue menus (adapters/re5/src/achievements_menus.h; the user's answers on the Achievements workshop,
// 2026-12-10): the main row's tag, the SHOP-like tiles a tab each (metal tints, dark until earned, NEW and PINNED, ??? for
// a secret), the server's parts (rarity, the event's missions, its points), the looks Y wears and STATISTICS' section.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../adapters/re5/src/achievements_menus.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rmre5;
using namespace rm::achievements;

namespace {

Catalogue Real() {
    std::ifstream in(rm::test::ConfigDir() / "achievements.json", std::ios::binary);
    REQUIRE(in);
    std::ostringstream text;
    text << in.rdbuf();
    const rm::ContentLoadResult shipped = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(shipped.ok());
    std::vector<CharacterName> names;
    for (const rm::CharacterDef& c : shipped.content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    const auto c = LoadCatalogue(text.str(), names, &error);
    INFO(error);
    REQUIRE(c);
    return *c;
}

const nativemenu::Item* Tile(const std::vector<nativemenu::Item>& items, const std::string& key) {
    const auto it = std::find_if(items.begin(), items.end(), [&](const nativemenu::Item& i) { return i.key == key; });
    return it == items.end() ? nullptr : &*it;
}

std::uint32_t Argb(Metal m) { return 0xFF000000u | MetalColour(m); }

}  // namespace

TEST_CASE("Achievements menu: the main row says NEW, else how many of all", "[achievements][menus]") {
    const Catalogue cat = Real();
    rm::Profile p;
    CHECK(achmenus::RowDetail(cat, p) == "0 OF " + std::to_string(Total(cat)));
    p.achievements.earned["feat-chain"] = {1, ""};
    CHECK(achmenus::RowDetail(cat, p) == "1 OF " + std::to_string(Total(cat)));
    p.achievements.unseen.insert("feat-chain");
    CHECK(achmenus::RowDetail(cat, p) == "NEW");
}

TEST_CASE("Achievements menu: the tiles, a tab each in order, cast in their metal once earned", "[achievements][menus]") {
    const Catalogue cat = Real();
    rm::Profile p;
    p.stats.total_kills = 6000;  // CAREER's kills: III (silver) earned at 5,000
    p.achievements.earned["car-kills"] = {3, "2026-12-10T12:00:00Z"};
    p.achievements.earned["sec-knife"] = {1, ""};
    p.achievements.pins = {"car-kills"};
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    in.fresh = {"sec-knife"};
    in.now = "2026-12-10T12:00:00Z";
    const auto items = achmenus::Items(in);
    // The tabs in the catalogue's order, each tile in its tab's name.
    std::vector<std::string> order;
    for (const auto& i : items)
        if (order.empty() || order.back() != i.category) order.push_back(i.category);
    CHECK(order == std::vector<std::string>{"CAREER", "FEATS", "LADDER", "SECRETS", "EVENTS", "CHARACTERS"});  // no UNLOCKS without characters

    const auto* kills = Tile(items, "ach/car-kills");
    REQUIRE(kills);
    CHECK(kills->tint == Argb(Metal::Silver));
    // The whole row cast in its tier's metal, its rarity (desk card achievements-2: "they all have the same color"), the
    // five tiers as pips: I and II bronze and III silver earned, IV gold and V platinum not yet.
    CHECK(kills->metal == 2);
    CHECK(kills->cast);
    CHECK(kills->pips == std::vector<int>{1, 1, 2, -3, -4});
    CHECK(kills->level == "TIER III OF V");
    CHECK(kills->detail == "6,000 / 20,000");
    CHECK(kills->badge == "PINNED");
    CHECK(kills->help.find("GOLD, +1,000 Credits.") != std::string::npos);
    CHECK(kills->help.find("Earned 2026-12-10.") != std::string::npos);
    CHECK(kills->help.find("A takes it off your profile card.") != std::string::npos);

    const auto* runs = Tile(items, "ach/car-runs");
    REQUIRE(runs);
    CHECK(runs->tint == achmenus::kDark);
    CHECK(runs->metal == 1);  // tier I's bronze, in its words only
    CHECK_FALSE(runs->cast);
    CHECK(runs->pips == std::vector<int>{-1, -1, -2, -3, -4});
    CHECK(runs->level == "TIER I NEXT");

    // A secret: ??? and its hint until earned; earned, its name, NEW this visit, its title to wear.
    const auto* night = Tile(items, "ach/sec-night");
    REQUIRE(night);
    CHECK(night->label == "???");
    CHECK_FALSE(night->cast);
    CHECK(night->metal == achmenus::MetalRank(cat.Find("sec-night")->metal));
    CHECK(night->pips.empty());
    CHECK(night->help.find("A secret. Can't sleep?") != std::string::npos);
    const auto* knife = Tile(items, "ach/sec-knife");
    REQUIRE(knife);
    CHECK(knife->label != "???");
    CHECK(knife->badge == "NEW");
    CHECK(knife->tint == Argb(Metal::Gold));
    CHECK(knife->metal == 3);
    CHECK(knife->cast);
    CHECK(knife->help.find("Y wears its title.") != std::string::npos);

    // LADDER: the server's, and its words say so.
    const auto* champ = Tile(items, "ach/lad-champ");
    REQUIRE(champ);
    CHECK(champ->help.find("when the day or season closes") != std::string::npos);
    CHECK(champ->help.find("Counted each time.") != std::string::npos);

    // The unlocked package: the list, and the help says it earns none.
    in.unlocked = true;
    CHECK(Tile(achmenus::Items(in), "ach/car-runs")->help.find("The unlocked package earns none.") != std::string::npos);
}

TEST_CASE("Achievements menu: rarity once ten players count, the event's missions from the server", "[achievements][menus]") {
    const Catalogue cat = Real();
    ServerState st;
    st.reached = true;
    st.players = 9;
    st.rarity["feat-chain"] = 0.04;
    CHECK(achmenus::RarityText(st, "feat-chain").empty());  // too few players to say
    st.players = 250;
    CHECK(achmenus::RarityText(st, "feat-chain") == "EARNED BY 4%");
    st.rarity["feat-chain"] = 0.004;
    CHECK(achmenus::RarityText(st, "feat-chain") == "EARNED BY 0.4%");
    CHECK(achmenus::RarityText(st, "nope").empty());

    rm::Profile p;
    st.missions = {{"ev-kills", 1200, false}, {"ev-boss", 10, true}};
    st.points = 1240;
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    in.server = st;
    in.now = "2026-12-22T12:00:00Z";
    const auto items = achmenus::Items(in);
    const auto* event = Tile(items, "ache/winter-2026");
    REQUIRE(event);
    CHECK(event->detail == "16 DAYS LEFT");  // the 22nd to the 6th, both counted
    const auto* kills = Tile(items, "achm/ev-kills");
    REQUIRE(kills);
    CHECK(kills->detail == "1,200 / 2,000");
    CHECK(kills->level == "+600,000 BOUNTY");  // the Season Shop Rework's Winter missions, four times their first pay
    CHECK(kills->tint == achmenus::kDark);
    CHECK_FALSE(kills->cast);
    CHECK(Tile(items, "achm/ev-boss")->detail == "DONE");
    CHECK(Tile(items, "achm/ev-boss")->cast);  // a mission done: cast in gold
    CHECK(Tile(items, "achm/ev-boss")->metal == 3);
    // Before it begins, and once it is over.
    in.now = "2026-12-18T12:00:00Z";
    CHECK(Tile(achmenus::Items(in), "ache/winter-2026")->detail == "IN 2 DAYS");
    in.now = "2027-01-08T12:00:00Z";
    const auto over = achmenus::Items(in);
    CHECK(Tile(over, "ache/winter-2026")->detail == "OVER");
    CHECK(Tile(over, "ache/winter-2026")->locked);
    // The screen's line: the server's points once it said them.
    CHECK(achmenus::OwnerLine(cat, p, st, "") == "0 OF " + std::to_string(Total(cat)) + "   1,240 POINTS");
    CHECK(achmenus::OwnerLine(cat, p, ServerState{}, "Ghost") == "GHOST   0 OF " + std::to_string(Total(cat)) + "   0 POINTS");
}

TEST_CASE("Achievements menu: a character's five, its master title, the looks Y wears", "[achievements][menus]") {
    const Catalogue cat = Real();
    rm::Profile p;
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    const auto start = achmenus::Items(in);
    const auto* chris = Tile(start, "achc/chris");
    REQUIRE(chris);
    CHECK(chris->level == "0 OF 5");
    CHECK(chris->tint == achmenus::kDark);
    CHECK(chris->metal == 0);
    CHECK_FALSE(chris->cast);
    REQUIRE(chris->pips.size() == cat.mastery_kinds.size());
    for (const int pip : chris->pips) CHECK(pip < 0);
    CHECK(achmenus::LookOfKey(cat, p, "achc/chris").empty());
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    const auto mastered = achmenus::Items(in);
    CHECK(Tile(mastered, "achc/chris")->level == "5 OF 5");
    CHECK(Tile(mastered, "achc/chris")->detail == "CHRIS MASTER");
    CHECK(Tile(mastered, "achc/chris")->cast);  // all five: cast in gold, every pip lit
    CHECK(Tile(mastered, "achc/chris")->metal == 3);
    for (const int pip : Tile(mastered, "achc/chris")->pips) CHECK(pip > 0);
    CHECK(Tile(mastered, "achc/chris")->help.find("Y wears it.") != std::string::npos);
    CHECK(achmenus::LookOfKey(cat, p, "achc/chris") == "title:mas-chris");

    // CAREER's highest badge (IV and V), a feat's title; nothing for one without.
    p.achievements.earned["car-kills"] = {5, ""};
    p.achievements.earned["feat-flawless"] = {1, ""};
    p.achievements.earned["feat-chain"] = {1, ""};
    CHECK(achmenus::LookOfKey(cat, p, "ach/car-kills") == "badge:car-kills:5");
    CHECK(achmenus::LookOfKey(cat, p, "ach/feat-flawless") == "title:feat-flawless");
    CHECK(achmenus::LookOfKey(cat, p, "ach/feat-chain").empty());
    CHECK(achmenus::LookOfKey(cat, p, "ach/feat-sidearm").empty());  // not earned
    CHECK(achmenus::LookOfKey(cat, p, "achm/ev-kills").empty());

    p.achievements.title = "title:feat-flawless";
    p.achievements.badge = "badge:car-kills:5";
    CHECK(achmenus::WornTitle(cat, p) == "Ghost");
    REQUIRE(achmenus::WornBadge(cat, p));
    CHECK(achmenus::WornBadge(cat, p)->metal == Metal::Platinum);
    CHECK(Tile(achmenus::Items(in), "ach/feat-flawless")->help.find("Y takes its title off.") != std::string::npos);
    p.achievements.earned.erase("feat-flawless");  // a profile that no longer has it wears nothing
    CHECK(achmenus::WornTitle(cat, p).empty());
}

TEST_CASE("Achievements menu: STATISTICS' section, the points, how many, the title and the three pinned", "[achievements][menus]") {
    const Catalogue cat = Real();
    rm::Profile p;
    p.achievements.earned["car-kills"] = {4, ""};
    p.achievements.earned["feat-flawless"] = {1, ""};
    p.achievements.pins = {"car-kills", "feat-flawless", "gone"};
    p.achievements.title = "title:feat-flawless";
    const auto tiles = achmenus::ProfileTiles(cat, p, ServerState{});
    REQUIRE(tiles.size() == 5);  // points, count, title, two pins (the unknown one left out)
    for (const auto& t : tiles) CHECK(t.tileSection == "ACHIEVEMENTS");
    CHECK(tiles[0].tileNumber == std::to_string(Points(cat, p)));
    CHECK(tiles[0].tileCaption == "POINTS");
    CHECK(tiles[1].tileNumber == "2");
    CHECK(tiles[2].tileNumber == "GHOST");
    CHECK(tiles[3].key == "ach-pin/car-kills");
    CHECK(tiles[3].tileNumber == "GOLD");
    CHECK(tiles[3].tint == Argb(Metal::Gold));
    CHECK(tiles[3].metal == 3);
    CHECK(tiles[3].cast);
    CHECK(tiles[0].metal == 0);  // the points' tile is no achievement
    CHECK(tiles[4].tileNumber == "GOLD");
    ServerState st;
    st.reached = true;
    st.points = 9001;
    CHECK(achmenus::ProfileTiles(cat, p, st)[0].tileNumber == "9,001");
}
