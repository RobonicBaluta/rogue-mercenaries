#pragma once

// A fan-made map's picture where the mod ships none (desk things-i-ve-noticed, 2026-12-16: "Any other fan map gets its floor
// plan, drawn from its own files"): its walk mesh from above, filling the menus' 3.2 to 1 as well as a turn of it can, light
// where the floor is high, its edges gold. Drawn once as the game starts and kept as a bitmap in the player's data folder
// (map_pictures\plan_<key>). No Windows here: the tests draw one.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "rm/fan_maps.h"

namespace rmre5::floorplan {

constexpr int kWidth = 512;  // the biggest a picture of the menus is kept at (portraits.cpp), kStagePictureAspect wide to 1 high
constexpr int kHeight = 160;
constexpr int kFine = 3;        // drawn this many times larger, then averaged
constexpr float kMargin = 9.0f;  // pixels free around it
constexpr double kStep = 130.0;   // two floors this far apart have an edge between them
constexpr double kReach = 1500.0;  // floor farther than this from all the arena uses is a road behind a wall: not drawn

inline std::wstring FileName(int key) { return L"plan_" + std::to_wstring(key) + L"_v1.bmp"; }

struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> bgr;  // rows from the top
};

/// The floor the arena uses: every piece one of its points stands on, with what one climbs to from there (Face::joined); the
/// whole floor when no point stands on any.
inline std::vector<const rm::fanmaps::Face*> PlayedFloor(const std::vector<rm::fanmaps::Face>& mesh, const std::vector<rm::fanmaps::Point>& points) {
    std::set<int> joined;
    for (const auto& p : points) {
        if (const auto ground = rm::fanmaps::GroundAt(mesh, p, 300.0)) joined.insert(mesh[static_cast<std::size_t>(ground->face)].joined);
    }
    std::vector<const rm::fanmaps::Face*> floor;
    for (const auto& f : mesh) {
        if (f.piece >= 0 && f.corners.size() >= 3 && (joined.empty() || joined.count(f.joined) > 0)) floor.push_back(&f);
    }
    return floor;
}

/// Its picture, `points` being where the arena's enemies come from and its chests stand; empty when there is no floor to draw.
inline Picture Draw(const std::vector<rm::fanmaps::Face>& mesh, const std::vector<rm::fanmaps::Point>& points) {
    const auto floor = PlayedFloor(mesh, points);
    if (floor.empty()) return {};
    const auto inReach = [&](double x, double z) {
        return points.empty() || std::any_of(points.begin(), points.end(), [&](const rm::fanmaps::Point& p) {
                   return (p[0] - x) * (p[0] - x) + (p[2] - z) * (p[2] - z) <= kReach * kReach;
               });
    };
    std::vector<bool> whole;       // a polygon whose middle is near is drawn to its end, another only where it is
    std::vector<rm::fanmaps::Point> outline;  // what has to fit: the corners, and places along the edges
    for (const auto* f : floor) {
        whole.push_back(inReach(f->middle[0], f->middle[2]));
        for (std::size_t i = 0; i < f->corners.size(); ++i) {
            const auto &a = f->corners[i], &b = f->corners[(i + 1) % f->corners.size()];
            const int steps = 1 + std::min(400, static_cast<int>(std::hypot(b[0] - a[0], b[2] - a[2]) / 200.0));
            for (int s = 0; s < steps; ++s) {
                const double k = static_cast<double>(s) / steps;
                const rm::fanmaps::Point at = {a[0] + (b[0] - a[0]) * k, a[1], a[2] + (b[2] - a[2]) * k};
                if (whole.back() || inReach(at[0], at[2])) outline.push_back(at);
            }
        }
    }
    if (outline.empty()) return {};
    struct View {
        double turn = 0.0, scale = 0.0, midX = 0.0, midY = 0.0;
    } view;
    const auto turned = [](const rm::fanmaps::Point& p, double turn) {
        const double c = std::cos(turn), s = std::sin(turn);
        return std::array<double, 2>{p[0] * c - p[2] * s, p[0] * s + p[2] * c};
    };
    double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
    for (const auto& p : outline) {
        low = std::min(low, p[1]);
        high = std::max(high, p[1]);
    }
    for (int degrees = 0; degrees < 180; degrees += 10) {
        const double turn = degrees * 3.14159265358979 / 180.0;
        double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = std::numeric_limits<double>::lowest(), y1 = x1;
        for (const auto& p : outline) {
            const auto [x, y] = turned(p, turn);
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        const double scale = std::min((kWidth - 2.0 * kMargin) / std::max(1.0, x1 - x0), (kHeight - 2.0 * kMargin) / std::max(1.0, y1 - y0));
        if (scale > view.scale * 1.001) view = {turn, scale, (x0 + x1) * 0.5, (y0 + y1) * 0.5};
    }
    if (!(view.scale > 0.0) || !std::isfinite(view.scale)) return {};

    constexpr int fw = kWidth * kFine, fh = kHeight * kFine;
    constexpr float kNone = std::numeric_limits<float>::lowest();
    std::vector<float> ground(static_cast<std::size_t>(fw) * fh, kNone);  // the highest floor over each fine pixel
    std::vector<std::array<double, 2>> shape;
    std::vector<double> cuts;
    const double back = -view.turn;  // a pixel's place on the map
    for (std::size_t n = 0; n < floor.size(); ++n) {
        const auto* f = floor[n];
        shape.clear();
        for (const auto& corner : f->corners) {
            const auto [x, y] = turned(corner, view.turn);
            shape.push_back({((x - view.midX) * view.scale + kWidth * 0.5) * kFine, ((y - view.midY) * view.scale + kHeight * 0.5) * kFine});
        }
        double top = shape[0][1], bottom = shape[0][1];
        for (const auto& p : shape) top = std::min(top, p[1]), bottom = std::max(bottom, p[1]);
        const float at = static_cast<float>(f->middle[1]);
        for (int y = std::max(0, static_cast<int>(std::floor(top))); y <= std::min(fh - 1, static_cast<int>(std::ceil(bottom))); ++y) {
            const double line = y + 0.5;
            cuts.clear();
            for (std::size_t i = 0; i < shape.size(); ++i) {
                const auto &a = shape[i], &b = shape[(i + 1) % shape.size()];
                if ((a[1] <= line) != (b[1] <= line)) cuts.push_back(a[0] + (line - a[1]) / (b[1] - a[1]) * (b[0] - a[0]));
            }
            std::sort(cuts.begin(), cuts.end());
            for (std::size_t i = 0; i + 1 < cuts.size(); i += 2) {
                // Half a pixel wider on each side, so two polygons that share an edge leave no line between them.
                const int from = std::max(0, static_cast<int>(std::floor(cuts[i] - 0.5))), to = std::min(fw - 1, static_cast<int>(std::ceil(cuts[i + 1] - 0.5)));
                for (int x = from; x <= to; ++x) {
                    if (!whole[n]) {
                        const double px = ((x + 0.5) / kFine - kWidth * 0.5) / view.scale + view.midX, py = (line / kFine - kHeight * 0.5) / view.scale + view.midY;
                        const auto [mx, mz] = turned({px, 0.0, py}, back);
                        if (!inReach(mx, mz)) continue;
                    }
                    float& g = ground[static_cast<std::size_t>(y) * fw + static_cast<std::size_t>(x)];
                    g = std::max(g, at);
                }
            }
        }
    }

    using Colour = std::array<float, 3>;  // blue, green, red
    constexpr Colour kGround = {11.0f, 16.0f, 23.0f}, kLow = {38.0f, 70.0f, 120.0f}, kHigh = {84.0f, 146.0f, 208.0f}, kEdge = {66.0f, 176.0f, 240.0f},
                     kLedge = {22.0f, 40.0f, 72.0f};
    const auto colourAt = [&](int x, int y) -> Colour {
        const auto here = [&](int px, int py) {
            return px < 0 || py < 0 || px >= fw || py >= fh ? kNone : ground[static_cast<std::size_t>(py) * fw + static_cast<std::size_t>(px)];
        };
        const float g = here(x, y);
        if (g == kNone) return kGround;
        bool ledge = false;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const float n = here(x + dx, y + dy);
                if (n == kNone) return kEdge;
                ledge = ledge || (dx * dx + dy * dy <= 2 && std::fabs(n - g) > kStep);
            }
        }
        if (ledge) return kLedge;
        const float k = high > low ? static_cast<float>((g - low) / (high - low)) : 0.5f;
        Colour c{};
        for (std::size_t i = 0; i < 3; ++i) c[i] = kLow[i] + (kHigh[i] - kLow[i]) * k;
        return c;
    };
    Picture out{kWidth, kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight * 3)};
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            Colour sum{};
            for (int fy = 0; fy < kFine; ++fy) {
                for (int fx = 0; fx < kFine; ++fx) {
                    const Colour c = colourAt(x * kFine + fx, y * kFine + fy);
                    for (std::size_t i = 0; i < 3; ++i) sum[i] += c[i];
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                out.bgr[(static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)) * 3 + i] =
                    static_cast<std::uint8_t>(std::clamp(sum[i] / (kFine * kFine) + 0.5f, 0.0f, 255.0f));
            }
        }
    }
    return out;
}

/// The picture as a 24-bit bitmap file.
inline std::vector<std::uint8_t> Bitmap(const Picture& p) {
    if (p.width <= 0 || p.height <= 0 || p.bgr.size() != static_cast<std::size_t>(p.width) * p.height * 3) return {};
    const std::uint32_t row = (static_cast<std::uint32_t>(p.width) * 3 + 3) / 4 * 4, body = row * static_cast<std::uint32_t>(p.height);
    std::vector<std::uint8_t> b;
    b.reserve(54 + body);
    const auto put = [&b](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    put(0x4D42, 2), put(54 + body, 4), put(0, 4), put(54, 4);
    put(40, 4), put(static_cast<std::uint32_t>(p.width), 4), put(static_cast<std::uint32_t>(p.height), 4), put(1, 2), put(24, 2);
    put(0, 4), put(body, 4), put(2835, 4), put(2835, 4), put(0, 4), put(0, 4);
    for (int y = p.height - 1; y >= 0; --y) {
        const auto from = p.bgr.begin() + static_cast<std::ptrdiff_t>(y) * p.width * 3;
        b.insert(b.end(), from, from + static_cast<std::ptrdiff_t>(p.width) * 3);
        b.insert(b.end(), row - static_cast<std::uint32_t>(p.width) * 3, std::uint8_t{0});
    }
    return b;
}

/// A maker's line for a picture's corner: "by Cixon64", and of several the first and how many more: "by Izacky +4".
inline std::string Credit(const std::string& maker) {
    if (maker.empty()) return {};
    const std::size_t comma = maker.find(',');
    const auto more = std::count(maker.begin(), maker.end(), ',');
    return "by " + maker.substr(0, comma) + (more > 0 ? " +" + std::to_string(more) : std::string());
}

}  // namespace rmre5::floorplan
