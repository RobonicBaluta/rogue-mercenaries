// The online leaderboards' client side (rm/leaderboard.h; the plan's step 3 and the user's answers of 2026-12-02): who the
// player is, the name rule the service keeps, what is sent and how the answers are read, the LEADERBOARDS tabs, and the
// record format the service checks (server/supabase/tests/receipt_from_core.json, read by the Node tests too).
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/leaderboard.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "test_support.h"

using namespace rm;
using namespace rm::leaderboard;

namespace {

std::array<std::uint8_t, 48> Bytes(std::uint8_t start) {
    std::array<std::uint8_t, 48> b{};
    for (std::size_t i = 0; i < b.size(); ++i) b[i] = static_cast<std::uint8_t>(start + i * 37);
    return b;
}

std::filesystem::path SharedRecord() { return test::ConfigDir().parent_path() / "server" / "supabase" / "tests" / "receipt_from_core.json"; }

}  // namespace

TEST_CASE("A new player: a version 4 ID, a 64-digit secret and a name the service takes", "[leaderboard]") {
    const Identity a = NewIdentity(Bytes(1));
    REQUIRE(a.id.size() == 36);
    CHECK(a.id[8] == '-');
    CHECK(a.id[14] == '4');                                     // version 4
    CHECK(std::string("89ab").find(a.id[19]) != std::string::npos);  // the RFC 4122 variant
    CHECK(a.secret.size() == 64);
    CHECK(a.secret.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK(a.name.rfind("MERCENARY_", 0) == 0);
    CHECK(a.name.size() == 14);
    CHECK(a.enabled);  // on by default (the user's pick), with a notice
    CHECK_FALSE(a.notice_seen);
    CHECK(Valid(a));
    // Other bytes, another player; the same bytes, the same one.
    CHECK(NewIdentity(Bytes(2)).id != a.id);
    CHECK(NewIdentity(Bytes(2)).secret != a.secret);
    CHECK(NewIdentity(Bytes(1)) == a);
}

TEST_CASE("The player's file reads back as it was; a broken one is no player", "[leaderboard]") {
    Identity a = NewIdentity(Bytes(9));
    a.name = "OsoLibertoso";
    a.enabled = false;
    a.notice_seen = true;
    a.registered_name = "OsoLibertoso";
    const auto back = ParseIdentity(SerializeIdentity(a));
    REQUIRE(back.has_value());
    CHECK(*back == a);

    CHECK_FALSE(ParseIdentity("not json").has_value());
    CHECK_FALSE(ParseIdentity("{}").has_value());
    nlohmann::json j = nlohmann::json::parse(SerializeIdentity(a));
    j["secret"] = "abc";
    CHECK_FALSE(ParseIdentity(j.dump()).has_value());
    j = nlohmann::json::parse(SerializeIdentity(a));
    j["id"] = "00000000-0000-0000-0000-00000000000G";
    CHECK_FALSE(ParseIdentity(j.dump()).has_value());
    // A name edited by hand that the service would refuse: the default again, the rest kept.
    j = nlohmann::json::parse(SerializeIdentity(a));
    j["name"] = "<script>";
    const auto fixed = ParseIdentity(j.dump());
    REQUIRE(fixed.has_value());
    CHECK(fixed->name.rfind("MERCENARY_", 0) == 0);
    CHECK(fixed->id == a.id);
}

TEST_CASE("Names follow the service's rule: 2 to 24 letters, digits, spaces, dots, dashes and underscores", "[leaderboard]") {
    CHECK(CleanName("OsoLibertoso") == "OsoLibertoso");
    CHECK(CleanName("  BSAA   Ghost  ") == "BSAA Ghost");
    CHECK(CleanName("plaga_hunter-2.0") == "plaga_hunter-2.0");
    CHECK(CleanName("A").empty());
    CHECK(CleanName(std::string(25, 'x')).empty());
    CHECK(CleanName(std::string(24, 'x')) == std::string(24, 'x'));
    CHECK(CleanName("no<tags>").empty());
    CHECK(CleanName("semi;colon").empty());
    CHECK(CleanName("").empty());
    // The NAME screen's keys: a letter at a time, never past 24, no space first or twice; DELETE takes the last one.
    std::string n;
    n = NameWith(n, ' ');
    CHECK(n.empty());
    n = NameWith(n, 'O');
    n = NameWith(n, 'S');
    n = NameWith(n, ' ');
    n = NameWith(n, ' ');
    n = NameWith(n, 'O');
    CHECK(n == "OS O");
    CHECK(NameWith(n, '<') == n);
    CHECK(NameWithoutLast(n) == "OS ");
    CHECK(NameWithoutLast("").empty());
    CHECK(NameWith(std::string(24, 'x'), 'y') == std::string(24, 'x'));
}

TEST_CASE("What is sent: the ID, the secret, the name or the record as an object", "[leaderboard]") {
    const Identity a = NewIdentity(Bytes(3));
    const auto reg = nlohmann::json::parse(RegisterBody(a));
    CHECK(reg["id"] == a.id);
    CHECK(reg["secret"] == a.secret);
    CHECK(reg["name"] == a.name);
    CHECK(reg.size() == 3);

    const std::string record = test::ReadText(SharedRecord());
    const auto sub = nlohmann::json::parse(SubmitBody(a, record));
    CHECK(sub["id"] == a.id);
    CHECK(sub["secret"] == a.secret);
    REQUIRE(sub["receipt"].is_object());
    CHECK(sub["receipt"] == nlohmann::json::parse(record));
    // A broken record goes as null: the service refuses it and it leaves the outbox.
    CHECK(nlohmann::json::parse(SubmitBody(a, "{broken"))["receipt"].is_null());
}

TEST_CASE("The service's answers: done, there already, refused, join first, denied, or later", "[leaderboard]") {
    CHECK(SubmitAnswer(201) == Answer::Done);
    CHECK(SubmitAnswer(409) == Answer::AlreadyThere);
    CHECK(SubmitAnswer(422) == Answer::Refused);
    CHECK(SubmitAnswer(422, "the total is not its arenas'") == Answer::Refused);
    // A version the service does not list yet: the records wait for one that posts.
    CHECK(SubmitAnswer(422, "this mod version does not post") == Answer::Closed);
    CHECK(SubmitAnswer(400) == Answer::Refused);
    CHECK(SubmitAnswer(404) == Answer::NotRegistered);
    CHECK(SubmitAnswer(403) == Answer::Denied);
    CHECK(SubmitAnswer(0) == Answer::Retry);  // no connection
    CHECK(SubmitAnswer(500) == Answer::Retry);
    CHECK(SubmitAnswer(503) == Answer::Retry);
    CHECK(RegisterAnswer(201) == Answer::Done);
    CHECK(RegisterAnswer(200) == Answer::Done);  // a new name
    CHECK(RegisterAnswer(403) == Answer::Denied);
    CHECK(RegisterAnswer(400) == Answer::Refused);
    CHECK(RegisterAnswer(502) == Answer::Retry);
    CHECK(Reason(R"({"ok":false,"reason":"posted already"})") == "posted already");
    CHECK(Reason("<html>").empty());
    CHECK(RetryDelay(1) == 30.0);
    CHECK(RetryDelay(2) == 60.0);
    CHECK(RetryDelay(5) == 480.0);
    CHECK(RetryDelay(6) == 600.0);
    CHECK(RetryDelay(40) == 600.0);
}

TEST_CASE("LEADERBOARDS' tabs: the daily, each length, endless, co-op and style, and what each asks", "[leaderboard]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto tabs = Tabs(shipped.content->economy());
    std::vector<std::string> titles;
    for (const Tab& t : tabs) titles.push_back(t.title);
    CHECK(titles == std::vector<std::string>{"DAILY", "SHORT", "LONG", "MARATHON", "ENDLESS", "CO-OP", "STYLE"});

    const auto body = [&](std::size_t i) { return nlohmann::json::parse(BoardBody(tabs[i], "2026-12-02", "me", 20)); };
    const auto daily = body(0);
    CHECK(daily["p_board"] == "daily");
    CHECK(daily["p_day"] == "2026-12-02");
    CHECK(daily["p_player"] == "me");
    CHECK(daily["p_limit"] == 20);
    CHECK_FALSE(daily.contains("p_players"));
    const auto shortRuns = body(1);
    CHECK(shortRuns["p_board"] == "runs");
    CHECK(shortRuns["p_length"] == "short");
    CHECK(shortRuns["p_players"] == 1);
    CHECK(shortRuns["p_endless"] == false);
    CHECK(shortRuns["p_by_arenas"] == false);
    CHECK_FALSE(shortRuns.contains("p_day"));
    const auto endless = body(4);
    CHECK(endless["p_endless"] == true);
    CHECK(endless["p_by_arenas"] == true);
    CHECK_FALSE(endless.contains("p_length"));
    const auto coop = body(5);
    CHECK(coop["p_players"] == 2);
    CHECK(coop["p_by_arenas"] == true);
    CHECK_FALSE(coop.contains("p_endless"));
    CHECK(body(6)["p_board"] == "style");
    // No player yet (the unlocked package never joins): no own row asked.
    CHECK_FALSE(nlohmann::json::parse(BoardBody(tabs[0], "2026-12-02", "", 20)).contains("p_player"));

    // The tab a run's record ranks on (the run's end screen's place).
    RunReceipt r;
    r.board = "runs";
    r.length_id = "long";
    CHECK(TabFor(tabs, r) == 2);
    r.length_id = "short";
    CHECK(TabFor(tabs, r) == 1);
    r.endless = true;
    r.length_id = "endless";
    CHECK(TabFor(tabs, r) == 4);
    r.players = 2;
    CHECK(TabFor(tabs, r) == 5);  // two players: CO-OP, endless or not
    r.endless = false;
    r.length_id = "long";
    CHECK(TabFor(tabs, r) == 5);
    r = RunReceipt{};
    r.board = "daily";
    r.length_id = "short";
    CHECK(TabFor(tabs, r) == 0);
    r.board = "style";
    CHECK(TabFor(tabs, r) == 6);
    r.board = "runs";
    r.length_id = "unknown";
    CHECK(TabFor(tabs, r) == -1);
}

TEST_CASE("A board's page reads as the service sends it", "[leaderboard]") {
    // board_page's answer (2026-12-02, the live service): the top places and the player's own row further down.
    const char* body = R"([
      {"place":1,"entries":4,"player":"p1","name":"Bravo","verified":false,"character":"sheva","skin":"sheva_bsaa",
       "length":"short","players":1,"endless":false,"total":9000,"arenas_cleared":4,"arena_count":4,"seconds":700,
       "kills":110,"completed":true,"created_at":"2026-12-02T09:45:54.725653+00:00"},
      {"place":4,"entries":4,"player":"p3","name":"Charlie","verified":true,"character":"josh","skin":"josh_bsaa",
       "length":"short","players":1,"endless":false,"total":100,"arenas_cleared":1,"arena_count":4,"seconds":100.5,
       "kills":10,"completed":false,"created_at":"2026-12-02T09:46:16.947457+00:00"}])";
    const auto page = ParsePage(body);
    REQUIRE(page.has_value());
    CHECK(page->entries == 4);
    REQUIRE(page->rows.size() == 2);
    CHECK(page->rows[0].place == 1);
    CHECK(page->rows[0].name == "Bravo");
    CHECK(page->rows[0].total == 9000);
    CHECK(page->rows[0].completed);
    CHECK(page->rows[1].place == 4);
    CHECK(page->rows[1].verified);
    CHECK(page->rows[1].seconds == 100.5);
    CHECK(ParsePage("[]")->rows.empty());
    CHECK_FALSE(ParsePage(R"({"message":"no such function"})").has_value());
    CHECK_FALSE(ParsePage("").has_value());
}

TEST_CASE("The record the service checks is the one the core writes", "[leaderboard]") {
    // The shared record (the Node tests pass it through the service's checks) reads as a receipt and writes back the same.
    const std::string text = test::ReadText(SharedRecord());
    const auto receipt = ParseReceipt(text);
    REQUIRE(receipt.has_value());
    CHECK(ReceiptRefusal(*receipt).empty());
    CHECK(nlohmann::json::parse(SerializeReceipt(*receipt)) == nlohmann::json::parse(text));
    // A run the core ends writes the same fields: a field added to the receipt must reach the service's checks too.
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.4b", false});
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    double t = 0.0;
    test::ClearArena(h.rc, t);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(t + 100.0).ok());
    test::KillN(h.rc, 3, t + 101.0);
    REQUIRE(h.rc.OnPlayerDied(t + 110.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    REQUIRE(h.rc.profile().leaderboard_outbox.size() == 1);
    const auto made = nlohmann::json::parse(h.rc.profile().leaderboard_outbox.front());
    const auto shared = nlohmann::json::parse(text);
    std::set<std::string> madeKeys, sharedKeys;
    for (const auto& [k, v] : made.items()) madeKeys.insert(k);
    for (const auto& [k, v] : shared.items()) sharedKeys.insert(k);
    CHECK(madeKeys == sharedKeys);
    std::set<std::string> madeArena, sharedArena;
    for (const auto& [k, v] : made["arenas"][0].items()) madeArena.insert(k);
    for (const auto& [k, v] : shared["arenas"][0].items()) sharedArena.insert(k);
    CHECK(madeArena == sharedArena);
}

TEST_CASE("A record the boards are done with leaves the outbox and the profile", "[leaderboard]") {
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.4b", false});
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    double t = 0.0;
    test::ClearArena(h.rc, t);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(t + 100.0).ok());
    REQUIRE(h.rc.OnPlayerDied(t + 110.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    REQUIRE(h.rc.profile().leaderboard_outbox.size() == 1);
    const std::string record = h.rc.profile().leaderboard_outbox.front();
    CHECK_FALSE(h.rc.DropFromOutbox("something else"));
    CHECK(h.rc.profile().leaderboard_outbox.size() == 1);
    CHECK(h.rc.DropFromOutbox(record));
    CHECK(h.rc.profile().leaderboard_outbox.empty());
    CHECK_FALSE(h.rc.DropFromOutbox(record));
}
