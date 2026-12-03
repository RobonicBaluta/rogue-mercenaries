// Wesker's style calls (adapters/re5/src/style_call.h; the user, 2026-12-03): every change of the style letter within a
// stage calls its word, up or down, the newest cutting the last; the word unrolls with his voice and folds back.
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

TEST_CASE("the word unrolls with the voice, holds, folds back, then the letter is alone", "[stylecall]") {
    State s;
    Step(s, 7, 1, 0.0);
    Step(s, 7, 0, 10.0);  // DISAPPOINTING!, 14 characters
    const Clip c{1.42, 0.10, 1.11};
    CHECK_FALSE(RevealAt(s, c, 9.0).active);
    Reveal r = RevealAt(s, c, 10.0);
    CHECK(r.active);
    CHECK(r.shown == 1);  // the letter alone at the call
    r = RevealAt(s, c, 10.0 + 0.10 + (1.11 - 0.10) / 13.0 + 0.01);
    CHECK(r.shown == 2);
    CHECK(r.grow < 1.0f);  // the second character still growing in
    r = RevealAt(s, c, 10.0 + 1.11 + 0.2);
    CHECK(r.shown == 14);  // the whole word by the voice's end
    CHECK(r.grow == Catch::Approx(1.0f));
    CHECK(r.fold == 0.0f);
    r = RevealAt(s, c, 10.0 + 1.42 + kHold + kFold * 0.5);
    CHECK(r.fold == Catch::Approx(0.5f).margin(0.01f));
    CHECK_FALSE(RevealAt(s, c, 10.0 + 1.42 + kHold + kFold + 0.01).active);
    // A newer call starts its own word at once.
    Step(s, 7, 1, 10.5);
    r = RevealAt(s, Clip{1.26, 0.02, 0.90}, 10.5);
    CHECK(r.active);
    CHECK(r.shown == 1);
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
