#pragma once

// The night's sky (configs/look_skies.json; desk visibility-during-night, the user 2026-12-18: "I think night mode for maps
// would work 100 times better if you just changed the skybox by the one in the night terror mod or in the Desperate Escape
// DLC. The effect now makes half of the maps very uncomfortable."): a map's own sky pictures, made night with Desperate
// Escape's night sky (s702's s509_sky_BM, read from the player's own archive: nothing of Capcom's ships with the mod).
//
// A map's sky is a model with a panorama on it: the picture's width is all the way round, its top the zenith, a row lower
// down the horizon, and under it the land or sea the photo had. Each picture of a look's list is one of three:
//   sky    the night's clouds from the zenith to its horizon, its own land and sea under it made night (and, in a band
//          over the horizon, its own dark shapes kept: the Village's trees);
//   grade  its own picture in the night's colours and brightness (cloud layers, gradients);
//   land   the same, darker (distant hills and towns drawn into the sky).
// No game pointers, so it is tested (tests/test_night_sky.cpp); night_sky.cpp reads and writes the game's textures.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/dxt.h"

namespace rmre5::nightsky {

namespace dxt = rm::dxt;

struct Picture {
    int width = 0, height = 0;
    std::vector<dxt::Rgba> px;  // row by row
    [[nodiscard]] bool Ok() const {
        return width > 0 && height > 0 && px.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    }
    [[nodiscard]] dxt::Rgba& At(int x, int y) { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    [[nodiscard]] const dxt::Rgba& At(int x, int y) const {
        return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }
};

enum class Fill { Sky, Grade, Land };

struct Target {
    std::string texture;   // lower case, as the game's resource names it ("stage\s400\scr\scr01\y-s400-skya_bm")
    Fill fill = Fill::Grade;
    double horizon = 1.0;  // sky: where its sky meets its land, from the top (0..1]
    double keep = 0.0;     // sky: a band that high over the horizon where its own dark shapes stay (0: none)
    double keepDark = 0.0, keepLight = 255.0;  // ... by their brightness: at keepDark or darker its own, at keepLight the night's
};

struct Sky {
    std::string archive;     // the night sky's archive ("s702": nativePC_MT\Image\Archive\s702.arc)
    std::string texture;     // its picture in it, as the archive names it
    double horizon = 0.885;  // where the night picture's own sky ends
    double ground = 0.6;     // land and sea under a sky, and land pictures: times the night's brightness
    double colour = 0.25;    // how much of their own colour graded pictures keep (0: the night's hue only)
    std::vector<Target> targets;
    [[nodiscard]] const Target* Find(const std::string& lowerPath) const {
        for (const Target& t : targets) {
            if (t.texture == lowerPath) return &t;
        }
        return nullptr;
    }
};

struct Config {
    std::map<std::string, Sky> looks;  // by the look's id (economy.json map_looks)
    std::vector<std::string> errors;
    [[nodiscard]] const Sky* Of(const std::string& look) const {
        const auto it = looks.find(look);
        return it == looks.end() ? nullptr : &it->second;
    }
};

inline std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline const char* FillName(Fill f) { return f == Fill::Sky ? "sky" : f == Fill::Land ? "land" : "grade"; }

/// look_skies.json: {"looks": {"<look id>": {archive, texture, horizon, ground, colour, pictures: [{texture, fill, horizon,
/// keep: [band, dark, light]}]}}}. What is wrong is in `errors` and left out.
inline Config Parse(const nlohmann::json& j) {
    Config c;
    const auto fail = [&](const std::string& what) { c.errors.push_back(what); };
    const auto number = [&](const nlohmann::json& o, const char* key, double& out, double lo, double hi, const std::string& where) {
        if (!o.contains(key)) return true;
        const auto& v = o.at(key);
        if (!v.is_number() || !(v.get<double>() >= lo && v.get<double>() <= hi)) {
            fail(where + ": \"" + key + "\" must be a number " + std::to_string(lo) + ".." + std::to_string(hi));
            return false;
        }
        out = v.get<double>();
        return true;
    };
    if (!j.is_object() || !j.contains("looks") || !j.at("looks").is_object()) {
        fail("needs \"looks\": an object of looks by their id");
        return c;
    }
    for (const auto& [id, l] : j.at("looks").items()) {
        const std::string where = "look \"" + id + "\"";
        if (!l.is_object()) {
            fail(where + " must be an object");
            continue;
        }
        Sky sky;
        if (!l.contains("archive") || !l.at("archive").is_string() || !l.contains("texture") || !l.at("texture").is_string()) {
            fail(where + " needs \"archive\" and \"texture\": its night sky's picture");
            continue;
        }
        sky.archive = l.at("archive").get<std::string>();
        sky.texture = l.at("texture").get<std::string>();
        bool ok = number(l, "horizon", sky.horizon, 0.05, 1.0, where) && number(l, "ground", sky.ground, 0.0, 1.0, where) &&
                  number(l, "colour", sky.colour, 0.0, 1.0, where);
        if (!ok) continue;
        if (!l.contains("pictures") || !l.at("pictures").is_array()) {
            fail(where + " needs \"pictures\": the maps' sky pictures it makes night");
            continue;
        }
        for (const auto& p : l.at("pictures")) {
            Target t;
            if (!p.is_object() || !p.contains("texture") || !p.at("texture").is_string() || !p.contains("fill") || !p.at("fill").is_string()) {
                fail(where + ": each picture needs \"texture\" and \"fill\"");
                continue;
            }
            t.texture = Lower(p.at("texture").get<std::string>());
            const std::string pw = where + " picture \"" + t.texture + "\"";
            const std::string fill = p.at("fill").get<std::string>();
            if (fill == "sky") t.fill = Fill::Sky;
            else if (fill == "grade") t.fill = Fill::Grade;
            else if (fill == "land") t.fill = Fill::Land;
            else {
                fail(pw + ": \"fill\" must be sky, grade or land");
                continue;
            }
            if (sky.Find(t.texture) != nullptr) {
                fail(pw + " is there twice");
                continue;
            }
            if (!number(p, "horizon", t.horizon, 0.05, 1.0, pw)) continue;
            if (t.fill == Fill::Sky && !p.contains("horizon")) {
                fail(pw + ": a sky needs its \"horizon\"");
                continue;
            }
            if (p.contains("keep")) {
                const auto& k = p.at("keep");
                if (t.fill != Fill::Sky || !k.is_array() || k.size() != 3 || !k[0].is_number() || !k[1].is_number() || !k[2].is_number() ||
                    !(k[0].get<double>() > 0.0 && k[0].get<double>() < t.horizon) || !(k[1].get<double>() >= 0.0) ||
                    !(k[2].get<double>() > k[1].get<double>()) || k[2].get<double>() > 255.0) {
                    fail(pw + ": \"keep\" is a sky's [band over its horizon, dark, light] (0 <= dark < light <= 255)");
                    continue;
                }
                t.keep = k[0].get<double>();
                t.keepDark = k[1].get<double>();
                t.keepLight = k[2].get<double>();
            }
            sky.targets.push_back(std::move(t));
        }
        c.looks.emplace(id, std::move(sky));
    }
    return c;
}

// ---- pictures -----------------------------------------------------------------------------------------------------------

inline float Luma(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
inline std::uint8_t Byte(float v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L)); }

/// The mean colour of its seen texels (alpha 128 or more), in rows [from, to); nullopt with none.
inline std::optional<std::array<double, 3>> MeanOf(const Picture& p, int from = 0, int to = -1) {
    if (!p.Ok()) return std::nullopt;
    if (to < 0 || to > p.height) to = p.height;
    from = std::clamp(from, 0, p.height);
    std::array<double, 3> sum{};
    std::size_t n = 0;
    for (int y = from; y < to; ++y) {
        for (int x = 0; x < p.width; ++x) {
            const dxt::Rgba& c = p.At(x, y);
            if (c.a < 128) continue;
            sum[0] += c.r;
            sum[1] += c.g;
            sum[2] += c.b;
            ++n;
        }
    }
    if (n == 0) return std::nullopt;
    for (double& s : sum) s /= static_cast<double>(n);
    return sum;
}

/// A colour change linear in the colour (so a DXT block's two ends carry it to every texel of the block): toward its
/// brightness by 1 - keep, then each channel times its scale.
struct Grade {
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    float keep = 1.0f;
    [[nodiscard]] dxt::Rgba Apply(dxt::Rgba c) const {
        const float l = Luma(c.r, c.g, c.b);
        const float in[3] = {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
        return {Byte((l + (in[0] - l) * keep) * scale[0]), Byte((l + (in[1] - l) * keep) * scale[1]), Byte((l + (in[2] - l) * keep) * scale[2]), c.a};
    }
};

/// The grade that gives a picture whose mean is `own` the night's mean brightness times `times` and the night's hue (its
/// own colour `colour` of the way): never brighter than it was.
inline Grade GradeFor(const std::array<double, 3>& own, const std::array<double, 3>& night, double colour, double times) {
    Grade g;
    const double lOwn = Luma(static_cast<float>(own[0]), static_cast<float>(own[1]), static_cast<float>(own[2]));
    const double lNight = Luma(static_cast<float>(night[0]), static_cast<float>(night[1]), static_cast<float>(night[2]));
    const double ratio = std::min(1.0, lNight / std::max(1.0, lOwn)) * times;
    for (std::size_t i = 0; i < 3; ++i) g.scale[i] = static_cast<float>(night[i] / std::max(1.0, lNight) * ratio);
    g.keep = static_cast<float>(colour);
    return g;
}

/// The night for a `sky` picture: `night`'s sky (to its own horizon, `nightHorizon` of its height) from the top of `own` to
/// its horizon, every column across; under it `own`'s land made night with `land`; in the keep band `own`'s dark shapes.
/// Drawn over `own` itself (each texel reads only its own): a 2048 x 1024 sky is 8 MB, and the game's memory is small.
inline Picture ComposeSky(Picture own, const Picture& night, double nightHorizon, const Target& t, const Grade& land) {
    Picture& out = own;
    if (!own.Ok() || !night.Ok()) return own;
    const int nightRows = std::clamp(static_cast<int>(std::lround(night.height * nightHorizon)), 1, night.height);
    const int hr = std::clamp(static_cast<int>(std::lround(own.height * t.horizon)), 0, own.height);
    const int keepFrom = t.keep > 0.0 ? std::clamp(static_cast<int>(std::lround(own.height * (t.horizon - t.keep))), 0, hr) : hr;
    // Each column's and row's span of the night picture (at least one texel): an average over it.
    const auto spans = [](int to, int from) {
        std::vector<std::pair<int, int>> s(static_cast<std::size_t>(std::max(0, to)));
        for (int i = 0; i < to; ++i) {
            const int a = static_cast<int>(static_cast<long long>(i) * from / to);
            const int b = std::max(a + 1, static_cast<int>((static_cast<long long>(i) + 1) * from / to));
            s[static_cast<std::size_t>(i)] = {a, std::min(b, from)};
        }
        return s;
    };
    const auto cols = spans(own.width, night.width);
    const auto rows = spans(hr, nightRows);
    for (int y = 0; y < own.height; ++y) {
        for (int x = 0; x < own.width; ++x) {
            dxt::Rgba& o = out.At(x, y);
            const dxt::Rgba mine = o;
            const dxt::Rgba ground = land.Apply(mine);
            if (y >= hr) {
                o = ground;
                continue;
            }
            float sum[3] = {0, 0, 0};
            int n = 0;
            const auto [y0, y1] = rows[static_cast<std::size_t>(y)];
            const auto [x0, x1] = cols[static_cast<std::size_t>(x)];
            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    const dxt::Rgba& c = night.At(sx, sy);
                    sum[0] += c.r;
                    sum[1] += c.g;
                    sum[2] += c.b;
                    ++n;
                }
            }
            float k = 1.0f;  // the night's share
            if (y >= keepFrom) {
                const float l = Luma(mine.r, mine.g, mine.b);
                k = std::clamp(static_cast<float>((l - t.keepDark) / (t.keepLight - t.keepDark)), 0.0f, 1.0f);
            }
            for (int i = 0; i < 3; ++i) sum[i] /= static_cast<float>(std::max(1, n));
            o.r = Byte(sum[0] * k + ground.r * (1.0f - k));
            o.g = Byte(sum[1] * k + ground.g * (1.0f - k));
            o.b = Byte(sum[2] * k + ground.b * (1.0f - k));
            o.a = mine.a;
        }
    }
    // The seam: the land's first rows from the sky's last one, so the horizon is no hard line.
    const int seam = std::max(1, own.height / 128);
    for (int i = 0; hr > 0 && i < seam && hr + i < own.height; ++i) {
        const float w = static_cast<float>(i + 1) / static_cast<float>(seam + 1);
        for (int x = 0; x < own.width; ++x) {
            const dxt::Rgba a = out.At(x, hr - 1);
            dxt::Rgba& b = out.At(x, hr + i);
            b.r = Byte(a.r + (b.r - a.r) * w);
            b.g = Byte(a.g + (b.g - a.g) * w);
            b.b = Byte(a.b + (b.b - a.b) * w);
        }
    }
    return own;
}

/// The next level down: each texel the mean of the 2 x 2 above it (one side 1 already: that side stays).
inline Picture Half(const Picture& p) {
    Picture h;
    if (!p.Ok()) return h;
    h.width = std::max(1, p.width / 2);
    h.height = std::max(1, p.height / 2);
    h.px.resize(static_cast<std::size_t>(h.width) * static_cast<std::size_t>(h.height));
    for (int y = 0; y < h.height; ++y) {
        for (int x = 0; x < h.width; ++x) {
            int sum[4] = {0, 0, 0, 0}, n = 0;
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const dxt::Rgba& c = p.At(std::min(p.width - 1, x * 2 + dx), std::min(p.height - 1, y * 2 + dy));
                    sum[0] += c.r;
                    sum[1] += c.g;
                    sum[2] += c.b;
                    sum[3] += c.a;
                    ++n;
                }
            }
            h.At(x, y) = {static_cast<std::uint8_t>((sum[0] + n / 2) / n), static_cast<std::uint8_t>((sum[1] + n / 2) / n),
                          static_cast<std::uint8_t>((sum[2] + n / 2) / n), static_cast<std::uint8_t>((sum[3] + n / 2) / n)};
        }
    }
    return h;
}

inline std::size_t BlockBytes(bool dxt1) { return dxt1 ? 8 : 16; }
inline std::size_t LevelBytes(int width, int height, bool dxt1) {
    return static_cast<std::size_t>(std::max(1, (width + 3) / 4)) * static_cast<std::size_t>(std::max(1, (height + 3) / 4)) * BlockBytes(dxt1);
}

/// A level's blocks as a picture (`width` x `height`); empty when the blocks are not that level's.
inline Picture Decode(const std::vector<std::uint8_t>& blocks, int width, int height, bool dxt1) {
    Picture p;
    if (width <= 0 || height <= 0 || blocks.size() != LevelBytes(width, height, dxt1)) return p;
    p.width = width;
    p.height = height;
    p.px.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    const int across = std::max(1, (width + 3) / 4), down = std::max(1, (height + 3) / 4);
    for (int by = 0; by < down; ++by) {
        for (int bx = 0; bx < across; ++bx) {
            const std::uint8_t* b = blocks.data() + (static_cast<std::size_t>(by) * static_cast<std::size_t>(across) + static_cast<std::size_t>(bx)) * BlockBytes(dxt1);
            const dxt::Texels t = dxt1 ? dxt::DecodeDxt1(b) : dxt::DecodeDxt5(b);
            for (int i = 0; i < 16; ++i) {
                const int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x < width && y < height) p.At(x, y) = t[static_cast<std::size_t>(i)];
            }
        }
    }
    return p;
}

/// A picture as a level's blocks (an edge block repeats the picture's last texels).
inline std::vector<std::uint8_t> Encode(const Picture& p, bool dxt1) {
    if (!p.Ok()) return {};
    std::vector<std::uint8_t> out(LevelBytes(p.width, p.height, dxt1));
    const int across = std::max(1, (p.width + 3) / 4), down = std::max(1, (p.height + 3) / 4);
    dxt::Texels t;
    for (int by = 0; by < down; ++by) {
        for (int bx = 0; bx < across; ++bx) {
            for (int i = 0; i < 16; ++i) t[static_cast<std::size_t>(i)] = p.At(std::min(p.width - 1, bx * 4 + i % 4), std::min(p.height - 1, by * 4 + i / 4));
            std::uint8_t* b = out.data() + (static_cast<std::size_t>(by) * static_cast<std::size_t>(across) + static_cast<std::size_t>(bx)) * BlockBytes(dxt1);
            if (dxt1) {
                const auto c = dxt::EncodeColour(t);
                std::memcpy(b, c.data(), c.size());
            } else {
                const auto c = dxt::EncodeDxt5(t);
                std::memcpy(b, c.data(), c.size());
            }
        }
    }
    return out;
}

/// The grade on a level's blocks as they are: each block's two colours (its indices, alpha and kind stay).
inline void GradeBlocks(std::vector<std::uint8_t>& blocks, bool dxt1, const Grade& g) {
    const std::size_t bytes = BlockBytes(dxt1);
    for (std::size_t at = 0; at + bytes <= blocks.size(); at += bytes) {
        std::uint8_t* colour = blocks.data() + at + (dxt1 ? 0 : 8);
        const auto ends = dxt::BlockEnds(colour);
        dxt::SetBlockEnds(colour, dxt1, g.Apply(ends[0]), g.Apply(ends[1]));
    }
}

/// A .tex's first level as a picture (TEX version 0x70: width +0xC, height +0xE, FourCC +0x14 DXT1 or DXT5, the first
/// level's offset +0x28); empty when it is none of those.
inline Picture DecodeTex(const std::vector<std::uint8_t>& tex) {
    if (tex.size() < 0x2C || std::memcmp(tex.data(), "TEX\0", 4) != 0) return {};
    std::uint16_t w = 0, h = 0;
    std::uint32_t start = 0;
    std::memcpy(&w, tex.data() + 0x0C, 2);
    std::memcpy(&h, tex.data() + 0x0E, 2);
    std::memcpy(&start, tex.data() + 0x28, 4);
    const bool dxt1 = std::memcmp(tex.data() + 0x14, "DXT1", 4) == 0;
    if (!dxt1 && std::memcmp(tex.data() + 0x14, "DXT5", 4) != 0) return {};
    const std::size_t bytes = LevelBytes(w, h, dxt1);
    if (w == 0 || h == 0 || start > tex.size() || tex.size() - start < bytes) return {};
    return Decode(std::vector<std::uint8_t>(tex.begin() + start, tex.begin() + static_cast<std::ptrdiff_t>(start + bytes)), w, h, dxt1);
}

struct Level {
    int width = 0, height = 0;
    std::vector<std::uint8_t> blocks;
};

struct Made {
    std::vector<std::vector<std::uint8_t>> levels;  // empty: it could not be made (`how` says why)
    std::string how;
};

/// The night's levels for one of the game's sky pictures, from its own levels as the game has them.
inline Made MakeNight(const std::vector<Level>& own, bool dxt1, const Picture& night, const Sky& sky, const Target& t) {
    Made m;
    if (own.empty()) {
        m.how = "no levels";
        return m;
    }
    Picture top = Decode(own.front().blocks, own.front().width, own.front().height, dxt1);
    if (!top.Ok() || !night.Ok()) {
        m.how = top.Ok() ? "no night picture" : "its first level could not be read";
        return m;
    }
    const int nightRows = std::clamp(static_cast<int>(std::lround(night.height * sky.horizon)), 1, night.height);
    const auto nightMean = MeanOf(night, 0, nightRows);
    if (!nightMean) {
        m.how = "the night picture is empty";
        return m;
    }
    Fill fill = t.fill;
    // A sky is drawn anew, opaque: a picture with holes (DXT1's transparent texels) keeps them by its grade instead.
    if (fill == Fill::Sky && std::any_of(top.px.begin(), top.px.end(), [](const dxt::Rgba& c) { return c.a < 128; })) fill = Fill::Grade;
    if (fill != Fill::Sky) {
        const auto mean = MeanOf(top);
        if (!mean) {
            m.how = "nothing of it is seen";
            return m;
        }
        const Grade g = GradeFor(*mean, *nightMean, sky.colour, fill == Fill::Land ? sky.ground : 1.0);
        for (const Level& l : own) {
            std::vector<std::uint8_t> blocks = l.blocks;
            GradeBlocks(blocks, dxt1, g);
            m.levels.push_back(std::move(blocks));
        }
        m.how = fill == t.fill ? FillName(fill) : "grade (it has holes)";
        return m;
    }
    const int hr = std::clamp(static_cast<int>(std::lround(top.height * t.horizon)), 0, top.height);
    const auto landMean = hr < top.height ? MeanOf(top, hr) : MeanOf(top);
    const Grade land = GradeFor(landMean ? *landMean : *nightMean, *nightMean, sky.colour, sky.ground);
    Picture level = ComposeSky(std::move(top), night, sky.horizon, t, land);
    for (std::size_t i = 0; i < own.size(); ++i) {
        if (i > 0) level = Half(level);
        if (level.width != own[i].width || level.height != own[i].height) {
            m.levels.clear();
            m.how = "level " + std::to_string(i) + " is " + std::to_string(own[i].width) + "x" + std::to_string(own[i].height) + ", not half the last";
            return m;
        }
        m.levels.push_back(Encode(level, dxt1));
    }
    m.how = "sky";
    return m;
}

}  // namespace rmre5::nightsky
