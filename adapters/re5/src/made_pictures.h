#pragma once

// The item pictures the mod makes when the game runs (2026-11-29, the user: "yes, make the charms at run time too"). The mod
// ships nothing of the game, so a picture built on the game's own pictures is built from the player's own, read from their
// item sheet, with the mod's own parts (original art in configs\charms\<name>_parts.png, drawn by scripts/charm_pictures.py
// and scripts/samurai_edge_parts.py in the same 102x102 frame) under or over them:
// - samurai_edge: the M92F (0x0102) at 90 percent, its slide stainless, the parts over it (samurai_edge.h).
// - uroboros_virus: the green herb's vial (0x0305), its liquid turned near black with a violet sheen, the tendrils over it.
// - grapple_gun: the M93R (0x011E) at 90/102 with its top left at (10, 12), the hook and its cable over it.
// - reloading_tool: the press (the parts) under the grenade launcher's flame, acid and nitrogen rounds (0x020E, 0x0207,
//   0x0208), each at 62/102, turned 18, 0 and -18 degrees about (42, 46), (51, 31) and (78, 46).
// The content names a charm's picture by its file ("uroboros_virus.png"); a name made here is made, any other is a file.
// Pure, so the tests run it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "rm/dxt.h"
#include "samurai_edge.h"

namespace rmre5::made {

namespace dxt = rm::dxt;
using Pixels = std::vector<dxt::Rgba>;

constexpr int kSize = samurai::kSize;  // an item picture's cut
constexpr std::size_t kPixels = static_cast<std::size_t>(kSize) * static_cast<std::size_t>(kSize);

enum class Recipe { SamuraiEdge, UroborosVirus, GrappleGun, ReloadingTool };

struct Made {
    std::string_view name;               // the picture's name in the content, without ".png"
    Recipe recipe;
    std::array<std::uint32_t, 3> bases;  // the game items whose own pictures it is made from, in order (0: none)
    std::string_view parts;              // the mod's parts, configs\charms\<parts>
    std::string_view icon;               // the menus' icon when no picture can be made (configs\icons\<icon>.png)
};

inline constexpr Made kMade[] = {
    {"samurai_edge", Recipe::SamuraiEdge, {0x0102, 0, 0}, "samurai_edge_parts.png", "handgun"},
    {"uroboros_virus", Recipe::UroborosVirus, {0x0305, 0, 0}, "uroboros_virus_parts.png", "syringe"},
    {"grapple_gun", Recipe::GrappleGun, {0x011E, 0, 0}, "grapple_gun_parts.png", "handgun"},
    {"reloading_tool", Recipe::ReloadingTool, {0x020E, 0x0207, 0x0208}, "reloading_tool_parts.png", "ammo"},
};

// The picture made under `name` ("uroboros_virus", or the file's name "uroboros_virus.png"); nullptr: a file of its own.
inline const Made* Find(std::string_view name) {
    if (name.size() > 4 && name.substr(name.size() - 4) == ".png") name.remove_suffix(4);
    for (const Made& m : kMade) {
        if (m.name == name) return &m;
    }
    return nullptr;
}

inline std::size_t BaseCount(const Made& m) {
    return static_cast<std::size_t>(std::count_if(m.bases.begin(), m.bases.end(), [](std::uint32_t b) { return b != 0; }));
}

inline std::uint8_t Byte(float v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L)); }

// `top` over `under`, both straight alpha.
inline dxt::Rgba Over(dxt::Rgba top, dxt::Rgba under) {
    if (top.a == 0) return under;
    if (top.a == 255 || under.a == 0) return top;
    const float ta = top.a / 255.0f, ua = under.a / 255.0f, oa = ta + ua * (1.0f - ta);
    const auto mix = [&](std::uint8_t t, std::uint8_t u) { return Byte((t * ta + u * ua * (1.0f - ta)) / oa); };
    return {mix(top.r, under.r), mix(top.g, under.g), mix(top.b, under.b), Byte(oa * 255.0f)};
}

// Pixel (x, y) of a picture drawn from `src` (kSize square) through `toSource` (a point of the made picture -> the point
// of `src` it shows, in pixels from the top left): 3 x 3 samples a pixel, so a picture drawn smaller stays smooth.
template <typename Map>
dxt::Rgba Draw(const Pixels& src, int x, int y, Map toSource) {
    constexpr int n = 3;
    float red = 0, green = 0, blue = 0, cover = 0;
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            float sx = 0, sy = 0;
            toSource(static_cast<float>(x) + (static_cast<float>(i) + 0.5f) / n, static_cast<float>(y) + (static_cast<float>(j) + 0.5f) / n, sx, sy);
            const dxt::Rgba c = samurai::Sample(src, kSize, sx, sy);
            const float ca = c.a / 255.0f;
            red += c.r * ca;
            green += c.g * ca;
            blue += c.b * ca;
            cover += ca;
        }
    }
    if (cover <= 0.0f) return {};
    return {Byte(red / cover), Byte(green / cover), Byte(blue / cover), Byte(cover / (n * n) * 255.0f)};
}

// The vial with its green liquid turned near black, a violet sheen on its highlights, the tendrils over it.
inline Pixels UroborosVirus(const Pixels& vial, const Pixels& tendrils) {
    Pixels out(kPixels);
    for (std::size_t i = 0; i < kPixels; ++i) {
        const dxt::Rgba c = vial[i];
        const float red = c.r, grn = c.g, blue = c.b;
        const float liquid = std::clamp((grn - std::max(red, blue) - 6.0f) / 25.0f, 0.0f, 1.0f);  // green above red and blue
        const float lit = std::pow((0.3f * red + 0.59f * grn + 0.11f * blue) / 255.0f, 2.2f);
        out[i] = Over(tendrils[i], {Byte(red * (1 - liquid) + (18 + 150 * lit) * liquid), Byte(grn * (1 - liquid) + (6 + 35 * lit) * liquid),
                                    Byte(blue * (1 - liquid) + (28 + 200 * lit) * liquid), c.a});
    }
    return out;
}

// The M93R at 90/102 toward the bottom right, the hook and its cable over it.
inline Pixels GrappleGun(const Pixels& m93r, const Pixels& hook) {
    constexpr float kScale = 90.0f / kSize, kLeft = 10.0f, kTop = 12.0f;
    Pixels out(kPixels);
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * kSize + static_cast<std::size_t>(x);
            const dxt::Rgba gun = Draw(m93r, x, y, [](float px, float py, float& sx, float& sy) {
                sx = (px - kLeft) / kScale;
                sy = (py - kTop) / kScale;
            });
            out[i] = Over(hook[i], gun);
        }
    }
    return out;
}

// The rounds drawn on the press, fanned out: the flame round left, the acid one upright in the middle, the nitrogen one
// right, each turned about its centre (counter-clockwise for a positive angle, as the screen shows it).
struct Round {
    float cx, cy, degrees;
};
inline constexpr Round kRounds[3] = {{42.0f, 46.0f, 18.0f}, {51.0f, 31.0f, 0.0f}, {78.0f, 46.0f, -18.0f}};
constexpr float kRoundSize = 62.0f;

inline Pixels ReloadingTool(const Pixels& flame, const Pixels& acid, const Pixels& nitrogen, const Pixels& press) {
    Pixels out = press;
    const Pixels* rounds[3] = {&flame, &acid, &nitrogen};
    for (int k = 0; k < 3; ++k) {
        const Round& at = kRounds[k];
        const float a = at.degrees * 3.14159265f / 180.0f, c = std::cos(a), s = std::sin(a), toSource = kSize / kRoundSize;
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * kSize + static_cast<std::size_t>(x);
                const dxt::Rgba round = Draw(*rounds[k], x, y, [&](float px, float py, float& sx, float& sy) {
                    const float dx = px - at.cx, dy = py - at.cy;
                    sx = (dx * c - dy * s + kRoundSize * 0.5f) * toSource;
                    sy = (dx * s + dy * c + kRoundSize * 0.5f) * toSource;
                });
                out[i] = Over(round, out[i]);
            }
        }
    }
    return out;
}

// The picture `m` makes from its bases' own pictures (BaseCount(m) of them, in its order) and the mod's parts, all kSize x
// kSize row by row. Empty when one is not that size.
inline Pixels Make(const Made& m, const std::vector<Pixels>& bases, const Pixels& parts) {
    if (parts.size() != kPixels || bases.size() != BaseCount(m)) return {};
    for (const Pixels& b : bases) {
        if (b.size() != kPixels) return {};
    }
    switch (m.recipe) {
        case Recipe::SamuraiEdge: return samurai::Make(bases[0], parts);
        case Recipe::UroborosVirus: return UroborosVirus(bases[0], parts);
        case Recipe::GrappleGun: return GrappleGun(bases[0], parts);
        case Recipe::ReloadingTool: return ReloadingTool(bases[0], bases[1], bases[2], parts);
    }
    return {};
}

}  // namespace rmre5::made
