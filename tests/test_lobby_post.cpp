// Public Rogue lobbies on the leaderboards' server (adapters/re5/src/lobby_post.h; desk online-2, the Online: The Next Things
// workshop, 2026-12-19, F1 "post"): the host's "up" and "down" calls, ONLINE CO-OP's count, and the name only with the host's OK.
// Better join (the Better join workshop, 2026-12-24): LB POST ON DISCORD's push, FRIENDS ONLY, the host's id, the JOIN link and
// the "clicked" ask.
#include <catch_amalgamated.hpp>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/lobby_post.h"

namespace lp = rmre5::lobbypost;

namespace {
lp::Lobby Hosted(std::uint64_t id = 109775242883467522ULL) {
    lp::Lobby l;
    l.id = id;
    l.build = "302E332E3968-302E332E3968-" + std::string(64, 'A');  // as the game makes it: capitals
    l.version = "0.3.9h";
    l.test = true;
    l.stage = 0;
    l.arenas = 8;
    l.ascension = 2;
    l.wear = "chris/chris_bsaa";
    l.name = "Host 1";
    return l;
}
nlohmann::json Body(const lp::Poster::Call& c) { return nlohmann::json::parse(c.body); }
}  // namespace

TEST_CASE("a public host's lobby goes up, every 60 s and at once on a change, and down when it ends", "[online][lobby-post]") {
    lp::Poster poster;
    auto lobby = Hosted();
    lobby.consent = lp::Consent::Name;
    auto call = poster.Tick(0.0, lobby);
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Up);
    const auto up = Body(*call);
    CHECK(up["action"] == "up");
    CHECK(up["lobby"] == "109775242883467522");
    CHECK(up["state"] == "open");
    CHECK(up["post"] == true);
    CHECK(up["name"] == "Host 1");
    const std::string token = up["token"];
    CHECK(token.size() == 32);
    CHECK(token.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK_FALSE(poster.Tick(1.0, lobby));  // waits for the answer
    poster.Answered(*call, 200);
    CHECK_FALSE(poster.Tick(30.0, lobby));  // nothing changed: the next in 60 s
    call = poster.Tick(60.0, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["token"] == token);  // the same lobby keeps its token
    poster.Answered(*call, 200);
    lobby.state = lp::State::Full;  // a partner came in
    CHECK_FALSE(poster.Tick(62.0, lobby));  // a change goes at most every 5 s
    call = poster.Tick(65.0, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["state"] == "full");
    poster.Answered(*call, 200);
    lobby.state = lp::State::Playing;
    lobby.arena = 3;
    call = poster.Tick(70.0, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["state"] == "playing");
    CHECK(Body(*call)["arena"] == 3);
    poster.Answered(*call, 200);
    call = poster.Tick(80.0, std::nullopt);  // the lobby ended
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Down);
    CHECK(Body(*call)["action"] == "down");
    CHECK(Body(*call)["token"] == token);
    poster.Answered(*call, 200);
    CHECK_FALSE(poster.Tick(200.0, std::nullopt));
}

// Project Bingo online (2026-12-25, the user's "browse"): the host's version for the bot's card.
TEST_CASE("the host's Project Bingo version rides the up for the bot's card; a change goes at once", "[online][lobby-post][online_bingo]") {
    lp::Poster poster;
    auto lobby = Hosted();
    lobby.consent = lp::Consent::Anon;
    auto call = poster.Tick(0.0, lobby);
    REQUIRE(call);
    CHECK_FALSE(Body(*call).contains("bingo"));  // none: an older server's body as it was
    poster.Answered(*call, 200);
    lobby.bingo = "V3";  // the host turned Project Bingo on
    call = poster.Tick(6.0, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["bingo"] == "V3");
    poster.Answered(*call, 200);
    lobby.bingo.clear();  // and off again: the tag goes
    call = poster.Tick(12.0, lobby);
    REQUIRE(call);
    CHECK_FALSE(Body(*call).contains("bingo"));
}

TEST_CASE("another lobby ends the old one first and gets a token of its own", "[online][lobby-post]") {
    lp::Poster poster;
    auto call = poster.Tick(0.0, Hosted(1000000000000000001ULL));
    REQUIRE(call);
    const std::string first = Body(*call)["token"];
    poster.Answered(*call, 200);
    call = poster.Tick(10.0, Hosted(1000000000000000002ULL));
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Down);
    CHECK(Body(*call)["lobby"] == "1000000000000000001");
    poster.Answered(*call, 200);
    call = poster.Tick(11.0, Hosted(1000000000000000002ULL));
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Up);
    CHECK(Body(*call)["token"] != first);
}

TEST_CASE("a name goes only with the host's OK to post it with their name", "[online][lobby-post]") {
    for (const auto consent : {lp::Consent::Ask, lp::Consent::Anon, lp::Consent::Off, lp::Consent::Name}) {
        auto lobby = Hosted();
        lobby.consent = consent;
        const auto up = nlohmann::json::parse(lp::UpBody(lobby, lp::NewToken()));
        CHECK(up.contains("name") == (consent == lp::Consent::Name));
        CHECK(up["post"] == (consent == lp::Consent::Name || consent == lp::Consent::Anon));
    }
    for (const auto consent : {lp::Consent::Ask, lp::Consent::Name, lp::Consent::Anon, lp::Consent::Off})
        CHECK(lp::ConsentOf(lp::Key(consent)) == consent);
    CHECK(lp::ConsentOf("") == lp::Consent::Ask);
    CHECK(lp::ConsentOf("nonsense") == lp::Consent::Ask);
}

TEST_CASE("a lobby the server refuses waits 5 minutes; no answer lets the next call go", "[online][lobby-post]") {
    lp::Poster poster;
    auto call = poster.Tick(0.0, Hosted());
    REQUIRE(call);
    const std::string token = Body(*call)["token"];
    poster.Answered(*call, 403);
    CHECK_FALSE(poster.Tick(100.0, Hosted()));
    CHECK_FALSE(poster.Tick(lp::kRefusedFor - 1.0, Hosted()));
    call = poster.Tick(lp::kRefusedFor + 1.0, Hosted());  // the other token's row may be swept by now
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Up);
    CHECK(Body(*call)["token"] == token);
    lp::Poster quiet;
    call = quiet.Tick(0.0, Hosted());
    REQUIRE(call);
    CHECK_FALSE(quiet.Tick(30.0, Hosted()));
    CHECK_FALSE(quiet.Tick(lp::kAnswerWait + 1.0, Hosted()));  // the answer never came: the next goes on time
    CHECK(quiet.Tick(lp::kUpEvery, Hosted()));
}

TEST_CASE("ONLINE CO-OP's count: asked as it shows, again every 30 s, shown for 90 s", "[online][lobby-post]") {
    lp::Counter counter;
    const std::string build = Hosted().build;
    CHECK_FALSE(counter.Tick(0.0, false, build));
    auto ask = counter.Tick(0.0, true, build);
    REQUIRE(ask);
    CHECK(nlohmann::json::parse(*ask)["action"] == "count");
    CHECK(nlohmann::json::parse(*ask)["build"] == build);
    CHECK_FALSE(counter.Tick(5.0, true, build));
    CHECK(counter.Answered(5.0, 200, R"({"ok":true,"hosts":3,"joinable":2,"playing":1,"versions":{"0.3.9h":2,"0.3.9g":1}})"));
    const auto shown = counter.Shown(10.0);
    REQUIRE(shown);
    CHECK(shown->hosts == 3);
    CHECK(shown->joinable == 2);
    CHECK(lp::QuickJoinDetail(*shown) == "2 HOSTS NOW");
    CHECK(lp::BrowseDetail(*shown) == "3 HOSTING");
    CHECK(lp::QuickJoinDetail({1, 1, 0}) == "1 HOST NOW");
    CHECK_FALSE(counter.Tick(20.0, true, build));
    CHECK(counter.Tick(30.0, true, build));
    CHECK_FALSE(counter.Answered(31.0, 0, ""));  // no answer: the last count stays
    CHECK(counter.Shown(40.0));
    CHECK_FALSE(counter.Shown(5.0 + lp::kCountShown + 1.0));
    CHECK_FALSE(lp::ParseCounts(R"({"ok":false})"));
    CHECK_FALSE(lp::ParseCounts("not json"));
    CHECK(lp::ParseCounts(R"({"ok":true,"hosts":1,"joinable":5})")->joinable == 1);  // never more joinable than hosts
}

TEST_CASE("the same lobby back after its down keeps its token, so a down the server never got is no refusal", "[online][lobby-post]") {
    lp::Poster poster;
    auto call = poster.Tick(0.0, Hosted());
    REQUIRE(call);
    const std::string token = Body(*call)["token"];
    poster.Answered(*call, 200);
    call = poster.Tick(10.0, std::nullopt);  // the lobby ended: its down (lost on the way)
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Down);
    CHECK(Body(*call)["token"] == token);
    poster.Answered(*call, 0);
    call = poster.Tick(20.0, Hosted());  // the same lobby again
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Up);
    CHECK(Body(*call)["token"] == token);
}

namespace {
constexpr char kHostId[] = "76561198000000001";  // an individual Steam account's id (top half 0x01100001)
}  // namespace

TEST_CASE("LB posts any hosted lobby: FRIENDS ONLY and DISCORD LOBBIES OFF too, the name only WITH MY NAME", "[online][lobby-post]") {
    for (const auto consent : {lp::Consent::Ask, lp::Consent::Anon, lp::Consent::Off, lp::Consent::Name}) {
        auto lobby = Hosted();
        lobby.consent = consent;
        lobby.host = kHostId;
        lobby.listed = false;
        // Not pressed: posted only with DISCORD LOBBIES' yes, and the host's id only with a post.
        auto up = nlohmann::json::parse(lp::UpBody(lobby, lp::NewToken()));
        const bool yes = consent == lp::Consent::Name || consent == lp::Consent::Anon;
        CHECK(up["post"] == yes);
        CHECK(up["listed"] == false);
        CHECK(up.contains("host") == yes);
        CHECK_FALSE(up.contains("push"));
        // Pressed: posted whatever it says; the name still only WITH MY NAME.
        lobby.pressed = true;
        up = nlohmann::json::parse(lp::UpBody(lobby, lp::NewToken(), true));
        CHECK(up["post"] == true);
        CHECK(up["host"] == kHostId);
        CHECK(up["push"] == true);
        CHECK(up.contains("name") == (consent == lp::Consent::Name));
    }
    // An id that is not a person's never goes (the server would refuse the push).
    auto lobby = Hosted();
    lobby.pressed = true;
    for (const char* bad : {"", "7656119800000000", "765611980000000012", "12345678901234567", "7656119800000000x"}) {
        lobby.host = bad;
        const auto up = nlohmann::json::parse(lp::UpBody(lobby, lp::NewToken(), true));
        CHECK_FALSE(up.contains("host"));
        CHECK_FALSE(up.contains("push"));
    }
    CHECK(lp::JoinLink("thnvcpqrmradrzxktisc.supabase.co", 109775242883467522ULL) ==
          "https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/lobbies?join=109775242883467522");
}

TEST_CASE("LB's push goes at once, then waits for the server's again; the seat's line counts both", "[online][lobby-post]") {
    lp::Poster poster;
    auto lobby = Hosted();
    lobby.host = kHostId;
    auto call = poster.Tick(0.0, lobby);  // DISCORD LOBBIES not answered: up, not posted
    REQUIRE(call);
    CHECK(Body(*call)["post"] == false);
    CHECK_FALSE(call->push);
    poster.Answered(*call, 200, R"({"ok":true,"hosts":1,"joinable":1})", 0.5);
    CHECK_FALSE(poster.Tick(2.0, lobby));
    // LB at 2.0: pressed, then pushed at once (no 5 s wait for a change).
    lobby.pressed = true;
    CHECK(poster.Push(2.0, lobby.id));
    CHECK_FALSE(poster.Push(2.0, lobby.id));  // one on its way already
    CHECK(poster.PushOf(lobby.id).sending);
    CHECK(lp::PushLine(poster.PushOf(lobby.id), 2.0) == "POSTING...");
    call = poster.Tick(2.5, lobby);
    REQUIRE(call);
    CHECK(call->push);
    CHECK(Body(*call)["push"] == true);
    CHECK(Body(*call)["post"] == true);
    poster.Answered(*call, 200, R"({"ok":true,"hosts":1,"joinable":1,"push":{"pushed":true,"ping":true,"again":120}})", 3.0);
    auto view = poster.PushOf(lobby.id);
    CHECK_FALSE(view.sending);
    CHECK(view.pinged);
    CHECK(view.postedAt == 3.0);
    CHECK(lp::PushLine(view, 45.0) == "POSTED 0:42 AGO   AGAIN IN 1:18");
    CHECK_FALSE(lp::PushReady(view, 45.0));
    CHECK_FALSE(poster.Push(45.0, lobby.id));  // LB before the 2 minutes: nothing goes
    // The next ups are plain ones (still posted: pressed stays for the lobby's life).
    call = poster.Tick(70.0, lobby);
    REQUIRE(call);
    CHECK_FALSE(call->push);
    CHECK_FALSE(Body(*call).contains("push"));
    CHECK(Body(*call)["post"] == true);
    poster.Answered(*call, 200, R"({"ok":true,"hosts":1,"joinable":1})", 70.5);
    CHECK(poster.PushOf(lobby.id).postedAt == 3.0);  // a plain up's answer changes nothing
    // After 2 minutes LB posts again; the server may still say "again in 5" (its clock): the seat counts that.
    CHECK(lp::PushReady(poster.PushOf(lobby.id), 123.0));
    CHECK(lp::PushLine(poster.PushOf(lobby.id), 123.0) == "POSTED 2:00 AGO");
    CHECK(poster.Push(123.0, lobby.id));
    call = poster.Tick(123.5, lobby);
    REQUIRE(call);
    REQUIRE(call->push);
    poster.Answered(*call, 200, R"({"ok":true,"hosts":1,"joinable":1,"push":{"pushed":false,"again":5}})", 124.0);
    view = poster.PushOf(lobby.id);
    CHECK(view.postedAt == 3.0);
    CHECK(lp::PushLine(view, 124.0) == "POSTED 2:01 AGO   AGAIN IN 0:05");
    // Another lobby has its own times.
    CHECK(poster.PushOf(lobby.id + 1).postedAt < 0.0);
}

TEST_CASE("LB's push with no answer, no host id or no lobby lets LB press again", "[online][lobby-post]") {
    lp::Poster poster;
    auto lobby = Hosted();
    lobby.pressed = true;
    lobby.host = kHostId;
    REQUIRE(poster.Push(0.0, lobby.id));
    auto call = poster.Tick(0.0, lobby);
    REQUIRE(call);
    REQUIRE(call->push);
    // No answer in 45 s: LB works again (and the next up goes at its 60 s).
    CHECK_FALSE(poster.Tick(30.0, lobby));
    CHECK(poster.PushOf(lobby.id).sending);
    CHECK_FALSE(poster.Tick(46.0, lobby));
    CHECK(poster.PushOf(lobby.id).failed);
    CHECK_FALSE(poster.PushOf(lobby.id).sending);
    CHECK(lp::PushLine(poster.PushOf(lobby.id), 46.0) == "NOT POSTED: PRESS LB AGAIN");
    call = poster.Tick(61.0, lobby);
    REQUIRE(call);
    CHECK_FALSE(call->push);
    poster.Answered(*call, 200, R"({"ok":true})", 61.5);
    // A refused answer (the server's 400) is no post either.
    REQUIRE(poster.Push(62.0, lobby.id));
    call = poster.Tick(62.0, lobby);
    REQUIRE(call);
    REQUIRE(call->push);
    poster.Answered(*call, 400, R"({"ok":false,"reason":"bad host"})", 62.5);
    CHECK(poster.PushOf(lobby.id).failed);
    CHECK(lp::PushReady(poster.PushOf(lobby.id), 62.5));
    // Without the host's id the push can't go: the up goes plain, LB again.
    lobby.host.clear();
    REQUIRE(poster.Push(63.0, lobby.id));
    call = poster.Tick(68.0, lobby);
    REQUIRE(call);
    CHECK_FALSE(call->push);
    CHECK(poster.PushOf(lobby.id).failed);
    poster.Answered(*call, 200, R"({"ok":true})", 68.5);
    // No lobby to post (it ended): the press is dropped with it.
    lobby.host = kHostId;
    REQUIRE(poster.Push(69.0, lobby.id));
    call = poster.Tick(69.0, std::nullopt);
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Down);
    CHECK_FALSE(poster.PushOf(lobby.id).sending);
    poster.Answered(*call, 200, R"({"ok":true,"gone":true})", 69.5);
}

TEST_CASE("LB pressed in a new lobby while the old one's down still has to go is kept for the new one", "[online][lobby-post]") {
    lp::Poster poster;
    auto old = Hosted();
    old.host = kHostId;
    auto call = poster.Tick(0.0, old);
    REQUIRE(call);
    poster.Answered(*call, 200, R"({"ok":true})", 0.5);
    auto fresh = Hosted(old.id + 1);
    fresh.host = kHostId;
    fresh.pressed = true;
    REQUIRE(poster.Push(10.0, fresh.id));  // pressed at once in the new lobby
    call = poster.Tick(10.0, fresh);
    REQUIRE(call);
    CHECK(call->kind == lp::Poster::Kind::Down);  // the old one goes first
    CHECK(poster.PushOf(fresh.id).sending);
    poster.Answered(*call, 200, R"({"ok":true,"gone":true})", 10.5);
    call = poster.Tick(11.0, fresh);
    REQUIRE(call);
    CHECK(call->push);
    CHECK(Body(*call)["lobby"] == std::to_string(fresh.id));
}

TEST_CASE("a game Steam started without its lobby asks which lobby a JOIN link sent it to", "[online][lobby-post]") {
    CHECK(nlohmann::json::parse(lp::ClickedBody()) == nlohmann::json{{"action", "clicked"}});
    CHECK(lp::ParseClicked(R"({"ok":true,"lobby":"109775242883467522"})") == 109775242883467522ULL);
    CHECK(lp::ParseClicked(R"({"ok":true,"lobby":null})") == 0);
    CHECK(lp::ParseClicked(R"({"ok":false,"lobby":"109775242883467522"})") == 0);
    CHECK(lp::ParseClicked(R"({"ok":true,"lobby":"76561198000000001"})") == 0);  // a person, not a lobby
    CHECK(lp::ParseClicked(R"({"ok":true,"lobby":"99999999999999999999"})") == 0);
    CHECK(lp::ParseClicked(R"({"ok":true,"lobby":109775242883467522})") == 0);  // the server sends a string
    CHECK(lp::ParseClicked("not json") == 0);
}

TEST_CASE("an arriving guest refreshes the group seat count before the host closes the room", "[online][lobby-post]") {
    lp::Poster poster;
    auto lobby = Hosted();
    lobby.capacity = 4;
    lobby.members = 2;
    auto call = poster.Tick(0, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["capacity"] == 4);
    CHECK(Body(*call)["members"] == 2);
    poster.Answered(*call, 200);
    lobby.members = 3;
    call = poster.Tick(6, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["members"] == 3);
    CHECK(Body(*call)["state"] == "open");
    poster.Answered(*call, 200);
    lobby.state = lp::State::Full;
    call = poster.Tick(12, lobby);
    REQUIRE(call);
    CHECK(Body(*call)["members"] == 3);
    CHECK(Body(*call)["state"] == "full");
}
