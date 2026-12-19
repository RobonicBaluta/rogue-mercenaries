// Public Rogue lobbies on the leaderboards' server (adapters/re5/src/lobby_post.h; desk online-2, the Online: The Next Things
// workshop, 2026-12-19, F1 "post"): the host's "up" and "down" calls, ONLINE CO-OP's count, and the name only with the host's OK.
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
