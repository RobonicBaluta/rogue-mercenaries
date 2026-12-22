// The run's end screen (the user's Run End Refined canvas, 2026-12-02: "add the run complete"): its data from a run's
// summary: the rank on the cleared arenas' pars, the tiles, every arena's letter, the credits' sum, the chips and the ending.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/run_end.h"

using namespace rmre5;

namespace {

rm::ArenaResult Arena(int n, std::int64_t score, std::int64_t par, rm::Rating rating, bool boss = false, bool plus = false,
                      bool clean = false, int kills = 40) {
    rm::ArenaResult a;
    a.arena = n;
    a.score = score;
    a.score_par = par;
    a.rating = rating;
    a.boss = boss;
    a.plus = plus;
    a.no_damage = clean;
    a.kills = kills;
    return a;
}

// The canvas's example run: 8 arenas, 142,880 points on a par of 130,000.
rm::RunSummary CompleteRun() {
    rm::RunSummary s;
    s.run_id = "run_0042";
    s.completed = true;
    s.end_reason = "complete";
    s.arena_count = 8;
    s.arenas = {Arena(1, 11900, 14000, rm::Rating::A),
                Arena(2, 21000, 15500, rm::Rating::S, false, true, true),
                Arena(3, 13200, 15000, rm::Rating::A),
                Arena(4, 21300, 19000, rm::Rating::S, true),
                Arena(5, 16100, 15500, rm::Rating::S),
                Arena(6, 12400, 16000, rm::Rating::B),
                Arena(7, 20000, 16000, rm::Rating::S, false, false, true),
                Arena(8, 26980, 19000, rm::Rating::S, true, true)};
    s.arenas_cleared = 8;
    s.total_kills = 412;
    s.time_seconds = 41 * 60 + 37;
    s.supplies_earned = 71300;
    s.supplies_spent = 64000;
    s.credits_pending = 678;
    s.credits_banked = 738;
    s.previous_best_arena = 6;
    s.run_score = 142880;
    return s;
}

runend::Inputs Names(const rm::RunSummary& s) {
    runend::Inputs in;
    in.id = 9;
    for (std::size_t i = 0; i < s.arenas.size(); ++i) in.arenaNames.push_back("Map " + std::to_string(i + 1));
    in.finalArena = "Ship Deck";
    in.balance = 2914;
    return in;
}

}  // namespace

TEST_CASE("a run's end: its rank on the arenas' pars, what it did, every arena's letter, the credits and a new best", "[run_end]") {
    const rm::RunSummary s = CompleteRun();
    const nativemenu::RunEnd e = runend::Build(s, Names(s));
    CHECK(runend::Title(s) == "RUN COMPLETE");
    CHECK(e.id == 9);
    CHECK(e.rankHead == "RUN RANK");
    CHECK(e.points == 142880);
    CHECK(e.par == 130000);
    CHECK(e.marks == std::array<std::int64_t, 5>{52000, 78000, 104000, 130000, 169000});
    CHECK(e.passed == 4);
    CHECK(e.rank == "S");
    CHECK(e.rankArgb == stageclear::kRankArgb[4]);
    CHECK(e.pointsSub == "points");
    CHECK(e.parLine == "par 130,000 (110%)");
    CHECK(e.note == "26,120 short of S+");
    CHECK(e.note2.empty());

    REQUIRE(e.tiles.size() == 6);
    CHECK(e.tiles[0].label == "ARENAS");
    CHECK(e.tiles[0].value == "8 / 8");
    CHECK(e.tiles[1].value == "41:37");
    CHECK(e.tiles[2].number == 412);
    CHECK(e.tiles[3].label == "NO-HIT ARENAS");
    CHECK(e.tiles[3].number == 2);
    CHECK(e.tiles[4].number == 26980);
    CHECK(e.tiles[4].after == "BOSS 8");
    CHECK(e.tiles[5].naira);
    CHECK(e.tiles[5].number == 71300);

    REQUIRE(e.arenas.size() == 8);
    CHECK(e.arenas[0].label == "ARENA 1");
    CHECK(e.arenas[0].name == "Map 1");
    CHECK(e.arenas[0].letter == "A");
    CHECK(e.arenas[0].argb == stageclear::kRankArgb[3]);
    CHECK(e.arenas[1].letter == "S+");
    CHECK(e.arenas[3].label == "BOSS 4");
    CHECK(e.arenas[3].boss);
    CHECK(e.arenas[5].letter == "B");
    CHECK(e.arenas[7].points == "26,980");
    CHECK(e.arenas[7].score == 26980);

    REQUIRE(e.credits.size() == 2);
    CHECK(e.credits[0].value == "678");
    CHECK(e.credits[0].label == "EARNED IN 8 ARENAS");
    CHECK(e.credits[1].op == "+");
    CHECK(e.credits[1].value == "60");
    CHECK(e.credits[1].label == "FINISHED");
    CHECK(e.creditsTotal == "738 CREDITS BANKED");
    CHECK(e.creditsNote == "balance 2,914");

    REQUIRE(e.badges.size() == 1);
    CHECK(e.badges[0].title == "NEW BEST RUN");
    CHECK(e.badges[0].sub == "Your record was 6 arenas.");
    CHECK(e.ending == "The boss of Map 8 is dead. Every arena of the run cleared.");
    CHECK(e.endingIcon == "trophy");

    // The rank follows the points on the same marks: S+ at 130%, none under 40%.
    rm::RunSummary high = s;
    high.arenas[7].score = 26980 + 30000;
    CHECK(runend::Build(high, Names(high)).rank == "S+");
    rm::RunSummary low = s;
    for (rm::ArenaResult& a : low.arenas) a.score /= 4;
    const nativemenu::RunEnd none = runend::Build(low, Names(low));
    CHECK(none.passed == 0);
    CHECK(none.rank.empty());
    CHECK(none.rankArgb == stageclear::kRankArgb[0]);
    // A record already there (shown again from STATISTICS): no new best.
    rm::RunSummary again = s;
    again.already_banked = true;
    CHECK(runend::Build(again, Names(again)).badges.empty());
}

TEST_CASE("a run that fell: ranked on the arenas it cleared, the one it fell in shown, those after it not reached", "[run_end]") {
    rm::RunSummary s;
    s.end_reason = "died";
    s.arena_count = 8;
    s.arenas = {Arena(1, 11900, 14000, rm::Rating::A), Arena(2, 14300, 15500, rm::Rating::A), Arena(3, 9800, 15000, rm::Rating::B),
                Arena(4, 17200, 19000, rm::Rating::A, true), Arena(5, 8700, 15500, rm::Rating::C)};
    s.arenas_cleared = 5;
    s.unfinished = true;
    s.unfinished_points = 3140;
    s.unfinished_kills = 21;
    s.unfinished_seconds = 161;
    s.run_score = 65040;
    s.credits_pending = 346;
    s.credits_banked = 173;
    s.previous_best_arena = 7;
    const nativemenu::RunEnd e = runend::Build(s, Names(s));
    CHECK(runend::Title(s) == "RUN OVER");
    CHECK(e.rankHead == "RANK ON THE ARENAS CLEARED");
    CHECK(e.points == 61900);
    CHECK(e.par == 79000);
    CHECK(e.rank == "B");
    CHECK(e.pointsSub == "points in 5 arenas");
    CHECK(e.note == "1,300 short of A");
    CHECK(e.note2 == "ARENA 6's 3,140 not ranked; the boards count them: 65,040.");
    CHECK(e.tiles[0].value == "5 / 8");

    REQUIRE(e.arenas.size() == 8);
    CHECK(e.arenas[5].label == "ARENA 6");
    CHECK(e.arenas[5].name == "Ship Deck");
    CHECK(e.arenas[5].letter == "DOWN");
    CHECK(e.arenas[5].points == "3,140");
    CHECK(e.arenas[5].fell);
    CHECK(e.arenas[6].later);
    CHECK(e.arenas[7].label == "ARENA 8");
    CHECK(e.arenas[7].name == "not reached");

    REQUIRE(e.credits.size() == 2);
    CHECK(e.credits[0].label == "EARNED IN 5 ARENAS");
    CHECK(e.credits[1].op == "x");
    CHECK(e.credits[1].value == "1/2");
    CHECK(e.credits[1].label == "A DEATH KEEPS HALF");
    CHECK(e.creditsTotal == "173 CREDITS BANKED");
    CHECK(e.badges.empty());  // 5 arenas, the record 7
    CHECK(e.ending == "Killed in arena 6, Ship Deck: 2:41 in, 21 kills, 3,140 points.");
    CHECK(e.endingIcon == "last_stand");

    // Left from the menu: kept as a fall, its own words.
    s.end_reason = "abandoned";
    s.unfinished = false;
    const nativemenu::RunEnd left = runend::Build(s, Names(s));
    CHECK(left.arenas[5].letter == "LEFT");
    CHECK(left.credits[1].label == "A RUN LEFT KEEPS HALF");
    CHECK(left.ending == "Ended in arena 6, Ship Deck.");
    CHECK(left.note2.empty());
}

TEST_CASE("an endless run, a style run and a run without a par", "[run_end]") {
    rm::RunSummary endless;
    endless.endless = true;
    endless.end_reason = "died";
    endless.arena_count = 1;
    for (int n = 1; n <= 17; ++n) endless.arenas.push_back(Arena(n, 17000, 17000, rm::Rating::S, n % 4 == 0));
    endless.arenas_cleared = 17;
    endless.previous_best_arena = 12;
    const nativemenu::RunEnd e = runend::Build(endless, Names(endless));
    CHECK(runend::Title(endless) == "17 ARENAS DEEP");
    CHECK(e.tiles[0].label == "ARENAS CLEARED");
    CHECK(e.tiles[0].number == 17);
    REQUIRE(e.arenas.size() == 18);  // the 17 and the one it fell in, none after
    CHECK(e.arenas[17].fell);
    CHECK(e.arenas[16].label == "ARENA 17");
    CHECK(e.arenas[15].label == "BOSS 16");
    REQUIRE_FALSE(e.badges.empty());
    CHECK(e.badges[0].title == "DEEPEST YET");
    CHECK(e.creditsTotal == "NO CREDITS");

    rm::RunSummary style;
    style.style = true;
    style.completed = true;
    style.arena_count = 3;
    style.arenas_cleared = 3;
    for (int n = 1; n <= 3; ++n) {
        rm::ArenaResult a = Arena(n, 9000, 8000, rm::Rating::S);
        a.style = true;
        a.style_marks = n + 2;
        style.arenas.push_back(a);
    }
    style.style_points = 27000;
    style.style_par = 24000;
    style.style_marks = 4;
    style.style_best_before = 30000;
    const nativemenu::RunEnd st = runend::Build(style, Names(style));
    CHECK(runend::Title(style) == "STYLE RUN COMPLETE");
    CHECK(st.rankHead == "STYLE RANK");
    CHECK(st.rank == "S");
    CHECK(st.points == 27000);
    CHECK(st.arenas[0].label == "STAGE 1");
    CHECK(st.arenas[0].letter == "A");  // 3 marks
    CHECK(st.arenas[2].letter == "S+");
    CHECK(st.creditsTotal == "NO CREDITS");
    CHECK(st.creditsNote == "A style run plays for its rank alone.");
    REQUIRE(st.badges.size() == 1);
    CHECK(st.badges[0].title == "STYLE RUN");
    CHECK(st.badges[0].sub == "Your best: 30,000 points.");
    CHECK(st.ending == "Every stage of the style run played.");

    // Score climb off (no par): no bar, no rank.
    rm::RunSummary plain = CompleteRun();
    for (rm::ArenaResult& a : plain.arenas) a.score_par = 0;
    const nativemenu::RunEnd p = runend::Build(plain, Names(plain));
    CHECK(p.par == 0);
    CHECK(p.rank.empty());
    CHECK(p.parLine.empty());
    CHECK(p.note == "No par to rank it on.");
}

TEST_CASE("a run with a \"?\" stop: its cell named, no letter, out of the no-hit count and the arenas' credits", "[run_end]") {
    rm::RunSummary s = CompleteRun();
    s.arenas[2] = rm::ArenaResult{};
    s.arenas[2].arena = 3;
    s.arenas[2].stop_id = "nest";
    s.arenas[2].stop_title = "The Nest";
    s.arenas[2].stop_choice = "Burn it";
    s.arenas[2].no_damage = true;
    const nativemenu::RunEnd e = runend::Build(s, Names(s));
    CHECK(e.arenas[2].label == "STOP 3");
    CHECK(e.arenas[2].name == "The Nest");
    CHECK(e.arenas[2].letter == "?");
    CHECK(e.arenas[2].points == "-");
    CHECK(e.par == 130000 - 15000);  // the stop has no par
    CHECK(e.tiles[3].number == 2);   // the stop is no no-hit arena
    CHECK(e.credits[0].label == "EARNED IN 7 ARENAS");
}

TEST_CASE("a run with a RANDOM pick: its chip says who was drawn; a run of a chosen character has none", "[run_end][random]") {
    rm::RunSummary s = CompleteRun();
    const auto chip = [](const nativemenu::RunEnd& e) -> const nativemenu::RunEnd::Chip* {
        for (const auto& c : e.badges) {
            if (c.title == "RANDOM PICK") return &c;
        }
        return nullptr;
    };
    CHECK(chip(runend::Build(s, Names(s))) == nullptr);
    s.random_seats = 1;
    runend::Inputs in = Names(s);
    in.randomWho = "Chris, Safari";
    const nativemenu::RunEnd e = runend::Build(s, in);
    REQUIRE(chip(e) != nullptr);
    CHECK(chip(e)->sub == "Drawn as the run started: Chris, Safari.");
    CHECK(chip(e)->icon == "dice");
    s.random_seats = 2;  // only player 2's drawn: no name for player 1
    const nativemenu::RunEnd two = runend::Build(s, Names(s));
    REQUIRE(chip(two) != nullptr);
    CHECK(chip(two)->sub == "Drawn as the run started.");
}
