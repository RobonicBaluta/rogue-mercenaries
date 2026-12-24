// When the track in the Mercenaries theme's place has given way (adapters/re5/src/music_handover.h). Chelas's Discord
// report "Game Crashes at arena 6 in Style Mode" (0.3.6e, 2026-12-08) and the user's style run the same night (00:50:32):
// the run's last stage ended, the match was over (the countdown set to 0), and the theme's own numbers went back at once
// under the album song still playing. The game's music decoders faulted 0.17 s later. TarantulaFudge's "Nightmare
// Popokarimu Crashes when loading" (0.3.9k, 2026-12-21, the WANC log): stage 3's time-up jingle opened 0.04 s after the
// match, three times, and counted as two other tracks: the swap under the playing track, the crash 0.44 s later.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/music_handover.h"

using rmre5::music::Handover;
using Open = rmre5::music::Handover::Open;

namespace {
// The game opens each stream three times at once.
Open OpenedThrice(Handover& h, const char* track) {
    const Open first = h.OtherTrackOpened(track);
    CHECK(h.OtherTrackOpened(track) == Open::Ignored);
    CHECK(h.OtherTrackOpened(track) == Open::Ignored);
    return first;
}
}  // namespace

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
    CHECK_FALSE(h.StageSeen(false, 10.5));
    CHECK(h.OtherTrackOpened("sound\\bgm\\oto\\bgm\\bgm\\bgm008") == Open::Ignored);  // a match's own sounds do not count
    CHECK_FALSE(h.GivenWay(500.0));
}

TEST_CASE("a run's end: the last stage's track still plays as the match ends", "[music]") {
    // 00:50:32.134 countdown forced to 0, .139 "match ended", .140 the theme's own numbers back: the crash at .305.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(1000.0, true);
    CHECK_FALSE(h.GivenWay(1000.0));
    CHECK_FALSE(h.GivenWay(1000.17));
    CHECK_FALSE(h.GivenWay(1005.0));
    // The stage closes, then the results screen's track (bgm008) opens: given way at once.
    CHECK(h.StageSeen(false, 1005.0));
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm008") == Open::Counted);
    CHECK(h.GivenWay(1005.4));
    CHECK(h.Others() == 1);
    CHECK(h.SinceEnd(1005.4) == Catch::Approx(5.4));
    CHECK(h.StageGoneAfter() == Catch::Approx(5.0));
}

TEST_CASE("a stage's time-up jingle as the match ends is no other track (2026-12-21's crash)", "[music]") {
    // WANC: 19:00:50.306 "match ended" (stage 3 -> 108, the countdown forced to 0), 50.348 bgm002 (once) opened three
    // times, "0.0 s after the match, 3 other tracks opened: the swap", the crash at 50.789. The stage still stood.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(50.306, true);
    CHECK_FALSE(h.StageSeen(true, 50.348));
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm002") == Open::StageStands);
    CHECK_FALSE(h.GivenWay(50.348));
    CHECK_FALSE(h.GivenWay(50.789));
    CHECK_FALSE(h.GivenWay(54.0));
    CHECK(h.Others() == 0);
    CHECK(h.HeldBack() == 1);
    // As the other stage changes of that session: the players gone 4.5 s on, the results screen's track 0.3 s later.
    CHECK_FALSE(h.StageSeen(true, 54.5));
    CHECK(h.StageSeen(false, 54.85));
    CHECK_FALSE(h.StageSeen(false, 54.9));  // once
    CHECK_FALSE(h.GivenWay(55.0));
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm008") == Open::Counted);
    CHECK(h.GivenWay(55.16));
    CHECK(h.Others() == 1);
    CHECK(h.FirstOther() == "sound\\bgm\\oto\\bgm\\bgm\\bgm008");
    CHECK(h.SinceEnd(55.16) < 7.0);  // the next match began 7.0 to 8.1 s after the match in those logs: still in time
}

TEST_CASE("a campaign area's own track as the match ends is no other track", "[music]") {
    // Cherri's "Sherry's G-virus" (2026-12-10 20:28:04): stage 100 -> 104, a_bgm013 (loops) opened 0.05 s after the match,
    // the swap, the crash 0.53 s later. The sessions that lived on: players gone at 4.5 to 5.3 s, bgm008 or bgm007 next.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(0.0, true);
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\a_bgm\\a_bgm013") == Open::StageStands);
    CHECK_FALSE(h.GivenWay(0.6));
    CHECK(h.StageSeen(false, 5.25));
    // The same area track opened again once its stage has closed counts (it is not the stage's any more).
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\a_bgm\\a_bgm013") == Open::Counted);
    CHECK(h.GivenWay(5.3));
}

TEST_CASE("a stage that closed before the match's end: the first other track gives way", "[music]") {
    // 2026-12-04 18:16:52.919: "probe players count=0" and "match ended" together (left from the pause menu), bgm007 0.2 s on.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(10.0, false);
    CHECK(h.StageGone());
    CHECK_FALSE(h.StageSeen(false, 10.1));  // already closed: nothing new
    CHECK_FALSE(h.GivenWay(10.1));
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm007") == Open::Counted);
    CHECK(h.GivenWay(10.21));
    CHECK(h.StageGoneAfter() == Catch::Approx(0.0));
}

TEST_CASE("thirty seconds after the match with no other track, once its stage has closed", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(100.0, true);
    CHECK(h.StageSeen(false, 104.5));
    CHECK_FALSE(h.GivenWay(129.9));
    CHECK(h.GivenWay(130.0));
    Handover g;  // closed before the match's end (left from the pause menu)
    g.MatchBegan();
    g.MatchEnded(100.0, false);
    CHECK_FALSE(g.GivenWay(129.9));
    CHECK(g.GivenWay(130.0));
}

TEST_CASE("a stage that still stands 30 s after the match never gives way (2026-12-24's crash)", "[music]") {
    // God-Wesker's "not to continue" (0.4.0, an online guest): 16:37:55.933 "match ended" as the trip to Engine Room was armed,
    // the trip stopped in RE5's lobby (16:38:21) with the arena's stage still up, "30.0 s after the match (its stage still up):
    // the swap" at 16:38:25.947, the decoders' crash at 0x00457870 0.24 s later.
    Handover h;
    h.MatchBegan();
    h.MatchEnded(55.933, true);
    CHECK_FALSE(h.StageSeen(true, 81.231));
    CHECK_FALSE(h.GivenWay(85.947));
    CHECK_FALSE(h.GivenWay(86.188));
    CHECK_FALSE(h.GivenWay(600.0));  // however long
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm002") == Open::StageStands);
    CHECK_FALSE(h.GivenWay(700.0));
    // Once it closes: the first other track, or, 30 s gone, once it has stayed closed 2 s (never at the close itself: the
    // swaps after a close came 0.2 to 0.6 s on, as the next track opened).
    CHECK(h.StageSeen(false, 700.5));
    CHECK_FALSE(h.GivenWay(700.5));
    CHECK_FALSE(h.GivenWay(702.4));
    CHECK(h.GivenWay(702.5));
    CHECK(h.StageGoneAfter() == Catch::Approx(700.5 - 55.933));
}

TEST_CASE("a stage seen empty for a moment while it still stands forgets that close", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(0.0, true);
    CHECK(h.StageSeen(false, 40.0));  // one empty read
    CHECK_FALSE(h.StageSeen(true, 40.05));
    CHECK(h.Reopened() == 1);
    CHECK_FALSE(h.StageGone());
    CHECK_FALSE(h.GivenWay(45.0));
    CHECK(h.OtherTrackOpened("sound\\bgm\\oto\\bgm\\bgm\\bgm002") == Open::StageStands);  // not counted: the stage stands
    CHECK_FALSE(h.GivenWay(100.0));
    // The real close: the 2 s from then.
    CHECK(h.StageSeen(false, 100.0));
    CHECK_FALSE(h.GivenWay(101.0));
    CHECK(h.GivenWay(102.0));
    // A track counted: players back on a stage then change nothing (the place gave way already).
    CHECK(OpenedThrice(h, "sound\\bgm\\oto\\bgm\\bgm\\bgm007") == Open::Counted);
    CHECK_FALSE(h.StageSeen(true, 103.0));
    CHECK(h.StageGone());
    CHECK(h.GivenWay(103.0));
    CHECK(h.Reopened() == 1);
    h.MatchBegan();
    CHECK(h.Reopened() == 0);
}

TEST_CASE("the next match starts the wait again", "[music]") {
    Handover h;
    h.MatchBegan();
    h.MatchEnded(0.0, true);
    CHECK(h.OtherTrackOpened("sound\\bgm\\oto\\bgm\\bgm\\bgm002") == Open::StageStands);
    CHECK(h.StageSeen(false, 4.5));
    CHECK(h.OtherTrackOpened("sound\\bgm\\oto\\bgm\\bgm\\bgm008") == Open::Counted);
    CHECK(h.GivenWay(5.0));
    h.MatchBegan();
    CHECK_FALSE(h.GivenWay(6.0));
    CHECK_FALSE(h.StageGone());
    h.MatchEnded(200.0, true);
    CHECK(h.Others() == 0);
    CHECK(h.HeldBack() == 0);
    CHECK_FALSE(h.StageGone());
    CHECK(h.OtherTrackOpened("sound\\bgm\\oto\\bgm\\bgm\\bgm002") == Open::StageStands);  // seen again after the new end
    CHECK_FALSE(h.GivenWay(200.1));
}
