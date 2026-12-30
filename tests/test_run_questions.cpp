// YOUR ONLINE RUN, a test build's questions after an online run (the user's picks in the Questions out of the shop workshop,
// 2026-12-20: W1 after the run, L1 one list with ALL OF IT WORKED first, R1 asked once until a build changes that part;
// adapters/re5/src/run_questions.h, the game's side send_logs_drive.inc).
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../adapters/re5/src/run_questions.h"

using namespace rmre5;
namespace rq = rmre5::runquestions;
namespace tg = rmre5::testguide;
using testchecks::Mark;

namespace {

testchecks::Sheet RunSheet() {
    return testchecks::ParseSheet(R"({"version": "0.3.9j", "checks": [
        {"id": "online-bosses#1", "card": "online-bosses", "label": "BOSSES ONLINE #1", "text": "Arena 4 is the boss.",
         "moment": "boss", "proof": "boss_stage_both", "since": "0.3.9i"},
        {"id": "online-bosses#2", "card": "online-bosses", "label": "BOSSES ONLINE #2", "text": "It moves on the guest's.",
         "moment": "boss", "proof": "boss_moves_guest", "eyes": true, "step": "{boss} moves and attacks on both screens", "since": "0.3.9i"},
        {"id": "online-work#2", "card": "online-work", "label": "ONLINE WORK #2", "text": "Other enemies.",
         "moment": "arena", "eyes": true, "step": "Other enemies than Majini", "since": "0.3.9i"},
        {"id": "online#6", "card": "online", "label": "ONLINE #6", "text": "Full tags.",
         "moment": "arena", "eyes": true, "step": "Elites' health tags are full, not empty", "since": "0.3.9i"},
        {"id": "stops-online#4", "card": "stops-online", "label": "STOPS ONLINE #4", "text": "Items to each.",
         "moment": "stop", "eyes": true, "step": "What the stop gave reached each of you", "since": "0.3.9j"}
    ]})");
}

constexpr unsigned kArena = 1u << static_cast<unsigned>(tg::Moment::Arena);
constexpr unsigned kBoss = 1u << static_cast<unsigned>(tg::Moment::Boss);
constexpr unsigned kStop = 1u << static_cast<unsigned>(tg::Moment::Stop);

std::vector<std::string> Ids(const rq::Questions& q) {
    std::vector<std::string> out;
    for (const auto& one : q) out.push_back(one.id);
    return out;
}

std::string ReadText(const std::filesystem::path& relative) {
    std::ifstream in(std::filesystem::path(RM_SOURCE_DIR) / relative, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

}  // namespace

TEST_CASE("A run's questions are the checks needing eyes of what was played, not yet answered", "[run-questions]") {
    const auto sheet = RunSheet();
    testchecks::Marks marks;
    CHECK(rq::Ask(sheet, marks, 0, "").empty());
    CHECK(Ids(rq::Ask(sheet, marks, kArena, "")) == std::vector<std::string>{"online-work#2", "online#6"});
    const auto all = rq::Ask(sheet, marks, kArena | kBoss | kStop, "Uroboros");
    CHECK(Ids(all) == std::vector<std::string>{"online-bosses#2", "online-work#2", "online#6", "stops-online#4"});
    CHECK(all[0].step == "Uroboros moves and attacks on both screens");
    // Answered on the arena's strip (WORKED or DIDN'T): not asked again after the run.
    testchecks::SetMark(marks, "0.3.9j", "online-work#2", Mark::Worked);
    testchecks::SetMark(marks, "0.3.9j", "online#6", Mark::Didnt);
    CHECK(rq::Ask(sheet, marks, kArena, "").empty());
}

TEST_CASE("An answer counts for later versions until a build changes that part", "[run-questions][test-checks]") {
    auto sheet = RunSheet();
    testchecks::Marks marks;
    testchecks::SetMark(marks, "0.3.9h", "online-work#2", Mark::Worked);   // before the part last changed (0.3.9i)
    testchecks::SetMark(marks, "0.3.9i", "online#6", Mark::Worked);        // since
    testchecks::SetMark(marks, "0.3.9i", "stops-online#4", Mark::Didnt);   // it got a fix in 0.3.9j
    testchecks::SetMark(marks, "0.3.9i", "online-bosses#2", Mark::Didnt);  // no fix yet
    CHECK(Ids(rq::Ask(sheet, marks, kArena | kBoss | kStop, "")) == std::vector<std::string>{"online-work#2", "stops-online#4"});
    const auto standing = testchecks::StandingOf(marks, sheet, sheet.checks[3]);
    CHECK(standing.mark == Mark::Worked);
    CHECK(standing.version == "0.3.9i");
    // The strip asks nothing already answered, and the upload carries what stands, so the desk's tally doesn't start over.
    CHECK(tg::StripCheck(sheet, marks, kArena) == 2);
    const auto up = testchecks::UploadTests(sheet, marks);
    CHECK(up[1]["mark"] == "didnt");
    CHECK(up[2]["mark"] == "not_tried");
    CHECK(up[3]["mark"] == "worked");
    CHECK(testchecks::MarkedCount(sheet, marks) == 2);
    // The newest one stands; this version's own goes before it, whatever `since` says.
    testchecks::SetMark(marks, "0.3.9", "online#6", Mark::Didnt);
    sheet.checks[3].since = "0.3.8";
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).mark == Mark::Worked);
    sheet.checks[3].since = "0.4.0";
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).mark == Mark::NotTried);
    testchecks::SetMark(marks, "0.3.9j", "online#6", Mark::Didnt);
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).mark == Mark::Didnt);
    // A check without `since` (an older tests.json): only this version's marks count, as before.
    sheet.checks[3].since.clear();
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).version == "0.3.9j");
    testchecks::SetMark(marks, "0.3.9j", "online#6", Mark::NotTried);
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).mark == Mark::NotTried);
    // NOT TRIED takes back every mark that stands, an earlier version's too.
    sheet.checks[3].since = "0.3.9";
    CHECK(testchecks::SetStanding(marks, sheet, sheet.checks[3], Mark::NotTried));
    CHECK(testchecks::StandingOf(marks, sheet, sheet.checks[3]).mark == Mark::NotTried);
    CHECK_FALSE(testchecks::SetStanding(marks, sheet, sheet.checks[3], Mark::NotTried));
}

TEST_CASE("An arena counts as played after 15 s of its fight; a stop at once", "[run-questions]") {
    rq::Met met;
    double now = 100.0;
    for (int i = 0; i < 10 * 10; ++i) met.See(kArena, now += 0.1);
    CHECK(met.met() == 0u);
    now += 300.0;  // the shop and the map between two arenas are no fight
    met.See(0, now);
    for (int i = 0; i < 6 * 10; ++i) met.See(kArena | kBoss, now += 0.1, "Uroboros");
    CHECK(met.met() == kArena);  // 16 s in two arenas; the boss's own 6 s are too few
    CHECK(met.boss().empty());
    // A "?" stop on the screen is nothing to judge until its vote settles (the game's side says so).
    met.See(kStop, now += 0.1);
    CHECK(met.met() == kArena);
    met.Meet(tg::Moment::Stop);
    CHECK(met.met() == (kArena | kStop));
    for (int i = 0; i < 10 * 10; ++i) met.See(kArena | kBoss, now += 0.1, "Uroboros");
    CHECK(met.met() == (kArena | kBoss | kStop));
    CHECK(met.boss() == "Uroboros");
    // A later boss seen for 5 s is not the one the question names: each boss's fight counts for itself.
    for (int i = 0; i < 5 * 10; ++i) met.See(kArena | kBoss, now += 0.1, "U-8");
    CHECK(met.boss() == "Uroboros");
    for (int i = 0; i < 11 * 10; ++i) met.See(kArena | kBoss, now += 0.1, "U-8");
    CHECK(met.boss() == "U-8");
    // A long gap between two ticks of one fight (a hitch) counts a second at most.
    rq::Met hitch;
    hitch.See(kArena, 0.0);
    hitch.See(kArena, 60.0);
    CHECK(hitch.met() == 0u);
}

TEST_CASE("The list: ALL OF IT WORKED first, each question with its mark, CLOSE last", "[run-questions]") {
    const auto sheet = RunSheet();
    testchecks::Marks marks;
    auto asked = rq::Ask(sheet, marks, kArena | kBoss, "Uroboros");
    REQUIRE(asked.size() == 3);
    auto screen = rq::Build(asked, sheet, marks);
    REQUIRE(screen.items.size() == 5);
    CHECK(screen.header == "YOUR ONLINE RUN");
    CHECK(screen.items[0].label == "ALL OF IT WORKED");
    CHECK(screen.items[1].label == "UROBOROS MOVES AND ATTACKS ON BOTH SCREENS");
    CHECK(screen.items[1].detail == "NOT SAID");
    CHECK(screen.items[4].label == "CLOSE");
    CHECK(screen.backWord == "Skip");
    CHECK(screen.yWord == "Don't know");
    for (const auto& item : screen.items) CHECK_FALSE(item.locked);

    // One press on a good run: everything WORKED, and it closes.
    {
        testchecks::Marks good;
        auto all = asked;
        const auto p = rq::Press(all, sheet, good, "A", 0);
        CHECK(p.close);
        CHECK(p.made.size() == 3);
        CHECK(testchecks::MarkedCount(sheet, good) == 3);
        CHECK(rq::Ask(sheet, good, kArena | kBoss, "Uroboros").empty());  // the next run asks nothing
    }
    // One by one: the cursor goes to the next one still open, then to CLOSE.
    auto p = rq::Press(asked, sheet, marks, "X", 1);
    CHECK_FALSE(p.close);
    CHECK(p.refresh);
    CHECK(p.focus == "runask/online-work#2");
    screen = rq::Build(asked, sheet, marks);
    CHECK(screen.items[0].label == "THE REST WORKED");
    CHECK(screen.items[1].detail == "DIDN'T");
    // THE REST WORKED leaves the DIDN'T as it is.
    {
        auto rest = marks;
        auto all = asked;
        CHECK(rq::Press(all, sheet, rest, "A", 0).close);
        CHECK(testchecks::MarkOf(rest, "0.3.9j", "online-bosses#2") == Mark::Didnt);
        CHECK(testchecks::MarkOf(rest, "0.3.9j", "online-work#2") == Mark::Worked);
    }
    p = rq::Press(asked, sheet, marks, "A", 3);  // the last one, with the middle one still open: CLOSE
    CHECK(p.focus == "runask:close");
    p = rq::Press(asked, sheet, marks, "Y", 1);  // don't know: the mark taken back, said so, and on to the next one open
    CHECK(p.focus == "runask/online-work#2");
    CHECK(testchecks::MarkOf(marks, "0.3.9j", "online-bosses#2") == Mark::NotTried);
    CHECK(rq::Line(asked, sheet, marks) == "3 asked: online-bosses#2 don't know, online-work#2 not said, online#6 worked");
    screen = rq::Build(asked, sheet, marks);
    CHECK(screen.items[0].label == "THE REST WORKED");
    CHECK(screen.items[1].detail == "DON'T KNOW");
    CHECK(screen.items[2].detail == "NOT SAID");
    // THE REST WORKED is the ones not answered: a DON'T KNOW never becomes WORKED.
    {
        auto rest = marks;
        auto all = asked;
        const auto closed = rq::Press(all, sheet, rest, "A", 0);
        CHECK(closed.close);
        CHECK(closed.made.size() == 1);
        CHECK(testchecks::MarkOf(rest, "0.3.9j", "online-bosses#2") == Mark::NotTried);
        CHECK(testchecks::MarkOf(rest, "0.3.9j", "online-work#2") == Mark::Worked);
        CHECK(Ids(rq::Ask(sheet, rest, kArena | kBoss, "Uroboros")) == std::vector<std::string>{"online-bosses#2"});  // a later run asks it again
    }
    // All answered: the first row only closes. A mark after a DON'T KNOW takes its place.
    {
        auto said = marks;
        auto all = asked;
        CHECK(rq::Press(all, sheet, said, "Y", 2).focus == "runask:close");
        CHECK(rq::Build(all, sheet, said).items[0].label == "ALL ANSWERED");
        const auto closed = rq::Press(all, sheet, said, "A", 0);
        CHECK(closed.close);
        CHECK(closed.made.empty());
        rq::Press(all, sheet, said, "X", 2);
        CHECK(rq::Build(all, sheet, said).items[2].detail == "DIDN'T");
        CHECK(rq::Line(all, sheet, said) == "3 asked: online-bosses#2 don't know, online-work#2 didnt, online#6 worked");
    }
    // CLOSE marks nothing; X and Y do nothing on the two rows that are no question; a row that isn't there does nothing.
    const auto before = marks;
    CHECK(rq::Press(asked, sheet, marks, "A", 4).close);
    for (const char* button : {"X", "Y"})
        for (const int row : {0, 4}) {
            const auto none = rq::Press(asked, sheet, marks, button, row);
            CHECK_FALSE(none.close);
            CHECK_FALSE(none.refresh);
        }
    CHECK_FALSE(rq::Press(asked, sheet, marks, "A", 5).close);
    CHECK_FALSE(rq::Press(asked, sheet, marks, "A", -1).close);
    CHECK_FALSE(rq::Press(asked, sheet, marks, "START", 1).refresh);
    CHECK((marks == before));
}

TEST_CASE("The shipped checks ask four things at most after a run, each with the version its part last changed in", "[run-questions]") {
    const auto sheet = testchecks::ParseSheet(ReadText("configs/tests.json"));
    REQUIRE_FALSE(sheet.checks.empty());
    const auto asked = rq::Ask(sheet, {}, ~0u, "Uroboros");
    CHECK(asked.size() >= 1);
    CHECK(asked.size() <= 4);
    for (const auto& q : asked) CHECK(q.id != "online#1");  // "Arena 1 began with no stop": the logs show it
    for (const auto& c : sheet.checks) {
        INFO(c.id);
        CHECK(rm::launcher::ParseVersion(c.since).has_value());
        CHECK(rm::launcher::CompareVersions(c.since, sheet.version) <= 0);
    }
}

TEST_CASE("group feedback asks only about the local player's visits", "[squad][test-guide]") {
    const auto checks = testchecks::ParseSheet(R"({"version": "0.4.0i", "checks": [
        {"id":"three-and-four-player-experience#6","card":"three-and-four-player-experience","label":"A","text":"Health"},
        {"id":"three-and-four-player-experience#13","card":"three-and-four-player-experience","label":"B","text":"Run card"}]})");
    rq::Questions out;
    rq::Met met;
    rq::GroupQuestions(out,checks,{},met);
    CHECK(out.empty());
    met.GroupView(3,13);
    rq::GroupQuestions(out,checks,{},met);
    rq::GroupQuestions(out,checks,{},met);
    REQUIRE(out.size()==1);
    CHECK(out[0].step.find("P4")==0);
    CHECK(out[0].id=="three-and-four-player-experience#13");
}
