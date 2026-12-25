// The night's sky (desk visibility-during-night, the user 2026-12-18: "I think night mode for maps would work 100 times better
// if you just changed the skybox by the one in the night terror mod or in the Desperate Escape DLC. The effect now makes half
// of the maps very uncomfortable."): every map night falls on has its sky made night from Desperate Escape's, the darkening
// is light, and the pictures are drawn as the look says.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/night_sky_math.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;
namespace ns = rmre5::nightsky;

namespace {

ns::Config Shipped() { return ns::Parse(json::parse(test::ReadText(test::ConfigDir() / "look_skies.json"))); }

ns::Picture Filled(int w, int h, const std::function<dxt::Rgba(int x, int y)>& at) {
    ns::Picture p;
    p.width = w;
    p.height = h;
    p.px.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) p.At(x, y) = at(x, y);
    return p;
}

float Lum(const dxt::Rgba& c) { return ns::Luma(c.r, c.g, c.b); }

// A day panorama: a bright blue-white sky down to 3/4, green land under it, one dark tree column standing over the horizon.
ns::Picture Day(int w, int h) {
    return Filled(w, h, [=](int x, int y) {
        if (y >= h * 3 / 4) return dxt::Rgba{70, 140, 60, 255};
        if (x < 4 && y >= h * 3 / 4 - 4) return dxt::Rgba{30, 60, 30, 255};  // the tree
        return dxt::Rgba{190, 210, 240, 255};
    });
}
// The night: dark blue-grey clouds with a lighter band, its horizon half way down, black under it.
ns::Picture Night(int w, int h) {
    return Filled(w, h, [=](int, int y) {
        if (y >= h / 2) return dxt::Rgba{5, 5, 5, 255};
        return y % 4 < 2 ? dxt::Rgba{50, 60, 75, 255} : dxt::Rgba{90, 100, 115, 255};
    });
}

std::vector<ns::Level> Levels(const ns::Picture& top, bool dxt1) {
    std::vector<ns::Level> out;
    ns::Picture p = top;
    while (true) {
        out.push_back({p.width, p.height, ns::Encode(p, dxt1)});
        if (p.width == 1 && p.height == 1) break;
        p = ns::Half(p);
    }
    return out;
}

}  // namespace

TEST_CASE("every map night falls on has its sky made night from Desperate Escape's", "[night_sky]") {
    const ns::Config config = Shipped();
    CHECK(config.errors.empty());
    for (const auto& e : config.errors) UNSCOPED_INFO(e);
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    const auto& looks = content->economy().map_looks;
    for (const auto& [id, sky] : config.looks) {
        INFO("look " << id);
        CHECK(looks.Find(id) != nullptr);  // a look of economy.json
    }
    const ns::Sky* night = config.Of("night");
    REQUIRE(night != nullptr);
    CHECK(night->archive == "s702");  // Desperate Escape's Loading Yard, its night sky
    CHECK(ns::Lower(night->texture) == "stage\\s702\\scr\\scr01\\s509_sky_bm");
    const auto* look = looks.Find("night");
    REQUIRE(look != nullptr);
    for (const int key : look->maps) {
        const MapDef* map = content->FindMapByStage(key);
        REQUIRE(map != nullptr);
        const int stage = map->LoadedStage() < 100 ? 400 + map->LoadedStage() : map->LoadedStage();  // Mercenaries 0..7: s400..s407
        const std::string folder = "stage\\s" + std::to_string(stage) + "\\";
        INFO(map->name << " (" << folder << ")");
        CHECK(std::any_of(night->targets.begin(), night->targets.end(),
                          [&](const ns::Target& t) { return t.fill == ns::Fill::Sky && t.texture.rfind(folder, 0) == 0; }));
    }
    // Nemesis' arena (desk nemesis-as-a-boss): Public Assembly (Campaign) is always fought at night there, its sky graded.
    const MapDef* nemesis = content->FindMapByStage(content->economy().nemesis.key);
    REQUIRE(nemesis != nullptr);
    CHECK(nemesis->look == "night");
    const std::string nemesisFolder = "stage\\s" + std::to_string(nemesis->LoadedStage()) + "\\";
    CHECK(std::any_of(night->targets.begin(), night->targets.end(), [&](const ns::Target& t) { return t.texture.rfind(nemesisFolder, 0) == 0; }));
    for (const ns::Target& t : night->targets) {
        INFO(t.texture);
        CHECK(t.texture == ns::Lower(t.texture));
        if (t.fill == ns::Fill::Sky) CHECK(t.horizon > 0.5);  // photo skies: the horizon in their lower half
    }
}

TEST_CASE("each map's night clouds are the night's own size, as its sky model lays them (Discord \"Night Mode Is Weird\")", "[night_sky]") {
    // MrPatriot, 2026-12-24: "On the Campaign entrance map, the Skybox is sideways". The Checkpoint's sky model lays its
    // picture ten times round the sky; the whole night drawn into it stood the clouds on end.
    const ns::Config config = Shipped();
    const ns::Sky* night = config.Of("night");
    REQUIRE(night != nullptr);
    CHECK(night->repeats == Catch::Approx(3.13));  // Desperate Escape's own sky model (s702_01_tenkyu)
    REQUIRE(night->rows.size() >= 2);
    CHECK(ns::ElevationAt(night->rows, night->horizon) == Catch::Approx(0.0).margin(1.0));  // its horizon is the horizon
    int skies = 0;
    for (const ns::Target& t : night->targets) {
        if (t.fill != ns::Fill::Sky) continue;
        INFO(t.texture);
        ++skies;
        CHECK(t.repeats >= 2.5);  // every map's sky model lays its picture round more than once
        REQUIRE(t.rows.size() >= 2);
        // The clouds as wide as in Desperate Escape, measured on what is drawn: a night whose red climbs 4 a column (and
        // starts again every 64) drawn into a picture of the map's; its climb a column there, over the degrees its model
        // gives that column, is the night's columns a degree, as in Desperate Escape.
        constexpr int kNightW = 1024, kOwnW = 512;
        const ns::Picture saw = Filled(kNightW, 64, [](int x, int) { return dxt::Rgba{static_cast<std::uint8_t>(x * 4 % 256), 60, 80, 255}; });
        const ns::Picture made = ns::ComposeSky(Filled(kOwnW, 64, [](int, int) { return dxt::Rgba{190, 210, 240, 255}; }), saw, *night, t, ns::Grade{});
        REQUIRE(made.Ok());
        const double across = ns::Across(night->repeats, t.repeats);
        const int seen = across == std::round(across) ? kOwnW : kOwnW * 7 / 10;  // a share's seam band left out
        std::vector<double> climbs;
        for (int x = 0; x + 8 < seen; ++x) climbs.push_back((made.At(x + 8, 2).r - made.At(x, 2).r) / 8.0);
        std::nth_element(climbs.begin(), climbs.begin() + static_cast<std::ptrdiff_t>(climbs.size() / 2), climbs.end());
        const double nightColumns = climbs[climbs.size() / 2] / 4.0;  // a column of its own: its saw starting again left out
        const double ownDegrees = 360.0 / t.repeats / kOwnW;
        CHECK(nightColumns / ownDegrees == Catch::Approx(kNightW * night->repeats / 360.0).epsilon(0.16));
        // Its photo's horizon is near the true one (a table that is not its model's would miss it).
        CHECK(std::abs(ns::ElevationAt(t.rows, t.horizon)) <= 9.0);
    }
    CHECK(skies == 12);
    const ns::Target* checkpoint = night->Find("stage\\s100\\scr\\scr00\\n-sky_im");
    REQUIRE(checkpoint != nullptr);
    CHECK(ns::Across(night->repeats, checkpoint->repeats) < 0.35);  // a third of the night, no longer all of it
    const ns::Target* assembly = night->Find("stage\\s400\\scr\\scr01\\y-s400-skya_bm");
    REQUIRE(assembly != nullptr);
    CHECK(ns::Across(night->repeats, assembly->repeats) == 1.0);  // Public Assembly's was right: one whole night
    CHECK(ns::Across(3.13, 1.5) == 2.0);
    CHECK(ns::Across(4.0, 4.4) == 1.0);
    // Not known on either side: one whole night across, as before the models were measured.
    CHECK(ns::Across(0.0, 4.0) == 1.0);
    CHECK(ns::Across(3.13, 0.0) == 1.0);
    const ns::Config bare = ns::Parse(json::parse(R"({"looks": {"night": {"archive": "s702", "texture": "n", "repeats": 3.13,
        "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8}]}}})"));
    REQUIRE(bare.errors.empty());
    CHECK(ns::Across(bare.Of("night")->repeats, bare.Of("night")->targets.at(0).repeats) == 1.0);
}

TEST_CASE("night is seen through: the light dimmed a little, shade the game's own, a thin fog", "[night_sky][map_looks]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    const auto* night = content->economy().map_looks.Find("night");
    REQUIRE(night != nullptr);
    CHECK(night->light >= 0.65);        // was 0.5
    CHECK(night->least_light == 0.0);   // was 0.35: dark corners stayed black
    CHECK(night->fog_most <= 0.5);      // was 0.82 by 90 m: Desperate Escape's own is 0.54
    CHECK(night->fog_end >= 10000.0);
    CHECK(night->saturation >= 0.7);
    const double tintLuma = 0.2126 * night->tint[0] + 0.7152 * night->tint[1] + 0.0722 * night->tint[2];
    CHECK(tintLuma >= 0.8);
    CHECK(night->tint[2] >= night->tint[0]);  // still blue
}

TEST_CASE("a sky picture gets the night's clouds over its own land made night", "[night_sky]") {
    const ns::Picture day = Day(64, 32);
    const ns::Picture night = Night(32, 32);
    ns::Target t;
    t.fill = ns::Fill::Sky;
    t.horizon = 0.75;
    const auto nightMean = ns::MeanOf(night, 0, 16);
    REQUIRE(nightMean);
    const auto landMean = ns::MeanOf(day, 24);
    REQUIRE(landMean);
    const ns::Grade land = ns::GradeFor(*landMean, *nightMean, 0.25, 0.6);
    const ns::Picture made = ns::ComposeSky(day, night, 0.5, t, land);
    REQUIRE(made.Ok());
    // Its sky: the night's rows from its zenith to its horizon, stretched to the picture's own (16 rows into 24), every
    // column across; the day's blue-white is gone.
    for (int y = 0; y < 24; ++y) {
        const int ny = y * 16 / 24;
        const dxt::Rgba want = night.At(0, ny);
        CHECK(made.At(10, y).r == want.r);
        CHECK(made.At(10, y).b == want.b);
    }
    // Its land: the day's green, darker than the night sky's mean and toward its hue.
    const dxt::Rgba ground = made.At(10, 30);
    CHECK(Lum(ground) < Lum(day.At(10, 30)));
    CHECK(Lum(ground) < ns::Luma(static_cast<float>((*nightMean)[0]), static_cast<float>((*nightMean)[1]), static_cast<float>((*nightMean)[2])));
    CHECK(ground.g < 140);
    CHECK(made.At(10, 30).a == 255);
    // The seam's first row is between the sky's last and the land.
    CHECK(Lum(made.At(10, 24)) >= std::min(Lum(made.At(10, 23)), Lum(ground)) - 1.0f);
    CHECK(Lum(made.At(10, 24)) <= std::max(Lum(made.At(10, 23)), Lum(ground)) + 1.0f);

    // A keep band: the tree's dark texels stay its own (made night), the sky beside it is the night's.
    t.keep = 0.2;
    t.keepDark = 60;
    t.keepLight = 120;
    const ns::Picture kept = ns::ComposeSky(day, night, 0.5, t, land);
    const dxt::Rgba tree = kept.At(1, 22);
    const dxt::Rgba treeNight = land.Apply(day.At(1, 22));
    CHECK(tree.r == treeNight.r);
    CHECK(tree.g == treeNight.g);
    CHECK(kept.At(10, 22).r == made.At(10, 22).r);
    // Without the band the tree is gone under the night's clouds.
    CHECK(made.At(1, 22).b == night.At(0, 22 * 16 / 24).b);
}

TEST_CASE("a sky laid round many times gets a share of the night across, joined to itself where it repeats", "[night_sky]") {
    // The night: its columns go once round in a wave (it joins itself, as the game's does), its rows marked by green.
    constexpr double kPi = 3.14159265358979323846;
    const ns::Picture night = Filled(32, 32, [](int x, int y) {
        if (y >= 16) return dxt::Rgba{5, 5, 5, 255};
        return dxt::Rgba{static_cast<std::uint8_t>(std::lround(100.0 + 80.0 * std::cos(2.0 * kPi * x / 32.0))), static_cast<std::uint8_t>(y * 7), 90, 255};
    });
    const ns::Picture day = Day(64, 32);
    ns::Sky sky;
    sky.horizon = 0.5;
    sky.repeats = 2.0;
    ns::Target t;
    t.fill = ns::Fill::Sky;
    t.horizon = 0.75;
    t.repeats = 8.0;  // a quarter of the night across
    REQUIRE(ns::Across(sky.repeats, t.repeats) == Catch::Approx(0.25));
    // The share starts on a flat of the wave (its crest or its trough): its eight columns and the two before them that its
    // seam blends in (11..20 round the trough at 16, 27..4 round the crest at 0) differ least.
    const int s0 = static_cast<int>(std::lround(ns::CalmestStart(night, 16, 0.25) * 32));
    CHECK((s0 == 13 || s0 == 29));
    const auto col = [&](int c) { return ((c % 32) + 32) % 32; };
    const ns::Grade land = ns::GradeFor({70.0, 140.0, 60.0}, {80.0, 90.0, 100.0}, 0.25, 0.6);
    const ns::Picture made = ns::ComposeSky(day, night, sky, t, land);
    REQUIRE(made.Ok());
    // Eight of the night's columns over the picture's 64, rows stretched as before (row 4 of 24: the night's 2 of 16).
    CHECK(made.At(0, 4).r == night.At(s0, 2).r);
    CHECK(made.At(16, 4).r == night.At(col(s0 + 2), 2).r);
    CHECK(made.At(40, 4).r == night.At(col(s0 + 5), 2).r);  // the whole night across put column 20 here
    CHECK(made.At(40, 4).g == night.At(col(s0 + 5), 2).g);
    CHECK(std::abs(static_cast<int>(made.At(63, 4).r) - static_cast<int>(night.At(col(s0 - 1), 2).r)) <= 2);
    for (int x = 1; x < 64; ++x) {
        INFO("column " << x);
        CHECK(std::abs(static_cast<int>(made.At(x, 4).r) - static_cast<int>(made.At(x - 1, 4).r)) <= 16);
    }
    // A night that climbs across (and drops at its end): wherever the share starts, its last column would be far from the
    // night's before its first. The seam leads it there, where the model lays the next one, smoothly.
    const ns::Picture climb = Filled(32, 32, [](int x, int y) {
        if (y >= 16) return dxt::Rgba{5, 5, 5, 255};
        return dxt::Rgba{static_cast<std::uint8_t>(40 + 6 * x), static_cast<std::uint8_t>(y * 7), 90, 255};
    });
    const int c0 = static_cast<int>(std::lround(ns::CalmestStart(climb, 16, 0.25) * 32));
    const ns::Picture joined = ns::ComposeSky(day, climb, sky, t, land);
    REQUIRE(joined.Ok());
    CHECK(joined.At(0, 4).r == climb.At(c0, 2).r);
    REQUIRE(std::abs(climb.At(col(c0 + 7), 2).r - climb.At(col(c0 - 1), 2).r) > 20);  // what it would be without the seam
    CHECK(std::abs(static_cast<int>(joined.At(63, 4).r) - static_cast<int>(climb.At(col(c0 - 1), 2).r)) <= 2);
    const int ownStep = std::abs(static_cast<int>(climb.At(col(c0 - 1), 2).r) - static_cast<int>(climb.At(c0, 2).r));
    CHECK(std::abs(static_cast<int>(joined.At(63, 4).r) - static_cast<int>(joined.At(0, 4).r)) <= ownStep + 2);
    for (int x = 1; x < 64; ++x) {
        INFO("column " << x);
        CHECK(std::abs(static_cast<int>(joined.At(x, 4).r) - static_cast<int>(joined.At(x - 1, 4).r)) <= 8);
    }
    // Nearly a whole night across is one whole night: its last column the night's last, no blend.
    t.repeats = 2.2;
    REQUIRE(ns::Across(sky.repeats, t.repeats) == 1.0);
    const ns::Picture one = ns::ComposeSky(day, night, sky, t, land);
    CHECK(one.At(63, 4).r == night.At(31, 2).r);
    CHECK(one.At(32, 4).r == night.At(16, 2).r);
    CHECK(ns::CalmestStart(night, 16, 1.0) == 0.0);
    // A night with one bright cloud: the share is taken clear of it, its two ends alike.
    const ns::Picture cloud = Filled(64, 32, [](int x, int y) {
        if (y >= 16) return dxt::Rgba{5, 5, 5, 255};
        return x >= 10 && x < 14 ? dxt::Rgba{230, 230, 240, 255} : dxt::Rgba{60, 70, 80, 255};
    });
    const double from = ns::CalmestStart(cloud, 16, 0.25);
    const int f0 = static_cast<int>(std::lround(from * 64));
    for (int i = -4; i < 16; ++i) {  // its 16 columns and the 4 before them its seam blends in
        INFO("column " << (f0 + i + 64) % 64);
        CHECK(cloud.At((f0 + i + 64) % 64, 8).r == 60);
    }
    // ... and none of the cloud anywhere in what is drawn.
    ns::Target eight = t;
    eight.repeats = 8.0;  // a quarter of the night across again
    const ns::Picture clear = ns::ComposeSky(day, cloud, sky, eight, land);
    REQUIRE(clear.Ok());
    for (int x = 0; x < 64; ++x) {
        INFO("column " << x);
        CHECK(clear.At(x, 4).r == 60);
    }
}

TEST_CASE("each row of a sky gets the night's row at the same elevation", "[night_sky]") {
    const ns::Picture night = Filled(32, 32, [](int, int y) {
        if (y >= 16) return dxt::Rgba{5, 5, 5, 255};
        return dxt::Rgba{60, static_cast<std::uint8_t>(y * 7), 90, 255};
    });
    const ns::Picture day = Day(64, 32);
    const ns::Grade land = ns::GradeFor({70.0, 140.0, 60.0}, {60.0, 60.0, 90.0}, 0.25, 0.6);
    ns::Sky sky;
    sky.horizon = 0.5;
    sky.rows = {{0.0, 90.0}, {0.25, 30.0}, {0.5, 0.0}};  // its top quarter is the zenith's 60 degrees
    ns::Target t;
    t.fill = ns::Fill::Sky;
    t.horizon = 0.75;
    t.rows = {{0.0, 90.0}, {0.75, 0.0}};  // evenly down to its horizon
    CHECK(ns::ElevationAt(t.rows, 0.375) == Catch::Approx(45.0));
    CHECK(ns::RowAtElevation(sky.rows, 45.0) == Catch::Approx(0.1875));
    CHECK(ns::RowAtElevation(sky.rows, -20.0) == Catch::Approx(0.5));  // past the end: the end's
    const ns::Picture made = ns::ComposeSky(day, night, sky, t, land);
    REQUIRE(made.Ok());
    CHECK(made.At(10, 12).g == night.At(0, 6).g);    // 45 degrees: the night's row 6 (stretched would be its row 8)
    CHECK(made.At(10, 23).g == night.At(0, 15).g);   // just over its horizon: the night's last sky row
    CHECK(made.At(10, 0).g == night.At(0, 0).g);     // the zenith
    CHECK(made.At(10, 28).g < 140);                  // its land, made night
    // A row the model puts under the night's horizon gets the night's last sky row, never its land.
    t.rows = {{0.0, 90.0}, {0.5, 0.0}, {0.75, -10.0}};
    const ns::Picture low = ns::ComposeSky(day, night, sky, t, land);
    CHECK(low.At(10, 20).g == night.At(0, 15).g);
    CHECK(low.At(10, 20).g != night.At(0, 16).g);
}

TEST_CASE("a graded picture takes the night's hue and brightness and is never brighter", "[night_sky]") {
    const std::array<double, 3> night{60.0, 70.0, 80.0};
    const ns::Grade cloud = ns::GradeFor({200.0, 205.0, 215.0}, night, 0.25, 1.0);
    const dxt::Rgba white = cloud.Apply({200, 205, 215, 255});
    CHECK(Lum(white) == Catch::Approx(ns::Luma(60, 70, 80)).margin(3.0));
    CHECK(white.b > white.r);  // the night's blue
    CHECK(white.a == 255);
    const ns::Grade land = ns::GradeFor({200.0, 205.0, 215.0}, night, 0.25, 0.6);
    CHECK(Lum(land.Apply({200, 205, 215, 255})) < Lum(white));
    // A picture darker than the night stays as dark.
    const ns::Grade dark = ns::GradeFor({20.0, 20.0, 20.0}, night, 1.0, 1.0);
    const dxt::Rgba d = dark.Apply({20, 20, 20, 255});
    CHECK(Lum(d) <= 21.0f);
}

TEST_CASE("the night's levels match the game's, and a picture with holes keeps them", "[night_sky]") {
    const ns::Picture night = Night(64, 64);
    ns::Sky sky;
    sky.horizon = 0.5;
    ns::Target t;
    t.fill = ns::Fill::Sky;
    t.horizon = 0.75;
    for (const bool dxt1 : {true, false}) {
        INFO((dxt1 ? "DXT1" : "DXT5"));
        const auto own = Levels(Day(64, 32), dxt1);
        const ns::Made made = ns::MakeNight(own, dxt1, night, sky, t);
        INFO(made.how);
        REQUIRE(made.levels.size() == own.size());
        CHECK(made.how == "sky, 1.00 of the night across from 0.00, rows stretched");
        for (std::size_t i = 0; i < own.size(); ++i) CHECK(made.levels[i].size() == own[i].blocks.size());
        const ns::Picture top = ns::Decode(made.levels[0], 64, 32, dxt1);
        REQUIRE(top.Ok());
        CHECK(Lum(top.At(30, 4)) < 120.0f);  // the night's clouds, not the day's 205
        CHECK(Lum(top.At(30, 30)) < Lum(Day(64, 32).At(30, 30)));
        // The smallest level is the night's too.
        const ns::Picture last = ns::Decode(made.levels.back(), 1, 1, dxt1);
        CHECK(Lum(last.At(0, 0)) < 120.0f);
    }
    // A sky picture whose level is not half the last is left as it is.
    auto odd = Levels(Day(64, 32), true);
    odd[1].width = 31;
    CHECK(ns::MakeNight(odd, true, night, sky, t).levels.empty());

    // DXT1 with transparent texels (a town cut out of the sky): graded through its blocks' colours, its holes kept.
    const ns::Picture town = Filled(32, 16, [](int x, int y) { return y < 8 || x % 8 < 2 ? dxt::Rgba{0, 0, 0, 0} : dxt::Rgba{180, 150, 120, 255}; });
    std::vector<ns::Level> cut;
    {
        // Encoded with its holes: three colours and transparent (index 3), as the game's own _NUKI pictures are.
        ns::Level l{32, 16, std::vector<std::uint8_t>(ns::LevelBytes(32, 16, true))};
        for (int b = 0; b < 32; ++b) {
            std::uint8_t* blk = l.blocks.data() + static_cast<std::size_t>(b) * 8;
            const int bx = b % 8, by = b / 8;
            // colour 0 = 1 (c0 <= c1: three colours and transparent), colour 1 = the town's
            const std::uint16_t c0 = 0, c1 = static_cast<std::uint16_t>((180 >> 3) << 11 | (150 >> 2) << 5 | (120 >> 3));
            std::memcpy(blk, &c0, 2);
            std::memcpy(blk + 2, &c1, 2);
            std::uint32_t idx = 0;
            for (int i = 0; i < 16; ++i) {
                const int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                const bool hole = town.At(x, y).a == 0;
                idx |= static_cast<std::uint32_t>(hole ? 3 : 1) << (2 * i);
            }
            std::memcpy(blk + 4, &idx, 4);
        }
        cut.push_back(std::move(l));
    }
    ns::Target nuki;
    nuki.fill = ns::Fill::Land;
    const ns::Made graded = ns::MakeNight(cut, true, night, sky, nuki);
    REQUIRE(graded.levels.size() == 1);
    CHECK(graded.how == "land");
    const ns::Picture after = ns::Decode(graded.levels[0], 32, 16, true);
    CHECK(after.At(0, 0).a == 0);    // a hole stays a hole
    CHECK(after.At(8, 12).a == 0);
    CHECK(after.At(3, 12).a == 255);  // the town is there, darker
    CHECK(Lum(after.At(3, 12)) < Lum(town.At(3, 12)) * 0.7f);
    // Asked to be a sky, the same picture is graded instead: a sky is drawn opaque.
    ns::Target asSky = nuki;
    asSky.fill = ns::Fill::Sky;
    asSky.horizon = 0.5;
    const ns::Made fallback = ns::MakeNight(cut, true, night, sky, asSky);
    CHECK(fallback.how == "grade (it has holes)");
    REQUIRE(fallback.levels.size() == 1);
    CHECK(ns::Decode(fallback.levels[0], 32, 16, true).At(0, 0).a == 0);
}

TEST_CASE("look_skies.json is refused where it can not work", "[night_sky]") {
    const auto errors = [](const char* text) { return ns::Parse(json::parse(text)).errors.size(); };
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": []}}})") == 0);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "paint"}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "sky"}]}}})") == 1);  // no horizon
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "grade", "keep": [0.1, 1, 2]}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8, "keep": [0.1, 90, 50]}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "A", "fill": "grade"}, {"texture": "a", "fill": "land"}]}}})") == 1);  // twice
    CHECK(errors(R"({"looks": {"night": {"texture": "x", "pictures": []}}})") == 1);  // no archive
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "horizon": 1.5, "pictures": []}}})") == 1);
    // A model's rows: [row, degrees], rows growing and degrees falling; its repeats; both a sky's alone.
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "repeats": 3.13, "rows": [[0, 90], [0.9, 0]], "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8, "repeats": 10, "rows": [[0, 90], [0.5, 20], [1, -2]]}]}}})") == 0);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "rows": [[0, 90], [0.9, 10], [0.5, 0]], "pictures": []}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8, "rows": [[0, 10], [1, 20]]}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8, "rows": [[0, 90]]}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "sky", "horizon": 0.8, "repeats": 0}]}}})") == 1);
    CHECK(errors(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "a", "fill": "grade", "repeats": 4}]}}})") == 1);
    const ns::Config c = ns::Parse(json::parse(R"({"looks": {"night": {"archive": "s702", "texture": "x", "pictures": [{"texture": "Stage\\A_BM", "fill": "sky", "horizon": 0.8}]}}})"));
    REQUIRE(c.Of("night") != nullptr);
    CHECK(c.Of("night")->Find("stage\\a_bm") != nullptr);  // found by its lower-case path, as the resources are
    CHECK(c.Of("fog") == nullptr);
}
