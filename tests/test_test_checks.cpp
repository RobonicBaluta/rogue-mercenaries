// Test builds (the user's picks in the Online: What's Next workshop, 2026-12-09): T1 "beta", the host's online runs' bosses
// and champion fights from a closed-beta package's TEST BUILD row (more enemy types are on for every host), and T4 "card",
// ONLINE CO-OP's TESTS read from configs/tests.json, each check marked WORKED, DIDN'T or NOT TRIED, the marks kept by version and sent with the logs
// (adapters/re5/src/test_checks.h).
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/settings.h"
#include "../adapters/re5/src/test_checks.h"

using namespace rmre5;

namespace {

std::string Fixture() {
    std::ifstream in(std::filesystem::path(RM_SOURCE_DIR) / "tests" / "fixtures" / "test_checks.json", std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

}  // namespace

TEST_CASE("A closed beta's TEST BUILD row turns the host's online bosses on; a public package never", "[test-checks]") {
    // Test-build behaviour: adapter.json's test_build, or the developer's own config.
    CHECK(testbuild::On(true, false));
    CHECK(testbuild::On(false, true));
    CHECK_FALSE(testbuild::On(false, false));
    // adapter.json's own bosses stay on whatever the row says; the row only adds to them in a test build.
    CHECK(testbuild::Bosses(true, false, false));
    CHECK(testbuild::Bosses(true, true, false));
    CHECK(testbuild::Bosses(false, true, true));
    CHECK_FALSE(testbuild::Bosses(false, true, false));  // TEST BUILD OFF
    CHECK_FALSE(testbuild::Bosses(false, false, true));  // a public package: the row's value counts for nothing
    // The words the user chose.
    CHECK(std::string(testbuild::kRowHelp).find("Your partner gets your choice.") != std::string::npos);
    CHECK(std::string(testbuild::kRowHelp).find("more enemy") == std::string::npos);  // every host has them now
    CHECK(std::string(testbuild::kLobbyChip) == "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 MORE ENEMIES");
    CHECK(std::string(testbuild::kNotice).find("MOD SETTINGS > SEND LOGS turns it off.") != std::string::npos);
}

TEST_CASE("More enemy types online are on for every host; bosses wait for a test build or adapter.json", "[test-checks]") {
    // The user saw executioners, the chainsaw Majini and elites online in the test builds (2026-12-09): a public package's
    // host, with no adapter.json key at all, has more enemy types and no bosses.
    CHECK(Settings{}.onlineMoreEnemies);
    CHECK_FALSE(Settings{}.onlineBosses);
    CHECK_FALSE(Settings{}.onlineBossesConfig);
    // adapter.json's own bosses: online_bosses when present, else an explicit online_more_enemies true (which brought them
    // before), else off.
    CHECK_FALSE(testbuild::BossesConfigured(std::nullopt, std::nullopt));
    CHECK(testbuild::BossesConfigured(true, std::nullopt));
    CHECK(testbuild::BossesConfigured(std::nullopt, true));
    CHECK_FALSE(testbuild::BossesConfigured(std::nullopt, false));
    CHECK_FALSE(testbuild::BossesConfigured(false, true));  // online_bosses says so
    CHECK(testbuild::BossesConfigured(true, false));         // more enemy types off, bosses on
}

TEST_CASE("TESTS reads this version's checks from configs/tests.json", "[test-checks]") {
    const std::string text = Fixture();
    REQUIRE_FALSE(text.empty());
    std::string why;
    const testchecks::Sheet sheet = testchecks::ParseSheet(text, &why);
    CHECK(sheet.version == "0.3.7b");
    REQUIRE(sheet.checks.size() == 3);  // a repeated id counts once, a check without a label is left out
    CHECK(sheet.checks[0].id == "online-bosses#1");
    CHECK(sheet.checks[0].card == "online-bosses");
    CHECK(sheet.checks[0].label == "WESKER AT ARENA 4");
    CHECK(sheet.checks[0].text.find("You should see") != std::string::npos);
    CHECK(sheet.checks[1].label == "MORE ENEMY TYPES");  // the first of the repeated id
    CHECK(sheet.checks[2].id == "online-logs#2");
    CHECK(sheet.checks[2].text.empty());
    CHECK(why == "2 check(s) without an id or a label, or repeated");

    // No file, not JSON, no list: no checks (the row says NO TESTS IN THIS BUILD).
    CHECK(testchecks::ParseSheet("").checks.empty());
    CHECK(testchecks::ParseSheet("not json", &why).checks.empty());
    CHECK(why == "not a JSON object");
    CHECK(testchecks::ParseSheet(R"({"version":"0.3.7b"})", &why).checks.empty());
    CHECK(why == "no checks list");
    CHECK(testchecks::ParseSheet(R"({"version":"0.3.7b","checks":[]})").checks.empty());
}

TEST_CASE("A, X and Y mark a check; the marks are kept by version and check", "[test-checks]") {
    using testchecks::Mark;
    CHECK(testchecks::MarkForButton("A") == Mark::Worked);
    CHECK(testchecks::MarkForButton("X") == Mark::Didnt);
    CHECK(testchecks::MarkForButton("Y") == Mark::NotTried);
    CHECK_FALSE(testchecks::MarkForButton("B").has_value());
    CHECK(std::string(testchecks::Word(Mark::Worked)) == "WORKED");
    CHECK(std::string(testchecks::Word(Mark::Didnt)) == "DIDN'T");
    CHECK(std::string(testchecks::Word(Mark::NotTried)) == "NOT TRIED");

    const testchecks::Sheet sheet = testchecks::ParseSheet(Fixture());
    testchecks::Marks marks;
    CHECK(testchecks::MarkedCount(sheet, marks) == 0);
    CHECK(testchecks::SetMark(marks, "0.3.7b", "online-bosses#1", Mark::Worked));
    CHECK_FALSE(testchecks::SetMark(marks, "0.3.7b", "online-bosses#1", Mark::Worked));  // no change
    CHECK(testchecks::SetMark(marks, "0.3.7b", "online-enemies#1", Mark::Didnt));
    CHECK(testchecks::SetMark(marks, "0.3.7a", "online-bosses#1", Mark::Didnt));  // another version's, kept apart
    CHECK(testchecks::MarkedCount(sheet, marks) == 2);
    CHECK(testchecks::MarkOf(marks, "0.3.7b", "online-bosses#1") == Mark::Worked);
    CHECK(testchecks::MarkOf(marks, "0.3.7a", "online-bosses#1") == Mark::Didnt);

    // test_marks.json and back; NOT TRIED is not kept.
    const nlohmann::json json = testchecks::MarksJson(marks);
    CHECK(json["0.3.7b"]["online-bosses#1"] == "worked");
    CHECK(json["0.3.7b"]["online-enemies#1"] == "didnt");
    const testchecks::Marks back = testchecks::ParseMarks(json.dump());
    CHECK((back == marks));
    CHECK(testchecks::SetMark(marks, "0.3.7b", "online-enemies#1", Mark::NotTried));
    CHECK_FALSE(testchecks::MarksJson(marks)["0.3.7b"].contains("online-enemies#1"));
    CHECK(testchecks::ParseMarks("not json").empty());
    CHECK(testchecks::ParseMarks(R"({"0.3.7b":{"x":"maybe","y":7}})").empty());

    // Every upload's "tests": each of this sheet's checks with its mark, in the sheet's order.
    const nlohmann::json tests = testchecks::UploadTests(sheet, marks);
    REQUIRE(tests.size() == 3);
    CHECK(tests[0] == nlohmann::json({{"id", "online-bosses#1"}, {"mark", "worked"}}));
    CHECK(tests[1] == nlohmann::json({{"id", "online-enemies#1"}, {"mark", "not_tried"}}));
    CHECK(tests[2] == nlohmann::json({{"id", "online-logs#2"}, {"mark", "not_tried"}}));
    CHECK(testchecks::UploadTests(testchecks::Sheet{}, marks).empty());
}
