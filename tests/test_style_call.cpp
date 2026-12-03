// Wesker's style calls (adapters/re5/src/style_call.h; the user, 2026-12-03): every change of the style letter within a
// stage calls its word, up or down, the newest cutting the last; the word stamps down with his voice and folds back.
#include <algorithm>
#include <cstdint>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/style_call.h"

using namespace rmre5::stylecall;

TEST_CASE("each change of letter in a stage calls its word, up or down; a stage's first letter calls nothing", "[stylecall]") {
    State s;
    CHECK(Step(s, 1, 0, 0.0) == -1);  // the stage starts at D: no call
    CHECK(Step(s, 1, 0, 0.5) == -1);
    CHECK(Step(s, 1, 1, 1.0) == 1);   // D to C: "Chriiis!"
    CHECK(Step(s, 1, 1, 1.1) == -1);  // still C
    CHECK(Step(s, 1, 0, 1.2) == 0);   // C to D: "Disappointing!", cutting C mid-word
    CHECK(s.calling == 0);
    CHECK(s.at == Catch::Approx(1.2));
    CHECK(Step(s, 1, 4, 2.0) == 4);   // a jump calls the letter reached
    CHECK(Step(s, 2, 2, 3.0) == -1);  // a new stage takes its letter quietly
    CHECK(s.calling == -1);
    CHECK(Step(s, 2, 1, 3.5) == 1);
}

TEST_CASE("the word stamps down as his voice starts, shakes the slab, holds, folds back, then the letter is alone", "[stylecall]") {
    // The user's pick on the preview, 2026-12-03: "stamp".
    State s;
    Step(s, 7, 1, 0.0);
    Step(s, 7, 0, 10.0);  // DISAPPOINTING!
    const Clip c{1.42, 0.10, 1.11};
    CHECK_FALSE(RevealAt(s, c, 9.0).active);
    Reveal r = RevealAt(s, c, 10.05);
    CHECK(r.active);
    CHECK_FALSE(r.landed);  // the letter alone until his voice
    r = RevealAt(s, c, 10.10 + kStamp * 0.25);
    CHECK(r.landed);
    CHECK(r.land == Catch::Approx(0.25f).margin(0.01f));
    CHECK((r.shakeX != 0.0f || r.shakeY != 0.0f));
    r = RevealAt(s, c, 10.10 + kShake + 0.05);
    CHECK(r.land == Catch::Approx(1.0f));
    CHECK(r.shakeX == 0.0f);
    CHECK(r.shakeY == 0.0f);
    CHECK(r.fold == 0.0f);
    r = RevealAt(s, c, 10.0 + 1.42 + kHold + kFold * 0.5);
    CHECK(r.fold == Catch::Approx(0.5f).margin(0.01f));
    CHECK_FALSE(RevealAt(s, c, 10.0 + 1.42 + kHold + kFold + 0.01).active);
    // A newer call starts its own word at once: its letter alone until his voice.
    Step(s, 7, 1, 10.5);
    r = RevealAt(s, Clip{1.26, 0.02, 0.90}, 10.5);
    CHECK(r.active);
    CHECK_FALSE(r.landed);
}

TEST_CASE("the stamp lands from 1.45 times the word's size, dips just under it, and settles at its own", "[stylecall]") {
    CHECK(StampScale(0.0f) == Catch::Approx(kStampFrom));
    CHECK(StampScale(1.0f) == Catch::Approx(1.0f));
    float lowest = 2.0f;
    for (int i = 0; i <= 100; ++i) lowest = std::min(lowest, StampScale(i / 100.0f));
    CHECK(lowest < 1.0f);
    CHECK(lowest > 0.9f);
}

TEST_CASE("a clip's voice is where its level passes an eighth of the loudest", "[stylecall]") {
    const int rate = 1000;
    std::vector<std::int16_t> pcm(rate, 0);  // one second of silence
    for (int i = 200; i < 600; ++i) pcm[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(i % 2 ? 12000 : -12000);
    const Clip c = ClipOf(pcm.data(), pcm.size(), rate, 1);
    CHECK(c.length == Catch::Approx(1.0));
    CHECK(c.on == Catch::Approx(0.20));
    CHECK(c.off == Catch::Approx(0.60));
    const Clip none = ClipOf(nullptr, 0, rate, 1);
    CHECK(none.length == Catch::Approx(Clip{}.length));
}
