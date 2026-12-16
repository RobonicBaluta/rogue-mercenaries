// A model whose parts point past its vertices (adapters/re5/src/model_guard.h; Discord "black screen after arena 39.c",
// 2026-12-16: the Sherry models' hidden parts, every index of one the same number far past the last vertex).
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <vector>

#include "../adapters/re5/src/model_guard.h"

using namespace rmre5::modelguard;

namespace {

constexpr std::uint32_t kStride = 32;
constexpr std::uint8_t kMergeBits = 0x29;  // the player models' pass (0x0058D770)

struct Model {
    std::vector<std::uint8_t> meshes;
    std::vector<std::uint16_t> indices;
    std::uint32_t vertexBytes = 0;

    std::uint32_t Count() const { return static_cast<std::uint32_t>(meshes.size() / kMeshBytes); }
    std::uint8_t* Mesh(std::uint32_t i) { return meshes.data() + i * kMeshBytes; }
    // A part whose strip is `strip`, two filler indices after it (as the game's files have between strips).
    void Add(const std::vector<std::uint16_t>& strip, std::uint16_t low, std::uint16_t high, std::int32_t base = 0,
             std::uint32_t vertexOffset = 0, std::uint16_t filler = 0, std::uint8_t flags = kMergeBits) {
        const std::uint32_t i = Count();
        meshes.resize(meshes.size() + kMeshBytes);
        Put<std::uint8_t>(Mesh(i), kMeshStride, kStride);
        Put<std::uint8_t>(Mesh(i), kMeshFlags, flags);
        Put<std::uint32_t>(Mesh(i), kMeshVertexOffset, vertexOffset);
        Put<std::uint32_t>(Mesh(i), kMeshFirst, static_cast<std::uint32_t>(indices.size()));
        Put<std::uint32_t>(Mesh(i), kMeshCount, static_cast<std::uint32_t>(strip.size()));
        Put<std::int32_t>(Mesh(i), kMeshBase, base);
        Put<std::uint16_t>(Mesh(i), kMeshMin, low);
        Put<std::uint16_t>(Mesh(i), kMeshMax, high);
        indices.insert(indices.end(), strip.begin(), strip.end());
        indices.insert(indices.end(), 2, filler);
    }
    Report Look() const {
        return Check(meshes.data(), Count(), indices.data(), static_cast<std::uint32_t>(indices.size()), vertexBytes);
    }
    void Fix() { Mend(meshes.data(), Count(), indices.data(), static_cast<std::uint32_t>(indices.size()), vertexBytes); }
    std::uint16_t Low(std::uint32_t i) { return Get<std::uint16_t>(Mesh(i), kMeshMin); }
    std::uint16_t High(std::uint32_t i) { return Get<std::uint16_t>(Mesh(i), kMeshMax); }
    bool Merged(std::uint32_t i) { return (Get<std::uint8_t>(Mesh(i), kMeshFlags) & kMergeBits) == kMergeBits; }
    std::vector<std::uint16_t> StripAt(std::uint32_t i) {
        const auto first = indices.begin() + Get<std::uint32_t>(Mesh(i), kMeshFirst);
        return {first, first + Get<std::uint32_t>(Mesh(i), kMeshCount)};
    }
};

// The triangles of a strip that cover anything (no two corners in one place, all below `limit`), as the card turns them:
// the corners in their order round, from the lowest.
std::multiset<std::array<std::uint16_t, 3>> Triangles(const std::vector<std::uint16_t>& strip, std::uint32_t limit = 0x10000) {
    std::multiset<std::array<std::uint16_t, 3>> out;
    for (std::size_t i = 2; i < strip.size(); ++i) {
        std::array<std::uint16_t, 3> t{strip[i - 2], strip[i - 1], strip[i]};
        if (i % 2) std::swap(t[0], t[1]);  // every other triangle of a strip is turned round
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2] || *std::max_element(t.begin(), t.end()) >= limit) continue;
        std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
        out.insert(t);
    }
    return out;
}

}  // namespace

TEST_CASE("a hidden part whose indices are all one number past the vertices reads a vertex the model has", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({0, 1, 2, 3}, 0, 3);
    m.Add({64380, 64380, 64380, 64380, 64380}, 64380, 4);  // Sherry's: the range the wrong way round too
    m.Add({5, 6, 7}, 5, 7);
    const Report before = m.Look();
    CHECK(before.Broken());
    CHECK(before.meshes == 3);
    CHECK(before.strips == 1);
    CHECK(before.indices == 5);
    CHECK(before.ranges == 1);
    CHECK(before.bytesPast == (64380 - 100 + 1) * static_cast<std::int64_t>(kStride));

    m.Fix();
    CHECK_FALSE(m.Look().Broken());
    CHECK(Triangles(m.StripAt(1)).empty());  // as invisible as it was
    CHECK(m.Low(1) == 0);
    CHECK(m.High(1) == 0);
    CHECK_FALSE(m.Merged(1));  // its range no longer follows its neighbours': drawn on its own
    CHECK_FALSE(m.Merged(2));
    CHECK(m.StripAt(0) == std::vector<std::uint16_t>{0, 1, 2, 3});
    CHECK(m.StripAt(2) == std::vector<std::uint16_t>{5, 6, 7});
    CHECK(m.Low(2) == 5);
    CHECK(m.High(2) == 7);
}

TEST_CASE("a model that names only its own vertices is left byte for byte", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({0, 1, 2, 99}, 0, 99);
    m.Add({0, 1, 2, 9}, 0, 9, 50, 0, 0xCDCD);              // filler past the vertices (eight of the game's own have it)
    m.Add({0, 1, 49}, 10, 20, 0, 50 * kStride);            // indices outside the range it claims, all the model's own
    m.Add({}, 0, 0);                                       // no strip
    Put<std::uint8_t>(m.Mesh(3), kMeshStride, std::uint8_t{0});
    const Model was = m;
    CHECK_FALSE(m.Look().Broken());
    m.Fix();
    CHECK(m.meshes == was.meshes);
    CHECK(m.indices == was.indices);
}

TEST_CASE("the last vertex counts the stream's offset and the base added to each index", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({0, 1, 39}, 0, 39, 20, 40 * kStride);
    CHECK_FALSE(m.Look().Broken());
    m.Add({0, 1, 40}, 0, 39, 20, 40 * kStride);  // one past
    CHECK(m.Look().strips == 1);
    CHECK(m.Look().indices == 1);
    CHECK(m.Look().bytesPast == kStride);
    Model back;
    back.vertexBytes = 100 * kStride;
    back.Add({10, 11, 109}, 10, 109, -10);  // a base below zero
    CHECK_FALSE(back.Look().Broken());
    back.Add({10, 11, 110}, 10, 109, -10);
    CHECK(back.Look().strips == 1);
    Model outside;  // a part whose vertices would all lie past the end: one index, the least far
    outside.vertexBytes = 100 * kStride;
    outside.Add({7, 8, 9}, 7, 9, 0, 200 * kStride);
    CHECK(outside.Look().strips == 1);
    outside.Fix();
    CHECK(outside.StripAt(0) == std::vector<std::uint16_t>{0, 0, 0});
}

TEST_CASE("a strip only partly past the vertices keeps its good triangles and gains none", "[render]") {
    const std::uint16_t far = 60000;
    const std::vector<std::vector<std::uint16_t>> strips = {
        {0, 1, 2, 3, far, far, 4, 5, 6},
        {0, 1, 2, far, far, far, far, 7, 8, 9},
        {far, far, far, 4, 5, 6},
        {far, 4, 5, 6},
        {4, far, 5, 6},
        {4, 5, far, 6},
        {4, 5, 6, far},
        {4, 5, 6, far, far, far},
        {far, far, 4, 5, 6, far, far, 7, 8, 9, far, far},
    };
    for (const auto& strip : strips) {
        Model m;
        m.vertexBytes = 100 * kStride;
        m.Add(strip, 0, 9);
        m.Fix();
        CAPTURE(strip);
        CHECK_FALSE(m.Look().Broken());
        CHECK(Triangles(m.StripAt(0)) == Triangles(strip, 100));
        CHECK(m.StripAt(0).size() == strip.size());
    }
    // One place alone cannot do it: the triangle between its neighbours, no more.
    Model one;
    one.vertexBytes = 100 * kStride;
    one.Add({0, 1, 2, far, 3, 4, 5}, 0, 5);
    one.Fix();
    CHECK(Triangles(one.StripAt(0)).size() == Triangles({0, 1, 2, far, 3, 4, 5}, 100).size() + 1);
}

TEST_CASE("in a model that is mended every range holds its strip, and bad filler is never drawn", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({0, 1, 2}, 0, 2);
    m.Add({3, 4, 5}, 3, 5, 0, 0, 64380);  // the filler after it is drawn when the next part is merged with it
    m.Add({6, 7, 8}, 6, 8);
    m.Add({9, 10, 30}, 9, 11);            // a range that leaves out an index
    m.Add({12, 13, 14}, 12, 14);
    m.Add({15, 16, 17}, 15, 17);
    m.Add({64380, 64380, 64380}, 18, 18);
    m.Fix();
    CHECK(m.Merged(1));
    CHECK_FALSE(m.Merged(2));
    CHECK(m.Low(3) == 9);
    CHECK(m.High(3) == 30);
    CHECK_FALSE(m.Merged(3));
    CHECK_FALSE(m.Merged(4));
    CHECK(m.Merged(5));
    CHECK_FALSE(m.Merged(6));
    CHECK(m.StripAt(6) == std::vector<std::uint16_t>{0, 0, 0});
    CHECK(Get<std::uint8_t>(m.Mesh(2), kMeshFlags) == (kMergeBits & ~kMergeBit));  // the loader's own bit, no other
}

TEST_CASE("a mended part is drawn on its own even when its range still holds", "[render]") {
    // The filler after it led into its old indices: merged, the card would now draw a triangle from its one vertex.
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({60000, 60000, 60000, 60000}, 0, 9);
    m.indices[4] = 5;
    m.indices[5] = 10;
    m.Add({10, 11, 12}, 10, 12);
    m.Add({13, 14, 15}, 13, 15);
    m.Fix();
    CHECK(m.Low(0) == 0);
    CHECK(m.High(0) == 9);
    CHECK_FALSE(m.Merged(0));
    CHECK_FALSE(m.Merged(1));
    CHECK(m.Merged(2));

    // Filler without a vertex after a part with no strip of its own.
    Model empty;
    empty.vertexBytes = 100 * kStride;
    empty.Add({64380, 64380, 64380}, 0, 0);
    empty.Add({}, 1, 1, 0, 0, 64380);
    empty.Add({2, 3, 4}, 2, 4);
    empty.Fix();
    CHECK_FALSE(empty.Merged(2));
}

TEST_CASE("a base below zero leaves the first indices without a vertex too", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({12, 13, 9}, 9, 13, -10);
    CHECK(m.Look().strips == 1);
    CHECK(m.Look().indices == 1);
    CHECK(m.Look().ranges == 1);
    CHECK(m.Look().bytesPast == 0);
    m.Add({60000, 60000, 60000}, 10, 10, -10);
    m.Fix();
    CHECK_FALSE(m.Look().Broken());
    CHECK(m.StripAt(0) == std::vector<std::uint16_t>{12, 13, 13});
    CHECK(m.StripAt(1) == std::vector<std::uint16_t>{10, 10, 10});  // the model's first vertex
}

TEST_CASE("a strip that runs past the index buffer is read and written only inside it", "[render]") {
    Model m;
    m.vertexBytes = 100 * kStride;
    m.Add({64380, 64380, 64380}, 0, 2);
    Put<std::uint32_t>(m.Mesh(0), kMeshCount, 1000u);
    m.Add({1, 2, 3}, 1, 3);
    Put<std::uint32_t>(m.Mesh(1), kMeshFirst, 5000u);
    CHECK(m.Look().strips == 1);
    m.indices.push_back(64380);  // past what the model counts
    Mend(m.meshes.data(), m.Count(), m.indices.data(), static_cast<std::uint32_t>(m.indices.size() - 1), m.vertexBytes);
    CHECK(m.indices.back() == 64380);
}
