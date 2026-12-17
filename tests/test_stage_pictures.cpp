// A map's picture for the menus (stage_pictures.h, 2026-11-29): the box of a texture of the player's game that the user
// chose for each map on the page "Map Pictures", from configs/map_pictures.json.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/stage_pictures.h"
#include "test_support.h"

using namespace rmre5;
using nlohmann::json;

namespace {
json Entry(const char* archive, const char* entry, int w, int h, std::vector<int> rect) {
    return {{"archive", archive}, {"entry", entry}, {"texture", {w, h}}, {"rect", rect}};
}

json LoadConfig(const char* name) {
    std::ifstream in(rm::test::ConfigDir() / name);
    REQUIRE(in);
    json doc;
    in >> doc;
    return doc;
}
}  // namespace

TEST_CASE("A map's picture is the box of its texture the config names, at the menus' shape", "[pictures]") {
    json doc;
    doc["pictures"]["0"] = Entry("ChapterEnd11.arc", "id\\jpn\\chapter\\cap_end00_360_NOMIP_BM", 1024, 576, {0, 128, 1024, 448});
    doc["pictures"]["508"] = Entry("MenuResource.arc", "id\\jpn\\menu\\tm117_360_NOMIP_BM", 1024, 384, {691, 214, 1016, 316});
    std::vector<std::string> errors;
    const StagePictureTable table = ParseStagePictures(doc, &errors);
    CHECK(errors.empty());
    REQUIRE(table.size() == 2);
    const StagePictureSource& square = table.at(0);
    CHECK(square.archive == L"ChapterEnd11.arc");
    CHECK(square.entry == "id\\jpn\\chapter\\cap_end00_360_NOMIP_BM");
    const StagePictureUv uv = StagePictureArea(square);
    CHECK(uv.u0 == 0.0f);
    CHECK(uv.u1 == 1.0f);
    CHECK(uv.v0 == Catch::Approx(128.0f / 576.0f));
    CHECK(uv.v1 == Catch::Approx(448.0f / 576.0f));
    const StagePictureUv lava = StagePictureArea(table.at(508));
    CHECK(lava.u0 == Catch::Approx(691.0f / 1024.0f));
    CHECK(lava.v1 == Catch::Approx(316.0f / 384.0f));

    SetStagePictures(table);
    REQUIRE(StagePictureFor(508));
    CHECK(StagePictureFor(508)->entry == "id\\jpn\\menu\\tm117_360_NOMIP_BM");
    for (const int stage : {-1, 1, 99, 109}) CHECK_FALSE(StagePictureFor(stage));
    SetStagePictures({});
    CHECK_FALSE(StagePictureFor(0));
}

TEST_CASE("A map picture that is not right is left out with its reason", "[pictures]") {
    json doc;
    doc["pictures"]["x1"] = Entry("MenuResource.arc", "e", 1024, 1024, {0, 0, 320, 100});        // not a stage
    doc["pictures"]["1"] = Entry("..\\..\\secret.arc", "e", 1024, 1024, {0, 0, 320, 100});      // leaves the folder
    doc["pictures"]["2"] = Entry("C:/x.arc", "e", 1024, 1024, {0, 0, 320, 100});                // a path
    doc["pictures"]["3"] = Entry("MenuResource.pak", "e", 1024, 1024, {0, 0, 320, 100});        // not an archive
    doc["pictures"]["4"] = Entry("MenuResource.arc", "e", 1024, 1024, {0, 0, 1100, 344});       // past the texture
    doc["pictures"]["5"] = Entry("MenuResource.arc", "e", 1024, 1024, {0, 0, 400, 100});        // 4 to 1
    doc["pictures"]["6"] = Entry("MenuResource.arc", "", 1024, 1024, {0, 0, 320, 100});         // no entry
    doc["pictures"]["7"] = {{"archive", "MenuResource.arc"}, {"entry", "e"}, {"rect", {0, 0, 320, 100}}};  // no size
    doc["pictures"]["8"] = Entry("MenuResource.arc", "e", 1024, 1024, {0, 0, 320, 100});
    doc["pictures"]["8"]["rect"][2] = 320.5;                                                     // not whole pixels
    doc["pictures"]["9"] = Entry("MenuResource.arc", "e", 1024, 1024, {10, 10, 330, 110});      // right
    doc["pictures"]["10"] = {{"file", "..\\secret.jpg"}};                                       // leaves the folder
    doc["pictures"]["11"] = {{"file", "map.png"}};                                               // only .jpg
    doc["pictures"]["12"] = Entry("MenuResource.arc", "e", 1024, 1024, {10, 10, 330, 110});
    doc["pictures"]["12"]["file"] = "map.jpg";                                                   // both
    doc["pictures"]["13"] = {{"file", 13}};
    doc["pictures"]["14"] = {{"file", "map.jpg"}};                                               // right: an image of the mod's own
    std::vector<std::string> errors;
    const StagePictureTable table = ParseStagePictures(doc, &errors);
    CHECK(errors.size() == 13);
    REQUIRE(table.size() == 2);
    CHECK(table.count(9) == 1);
    REQUIRE(table.count(14) == 1);
    CHECK(table.at(14).file == "map.jpg");
    CHECK(table.at(9).file.empty());
    CHECK(ParseStagePictures(json::object(), &errors).empty());
}

TEST_CASE("The shipped map pictures: every map runs use has one, each inside its texture at 3.2 to 1", "[pictures]") {
    const json doc = LoadConfig("map_pictures.json");
    std::vector<std::string> errors;
    const StagePictureTable table = ParseStagePictures(doc, &errors);
    for (const auto& e : errors) UNSCOPED_INFO(e);
    CHECK(errors.empty());
    CHECK(table.size() == doc["pictures"].size());
    // The base game's archives (the Gold Edition's two episodes included), read from the player's own copy.
    const std::set<std::wstring> archives = {L"MenuResource.arc",  L"MerceResource.arc", L"Extra1Resource.arc", L"Extra2Resource.arc",
                                             L"ChapterEnd11.arc",  L"ChapterEnd12.arc",  L"ChapterEnd21.arc",   L"ChapterEnd22.arc",
                                             L"ChapterEnd23.arc",  L"ChapterEnd31.arc",  L"ChapterEnd32.arc",   L"ChapterEnd33.arc",
                                             L"ChapterEnd41.arc",  L"ChapterEnd42.arc",  L"ChapterEnd51.arc",   L"ChapterEnd52.arc",
                                             L"ChapterEnd53.arc",  L"ChapterEnd61.arc",  L"ChapterEnd62.arc",   L"ChapterEnd63.arc",
                                             L"MerceResult01.arc", L"MerceResult02.arc", L"MerceResult03.arc",  L"MerceResult04.arc",
                                             L"MerceResult05.arc", L"MerceResult06.arc", L"MerceResult07.arc",  L"MerceResult08.arc"};
    std::set<std::string> own;
    for (const auto& [stage, s] : table) {
        INFO("stage " << stage);
        if (!s.file.empty()) {
            // The mod's own image (map pack 3): there, a JPEG in the menus' shape, no other map's.
            CHECK(own.insert(s.file).second);
            std::ifstream in(rm::test::ConfigDir() / "map_pictures" / s.file, std::ios::binary);
            REQUIRE(in);
            const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            REQUIRE(bytes.size() > 10000);
            const auto at = [&](std::size_t i) { return static_cast<unsigned char>(bytes[i]); };
            REQUIRE((at(0) == 0xFF && at(1) == 0xD8));
            int w = 0, h = 0;
            for (std::size_t i = 2; i + 9 < bytes.size() && at(i) == 0xFF;) {
                if (at(i + 1) >= 0xC0 && at(i + 1) <= 0xC2) {
                    h = at(i + 5) * 256 + at(i + 6);
                    w = at(i + 7) * 256 + at(i + 8);
                    break;
                }
                i += 2 + static_cast<std::size_t>(at(i + 2)) * 256 + at(i + 3);
            }
            REQUIRE(h > 0);
            CHECK(static_cast<float>(w) / static_cast<float>(h) == Catch::Approx(kStagePictureAspect).epsilon(kStagePictureAspectTolerance));
            continue;
        }
        CHECK(archives.count(s.archive) == 1);
        // A "\t" written for "\\t" in the config is a tab in the name: no such texture, and no picture (Savanna's and Train
        // Station's, until 2026-12-16).
        CHECK(std::none_of(s.entry.begin(), s.entry.end(), [](char c) { return static_cast<unsigned char>(c) < 32; }));
        CHECK(std::count(s.entry.begin(), s.entry.end(), '\\') == 3);
        const StagePictureUv uv = StagePictureArea(s);
        CHECK(uv.u0 >= 0.0f);
        CHECK(uv.v0 >= 0.0f);
        CHECK(uv.u1 <= 1.0f);
        CHECK(uv.v1 <= 1.0f);
        const float aspect = (uv.u1 - uv.u0) * static_cast<float>(s.textureWidth) / ((uv.v1 - uv.v0) * static_cast<float>(s.textureHeight));
        CHECK(aspect == Catch::Approx(kStagePictureAspect).epsilon(kStagePictureAspectTolerance));
    }
    // Every map of maps.json, none left out (2026-12-08, the user: "Caves has no image, from now on when we add new maps
    // we always add image too"): a map added to maps.json fails here until map_pictures.json has its picture. Before,
    // Savanna, Train Station, Caves and Desperate Escape were let off, and the Caves showed the frame the mod took.
    const json maps = LoadConfig("maps.json");
    std::set<int> stages;
    for (const auto& m : maps["maps"]) {
        const int stage = m["stage"].get<int>();
        stages.insert(stage);
        INFO(m["name"].get<std::string>() << " (stage " << stage << ")");
        CHECK(table.count(stage) == 1);
    }
    CHECK(stages.size() >= 36);
    // El Gigante's arena has a key of its own (economy.json project_bingo: a copy of its map, for his boss fight).
    const json giant = LoadConfig("economy.json")["project_bingo"]["giant"];
    CHECK(stages.count(giant["map"].get<int>()) == 1);
    REQUIRE(stages.insert(giant["key"].get<int>()).second);
    CHECK(table.count(giant["key"].get<int>()) == 1);
    // And no picture for a map that is not there (a typo in a stage number would leave the real map without one).
    for (const auto& [stage, s] : table) {
        INFO("picture for stage " << stage);
        CHECK(stages.count(stage) == 1);
    }
}

TEST_CASE("Two maps that can meet at a route fork never show the same picture", "[pictures]") {
    std::vector<std::string> errors;
    const StagePictureTable table = ParseStagePictures(LoadConfig("map_pictures.json"), &errors);
    const json maps = LoadConfig("maps.json");
    std::set<int> rotation;
    for (const auto& m : maps["maps"]) {
        if (m.value("rotation", true)) rotation.insert(m["stage"].get<int>());
    }
    CHECK(rotation.count(313) == 1);
    CHECK(rotation.count(300) == 1);
    // The same texture with boxes that overlap by more than half is the same picture to the eye.
    const auto same = [](const StagePictureSource& a, const StagePictureSource& b) {
        if (a.file != b.file || a.archive != b.archive || a.entry != b.entry) return false;
        if (!a.file.empty()) return true;
        const int w = std::min(a.x1, b.x1) - std::max(a.x0, b.x0), h = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
        return w > 0 && h > 0 && 2 * w * h > (a.x1 - a.x0) * (a.y1 - a.y0);
    };
    for (const int one : rotation) {
        for (const int other : rotation) {
            if (other <= one || !table.count(one) || !table.count(other)) continue;
            INFO("stages " << one << " and " << other);
            CHECK_FALSE(same(table.at(one), table.at(other)));
        }
    }
}
