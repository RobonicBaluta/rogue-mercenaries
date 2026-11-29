#pragma once

// The Samurai Edge's item picture (2026-11-29, the user: "generate for the special weapons ... so we don't get flamethrower
// looking as the gatling"). The game has none (no item box record, nothing in its item sheet), and the mod ships nothing of
// the game: the picture is made when the game runs, from the player's own M92F picture (its base gun): the gun at 90
// percent toward the bottom right, its slide stainless, the mod's own parts drawn over it (configs\charms\
// samurai_edge_parts.png: a compensator on the muzzle and the S.T.A.R.S. star on the grip, original art drawn by
// scripts/samurai_edge_parts.py in the same 102x102 frame). Pure, so the tests run it.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "rm/dxt.h"

namespace rmre5::samurai {

namespace dxt = rm::dxt;

constexpr int kSize = 102;      // an item picture's cut
constexpr float kScale = 0.9f;  // the gun, smaller, toward the bottom right (room for the compensator)
constexpr float kOffset = kSize - kSize * kScale - 2.0f;

// The M92F's slide in its own picture (its 102-pixel frame): the band above the slide and frame's seam.
constexpr float kSlide[][2] = {{2, 8}, {10, 2}, {95, 32}, {95, 42}, {70, 39}, {20, 26}, {4, 20}};

inline bool InSlide(float x, float y) {
    bool inside = false;
    constexpr std::size_t n = sizeof(kSlide) / sizeof(kSlide[0]);
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const float xi = kSlide[i][0], yi = kSlide[i][1], xj = kSlide[j][0], yj = kSlide[j][1];
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi) + xi)) inside = !inside;
    }
    return inside;
}

// Bilinear sample of a size x size picture at (x, y) in its pixels (outside it: transparent).
inline dxt::Rgba Sample(const std::vector<dxt::Rgba>& p, int size, float x, float y) {
    const auto at = [&](int ix, int iy) -> dxt::Rgba {
        if (ix < 0 || iy < 0 || ix >= size || iy >= size) return {};
        return p[static_cast<std::size_t>(iy) * static_cast<std::size_t>(size) + static_cast<std::size_t>(ix)];
    };
    const float fx = x - 0.5f, fy = y - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
    const dxt::Rgba c[4] = {at(x0, y0), at(x0 + 1, y0), at(x0, y0 + 1), at(x0 + 1, y0 + 1)};
    const float w[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty};
    // Premultiplied, so a transparent neighbour does not darken the edge.
    float r = 0, g = 0, b = 0, a = 0;
    for (int i = 0; i < 4; ++i) {
        const float ca = c[i].a / 255.0f * w[i];
        r += c[i].r * ca;
        g += c[i].g * ca;
        b += c[i].b * ca;
        a += ca;
    }
    if (a <= 0.0f) return {};
    const auto byte = [](float v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L)); };
    return {byte(r / a), byte(g / a), byte(b / a), byte(a * 255.0f)};
}

// The picture from the player's M92F picture and the mod's parts (both kSize x kSize, row by row). Empty when either is
// not that size.
inline std::vector<dxt::Rgba> Make(const std::vector<dxt::Rgba>& m92f, const std::vector<dxt::Rgba>& parts) {
    const std::size_t n = static_cast<std::size_t>(kSize) * static_cast<std::size_t>(kSize);
    if (m92f.size() != n || parts.size() != n) return {};
    std::vector<dxt::Rgba> out(n);
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            // The gun at 90 percent: this pixel's centre back in the M92F's frame.
            const float sx = (static_cast<float>(x) + 0.5f - kOffset) / kScale, sy = (static_cast<float>(y) + 0.5f - kOffset) / kScale;
            dxt::Rgba c = Sample(m92f, kSize, sx, sy);
            if (c.a > 0 && InSlide(sx, sy)) {
                // Stainless: toward a light steel at the pixel's own brightness.
                const float lum = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
                const float steel = std::clamp(lum * 1.35f + 70.0f, 0.0f, 255.0f);
                const float target[3] = {steel * 0.93f, steel * 0.96f, steel};
                const float from[3] = {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
                std::uint8_t to[3];
                for (int k = 0; k < 3; ++k) to[k] = static_cast<std::uint8_t>(std::clamp(std::lround(from[k] * 0.28f + target[k] * 0.72f), 0L, 255L));
                c = {to[0], to[1], to[2], c.a};
            }
            // The mod's parts over it.
            const dxt::Rgba p = parts[static_cast<std::size_t>(y) * static_cast<std::size_t>(kSize) + static_cast<std::size_t>(x)];
            if (p.a > 0) {
                const float pa = p.a / 255.0f, ca = c.a / 255.0f, oa = pa + ca * (1.0f - pa);
                const auto mix = [&](std::uint8_t pc, std::uint8_t cc) {
                    return static_cast<std::uint8_t>(std::clamp(std::lround((pc * pa + cc * ca * (1.0f - pa)) / oa), 0L, 255L));
                };
                c = {mix(p.r, c.r), mix(p.g, c.g), mix(p.b, c.b), static_cast<std::uint8_t>(std::clamp(std::lround(oa * 255.0f), 0L, 255L))};
            }
            out[static_cast<std::size_t>(y) * static_cast<std::size_t>(kSize) + static_cast<std::size_t>(x)] = c;
        }
    }
    return out;
}

}  // namespace rmre5::samurai
