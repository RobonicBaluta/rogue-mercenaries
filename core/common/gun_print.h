#pragma once

#include "rm/gun_finish.h"

namespace rm::gunfinish {

// Position in the weapon's rest pose, muzzle right. Side is the absolute side-facing normal.
struct Surface {
    float x = 0, y = 0, z = 0, side = 0;
};

struct PrintMesh {
    struct Vertex {
        Surface pos;
        float u, v;
    };
    struct Part {
        std::string map;
        std::vector<Vertex> vertices;
        std::vector<unsigned> strip;
    };
    std::vector<Part> parts;
    bool Read(const Bytes& model);
    std::vector<Surface> Project(std::string_view path, unsigned width, unsigned height) const;
};

// A single transform per drop, shared by every colour map and the item picture.
struct Print {
    float x, y, a, b, depth;
    explicit Print(const Paint& paint);
    dxt::Rgba Apply(const Paint& paint, Surface point, dxt::Rgba base, float detail, float exposed) const;
    Surface Tile(const Design& design, float u, float v) const;
};

}  // namespace rm::gunfinish
