#include "rm/gun_finish.h"

#include "gun_print.h"
#include "arc_entries.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace rm::gunfinish {
namespace {

constexpr std::uint16_t kTexVersion = 0x70;
constexpr std::size_t kTexMipTable = 40;

std::uint32_t U16(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0] | (p[1] << 8)); }
std::uint32_t U32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

// sRGB <-> linear light (the ramp blends as Blender's does, in linear light).
struct Linear {
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

const std::array<float, 256>& ToLinearTable() {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            t[static_cast<std::size_t>(i)] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    return table;
}

Linear ToLinear(dxt::Rgba c) {
    const auto& t = ToLinearTable();
    return {t[c.r], t[c.g], t[c.b]};
}

Linear ToLinear(std::uint32_t rgb) {
    return ToLinear(dxt::Rgba{static_cast<std::uint8_t>((rgb >> 16) & 255), static_cast<std::uint8_t>((rgb >> 8) & 255),
                              static_cast<std::uint8_t>(rgb & 255), 255});
}

std::uint8_t ToSrgbByte(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    const float s = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    return static_cast<std::uint8_t>(std::clamp(std::lround(s * 255.0f), 0L, 255L));
}

dxt::Rgba ToSrgb(Linear c, std::uint8_t alpha) { return {ToSrgbByte(c.r), ToSrgbByte(c.g), ToSrgbByte(c.b), alpha}; }

float Brightness(dxt::Rgba c) {
    const Linear l = ToLinear(c);
    const float lum = std::clamp(0.2126f * l.r + 0.7152f * l.g + 0.0722f * l.b, 0.0f, 1.0f);
    return std::pow(lum, 1.0f / 2.2f);
}

// Value noise: a hash at each whole point, smoothly blended between.
float Hash(int x, int y, std::uint32_t seed) {
    std::uint32_t h = seed ^ (static_cast<std::uint32_t>(x) * 0x8DA6B343u) ^ (static_cast<std::uint32_t>(y) * 0xD8163841u);
    h ^= h >> 13;
    h *= 0x85EBCA6Bu;
    h ^= h >> 16;
    h *= 0xC2B2AE35u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / 16777216.0f;
}

float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

float Value(float x, float y, std::uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    const float tx = Smooth(x - fx), ty = Smooth(y - fy);
    const float a = Hash(ix, iy, seed), b = Hash(ix + 1, iy, seed), c = Hash(ix, iy + 1, seed), d = Hash(ix + 1, iy + 1, seed);
    const float top = a + (b - a) * tx, bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

float Fbm(float x, float y, int octaves, float roughness, std::uint32_t seed) {
    float sum = 0.0f, norm = 0.0f, amp = 1.0f, freq = 1.0f;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * Value(x * freq, y * freq, seed + static_cast<std::uint32_t>(o) * 1013u);
        norm += amp;
        amp *= roughness;
        freq *= 2.0f;
    }
    return norm > 0.0f ? sum / norm : 0.5f;
}

// A texture's header and its levels, checked.
struct TexInfo {
    bool dxt1 = false;
    unsigned width = 0, height = 0;
    std::vector<std::size_t> levels;  // each level's offset
    std::size_t blockBytes = 0;
};

bool ReadTex(const Bytes& tex, TexInfo* out, std::string* why) {
    const auto fail = [&](const char* text) {
        if (why) *why = text;
        return false;
    };
    if (tex.size() < kTexMipTable + 4 || std::memcmp(tex.data(), "TEX\0", 4) != 0) return fail("not a texture");
    if (U16(tex.data() + 4) != kTexVersion) return fail("a texture version this does not read");
    const unsigned mips = tex[8], images = tex[9];
    if (images > 1) return fail("more than one image (a cube map)");
    TexInfo t;
    t.width = U16(tex.data() + 12);
    t.height = U16(tex.data() + 14);
    if (std::memcmp(tex.data() + 20, "DXT1", 4) == 0) t.dxt1 = true;
    else if (std::memcmp(tex.data() + 20, "DXT5", 4) != 0) return fail("not DXT1 or DXT5");
    t.blockBytes = t.dxt1 ? 8 : 16;
    if (mips == 0 || mips > 16 || t.width == 0 || t.height == 0 || kTexMipTable + 4u * mips > tex.size()) return fail("a level table this does not read");
    std::size_t at = U32(tex.data() + kTexMipTable);
    if (at < kTexMipTable + 4u * mips) return fail("a level table this does not read");
    for (unsigned m = 0; m < mips; ++m) {
        if (U32(tex.data() + kTexMipTable + 4u * m) != at) return fail("levels not one after another");
        t.levels.push_back(at);
        const std::size_t bw = std::max(1u, ((t.width >> m) + 3u) / 4u), bh = std::max(1u, ((t.height >> m) + 3u) / 4u);
        at += bw * bh * t.blockBytes;
    }
    if (at > tex.size()) return fail("levels past the end of the file");
    *out = std::move(t);
    return true;
}

dxt::Texels DecodeBlock(const std::uint8_t* block, bool dxt1) { return dxt1 ? dxt::DecodeDxt1(block) : dxt::DecodeDxt5(block); }

dxt::Rgba Scaled(dxt::Rgba c, float k) {
    const auto s = [k](std::uint8_t v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v * k), 0L, 255L)); };
    return {s(c.r), s(c.g), s(c.b), c.a};
}

}  // namespace

std::optional<Pattern> PatternOf(std::string_view name) {
    if (name == "solid") return Pattern::Solid;
    if (name == "camo") return Pattern::Camo;
    if (name == "veins") return Pattern::Veins;
    if (name == "worn") return Pattern::Worn;
    if (name == "stripes") return Pattern::Stripes;
    return std::nullopt;
}

std::uint32_t Seed(std::string_view finish_id) {
    std::uint32_t h = 2166136261u;
    for (const char ch : finish_id) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 16777619u;
    }
    return h;
}

dxt::Rgba RampAt(const Paint& paint, float t) {
    if (paint.ramp.empty()) return {128, 128, 128, 255};
    const auto& r = paint.ramp;
    if (paint.pattern == Pattern::Camo || paint.pattern == Pattern::Stripes) {
        std::size_t i = 0;
        while (i + 1 < r.size() && r[i + 1].at <= t) ++i;
        return ToSrgb(ToLinear(r[i].rgb), 255);
    }
    if (t <= r.front().at) return ToSrgb(ToLinear(r.front().rgb), 255);
    if (t >= r.back().at) return ToSrgb(ToLinear(r.back().rgb), 255);
    std::size_t i = 0;
    while (i + 1 < r.size() && r[i + 1].at < t) ++i;
    const Stop& a = r[i];
    const Stop& b = r[std::min(i + 1, r.size() - 1)];
    const float span = b.at - a.at;
    const float f = span > 1e-6f ? (t - a.at) / span : 0.0f;
    const Linear la = ToLinear(a.rgb), lb = ToLinear(b.rgb);
    return ToSrgb({la.r + (lb.r - la.r) * f, la.g + (lb.g - la.g) * f, la.b + (lb.b - la.b) * f}, 255);
}

float PatternAt(const Paint& paint, float u, float v) {
    const float x = u * paint.scale, y = v * paint.scale;
    switch (paint.pattern) {
        case Pattern::Solid: return 0.5f;
        case Pattern::Camo:
        case Pattern::Worn: {
            // Three octaves (Blender's noise at detail 3, roughness 0.55), stretched a little: value noise keeps closer to
            // its middle than Blender's, and camo's last colour starts at 0.72.
            const float n = Fbm(x, y, 3, 0.55f, paint.seed);
            return std::clamp(0.5f + (n - 0.5f) * 1.25f, 0.0f, 1.0f);
        }
        case Pattern::Stripes: {
            // Blender's wave texture (bands, diagonal, saw) as the workshop's renders drew Kijuju Heat: (u + v) x scale x 10
            // over 2 pi bands. A seed of its own (a crate's drop) turns them up to 25 degrees either way and moves them along.
            const float turn = (static_cast<float>(paint.seed & 0xFFFFu) / 65535.0f - 0.5f) * 0.8727f;  // +-25 degrees
            const float angle = 0.7854f + turn;
            const float phase = static_cast<float>((paint.seed >> 16) & 0xFFFFu) / 65536.0f;
            const float along = 1.41421356f * (u * std::cos(angle) + v * std::sin(angle));
            const float n = along * paint.scale * 10.0f / 6.2831853f + phase;
            return n - std::floor(n);
        }
        case Pattern::Veins: {
            // Six octaves at a position bent by noise (Blender's distortion 1.5): the ramp's thin band at its middle
            // follows the bent lines where the noise crosses 0.5.
            const float dx = (Fbm(x + 17.3f, y + 3.1f, 3, 0.55f, paint.seed + 71u) - 0.5f) * 3.0f;
            const float dy = (Fbm(x + 5.9f, y + 11.7f, 3, 0.55f, paint.seed + 131u) - 0.5f) * 3.0f;
            return std::clamp(Fbm(x + dx, y + dy, 6, 0.55f, paint.seed), 0.0f, 1.0f);
        }
    }
    return 0.5f;
}

float WearAt(const Paint& paint, float u, float v) {
    if (paint.wear <= 0.0f) return 0.0f;
    // A noise of its own (Blender's at scale 11, detail 4), its threshold lower the more worn: from 0.62 down by 0.16 at the
    // most, over a soft edge of 0.04 (the workshop's renders' map range).
    const float n = std::clamp(0.5f + (Fbm(u * 11.0f, v * 11.0f, 4, 0.55f, paint.seed ^ 0x5BD1E995u) - 0.5f) * 1.25f, 0.0f, 1.0f);
    const float lo = 0.62f - 0.16f * std::clamp(paint.wear, 0.0f, 1.0f);
    return std::clamp((n - lo) / 0.04f, 0.0f, 1.0f);
}

float DetailOf(dxt::Rgba c, Levels levels) {
    const float span = std::max(levels.hi - levels.lo, 1e-4f);
    return std::clamp((Brightness(c) - levels.lo) / span, 0.0f, 1.0f);
}

namespace {

dxt::Rgba PaintedTexel(const Paint& paint, dxt::Rgba c, Levels levels, float u, float v) {
    const float detail = DetailOf(c, levels);
    if (paint.pattern == Pattern::Solid) {
        dxt::Rgba out = RampAt(paint, detail);
        out.a = c.a;
        return out;
    }
    if (paint.pattern == Pattern::Worn) {
        // The ramp's first colour over the gun's own where the noise is high (Blender's map range 0.5 to 0.62), the whole
        // darker or lighter by its detail (0.45 + 0.8 x detail).
        const float f = std::clamp((PatternAt(paint, u, v) - 0.5f) / 0.12f, 0.0f, 1.0f);
        const Linear own = ToLinear(c);
        const Linear coat = paint.ramp.empty() ? own : ToLinear(paint.ramp.front().rgb);
        const float k = 0.45f + 0.8f * detail;
        return ToSrgb({(own.r + (coat.r - own.r) * f) * k, (own.g + (coat.g - own.g) * f) * k, (own.b + (coat.b - own.b) * f) * k}, c.a);
    }
    const Linear base = ToLinear(RampAt(paint, PatternAt(paint, u, v)));
    const float k = 0.35f + 0.85f * detail;
    return ToSrgb({base.r * k, base.g * k, base.b * k}, c.a);
}

}  // namespace

dxt::Rgba PaintTexel(const Paint& paint, dxt::Rgba c, Levels levels, float u, float v) {
    const dxt::Rgba painted = PaintedTexel(paint, c, levels, u, v);
    const float m = WearAt(paint, u, v);
    if (m <= 0.0f) return painted;
    // Worn through: the gun's own texel shows.
    const Linear a = ToLinear(painted), b = ToLinear(c);
    return ToSrgb({a.r + (b.r - a.r) * m, a.g + (b.g - a.g) * m, a.b + (b.b - a.b) * m}, c.a);
}

Levels LevelsOf(const std::vector<dxt::Rgba>& texels) {
    constexpr int kBins = 1024;
    std::array<std::size_t, kBins> bins{};
    std::size_t n = 0;
    const bool anyOpaque = std::any_of(texels.begin(), texels.end(), [](const dxt::Rgba& t) { return t.a > 12; });
    for (const dxt::Rgba& t : texels) {
        if (anyOpaque && t.a <= 12) continue;
        const int b = std::clamp(static_cast<int>(Brightness(t) * (kBins - 1) + 0.5f), 0, kBins - 1);
        ++bins[static_cast<std::size_t>(b)];
        ++n;
    }
    Levels out;
    if (n == 0) return out;
    const auto at = [&](double fraction) {
        const std::size_t want = static_cast<std::size_t>(fraction * static_cast<double>(n));
        std::size_t seen = 0;
        for (int b = 0; b < kBins; ++b) {
            seen += bins[static_cast<std::size_t>(b)];
            if (seen > want) return static_cast<float>(b) / (kBins - 1);
        }
        return 1.0f;
    };
    out.lo = at(0.05);
    out.hi = std::max(at(0.95), out.lo + 0.05f);
    return out;
}

Role RoleOf(std::string_view texture_path) {
    std::string lower(texture_path);
    for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto ends = [&](std::string_view tail) { return lower.size() >= tail.size() && lower.compare(lower.size() - tail.size(), tail.size(), tail) == 0; };
    if (ends("_bm")) return Role::Colour;
    if (ends("_mm")) return Role::Specular;
    return Role::Other;
}

// The original maps have only 256 rows. Give illustrated DXT1 maps one finer level for
// the iris fibres and the thin corona. Replicate each source index over a 2x2 square,
// preserving the original endpoints and transparent codes before applying the artwork.
static void ExtendColourMap(Bytes& texture, const TexInfo& t) {
    if (!t.dxt1 || t.width > 512 || t.height > 512 || t.width % 4 || t.height % 4 || t.levels.size() >= 16) return;
    const unsigned w = 2 * t.width, h = 2 * t.height;
    const auto offset = static_cast<unsigned>(t.levels.front()) + 4;
    const unsigned extra = w * h / 2;
    Bytes finer(texture.size() + extra + 4);
    std::copy_n(texture.begin(), t.levels.front(), finer.begin());
    std::copy(texture.begin() + t.levels.front(), texture.end(), finer.begin() + offset + extra);
    const auto put = [&](std::size_t p, unsigned value, int bytes) {
        for (int i = 0; i < bytes; ++i) finer[p + i] = static_cast<std::uint8_t>(value >> (i*8));
    };
    ++finer[8];
    put(12, w, 2);
    put(14, h, 2);
    put(kTexMipTable, offset, 4);
    for (std::size_t i = 0; i < t.levels.size(); ++i)
        put(kTexMipTable + (i+1)*4, static_cast<unsigned>(t.levels[i]) + extra + 4, 4);
    for (unsigned y = 0; y < h/4; ++y) for (unsigned x = 0; x < w/4; ++x) {
        const auto src = t.levels.front() + ((y/2)*(w/8) + x/2)*8;
        const auto dst = offset + (y*(w/4)+x)*8;
        std::copy_n(texture.begin()+src, 4, finer.begin()+dst);
        const auto indices = U32(texture.data()+src+4);
        unsigned repeated = 0;
        for (unsigned k = 0; k < 16; ++k) {
            const unsigned index = ((y%2)*2 + k/8)*4 + (x%2)*2 + (k%4)/2;
            repeated |= ((indices >> (2*index)) & 3u) << (2*k);
        }
        put(dst+4, repeated, 4);
    }
    texture.swap(finer);
}

static bool PaintMap(Bytes& tex, Role role, const Paint& paint, std::string* why, const PrintMesh* mesh, std::string_view path) {
    if (role == Role::Other) return true;
    TexInfo info;
    if (!ReadTex(tex, &info, why)) return false;
    if (mesh && role == Role::Colour) {
        ExtendColourMap(tex, info);
        if (!ReadTex(tex, &info, why)) return false;
    }
    const std::size_t colourAt = info.dxt1 ? 0 : 8;
    const Print print(paint);
    std::vector<Surface> surface;
    if (mesh && role == Role::Colour) {
        surface = mesh->Project(path, info.width, info.height);
        if (surface.empty()) {
            if (why) *why = "no matching print surface";
            return false;
        }
    }
    std::vector<dxt::Rgba> previous, current;
    // The colour map's levels from its largest level's texels (the smaller ones are its averages).
    Levels levels;
    if (role == Role::Colour) {
        std::vector<dxt::Rgba> texels;
        const std::size_t bw = (info.width + 3) / 4, bh = (info.height + 3) / 4;
        texels.reserve(bw * bh * 16);
        for (std::size_t b = 0; b < bw * bh; ++b) {
            const dxt::Texels t = DecodeBlock(tex.data() + info.levels[0] + b * info.blockBytes, info.dxt1);
            texels.insert(texels.end(), t.begin(), t.end());
        }
        levels = LevelsOf(texels);
    }
    for (std::size_t m = 0; m < info.levels.size(); ++m) {
        const unsigned w = std::max(1u, info.width >> m), h = std::max(1u, info.height >> m);
        const std::size_t bw = std::max(1u, (w + 3u) / 4u), bh = std::max(1u, (h + 3u) / 4u);
        if (!surface.empty()) current.resize(w*h);
        for (std::size_t by = 0; by < bh; ++by) {
            for (std::size_t bx = 0; bx < bw; ++bx) {
                std::uint8_t* block = tex.data() + info.levels[m] + (by * bw + bx) * info.blockBytes;
                std::uint8_t* colour = block + colourAt;
                const auto ends = dxt::BlockEnds(colour);
                if (role == Role::Specular) {
                    dxt::SetBlockEnds(colour, info.dxt1, Scaled(ends[0], paint.shine), Scaled(ends[1], paint.shine));
                    continue;
                }
                const float cu = (static_cast<float>(bx) * 4.0f + 2.0f) / static_cast<float>(w);
                const float cv = (static_cast<float>(by) * 4.0f + 2.0f) / static_cast<float>(h);
                if (!surface.empty()) {
                    auto blockPixels = DecodeBlock(block, info.dxt1);
                    bool transparent = false;
                    for (unsigned i = 0; i < 16; ++i) {
                        auto& pixel = blockPixels[i];
                        transparent |= info.dxt1 && pixel.a == 0;
                        const unsigned x = std::min(w-1, static_cast<unsigned>(bx*4) + i%4);
                        const unsigned y = std::min(h-1, static_cast<unsigned>(by*4) + i/4);
                        if (!m) {
                            const float u = (x + .5f) / w, v = (y + .5f) / h;
                            const auto base = PaintTexel(paint, pixel, levels, u, v);
                            pixel = print.Apply(paint, surface[y*w+x], base, DetailOf(pixel, levels), WearAt(paint, u, v));
                        } else {
                            // Downsample the actual print. Sampling the roll afresh would move thin lines at a distance.
                            const unsigned pw = std::max(1u, info.width >> (m-1)), ph = std::max(1u, info.height >> (m-1));
                            unsigned red = 0, green = 0, blue = 0;
                            for (unsigned j = 0; j < 4; ++j) {
                                const auto& c = previous[std::min(ph-1, 2*y+j/2)*pw + std::min(pw-1, 2*x+j%2)];
                                red += c.r; green += c.g; blue += c.b;
                            }
                            pixel = {static_cast<std::uint8_t>(red/4), static_cast<std::uint8_t>(green/4), static_cast<std::uint8_t>(blue/4), pixel.a};
                        }
                        current[y*w+x] = pixel;
                    }
                    if (!transparent) {
                        const auto encoded = dxt::EncodeColour(blockPixels);
                        std::copy(encoded.begin(), encoded.end(), colour);
                        continue;
                    }
                }
                if ((paint.pattern == Pattern::Solid && paint.wear <= 0.0f) || !dxt::FourColours(colour, info.dxt1)) {
                    // The block's two colours painted: its texels follow them as they were (a solid finish depends on the
                    // brightness alone; a DXT1 block with transparent texels keeps its kind so).
                    dxt::SetBlockEnds(colour, info.dxt1, PaintTexel(paint, ends[0], levels, cu, cv), PaintTexel(paint, ends[1], levels, cu, cv));
                    continue;
                }
                // A pattern: each texel at its own place, the block encoded again.
                dxt::Texels texels = DecodeBlock(block, info.dxt1);
                for (int i = 0; i < 16; ++i) {
                    const float u = (static_cast<float>(bx * 4 + static_cast<std::size_t>(i % 4)) + 0.5f) / static_cast<float>(w);
                    const float v = (static_cast<float>(by * 4 + static_cast<std::size_t>(i / 4)) + 0.5f) / static_cast<float>(h);
                    texels[static_cast<std::size_t>(i)] = PaintTexel(paint, texels[static_cast<std::size_t>(i)], levels, u, v);
                }
                const auto encoded = dxt::EncodeColour(texels);
                std::copy(encoded.begin(), encoded.end(), colour);
            }
        }
        if (!surface.empty()) previous.swap(current);
    }
    return true;
}

bool PaintTexture(Bytes& tex, Role role, const Paint& paint, std::string* why) {
    return PaintMap(tex, role, paint, why, nullptr, {});
}

void PaintPicture(std::vector<dxt::Rgba>& pixels, int width, int height, const Paint& paint) {
    if (width <= 0 || height <= 0 || pixels.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) return;
    const Levels levels = LevelsOf(pixels);
    const Print print(paint);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            dxt::Rgba& p = pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
            if (p.a == 0) continue;
            const float u = (x + .5f) / width, v = (y + .5f) / height;
            const auto base = PaintTexel(paint, p, levels, u, v);
            p = paint.design && paint.ink ? print.Apply(paint, print.Tile(*paint.design, u, v), base, DetailOf(p, levels), WearAt(paint, u, v)) : base;
        }
    }
}

std::string FinishId(std::string_view model, std::string_view finish) {
    std::string id = "f";
    for (const char ch : model) id += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    id += finish;
    return id;
}

std::string FinishArchiveName(std::string_view id) { return "rmFinish_" + std::string(id); }

std::string GameArchiveName(std::string_view model) {
    if (model.size() != 4 || std::tolower(static_cast<unsigned char>(model[0])) != 'w' || std::tolower(static_cast<unsigned char>(model[1])) != 'p') return {};
    return "uWp" + std::string(model.substr(2)) + ".arc";
}

std::optional<gunmodel::BesideArchive> BuildFinishArchive(const Bytes& game_archive, std::string_view base_model_path, std::string_view id,
                                                          const Paint& paint, std::vector<std::string>* log) {
    PrintMesh mesh;
    if (paint.design) {
        const auto table = arc::Table(game_archive);
        const auto* entry = arc::Find(table, base_model_path, gunmodel::kTypeModel);
        const auto model = entry ? arc::Data(game_archive, *entry) : std::nullopt;
        if (!paint.ink || !model || !mesh.Read(*model)) {
            if (log) log->push_back("missing artwork or unsupported weapon mesh");
            return std::nullopt;
        }
    }
    bool printed = false, failed = false;
    const auto edit = [&](std::string_view path, Bytes& texture) -> std::string {
        const Role role = RoleOf(path);
        if (role == Role::Other) return {};
        const std::string leaf(path.substr(path.find_last_of("\\/") == std::string_view::npos ? 0 : path.find_last_of("\\/") + 1));
        std::string why;
        if (!PaintMap(texture, role, paint, &why, paint.design ? &mesh : nullptr, path)) {
            if (paint.design && role == Role::Colour) failed = true;
            return leaf + " left as it is (" + why + ")";
        }
        printed |= role == Role::Colour;
        return leaf + (role == Role::Colour ? " painted" : " shine x" + std::to_string(paint.shine).substr(0, 4));
    };
    auto built = gunmodel::BuildBesideArchive(game_archive, base_model_path, id, log, edit);
    if (paint.design && (!printed || failed)) return std::nullopt;
    return built;
}

}  // namespace rm::gunfinish
