// A model whose parts point past its own vertices. Discord "black screen after arena 39.c" (1582702674384658544,
// 2026-12-16, 0.3.9c, Sherry - Monitor over Jill) and, before it, "Sherry crash overrun" (1581746723901014047) and "RE6 chris
// causes memory overrun crash" (1581139918800027760): the card failed on an arena's first frames. Those models were made by
// hiding parts: every index of a hidden part is one number (64380 of 37,000 vertices; -1 and the like, cut to 16 bits by an
// old exporter), and the part's vertex range is made of the same. Such a strip draws nothing, but the card reads the vertex
// it names, up to 2 MB past the model's 1.4 MB of them. What lies there is chance, and now and then the driver drops the
// device over it. In every log on file the first two seconds of a match lost the device (or ran "out of memory") 10 times
// in 126 with such a model, and not once in 1,917 without. None of the game's own 5,381 models has such a part.
//
// So each model is checked as the game's loader is done with it (model_guard.cpp). A strip's bad index becomes a
// good one beside it (a hidden part all one vertex: as invisible as it was), and the vertex range and the merge bit follow.
// A model without one is not touched.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace rmre5::modelguard {

// The game's mesh record (the file's, MOD 0x9C; rModel +0x70, +0x74 of them) as its draw reads it (0x0058D770,
// 0x005924E0): DrawIndexedPrimitive(strip, kMeshBase, kMeshMin, kMeshMax - kMeshMin + 1 cut to 16 bits, kMeshFirst, ...)
// with the vertex stream set at kMeshVertexOffset, kMeshStride bytes apart. A mesh whose flags have all of a pass's bits
// (0x29 at 0x0058DAE9, 0xBF at 0x00594AA4) is drawn in one call with the one before it, from the first one's kMeshMin to
// the last one's kMeshMax; kMergeBit is in every pass's. A second vertex stream is not looked at: costumes that name one
// their file does not have (Claire Degeneration, 178 parts) draw as they should and never lost the device.
constexpr std::uint32_t kMeshBytes = 52;
constexpr std::uint32_t kMeshStride = 0x8;         // u8
constexpr std::uint32_t kMeshFlags = 0xA;          // u8
constexpr std::uint32_t kMeshMax = 0xE;            // u16
constexpr std::uint32_t kMeshVertexOffset = 0x14;  // u32, bytes
constexpr std::uint32_t kMeshFirst = 0x1C;         // u32, the strip's first index
constexpr std::uint32_t kMeshCount = 0x20;         // u32, its indices
constexpr std::uint32_t kMeshBase = 0x24;          // i32, added to every index
constexpr std::uint32_t kMeshMin = 0x2A;           // u16
constexpr std::uint8_t kMergeBit = 0x1;  // the one the loader clears (0x006205B6) when the ranges do not follow

template <class T>
T Get(const std::uint8_t* mesh, std::uint32_t at) {
    T value;
    std::memcpy(&value, mesh + at, sizeof value);
    return value;
}
template <class T>
void Put(std::uint8_t* mesh, std::uint32_t at, T value) {
    std::memcpy(mesh + at, &value, sizeof value);
}

/// One mesh's strip against the model's vertices.
struct Strip {
    std::uint32_t first = 0;
    std::uint32_t count = 0;   // what of it the index buffer holds
    std::int64_t floor = 0;    // the indices from this one ...
    std::int64_t limit = 0;    // ... to below this one have a vertex
    bool checked = false;      // false: no stride or no indices, nothing to say

    bool Good(std::uint16_t index) const { return index >= floor && index < limit; }
};

inline Strip StripOf(const std::uint8_t* mesh, std::uint32_t indexCount, std::uint32_t vertexBytes) {
    Strip s;
    const std::uint32_t stride = Get<std::uint8_t>(mesh, kMeshStride);
    const std::int64_t room = static_cast<std::int64_t>(vertexBytes) - Get<std::uint32_t>(mesh, kMeshVertexOffset);
    s.first = Get<std::uint32_t>(mesh, kMeshFirst);
    if (s.first < indexCount) s.count = (std::min)(Get<std::uint32_t>(mesh, kMeshCount), indexCount - s.first);
    if (stride == 0) return s;
    const std::int64_t base = Get<std::int32_t>(mesh, kMeshBase);
    s.floor = base < 0 ? -base : 0;
    s.limit = (room > 0 ? room / stride : 0) - base;
    s.checked = s.count != 0;
    return s;
}

/// The vertex range the draw claims leaves the model's vertices (a range the wrong way round wraps to about 65,000).
inline bool RangeOutside(const std::uint8_t* mesh, const Strip& s) {
    const std::uint16_t low = Get<std::uint16_t>(mesh, kMeshMin), high = Get<std::uint16_t>(mesh, kMeshMax);
    return low < s.floor || static_cast<std::int64_t>(low) + static_cast<std::uint16_t>(high - low + 1) > s.limit;
}

struct Report {
    std::uint32_t meshes = 0;
    std::uint32_t strips = 0;       // meshes with an index that has no vertex
    std::uint32_t indices = 0;      // those indices
    std::uint32_t ranges = 0;       // meshes whose claimed vertex range leaves the model's vertices
    std::int64_t bytesPast = 0;     // how far past the vertices the worst index reads
    bool Broken() const { return strips != 0 || ranges != 0; }
};

/// What is wrong with a model: its mesh table, its index buffer, its vertex buffer's size.
inline Report Check(const std::uint8_t* meshes, std::uint32_t meshCount, const std::uint16_t* indices, std::uint32_t indexCount,
                    std::uint32_t vertexBytes) {
    Report r;
    r.meshes = meshCount;
    for (std::uint32_t i = 0; i < meshCount; ++i) {
        const std::uint8_t* mesh = meshes + i * kMeshBytes;
        const Strip s = StripOf(mesh, indexCount, vertexBytes);
        if (!s.checked) continue;
        std::uint32_t bad = 0;
        std::int64_t worst = s.limit - 1;
        for (std::uint32_t k = 0; k < s.count; ++k) {
            const std::uint16_t index = indices[s.first + k];
            if (s.Good(index)) continue;
            ++bad;
            worst = (std::max)(worst, std::int64_t{index});
        }
        if (bad) {
            ++r.strips;
            r.indices += bad;
            r.bytesPast = (std::max)(r.bytesPast, (worst - s.limit + 1) * Get<std::uint8_t>(mesh, kMeshStride));
        }
        if (RangeOutside(mesh, s)) ++r.ranges;
    }
    return r;
}

/// The indices of a strip that have no vertex, replaced in their places, so that no triangle is added that was not there:
/// the good one before a run of them, and at the run's last place the good one after it (a b b c c d: every new triangle has
/// two corners in one place). A run of one place can take only one of the two: the one that adds nothing at the strip's start or
/// end, elsewhere one thin triangle between neighbours. With none good in the strip: all the same vertex. Whether
/// anything was replaced.
inline bool MendStrip(std::uint16_t* strip, const Strip& s) {
    bool any = false;
    std::uint32_t k = 0;
    while (k < s.count) {
        if (s.Good(strip[k])) {
            ++k;
            continue;
        }
        std::uint32_t end = k;
        while (end < s.count && !s.Good(strip[end])) ++end;
        const bool before = k > 0, after = end < s.count;
        // No vertex at all for this part: its own lowest index, the nearest there is.
        const std::uint16_t fill = before ? strip[k - 1] : after ? strip[end] : static_cast<std::uint16_t>((std::min)(s.floor, std::int64_t{0xFFFF}));
        std::fill(strip + k, strip + end, fill);
        if (after && (end - k >= 2 || k == 1)) strip[end - 1] = strip[end];
        any = true;
        k = end;
    }
    return any;
}

/// Mends a model that Check calls broken (any other is left as it is): the strips, then every mesh's vertex range that does
/// not hold its strip. A mesh that changed is no longer merged with its neighbours, nor are two with filler indices without
/// a vertex between them: merged, the filler is drawn too, from one strip's end to the next one's start.
inline void Mend(std::uint8_t* meshes, std::uint32_t meshCount, std::uint16_t* indices, std::uint32_t indexCount,
                 std::uint32_t vertexBytes) {
    if (!Check(meshes, meshCount, indices, indexCount, vertexBytes).Broken()) return;
    const auto unmerge = [&](std::uint32_t i) {
        if (i >= meshCount) return;
        std::uint8_t* mesh = meshes + i * kMeshBytes;
        Put<std::uint8_t>(mesh, kMeshFlags, Get<std::uint8_t>(mesh, kMeshFlags) & static_cast<std::uint8_t>(~kMergeBit));
    };
    for (std::uint32_t i = 0; i < meshCount; ++i) {
        std::uint8_t* mesh = meshes + i * kMeshBytes;
        const Strip s = StripOf(mesh, indexCount, vertexBytes);
        if (s.checked) {
            std::uint16_t* strip = indices + s.first;
            bool changed = MendStrip(strip, s);
            const auto [low, high] = std::minmax_element(strip, strip + s.count);
            if (*low < Get<std::uint16_t>(mesh, kMeshMin) || *high > Get<std::uint16_t>(mesh, kMeshMax) || RangeOutside(mesh, s)) {
                Put(mesh, kMeshMin, *low);
                Put(mesh, kMeshMax, *high);
                changed = true;
            }
            if (changed) {
                unmerge(i);
                unmerge(i + 1);
            }
        }
        if (i + 1 < meshCount) {
            const std::uint32_t next = (std::min)(Get<std::uint32_t>(mesh + kMeshBytes, kMeshFirst), indexCount);
            for (std::uint32_t k = s.first + s.count; k < next; ++k) {
                if (s.Good(indices[k])) continue;
                unmerge(i + 1);
                break;
            }
        }
    }
}

}  // namespace rmre5::modelguard
