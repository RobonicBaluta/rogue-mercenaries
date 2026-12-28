// Test builds (the user's picks in the Online: What's Next workshop, 2026-12-09): T1 "beta", the host's online runs' bosses
// and champion fights from a closed-beta package's TEST BUILD row (more enemy types are on for every host), and T4 "card",
// ONLINE CO-OP's TESTS read from configs/tests.json, each check marked WORKED, DIDN'T or NOT TRIED, the marks kept by version and sent with the logs
// (adapters/re5/src/test_checks.h).
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/send_logs.h"
#include "../adapters/re5/src/settings.h"
#include "../adapters/re5/src/test_checks.h"

using namespace rmre5;

namespace {

std::string Source(const std::filesystem::path& relative) {
    std::ifstream in(std::filesystem::path(RM_SOURCE_DIR) / relative, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
std::string Fixture() { return Source(std::filesystem::path("tests") / "fixtures" / "test_checks.json"); }

}  // namespace

TEST_CASE("A closed beta's TEST BUILD row decides the host's online bosses; a public package's adapter.json", "[test-checks]") {
    // Test-build behaviour: adapter.json's test_build, or the developer's own config.
    CHECK(testbuild::On(true, false));
    CHECK(testbuild::On(false, true));
    CHECK_FALSE(testbuild::On(false, false));
    // In a test build the row decides (2026-12-28: bosses are on for every host, so the row is how a test build's host turns
    // them off); in a public package adapter.json's own.
    CHECK(testbuild::Bosses(true, false, false));
    CHECK_FALSE(testbuild::Bosses(true, true, false));   // TEST BUILD OFF
    CHECK(testbuild::Bosses(false, true, true));
    CHECK_FALSE(testbuild::Bosses(false, true, false));  // TEST BUILD OFF
    CHECK_FALSE(testbuild::Bosses(false, false, true));  // a public package: the row's value counts for nothing
    // The words the user chose.
    CHECK(std::string(testbuild::kRowHelp).find("Your partner gets your choice.") != std::string::npos);
    CHECK(std::string(testbuild::kRowHelp).find("more enemy") == std::string::npos);  // every host has them now
    CHECK(std::string(testbuild::kLobbyChip) == "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 MORE ENEMIES");
    CHECK(std::string(testbuild::kNotice).find("MOD SETTINGS > SEND LOGS turns it off.") != std::string::npos);
}

TEST_CASE("More enemy types and bosses online are on for every host unless adapter.json says otherwise", "[test-checks]") {
    // The user saw executioners, the chainsaw Majini and elites online in the test builds (2026-12-09), and picked bosses for
    // the next public version (2026-12-28, desk next-things-for-online's b-public "next"): a public package's host, with no
    // adapter.json key at all, has both.
    CHECK(Settings{}.onlineMoreEnemies);
    CHECK(Settings{}.onlineBosses);
    CHECK(Settings{}.onlineBossesConfig);
    // adapter.json's own bosses: online_bosses when present, else online_more_enemies (false keeps the basic Majini alone),
    // else on.
    CHECK(testbuild::BossesConfigured(std::nullopt, std::nullopt));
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

// Desk flamethrower (2026-12-28): from 2026-12-25 configs/tests.json's 242 checks (247 by the 28th) in every upload's meta
// header made Supabase's gateway refuse each tester build's logs with a bare 400, a crash's too. The list keeps to a budget:
// the marked checks all go, then NOT TRIED ones from the sheet's start, in the sheet's order.
TEST_CASE("The upload's tests keep its meta header small enough for the service", "[test-checks][send-logs]") {
    const testchecks::Sheet sheet = testchecks::ParseSheet(Source(std::filesystem::path("configs") / "tests.json"));
    REQUIRE(sheet.checks.size() > 150);
    testchecks::Marks marks;
    const std::size_t last = sheet.checks.size() - 1;
    testchecks::SetMark(marks, sheet.version, sheet.checks[last].id, testchecks::Mark::Worked);  // the sheet's last, far past the budget
    testchecks::SetMark(marks, sheet.version, sheet.checks[last - 1].id, testchecks::Mark::Didnt);
    const nlohmann::json tests = testchecks::UploadTests(sheet, marks);
    CHECK(tests.dump().size() <= testchecks::kUploadTestsBudget);
    CHECK(tests.size() <= testchecks::kUploadTestsMax);
    REQUIRE(tests.size() > 60);
    CHECK(tests.size() < sheet.checks.size());
    CHECK(tests[0] == nlohmann::json({{"id", sheet.checks[0].id}, {"mark", "not_tried"}}));
    CHECK(tests[tests.size() - 2] == nlohmann::json({{"id", sheet.checks[last - 1].id}, {"mark", "didnt"}}));
    CHECK(tests[tests.size() - 1] == nlohmann::json({{"id", sheet.checks[last].id}, {"mark", "worked"}}));
    // The whole meta, as the upload sends it: under 10 KB in its header (16 KB was refused).
    rmre5::sendlogs::Meta meta;
    meta.install = "0f0e0d0c-0b0a-4908-8706-050403020100";
    meta.steam = "A tester with a long Steam name here";
    meta.version = "0.4.0d";
    meta.dll = "75877D61E117579C";
    meta.kind = "session";
    meta.role = "guest";
    meta.partner = "A partner with a long Steam name too";
    meta.lobby = "109775244798974623";
    meta.ended = "the partner's game went silent 4421 ms and left";
    meta.arenas = 13;
    meta.tests = tests;
    meta.at = "2026-12-28T10:31:27Z";
    CHECK(rmre5::sendlogs::Base64(rmre5::sendlogs::MetaText(rmre5::sendlogs::MetaJson(meta))).size() < 10 * 1024);

    // Under the budget, every check goes, as before; a budget that fits one takes a marked one first.
    const nlohmann::json all = testchecks::UploadTests(sheet, marks, 1 << 20);
    CHECK(all.size() == std::min(sheet.checks.size(), testchecks::kUploadTestsMax));
    const nlohmann::json one = testchecks::UploadTests(
        sheet, marks, 2 + nlohmann::json({{"id", sheet.checks[last - 1].id}, {"mark", "didnt"}}).dump().size() + 1);
    REQUIRE(one.size() == 1);
    CHECK(one[0]["mark"] == "didnt");
}
