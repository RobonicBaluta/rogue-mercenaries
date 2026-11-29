// The Naira sign drawn by the mod (2026-11-29, the user: "Make naira the actual symbol instead of the name") for an
// overlay font that ends up without U+20A6: no face on the machine had it (a Proton stand-in font, say). An N with two
// bars across it, anti-aliased, into ImGui's 8-bit font atlas; amounts then never show a "?".
#pragma once

#include <algorithm>
#include <cmath>

namespace rmre5::nairaglyph {

struct Box {
    int width = 0, height = 0;  // the painted rectangle
    float left = 0.0f;          // from the pen
    float top = 0.0f;           // from the line's top (the cap height's top: on the baseline)
    float advance = 0.0f;
};

// The glyph's box in a font of `size` pixels whose ascent is `ascent`.
inline Box Measure(float size, float ascent) {
    Box b;
    b.height = std::max(6, static_cast<int>(std::lround(size * 0.70f)));
    b.width = std::max(5, static_cast<int>(std::lround(size * 0.60f)));
    b.left = std::round(std::max(0.0f, size * 0.04f));
    b.top = std::max(0.0f, std::round(ascent - static_cast<float>(b.height)));
    b.advance = b.left + static_cast<float>(b.width) + std::max(1.0f, std::round(size * 0.08f));
    return b;
}

// Paints the sign into `alpha` (`stride` bytes a row) over `width` x `height`, keeping what is brighter there already.
inline void Paint(unsigned char* alpha, int stride, int width, int height) {
    if (!alpha || width <= 0 || height <= 0) return;
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const float stroke = std::max(1.0f, h * 0.13f), bar = std::max(1.0f, h * 0.09f);
    const float bar1 = h * 0.40f, bar2 = h * 0.62f;
    // The diagonal from the left stem's top to the right stem's foot.
    const float ax = stroke * 0.5f, ay = 0.0f, bx = w - stroke * 0.5f, by = h;
    const float dx = bx - ax, dy = by - ay, length = std::sqrt(dx * dx + dy * dy);
    constexpr int kSamples = 4;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int inside = 0;
            for (int j = 0; j < kSamples; ++j) {
                for (int i = 0; i < kSamples; ++i) {
                    const float px = static_cast<float>(x) + (static_cast<float>(i) + 0.5f) / kSamples;
                    const float py = static_cast<float>(y) + (static_cast<float>(j) + 0.5f) / kSamples;
                    const bool stem = px < stroke || px >= w - stroke;
                    const bool diagonal = length > 0.0f && std::fabs((px - ax) * dy - (py - ay) * dx) / length <= stroke * 0.55f;
                    const bool bars = std::fabs(py - bar1) <= bar * 0.5f || std::fabs(py - bar2) <= bar * 0.5f;
                    if (stem || diagonal || bars) ++inside;
                }
            }
            unsigned char& out = alpha[y * stride + x];
            out = std::max<unsigned char>(out, static_cast<unsigned char>(inside * 255 / (kSamples * kSamples)));
        }
    }
}

}  // namespace rmre5::nairaglyph
