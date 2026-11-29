// A map's picture for the menus (stage_pictures.h, 2026-11-29): the Mercenaries panoramas and the chapter select's tiles.
#include <catch_amalgamated.hpp>

#include <cstdio>
#include <cstring>
#include <cwchar>

#include "../adapters/re5/src/stage_pictures.h"

using namespace rmre5;

namespace {
float Aspect(const StagePictureUv& uv, int width, int height) {
    return (uv.u1 - uv.u0) * static_cast<float>(width) / ((uv.v1 - uv.v0) * static_cast<float>(height));
}
}  // namespace

TEST_CASE("Every Mercenaries stage shows its own panorama", "[pictures]") {
    for (int stage = 0; stage < 8; ++stage) {
        const auto source = StagePictureFor(stage);
        REQUIRE(source);
        CHECK(std::wcscmp(source->archive, L"MerceResource.arc") == 0);
        char entry[64];
        std::snprintf(entry, sizeof(entry), "id\\jpn\\merce\\merce_%02d_360_NOMIP_BM", stage + 1);
        CHECK(std::strcmp(source->entry, entry) == 0);
        CHECK(source->tile == -1);
        const StagePictureUv uv = StagePictureArea(*source, 1024, 512);
        CHECK(uv.u0 == 0.0f);
        CHECK(uv.u1 == 1.0f);
        CHECK(uv.v0 == kMercePanoramaTop);
        CHECK(uv.v1 == kMercePanoramaBottom);
        CHECK(Aspect(uv, 1024, 512) == Catch::Approx(kStagePictureAspect).epsilon(0.01));
    }
}

TEST_CASE("A campaign area shows its chapter picture, cut to the panoramas' shape inside its own tile", "[pictures]") {
    // The Volcano: tm117 (1024 x 384), the third tile of its second row.
    const auto volcano = StagePictureFor(508);
    REQUIRE(volcano);
    CHECK(std::wcscmp(volcano->archive, L"MenuResource.arc") == 0);
    CHECK(std::strcmp(volcano->entry, "id\\jpn\\menu\\tm117_360_NOMIP_BM") == 0);
    CHECK(volcano->tile == 5);
    const StagePictureUv uv = StagePictureArea(*volcano, 1024, 384);
    CHECK(uv.u0 == Catch::Approx((2.0f * 1024.0f / 3.0f + kChapterTileInset) / 1024.0f));
    CHECK(uv.u1 == Catch::Approx((1024.0f - kChapterTileInset) / 1024.0f));
    CHECK(uv.v0 > 192.0f / 384.0f);
    CHECK(uv.v1 < 1.0f);
    CHECK((uv.v0 + uv.v1) * 0.5f == Catch::Approx((192.0f + 96.0f) / 384.0f));  // centred in its row
    CHECK(Aspect(uv, 1024, 384) == Catch::Approx(kStagePictureAspect));

    // Each listed area's picture lies inside its own tile of a 1024 x 1024 atlas (tm117's two rows: 1024 x 384).
    for (const int stage : {100, 104, 108, 113, 114, 204, 308, 503, 506, 508, 511}) {
        const auto source = StagePictureFor(stage);
        REQUIRE(source);
        REQUIRE(source->tile >= 0);
        const bool short117 = std::strstr(source->entry, "tm117") != nullptr;
        const int height = short117 ? 384 : 1024;
        CHECK(source->tile < (short117 ? 6 : 15));
        const StagePictureUv a = StagePictureArea(*source, 1024, height);
        const float column = static_cast<float>(source->tile % 3), row = static_cast<float>(source->tile / 3);
        CHECK(a.u0 * 1024.0f >= column * kChapterTileWidth);
        CHECK(a.u1 * 1024.0f <= (column + 1.0f) * kChapterTileWidth);
        CHECK(a.v0 * static_cast<float>(height) >= row * kChapterTileHeight);
        CHECK(a.v1 * static_cast<float>(height) <= (row + 1.0f) * kChapterTileHeight);
        CHECK(Aspect(a, 1024, height) == Catch::Approx(kStagePictureAspect));
    }
}

TEST_CASE("A campaign area at a Mercenaries stage's place shows that panorama; an unknown one shows none", "[pictures]") {
    const auto village = StagePictureFor(202);
    REQUIRE(village);
    CHECK(std::strcmp(village->entry, "id\\jpn\\merce\\merce_03_360_NOMIP_BM") == 0);
    CHECK(StagePictureFor(500)->entry == StagePictureFor(6)->entry);  // Ship Deck
    for (const int stage : {-1, 8, 99, 109, 300, 505, 700, 704}) CHECK_FALSE(StagePictureFor(stage));
}
