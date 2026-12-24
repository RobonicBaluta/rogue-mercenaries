// The Smaller Improvements workshop (the user's picks, 2026-12-09, https://claude.ai/artifact/Un2cDRyXf7CSkhNPD4F3K5):
// value rows with arrows (U4), held SELL and ABANDON RUN (U5), the confirm card (U5), the RUN card's MOVE ME and END THIS
// ARENA (S1), the stuck watch's STUCK? card (S2), and an arena ended from the RUN card in the run itself.
#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/hold_press.h"
#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/run_card.h"
#include "../adapters/re5/src/ui_prompts.h"
#include "../adapters/re5/src/value_rows.h"
#include "test_support.h"

using namespace rmre5;
using nlohmann::json;

namespace {

float MidX(const intermissionlayout::Rect& r) { return (r.left + r.right) * 0.5f; }
float MidY(const intermissionlayout::Rect& r) { return (r.top + r.bottom) * 0.5f; }

}  // namespace

TEST_CASE("Value rows go round both ways and their help names every value", "[smaller-improvements]") {
    CHECK(valuerows::Step(0, 1, 3) == 1);
    CHECK(valuerows::Step(2, 1, 3) == 0);   // EXTRA LARGE, right: STANDARD
    CHECK(valuerows::Step(0, -1, 3) == 2);  // STANDARD, left: EXTRA LARGE
    CHECK(valuerows::Step(1, -1, 2) == 0);
    CHECK(valuerows::Step(0, 1, 0) == 0);
    CHECK(valuerows::Choices({"STANDARD", "LARGE", "EXTRA LARGE"}) == "Left and right: STANDARD, LARGE or EXTRA LARGE.");
    CHECK(valuerows::Choices({"ON", "OFF"}) == "Left and right: ON or OFF.");
}

TEST_CASE("A held row is chosen only once its bar is full: a tap, a let-go or a moved cursor never chooses it", "[smaller-improvements]") {
    using holdpress::Step;
    const float sell = holdpress::kSellSeconds;
    CHECK(sell > 0.15f);  // longer than a tap
    CHECK(sell <= 0.5f);  // "very fast so it doesn't annoy anyone"

    holdpress::State s;
    // A tap: pressed, then let go the next frame.
    CHECK(holdpress::Update(s, 2, "gun", sell, true, true, 10.0) == Step::Started);
    CHECK(holdpress::Update(s, 2, "gun", sell, false, false, 10.05) == Step::Dropped);
    CHECK(s.index == -1);

    // Held through: the bar fills, then it is chosen.
    CHECK(holdpress::Update(s, 2, "gun", sell, true, true, 20.0) == Step::Started);
    CHECK(holdpress::Update(s, 2, "gun", sell, false, true, 20.1) == Step::Holding);
    CHECK(holdpress::Progress(s, 2, sell, 20.15) == Catch::Approx(0.5f));
    CHECK(holdpress::Progress(s, 3, sell, 20.15) == 0.0f);  // another row's bar stays empty
    CHECK(holdpress::Update(s, 2, "gun", sell, false, true, 20.0 + sell) == Step::Done);
    CHECK(s.index == -1);

    // The cursor moving, or the row under it replaced, drops it.
    CHECK(holdpress::Update(s, 2, "gun", sell, true, true, 30.0) == Step::Started);
    CHECK(holdpress::Update(s, 3, "other", sell, false, true, 30.1) == Step::Dropped);
    CHECK(holdpress::Update(s, 2, "gun", sell, true, true, 31.0) == Step::Started);
    CHECK(holdpress::Update(s, 2, "sold", sell, false, true, 31.1) == Step::Dropped);

    // An ordinary row (no hold) never starts one.
    CHECK(holdpress::Update(s, 1, "row", 0.0f, true, true, 40.0) == Step::None);
}

TEST_CASE("SELL clicked with the mouse sells at once; A, Enter and Space still hold it, and ABANDON RUN holds for the mouse too",
          "[smaller-improvements]") {
    // The user, 2026-12-23: "When selling on mouse and keyboard you can't sell using mouse anymore, check that."
    using holdpress::Press;
    const float sell = holdpress::kSellSeconds;
    CHECK(holdpress::OnPress(sell, true, true) == Press::ChooseNow);   // SELL, the mouse's click
    CHECK(holdpress::OnPress(sell, true, false) == Press::StartHold);  // SELL, A, Enter or Space: held, as picked (U5)
    CHECK(holdpress::OnPress(2.0f, false, true) == Press::StartHold);  // ABANDON RUN, clicked: still held
    CHECK(holdpress::OnPress(2.0f, false, false) == Press::StartHold);
    CHECK(holdpress::OnPress(0.0f, false, true) == Press::Ordinary);   // an ordinary row, clicked
    CHECK(holdpress::OnPress(0.0f, true, false) == Press::Ordinary);
    // Only the row the pointer was moved onto is aimed at. ORGANIZE: a stored item clicked at the storage list's second row;
    // picked, TAKE and SELL come above the list and SELL lands under the still pointer: a second click there is not aimed.
    std::string aimed;
    aimed = holdpress::Aim(aimed, "stash:1", true);  // moved onto the stored item
    CHECK(aimed == "stash:1");
    aimed = holdpress::Aim(aimed, "stash:1", false);  // still on it: kept
    CHECK(aimed == "stash:1");
    aimed = holdpress::Aim(aimed, "sell", false);  // the rows slid: SELL under a pointer that did not move
    CHECK(aimed.empty());
    aimed = holdpress::Aim(aimed, "sell", false);  // and stays unaimed while the pointer rests
    CHECK(aimed.empty());
    aimed = holdpress::Aim(aimed, "sell", true);  // the mouse moved on SELL: now a click sells
    CHECK(aimed == "sell");
    aimed = holdpress::Aim(aimed, "", true);  // off every row
    CHECK(aimed.empty());
    // Its help as the mouse's player reads it.
    CHECK(holdpress::ClickHelp("Hold to sell it for N500.") == "Click to sell it for N500.");
    CHECK(holdpress::ClickHelp("Hold to sell: your hands take another weapon, then it sells.") ==
          "Click to sell: your hands take another weapon, then it sells.");
    CHECK(holdpress::ClickHelp("This item has no sale value.") == "This item has no sale value.");
}

TEST_CASE("MOVE ME picks the nearest spawn point clear of enemies and far enough to move the player", "[smaller-improvements]") {
    const runcard::Point player{0, 0, 0};
    const std::vector<runcard::Point> points{{100, 0, 0}, {800, 0, 0}, {1500, 0, 0}, {-2000, 0, 0}};
    // No enemies: the nearest one at least 1.5 m away (the first is too close to move them).
    CHECK(runcard::SafePoint(player, points, {}) == 1);
    // An enemy at the second: the next clear one.
    CHECK(runcard::SafePoint(player, points, {{850, 0, 0}}) == 2);
    // Enemies near every point: the point whose nearest enemy is farthest.
    CHECK(runcard::SafePoint(player, points, {{800, 0, 0}, {1500, 0, 0}, {-1700, 0, 0}}) == 3);
    // Nothing far enough from the player: nowhere.
    CHECK(runcard::SafePoint(player, {{50, 0, 0}, {0, 0, 120}}, {}) == -1);
    CHECK(runcard::SafePoint(player, {}, {}) == -1);
}

TEST_CASE("END THIS ARENA opens after a minute with no kill, counted from the start before the first", "[smaller-improvements]") {
    CHECK(runcard::EndArenaWait(100.0, 100.0) == 60);
    CHECK(runcard::EndArenaWait(159.5, 100.0) == 1);
    CHECK(runcard::EndArenaWait(160.0, 100.0) == 0);
    CHECK(runcard::EndArenaWait(500.0, 100.0) == 0);
}

TEST_CASE("The STUCK? card comes after 90 s with nothing happening and goes when anything moves or after 10 s", "[smaller-improvements]") {
    runcard::StuckWatch w;
    w.Reset(0.0);
    runcard::Progress p;
    p.kills = 3;
    p.spawned = 4;
    p.damageDealt = 400.0;
    p.remaining = 4;
    CHECK_FALSE(w.Update(p, 0.0));
    CHECK_FALSE(w.Update(p, 89.0));
    CHECK(w.Update(p, 90.0));
    CHECK(w.why() == runcard::StuckWatch::Why::NoProgress);
    CHECK(w.shownFor(95.0) == Catch::Approx(5.0));
    // A hit on an enemy: it goes, and a fresh 90 s starts.
    p.damageDealt = 350.0;
    CHECK_FALSE(w.Update(p, 96.0));
    CHECK_FALSE(w.Update(p, 180.0));
    CHECK(w.Update(p, 186.0));
    // Its 10 s pass with nothing happening: it goes on its own, and asks again only 90 s later.
    CHECK(w.Update(p, 195.0));
    CHECK_FALSE(w.Update(p, 196.0));
    CHECK_FALSE(w.Update(p, 285.0));
    CHECK(w.Update(p, 286.0));
    // A new enemy or damage taken counts as something happening too.
    w.Reset(300.0);
    CHECK_FALSE(w.Update(p, 300.0));
    p.spawned = 5;
    CHECK_FALSE(w.Update(p, 380.0));
    CHECK_FALSE(w.Update(p, 460.0));  // 80 s since the newcomer
    p.damageTaken = 30.0;
    CHECK_FALSE(w.Update(p, 470.0));
    CHECK_FALSE(w.Update(p, 559.0));
    CHECK(w.Update(p, 560.0));
}

TEST_CASE("No enemies left: the STUCK? card never comes", "[smaller-improvements]") {
    runcard::StuckWatch w;
    w.Reset(0.0);
    runcard::Progress p;
    p.remaining = 0;
    CHECK_FALSE(w.Update(p, 0.0));
    CHECK_FALSE(w.Update(p, 500.0));
}

TEST_CASE("A boss untouched for 2 minutes brings the card even while its adds die; only a boss hit takes it away", "[smaller-improvements]") {
    runcard::StuckWatch w;
    w.Reset(0.0);
    runcard::Progress p;
    p.boss = true;
    p.bossDamage = 9000.0;
    p.remaining = 1;
    CHECK_FALSE(w.Update(p, 0.0));
    for (int t = 10; t < 120; t += 10) {
        ++p.kills;  // the adds keep dying
        CHECK_FALSE(w.Update(p, t));
    }
    ++p.kills;
    CHECK(w.Update(p, 120.0));
    CHECK(w.why() == runcard::StuckWatch::Why::BossUntouched);
    ++p.kills;  // another add: the boss is still untouched
    CHECK(w.Update(p, 122.0));
    p.bossDamage = 8800.0;  // the boss is hit
    CHECK_FALSE(w.Update(p, 123.0));
}

TEST_CASE("A value row shows its value with arrows a click steps, and the menus carry the hold and the value", "[smaller-improvements][menu]") {
    nativemenu::Screen screen;
    screen.header = "MOD SETTINGS";
    nativemenu::Item text;
    text.label = "MENU TEXT";
    text.help = "The text size.";
    text.stepper = true;
    text.value = "LARGE";
    screen.items.push_back(text);
    nativemenu::Item sell;
    sell.label = "SELL";
    sell.hold = holdpress::kSellSeconds;
    sell.clickChooses = true;
    screen.items.push_back(sell);
    screen.items.push_back(nativemenu::Item{"BACK", "", false, 0, ""});
    for (const int size : {0, 1, 2}) {
        int offset = 0;
        const auto view = matchui::MenuView(screen, 0, offset, false, size);
        REQUIRE(view.rows.size() == 3);
        CHECK(view.rows[0].stepper);
        CHECK(view.rows[0].value == "LARGE");
        CHECK(view.rows[1].hold == Catch::Approx(holdpress::kSellSeconds));
        CHECK(view.rows[2].hold == 0.0f);
        CHECK(view.rows[1].clickChooses);  // the mouse's click sells it (the user, 2026-12-23)
        CHECK_FALSE(view.rows[2].clickChooses);
        const auto layout = intermissionlayout::Make(false, size, false);
        const auto row = layout.Row(0, false);
        const auto arrows = intermissionlayout::MakeValueArrows(row, layout.detailSize);
        // The arrows inside the row's right end, left of right, with the value between.
        CHECK(arrows.left.left > row.left);
        CHECK(arrows.right.right <= row.right);
        CHECK(arrows.left.right <= arrows.value.left);
        CHECK(arrows.value.right <= arrows.right.left);
        CHECK(matchui::ValueStepAt(view, MidX(arrows.left), MidY(arrows.left)) == -1);
        CHECK(matchui::ValueStepAt(view, MidX(arrows.right), MidY(arrows.right)) == 1);
        CHECK(matchui::ValueStepAt(view, MidX(arrows.value), MidY(arrows.value)) == 0);
        CHECK(matchui::ValueStepAt(view, row.left + 40.0f, MidY(row)) == 0);  // the label: A as usual
        // SELL's row has no arrows.
        const auto sellRow = layout.Row(1, false);
        CHECK(matchui::ValueStepAt(view, sellRow.right - 30.0f, MidY(sellRow)) == 0);
    }
}

TEST_CASE("The confirm card's two buttons are its two items, going on at the left and keeping at the right", "[smaller-improvements][menu]") {
    nativemenu::Screen screen;
    screen.header = "START A NEW RUN?";
    screen.confirm = true;
    screen.items.push_back(nativemenu::Item{"START NEW RUN", "Your saved run ends.", false, 0, ""});
    screen.items.push_back(nativemenu::Item{"KEEP IT", "Your saved run ends.", false, 0, ""});
    for (const int size : {0, 1, 2}) {
        int offset = 0;
        const auto view = matchui::MenuView(screen, 1, offset, false, size);
        CHECK(view.confirm);
        REQUIRE(view.rows.size() == 2);
        const auto card = intermissionlayout::MakeConfirmCard(intermissionlayout::Make(false, size, false));
        CHECK(card.go.right <= card.keep.left);
        CHECK(card.text.bottom <= card.go.top);
        const auto* go = matchui::MenuRowAt(view, MidX(card.go), MidY(card.go));
        const auto* keep = matchui::MenuRowAt(view, MidX(card.keep), MidY(card.keep));
        REQUIRE(go != nullptr);
        REQUIRE(keep != nullptr);
        CHECK(go->index == 0);
        CHECK(keep->index == 1);
        CHECK(matchui::MenuRowAt(view, MidX(card.text), MidY(card.text)) == nullptr);  // the question is not a button
    }
}

TEST_CASE("Help text wraps to its box: a break inside a sentence goes, a sentence's end and a title keep theirs", "[smaller-improvements][menu]") {
    using intermissionlayout::Reflow;
    // Broken by hand for one MENU TEXT size: the box wraps it now.
    CHECK(Reflow("Press for the MUSIC screen: albums on and off, a taste,\ntheir songs.") ==
          "Press for the MUSIC screen: albums on and off, a taste, their songs.");
    CHECK(Reflow("Choose who you play. Locked characters show\nhow to unlock them.") == "Choose who you play. Locked characters show how to unlock them.");
    CHECK(Reflow("Press to switch between one player and two\n(split screen, a controller each).") ==
          "Press to switch between one player and two (split screen, a controller each).");
    CHECK(Reflow("Today's run can go on: CONTINUE RUN\non the Rogue Mercenaries menu.") ==
          "Today's run can go on: CONTINUE RUN on the Rogue Mercenaries menu.");
    // A sentence's end, a colon, a title line and a paragraph keep their breaks.
    CHECK(Reflow("A new run.\nThe old one is banked.") == "A new run.\nThe old one is banked.");
    CHECK(Reflow("Loadout:\nnone yet") == "Loadout:\nnone yet");
    CHECK(Reflow("CHRIS REDFIELD (BSAA)\nThe build's words.") == "CHRIS REDFIELD (BSAA)\nThe build's words.");
    CHECK(Reflow("One.\n\nand two") == "One.\n\nand two");
    CHECK(Reflow("Ends with a break\n") == "Ends with a break\n");
    CHECK(Reflow("") == "");
}

TEST_CASE("LT, RT, the sticks' clicks and START have their own glyphs, by every name the settings and screens use", "[smaller-improvements][menu]") {
    using prompts::Glyph;
    CHECK(prompts::ButtonGlyph("LT") == Glyph::LT);
    CHECK(prompts::ButtonGlyph("RT") == Glyph::RT);
    CHECK(prompts::ButtonGlyph("L3") == Glyph::L3);
    CHECK(prompts::ButtonGlyph("LS") == Glyph::L3);  // the settings' name for the left stick's click
    CHECK(prompts::ButtonGlyph("R3") == Glyph::R3);
    CHECK(prompts::ButtonGlyph("RS") == Glyph::R3);
    CHECK(prompts::ButtonGlyph("START") == Glyph::Start);
    // The others as before; the confirm's swap only for A and B.
    CHECK(prompts::ButtonGlyph("A", true) == Glyph::B);
    CHECK(prompts::ButtonGlyph("LB") == Glyph::LB);
    CHECK(prompts::ButtonGlyph("VIEW") == Glyph::View);
    CHECK(prompts::ButtonGlyph("DPAD") == Glyph::None);
    // No key on the keyboard for the sticks: no keycap prompt for them. LT's is Z (the SHOP shelf's filter since 2026-12-12,
    // the boards' Enhanced Movement side since 2026-12-24); RT's C (the shelf's other way, the two-player boards' length chip
    // since 2026-12-24, the Online leaderboards workshop).
    for (const char* name : {"L3", "R3"}) CHECK(prompts::KeyCap(name, prompts::Input::Keyboard).empty());
    CHECK(prompts::KeyCap("LT", prompts::Input::Keyboard) == "Z");
    CHECK(prompts::KeyCap("RT", prompts::Input::Keyboard) == "C");
}

TEST_CASE("STATISTICS shows every record as a tile in its section, two sections to a row, and a click picks the tile", "[smaller-improvements][menu]") {
    nativemenu::Screen screen;
    screen.header = "STATISTICS";
    screen.stats = true;
    const auto add = [&](const char* section, const char* key, const char* number) {
        nativemenu::Item item{std::string(key), "help of " + std::string(key), false, 0, ""};
        item.key = key;
        item.tileSection = section;
        item.tileNumber = number;
        item.tileCaption = "CAPTION";
        screen.items.push_back(item);
    };
    add("RUNS", "earned", "4,321");
    add("RUNS", "runs", "3");
    add("RUNS", "best", "8");
    add("KILLS", "kills", "1,234");
    add("KILLS", "ratings", "6");
    add("BOSSES", "bosses", "1");
    add("CHARACTERS", "favourite", "2");
    add("RECORDS", "daily", "58,630");
    add("RECORDS", "style", "12,000");
    add("LAST RUN", "last_run", "OVER");
    for (const int size : {0, 1, 2}) {
        for (int cursor = 0; cursor < static_cast<int>(screen.items.size()); ++cursor) {
            int offset = 0;
            const auto view = matchui::MenuView(screen, cursor, offset, false, size);
            CHECK(view.stats);
            REQUIRE(view.rows.size() == screen.items.size());  // never scrolled: every tile shows
            CHECK(view.rows[static_cast<std::size_t>(cursor)].selected);
            const auto groups = matchui::StatGroups(view);
            REQUIRE(groups.size() == 6);
            CHECK(groups[0].name == "RUNS");
            CHECK(groups[0].rows.size() == 3);
            CHECK(groups[1].rows.size() == 2);
            CHECK(groups[5].name == "LAST RUN");
            CHECK(view.rows[3].tileNumber == "1,234");
            const auto layout = intermissionlayout::Make(false, size, false);
            const auto tiles = intermissionlayout::MakeStatTiles(layout, matchui::StatCounts(groups));
            REQUIRE(tiles.sections.size() == 6);
            // In rows of five tiles at most (since the Achievements that fit workshop, 2026-12-13: RUNS and KILLS; BOSSES,
            // CHARACTERS, RECORDS and LAST RUN), side by side, inside the panel, above the help; the tiles inside their box.
            for (std::size_t s = 0; s < tiles.sections.size(); ++s) {
                const auto& box = tiles.sections[s];
                CHECK(box.box.left >= layout.list.left);
                CHECK(box.box.right <= layout.help.right + 0.01f);
                CHECK(box.box.bottom <= tiles.help.top);
                CHECK(box.title.bottom <= box.tiles.front().top);
                for (std::size_t t = 0; t < box.tiles.size(); ++t) {
                    CHECK(box.tiles[t].left >= box.box.left);
                    CHECK(box.tiles[t].right <= box.box.right);
                    CHECK(box.tiles[t].bottom <= box.box.bottom);
                    CHECK(box.tiles[t].Height() > 30.0f);
                    if (t > 0) CHECK(box.tiles[t - 1].right < box.tiles[t].left);
                }
                if (s == 1 || s >= 3) {
                    CHECK(tiles.sections[s - 1].box.right < box.box.left);
                    CHECK(tiles.sections[s - 1].box.top == box.box.top);
                }
                if (s == 2) CHECK(tiles.sections[0].box.bottom < box.box.top);
            }
            CHECK(tiles.sections[5].box.right == tiles.sections[1].box.right);
            CHECK(tiles.help.bottom <= layout.footer.top);
            // A click on a tile is its row; between the boxes is nothing.
            for (std::size_t s = 0; s < groups.size(); ++s) {
                for (std::size_t t = 0; t < groups[s].rows.size(); ++t) {
                    const auto& r = tiles.sections[s].tiles[t];
                    CHECK(matchui::MenuRowAt(view, MidX(r), MidY(r)) == groups[s].rows[t]);
                }
            }
            const float between = (tiles.sections[0].box.right + tiles.sections[1].box.left) * 0.5f;
            CHECK(matchui::MenuRowAt(view, between, MidY(tiles.sections[0].box)) == nullptr);
        }
    }
    // A lone last section (an odd count) spans the width.
    const auto layout = intermissionlayout::Make(false, 0, false);
    const auto three = intermissionlayout::MakeStatTiles(layout, {3, 2, 1});
    REQUIRE(three.sections.size() == 3);
    CHECK(three.sections[2].box.left == three.sections[0].box.left);
    CHECK(three.sections[2].box.right == three.sections[1].box.right);
}

namespace {

// Two arenas: a plain one, then the Beast.
rm::ContentSources BossSources() {
    rm::ContentSources src = rm::test::EditFixture([](json&, json&, json&, json&, json& economy) {
        economy["ladder"] = {{"enabled", true},
                             {"lengths", {{{"id", "short"}, {"name", "Short"}, {"arenas", 2}, {"easy_boss", 200}, {"hard_boss", 201}}}}};
    });
    src.maps = R"({"schema_version": 1, "maps": [
      {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
      {"id": "dome", "name": "Dome", "stage": 201, "points": [[0, 0, 0]], "boss": {"class": "uEm43", "name": "Giant", "hp": 8000}}]})";
    return src;
}

}  // namespace

TEST_CASE("END THIS ARENA ends it with enemies standing: the kills pay, the clear does not, and it is a C", "[run]") {
    rm::test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.content().economy().supplies.per_arena_clear > 0);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.RemainingEnemies() > 2);
    rm::test::KillN(h.rc, 2, 1.0);
    // Not cleared: the usual end refuses, END THIS ARENA does not.
    CHECK(h.rc.CompleteArena(100.0).status().code == rm::ErrorCode::ArenaNotComplete);
    const std::int64_t before = h.rc.state().supplies.balance();
    const auto r = h.rc.CompleteArena(100.0, rm::ArenaEnd::Cut);
    REQUIRE(r.ok());
    CHECK(r->cut);
    CHECK(r->kills == 2);
    CHECK(r->rating == rm::Rating::C);
    CHECK_FALSE(r->plus);
    CHECK(r->bonus_untouched == 0);  // no damage taken, yet no clear bonus
    CHECK(r->bonus_quick == 0);
    CHECK(h.rc.state().supplies.balance() == before);  // no clear supplies
    CHECK(r->credits_accrued > 0);                     // the two kills' Credits
    CHECK(h.rc.state().phase == rm::Phase::ArenaResults);
    CHECK(h.rc.ContinueToRewards().ok());  // the run goes on as after a clear

    // No kills at all: nothing from the clear either.
    rm::test::Harness none;
    REQUIRE(none.rc.StartRun("alpha", 7).ok());
    REQUIRE(none.rc.BeginArena(0.0).ok());
    const auto nothing = none.rc.CompleteArena(100.0, rm::ArenaEnd::Cut);
    REQUIRE(nothing.ok());
    CHECK(nothing->credits_accrued == 0);
}

TEST_CASE("A boss arena ended from the RUN card leaves the boss not beaten", "[run]") {
    rm::test::Harness h(rm::test::Load(BossSources()));
    h.rc.SetArenaPool({0, 1, 200, 201}, 0);
    REQUIRE(h.rc.StartRun("alpha", 7, "", "short").ok());
    h.rc.SetMapStage(-1);
    rm::test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    const int planned = h.rc.PlannedMapKey();
    const rm::MapDef* map = h.rc.content().FindMapByStage(planned);
    REQUIRE(map != nullptr);
    REQUIRE(map->boss);
    h.rc.SetMapStage(planned);
    REQUIRE(h.rc.BeginArena(100.0).ok());
    const auto r = h.rc.CompleteArena(400.0, rm::ArenaEnd::Cut);
    REQUIRE(r.ok());
    CHECK(r->boss);
    CHECK(r->cut);
    CHECK(h.rc.profile().stats.bosses_beaten.count("boss:" + map->boss->unit_class) == 0);
    CHECK(h.rc.profile().stats.bosses_beaten.empty());
}
