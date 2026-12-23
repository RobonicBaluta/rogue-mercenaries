// MOD SETTINGS in tabs (settings_tabs.h, 2026-12-20; the user: "make different tabs for settings, they are starting to be
// many options"): where each row is, one tab shown at a time, the pointer on its rows and on the tabs' names.
#include <catch_amalgamated.hpp>

#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/season_menus.h"
#include "../adapters/re5/src/settings_tabs.h"
#include "rm/key_binds.h"

using namespace rmre5;
namespace st = rmre5::settingstabs;

namespace {

nativemenu::Item Row(const char* key, bool value = true) {
    nativemenu::Item item{std::string("ROW ") + key, std::string("Help of ") + key, false, 0, ""};
    item.key = key;
    if (value) {
        item.value = "ON";
        item.stepper = true;
    }
    return item;
}

// Every row there can be, in an order of their own.
nativemenu::Screen Everything() {
    nativemenu::Screen screen;
    for (const st::Place& p : st::kPlaces) screen.items.insert(screen.items.begin(), Row(p.key));
    st::Arrange(screen);
    return screen;
}

std::vector<std::string> Keys(const matchui::View& view) {
    std::vector<std::string> keys;
    for (const auto& row : view.rows) keys.push_back(row.key);
    return keys;
}

}  // namespace

TEST_CASE("MOD SETTINGS: HUD and its size open the screen, every row has one tab, each tab's rows are together", "[settings-tabs][menu]") {
    const nativemenu::Screen screen = Everything();
    REQUIRE(screen.oneTab);
    REQUIRE(screen.items.size() == std::size(st::kPlaces));
    CHECK(screen.items[0].key == st::kHud);  // the user: "an option in mod settings to use either our HUD or the game one"
    CHECK(screen.items[1].key == st::kHudSize);
    std::vector<std::string> tabs;
    std::set<std::string> keys;
    for (const auto& item : screen.items) {
        CHECK_FALSE(item.category.empty());
        CHECK(keys.insert(item.key).second);
        if (tabs.empty() || tabs.back() != item.category) tabs.push_back(item.category);
    }
    CHECK(tabs == std::vector<std::string>{"HUD", "GAME", "KEYS", "SOUND", "ONLINE", "MODS", "HELP"});  // KEYS after GAME (the Sound and keys workshop)
    // Every key's row is on KEYS (a bind without a place would fall to HELP: the drone view's five, 2026-12-23).
    for (int i = 0; i < rm::keybinds::kBindCount; ++i) {
        const std::string key = std::string(st::kKeyPrefix) + std::string(rm::keybinds::Id(static_cast<rm::keybinds::Bind>(i)));
        CAPTURE(key);
        const int at = st::PlaceOf(key);
        REQUIRE(at < static_cast<int>(std::size(st::kPlaces)));
        CHECK(std::string(st::kPlaces[at].tab) == st::kKeysTab);
    }
    // The season's rows keep the keys the Season Shop gives them.
    CHECK(seasonmenus::TagRow(nullptr, "").key == st::kSeasonTag);
    CHECK(seasonmenus::SteamLinkRow(nullptr).key == st::kSteamLink);
    // Rows that aren't there: the rest stay in order, and a tab with none has no name.
    nativemenu::Screen few;
    for (const char* key : {st::kReport, st::kMusic, st::kHud, st::kSniper}) few.items.push_back(Row(key));
    few.items.push_back(Row("another mod's"));
    st::Arrange(few);
    int offset = 0;
    const auto view = matchui::MenuView(few, 0, offset, false, 0);
    CHECK(view.categories == std::vector<std::string>{"HUD", "GAME", "SOUND", "HELP"});
    CHECK(few.items.back().key == "another mod's");
    CHECK(few.items.back().category == st::kHelpTab);
}

TEST_CASE("MOD SETTINGS: only the cursor's tab shows, LB and RB go round them, the pointer finds its rows and the names", "[settings-tabs][menu]") {
    const nativemenu::Screen screen = Everything();
    for (int size = 0; size <= 2; ++size) {
        INFO("MENU TEXT " << size);
        const auto layout = intermissionlayout::Make(false, size, false, 3, true);
        int cursor = 0, offset = 0, opened = 0;
        do {
            const std::string tab = screen.items[static_cast<std::size_t>(cursor)].category;
            INFO(tab);
            const auto span = intermissionnav::ListSpan(screen, cursor);
            CHECK(span.from == cursor);  // a tab opens on its first row
            const auto view = matchui::MenuView(screen, cursor, offset, false, size);
            CHECK(view.firstListed == span.from);
            CHECK(view.listFrom == span.from);
            CHECK(view.listTo == span.to);
            REQUIRE(static_cast<int>(view.rows.size()) == std::min(span.to - span.from, layout.listRows));
            for (const auto& row : view.rows) {
                CHECK(row.category == tab);
                const auto box = layout.Row(row.index - view.firstListed, false);
                const float y = (box.top + box.bottom) * 0.5f;
                CHECK(matchui::MenuHit(view, screen, box.left + 60.0f, y) == row.index);
                const auto arrows = intermissionlayout::MakeValueArrows(box, layout.detailSize);
                CHECK(matchui::ValueStepAt(view, (arrows.left.left + arrows.left.right) * 0.5f, y) == -1);
                CHECK(matchui::ValueStepAt(view, (arrows.right.left + arrows.right.right) * 0.5f, y) == 1);
            }
            // Under the tab's last row: nothing, though the list goes on in the next tab.
            if (static_cast<int>(view.rows.size()) < layout.listRows) {
                const auto under = layout.Row(static_cast<int>(view.rows.size()), false);
                CHECK(matchui::MenuHit(view, screen, under.left + 60.0f, (under.top + under.bottom) * 0.5f) == -1);
            }
            // Each tab's name opens it on its first row.
            const auto chips = intermissionlayout::MakeTabChips(layout, static_cast<int>(view.categories.size()));
            REQUIRE(chips.size() == view.categories.size());
            for (std::size_t i = 0; i < chips.size(); ++i) {
                const int at = matchui::TabChipAt(view, (chips[i].left + chips[i].right) * 0.5f, (chips[i].top + chips[i].bottom) * 0.5f);
                CHECK(at == static_cast<int>(i));
                const int first = intermissionnav::CategoryFirst(screen, at);
                REQUIRE(first >= 0);
                CHECK(screen.items[static_cast<std::size_t>(first)].category == view.categories[i]);
                CHECK(intermissionnav::ListSpan(screen, first).from == first);
                CHECK(chips[i].left >= layout.tabs.left + layout.tabs.Height() * 0.78f);  // clear of LB's picture, and RB's
                CHECK(chips[i].right <= layout.tabs.right - layout.tabs.Height() * 0.78f);
                CHECK(chips[i].Width() >= 60.0f);
            }
            CHECK(matchui::TabChipAt(view, layout.list.left + 5.0f, layout.list.top + 5.0f) == -1);
            const int next = intermissionnav::CategoryJump(screen, cursor, true);
            CHECK(intermissionnav::CategoryJump(screen, next, false) == cursor);
            cursor = next;
            ++opened;
        } while (cursor != 0 && opened < 20);
        CHECK(opened == 7);  // HUD, GAME, KEYS, SOUND, ONLINE, MODS, HELP
    }
    CHECK(intermissionnav::CategoryFirst(screen, 7) == -1);
    CHECK(intermissionnav::CategoryFirst(screen, -1) == -1);
}

TEST_CASE("MOD SETTINGS: a press is for the row that shows, though another mod's line came or went since", "[settings-tabs][menu]") {
    const auto keys = [](std::initializer_list<const char*> rows) {
        nativemenu::Screen screen;
        for (const char* key : rows) screen.items.push_back(Row(key));
        st::Arrange(screen);
        return st::KeysOf(screen);
    };
    const auto without = keys({st::kHud, st::kMusic, st::kReport});
    const auto with = keys({st::kHud, st::kMusic, st::kBingo, st::kReport});
    REQUIRE(without == std::vector<std::string>{st::kHud, st::kMusic, st::kReport});
    REQUIRE(with == std::vector<std::string>{st::kHud, st::kMusic, st::kBingo, st::kReport});
    CHECK(st::RowNow(without, without, 2) == 2);
    CHECK(st::RowNow(without, with, 2) == 3);  // Project Bingo put in with the screen open: A on the report is still the report
    CHECK(st::RowNow(with, without, 3) == 2);
    CHECK(st::RowNow(with, without, 2) == -1);  // its own line, gone
    CHECK(st::RowNow(with, without, 0) == 0);
    CHECK(st::RowNow({}, with, 2) == 2);     // nothing drawn yet
    CHECK(st::RowNow(with, with, -1) == -1);  // B
}

TEST_CASE("MOD SETTINGS: a tab longer than the list scrolls within itself", "[settings-tabs][menu]") {
    nativemenu::Screen screen;
    screen.oneTab = true;
    const auto layout = intermissionlayout::Make(false, 2, false, 3, true);
    const int rows = layout.listRows + 3;
    for (int i = 0; i < rows * 3; ++i) {
        screen.items.push_back(Row(std::to_string(i).c_str()));
        screen.items.back().category = i < rows ? "A" : i < rows * 2 ? "B" : "C";
    }
    int offset = 0;
    for (int cursor = rows; cursor < rows * 2; ++cursor) {
        const auto view = matchui::MenuView(screen, cursor, offset, false, 2);
        CHECK(static_cast<int>(view.rows.size()) == layout.listRows);
        CHECK(view.firstListed >= rows);
        CHECK(view.firstListed + layout.listRows <= rows * 2);
        CHECK(view.rows[static_cast<std::size_t>(cursor - view.firstListed)].selected);
    }
    // A screen with tabs that shows them all (LEADERBOARDS before its board, the run's shop): as before.
    screen.oneTab = false;
    CHECK(intermissionnav::ListSpan(screen, rows).to == rows * 3);
    const auto view = matchui::MenuView(screen, rows, offset = 0, false, 2);
    CHECK(Keys(view).size() == static_cast<std::size_t>(layout.listRows));
    CHECK(matchui::TabChipAt(view, layout.tabs.left + 90.0f, layout.tabs.top + 10.0f) == -1);
}
