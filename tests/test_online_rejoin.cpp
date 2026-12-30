// One-press rejoin after a stop or a drop (the Online: The Next Level workshop, N5 "press", 2026-12-10): the rejoin lobby's
// build value and its check, when a landing in ONLINE CO-OP hosts or searches by itself, the partner's five-minute wait, the
// lobby's READY by itself, and the card the partner sees (WAITING FOR, REJOIN, NOT NOW).
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_handshake_codec.h"
#include "../adapters/re5/src/online_lobby_screen.h"
#include "../adapters/re5/src/online_rejoin.h"

using namespace rmre5;
namespace rj = rmre5::online_rejoin;

namespace {

std::string RealTag() {
    online::Identity id;
    id.modVersion = "0.3.7d";
    id.adapterVersion = "re5-11465250-a1";
    id.configSha256 = std::string(64, 'C');
    return netprobe::wire::LobbyCompatibilityTag(id);
}

rj::Stop Kept(bool host, double at = 100.0, std::uint64_t run = 77) { return rj::Stop{true, at, run, host, false}; }

rj::LandingView AtMenu(bool host, double shownFor = 2.0, std::uint64_t run = 77) {
    rj::LandingView v;
    v.menuShown = true;
    v.shownFor = shownFor;
    v.entryIdle = true;
    v.keptRun = true;
    v.keptId = run;
    v.keptHost = host;
    v.flowAvailable = true;
    return v;
}

rj::Card PartnerCard() {
    rj::Card c;
    c.host = false;
    c.name = "ROBONIC";
    c.arena = "ARENA 3";
    c.team = "HUNK + KRAUSER";
    c.secondsLeft = 272;
    return c;
}

}  // namespace

TEST_CASE("The rejoin lobby's build value is the run's own, so only its partner's search lists it", "[online-rejoin]") {
    const std::string tag = RealTag();
    REQUIRE_FALSE(tag.empty());
    const std::string mine = rj::RejoinTag(tag, 0x0123456789ABCDEFull);
    CHECK(mine == tag + "-0123456789ABCDEF");
    CHECK(mine != tag);                                            // plain Browse Hosts and Quick Join never list it
    CHECK(rj::RejoinTag(tag, 0x0123456789ABCDEEull) != mine);     // nor does another run's rejoin search
    CHECK(rj::RejoinTag(tag, 0x0123456789ABCDEFull) == mine);     // both games make the same value from the run's id
    for (const char c : mine) CHECK(((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || c == '-'));
    CHECK(rj::RejoinTag(tag, 1) == tag + "-0000000000000001");  // always 16 digits: no run's value begins another's
    // No identity: no value (the search and the lobby refuse it, as before); no run: the plain tag.
    CHECK(rj::RejoinTag("", 77).empty());
    CHECK(rj::RejoinTag(tag, 0) == tag);
}

TEST_CASE("Back in ONLINE CO-OP the host's game hosts the kept run and the partner's searches", "[online-rejoin]") {
    const double now = 110.0;
    CHECK(rj::OnLanding(Kept(true), AtMenu(true), now) == rj::Landing::Host);
    CHECK(rj::OnLanding(Kept(false), AtMenu(false), now) == rj::Landing::Search);

    // Not yet: the menu still coming, only just shown, or an entry still under way.
    auto v = AtMenu(true);
    v.menuShown = false;
    CHECK(rj::OnLanding(Kept(true), v, now) == rj::Landing::Wait);
    CHECK(rj::OnLanding(Kept(true), AtMenu(true, 0.4), now) == rj::Landing::Wait);
    v = AtMenu(true);
    v.entryIdle = false;
    CHECK(rj::OnLanding(Kept(true), v, now) == rj::Landing::Wait);

    // Nothing by itself: no stop, SAVE AND LEAVE, a landing long after, or not the run that stopped.
    CHECK(rj::OnLanding(rj::Stop{}, AtMenu(true), now) == rj::Landing::Forget);
    auto left = Kept(true);
    left.leftByChoice = true;
    CHECK(rj::OnLanding(left, AtMenu(true), now) == rj::Landing::Forget);
    CHECK(rj::OnLanding(Kept(true, 100.0), AtMenu(true), 100.0 + rj::kLandingWindowSeconds + 1.0) == rj::Landing::Forget);
    v = AtMenu(true);
    v.keptRun = false;  // banked (a wipe, the run's end) or abandoned
    CHECK(rj::OnLanding(Kept(true), v, now) == rj::Landing::Forget);
    CHECK(rj::OnLanding(Kept(true), AtMenu(true, 2.0, 78), now) == rj::Landing::Forget);  // another run's checkpoint
    CHECK(rj::OnLanding(Kept(true), AtMenu(false), now) == rj::Landing::Forget);          // the roles do not match
    v = AtMenu(false);
    v.flowAvailable = false;
    CHECK(rj::OnLanding(Kept(false), v, now) == rj::Landing::Forget);
}

TEST_CASE("The partner waits up to five minutes, searching again while the list is empty", "[online-rejoin]") {
    using rj::Seen;
    using rj::Step;
    rj::Wait w;
    w.Start(1000.0);
    CHECK(w.SecondsLeft(1000.0) == 300);
    CHECK(w.SecondsLeft(1060.5) == 240);
    CHECK(w.SecondsLeft(1400.0) == 0);

    CHECK(w.Next(Seen::Searching, 1001.0) == Step::Wait);
    CHECK(w.Next(Seen::Empty, 1002.0) == Step::Refresh);
    CHECK(w.Next(Seen::Empty, 1004.0) == Step::Wait);     // not more often than every 5 s
    CHECK(w.Next(Seen::Empty, 1007.0) == Step::Refresh);
    CHECK(w.Next(Seen::Found, 1009.0) == Step::Wait);     // REJOIN (A) waits for the player
    CHECK(w.Next(Seen::Found, 1500.0) == Step::Wait);     // ... even past the five minutes: the host is there
    CHECK(w.Next(Seen::Joining, 1500.0) == Step::Wait);   // a join under way is never cut short
    CHECK(w.Next(Seen::Lobby, 1501.0) == Step::Done);

    SECTION("five minutes without the host") {
        CHECK(w.Next(Seen::Empty, 1300.0) == Step::GiveUp);
        CHECK(w.Next(Seen::Searching, 1300.0) == Step::GiveUp);
        CHECK(w.Next(Seen::Failed, 1300.0) == Step::GiveUp);
    }
    SECTION("a failed search shows a moment, then starts again from ONLINE CO-OP") {
        CHECK(w.Next(Seen::Failed, 1100.0) == Step::Wait);
        CHECK(w.Next(Seen::Failed, 1102.0) == Step::Wait);
        CHECK(w.Next(Seen::Failed, 1103.0) == Step::Cancel);
        CHECK(w.retrying);
        CHECK(w.Next(Seen::Away, 1103.5) == Step::Wait);      // the way back is not the player's B
        CHECK(w.Next(Seen::AtMenu, 1104.0) == Step::Restart);
        CHECK_FALSE(w.retrying);
        CHECK(w.Next(Seen::Away, 1105.0) == Step::NotNow);    // after that, leaving the search is the player's
        w.retrying = true;
        CHECK(w.Next(Seen::AtMenu, 1300.0) == Step::GiveUp);  // the time ran out on the way back
    }
    SECTION("B on the card is NOT NOW") {
        CHECK(w.Next(Seen::Away, 1010.0) == Step::NotNow);
        CHECK(w.Next(Seen::AtMenu, 1010.0) == Step::NotNow);
    }
}

TEST_CASE("A rejoin's lobby goes READY by itself once", "[online-rejoin]") {
    CHECK(rj::AutoReady(true, true, false, false));
    CHECK_FALSE(rj::AutoReady(false, true, false, false));  // any other lobby: the player's own READY
    CHECK_FALSE(rj::AutoReady(true, false, false, false));  // the lobby does not go on with the saved run (yet)
    CHECK_FALSE(rj::AutoReady(true, true, true, false));    // READY already
    CHECK_FALSE(rj::AutoReady(true, true, false, true));    // the player took it back: not again
}

TEST_CASE("The rejoin card's words", "[online-rejoin]") {
    CHECK(rj::ShownName("Robonic", "Sheva", true) == "ROBONIC");
    CHECK(rj::ShownName("", "Sheva Alomar", true) == "SHEVA ALOMAR");
    CHECK(rj::ShownName("", "", true) == "YOUR HOST");
    CHECK(rj::ShownName("", "", false) == "YOUR PARTNER");
    CHECK(rj::Clock(272) == "4:32");
    CHECK(rj::Clock(5) == "0:05");
    CHECK(rj::Clock(300) == "5:00");
    CHECK(rj::Clock(-3) == "0:00");

    const rj::Card card = PartnerCard();
    CHECK(rj::Title(card, false) == "WAITING FOR ROBONIC");
    CHECK(rj::Title(card, true) == "REJOIN ROBONIC'S RUN");
    CHECK(rj::Title(card, true, "Robo Host") == "REJOIN ROBO HOST'S RUN");  // the listed row's name when RE5 shows one
    CHECK(rj::Line(card, false) == "ARENA 3   HUNK + KRAUSER");
    CHECK(rj::Line(card, true) == "ARENA 3   HUNK + KRAUSER   THEY'RE WAITING");
    CHECK(rj::WaitingHelp(card).find("Up to 5 minutes: 4:32 left.") != std::string::npos);
    rj::Card host = card;
    host.host = true;
    host.name = "KRAUSER";
    CHECK(rj::Title(host, false) == "YOUR SAVED RUN");
    CHECK(rj::HostingHelp(host).find("for KRAUSER") != std::string::npos);
    CHECK(rj::StopLine(true) != rj::StopLine(false));
    CHECK(rj::StopLine(true).find("hosts it again") != std::string::npos);
    CHECK(rj::StopLine(false).find("looks for your host") != std::string::npos);
}

TEST_CASE("The partner's screen: WAITING FOR the host, then REJOIN (A) and NOT NOW (B)", "[online-rejoin]") {
    using Phase = autopilot::OnlineEntryPhase;
    const rj::Card card = PartnerCard();
    online_lobby::Browser browser;
    browser.state = online_lobby::State::Searching;

    auto waiting = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser, {}, -1, &card);
    CHECK(waiting.header == "WAITING FOR ROBONIC");
    REQUIRE(waiting.items.size() == 1);
    CHECK(waiting.items[0].key == "back");
    CHECK(waiting.items[0].label == "NOT NOW");
    CHECK(waiting.items[0].button == "B");
    CHECK(waiting.items[0].help.find("4:32 left") != std::string::npos);

    browser.state = online_lobby::State::Browsing;  // the search came back empty: no SEARCH AGAIN, it searches by itself
    auto empty = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser, {}, -1, &card);
    CHECK(empty.header == "WAITING FOR ROBONIC");
    REQUIRE(empty.items.size() == 1);
    CHECK(empty.items[0].key == "back");

    browser.count = 1;
    const std::string name = "Robonic";
    std::copy(name.begin(), name.end(), browser.rows[0].name.begin());
    browser.rows[0].stage = 3;
    auto found = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser, {}, -1, &card);
    CHECK(found.header == "REJOIN ROBONIC'S RUN");
    REQUIRE(found.items.size() == 2);
    CHECK(found.items[0].key == "rejoin");
    CHECK(found.items[0].button == "A");
    CHECK(found.items[0].help.find("THEY'RE WAITING") != std::string::npos);
    CHECK(found.items[1].key == "back");
    CHECK(found.items[1].button == "B");
    CHECK(found.items[1].help.find("CONTINUE ONLINE RUN stays") != std::string::npos);

    browser.state = online_lobby::State::Joining;
    CHECK(online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser, {}, -1, &card).header == "REJOINING");

    auto failed = online_lobby::LobbyScreen(Phase::Failed, 2, false, 0, -1, browser, {}, -1, &card);
    CHECK(failed.header == "NOT REJOINED YET");
    REQUIRE(failed.items.size() == 1);
    CHECK(failed.items[0].key == "back");

    // Without a rejoin the same search is Browse Hosts as before.
    browser.state = online_lobby::State::Browsing;
    browser.count = 0;
    auto browse = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    CHECK(browse.header == "BROWSE HOSTS");
    REQUIRE(browse.items.size() == 2);  // the empty list's HOST PUBLIC and SEARCH NOW (2026-12-10, q-empty)
    CHECK(browse.items[0].key == "hostpublic");
    CHECK(browse.items[1].key == "refresh");
}

TEST_CASE("The host's screen while its lobby of the saved run opens", "[online-rejoin]") {
    using Phase = autopilot::OnlineEntryPhase;
    rj::Card card = PartnerCard();
    card.host = true;
    card.name = "KRAUSER";
    online_lobby::Browser browser;
    const auto opening = online_lobby::LobbyScreen(Phase::Connecting, 3, true, 3, -1, browser, {}, -1, &card);
    CHECK(opening.header == "YOUR SAVED RUN");
    CHECK(opening.empty_help.find("for KRAUSER") != std::string::npos);
    const auto open = online_lobby::LobbyScreen(Phase::WaitingForPartner, 3, true, 3, -1, browser, {}, -1, &card);
    CHECK(open.empty_help.find("KRAUSER's game finds this lobby") != std::string::npos);
}

TEST_CASE("a group needs every distinct seat in this arena, with no refusal", "[online-rejoin]") {
    for (int players : {3, 4}) {
        rj::GroupReplies replies;
        replies.Read("0+74", 75, players);
        replies.Read("4+75", 75, players);
        CHECK(replies.Count() == 0);
        for (int s = players - 1; s >= 1; --s) {
            replies.Read(std::to_string(s) + "+75", 75, players);
            replies.Read(std::to_string(s) + "+75", 75, players);
        }
        CHECK_FALSE(replies.Unanimous(players));
        CHECK(replies.Count() == players - 1);
        replies.Read("0+75", 75, players);
        CHECK(replies.Unanimous(players));
        replies.Read("2-75", 75, players);
        CHECK_FALSE(replies.Unanimous(players));
    }
}
