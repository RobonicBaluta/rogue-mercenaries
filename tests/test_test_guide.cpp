// The test guide (the user's picks in the Online: The Next Level workshop, 2026-12-10): T5 "ingame", the strip that names
// the step for this moment of an online run with its two buttons, and T6
// "desk", the proof lines the adapter writes where it sees a check's fact (adapters/re5/src/test_guide.h; the game's side is
// test_guide.inc, the data desk/check_guide.json through tests-config).
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/test_guide.h"

using namespace rmre5;
namespace tg = rmre5::testguide;
using testchecks::Mark;

namespace {

std::string ReadText(const std::filesystem::path& relative) {
    std::ifstream in(std::filesystem::path(RM_SOURCE_DIR) / relative, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A sheet as tests-config writes it once the guide is merged: two boss checks (one needs eyes), an arena one with eyes, a
// stop one with eyes and one without a moment.
testchecks::Sheet GuideSheet() {
    return testchecks::ParseSheet(R"({"version": "0.3.7e", "checks": [
        {"id": "online-bosses#1", "card": "online-bosses", "label": "BOSSES ONLINE #1", "text": "Arena 4 is the boss.",
         "moment": "boss", "proof": "boss_stage_both"},
        {"id": "online-bosses#2", "card": "online-bosses", "label": "BOSSES ONLINE #2", "text": "It moves on the guest's.",
         "moment": "boss", "proof": "boss_moves_guest", "eyes": true, "step": "{boss} moves and attacks on both screens"},
        {"id": "online-work#2", "card": "online-work", "label": "ONLINE WORK #2", "text": "Other enemies.",
         "moment": "arena", "proof": "more_enemies_guest", "eyes": true, "step": "Other enemies than Majini"},
        {"id": "stops-online#4", "card": "stops-online", "label": "STOPS ONLINE #4", "text": "Items to each.",
         "moment": "stop", "proof": "stop_items_each", "eyes": true},
        {"id": "online-work#4", "card": "online-work", "label": "ONLINE WORK #4", "text": "Marks kept.", "eyes": "yes"}
    ]})");
}

}  // namespace

TEST_CASE("A proof is one line the desk reads: its key, pass or fail, and a short plain detail", "[test-guide]") {
    CHECK(tg::ProofLine("boss_moves_guest", true, "the guest's PC sees the Uroboros moving") ==
          "test proof: boss_moves_guest pass the guest's PC sees the Uroboros moving");
    CHECK(tg::ProofLine("stop_named_side", false, "arena 1's start stopped: \"timed out\"") ==
          "test proof: stop_named_side fail arena 1's start stopped: \"timed out\"");
    CHECK(tg::ProofLine("logs_sent", true, "") == "test proof: logs_sent pass");
    // One line, printable ASCII, cut: a tester's Steam name or a message can hold anything.
    CHECK(tg::ProofLine("lobby_chip_guest", true, "two\nlines\tand \xC2\xB7 a dot  ") == "test proof: lobby_chip_guest pass two lines and ?? a dot");
    const std::string longLine = tg::ProofLine("arena1_began", true, std::string(500, 'x'));
    CHECK(longLine.size() == std::string("test proof: arena1_began pass ").size() + tg::kDetailMost);
    // A key the desk would not read shows as a mistake rather than vanishing.
    CHECK(tg::ValidProofKey("arena8_boss_moves_guest"));
    CHECK_FALSE(tg::ValidProofKey("Boss Moves"));
    CHECK_FALSE(tg::ValidProofKey(""));
    CHECK_FALSE(tg::ValidProofKey(std::string(41, 'a')));
    CHECK(tg::ProofLine("Boss Moves", true, "x") == "test proof: bad_key fail Boss Moves");
}

TEST_CASE("A stopped start passes when its message names the host or the guest, and fails on a time-out", "[test-guide]") {
    CHECK(tg::StopNamesSide("The guest stopped the start (the guest's log says why)."));
    CHECK(tg::StopNamesSide("The host stopped the online arena."));
    CHECK(tg::StopNamesSide("The host started before the guest inventory was ready."));
    CHECK_FALSE(tg::StopNamesSide("Online startup timed out or the session changed."));
    CHECK_FALSE(tg::StopNamesSide("Inventory preparation timed out."));
    CHECK_FALSE(tg::StopNamesSide("The prepared inventory or arena could not be verified."));  // no side named
    // A trip's stops (2026-12-23, lobby 109775244189015183: "Duo loaded a different arena than the route vote." named none).
    CHECK_FALSE(tg::StopNamesSide("Duo loaded a different arena than the route vote."));
    CHECK(tg::StopNamesSide("The guest's game left the session while the next arena loaded."));
    CHECK(tg::StopNamesSide("The guest's game refused the match and left the session while the next arena loaded."));
    CHECK(tg::StopNamesSide("The host's game loaded a different arena than the route vote."));
}

TEST_CASE("Other enemies on the guest's screen are neither Majini of any kind nor their plagas", "[test-guide]") {
    // 2026-12-23: the proof passed on uEm11 (a Majini) and uEm0d (a plaga) while the tester saw Majini only.
    for (const char* majini : {"uEm10", "uEm11", "uEm12", "uEm13", "uEm14", "uEm15", "uEm1d", "uEm1e", "uEm1f", "uEm21", "uEm92"})
        CHECK_FALSE(tg::OtherThanMajini(majini));
    for (const char* plaga : {"uEm0b", "uEm0c", "uEm0d", "uEm0e"}) CHECK_FALSE(tg::OtherThanMajini(plaga));
    CHECK_FALSE(tg::OtherThanMajini(""));
    // Dogs, Lickers, the chainsaw man, the Gatling man: other enemies.
    for (const char* other : {"uEm30", "uEm32", "uEm20", "uEm26", "uEm23", "uEm24"}) CHECK(tg::OtherThanMajini(other));
}

TEST_CASE("The guide's fields come with each check from tests.json, and a sheet without them reads as before", "[test-guide]") {
    const auto sheet = GuideSheet();
    REQUIRE(sheet.checks.size() == 5);
    const auto& boss = sheet.checks[1];
    CHECK(boss.moment == "boss");
    CHECK(boss.proof == "boss_moves_guest");
    CHECK(boss.eyes);
    CHECK(boss.step == "{boss} moves and attacks on both screens");
    CHECK_FALSE(sheet.checks[0].eyes);
    CHECK_FALSE(sheet.checks[4].eyes);  // "yes" is not true: only a JSON true asks for eyes
    CHECK(sheet.checks[4].moment.empty());
    const auto old = testchecks::ParseSheet(R"({"version": "0.3.7d", "checks": [{"id": "a#1", "card": "a", "label": "A", "text": "t"}]})");
    REQUIRE(old.checks.size() == 1);
    CHECK(old.checks[0].moment.empty());
    CHECK(old.checks[0].proof.empty());
    CHECK_FALSE(old.checks[0].eyes);
    // The moments' keys, both ways; anything else is no moment.
    for (const auto& [moment, key] : tg::kMoments) CHECK(tg::MomentFromKey(key) == moment);
    CHECK(tg::MomentFromKey("arena 4") == tg::Moment::None);
    CHECK(tg::Bit(tg::Moment::None) == 0u);
}

TEST_CASE("The strip names the first unmarked step that needs eyes at this moment, a boss arena's before any arena's", "[test-guide]") {
    const auto sheet = GuideSheet();
    testchecks::Marks marks;
    const unsigned bossArena = tg::Bit(tg::Moment::Arena) | tg::Bit(tg::Moment::Boss);
    CHECK(tg::StripCheck(sheet, marks, bossArena) == 1);  // online-bosses#2, not #1 (no eyes)
    CHECK(tg::StripCheck(sheet, marks, tg::Bit(tg::Moment::Arena)) == 2);
    CHECK(tg::StripCheck(sheet, marks, 0) == -1);
    CHECK(tg::StripCheck(sheet, marks, tg::Bit(tg::Moment::Lobby)) == -1);
    // Marked in this version: the strip goes on to the next one; a mark from another version does not count on a check that
    // does not say since when its part is the same (test_run_questions.cpp has those that do).
    testchecks::SetMark(marks, "0.3.7d", "online-bosses#2", Mark::Worked);
    CHECK(tg::StripCheck(sheet, marks, bossArena) == 1);
    testchecks::SetMark(marks, "0.3.7e", "online-bosses#2", Mark::Didnt);
    CHECK(tg::StripCheck(sheet, marks, bossArena) == 2);
    testchecks::SetMark(marks, "0.3.7e", "online-work#2", Mark::Worked);
    CHECK(tg::StripCheck(sheet, marks, bossArena) == -1);
    // The step's words: the arena's boss for {boss}, the label when a check has no step.
    CHECK(tg::StepText(sheet.checks[1], "Uroboros") == "Uroboros moves and attacks on both screens");
    CHECK(tg::StepText(sheet.checks[1], "") == "The boss moves and attacks on both screens");
    CHECK(tg::StepText(sheet.checks[3], "Uroboros") == "STOPS ONLINE #4");
}

TEST_CASE("The strip's buttons are LB then Y or X; A stays the knife's, and the form's moves go first", "[test-guide]") {
    CHECK(tg::StripPress(tg::kPadLB | tg::kPadY, tg::kPadY) == Mark::Worked);
    CHECK(tg::StripPress(tg::kPadLB | tg::kPadX, tg::kPadX) == Mark::Didnt);
    CHECK_FALSE(tg::StripPress(tg::kPadY, tg::kPadY).has_value());                // Y alone: the game's
    CHECK_FALSE(tg::StripPress(tg::kPadLB | tg::kPadA, tg::kPadA).has_value());   // LB then A: the knife's slash
    CHECK_FALSE(tg::StripPress(tg::kPadLB | tg::kPadY, 0).has_value());           // held, not pressed again
    CHECK(tg::kWorkedCombo == (tg::kPadLB | tg::kPadY));
    CHECK(tg::kDidntCombo == (tg::kPadLB | tg::kPadX));
    // Midnight Wesker's form owns LB+A, X, B and Y while he is transformed: the strip waits. His specials (LB+RB) do not clash.
    CHECK(tg::StripYields({0x0100 | 0x1000, 0x0100 | 0x4000}));
    CHECK_FALSE(tg::StripYields({0x0100 | 0x0200, 0x0100 | 0x0080}));
    CHECK_FALSE(tg::StripYields({}));
}

TEST_CASE("A stop left at its vote must come back the same once the saved run goes on", "[test-guide]") {
    // Left at stop 3 (4 choices) in session 10; session 11 continues the same run and meets it again.
    {
        tg::StopRecall r;
        CHECK_FALSE(r.See(10, 77, false, true, 3, 4, false, false).has_value());
        CHECK(r.OpenIndex() == 3);
        CHECK_FALSE(r.See(11, 77, true, false, 0, 0, false, false).has_value());  // the continued run's shop first
        const auto v = r.See(11, 77, true, true, 3, 4, false, false);
        REQUIRE(v);
        CHECK(v->pass);
        CHECK_FALSE(r.See(11, 77, true, true, 3, 4, false, false).has_value());  // said once
    }
    // Another stop comes back: it fails, with both.
    {
        tg::StopRecall r;
        (void)r.See(10, 77, false, true, 3, 4, false, false);
        const auto v = r.See(11, 77, true, true, 5, 2, false, false);
        REQUIRE(v);
        CHECK_FALSE(v->pass);
        CHECK(v->wasIndex == 3);
        CHECK(v->index == 5);
    }
    // Settled where it was met: nothing to meet again.
    {
        tg::StopRecall r;
        (void)r.See(10, 77, false, true, 3, 4, false, false);
        (void)r.See(10, 77, false, true, 3, 4, true, false);
        CHECK(r.OpenIndex() == 0);
        CHECK_FALSE(r.See(11, 77, true, true, 3, 4, false, false).has_value());
    }
    // A new run (not continued) or the continued run travelling elsewhere first: no verdict.
    {
        tg::StopRecall r;
        (void)r.See(10, 77, false, true, 3, 4, false, false);
        CHECK_FALSE(r.See(11, 88, false, true, 2, 3, false, false).has_value());
        CHECK(r.OpenIndex() == 2);  // the new run's own stop is the open one now
    }
    {
        tg::StopRecall r;
        (void)r.See(10, 77, false, true, 3, 4, false, false);
        CHECK_FALSE(r.See(11, 77, true, false, 0, 0, false, true).has_value());
        CHECK_FALSE(r.See(11, 77, true, true, 3, 4, false, false).has_value());
    }
}

TEST_CASE("Each guided check has a moment, a proof the adapter writes, and words for the strip if it needs eyes",
          "[test-guide]") {
    const auto sheet = testchecks::ParseSheet(ReadText("configs/tests.json"));
    REQUIRE_FALSE(sheet.checks.empty());
    const auto guide = nlohmann::json::parse(ReadText("desk/check_guide.json"));
    REQUIRE(guide.contains("checks"));
    REQUIRE(guide["checks"].is_object());
    // The adapter's files that write proofs: the key appears in one of them as a string.
    std::string sources;
    for (const char* file : {"adapters/re5/src/test_guide.inc", "adapters/re5/src/online_run_card.inc", "adapters/re5/src/online_sessions.cpp",
                             "adapters/re5/src/online_stage_intermission.inc"})
        sources += ReadText(file);
    // Every check the desk's file guides: a known moment and a proof key the adapter writes, whether or not its card is
    // still on TESTS. A check that needs a tester's eyes may have no proof (online#1 and online#6, 05ac594: the strip asks
    // them and the tester's mark is all; the desk and the adapter skip a check with none).
    for (auto it = guide["checks"].begin(); it != guide["checks"].end(); ++it) {
        INFO(it.key());
        const auto& g = it.value();
        CHECK(tg::MomentFromKey(g.value("moment", "")) != tg::Moment::None);
        if (!g.contains("proof")) {
            CHECK(g.value("eyes", false));
            continue;
        }
        CHECK(tg::ValidProofKey(g.value("proof", "")));
        CHECK(sources.find("\"" + g.value("proof", std::string("?")) + "\"") != std::string::npos);
    }
    // tests.json was written after the guide last changed: each guided check carries the guide's fields. A check the guide
    // does not cover yet (a card newer than it) stays on TESTS without a moment, and the strip never asks it.
    int guided = 0, eyes = 0;
    for (const auto& c : sheet.checks) {
        INFO(c.id);
        if (!guide["checks"].contains(c.id)) {
            CHECK(c.moment.empty());
            continue;
        }
        const auto& g = guide["checks"][c.id];
        ++guided;
        CHECK(c.moment == g.value("moment", ""));
        CHECK(c.proof == g.value("proof", ""));
        CHECK(c.eyes == g.value("eyes", false));
        CHECK(c.step == g.value("step", ""));
        if (c.eyes) {
            ++eyes;
            CHECK_FALSE(c.step.empty());
            CHECK(c.step.size() <= 60);
        }
    }
    // Testers mark only what needs eyes (T6): a few, not all.
    CHECK(guided >= 20);
    CHECK(eyes >= 1);
    CHECK(eyes * 4 <= guided);
}
