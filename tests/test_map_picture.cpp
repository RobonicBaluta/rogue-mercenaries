// Pictures of the maps the game has none for, taken from the player's own game (map_picture.h, 2026-11-29).
#include <catch_amalgamated.hpp>

#include <vector>

#include "../adapters/re5/src/map_picture.h"

using namespace rmre5::map_picture;
using rmre5::kStagePictureAspect;

TEST_CASE("A map picture is the frame's band at the pictures' shape, above the game's health and gun", "[map_picture]") {
    const auto hd = PictureBand(1280, 720);
    REQUIRE(hd);
    CHECK(hd->x == 0);
    CHECK(hd->w == 1280);
    CHECK(hd->h == 400);                                  // 1280 / 3.2
    CHECK(hd->y == static_cast<int>(720 * kBandCentre) - 200);
    CHECK(hd->y + hd->h <= 720 * 3 / 4);                  // clear of the bottom quarter (the game's health and gun)
    // A tall frame (the Deck's 1280 x 800) and a 4K one: always inside the frame, the same shape.
    for (const auto& [w, h] : std::vector<std::pair<int, int>>{{1280, 800}, {3840, 2160}, {1024, 768}}) {
        const auto b = PictureBand(w, h);
        REQUIRE(b);
        CHECK(b->x >= 0);
        CHECK(b->y >= 0);
        CHECK(b->x + b->w <= w);
        CHECK(b->y + b->h <= h);
        CHECK(static_cast<float>(b->w) / static_cast<float>(b->h) == Catch::Approx(kStagePictureAspect).epsilon(0.01));
    }
    // A very wide frame (32:9) is too short for the whole width: a centred part of it.
    const auto wide = PictureBand(5120, 1440);
    REQUIRE(wide);
    CHECK(wide->h == 1440);
    CHECK(wide->w == static_cast<int>(1440 * kStagePictureAspect));
    CHECK(wide->x == (5120 - wide->w) / 2);
    CHECK_FALSE(PictureBand(200, 90));
}

TEST_CASE("The band is shrunk to the saved size by averaging, as BGR rows", "[map_picture]") {
    // A 8 x 4 frame: the left half blue-green-red (10, 20, 30), the right half (50, 60, 70); a 2 x 1 result averages each half.
    constexpr int w = 8, h = 4, pitch = 10;  // a row padded past its width
    std::vector<std::uint32_t> frame(static_cast<std::size_t>(pitch) * h, 0xFFFFFFFFu);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) frame[static_cast<std::size_t>(y) * pitch + x] = x < 4 ? 0xFF1E140Au : 0xFF463C32u;
    const auto out = Shrink(frame.data(), w, h, pitch, Band{0, 0, w, h}, 2, 1);
    REQUIRE(out.size() == 6);
    CHECK(out[0] == 10);
    CHECK(out[1] == 20);
    CHECK(out[2] == 30);
    CHECK(out[3] == 50);
    CHECK(out[4] == 60);
    CHECK(out[5] == 70);
    // The padding past the width is never read; a band outside the frame gives nothing.
    CHECK(Shrink(frame.data(), w, h, pitch, Band{4, 0, 8, 4}, 2, 1).empty());
    CHECK(Shrink(frame.data(), w, h, pitch, Band{0, 0, w, h}, 16, 1).empty());  // never grown
}

TEST_CASE("A picture is taken once, for a campaign map the game has none for, after a quiet moment", "[map_picture]") {
    Moment m;
    m.stage = 505;  // the Engine Room
    m.quietFor = kQuietSeconds;
    CHECK(ShouldTake(m));
    Moment early = m;
    early.quietFor = kQuietSeconds - 0.5;
    CHECK_FALSE(ShouldTake(early));
    auto split = m;  // split screen: never (both halves and their rings would be in it)
    split.split = true;
    CHECK_FALSE(ShouldTake(split));
    Moment pictured = m;
    pictured.gamePicture = true;  // the Volcano: the chapter select's own
    CHECK_FALSE(ShouldTake(pictured));
    Moment saved = m;
    saved.saved = true;
    CHECK_FALSE(ShouldTake(saved));
    Moment asked = m;
    asked.askedThisSession = true;
    CHECK_FALSE(ShouldTake(asked));
    Moment merc = m;
    merc.stage = 2;  // a Mercenaries stage always has its panorama
    CHECK_FALSE(ShouldTake(merc));
    merc.stage = 40;  // a fan map made over one has its own look
    CHECK(ShouldTake(merc));
    merc.stage = 92;  // El Gigante's arena is on a campaign map, which has its own
    CHECK_FALSE(ShouldTake(merc));
    CHECK(FileName(505) == L"stage_505_v2.jpg");
    // The first kind of name is the old pictures', deleted when the folder opens; nothing else is.
    CHECK(OldFileName(L"stage_105.jpg"));
    CHECK_FALSE(OldFileName(L"stage_105_v2.jpg"));
    CHECK_FALSE(OldFileName(L"stage_.jpg"));
    CHECK_FALSE(OldFileName(L"notes.jpg"));
    CHECK_FALSE(OldFileName(L"stage_10a.jpg"));
}
