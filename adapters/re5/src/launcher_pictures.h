#pragma once

// The grenade launcher's pictures (2026-12-14, the user: "Thunderclap icon changes to normal grenade launcher when loading it
// through the inventory"). A launcher's inventory record is item 0x010C whatever it holds, and the HUD's ring and the
// inventory grid draw it by the rounds its gun holds: the grid's 0x00A73CDF reads the record's weapon unit (+0x2C) and its
// rounds (+0x1C80): 0x140 explosive draws 0x0125's picture, 0x141 acid 0x0126's, 0x142 nitrogen 0x0127's, 0x14D flame
// 0x0139's, 0x14E flash 0x013A's, 0x14F electric 0x013B's; with no unit or rounds it does not know, 0x010C's own (the HUD
// layout's wp0c, the launcher with no round; research/re5-engine-map.md "The HUD's item pictures"). Each round's picture is
// the same launcher with that round's shell in its bottom left corner. So a named launcher's own picture goes in all seven
// cuts, each round's shell drawn back over it from the player's own picture. Pure, so the tests run it.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "rm/dxt.h"

namespace rmre5::launcherpics {

namespace dxt = rm::dxt;

inline constexpr std::uint32_t kRecord = 0x010C;
// Every picture a launcher's record can draw: the six rounds' and the record's own.
inline constexpr std::array<std::uint32_t, 7> kPictures = {0x0125, 0x0126, 0x0127, 0x0139, 0x013A, 0x013B, kRecord};

inline bool IsPicture(std::uint32_t item) { return std::find(kPictures.begin(), kPictures.end(), item) != kPictures.end(); }
// Whether `item` is one of the rounds' pictures (each with its round's shell).
inline bool IsRoundPicture(std::uint32_t item) { return item != kRecord && IsPicture(item); }

// The items whose pictures a gun of game item `item` can draw in the HUD and the inventory grid: a launcher's seven, any
// other gun its own.
inline std::vector<std::uint32_t> PicturesOf(std::uint32_t item) {
    if (IsPicture(item)) return {kPictures.begin(), kPictures.end()};
    return {item};
}

// The corner a round's shell sits in, in a cut of `size` pixels (102: the shells sit in x 4..35, y 66..97, the gun apart).
inline constexpr int kCornerRight = 40;  // x below this
inline constexpr int kCornerTop = 60;    // y from this

// `game`'s shell: its shapes (8-connected pixels with any alpha) lying wholly in the bottom left corner. One flag a pixel,
// row by row; none set when the picture has no shape there (the record's own picture, another mod's sheet).
inline std::vector<bool> ShellMask(const std::vector<dxt::Rgba>& game, int size) {
    const std::size_t n = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    std::vector<bool> shell(n, false);
    if (size <= 0 || game.size() != n) return shell;
    std::vector<int> label(n, 0);
    std::vector<std::size_t> stack, shape;
    int next = 0;
    for (std::size_t start = 0; start < n; ++start) {
        if (game[start].a == 0 || label[start] != 0) continue;
        ++next;
        bool inCorner = true;
        shape.clear();
        stack.assign(1, start);
        label[start] = next;
        while (!stack.empty()) {
            const std::size_t at = stack.back();
            stack.pop_back();
            shape.push_back(at);
            const int x = static_cast<int>(at % static_cast<std::size_t>(size)), y = static_cast<int>(at / static_cast<std::size_t>(size));
            if (x >= kCornerRight || y < kCornerTop) inCorner = false;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= size || ny >= size) continue;
                    const std::size_t to = static_cast<std::size_t>(ny) * static_cast<std::size_t>(size) + static_cast<std::size_t>(nx);
                    if (game[to].a == 0 || label[to] != 0) continue;
                    label[to] = next;
                    stack.push_back(to);
                }
            }
        }
        if (inCorner) {
            for (const std::size_t at : shape) shell[at] = true;
        }
    }
    return shell;
}

// `top` over `under`, both straight alpha.
inline dxt::Rgba Over(dxt::Rgba top, dxt::Rgba under) {
    if (top.a == 0) return under;
    if (top.a == 255 || under.a == 0) return top;
    const float ta = top.a / 255.0f, ua = under.a / 255.0f, oa = ta + ua * (1.0f - ta);
    const auto byte = [](float v) { return static_cast<std::uint8_t>(std::clamp(static_cast<int>(v + 0.5f), 0, 255)); };
    const auto mix = [&](std::uint8_t t, std::uint8_t u) { return byte((t * ta + u * ua * (1.0f - ta)) / oa); };
    return {mix(top.r, under.r), mix(top.g, under.g), mix(top.b, under.b), byte(oa * 255.0f)};
}

// `own` (a named launcher's picture) with the shell of the game's round picture `game` drawn over it; `own` as it is when
// `game` has none or the sizes differ.
inline std::vector<dxt::Rgba> WithShell(const std::vector<dxt::Rgba>& own, const std::vector<dxt::Rgba>& game, int size) {
    const std::size_t n = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    if (size <= 0 || own.size() != n || game.size() != n) return own;
    const std::vector<bool> shell = ShellMask(game, size);
    std::vector<dxt::Rgba> out = own;
    for (std::size_t i = 0; i < n; ++i) {
        if (shell[i]) out[i] = Over(game[i], own[i]);
    }
    return out;
}

}  // namespace rmre5::launcherpics
