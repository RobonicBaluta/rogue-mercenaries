// ACHIEVEMENTS in the Rogue menus (adapters/re5/src/achievements_menus.h; the user's answers on the Achievements workshop,
// 2026-12-10): the main row's tag, the SHOP-like tiles a tab each (metal tints, dark until earned, NEW and PINNED, ??? for
// a secret), the server's parts (rarity, the event's missions, its points), the looks Y wears and STATISTICS' section.
// The Achievements that fit workshop (2026-12-13, https://claude.ai/artifact/4U4p4AMHJPQt65AgzTQmqG): each tile's card (its
// tiers as a ladder, a character's five as a checklist, what it gives a line each, the foot line), the tiles four across
// inside the cursor's tab (achievements_layout.h), the bust's room only on a tab with busts, STATISTICS' ACHIEVEMENTS row.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../adapters/re5/src/achievements_layout.h"
#include "../adapters/re5/src/achievements_menus.h"
#include "../adapters/re5/src/intermission_view.h"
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

const nativemenu::AchievementCard* CardOf(const achmenus::Built& b, const std::string& key) {
    for (std::size_t i = 0; i < b.items.size(); ++i)
        if (b.items[i].key == key) return &b.cards[i];
    return nullptr;
}

// Every word a card shows (a button's words belong in the footer, not here).
std::string Words(const nativemenu::AchievementCard& c) {
    std::string out = c.name + "|" + c.tier + "|" + c.next + "|" + c.goal + "|" + c.note + "|" + c.count + "|" + c.after + "|" + c.foot +
                      "|" + c.tileLine + "|" + c.tileCount;
    for (const auto& l : c.lines) out += "|" + l.mark + "|" + l.name + "|" + l.sub + "|" + l.credits + "|" + l.gives + "|" + l.count;
    return out;
}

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
    const achmenus::Built built = achmenus::Build(in);
    const auto& items = built.items;
    REQUIRE(built.cards.size() == items.size());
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
    // Its card (the user's pick "a card with the tiers"): the name once, its tier and the next in that tier's metal, the goal,
    // a bar with the count, the five tiers as a ladder (goal, Credits, what each gives, the next lit), the badge's metals in
    // one line, and the foot line with the short date ("10 Dec", the quick pick) and PINNED.
    const auto* kc = CardOf(built, "ach/car-kills");
    REQUIRE(kc);
    CHECK(kc->kind == nativemenu::AchievementCard::Kind::Tiers);
    CHECK(kc->name == "Majini Hunter");
    CHECK(kc->tier == "TIER III OF V");
    CHECK(kc->tierMetal == 2);
    CHECK(kc->next == "NEXT: IV, GOLD");
    CHECK(kc->nextMetal == 3);
    CHECK(kc->goal == "Kill 20,000 enemies.");
    CHECK(kc->count == "6,000 / 20,000");
    CHECK(kc->bar == Catch::Approx(0.3f));
    CHECK(kc->head == "TIERS");
    REQUIRE(kc->lines.size() == 5);
    CHECK(kc->lines[0].mark == "I");
    CHECK(kc->lines[0].name == "100");
    CHECK(kc->lines[0].credits == "+100 CR");
    CHECK(kc->lines[0].gives == "SKULL BADGE");
    CHECK(kc->lines[2].gives == "TITLE EXTERMINATOR");
    CHECK(kc->lines[3].credits == "+1,000 CR");
    CHECK(kc->lines[3].gives.empty());
    CHECK(kc->lines[4].gives == "BANNER THE HORDE");
    for (int t = 0; t < 5; ++t) {
        CHECK(kc->lines[static_cast<std::size_t>(t)].done == (t < 3));
        CHECK(kc->lines[static_cast<std::size_t>(t)].next == (t == 3));
    }
    CHECK(kc->lines[2].metal == 2);
    CHECK(kc->after == "The skull badge takes each tier's metal.");
    CHECK(kc->foot == "EARNED 10 DEC \xC2\xB7 PINNED");
    CHECK(kc->pin == "Unpin");
    CHECK(kc->tileCount == "6,000 / 20,000");
    CHECK(kc->tileBar == Catch::Approx(0.3f));
    // The buttons' words are the footer's (the user: no button words in the text), and the unlocked package's note is the
    // header's, once.
    for (const auto& card : built.cards) {
        const std::string words = Words(card);
        CHECK(words.find("Y wears") == std::string::npos);
        CHECK(words.find("A pins") == std::string::npos);
        CHECK(words.find("A takes") == std::string::npos);
        CHECK(words.find("unlocked package") == std::string::npos);
    }

    const auto* runs = Tile(items, "ach/car-runs");
    REQUIRE(runs);
    CHECK(runs->tint == achmenus::kDark);
    CHECK(runs->metal == 1);  // tier I's bronze, in its words only
    CHECK_FALSE(runs->cast);
    CHECK(runs->pips == std::vector<int>{-1, -1, -2, -3, -4});
    CHECK(runs->level == "TIER I NEXT");
    const auto* rc = CardOf(built, "ach/car-runs");
    REQUIRE(rc);
    CHECK(rc->tier == "NOT EARNED YET");
    CHECK(rc->next == "NEXT: I, BRONZE");
    CHECK(rc->goal == "Complete a run.");
    CHECK(rc->pin.empty());  // not earned: A does nothing
    CHECK(rc->foot.empty());

    // A secret: ??? and its hint until earned; earned, its name, NEW this visit, its title to wear.
    const auto* night = Tile(items, "ach/sec-night");
    REQUIRE(night);
    CHECK(night->label == "???");
    CHECK_FALSE(night->cast);
    CHECK(night->metal == achmenus::MetalRank(cat.Find("sec-night")->metal));
    CHECK(night->pips.empty());
    // The quick pick "secrets show their hint on the row": ??? on its square with the hint under it; nothing it gives shown.
    const auto* nc = CardOf(built, "ach/sec-night");
    REQUIRE(nc);
    CHECK(nc->name == "???");
    CHECK(nc->goal == "A secret. Can't sleep?");
    CHECK(nc->tileLine == "Can't sleep?");
    CHECK(nc->tileLineMetal == 0);
    CHECK(nc->lines.empty());
    const auto* knife = Tile(items, "ach/sec-knife");
    REQUIRE(knife);
    CHECK(knife->label != "???");
    CHECK(knife->badge == "NEW");
    CHECK(knife->tint == Argb(Metal::Gold));
    CHECK(knife->metal == 3);
    CHECK(knife->cast);
    const auto* sharp = CardOf(built, "ach/sec-knife");
    REQUIRE(sharp);
    CHECK(sharp->head == "GIVES");
    REQUIRE(sharp->lines.size() == 2);
    CHECK(sharp->lines[0].mark == "TITLE");
    CHECK(sharp->lines[0].name == "SHARP");
    CHECK(sharp->lines[1].mark == "PLATE");
    CHECK(sharp->lines[1].name == "COLD STEEL");
    CHECK(sharp->tier == "GOLD");
    CHECK(sharp->next == "EARNED");
    CHECK(sharp->wear == "Wear");
    CHECK(sharp->pin == "Pin");
    CHECK(sharp->foot == "EARNED");  // no date kept: earned, no day
    CHECK(sharp->tileLine == "GOLD");
    CHECK(sharp->tileLineMetal == 3);

    // LADDER: the server's, and its words say so.
    const auto* champ = Tile(items, "ach/lad-champ");
    REQUIRE(champ);
    const auto* cc = CardOf(built, "ach/lad-champ");
    REQUIRE(cc);
    CHECK(cc->note.find("when the day or season closes") != std::string::npos);
    CHECK(cc->note.find("Counted each time.") != std::string::npos);
    CHECK(cc->wear.empty());  // the server's looks are worn from the WARDROBE

    // The unlocked package says it earns none once, on the screen's line.
    CHECK(achmenus::OwnerLine(cat, p, ServerState{}, "", true).rfind(achmenus::kUnlockedNote, 0) == 0);
    CHECK(achmenus::OwnerLine(cat, p, ServerState{}, "").find(achmenus::kUnlockedNote) == std::string::npos);
}

TEST_CASE("Achievements menu: a day as the card says it, the share of players, the foot line", "[achievements][menus]") {
    CHECK(achmenus::ShortDate("2026-12-10T12:00:00Z", "2026-12-13T09:00:00Z") == "10 DEC");
    CHECK(achmenus::ShortDate("2026-01-02T12:00:00Z", "2026-12-13T09:00:00Z") == "2 JAN");
    CHECK(achmenus::ShortDate("2025-12-10T12:00:00Z", "2026-12-13T09:00:00Z") == "10 DEC 2025");
    CHECK(achmenus::ShortDate("2026-12-10T12:00:00Z", "") == "10 DEC");
    CHECK(achmenus::ShortDate("", "2026-12-13T09:00:00Z").empty());
    CHECK(achmenus::ShortDate("garbage-in", "").empty());
    const Catalogue cat = Real();
    ServerState st;
    st.reached = true;
    st.players = 250;
    st.rarity["feat-chain"] = 0.31;
    rm::Profile p;
    p.achievements.earned["feat-chain"] = {1, "2026-12-10T12:00:00Z"};
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    in.server = st;
    in.now = "2026-12-13T09:00:00Z";
    const auto built = achmenus::Build(in);
    CHECK(CardOf(built, "ach/feat-chain")->foot == "EARNED 10 DEC \xC2\xB7 31% OF PLAYERS HAVE IT");
    st.rarity["feat-five"] = 0.004;
    in.server = st;
    CHECK(CardOf(achmenus::Build(in), "ach/feat-five")->foot == "0.4% OF PLAYERS HAVE IT");  // not earned: the share alone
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
    const achmenus::Built built = achmenus::Build(in);
    const auto& items = built.items;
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
    // The event's card: its missions as a checklist, each with its bar and count, DONE in green.
    const auto* ec = CardOf(built, "ache/winter-2026");
    REQUIRE(ec);
    CHECK(ec->kind == nativemenu::AchievementCard::Kind::Checklist);
    CHECK(ec->next == "16 DAYS LEFT");
    CHECK(ec->head == "MISSIONS");
    REQUIRE(ec->lines.size() == 6);
    const auto mission = [&](const std::string& name) {
        return std::find_if(ec->lines.begin(), ec->lines.end(), [&](const auto& l) { return l.name == name; });
    };
    REQUIRE(mission("Snowed Under") != ec->lines.end());
    CHECK(mission("Snowed Under")->count == "1,200 / 2,000");
    CHECK(mission("Snowed Under")->bar == Catch::Approx(0.6f));
    CHECK(mission("Naughty List")->done);
    CHECK(mission("Naughty List")->count == "DONE");
    CHECK(ec->tileLine == "1 OF 6 DONE");
    const auto* kc = CardOf(built, "achm/ev-kills");
    REQUIRE(kc);
    CHECK(kc->count == "1,200 / 2,000");
    CHECK(kc->tileBar == Catch::Approx(0.6f));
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
    const achmenus::Built startBuilt = achmenus::Build(in);
    const auto& start = startBuilt.items;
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
    // Their card: the five as a checklist (each its goal without "as Chris Redfield", a bar and the count, what it gives),
    // the master title under them.
    const auto* chc = CardOf(startBuilt, "achc/chris");
    REQUIRE(chc);
    CHECK(chc->kind == nativemenu::AchievementCard::Kind::Checklist);
    CHECK(chc->name == "Chris Redfield");
    CHECK(chc->tier == "0 OF 5");
    CHECK(chc->next == "ALL FIVE: CHRIS MASTER");
    CHECK(chc->head == "MASTERY");
    REQUIRE(chc->lines.size() == 5);
    CHECK(chc->lines[0].name == "Regular");
    CHECK(chc->lines[0].sub == "Complete 3 runs.");
    CHECK(chc->lines[0].gives == "BUST ICON");
    CHECK(chc->lines[0].count == "0 / 3");
    CHECK(chc->lines[1].sub == "Kill 500 enemies.");
    CHECK(chc->lines[1].gives.rfind("PLATE", 0) == 0);
    CHECK(chc->lines[4].gives == "BANNER");
    CHECK(chc->after == "ALL FIVE: THE TITLE CHRIS MASTER");
    CHECK(chc->wear.empty());
    CHECK(chc->pin.empty());
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    const achmenus::Built masteredBuilt = achmenus::Build(in);
    const auto& mastered = masteredBuilt.items;
    CHECK(Tile(mastered, "achc/chris")->level == "5 OF 5");
    CHECK(Tile(mastered, "achc/chris")->detail == "CHRIS MASTER");
    CHECK(Tile(mastered, "achc/chris")->cast);  // all five: cast in gold, every pip lit
    CHECK(Tile(mastered, "achc/chris")->metal == 3);
    for (const int pip : Tile(mastered, "achc/chris")->pips) CHECK(pip > 0);
    CHECK(CardOf(masteredBuilt, "achc/chris")->wear == "Wear");
    CHECK(CardOf(masteredBuilt, "achc/chris")->next == "CHRIS MASTER");
    CHECK(CardOf(masteredBuilt, "achc/chris")->lines[0].done);
    CHECK(CardOf(masteredBuilt, "achc/chris")->lines[0].count == "DONE");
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
    const achmenus::Built withServer = achmenus::Build(in);
    const auto* champ = CardOf(withServer, "ach/lad-champ");
    REQUIRE(champ);
    REQUIRE_FALSE(champ->lines.empty());
    CHECK(champ->lines.front().mark == "TITLE");
    CHECK(champ->lines.front().name == "DAILY CHAMPION");
    CHECK(std::any_of(champ->lines.begin(), champ->lines.end(), [](const auto& l) { return l.mark == "BANNER" && l.name == "TOP PREDATOR"; }));
    CHECK(champ->after == "Its looks are in the WARDROBE.");
    CHECK(champ->next == "EARNED 2 TIMES");
    CHECK(CardOf(withServer, "ach/car-kills")->lines[4].gives == "BANNER THE HORDE");
    CHECK(CardOf(withServer, "ach/car-kills")->next == "EVERY TIER EARNED");

    p.achievements.title = "title:feat-flawless";  // an id of before: today's look
    p.achievements.badge = "badge:car-kills:5";
    CHECK(achmenus::WornTitle(cat, p) == "Ghost");
    CHECK(rm::looks::Worn(cat, p, false).badge == "ach-car-kills-badge-5");
    CHECK(CardOf(achmenus::Build(in), "ach/feat-flawless")->wear == "Take off");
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
    // The title in its own ink (its achievement's metal, as on the player's name).
    const auto worn = achmenus::WornTitleItem(cat, p);
    REQUIRE(worn);
    CHECK(worn->metal == 3);  // Flawless is gold
    CHECK(tiles[2].tint == (0xFF000000u | namelook::TitleInk(3)));
    CHECK(tiles[1].tint == 0u);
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

TEST_CASE("Achievements screen: tiles four across inside the cursor's tab, scrolling, the pointer, the bust's room", "[achievements][menus]") {
    const Catalogue cat = Real();
    rm::Profile p;
    achmenus::Inputs in;
    in.cat = &cat;
    in.profile = &p;
    in.characters = {};
    achmenus::Built built = achmenus::Build(in);
    nativemenu::Screen screen;
    screen.items = built.items;
    screen.achievements = std::make_shared<const std::vector<nativemenu::AchievementCard>>(built.cards);
    // A tab with busts (a made-up one: CHARACTERS' items carry their portrait when the game gives one).
    for (auto& item : screen.items)
        if (item.category == "CHARACTERS") item.portrait = 3;
    const auto first = [&](const std::string& tab) {
        for (std::size_t i = 0; i < screen.items.size(); ++i)
            if (screen.items[i].category == tab) return static_cast<int>(i);
        return -1;
    };
    const int career = first("CAREER"), feats = first("FEATS"), characters = first("CHARACTERS");
    REQUIRE(career == 0);
    REQUIRE(feats == 16);
    for (int size = 0; size <= 2; ++size) {
        INFO("MENU TEXT " << size);
        const auto layout = intermissionlayout::Make(false, size, false, 3, true);
        const auto tab = achlayout::TabOf(screen.items, career + 5);
        CHECK(tab.from == 0);
        CHECK(tab.to == 16);
        const auto s = achlayout::Make(layout, false, tab);
        // Four across, three rows, inside the list's room under the tabs; the card's column at the right.
        CHECK(s.tileW > 120.0f);
        CHECK(s.tileH > 120.0f);
        CHECK(s.grid.top >= layout.tabs.bottom);
        CHECK(s.grid.right <= layout.list.right);
        CHECK(s.side.left > s.grid.right);
        for (int i = 0; i < 12; ++i) {
            const auto r = s.Tile(i, 0);
            CHECK(r.Width() > 0.0f);
            CHECK(r.bottom <= layout.footer.top);
            CHECK(r.right <= s.grid.right + 0.01f);
            CHECK(achlayout::ItemAt(s, 0, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f) == i);
        }
        CHECK(s.Tile(12, 0).Width() == 0.0f);  // the fourth row scrolls
        CHECK(s.Tile(feats, 0).Width() == 0.0f);  // another tab's: not shown
        // The D-pad stays in the tab: right from the last goes nowhere, down from the third row goes to the fourth.
        using intermissionnav::Direction;
        CHECK(achlayout::Step(s, 15, Direction::Right) == 15);
        CHECK(achlayout::Step(s, 0, Direction::Left) == 0);
        CHECK(achlayout::Step(s, 1, Direction::Down) == 5);
        CHECK(achlayout::Step(s, 9, Direction::Down) == 13);
        CHECK(achlayout::Step(s, 13, Direction::Down) == 13);
        CHECK(achlayout::Step(s, 5, Direction::Up) == 1);
        // Scrolling: the cursor's row shows.
        CHECK(achlayout::FirstRow(0, 13, s) == 1);
        CHECK(achlayout::FirstRow(1, 2, s) == 0);
        CHECK(achlayout::FirstRow(1, 6, s) == 1);
        // FEATS: its own rows from its first item.
        const auto fs = achlayout::Make(layout, false, achlayout::TabOf(screen.items, feats + 4));
        CHECK(fs.tab.from == feats);
        CHECK(fs.Tile(feats + 4, 0).top == s.Tile(4, 0).top);
        CHECK(achlayout::Step(fs, feats, Direction::Left) == feats);  // never into CAREER
        // The view: every item a row, its first row shown, the pointer on a tile is that item.
        int offset = 0;
        auto view = matchui::MenuView(screen, career + 13, offset, false, size);
        CHECK(offset == 1);
        CHECK(view.rows.size() == screen.items.size());
        const auto r13 = s.Tile(13, 1);
        const matchui::ViewRow* hit = matchui::MenuRowAt(view, (r13.left + r13.right) * 0.5f, (r13.top + r13.bottom) * 0.5f);
        REQUIRE(hit);
        CHECK(hit->index == 13);
        // No bust's room on CAREER (it paged the help after seven lines); on the tab with busts, there is.
        CHECK_FALSE(view.portraitSlot);
        offset = 0;
        CHECK(matchui::MenuView(screen, characters, offset, false, size).portraitSlot);
    }
}

TEST_CASE("STATISTICS: ACHIEVEMENTS a row of its own, the three one-number sections sharing one", "[achievements][menus]") {
    for (int size = 0; size <= 2; ++size) {
        const auto layout = intermissionlayout::Make(false, size, false);
        // RUNS 3, KILLS 2, BOSSES 1, CHARACTERS 1, RECORDS 1, ACHIEVEMENTS 6 (points, count, title, three pins).
        const auto tiles = intermissionlayout::MakeStatTiles(layout, {3, 2, 1, 1, 1, 6}, {false, false, false, false, false, true});
        REQUIRE(tiles.sections.size() == 6);
        const auto& sec = tiles.sections;
        CHECK(sec[0].box.top == sec[1].box.top);
        CHECK(sec[2].box.top == sec[3].box.top);
        CHECK(sec[3].box.top == sec[4].box.top);
        CHECK(sec[2].box.top > sec[0].box.bottom);
        CHECK(sec[5].box.top > sec[2].box.bottom);
        CHECK(sec[5].box.left == sec[0].box.left);
        CHECK(sec[5].box.right == sec[1].box.right);
        CHECK(sec[4].box.right == sec[1].box.right);
        CHECK(sec[5].box.bottom <= tiles.help.top);
        // Six tiles across the whole row: each wider than the half row's were (about 80).
        REQUIRE(sec[5].tiles.size() == 6);
        for (const auto& t : sec[5].tiles) CHECK(t.Width() > 140.0f);
    }
    // A lone section left over spans its row.
    const auto layout = intermissionlayout::Make(false, 0, false);
    const auto three = intermissionlayout::MakeStatTiles(layout, {3, 2, 1});
    CHECK(three.sections[2].box.left == three.sections[0].box.left);
    CHECK(three.sections[2].box.right == three.sections[1].box.right);
}

TEST_CASE("STATISTICS with LAST RUN: still three rows, the numbers as tall as without it", "[achievements][menus]") {
    // The second read (2026-12-13): six sections went in pairs, so with ACHIEVEMENTS four rows and the numbers 15 px at MENU TEXT 2.
    // RUNS 3, KILLS 2, BOSSES 1, CHARACTERS 1, RECORDS 2, LAST RUN 1, ACHIEVEMENTS 6.
    const std::vector<bool> wide{false, false, false, false, false, false, true};
    for (int size = 0; size <= 2; ++size) {
        const auto layout = intermissionlayout::Make(false, size, false);
        const auto with = intermissionlayout::MakeStatTiles(layout, {3, 2, 1, 1, 2, 1, 6}, wide);
        const auto without = intermissionlayout::MakeStatTiles(layout, {3, 2, 1, 1, 2, 6}, {false, false, false, false, false, true});
        REQUIRE(with.sections.size() == 7);
        const auto& sec = with.sections;
        CHECK(sec[0].box.top == sec[1].box.top);
        for (int i = 3; i <= 5; ++i) CHECK(sec[i].box.top == sec[2].box.top);
        CHECK(sec[2].box.top > sec[0].box.bottom);
        CHECK(sec[6].box.top > sec[2].box.bottom);
        CHECK(sec[6].box.bottom <= with.help.top);
        // The same height as without LAST RUN; a row's tiles alike (each section as wide as its tiles).
        CHECK(sec[0].tiles[0].Height() == Catch::Approx(without.sections[0].tiles[0].Height()));
        CHECK(sec[0].tiles[0].Width() == Catch::Approx(sec[1].tiles[0].Width()).margin(5.0f));
        CHECK(sec[2].tiles[0].Width() == Catch::Approx(sec[4].tiles[0].Width()).margin(12.0f));
        // Side by side without overlap, the last one to the panel's right.
        for (int i = 2; i < 5; ++i) CHECK(sec[static_cast<std::size_t>(i)].box.right < sec[static_cast<std::size_t>(i + 1)].box.left);
        CHECK(sec[5].box.right == sec[1].box.right);
        // At MENU TEXT 2 a number keeps 40 px or more (caption and pads out of the tile).
        if (size == 2) CHECK(sec[0].tiles[0].Height() - layout.detailSize * 0.8f - 14.0f > 40.0f);
    }
}
