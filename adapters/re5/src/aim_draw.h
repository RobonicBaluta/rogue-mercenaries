#pragma once

#include <imgui.h>
#include "aim_options.h"

namespace rmre5::aim {

inline ImU32 Ink(Rgb rgb, int alpha = 255) { return IM_COL32(rgb[0], rgb[1], rgb[2], alpha); }

inline void Mark(ImDrawList* list, ImVec2 p, float scale, const Options& o) {
    const float l = o.size * scale, gap = o.gap * scale;
    const float border = std::max(1.0f, scale);
    for (int layer = 0; layer < 2; ++layer) {
        const auto colour = layer ? Ink(o.colour.Value()) : IM_COL32(10, 10, 9, 235);
        const float edge = layer ? 0.0f : border;
        const float line = std::max(1.0f, scale * o.thickness) + 2.0f * edge;
        if (o.shape == Shape::Dot || o.shape == Shape::Ring)
            list->AddCircleFilled(p, scale * o.dot + edge, colour, 24);
        if (o.shape == Shape::Ring) list->AddCircle(p, l, colour, 40, line);
        if (o.shape == Shape::Cross) {
            for (float sign : {-1.0f, 1.0f}) {
                const float a = sign * std::max(0.0f, gap - edge), b = sign * (gap + l + edge);
                list->AddLine({p.x + a, p.y}, {p.x + b, p.y}, colour, line);
                list->AddLine({p.x, p.y + a}, {p.x, p.y + b}, colour, line);
            }
        }
        if (o.shape == Shape::Chevron) {
            const ImVec2 points[] = {{p.x - l, p.y + l}, p, {p.x + l, p.y + l}};
            list->AddPolyline(points, 3, colour, 0, line);
        }
    }
}

// Menu sample only. In the world, RE5 renders the laser and its impact.
inline void PreviewBeam(ImDrawList* list, ImVec2 from, ImVec2 to, float scale, const Options& o) {
    const auto rgb = o.laser.Value();
    const float w = std::max(.75f, scale);
    list->AddLine(from, to, Ink(rgb, 60), 4.0f * w);
    list->AddLine(from, to, Ink(rgb, 235), 1.5f * w);
    list->AddCircleFilled(to, 5.0f * w, Ink(rgb, 90), 24);
    list->AddCircleFilled(to, 2.5f * w, Ink(rgb), 16);
}
}  // namespace rmre5::aim
