// The Rogue lobby's countdown on the whole screen (adapters/re5/src/lobby_countdown.h; desk countdown, the workshop
// answered 2026-12-25): the host's own count, the guest's from the host's lobby value with its own clock between changes,
// GO and the start, who stopped it, and the sounds each step asks for.
#include <catch_amalgamated.hpp>

#include <vector>

#include "../adapters/re5/src/lobby_countdown.h"

namespace lc = rmre5::lobbycount;
using lc::Phase;
using lc::Sound;
using lc::Who;

namespace {
lc::Facts Host(double now, double since, bool ready = true, int partner = 2) {
    lc::Facts f;
    f.now = now;
    f.host = true;
    f.hostSince = since;
    f.ready = ready;
    f.partner = partner;
    return f;
}
lc::Facts Guest(double now, int published, bool ready = true) {
    lc::Facts f;
    f.now = now;
    f.host = false;
    f.published = published;
    f.ready = ready;
    return f;
}
}  // namespace

TEST_CASE("lobby countdown: the number a count shows", "[lobby_countdown]") {
    CHECK(lc::Left(5.0, 0.0) == 5);
    CHECK(lc::Left(5.0, 0.99) == 5);
    CHECK(lc::Left(5.0, 1.0) == 4);
    CHECK(lc::Left(5.0, 4.5) == 1);
    CHECK(lc::Left(5.0, 5.0) == 0);
    CHECK(lc::Left(5.0, 9.0) == 0);
}

TEST_CASE("lobby countdown: the host counts 5 to 1 with a tick each, then GO and the start", "[lobby_countdown]") {
    lc::Watch w;
    std::vector<int> shown;
    int ticks = 0, gos = 0;
    for (double t = 0.0; t <= 6.5; t += 1.0 / 60.0) {
        const auto s = lc::Advance(w, Host(10.0 + t, 10.0));
        if (s.sound == Sound::Tick) {
            ++ticks;
            shown.push_back(w.shown);
        }
        if (s.sound == Sound::Go) ++gos;
    }
    CHECK(shown == std::vector<int>{5, 4, 3, 2, 1});
    CHECK(ticks == 5);
    CHECK(gos == 1);
    CHECK(w.phase == Phase::Starting);
    const auto look = lc::View(w, 16.0, 5.0, "Grindin", "");
    CHECK(look.top == "STARTING THE ARENA");
    CHECK(look.big == "LOADING");
    CHECK(look.line.empty());
    const auto waiting = lc::View(w, 16.0, 5.0, "Grindin", "Waiting for your partner's character");
    CHECK(waiting.big == "WAITING");
    CHECK(waiting.line == "WAITING FOR YOUR PARTNER'S CHARACTER");
}

TEST_CASE("lobby countdown: what the count draws", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Host(10.0, 10.0));
    lc::Advance(w, Host(12.5, 10.0));
    const auto look = lc::View(w, 12.5, 5.0, "Grindin", "");
    CHECK(look.kind == Phase::Counting);
    CHECK(look.top == "STARTING IN");
    CHECK(look.big == "3");
    CHECK(look.hint);
    CHECK(look.left == Catch::Approx(0.5f));
    CHECK(look.age == Catch::Approx(0.0f));  // 3 appeared on this step
    CHECK(lc::View(w, 12.8, 5.0, "Grindin", "").age == Catch::Approx(0.3f));
    lc::Advance(w, Host(15.2, 10.0));
    const auto go = lc::View(w, 15.2, 5.0, "Grindin", "");
    CHECK(go.kind == Phase::Go);
    CHECK(go.big == "GO");
    CHECK(go.left < 0.0f);
    CHECK_FALSE(go.hint);
}

TEST_CASE("lobby countdown: the host sees who stopped it", "[lobby_countdown]") {
    SECTION("the partner took READY back") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(12.0, 10.0));
        const auto s = lc::Advance(w, Host(12.02, -1.0, true, 0));
        CHECK(s.phaseChanged);
        CHECK(w.phase == Phase::Stopped);
        CHECK(w.who == Who::Partner);
        const auto look = lc::View(w, 12.1, 5.0, "Grindin", "");
        CHECK(look.big == "COUNT STOPPED");
        CHECK(look.line == "GRINDIN UNREADIED");
        lc::Advance(w, Host(13.9, -1.0, true, 0));
        CHECK(w.phase == Phase::Stopped);
        lc::Advance(w, Host(14.1, -1.0, true, 0));
        CHECK(w.phase == Phase::None);
    }
    SECTION("this player took READY back") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(10.3, -1.0, false, 2));
        CHECK(w.phase == Phase::Stopped);
        CHECK(lc::View(w, 10.3, 5.0, "Grindin", "").line == "YOU UNREADIED");
    }
    SECTION("the partner left") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(10.3, -1.0, true, -1));
        CHECK(lc::View(w, 10.3, 5.0, "Grindin", "").line == "GRINDIN LEFT");
    }
    SECTION("after GO, while the start waits") {
        lc::Watch w;
        for (double t = 10.0; t < 17.0; t += 0.1) lc::Advance(w, Host(t, 10.0));
        CHECK(w.phase == Phase::Starting);
        lc::Advance(w, Host(17.05, -1.0, true, 1));
        CHECK(w.phase == Phase::Stopped);
        CHECK(w.who == Who::Partner);
    }
    SECTION("neither (the host removing its partner): quietly") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(10.3, -1.0, true, 2));
        CHECK(w.phase == Phase::None);
    }
    SECTION("the lobby was not driven meanwhile: quietly") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(14.0, -1.0, false, 0));
        CHECK(w.phase == Phase::None);
    }
    SECTION("the name unknown") {
        lc::Watch w;
        lc::Advance(w, Host(10.0, 10.0));
        lc::Advance(w, Host(10.2, -1.0, true, 0));
        CHECK(lc::View(w, 10.2, 5.0, "", "").line == "YOUR PARTNER UNREADIED");
    }
}

TEST_CASE("lobby countdown: a new count after a stop", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Host(10.0, 10.0));
    lc::Advance(w, Host(10.3, -1.0, true, 0));
    REQUIRE(w.phase == Phase::Stopped);
    const auto s = lc::Advance(w, Host(11.5, 11.5));
    CHECK(w.phase == Phase::Counting);
    CHECK(w.shown == 5);
    CHECK(s.sound == Sound::Tick);
}

TEST_CASE("lobby countdown: the start that never came steps aside", "[lobby_countdown]") {
    lc::Watch w;
    for (double t = 10.0; t < 10.0 + 5.0 + lc::kGoSeconds + lc::kStartingGiveUp + 1.0; t += 0.1) lc::Advance(w, Host(t, 10.0));
    CHECK(w.phase == Phase::None);
    lc::Advance(w, Host(40.0, 10.0));
    CHECK(w.phase == Phase::None);  // the same count is not shown again
}

TEST_CASE("lobby countdown: the guest's numbers never skip with the host's value late", "[lobby_countdown]") {
    // The host counts from 10.0; its lobby value reaches the guest 0.4 s late each time, and its 3 never arrives at all.
    const auto published = [](double t) {
        const double host = t - 0.4 - 10.0;
        if (host < 0.0) return 0;
        const int n = lc::Left(5.0, host);
        return n == 3 ? 4 : n;
    };
    lc::Watch w;
    std::vector<int> shown;
    int gos = 0;
    for (double t = 9.0; t <= 17.0; t += 1.0 / 60.0) {
        const auto s = lc::Advance(w, Guest(t, published(t)));
        if (s.sound == Sound::Tick) shown.push_back(w.shown);
        if (s.sound == Sound::Go) ++gos;
    }
    CHECK(shown == std::vector<int>{5, 4, 3, 2, 1});
    CHECK(gos == 1);
    CHECK(w.phase == Phase::Starting);
}

TEST_CASE("lobby countdown: the guest's count follows a change of the host's value", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Guest(1.0, 5));
    REQUIRE(w.shown == 5);
    // This PC's view of the host was a second and a half behind: its 3 re-sets the clock.
    lc::Advance(w, Guest(1.2, 3));
    CHECK(w.shown == 3);
    lc::Advance(w, Guest(2.25, 3));
    CHECK(w.shown == 2);
}

TEST_CASE("lobby countdown: the guest sees how the host's count ended", "[lobby_countdown]") {
    SECTION("at its end: GO") {
        lc::Watch w;
        lc::Advance(w, Guest(1.0, 5));
        for (double t = 1.0; t < 5.7; t += 0.1) lc::Advance(w, Guest(t, lc::Left(5.0, t - 1.0)));
        const auto s = lc::Advance(w, Guest(5.75, 0));
        CHECK(w.phase == Phase::Go);
        CHECK(s.sound == Sound::Go);
    }
    SECTION("taken back by the host") {
        lc::Watch w;
        lc::Advance(w, Guest(1.0, 5));
        lc::Advance(w, Guest(2.5, 4));
        lc::Advance(w, Guest(3.0, 0));
        CHECK(w.phase == Phase::Stopped);
        CHECK(w.who == Who::Partner);
        CHECK(lc::View(w, 3.0, 5.0, "SUPER HOT", "").line == "SUPER HOT UNREADIED");
    }
    SECTION("this player took READY back") {
        lc::Watch w;
        lc::Advance(w, Guest(1.0, 5));
        lc::Advance(w, Guest(1.4, 4, false));
        CHECK(w.phase == Phase::Stopped);
        CHECK(w.who == Who::You);
        // The host's value still says 4, then 0: nothing more until a new count.
        lc::Advance(w, Guest(2.3, 4, false));
        lc::Advance(w, Guest(2.6, 0, true));
        CHECK(w.phase == Phase::Stopped);
        lc::Advance(w, Guest(4.5, 0, true));
        CHECK(w.phase == Phase::None);
        lc::Advance(w, Guest(6.0, 5, true));
        CHECK(w.phase == Phase::Counting);
        CHECK(w.shown == 5);
    }
}

TEST_CASE("lobby countdown: the guest tells the host's late stop from the count's end", "[lobby_countdown]") {
    // The guest's clock starts kGuestLead ahead of the value it saw.
    SECTION("taken back while the host showed 2: COUNT STOPPED, never GO") {
        lc::Watch w;
        int gos = 0;
        for (double t = 1.0; t <= 6.0; t += 1.0 / 60.0) {
            const int value = t < 2.0 ? 5 : t < 3.0 ? 4 : t < 4.0 ? 3 : t < 4.6 ? 2 : 0;  // the host's 0 at 4.6
            const auto s = lc::Advance(w, Guest(t, value));
            if (s.sound == Sound::Go) ++gos;
            if (t >= 4.6 && t < 4.6 + 1.0 / 60.0) {
                CHECK(w.phase == Phase::Stopped);
                CHECK(w.who == Who::Partner);
            }
        }
        CHECK(gos == 0);
    }
    SECTION("the host's 0 half a second before this clock's end: GO") {
        lc::Watch w;
        lc::Advance(w, Guest(1.0, 5));  // this clock: 0.3 s in at 1.0
        for (double t = 1.0; t < 5.2; t += 0.1) lc::Advance(w, Guest(t, 5));
        REQUIRE(w.phase == Phase::Counting);
        const auto s = lc::Advance(w, Guest(5.25, 0));  // 4.55 s in
        CHECK(w.phase == Phase::Go);
        CHECK(s.sound == Sound::Go);
    }
}

TEST_CASE("lobby countdown: a READY taken back and given again between two updates", "[lobby_countdown]") {
    // The host showed 4, its count stopped and began again within half a second: the guest never saw its 0, only a 5.
    const auto value = [](double t) {
        if (t < 1.0) return 0;
        if (t < 2.0) return 5;
        if (t < 2.6) return 4;
        if (t >= 7.6) return 0;
        return lc::Left(5.0, t - 2.6);
    };
    lc::Watch w;
    std::vector<int> shown;
    int gos = 0;
    for (double t = 0.5; t <= 9.0; t += 1.0 / 60.0) {
        const auto s = lc::Advance(w, Guest(t, value(t)));
        if (s.sound == Sound::Tick) shown.push_back(w.shown);
        if (s.sound == Sound::Go) ++gos;
    }
    CHECK(shown == std::vector<int>{5, 4, 5, 4, 3, 2, 1});
    CHECK(gos == 1);
}

TEST_CASE("lobby countdown: a late number after the guest's GO changes nothing", "[lobby_countdown]") {
    lc::Watch w;
    std::vector<int> shown;
    int gos = 0;
    for (double t = 1.0; t <= 7.0; t += 1.0 / 60.0) {
        // The host's updates come slower and slower: its 1 reaches this PC after this PC's own GO.
        const int value = t < 3.0 ? 5 : t < 5.9 ? 4 : t < 6.5 ? 1 : 0;
        const auto s = lc::Advance(w, Guest(t, value));
        if (s.sound == Sound::Tick) shown.push_back(w.shown);
        if (s.sound == Sound::Go) ++gos;
    }
    CHECK(shown == std::vector<int>{5, 4, 3, 2, 1});
    CHECK(gos == 1);
    CHECK(w.phase == Phase::Starting);
}

TEST_CASE("lobby countdown: a new count right after the guest's COUNT STOPPED shows its 5", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Guest(1.0, 5));
    lc::Advance(w, Guest(1.4, 5, false));  // this player's UNREADY
    REQUIRE(w.phase == Phase::Stopped);
    lc::Advance(w, Guest(1.6, 5, true));   // READY again; the host's value has not moved yet
    CHECK(w.phase == Phase::Stopped);
    lc::Advance(w, Guest(1.9, 0, true));   // the host saw the UNREADY
    CHECK(w.phase == Phase::Stopped);
    const auto s = lc::Advance(w, Guest(2.2, 5, true));  // and the READY: a new count, well inside COUNT STOPPED's 2 s
    CHECK(w.phase == Phase::Counting);
    CHECK(w.shown == 5);
    CHECK(s.sound == Sound::Tick);
}

TEST_CASE("lobby countdown: the guest's start that never came steps aside sooner", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Guest(1.0, 5));
    double t = 1.0;
    for (; t < 1.0 + 5.0 + lc::kGoSeconds + 0.5; t += 0.1) lc::Advance(w, Guest(t, 5));
    REQUIRE(w.phase == Phase::Starting);
    for (; t < 1.0 + 5.0 + lc::kGoSeconds + lc::kGuestGiveUp; t += 0.1) lc::Advance(w, Guest(t, 0));
    CHECK(w.phase == Phase::None);
    for (; t < 20.0; t += 0.1) lc::Advance(w, Guest(t, 0));
    CHECK(w.phase == Phase::None);
}

TEST_CASE("lobby countdown: a guest not READY shows no count", "[lobby_countdown]") {
    lc::Watch w;
    lc::Advance(w, Guest(1.0, 5, false));
    CHECK(w.phase == Phase::None);
    lc::Advance(w, Guest(1.5, 5, false));
    CHECK(w.phase == Phase::None);
}
