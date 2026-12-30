#include "gun_print.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "arc_entries.h"

namespace rm::gunfinish {

const Design* DesignOf(std::string_view id) {
    // Registration from Finish Studio's model.js. Tile frames fitted to the 102 x 102 item sheet.
    static constexpr Design designs[] = {
        {"specimen03", "hydra", -.14f, .153f, 417, 49, 51, -38, -30, 30, -85, true},
        {"eclipse", "m29", -.33f, .21f, 335, 51, 56, -47, -17, 0, -56},
        {"freight09", "ak74", -.08f, .09f, 500, 48, 54, -49, -45, 50, -49},
        {"meridian", "svd", -.24f, 0, 635, 49, 52, -47, -47, 49, -48},
        {"ferry", "m92f", .03f, .29f, 320, 49, 51, -44, -15, 2, -60},
        {"orchid", "lhawk", -.08f, .28f, 310, 50, 50, -45, -17, 1, -60},
        {"floodmark", "m37", -.15f, .05f, 580, 50, 49, -46, -35, 29, -59},
        {"pulsezero", "sig556", -.04f, .08f, 515, 47, 55, -47, -44, 50, -49},
    };
    for (const Design& design : designs)
        if (id == design.id) return &design;
    return nullptr;
}

Layer ReadInk(const Design& design, unsigned width, unsigned height, const Bytes& bgra) {
    if (width != (design.fixed ? 720u : 1024u) || height != (design.fixed ? 300u : 512u) || bgra.size() != width * height * 4) return {};
    auto layer = std::make_shared<Ink>();
    layer->pixels.reserve(width * height);
    for (std::size_t i = 0; i < bgra.size(); i += 4)
        layer->pixels.push_back({bgra[i + 2], bgra[i + 1], bgra[i], bgra[i + 3]});
    layer->stamp = Seed(std::string_view(reinterpret_cast<const char*>(bgra.data()), bgra.size()));
    return layer;
}

Print::Print(const Paint& paint) : x(0), y(0), a(0), b(0), depth(0) {
    if (!paint.design) return;
    const Design& d = *paint.design;
    x = d.x;
    y = d.y;
    a = d.scale;
    if (d.fixed) return;
    std::uint32_t n = paint.seed;
    const auto random = [&] {
        n = n * 1664525u + 1013904223u;
        return static_cast<double>(n) / 4294967296.0;
    };
    x += static_cast<float>((random() - .5) * 1.02);
    y += static_cast<float>((random() - .5) * .13);
    const double scale = d.scale * (.82 + .36 * random());
    const double angle = (random() - .5) * .44;
    a = static_cast<float>(std::cos(angle) * scale);
    b = static_cast<float>(std::sin(angle) * scale);
    depth = static_cast<float>(scale * .46);
}

Surface Print::Tile(const Design& d, float u, float v) const {
    const float px = u * 102 - d.cx, py = v * 102 - d.cy;
    const float det = d.dx * d.uy - d.dy * d.ux;
    return {(px * d.uy - py * d.ux) / det, (py * d.dx - px * d.dy) / det, .05f, 1};
}

dxt::Rgba Print::Apply(const Paint& paint, Surface point, dxt::Rgba base, float detail, float exposed) const {
    if (!paint.ink || point.side <= 0) return base;
    const bool fixed = paint.Fixed();
    const float dx = point.x - x, dy = point.y - y;
    float u = (fixed ? 277.f : 512.f) + dx * a - dy * b;
    float v = (fixed ? 124.f : 256.f) - dy * a - dx * b + point.z * depth;
    if (fixed) {
        if (u < 195) {
            v -= std::max(0.f, v - 135) * .35f * std::min(1.f, (195 - u) / 118);
            u = 195 + (u - 195) * .62f;
        } else if (u > 358) u = 358 + (u - 358) * .84f;
    } else {
        u -= 1024 * std::floor(u / 1024);
    }
    const unsigned width = fixed ? 720 : 1024;
    if (!(u >= 0 && u < static_cast<float>(width) && v >= 0 && v < (fixed ? 300.f : 512.f))) return base;
    const auto index = static_cast<unsigned>(v) * width + static_cast<unsigned>(u);
    if (index >= paint.ink->pixels.size()) return base;
    const auto ink = paint.ink->pixels[index];
    const bool iris = fixed && (u - 277) * (u - 277) + (v - 124) * (v - 124) < 45 * 45;
    const float cover = ink.a / 255.f * std::min(1.f, point.side * 2.8f) * (iris ? 1.f : 1 - exposed * (fixed ? .65f : .87f));
    const float relief = iris ? 1.f : .65f + .5f * detail;
    const auto blend = [&](float under, float over) {
        return static_cast<std::uint8_t>(std::clamp(under + (over * relief - under) * cover + .5f, 0.f, 255.f));
    };
    return {blend(base.r, ink.r), blend(base.g, ink.g), blend(base.b, ink.b), base.a};
}

namespace {
float Half(unsigned bits) {
    const int exponent = (bits >> 10) & 31;
    const int mantissa = (bits & 1023) + (exponent ? 1024 : 0);
    return std::ldexp(static_cast<float>(bits & 32768 ? -mantissa : mantissa), exponent ? exponent - 25 : -24);
}
}  // namespace

// PC MOD 156, VfSkin. Same decoding as the workshop's archive.js. Check ranges before narrowing to Win32.
bool PrintMesh::Read(const Bytes& model) {
    parts.clear();
    if (model.size() < 128 || !arc::IsModel(model) || model[4] != 156) return false;
    const auto word = [&](std::size_t p) { return arc::U16(model.data() + p); };
    const auto dword = [&](std::size_t p) { return arc::U32(model.data() + p); };
    const auto maps = gunmodel::ModelTextures(model);
    const std::uint64_t materials = dword(52) + maps.size() * 64ull;
    const std::uint64_t meshes = dword(56), vb = dword(60), end = vb + dword(24), ib = dword(68);
    if (materials + word(10) * 160 > meshes || meshes + word(8) * 52 > vb || end > ib || ib > model.size()) return false;
    float span[3], low[3]{}, high[3]{};
    for (unsigned j = 0; j < 3; ++j) {
        span[j] = std::bit_cast<float>(dword(112 + 4*j)) - std::bit_cast<float>(dword(96 + 4*j));
        if (!(span[j] >= 0 && span[j] < 100000)) return false;
    }
    std::size_t vertices = 0, indices = 0;
    for (unsigned i = 0; i < word(8); ++i) {
        const auto m = static_cast<std::size_t>(meshes) + 52*i;
        if (model[m + 5] != 1) continue;
        if (word(m + 2) >= word(10)) return false;
        const auto mat = static_cast<std::size_t>(materials) + word(m + 2) * 160;
        const unsigned tex = dword(mat + 24);
        if (!tex) continue;
        if (tex > maps.size()) return false;
        if (RoleOf(maps[tex - 1]) != Role::Colour) continue;
        if (model[m + 8] != 32 || ((dword(mat) >> 27) & 7) != 0) return false;
        const unsigned first = word(m + 42), count = first > dword(m + 16) ? word(m + 14) + 1 - first : word(m + 12);
        const std::uint64_t start = vb + dword(m + 20) + first * 32;
        const std::uint64_t strip = ib + 2ull * dword(m + 28) + 2ull * dword(m + 36);
        const unsigned length = dword(m + 32);
        if (!count || start + count * 32ull > end || strip + length * 2ull > model.size() ||
            vertices + count > 32768 || length < 3 || indices + length > 131072) return false;
        Part& part = parts.emplace_back();
        part.map = arc::Lower(maps[tex - 1]);
        for (unsigned k = 0; k < count; ++k) {
            const auto p = static_cast<std::size_t>(start) + k * 32;
            float coord[3];
            for (unsigned j = 0; j < 3; ++j) {
                coord[j] = static_cast<std::int16_t>(word(p + 2*j)) / 32767.f * span[j];
                if (!vertices || coord[j] < low[j]) low[j] = coord[j];
                if (!vertices || coord[j] > high[j]) high[j] = coord[j];
            }
            const float u = Half(word(p + 24)), v = Half(word(p + 26));
            if (std::abs(u) > 4 || std::abs(v) > 4) return false;
            part.vertices.push_back({{-coord[0], coord[2], coord[1], std::abs(model[p + 17] / 127.5f - 1)}, u, v});
            ++vertices;
        }
        unsigned smallest = 65536;
        for (unsigned k = 0; k < length; ++k) {
            const unsigned index = word(static_cast<std::size_t>(strip) + k * 2);
            part.strip.push_back(index);
            smallest = std::min(smallest, index);
        }
        for (unsigned& index : part.strip) {
            if (smallest >= first) index -= first;
            if (index >= count) return false;
        }
        indices += length;
    }
    const float extent = std::max({high[0]-low[0], high[1]-low[1], high[2]-low[2]});
    if (extent < .00001f) return false;
    for (auto& part : parts) for (auto& vertex : part.vertices) {
        Surface& p = vertex.pos;
        p.x = (2*p.x + high[0] + low[0]) / extent;
        p.y = (2*p.y - high[2] - low[2]) / extent;
        p.z = (2*p.z - high[1] - low[1]) / extent;
    }
    return true;
}

std::vector<Surface> PrintMesh::Project(std::string_view path, unsigned width, unsigned height) const {
    if (!width || !height || width > 1024 || height > 1024) return {};
    const std::string name = arc::Lower(path);
    std::vector<Surface> result(width * height);
    std::size_t budget = 32 * 1024 * 1024;
    bool mapped = false;
    for (const auto& part : parts) {
        if (part.map != name) continue;
        for (std::size_t i = 2; i < part.strip.size(); ++i) {
            const auto& a = part.vertices[part.strip[i-2]];
            const auto& b = part.vertices[part.strip[i-1]];
            const auto& c = part.vertices[part.strip[i]];
            const float ax = a.u-c.u, ay = a.v-c.v, bx = b.u-c.u, by = b.v-c.v;
            const float det = ax*by - ay*bx;
            if (std::abs(det) < 1e-10f) continue;
            const int left = static_cast<int>(std::floor(std::min({a.u,b.u,c.u}) * width));
            const int right = static_cast<int>(std::ceil(std::max({a.u,b.u,c.u}) * width));
            const int top = static_cast<int>(std::floor(std::min({a.v,b.v,c.v}) * height));
            const int bottom = static_cast<int>(std::ceil(std::max({a.v,b.v,c.v}) * height));
            const auto cost = static_cast<std::size_t>(right-left) * (bottom-top);
            if (cost > budget) return {};
            budget -= cost;
            for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
                const float du = (x + .5f) / width - c.u, dv = (y + .5f) / height - c.v;
                const float s = (du*by - dv*bx) / det, t = (dv*ax - du*ay) / det, r = 1-s-t;
                if (std::min({s,t,r}) < -.00001f) continue;
                const auto mix = [&](float Surface::*field) { return s*(a.pos.*field) + t*(b.pos.*field) + r*(c.pos.*field); };
                const auto col = static_cast<unsigned>(x + 4 * static_cast<int>(width)) % width;
                const auto row = static_cast<unsigned>(y + 4 * static_cast<int>(height)) % height;
                Surface& p = result[row*width + col];
                // Mirrored islands can share a texel. Keep the more side-on surface, preferring the front on ties.
                const float side = mix(&Surface::side), z = mix(&Surface::z);
                if (side > p.side + .001f || (std::abs(side-p.side) <= .001f && z > p.z))
                    p = {mix(&Surface::x), mix(&Surface::y), z, side};
                mapped = true;
            }
        }
    }
    if (!mapped) return {};
    return result;
}

}  // namespace rm::gunfinish
