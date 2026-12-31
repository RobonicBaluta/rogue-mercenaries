#include "../adapters/re5/src/screen_coordinates.h"
#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/combat_hud.h"

#include <catch_amalgamated.hpp>

#include <vector>

using namespace rmre5::screencoordinates;

TEST_CASE("Boss pips count down through the current phase and reset for the next fight", "[combat_hud][hud]") {
    using rmre5::combathud::LitPhasePips;
    CHECK(LitPhasePips(1, 3) == 3);
    CHECK(LitPhasePips(2, 3) == 2);
    CHECK(LitPhasePips(3, 3) == 1);
    CHECK(LitPhasePips(1, 2) == 2);
    CHECK(LitPhasePips(2, 2) == 1);
    CHECK(LitPhasePips(1, 1) == 0);  // no phase row
    CHECK(LitPhasePips(0, 0) == 0);
    CHECK(LitPhasePips(0, 3) == 3);
    CHECK(LitPhasePips(4, 3) == 1);
}

TEST_CASE("Arena intel credits only the hit's observed health loss", "[combat_hud]") {
    using rmre5::combathud::HealthRemoved;
    CHECK(HealthRemoved(1000, 450, 550) == 550);
    CHECK(HealthRemoved(450, 0, 4840) == 450);
    CHECK(HealthRemoved(450, -100, 4840) == 450);
    CHECK(HealthRemoved(450, 450, 200) == 0);
    CHECK(HealthRemoved(0, -100, 200) == 0);
    CHECK(HealthRemoved(450, 500, 200) == 0);
    CHECK(HealthRemoved(450, 200, 50) == 50);
    CHECK(HealthRemoved(450, 200, 0) == 0);
}

TEST_CASE("Compact arena intel shows the shared keyring once and fits both player views", "[combat_hud]") {
    using namespace rmre5::combathud;
    CHECK(Keys(true, true) == KeyLocation::Team);
    CHECK(Keys(true, false) == KeyLocation::First);
    CHECK(Keys(false, true) == KeyLocation::Second);
    CHECK(Keys(false, false) == KeyLocation::Hidden);
    CHECK(CompactFont(2) > CompactFont(1));
    CHECK(CompactFont(1) > CompactFont(0));
    CHECK(Place(Strip::Team, 1280, 0, 240, 45).width == 0);
    for (const auto display : {Size{1280,800}, Size{1920,1080}, Size{3840,2160}, Size{3440,1440}, Size{800,600}}) {
        for (int size : {0, 1, 2}) {
            for (float width : {70.f, 485.f, 1600.f}) {
                const auto team = Place(Strip::Team, display.width, display.height, width, CompactFont(size)+8.f);
                const auto p1 = Place(Strip::First, display.width, display.height, width, CompactFont(size)+8.f);
                const auto p2 = Place(Strip::Second, display.width, display.height, width, CompactFont(size)+8.f);
                CAPTURE(display.width, display.height, size, width);
                for (const auto& box : {team, p1, p2}) {
                    CHECK(box.x >= 0);
                    CHECK(box.x + box.width <= display.width);
                    CHECK(box.y >= 0);
                    CHECK(box.y + box.height <= display.height);
                }
                CHECK(team.y < display.height * .5f);
                CHECK(team.y + team.height > display.height * .5f);
                CHECK(p1.y + p1.height < team.y);
                CHECK(p2.y > team.y + team.height);
            }
        }
    }
}

TEST_CASE("Intermission rows and grid cells fit their player viewport", "[intermission_layout]") {
    using namespace rmre5::intermissionlayout;
    const auto encloses = [](Rect parent, Rect child) {
        // Fractional cells can end a few ULPs past a mathematical boundary.
        return child.left >= parent.left - 0.001f && child.right <= parent.right + 0.001f &&
               child.top >= parent.top - 0.001f && child.bottom <= parent.bottom + 0.001f;
    };
    for (bool split : {false, true}) {
        for (int size = 0; size <= 2; ++size) {
            for (bool grid : {false, true}) {
                CAPTURE(split, size, grid);
                const Layout layout = Make(split, size, grid);
                const Rect viewport{0, 0, 1280, split ? 360.0f : 720.0f};
                REQUIRE(encloses(viewport, layout.panel));
                REQUIRE(encloses(layout.panel, layout.header));
                REQUIRE(encloses(layout.panel, layout.help));
                REQUIRE(layout.header.bottom < layout.list.top);
                REQUIRE(layout.listRows >= 2);
                std::vector<Rect> boxes;
                for (int i = 0; i < layout.listRows; ++i) {
                    const Rect row = layout.Row(i, false);
                    REQUIRE(encloses(layout.list, row));
                    REQUIRE(row.Height() >= layout.rowSize);
                    boxes.push_back(row);
                }
                if (grid) {
                    REQUIRE(layout.grid.right < layout.list.left);
                    REQUIRE(layout.help.top > layout.list.bottom);
                    for (int i = 0; i < 9; ++i) {
                        const Rect cell = layout.Row(i, true);
                        REQUIRE(encloses(layout.grid, cell));
                        REQUIRE(cell.Height() >= layout.rowSize * 2 + layout.detailSize);
                        boxes.push_back(cell);
                    }
                } else {
                    REQUIRE(layout.help.left > layout.list.right);
                }
                for (const Rect& box : boxes) {
                    const float x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
                    REQUIRE(std::count_if(boxes.begin(), boxes.end(), [&](Rect other) { return other.Contains(x, y); }) == 1);
                    REQUIRE_FALSE(box.Contains(box.right, y));
                    REQUIRE_FALSE(box.Contains(x, box.bottom));
                }
            }
        }
    }
}

TEST_CASE("Menu portraits hold a square frame at every menu text size", "[menu_art]") {
    using namespace rmre5::intermissionlayout;
    for (const bool compact : {false, true}) {
        for (const int textSize : {0, 1, 2}) {
            const auto help = Make(compact, textSize, false).help;
            const float pad = compact ? 10.0f : 17.0f;
            const Rect column{help.left + pad, help.top + pad, help.right - pad, help.bottom - pad};
            const auto frame = PortraitSlot(column, compact);
            CHECK(frame.Width() == (compact ? 96.0f : 196.0f));
            CHECK(frame.Height() == frame.Width());
            CHECK(frame.bottom == column.bottom);
            CHECK(frame.top - pad - column.top > 3 * Make(compact, textSize, false).helpSize);
        }
    }
    for (const auto art : {Size{736, 736}, Size{1500, 500}, Size{500, 1500}}) {
        const auto uv = SquarePortraitUV(art.width, art.height);
        CHECK(uv.left >= 0.0f);
        CHECK(uv.right <= 1.0f);
        CHECK(uv.top == 0.0f);
        CHECK(uv.bottom <= 1.0f);
        CHECK(std::abs(uv.Width() * art.width - uv.Height() * art.height) < 0.001f);
    }
}

TEST_CASE("Overlay cursor follows the render target", "[screen_coordinates]") {
    SECTION("Client positions map to different render resolutions without clamping") {
        const Point center = Map({960.0f, 540.0f}, {1920.0f, 1080.0f}, {3840.0f, 2160.0f});
        REQUIRE(center.x == 1920.0f);
        REQUIRE(center.y == 1080.0f);
        const Point outside = Map({-10.0f, 1200.0f}, {1920.0f, 1080.0f}, {3840.0f, 2160.0f});
        REQUIRE(outside.x == -20.0f);
        REQUIRE(outside.y == 2400.0f);
    }
    SECTION("Different horizontal and vertical ratios and matching sizes") {
        const Point mapped = Map({200.0f, 300.0f}, {800.0f, 600.0f}, {1920.0f, 1080.0f});
        REQUIRE(mapped.x == 480.0f);
        REQUIRE(mapped.y == 540.0f);
        const Point same = Map({300.0f, 400.0f}, {1280.0f, 720.0f}, {1280.0f, 720.0f});
        REQUIRE(same.x == 300.0f);
        REQUIRE(same.y == 400.0f);
    }
    SECTION("Resize preserves position and clamps to drawable pixels") {
        const Point scaled = ResizeCursor({960.0f, 540.0f}, {1920.0f, 1080.0f}, {1280.0f, 720.0f});
        REQUIRE(scaled.x == 640.0f);
        REQUIRE(scaled.y == 360.0f);
        const Point edge = ResizeCursor({-10.0f, 1080.0f}, {1920.0f, 1080.0f}, {1280.0f, 720.0f});
        REQUIRE(edge.x == 0.0f);
        REQUIRE(edge.y == 719.0f);
    }
    SECTION("Invalid dimensions leave position unchanged") {
        const Point pos{42.0f, 17.0f};
        const Point mapped = Map(pos, {0.0f, 720.0f}, {3840.0f, 2160.0f});
        const Point resized = ResizeCursor(pos, {1920.0f, 1080.0f}, {1280.0f, 0.0f});
        REQUIRE(mapped.x == pos.x);
        REQUIRE(mapped.y == pos.y);
        REQUIRE(resized.x == pos.x);
        REQUIRE(resized.y == pos.y);
    }
}
