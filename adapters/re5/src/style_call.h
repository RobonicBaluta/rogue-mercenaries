// Wesker's style calls (the user, 2026-12-03: "I want to have them play when you reach a new level, going up from D it
// sounds C, going down from C it sounds D, they should cut eachother midphrase if you get a better and worse all the time
// ... I want the single words also change the graphics to unveil the word ... (it dissapears afterwards)", "in style mode
// only"; the preview https://claude.ai/artifact/K8FzqtDN6BrxyJSRwExZkY; the user's pick of its three: "stamp"): each change
// of the style gauge's letter within a stage calls its word, the newest call cutting the one before; as his voice starts
// the whole word lands on the letter's slab (from 1.45 times its size, white turning to ink, the slab shaking), holds a
// moment, then folds back to the letter.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rmre5::stylecall {

inline constexpr std::string_view kWords[5] = {"DISAPPOINTING!", "CHRIIIS!", "BETTER!", "ARROGANT!", "SATURATION!"};
inline constexpr double kHold = 0.35;   // the whole word stays this long after its clip
inline constexpr double kFold = 0.18;   // then folds back to the letter in this
inline constexpr double kStamp = 0.16;  // the word lands over this
inline constexpr double kShake = 0.18;  // and the slab shakes for this
inline constexpr float kStampFrom = 1.45f;  // the word's size as it lands, times its own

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

/// The word at `now`: whether it has landed (as his voice starts; before, the letter alone), how far its landing has gone
/// (0 just landed .. 1 settled), the slab's shake (game units), and how far the whole has folded back (0 open .. 1 the letter
/// alone). Inactive with no call or once it is over.
struct Reveal {
    bool active = false;
    bool landed = false;
    float land = 1.0f;
    float shakeX = 0.0f, shakeY = 0.0f;
    float fold = 0.0f;
};

/// The landing word's size, times its own: from kStampFrom down past 1 a little, then settled (an ease out with overshoot).
inline float StampScale(float land) {
    const float t = std::clamp(land, 0.0f, 1.0f) - 1.0f;
    const float c1 = 1.70158f, c3 = c1 + 1.0f;
    const float eased = 1.0f + c3 * t * t * t + c1 * t * t;
    return kStampFrom - (kStampFrom - 1.0f) * eased;
}

inline Reveal RevealAt(const State& s, const Clip& c, double now) {
    Reveal r;
    if (s.calling < 0 || s.calling > 4) return r;
    const double age = now - s.at;
    const double end = c.length + kHold;
    if (age < 0.0 || age >= end + kFold) return r;
    r.active = true;
    if (age >= end) {
        r.landed = true;
        r.fold = static_cast<float>((age - end) / kFold);
        return r;
    }
    if (age < c.on) return r;  // the letter alone until his voice
    r.landed = true;
    const double since = age - c.on;
    r.land = static_cast<float>(std::clamp(since / kStamp, 0.0, 1.0));
    if (since < kShake) {
        // The preview's shake: (2, -1) at a quarter, (-2, 1) at a half, (1, 0) at three quarters, still at the ends.
        static constexpr float kX[5] = {0.0f, 2.0f, -2.0f, 1.0f, 0.0f}, kY[5] = {0.0f, -1.0f, 1.0f, 0.0f, 0.0f};
        const double at = since / kShake * 4.0;
        const int i = std::clamp(static_cast<int>(at), 0, 3);
        const float f = static_cast<float>(at - i);
        r.shakeX = kX[i] + (kX[i + 1] - kX[i]) * f;
        r.shakeY = kY[i] + (kY[i + 1] - kY[i]) * f;
    }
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
