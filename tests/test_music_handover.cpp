// When the track in the Mercenaries theme's place has given way (adapters/re5/src/music_handover.h). Chelas's Discord
// report "Game Crashes at arena 6 in Style Mode" (0.3.6e, 2026-12-08) and the user's style run the same night (00:50:32):
// the run's last stage ended, the match was over (the countdown set to 0), and the theme's own numbers went back at once
// under the album song still playing. The game's music decoders faulted 0.17 s later.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/music_handover.h"

using rmre5::music::Handover;

TEST_CASE("the theme's place may change before any match", "[music]") {
    Handover h;
    CHECK(h.GivenWay(0.0));
    CHECK_FALSE(h.MatchOn());
}

TEST_CASE("no change while a match is on", "[music]") {
    Handover h;
    h.MatchBegan();
    CHECK(h.MatchOn());
    CHECK_FALSE(h.GivenWay(10.0));
    h.OtherTrackOpened(11.0);  // a match's own sounds do not count
    CHECK_FALSE(h.GivenWay(500.0));
}

TEST_CASE("a run's end: the last stage's track still plays as the match ends", "[music]") {
    // 00:50:32.134 countdown forced to 0, .139 "match ended", .140 the theme's own numbers back: the crash at .305.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(1000.0);
    CHECK_FALSE(h.GivenWay(1000.0));
    CHECK_FALSE(h.GivenWay(1000.17));
    CHECK_FALSE(h.GivenWay(1005.0));
    // The results screen's track (bgm008), opened three times at once as the game does: given way.
    h.OtherTrackOpened(1005.4);
    CHECK_FALSE(h.GivenWay(1005.4));
    h.OtherTrackOpened(1005.4);
    h.OtherTrackOpened(1005.4);
    CHECK(h.GivenWay(1005.4));
    CHECK(h.Others() == 3);
    CHECK(h.SinceEnd(1005.4) == Catch::Approx(5.4));
}

TEST_CASE("one other track gives way a second after it opens", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(0.0);
    h.OtherTrackOpened(4.8);
    CHECK_FALSE(h.GivenWay(5.7));
    CHECK(h.GivenWay(5.8));
}

TEST_CASE("thirty seconds after the match with no other track", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(100.0);
    CHECK_FALSE(h.GivenWay(129.9));
    CHECK(h.GivenWay(130.0));
}

TEST_CASE("the next match starts the wait again", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(0.0);
    h.OtherTrackOpened(5.0);
    h.OtherTrackOpened(5.0);
    CHECK(h.GivenWay(5.0));
    h.MatchBegan();
    CHECK_FALSE(h.GivenWay(6.0));
    h.MatchEnded(200.0);
    CHECK(h.Others() == 0);
    CHECK_FALSE(h.GivenWay(200.1));
}
