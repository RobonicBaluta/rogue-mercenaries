#pragma once

#include <algorithm>

namespace rmre5::screencoordinates {

struct Size {
    float width;
    float height;
};

struct Point {
    float x;
    float y;
};

inline bool Valid(Size size) { return size.width > 0.0f && size.height > 0.0f; }

// Client and render dimensions can differ. Preserve out-of-window positions so
// callers can still distinguish a cursor outside the client area.
inline Point Map(Point point, Size from, Size to) {
    if (!Valid(from) || !Valid(to)) return point;
    return {point.x * to.width / from.width, point.y * to.height / from.height};
}

// Keep a relative cursor position on a resized render target, bounded to its
// drawable pixels. An invalid old or new size leaves the cursor unchanged.
inline Point ResizeCursor(Point point, Size from, Size to) {
    if (!Valid(from) || !Valid(to)) return point;
    const Point mapped = Map(point, from, to);
    return {std::clamp(mapped.x, 0.0f, std::max(0.0f, to.width - 1.0f)),
            std::clamp(mapped.y, 0.0f, std::max(0.0f, to.height - 1.0f))};
}

}  // namespace rmre5::screencoordinates
