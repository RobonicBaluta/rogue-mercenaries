// DAILY RUN's screen as three rows with a card each (the Daily Run Menu workshop, 2026-12-23; adapters/re5/src/daily_menu.h).
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/daily_menu.h"

using namespace rmre5;
using dailymenu::Day;
using dailymenu::ForTwo;
using dailymenu::Input;

namespace {

Day MakeDay(std::string label, std::string full, std::int64_t score, std::string points, std::string shortWho) {
    Day d;
    d.label = std::move(label);
    d.full = std::move(full);
    d.score = score;
    d.points = std::move(points);
    d.shortWho = std::move(shortWho);
    d.who = d.shortWho + " (full name)";
    d.reach = "4 of 4 arenas";
    return d;
}

Input Open() {
    Input in;
    in.date = "22 DEC 2026";
    in.who = "Sheva Alomar, Tribal";
    in.length = "LONG, 8 ARENAS";
    in.perks = {{"STYLE", "IRON GRIP"}, {"SUPPLY", "QUARTERMASTER"}, {"SUPPORT", "PREDATOR"}};
    in.clock = "ENDS IN 8H 54M";
    in.left = "8H 54M";
    in.tomorrow = dailymenu::Tomorrow{"Chris Redfield, Safari", "SHORT, 4 ARENAS", 3};
    ForTwo two;
    two.today = true;
    two.host = "Sheva Alomar, Tribal";
    two.partner = "Josh Stone";
    in.two = two;
    in.days = {MakeDay("21 DEC", "21 DEC 2026", 31880, "31,880", "JILL"), MakeDay("20 DEC", "20 DEC 2026", 22410, "22,410", "CHRIS"),
               MakeDay("19 DEC", "19 DEC 2026", 54060, "54,060", "SHEVA"), MakeDay("18 DEC", "18 DEC 2026", 18900, "18,900", "LEON"),
               MakeDay("17 DEC", "17 DEC 2026", 72940, "72,940", "CHRIS"), MakeDay("16 DEC", "16 DEC 2026", 40120, "40,120", "REBECCA")};
    in.best = in.days[4];
    in.boards = true;
    return in;
}

Input Played() {
    Input in = Open();
    in.open = false;
    in.attempts = 1;
    in.clock = "NEXT IN 8H 54M";
    Day today = MakeDay("TODAY", "22 DEC 2026", 48250, "48,250", "SHEVA");
    today.reach = "6 of 8 arenas";
    in.played = today;
    in.place = "14TH OF 230";
    return in;
}

std::vector<std::string> Labels(const nativemenu::Screen& s) {
    std::vector<std::string> out;
    for (const auto& item : s.items) out.push_back(item.label);
    return out;
}

const nativemenu::StatRow* RowOf(const nativemenu::Item& item, const std::string& label) {
    for (const auto& sec : item.sections) {
        for (const auto& r : sec.rows) {
            if (r.label == label) return &r;
        }
    }
    return nullptr;
}

bool HasSection(const nativemenu::Item& item, const std::string& title) {
    for (const auto& sec : item.sections) {
        if (sec.title == title) return true;
    }
    return false;
}

}  // namespace

TEST_CASE("DAILY RUN is three rows and BACK, each row with its card", "[daily-menu]") {
    const auto s = dailymenu::Build(Open());
    CHECK(s.header == "DAILY RUN   22 DEC 2026");
    CHECK(Labels(s) == std::vector<std::string>{"PLAY TODAY'S RUN", "FOR TWO", "YOUR DAYS", "BACK"});
    CHECK(s.items.front().key == "daily:play");  // PLAY first and BACK last: the screen's presses go by those two
    CHECK(s.items.back().label == "BACK");
    CHECK(s.yWord == "Today's board");
    // PLAY's card: who, the length, the day's perk in each slot, the one try; the countdown on the row.
    const auto& play = s.items[0];
    CHECK(play.detail == "ENDS IN 8H 54M");
    CHECK(play.badge.empty());
    REQUIRE(RowOf(play, "WHO") != nullptr);
    CHECK(RowOf(play, "WHO")->now == "SHEVA ALOMAR, TRIBAL");
    CHECK(RowOf(play, "LENGTH")->now == "LONG, 8 ARENAS");
    CHECK(RowOf(play, "STYLE")->now == "IRON GRIP");
    CHECK(RowOf(play, "SUPPLY")->now == "QUARTERMASTER");
    CHECK(RowOf(play, "SUPPORT")->now == "PREDATOR");
    CHECK(RowOf(play, "TRIES")->now == "ONE: IT COUNTS ONCE IT STARTS");
    CHECK_FALSE(HasSection(play, "TOMORROW"));  // tomorrow's peek waits until today's is played
    CHECK(play.help.find("One try a day") != std::string::npos);  // the game's own menu still reads the help
    CHECK(play.help.find("Perks: IRON GRIP, QUARTERMASTER, PREDATOR.") != std::string::npos);
}

TEST_CASE("Once played, the first row is TODAY and its score, with the board's place and tomorrow in its card", "[daily-menu]") {
    Input in = Played();
    in.newBest = true;
    const auto s = dailymenu::Build(in);
    CHECK(Labels(s) == std::vector<std::string>{"TODAY", "FOR TWO", "YOUR DAYS", "BACK"});
    const auto& today = s.items[0];
    CHECK(today.detail == "48,250");
    CHECK_FALSE(today.locked);  // a score, not a greyed row (A on it is refused, as before)
    CHECK(today.badge == "NEW BEST");
    CHECK(RowOf(today, "SCORE")->now == "48,250");
    CHECK(RowOf(today, "SCORE")->nowArgb == dailymenu::kGold);
    CHECK(RowOf(today, "REACHED")->now == "6 OF 8 ARENAS");
    CHECK(RowOf(today, "ON TODAY'S BOARD")->now == "14TH OF 230");
    REQUIRE(HasSection(today, "TOMORROW"));
    CHECK(RowOf(today, "COMES IN")->now == "8H 54M");
    CHECK(today.sections.back().rows.front().now == "CHRIS REDFIELD, SAFARI");
    CHECK(RowOf(today, "NEXT DAILY") == nullptr);  // the countdown once, in TOMORROW
    CHECK(today.help.find("Tomorrow: Chris Redfield, Safari") != std::string::npos);  // the game's own menu
    // Six lines at most: the card fits above the bust at MENU TEXT's biggest size.
    std::size_t lines = 0;
    for (const auto& sec : today.sections) lines += sec.rows.size();
    CHECK(lines <= 6);
    // No tomorrow to show: the countdown is NEXT DAILY.
    Input alone = in;
    alone.tomorrow.reset();
    const auto bare = dailymenu::Build(alone);
    REQUIRE(RowOf(bare.items[0], "NEXT DAILY") != nullptr);
    CHECK(RowOf(bare.items[0], "NEXT DAILY")->now == "IN 8H 54M");
    CHECK_FALSE(HasSection(bare.items[0], "TOMORROW"));
    // No NEW BEST unless today's set it; no board line while the boards are off.
    in.newBest = false;
    in.place.clear();
    const auto plain = dailymenu::Build(in);
    CHECK(plain.items[0].badge.empty());
    CHECK(RowOf(plain.items[0], "ON TODAY'S BOARD") == nullptr);
}

TEST_CASE("A daily started and not finished says so, and how it goes on", "[daily-menu]") {
    Input in = Played();
    in.played.reset();
    in.resumable = true;
    const auto s = dailymenu::Build(in);
    const auto& today = s.items[0];
    CHECK(today.label == "TODAY");
    CHECK(today.detail == "UNDER WAY");
    CHECK(today.help.find("CONTINUE RUN") != std::string::npos);
    bool said = false;
    for (const auto& sec : today.sections) said = said || sec.text.find("CONTINUE RUN goes on with it") != std::string::npos;
    CHECK(said);
    CHECK(HasSection(today, "TOMORROW"));
}

TEST_CASE("FOR TWO: one row, today's pair, your try and your best for two", "[daily-menu]") {
    Input in = Open();
    in.two->best = MakeDay("19 DEC", "19 DEC 2026", 61300, "61,300", "JILL");
    auto s = dailymenu::Build(in);
    const auto& two = s.items[1];
    CHECK(two.label == "FOR TWO");
    CHECK(two.detail == "OPEN");
    CHECK(RowOf(two, "HOST")->now == "SHEVA ALOMAR, TRIBAL");
    CHECK(RowOf(two, "PARTNER")->now == "JOSH STONE");
    CHECK(RowOf(two, "YOUR TRY")->now == "OPEN");
    CHECK(RowOf(two, "YOUR BEST")->now == "61,300   19 DEC");
    CHECK(RowOf(two, "YOUR BEST")->nowArgb == dailymenu::kGold);
    in.two->state = ForTwo::Try::Finished;
    in.two->points = "55,000";
    in.two->reach = "8 of 8 arenas";
    s = dailymenu::Build(in);
    CHECK(s.items[1].detail == "55,000");
    CHECK(RowOf(s.items[1], "YOUR TRY")->now == "55,000");
    CHECK(RowOf(s.items[1], "YOUR TRY")->nowArgb == dailymenu::kGold);
    CHECK(RowOf(s.items[1], "REACHED")->now == "8 OF 8 ARENAS");
    in.two->state = ForTwo::Try::Used;
    CHECK(dailymenu::Build(in).items[1].detail == "PLAYED");
    // No pair today and no best for two: no row; a best for two alone keeps it.
    in.two->today = false;
    in.two->best.reset();
    CHECK(Labels(dailymenu::Build(in)) == std::vector<std::string>{"PLAY TODAY'S RUN", "YOUR DAYS", "BACK"});
    in.two->best = MakeDay("19 DEC", "19 DEC 2026", 61300, "61,300", "JILL");
    s = dailymenu::Build(in);
    REQUIRE(s.items.size() == 4);
    CHECK(s.items[1].detail == "BEST 61,300");
    CHECK(RowOf(s.items[1], "HOST") == nullptr);
}

TEST_CASE("YOUR DAYS: the five days before, the best in gold, the best on the row", "[daily-menu]") {
    const auto s = dailymenu::Build(Open());
    const auto& days = s.items[2];
    CHECK(days.label == "YOUR DAYS");
    CHECK(days.detail == "BEST 72,940");
    REQUIRE(days.sections.size() == 1);
    const auto& rows = days.sections[0].rows;
    REQUIRE(rows.size() == 6);  // five days and BEST; the sixth day before is left out
    CHECK(rows[0].label == "21 DEC");
    CHECK(rows[0].now == "31,880   JILL");
    CHECK(rows[0].nowArgb == 0);
    CHECK(rows[4].label == "17 DEC");
    CHECK(rows[4].nowArgb == dailymenu::kGold);  // the best's day
    CHECK(rows[5].label == "BEST");
    CHECK(rows[5].now == "72,940   17 DEC");
    // Nothing played yet: the row says so, and its card what it will hold.
    Input none = Open();
    none.days.clear();
    none.best.reset();
    const auto empty = dailymenu::Build(none);
    CHECK(empty.items[2].detail == "NONE YET");
    REQUIRE(empty.items[2].sections.size() == 1);
    CHECK(empty.items[2].sections[0].rows.empty());
    CHECK_FALSE(empty.items[2].sections[0].text.empty());
}

TEST_CASE("No daily run in the install: one locked row, no Y", "[daily-menu]") {
    Input in;
    in.date = "22 DEC 2026";
    in.valid = false;
    const auto s = dailymenu::Build(in);
    CHECK(s.items[0].label == "NO DAILY RUN");
    CHECK(s.items[0].locked);
    CHECK(s.items[0].sections.empty());
    CHECK(s.items.back().label == "BACK");
    CHECK(s.yWord.empty());
}

TEST_CASE("Retries on: played and still open, PLAY's card has today's best and its place, no tomorrow", "[daily-menu]") {
    Input in = Played();
    in.open = true;
    in.retries = true;
    in.clock = "ENDS IN 8H 54M";
    const auto s = dailymenu::Build(in);
    const auto& play = s.items[0];
    CHECK(play.label == "PLAY AGAIN");
    REQUIRE(RowOf(play, "TODAY'S BEST") != nullptr);
    CHECK(RowOf(play, "TODAY'S BEST")->now == "48,250   14TH OF 230");
    CHECK(RowOf(play, "TRIES")->now == "AS OFTEN AS YOU LIKE: YOUR BEST COUNTS");
    CHECK_FALSE(HasSection(play, "TOMORROW"));  // the card fits above the bust
    std::size_t lines = 0;
    for (const auto& sec : play.sections) lines += sec.rows.size();
    CHECK(lines <= 7);
    CHECK(play.help.find("Today's best: 48,250.") != std::string::npos);
}

TEST_CASE("The game's own menu (label and help alone) still tells the cards' gist", "[daily-menu]") {
    Input in = Open();
    in.two->best = MakeDay("19 DEC", "19 DEC 2026", 61300, "61,300", "JILL");
    const auto s = dailymenu::Build(in);
    CHECK(s.items[1].help.find("Your best for two: 61,300 on 19 DEC 2026.") != std::string::npos);
    CHECK(s.items[2].help.find("21 DEC 31,880, 20 DEC 22,410, 19 DEC 54,060, 18 DEC 18,900, 17 DEC 72,940.") != std::string::npos);
    CHECK(s.items[2].help.find("16 DEC") == std::string::npos);  // five days, as the card
    Input under = Played();
    under.played.reset();
    CHECK(dailymenu::Build(under).items[0].help.find("Tomorrow: Chris Redfield, Safari, SHORT, 4 ARENAS, in 8H 54M.") != std::string::npos);
}

namespace {

dailymenu::DayMod LeonMod(bool missing) {
    dailymenu::DayMod m;
    m.who = "Leon";
    m.name = "Leon Definitive Edition";
    m.author = "kreed, izacky";
    m.missing = missing;
    m.size = "719 MB";
    m.host = "Nexus Mods";
    m.looksLike = "Chris, BSAA";
    m.looksPortrait = 0;
    return m;
}

std::size_t Lines(const nativemenu::Item& item) {
    std::size_t lines = 0;
    for (const auto& sec : item.sections) lines += sec.rows.size();
    return lines;
}

}  // namespace

// The Daily Run with Modded Characters workshop (2026-12-27): a day in a mod's outfit.
TEST_CASE("A modded day with its mod here: MOD and MADE BY on PLAY's card", "[daily-menu][daily-mods]") {
    Input in = Open();
    in.who = "Leon S. Kennedy, Darkside Chronicles";
    in.mod = LeonMod(false);
    const auto s = dailymenu::Build(in);
    CHECK(Labels(s) == std::vector<std::string>{"PLAY TODAY'S RUN", "FOR TWO", "YOUR DAYS", "BACK"});
    const auto& play = s.items[0];
    CHECK(play.key == "daily:play");
    CHECK(RowOf(play, "MOD")->now == "LEON DEFINITIVE EDITION");
    CHECK(RowOf(play, "MADE BY")->now == "KREED, IZACKY");
    CHECK(RowOf(play, "MADE BY")->nowArgb == dailymenu::kGold);
    CHECK(RowOf(play, "SUPPORT")->now == "PREDATOR");
    CHECK(RowOf(play, "TRIES") == nullptr);  // in the help: the card holds seven lines
    CHECK(Lines(play) <= 7);
    CHECK(play.help.find("in Leon Definitive Edition by kreed, izacky") != std::string::npos);
    CHECK(play.help.find("One try a day") != std::string::npos);
}

TEST_CASE("A modded day without its mod: GET on top, PLAY ANYWAY under it in the slot's own model", "[daily-menu][daily-mods]") {
    Input in = Open();
    in.who = "Leon S. Kennedy, Darkside Chronicles";
    in.portrait = 10;
    in.mod = LeonMod(true);
    const auto s = dailymenu::Build(in);
    CHECK(Labels(s) == std::vector<std::string>{"GET LEON'S MOD", "PLAY ANYWAY", "FOR TWO", "YOUR DAYS", "BACK"});
    const auto& get = s.items[0];
    CHECK(get.key == "daily:getmod");
    CHECK(get.detail == "719 MB");
    CHECK(RowOf(get, "MOD")->now == "LEON DEFINITIVE EDITION");
    CHECK(RowOf(get, "MADE BY")->now == "KREED, IZACKY");
    CHECK(RowOf(get, "DOWNLOAD")->now == "719 MB, NEXUS MODS");
    CHECK(RowOf(get, "YOUR TRY")->now == "WAITS: NOT SPENT UNTIL YOU PLAY");
    CHECK(Lines(get) <= 7);
    const auto& play = s.items[1];
    CHECK(play.key == "daily:play");  // the same day's run, the same board
    CHECK(play.sections.front().title == "WITHOUT LEON'S MOD");
    CHECK(RowOf(play, "PLAYS AS")->now == "LEON S. KENNEDY, DARKSIDE CHRONICLES");
    CHECK(RowOf(play, "LOOKS LIKE")->now == "CHRIS, BSAA: MOD MISSING");
    CHECK(RowOf(play, "LOOKS LIKE")->nowArgb == dailymenu::kRust);
    CHECK(RowOf(play, "TRIES")->now == "ONE: IT COUNTS ONCE IT STARTS");
    CHECK(play.portrait == 0);  // the model it plays in
    CHECK(Lines(play) <= 7);
    CHECK(play.help.find("in Chris, BSAA's model: its mod is missing here") != std::string::npos);
    // Played: no GET row (TODAY and its score); a game's outfit: none either.
    Input played = Played();
    played.mod = LeonMod(true);
    CHECK(dailymenu::Build(played).items.front().label == "TODAY");
    Input plain = Open();
    CHECK(dailymenu::Build(plain).items.front().label == "PLAY TODAY'S RUN");
}

TEST_CASE("Tomorrow's mod missing here: its line, its size, and A gets it ready", "[daily-menu][daily-mods]") {
    Input in = Played();
    in.tomorrow->mod = LeonMod(true);
    in.tomorrow->mod->size = "32 MB";
    REQUIRE(dailymenu::TomorrowNeedsMod(in));
    const auto s = dailymenu::Build(in);
    const auto& today = s.items[0];
    REQUIRE(HasSection(today, "TOMORROW, IN 8H 54M"));
    CHECK(RowOf(today, "ITS MOD")->now == "MISSING, 32 MB: GET IT NOW");
    CHECK(RowOf(today, "ITS MOD")->nowArgb == dailymenu::kRust);
    CHECK(Lines(today) <= 6);  // the countdown went up into the title
    CHECK(today.help.find("A gets it ready") != std::string::npos);
    // Its mod here, or a game's outfit: as before.
    in.tomorrow->mod->missing = false;
    CHECK_FALSE(dailymenu::TomorrowNeedsMod(in));
    CHECK(RowOf(dailymenu::Build(in).items[0], "ITS MOD") == nullptr);
    CHECK(RowOf(dailymenu::Build(in).items[0], "COMES IN") != nullptr);
}

TEST_CASE("FOR TWO with a seat's mod missing here, and COSTUME MODS with how many", "[daily-menu][daily-mods]") {
    Input in = Open();
    in.two->partner = "Leon S. Kennedy, Darkside Chronicles";
    in.two->missing = {LeonMod(true)};
    in.missingMods = {{"Leon", "Darkside Chronicles", "719 MB"}, {"Krauser", "RE4", "664 MB"}, {"Piers", "Asia", ""}};
    in.modsAll = 20;
    const auto s = dailymenu::Build(in);
    CHECK(Labels(s) == std::vector<std::string>{"PLAY TODAY'S RUN", "FOR TWO", "YOUR DAYS", "COSTUME MODS", "BACK"});
    const auto& two = s.items[1];
    CHECK(RowOf(two, "LEON'S MOD")->now == "MISSING, 719 MB");
    CHECK(RowOf(two, "WHERE") == nullptr);  // the note under the card says where
    CHECK(two.sections.back().text.find("costume's own model") != std::string::npos);
    const auto& mods = s.items[3];
    CHECK(mods.detail == "3 OF 20 MISSING");
    CHECK(mods.sections.front().title == "3 OF 20 COSTUME MODS MISSING");
    CHECK(RowOf(mods, "KRAUSER")->now == "RE4, 664 MB");
    CHECK(RowOf(mods, "PIERS")->now == "ASIA");
    CHECK(mods.help.find("GET ALL MISSING") != std::string::npos);
    // None missing: no row.
    in.missingMods.clear();
    CHECK(Labels(dailymenu::Build(in)).size() == 4);
}
