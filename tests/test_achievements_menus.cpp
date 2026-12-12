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
    CHECK(knife->help.find("Gives the title SHARP and the plate COLD STEEL.") != std::string::npos);
    CHECK(knife->help.find("Y wears its looks.") != std::string::npos);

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
    CHECK(achmenus::TileOfKey("achc/chris") == "mas-chris");
    CHECK(rm::looks::TileLooks(cat, p, "mas-chris", false).empty());
    CHECK(chris->help.find("Distance: their banner.") != std::string::npos);
    CHECK(chris->help.find(" Y wears") == std::string::npos);
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    const auto mastered = achmenus::Items(in);
    CHECK(Tile(mastered, "achc/chris")->level == "5 OF 5");
    CHECK(Tile(mastered, "achc/chris")->detail == "CHRIS MASTER");
    CHECK(Tile(mastered, "achc/chris")->cast);  // all five: cast in gold, every pip lit
    CHECK(Tile(mastered, "achc/chris")->metal == 3);
    for (const int pip : Tile(mastered, "achc/chris")->pips) CHECK(pip > 0);
    CHECK(Tile(mastered, "achc/chris")->help.find("Y wears its looks.") != std::string::npos);
    CHECK(rm::looks::TileLooks(cat, p, "mas-chris", false).size() == 4);  // one a slot

    // Y's tile: an achievement's id or a character's; the server's tiles name their season items, worn from the WARDROBE.
    p.achievements.earned["car-kills"] = {5, ""};
    p.achievements.earned["feat-flawless"] = {1, ""};
    p.achievements.earned["feat-chain"] = {1, ""};
    p.achievements.earned["lad-champ"] = {1, "", 2};
    CHECK(achmenus::TileOfKey("ach/car-kills") == "car-kills");
    CHECK(achmenus::TileOfKey("achm/ev-kills").empty());
    CHECK(rm::looks::TileLooks(cat, p, "feat-sidearm", false).empty());  // not earned
    std::string seasonError;
    const auto season = rm::season::LoadCatalogue([] {
        std::ifstream f(rm::test::ConfigDir() / "season.json", std::ios::binary);
        std::ostringstream t;
        t << f.rdbuf();
        return t.str();
    }(), &seasonError);
    INFO(seasonError);
    REQUIRE(season);
    in.season = &*season;
    const auto withServer = achmenus::Items(in);
    CHECK(Tile(withServer, "ach/lad-champ")->help.find("Gives the title DAILY CHAMPION") != std::string::npos);
    CHECK(Tile(withServer, "ach/lad-champ")->help.find("the banner TOP PREDATOR.") != std::string::npos);
    CHECK(Tile(withServer, "ach/lad-champ")->help.find("Its looks are in the WARDROBE.") != std::string::npos);
    CHECK(Tile(withServer, "ach/car-kills")->help.find("the banner THE HORDE at V.") != std::string::npos);

    p.achievements.title = "title:feat-flawless";  // an id of before: today's look
    p.achievements.badge = "badge:car-kills:5";
    CHECK(achmenus::WornTitle(cat, p) == "Ghost");
    CHECK(rm::looks::Worn(cat, p, false).badge == "ach-car-kills-badge-5");
    CHECK(Tile(achmenus::Items(in), "ach/feat-flawless")->help.find("Y takes its look off.") != std::string::npos);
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

TEST_CASE("Achievements menu: a mod character's tiles show its own picture, not the costume it wears", "[achievements][menus]") {
    // MrPatriot's report (2026-12-11): "HUNK has Chris' portrait". HUNK wears Chris's STARS costume (slot 2); the CHARACTERS
    // and UNLOCKS tiles took that slot instead of the picture the game side gives (his mod's, as the CHARACTERS screen shows).
    const Catalogue cat = Real();
    rm::Profile p;
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    rm::CharacterAvailability hunk;
    hunk.id = "hunk";
    hunk.name = "HUNK";
    hunk.gate = rm::CharacterGate::Locked;
    hunk.unlock_text = "Clear a run";
    hunk.costume_index = 2;
    hunk.skins = {{"hunk_re2r", "RE2R", 2, rm::CharacterGate::Locked, "", {}},
                  {"hunk_death", "Mr. Death", 14, rm::CharacterGate::Locked, "Clear a run as HUNK", {}}};
    in.characters = {hunk};
    // Without the game's pictures: the costume slots, as before.
    const auto plain = achmenus::Items(in);
    REQUIRE(Tile(plain, "achc/hunk"));
    CHECK(Tile(plain, "achc/hunk")->portrait == 2);
    REQUIRE(Tile(plain, "achu/hunk_death"));
    CHECK(Tile(plain, "achu/hunk_death")->portrait == 14);
    // With them: each tile asks for its own (the character's with no outfit, an outfit's with its id).
    std::vector<std::string> asked;
    in.portrait = [&](const std::string& character, const std::string& skin) {
        asked.push_back(character + "/" + skin);
        return skin == "hunk_death" ? 41 : character == "hunk" ? 40 : -1;
    };
    const auto pictured = achmenus::Items(in);
    CHECK(Tile(pictured, "achc/hunk")->portrait == 40);
    REQUIRE(Tile(pictured, "achu/hunk"));
    CHECK(Tile(pictured, "achu/hunk")->portrait == 40);
    CHECK(Tile(pictured, "achu/hunk_death")->portrait == 41);
    CHECK(std::count(asked.begin(), asked.end(), "hunk/hunk_death") == 1);
    // A character the screen has no availability for: no bust, the function never asked.
    REQUIRE(Tile(pictured, "achc/chris"));
    CHECK(Tile(pictured, "achc/chris")->portrait == -1);
    CHECK(std::count(asked.begin(), asked.end(), "chris/") == 0);
}

TEST_CASE("Achievements menu: the outfit whose picture a character's bust shows", "[achievements][menus]") {
    using rm::CharacterGate;
    const auto skin = [](const char* id, std::int64_t costume, CharacterGate gate) {
        rm::SkinAvailability s;
        s.id = id;
        s.costume_index = costume;
        s.gate = gate;
        return s;
    };
    // Every mod outfit has a picture (configs\portraits); the game's own outfits have none.
    const rmre5::achmenus::SkinTest pictured = [](const std::string& id) {
        return id.rfind("hunk_", 0) == 0 || id == "chris_re6" || id == "jill_classic";
    };
    const rmre5::achmenus::SkinTest none = [](const std::string&) { return false; };
    const rmre5::achmenus::SkinTest all = [](const std::string&) { return true; };

    rm::CharacterAvailability hunk;
    hunk.id = "hunk";
    hunk.costume_index = 2;  // Chris S.T.A.R.S.'s slot
    hunk.skins = {skin("hunk_re2r", 2, CharacterGate::Selectable), skin("hunk_death", 14, CharacterGate::Locked)};
    // Installed and open: his first open outfit's picture, chosen or not.
    CHECK(achmenus::LookSkin(hunk, "", all, pictured) == "hunk_re2r");
    // The selected HUNK in Mr. Death once it is open.
    hunk.skins[1].gate = CharacterGate::Selectable;
    CHECK(achmenus::LookSkin(hunk, "hunk_death", all, pictured) == "hunk_death");
    // A chosen outfit that is not open is not worn.
    hunk.skins[1].gate = CharacterGate::Locked;
    CHECK(achmenus::LookSkin(hunk, "hunk_death", all, pictured) == "hunk_re2r");
    // His mod not installed (MrPatriot's report): still his own picture, not slot 2's Chris.
    hunk.skins[0].gate = CharacterGate::NotInstalled;
    hunk.skins[1].gate = CharacterGate::NotInstalled;
    CHECK(achmenus::LookSkin(hunk, "", none, pictured) == "hunk_re2r");

    rm::CharacterAvailability chris;
    chris.id = "chris";
    chris.costume_index = 0;
    chris.skins = {skin("chris_bsaa", 0, CharacterGate::Selectable), skin("chris_re6", 2, CharacterGate::Selectable)};
    // Chris in his own outfit: no picture, his costume's bust.
    CHECK(achmenus::LookSkin(chris, "", all, pictured).empty());
    // The selected Chris in the RE6 mod outfit: that outfit's picture.
    CHECK(achmenus::LookSkin(chris, "chris_re6", all, pictured) == "chris_re6");

    rm::CharacterAvailability jill;
    jill.id = "jill";
    jill.costume_index = 7;
    jill.skins = {skin("jill_bsaa", 6, CharacterGate::Locked), skin("jill_classic", 6, CharacterGate::Locked)};
    // Locked with Classic Jill's mod found: that picture, as the CHARACTERS screen shows a locked one.
    CHECK(achmenus::LookSkin(jill, "", all, pictured) == "jill_classic");
    // Locked without it: her first outfit, which has no picture: her costume's bust, not Classic Jill's.
    CHECK(achmenus::LookSkin(jill, "", none, pictured).empty());
    // No outfits, or no picture test: the costume's bust.
    CHECK(achmenus::LookSkin(rm::CharacterAvailability{}, "", all, pictured).empty());
    CHECK(achmenus::LookSkin(hunk, "", all, nullptr).empty());
}
