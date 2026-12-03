// Wesker's style calls (the user, 2026-12-03: "I want to have them play when you reach a new level, going up from D it
// sounds C, going down from C it sounds D, they should cut eachother midphrase if you get a better and worse all the time
// ... I want the single words also change the graphics to unveil the word ... (it dissapears afterwards)", "in style mode
// only"; the preview https://claude.ai/artifact/K8FzqtDN6BrxyJSRwExZkY, its "Unroll"): each change of the style gauge's
// letter within a stage calls its word, the newest call cutting the one before; the letter's slab unrolls the word as
// he says it, holds it a moment, then folds back to the letter.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rmre5::stylecall {

inline constexpr std::string_view kWords[5] = {"DISAPPOINTING!", "CHRIIIS!", "BETTER!", "ARROGANT!", "SATURATION!"};
inline constexpr double kHold = 0.35;  // the whole word stays this long after its clip
inline constexpr double kFold = 0.18;  // then folds back to the letter in this
inline constexpr double kGrow = 0.09;  // each letter grows in over this

/// A clip's length and where the voice runs in it (seconds).
struct Clip {
    double length = 1.0;
    double on = 0.05;
    double off = 0.8;
};

/// One stage's calls; `key` names the stage (a new one takes its first letter without a call).
struct State {
    long long key = -1;
    int letter = -1;   // the letter seen last
    int calling = -1;  // the word called last, -1 none
    double at = -100.0;
};

/// Feeds the letter shown at `now`: the letter to call (its word and its clip), or -1.
inline int Step(State& s, long long key, int letter, double now) {
    if (key != s.key) {
        s = State{};
        s.key = key;
        s.letter = letter;
        return -1;
    }
    if (letter == s.letter) return -1;
    s.letter = letter;
    s.calling = letter;
    s.at = now;
    return letter;
}

/// The word at `now`: how many of its characters show, how far the newest has grown in (0..1), and how far the whole has
/// folded back (0 open .. 1 the letter alone). Inactive with no call or once it is over.
struct Reveal {
    bool active = false;
    int shown = 1;
    float grow = 1.0f;
    float fold = 0.0f;
};
inline Reveal RevealAt(const State& s, const Clip& c, double now) {
    Reveal r;
    if (s.calling < 0 || s.calling > 4) return r;
    const double age = now - s.at;
    const int n = static_cast<int>(kWords[s.calling].size());
    const double end = c.length + kHold;
    if (age < 0.0 || age >= end + kFold) return r;
    r.active = true;
    if (age >= end) {
        r.shown = n;
        r.fold = static_cast<float>((age - end) / kFold);
        return r;
    }
    // Character j (1..n-1) comes at on + (off - on) * j / (n - 1): along with his voice; the first is the letter itself.
    const double span = std::max(0.01, c.off - c.on);
    double last = 0.0;
    for (int j = 1; j < n; ++j) {
        const double t = c.on + span * j / (n - 1);
        if (age < t) break;
        r.shown = j + 1;
        last = t;
    }
    r.grow = r.shown == 1 ? 1.0f : static_cast<float>(std::clamp((age - last) / kGrow, 0.0, 1.0));
    return r;
}

/// A clip's timing from its 16-bit samples (`channels` interleaved): its length, and the first and the last 10 ms whose
/// level passes 12% of the loudest's (where the voice runs).
inline Clip ClipOf(const std::int16_t* pcm, std::size_t frames, int rate, int channels) {
    Clip c;
    if (pcm == nullptr || rate <= 0 || channels <= 0 || frames == 0) return c;
    c.length = static_cast<double>(frames) / rate;
    const std::size_t window = std::max<std::size_t>(1, static_cast<std::size_t>(rate) / 100);
    const std::size_t count = frames / window;
    if (count == 0) return c;
    double loudest = 0.0;
    auto level = [&](std::size_t w) {
        double sum = 0.0;
        for (std::size_t f = w * window; f < (w + 1) * window; ++f) {
            for (int ch = 0; ch < channels; ++ch) {
                const double v = pcm[f * static_cast<std::size_t>(channels) + static_cast<std::size_t>(ch)];
                sum += v * v;
            }
        }
        return std::sqrt(sum / static_cast<double>(window * static_cast<std::size_t>(channels)));
    };
    for (std::size_t w = 0; w < count; ++w) loudest = std::max(loudest, level(w));
    if (loudest <= 0.0) return c;
    std::size_t first = count, lastLoud = 0;
    for (std::size_t w = 0; w < count; ++w) {
        if (level(w) > loudest * 0.12) {
            first = std::min(first, w);
            lastLoud = w;
        }
    }
    c.on = static_cast<double>(first) * 0.01;
    c.off = static_cast<double>(lastLoud + 1) * 0.01;
    return c;
}

}  // namespace rmre5::stylecall
