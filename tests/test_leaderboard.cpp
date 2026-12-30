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

TEST_CASE("LEADERBOARDS' tabs: the daily, online, each length, endless, split screen and style, and what each asks", "[leaderboard]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto tabs = Tabs(shipped.content->economy());
    std::vector<std::string> titles;
    for (const Tab& t : tabs) titles.push_back(t.title);
    // The Online leaderboards workshop (2026-12-24): "ONLINE second, right after DAILY; SPLIT SCREEN its own tab where CO-OP
    // was"; DAILY FOR TWO's own day board.
    CHECK(titles == std::vector<std::string>{"DAILY", "ONLINE", "DAILY FOR TWO", "SHORT", "LONG", "MARATHON", "ENDLESS", "SPLIT SCREEN", "STYLE", "ONLINE 3P", "ONLINE 4P"});

    const auto body = [&](std::size_t i) { return nlohmann::json::parse(BoardBody(tabs[i], "2026-12-02", "me", 20)); };
    const auto daily = body(0);
    CHECK(daily["p_board"] == "daily");
    CHECK(daily["p_day"] == "2026-12-02");
    CHECK(daily["p_player"] == "me");
    CHECK(daily["p_limit"] == 20);
    CHECK_FALSE(daily.contains("p_players"));
    const auto shortRuns = body(3);
    CHECK(shortRuns["p_board"] == "runs");
    CHECK(shortRuns["p_length"] == "short");
    CHECK(shortRuns["p_players"] == 1);
    CHECK(shortRuns["p_endless"] == false);
    CHECK_FALSE(shortRuns.contains("p_by_arenas"));
    CHECK_FALSE(shortRuns.contains("p_day"));
    const auto endless = body(6);
    CHECK(endless["p_endless"] == true);
    // Every board ranks by its points (2026-12-21: ENDLESS and CO-OP ranked by arenas cleared first), and says so.
    CHECK_FALSE(endless.contains("p_by_arenas"));
    CHECK(tabs[6].about == "Solo endless runs, by score.");
    CHECK(tabs[1].about == "Online runs for two, by score.");
    CHECK(tabs[7].about == "Split-screen runs for two, by score.");
    CHECK_FALSE(endless.contains("p_length"));
    const auto split = body(7);
    CHECK(split["p_players"] == 2);
    CHECK_FALSE(split.contains("p_by_arenas"));
    CHECK_FALSE(split.contains("p_endless"));
    CHECK(body(8)["p_board"] == "style");
    // No player yet (the unlocked package never joins): no own row asked.
    CHECK_FALSE(nlohmann::json::parse(BoardBody(tabs[0], "2026-12-02", "", 20)).contains("p_player"));

    // The tab a run's record ranks on (the run's end screen's place).
    RunReceipt r;
    r.board = "runs";
    r.length_id = "long";
    CHECK(TabFor(tabs, r) == 4);
    r.length_id = "short";
    CHECK(TabFor(tabs, r) == 3);
    r.endless = true;
    r.length_id = "endless";
    CHECK(TabFor(tabs, r) == 6);
    r.players = 2;
    CHECK(TabFor(tabs, r) == 7);  // two players on one PC: SPLIT SCREEN, endless or not
    r.endless = false;
    r.length_id = "long";
    CHECK(TabFor(tabs, r) == 7);
    r.online = true;
    CHECK(TabFor(tabs, r) == 1);  // online: ONLINE
    r.coop_day = "2026-12-24";
    CHECK(TabFor(tabs, r) == 2);  // a co-op daily's: DAILY FOR TWO
    r = RunReceipt{};
    r.board = "daily";
    r.length_id = "short";
    CHECK(TabFor(tabs, r) == 0);
    r.board = "style";
    CHECK(TabFor(tabs, r) == 8);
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
    // board_page has no run, hits or arenas: they read as unknown.
    CHECK(page->rows[0].run == 0);
    CHECK(page->rows[0].hits == -1);
    CHECK(page->rows[0].arenas.empty());
    CHECK(page->rows[0].posted == "2 Dec, 09.45 UTC");
    // No level in the answer (board_page, board_view): level 0, ranked by the score itself.
    CHECK(page->rows[0].ascension == 0);
    CHECK(page->rows[0].ranked == 9000);
}

TEST_CASE("board_view2's rows carry their Ascension level and the raised score the board ranks", "[leaderboard]") {
    // The user's example on the Ascension Workshop: "a level 7 run's 544,870 counts as 926,279".
    const char* body = R"([{"place":1,"entries":2,"player":"p1","name":"Climber","total":544870,"arenas_cleared":12,"arena_count":12,
      "ascension":7,"ranked":926279},
      {"place":2,"entries":2,"player":"p2","name":"Plain","total":900000,"arenas_cleared":12,"arena_count":12,"ascension":0,"ranked":900000}])";
    const auto page = ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 2);
    CHECK(page->rows[0].ascension == 7);
    CHECK(page->rows[0].ranked == 926279);
    CHECK(page->rows[1].ascension == 0);
    // The chase is on the raised scores: 26,279 behind, not 355,130 ahead.
    const auto up = NextUp(*page, page->rows[1]);
    REQUIRE(up.has_value());
    CHECK(up->points == 26279);
    CHECK(std::string(kViewPath) == "/rest/v1/rpc/board_view5");  // board_view4 with ONLINE and SPLIT SCREEN apart (2026-12-24)
}

TEST_CASE("board_view's rows carry their run: its arenas, hits, perks, version and when it was posted", "[leaderboard]") {
    // board_view's answer as the live service sent it (2026-12-03, the style board), cut to one arena.
    const char* body = R"([{"place":1,"entries":2,"run":13,"run_id":"run_0076","player":"015cfbdb-a000-42a0-8ee9-0208227fb232",
      "name":"OSOLIBERTOSO","verified":false,"character":"wesker","skin":"wesker_midnight","length":"","players":1,
      "endless":false,"perks":["field_medic","wesker_firestarter","wesker_magnum"],"total":51151,"arenas_cleared":6,
      "arena_count":6,"seconds":720.037448499963,"kills":116,"hits":135,"completed":true,"version":"0.3.4b",
      "created_at":"2026-12-02T12:22:04.972507+00:00",
      "arenas":[{"n": 1, "map": "Ancient Ruins", "boss": false, "hits": 7, "kills": 11, "score": 3505, "cleared": true, "seconds": 120.0}]}])";
    const auto page = ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 1);
    const Row& r = page->rows[0];
    CHECK(r.run == 13);
    CHECK(r.run_id == "run_0076");
    CHECK(r.hits == 135);
    CHECK(r.version == "0.3.4b");
    CHECK(r.posted == "2 Dec, 12.22 UTC");
    CHECK(r.perks == std::vector<std::string>{"field_medic", "wesker_firestarter", "wesker_magnum"});
    REQUIRE(r.arenas.size() == 1);
    CHECK(r.arenas[0].n == 1);
    CHECK(r.arenas[0].map == "Ancient Ruins");
    CHECK_FALSE(r.arenas[0].boss);
    CHECK(r.arenas[0].score == 3505);
    CHECK(r.arenas[0].kills == 11);
    CHECK(r.arenas[0].hits == 7);
    CHECK(r.arenas[0].seconds == 120.0);
    CHECK(r.arenas[0].cleared);
    CHECK(PostedText("2026-12-31 23:05:00+00") == "31 Dec, 23.05 UTC");
    CHECK(PostedText("yesterday").empty());
}

TEST_CASE("What board_view is asked: the tab's filters, the period, a character, the player and the rows around them", "[leaderboard]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto tabs = Tabs(shipped.content->economy());  // DAILY, ONLINE, DAILY FOR TWO, SHORT, LONG, MARATHON, ENDLESS, SPLIT SCREEN, STYLE
    REQUIRE(tabs.size() == 11);
    const auto daily = nlohmann::json::parse(ViewBody(tabs[0], Period::Today, "", "2026-12-03", "me", 10, 2));
    CHECK(daily["p_board"] == "daily");
    CHECK(daily["p_period"] == "today");
    CHECK(daily["p_day"] == "2026-12-03");
    CHECK(daily["p_player"] == "me");
    CHECK(daily["p_limit"] == 10);
    CHECK(daily["p_around"] == 2);
    CHECK_FALSE(daily.contains("p_character"));
    const auto shortTab = nlohmann::json::parse(ViewBody(tabs[3], Period::Week, "sheva", "2026-12-03", "", 10, 0));
    CHECK(shortTab["p_period"] == "week");
    CHECK(shortTab["p_length"] == "short");
    CHECK(shortTab["p_players"] == 1);
    CHECK(shortTab["p_endless"] == false);
    CHECK(shortTab["p_character"] == "sheva");
    CHECK_FALSE(shortTab.contains("p_player"));
    CHECK_FALSE(shortTab.contains("p_around"));
    const auto endless = nlohmann::json::parse(ViewBody(tabs[6], Period::All, "", "2026-12-03", "", 10, 0));
    CHECK(endless["p_period"] == "all");
    CHECK_FALSE(endless.contains("p_online"));  // the solo boards: every run, as before
    CHECK_FALSE(endless.contains("p_by_arenas"));
    CHECK(endless["p_endless"] == true);
    // Y goes round the three.
    CHECK(NextPeriod(Period::Today) == Period::Week);
    CHECK(NextPeriod(Period::Week) == Period::All);
    CHECK(NextPeriod(Period::All) == Period::Today);
    CHECK(PeriodTitle(Period::Week) == "THIS WEEK");
    CHECK(PeriodWords(Period::All) == "all time");
}

TEST_CASE("Enhanced Movement's side: p_em asked for WITH EM and WITHOUT EM, left out for ALL; each row's em; LT goes round", "[leaderboard][emlimits]") {
    // The Enhanced Movement in runs workshop (2026-12-23): "A board of their own: BOARDS gets a WITH EM / WITHOUT EM filter, and
    // each side ranks on its own".
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto tabs = Tabs(shipped.content->economy());
    REQUIRE_FALSE(tabs.empty());
    const auto all = nlohmann::json::parse(ViewBody(tabs[0], Period::Today, "", "2026-12-24", "me", 10, 1));
    CHECK_FALSE(all.contains("p_em"));  // every run, as board_view3 answered
    CHECK_FALSE(nlohmann::json::parse(ViewBody(tabs[0], Period::Today, "", "2026-12-24", "me", 10, 1, EmSide::All)).contains("p_em"));
    const auto with = nlohmann::json::parse(ViewBody(tabs[0], Period::Today, "", "2026-12-24", "me", 10, 1, EmSide::With));
    REQUIRE(with.contains("p_em"));
    CHECK(with["p_em"] == true);
    const auto without = nlohmann::json::parse(ViewBody(tabs[0], Period::Today, "", "2026-12-24", "me", 10, 1, EmSide::Without));
    REQUIRE(without.contains("p_em"));
    CHECK(without["p_em"] == false);
    CHECK(without["p_board"] == "daily");  // the rest as before
    CHECK(without["p_around"] == 1);
    // The chips' order (the workshop's mock: ALL, WITHOUT EM, WITH EM), LT round them; a game's own side.
    CHECK(EmSideTitle(EmSide::All) == "ALL");
    CHECK(EmSideTitle(EmSide::Without) == "WITHOUT EM");
    CHECK(EmSideTitle(EmSide::With) == "WITH EM");
    CHECK(NextEmSide(EmSide::All) == EmSide::Without);
    CHECK(NextEmSide(EmSide::Without) == EmSide::With);
    CHECK(NextEmSide(EmSide::With) == EmSide::All);
    CHECK(OwnEmSide(true) == EmSide::With);
    CHECK(OwnEmSide(false) == EmSide::Without);
    // board_view4's em on each row; an answer without it (or not a boolean) is WITHOUT.
    const auto page = ParsePage(R"([{"place":1,"entries":3,"player":"a","name":"A","total":900,"em":true},
                                   {"place":2,"entries":3,"player":"b","name":"B","total":800,"em":false},
                                   {"place":3,"entries":3,"player":"c","name":"C","total":700},
                                   {"place":4,"entries":3,"player":"d","name":"D","total":600,"em":"yes"}])");
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 4);
    CHECK(page->rows[0].em);
    CHECK_FALSE(page->rows[1].em);
    CHECK_FALSE(page->rows[2].em);
    CHECK_FALSE(page->rows[3].em);
}

TEST_CASE("The player's place: top percent, ordinals, the next place up and the rows around", "[leaderboard]") {
    CHECK(TopPercent(12, 341) == 4);
    CHECK(TopPercent(1, 341) == 1);
    CHECK(TopPercent(341, 341) == 100);
    CHECK(TopPercent(1, 1) == 100);
    CHECK(TopPercent(0, 10) == 0);
    CHECK(TopPercent(3, 0) == 0);
    CHECK(Ordinal(1) == "1st");
    CHECK(Ordinal(2) == "2nd");
    CHECK(Ordinal(3) == "3rd");
    CHECK(Ordinal(4) == "4th");
    CHECK(Ordinal(11) == "11th");
    CHECK(Ordinal(12) == "12th");
    CHECK(Ordinal(13) == "13th");
    CHECK(Ordinal(21) == "21st");
    CHECK(Ordinal(112) == "112th");
    CHECK(Ordinal(123) == "123rd");

    const auto row = [](std::int64_t place, std::string player, std::int64_t total, int arenas) {
        Row r;
        r.place = place;
        r.player = std::move(player);
        r.total = total;
        r.ranked = total;
        r.arenas_cleared = arenas;
        return r;
    };
    Page page;
    page.entries = 341;
    page.rows = {row(1, "a", 82410, 4), row(2, "b", 79955, 4), row(10, "j", 61980, 4), row(11, "k", 61230, 4),
                 row(12, "me", 58630, 4), row(13, "m", 57904, 3)};
    const Row* mine = Mine(page, "me");
    REQUIRE(mine != nullptr);
    CHECK(mine->place == 12);
    CHECK(Mine(page, "nobody") == nullptr);
    CHECK(Mine(page, "") == nullptr);
    const auto up = NextUp(page, *mine);
    REQUIRE(up.has_value());
    CHECK(up->place == 11);
    CHECK(up->points == 2600);
    CHECK_FALSE(NextUp(page, page.rows[0]).has_value());  // first: nobody to chase
    CHECK_FALSE(NextUp(page, page.rows[2]).has_value());  // 10th: places 3 to 9 are not on the page
    const auto around = Around(page, 12, 2);
    REQUIRE(around.size() == 4);
    CHECK(around.front()->place == 10);
    CHECK(around.back()->place == 13);
    // A tie above: places 2, 2, then 4 is the next one under them.
    Page tie;
    tie.rows = {row(1, "a", 900, 4), row(2, "b", 800, 4), row(2, "c", 800, 4), row(4, "me", 500, 2)};
    const auto tieUp = NextUp(tie, tie.rows[3]);
    REQUIRE(tieUp.has_value());
    CHECK(tieUp->place == 2);
    CHECK(tieUp->points == 300);
}

TEST_CASE("A report: what is sent and what its answers mean", "[leaderboard]") {
    Identity who = NewIdentity(Bytes(3));
    const auto body = nlohmann::json::parse(ReportBody(who, 23, "made-up score"));
    CHECK(body["id"] == who.id);
    CHECK(body["secret"] == who.secret);
    CHECK(body["run"] == 23);
    CHECK(body["reason"] == "made-up score");
    CHECK(ReportAnswer(201) == Report::Sent);
    CHECK(ReportAnswer(409) == Report::Already);
    CHECK(ReportAnswer(404) == Report::NotJoined);
    CHECK(ReportAnswer(400) == Report::Refused);
    CHECK(ReportAnswer(410) == Report::Refused);
    CHECK(ReportAnswer(0) == Report::Retry);
    CHECK(ReportAnswer(503) == Report::Retry);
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

TEST_CASE("Online leaderboards: ONLINE and SPLIT SCREEN asked apart, RT's lengths, DAILY FOR TWO's day, each row's pair", "[leaderboard][online_boards]") {
    // The Online leaderboards workshop (2026-12-24, https://claude.ai/artifact/6nfPgj38P1dpLfbMhnbTUn), the user: "I don't see
    // any online leadeboards, please fix"; their picks: ONLINE second, SPLIT SCREEN its own tab, a length chip on RT on the
    // two-player boards, a record whose partner's never comes shown at once, one player in both seats counted once.
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto tabs = Tabs(shipped.content->economy());
    REQUIRE(tabs.size() == 11);
    const Tab& online = tabs[1];
    const Tab& two = tabs[2];
    const Tab& split = tabs[7];
    CHECK((online.online == 1 && online.lengths && !online.coop_daily && online.players == 2));
    CHECK((two.online == 1 && two.coop_daily && two.today && !two.lengths));
    CHECK((split.online == 0 && split.lengths && split.players == 2));
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        if (i != 1 && i != 7 && i < 9) CHECK_FALSE(tabs[i].lengths);  // the solo boards have their own lengths
    }

    // The chips: ALL LENGTHS, each ladder length, ENDLESS.
    const auto chips = LengthChips(shipped.content->economy());
    std::vector<std::string> titles;
    for (const LengthChip& c : chips) titles.push_back(c.title);
    CHECK(titles == std::vector<std::string>{"ALL LENGTHS", "SHORT", "LONG", "MARATHON", "ENDLESS"});

    // ONLINE asks online runs for two (every length, or one chip's); SPLIT SCREEN the others.
    const auto ask = [&](const Tab& tab, const LengthChip* chip) {
        return nlohmann::json::parse(ViewBody(tab, Period::Week, "", "2026-12-24", "me", 10, 1, EmSide::All, chip));
    };
    const auto all = ask(online, nullptr);
    CHECK(all["p_online"] == true);
    CHECK(all["p_players"] == 2);
    CHECK_FALSE(all.contains("p_length"));
    CHECK_FALSE(all.contains("p_endless"));
    CHECK_FALSE(all.contains("p_coop_day"));
    CHECK_FALSE(ask(online, &chips[0]).contains("p_length"));  // ALL LENGTHS
    const auto shortOnline = ask(online, &chips[1]);
    CHECK(shortOnline["p_length"] == "short");
    CHECK(shortOnline["p_endless"] == false);
    const auto endlessSplit = ask(split, &chips[4]);
    CHECK(endlessSplit["p_online"] == false);
    CHECK(endlessSplit["p_endless"] == true);
    CHECK_FALSE(endlessSplit.contains("p_length"));
    // A chip means nothing on a board without lengths.
    CHECK(ask(tabs[3], &chips[2])["p_length"] == "short");
    // DAILY FOR TWO: its day's co-op dailies.
    const auto daily2 = nlohmann::json::parse(ViewBody(two, Period::Today, "", "2026-12-24", "me", 10, 1));
    CHECK(daily2["p_coop_day"] == "2026-12-24");
    CHECK(daily2["p_online"] == true);
    CHECK(daily2["p_board"] == "runs");

    // The chip a run's record is under (from its run's end: "starts on the run's own length").
    RunReceipt r;
    r.board = "runs";
    r.players = 2;
    r.online = true;
    r.length_id = "long";
    CHECK(LengthChipFor(chips, r) == 2);
    r.endless = true;
    r.length_id = "endless";
    CHECK(LengthChipFor(chips, r) == 4);
    r.endless = false;
    r.length_id = "nothing";
    CHECK(LengthChipFor(chips, r) == 0);

    // board_view5's rows: online, and how much of the pair is there.
    const char* body = R"([{"place":1,"entries":3,"player":"p-a","name":"Doro","partner":"p-b","partner_name":"SpiderFudgeX",
      "partner_character":null,"online":true,"pair_state":"lone","total":42081,"ranked":42081},
      {"place":2,"entries":3,"player":"p-c","name":"OsoLibertoso","partner":null,"online":true,"pair_state":"both","total":30000,"ranked":30000},
      {"place":3,"entries":3,"player":"p-d","name":"Couch","partner":null,"online":false,"pair_state":null,"total":1000,"ranked":1000}])";
    const auto page = ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 3);
    CHECK(page->rows[0].Lone());
    CHECK(page->rows[0].online);
    // A lone record is its own player's: the partner it names is not credited with it (the second read, 2026-12-25).
    CHECK(page->rows[0].Played("p-a"));
    CHECK_FALSE(page->rows[0].Played("p-b"));
    Row pair = page->rows[0];
    pair.pair_state = "pair";
    CHECK(pair.Played("p-b"));
    CHECK(page->rows[0].partner == "p-b");
    CHECK(page->rows[0].partner_character.empty());
    CHECK(page->rows[1].BothSeats());
    CHECK(page->rows[1].partner.empty());
    CHECK_FALSE(page->rows[2].online);
    CHECK(page->rows[2].pair_state.empty());
}
