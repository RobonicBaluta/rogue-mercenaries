// The Bonus Time hourglasses' signs (hourglass_signs.h; the user's Hourglass pointer answers, 2026-12-18,
// https://claude.ai/artifact/2dj9tPQaDJmSW9zWuC3LK4): hidden while you fight (an enemy within 8 m, a hit either way in the last
// 4 s) and while a card runs, a fade in and out, the arrow until the hourglass was seen once, and MOD SETTINGS' HOURGLASS SIGNS.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/hourglass_signs.h"

using namespace rmre5;
using Catch::Approx;

namespace {

// `seconds` of frames at 60 a second from `now`, wanting the signs or not; the time after.
double Frames(hgsigns::Viewer& v, const hgsigns::Rules& r, bool wanted, double now, double seconds) {
    const double end = now + seconds;
    for (; now < end - 1e-9; now += 1.0 / 60.0) hgsigns::Fade(v, wanted, r, hgsigns::Step(v, now));
    hgsigns::Fade(v, wanted, r, hgsigns::Step(v, end));
    return end;
}

}  // namespace

TEST_CASE("HOURGLASS SIGNS: AFTER FIGHTS from the start, its words saved and read back", "[hourglass-signs]") {
    CHECK(hgsigns::kDefault == hgsigns::kAfterFights);
    for (const int mode : {hgsigns::kAfterFights, hgsigns::kAlways, hgsigns::kOff}) {
        CHECK(hgsigns::FromKey(hgsigns::Key(mode), hgsigns::kOff == mode ? hgsigns::kAlways : hgsigns::kOff) == mode);
    }
    CHECK(std::string(hgsigns::Value(hgsigns::kAfterFights)) == "AFTER FIGHTS");
    CHECK(std::string(hgsigns::Value(hgsigns::kAlways)) == "ALWAYS");
    CHECK(std::string(hgsigns::Value(hgsigns::kOff)) == "OFF");
    // A file from before (no word) or a word it does not know: what it had, the default when that is out of range.
    CHECK(hgsigns::FromKey("", hgsigns::kDefault) == hgsigns::kAfterFights);
    CHECK(hgsigns::FromKey("sometimes", hgsigns::kAlways) == hgsigns::kAlways);
    CHECK(hgsigns::FromKey("", 9) == hgsigns::kAfterFights);
    CHECK(hgsigns::Clamp(-1) == hgsigns::kAfterFights);
    CHECK(hgsigns::Clamp(3) == hgsigns::kAfterFights);
}

TEST_CASE("an enemy within 8 m or a hit in the last 4 s is a fight; a moment after, the signs come back", "[hourglass-signs]") {
    const hgsigns::Rules r;
    hgsigns::Viewer v;
    CHECK_FALSE(hgsigns::Fighting(v, r, 10.0));  // nothing yet
    // A Majini walks up: fighting while it is near, and a second after it is gone (no flicker at 8 m).
    v.lastNear = 10.0;
    CHECK(hgsigns::Fighting(v, r, 10.0));
    CHECK(hgsigns::Fighting(v, r, 10.9));
    CHECK_FALSE(hgsigns::Fighting(v, r, 11.02));
    // A hit either way (you shoot one 30 m away, an axe from 20 m hits you): four seconds.
    v.lastHit = 20.0;
    CHECK(hgsigns::Fighting(v, r, 23.9));
    CHECK_FALSE(hgsigns::Fighting(v, r, 24.0));
    // sign_near_seconds 0: fighting only while one is near, not a frame after.
    hgsigns::Rules none = r;
    none.near_seconds = 0.0;
    hgsigns::Viewer w;
    w.lastNear = 50.0;
    CHECK(hgsigns::Fighting(w, none, 50.0));
    CHECK_FALSE(hgsigns::Fighting(w, none, 50.02));
}

TEST_CASE("a pause holds the fight: back from it, the signs still wait out the hit's four seconds", "[hourglass-signs]") {
    const hgsigns::Rules r;
    hgsigns::Viewer v;
    double t = 100.0;
    for (; t < 101.0 - 1e-9; t += 1.0 / 60.0) hgsigns::Step(v, t);
    v.lastHit = 100.0;  // hit at 100, then the game paused at 101 for five seconds
    for (; t < 106.0 - 1e-9; t += 0.5) CHECK(hgsigns::Step(v, t, true) == Approx(0.0));
    hgsigns::Step(v, 106.0, true);
    CHECK(hgsigns::Step(v, 106.0 + 1.0 / 60.0) == Approx(1.0 / 60.0));
    CHECK(hgsigns::Fighting(v, r, 106.0));       // one second of the fight's four went by before the pause
    CHECK(hgsigns::Fighting(v, r, 108.9));
    CHECK_FALSE(hgsigns::Fighting(v, r, 109.1));
    // A load or a menu (no frames drawn for 30 s): only the quarter second counts.
    hgsigns::Viewer m;
    hgsigns::Step(m, 200.0);
    m.lastNear = 200.0;
    hgsigns::Step(m, 230.0);
    CHECK(hgsigns::Fighting(m, r, 230.0));
    CHECK_FALSE(hgsigns::Fighting(m, r, 231.0));
}

TEST_CASE("AFTER FIGHTS hides them in fights and during a card, ALWAYS only during a card, OFF always", "[hourglass-signs]") {
    using hgsigns::Wanted;
    CHECK(Wanted(hgsigns::kAfterFights, false, false));
    CHECK_FALSE(Wanted(hgsigns::kAfterFights, true, false));
    CHECK_FALSE(Wanted(hgsigns::kAfterFights, false, true));  // the quick pick: none while a card runs
    CHECK(Wanted(hgsigns::kAlways, true, false));             // the sign as it was: in fights too
    CHECK_FALSE(Wanted(hgsigns::kAlways, false, true));
    CHECK_FALSE(Wanted(hgsigns::kOff, false, false));
    CHECK(Wanted(99, false, false));  // out of range: the default
}

TEST_CASE("the signs fade in over half a second and out over a quarter", "[hourglass-signs]") {
    const hgsigns::Rules r;
    hgsigns::Viewer v;
    // The first frame has no time before it: nothing yet.
    CHECK(hgsigns::Fade(v, true, r, hgsigns::Step(v, 5.0)) == Approx(0.0));
    double now = Frames(v, r, true, 5.0, 0.25);
    CHECK(v.alpha == Approx(0.5).margin(0.04));
    now = Frames(v, r, true, now, 0.3);
    CHECK(v.alpha == Approx(1.0));
    now = Frames(v, r, false, now, 0.125);
    CHECK(v.alpha == Approx(0.5).margin(0.07));
    now = Frames(v, r, false, now, 0.15);
    CHECK(v.alpha == Approx(0.0));
    // A pause of a minute steps a quarter of a second at most: back from it, no jump to full.
    CHECK(hgsigns::Step(v, now + 60.0) == Approx(0.25));
    CHECK(hgsigns::Fade(v, true, r, 0.25) == Approx(0.5));
    // ALWAYS: the sign as it was, in and out at once; AFTER FIGHTS fades.
    hgsigns::Viewer a;
    CHECK(hgsigns::Alpha(hgsigns::kAlways, a, true, r, 0.0) == Approx(1.0));
    CHECK(hgsigns::Alpha(hgsigns::kAlways, a, false, r, 1.0 / 60.0) == Approx(0.0));
    CHECK(hgsigns::Alpha(hgsigns::kAfterFights, a, true, r, 0.125) == Approx(0.25));
}

TEST_CASE("its arrow points to it until it stood on the screen with its mark for half a second", "[hourglass-signs]") {
    const hgsigns::Rules r;
    hgsigns::Viewer v;
    hgsigns::Viewer::Glass& a = hgsigns::GlassAt(v, {1000.0f, 0.0f, 2000.0f});
    CHECK(hgsigns::Arrow(hgsigns::kAfterFights, a));
    // On the screen while the mark is still fading in (under half): it does not count.
    CHECK_FALSE(hgsigns::NoteOnScreen(a, 0.3, 0.4, r));
    CHECK(a.onScreen == Approx(0.0));
    CHECK_FALSE(hgsigns::NoteOnScreen(a, 1.0, 0.3, r));
    CHECK(hgsigns::NoteOnScreen(a, 1.0, 0.2, r));
    CHECK_FALSE(hgsigns::Arrow(hgsigns::kAfterFights, a));
    CHECK(hgsigns::Arrow(hgsigns::kAlways, a));  // the sign as it was: its arrow every time
    // The same hourglass again (it turns where it stands): the one already seen; another 2 m off is a new one.
    CHECK(hgsigns::GlassAt(v, {1010.0f, 5.0f, 2020.0f}).seen);
    CHECK_FALSE(hgsigns::GlassAt(v, {1200.0f, 0.0f, 2000.0f}).seen);
    CHECK(v.glasses.size() == 2);
}
