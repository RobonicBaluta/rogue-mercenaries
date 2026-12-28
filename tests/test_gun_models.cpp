// A unique's own model beside its base gun (rm/gun_models.h; research/beside.md): the archive built from a weapon mod's
// archive holds its model and the textures it names, renamed under a folder of the unique's own, the model's fields to match.
#include <cstring>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/effects.h"
#include "rm/gun_models.h"

using namespace rm;
using rm::gunmodel::Bytes;

namespace {

void Put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
}

// A model as the game's are laid out where this reads them: "MOD\0", the texture count at +0x20, the table's offset at
// +0x34, then 64 bytes a path; a tail of other data after.
Bytes Model(const std::vector<std::string>& textures) {
    Bytes m(0x40 + textures.size() * 64 + 32, 0x5A);
    std::memcpy(m.data(), "MOD\0", 4);
    m[4] = 0x9C;
    m[5] = 0x01;
    Put32(m, 0x20, static_cast<std::uint32_t>(textures.size()));
    Put32(m, 0x34, 0x40);
    for (std::size_t i = 0; i < textures.size(); ++i) {
        std::memset(m.data() + 0x40 + i * 64, 0, 64);
        std::memcpy(m.data() + 0x40 + i * 64, textures[i].data(), textures[i].size());
    }
    return m;
}

Bytes Texture(std::uint8_t fill) { return Bytes(48, fill); }

std::string Field(const Bytes& model, std::size_t i) {
    const auto* p = reinterpret_cast<const char*>(model.data() + 0x40 + i * 64);
    return std::string(p, strnlen(p, 64));
}

}  // namespace

TEST_CASE("a gun archive's base model path, by its file name", "[gun-models]") {
    CHECK(gunmodel::BaseModelPath("uWp02.arc") == "pawn\\wp\\wp02\\model\\wp0200");
    CHECK(gunmodel::BaseModelPath("UWP1E.ARC") == "pawn\\wp\\wp1e\\model\\wp1e00");
    CHECK(gunmodel::BaseModelPath("uPl00.arc").empty());
    CHECK(gunmodel::BaseModelPath("uWp2.arc").empty());
    CHECK(gunmodel::BesideArchiveName("red9") == "rmBeside_red9");
    CHECK(gunmodel::BesideModelPath("red9", "pawn\\wp\\wp02\\model\\wp0200") == "pawn\\wp\\rm\\red9\\wp0200");
    // A long id goes by a hash, so the renamed textures still fit their fields.
    const std::string folder = gunmodel::BesideFolder("chicago_typewriter_long_name");
    CHECK(folder.rfind("pawn\\wp\\rm\\u", 0) == 0);
    CHECK(folder.size() == std::string("pawn\\wp\\rm\\u12345678").size());
}

TEST_CASE("the grenade launcher's archives all hold the one launcher's model; the Thunderclap's own archive builds", "[gun-models]") {
    // The online next batch, 2026-12-28: weapons.json's grenade launcher is item 0x0125, so its archive is uWp25.arc, which holds
    // pawn\wp\wp0c\model\wp0c00 (the game's six round archives and uWp0c.arc hold the same files, checked against the game's
    // and the Super Weapon Pack's), never a wp25 model: the Thunderclap's own archive could not be built.
    for (const char* name : {"uWp0c.arc", "uWp25.arc", "UWP26.ARC", "uWp27.arc", "uWp39.arc", "uWp3a.arc", "uWp3B.arc"}) {
        INFO(name);
        CHECK(gunmodel::BaseModelPath(name) == "pawn\\wp\\wp0c\\model\\wp0c00");
    }
    // The rocket launcher and the others keep their own number.
    CHECK(gunmodel::BaseModelPath("uWp0d.arc") == "pawn\\wp\\wp0d\\model\\wp0d00");
    CHECK(gunmodel::BaseModelPath("uWp28.arc") == "pawn\\wp\\wp28\\model\\wp2800");
    // The Super Weapon Pack's uWp25.arc as the Thunderclap's mod has it: the launcher's model and its own textures.
    const Bytes model = Model({"pawn\\wp\\wp0c\\model\\wp0c00_BM", "pawn\\wp\\wp0c\\model\\wp1071_00_BM", "effect\\tex\\0004\\tx0004_BM"});
    const Bytes archive = fx::WriteArchive({
        {"pawn\\wp\\wp0c\\model\\wp0c00_BM", gunmodel::kTypeTexture, Texture(4)},
        {"pawn\\wp\\wp0c\\model\\wp1071_00_BM", gunmodel::kTypeTexture, Texture(5)},
        {"pawn\\wp\\wp0c\\model\\wp0c00", gunmodel::kTypeModel, model},
    });
    REQUIRE_FALSE(archive.empty());
    std::vector<std::string> log;
    const auto built = gunmodel::BuildBesideArchive(archive, gunmodel::BaseModelPath("uWp25.arc"), "thunderclap", &log);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(built.has_value());
    CHECK(built->model_path == "pawn\\wp\\rm\\thunderclap\\wp0c00");
    CHECK(built->textures_renamed == 2);
    CHECK(built->textures_kept == 1);
}

TEST_CASE("the unique's archive: its model and the textures the mod holds, renamed; the others kept", "[gun-models]") {
    // A mod's uWp02.arc: the model (its folder in another case, as RE4 VR's uWp10 has "Model"), two of its three textures,
    // and a file the build leaves out.
    const Bytes model = Model({"pawn\\wp\\wp02\\Model\\wp0200_BM", "pawn\\wp\\wp02\\Model\\wp0200_NM", "effect\\tex\\0004\\tx0004_BM",
                               "pawn\\wp\\wp02\\Model\\wp0200_BM"});
    const Bytes archive = fx::WriteArchive({
        {"pawn\\wp\\wp02\\Model\\wp0200_BM", gunmodel::kTypeTexture, Texture(1)},
        {"pawn\\wp\\wp02\\model\\WP0200_NM", gunmodel::kTypeTexture, Texture(2)},
        {"pawn\\wp\\wp02\\Model\\wp0200", gunmodel::kTypeModel, model},
        {"pawn\\pl\\pl00\\motion\\pl00wp02", 0x76820D81, Texture(3)},
    });
    REQUIRE_FALSE(archive.empty());
    std::vector<std::string> log;
    const auto built = gunmodel::BuildBesideArchive(archive, "pawn\\wp\\wp02\\model\\wp0200", "red9", &log);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(built.has_value());
    CHECK(built->model_path == "pawn\\wp\\rm\\red9\\wp0200");
    CHECK(built->textures_renamed == 3);  // the first one twice
    CHECK(built->textures_kept == 1);
    // The model under its new path, its fields renamed but the one another archive holds; the rest of it as it was.
    const auto copied = fx::ReadArchiveEntry(built->archive, built->model_path, gunmodel::kTypeModel);
    REQUIRE(copied.has_value());
    REQUIRE(copied->size() == model.size());
    CHECK(Field(*copied, 0) == "pawn\\wp\\rm\\red9\\wp0200_BM");
    CHECK(Field(*copied, 1) == "pawn\\wp\\rm\\red9\\wp0200_NM");
    CHECK(Field(*copied, 2) == "effect\\tex\\0004\\tx0004_BM");
    CHECK(Field(*copied, 3) == "pawn\\wp\\rm\\red9\\wp0200_BM");
    CHECK(std::equal(model.begin() + 0x40 + 4 * 64, model.end(), copied->begin() + 0x40 + 4 * 64));
    CHECK(gunmodel::ModelTextures(*copied).size() == 4);
    // Its textures under the new paths, each once; nothing else of the mod's archive.
    const auto bm = fx::ReadArchiveEntry(built->archive, "pawn\\wp\\rm\\red9\\wp0200_BM", gunmodel::kTypeTexture);
    const auto nm = fx::ReadArchiveEntry(built->archive, "pawn\\wp\\rm\\red9\\wp0200_NM", gunmodel::kTypeTexture);
    REQUIRE(bm.has_value());
    REQUIRE(nm.has_value());
    CHECK(*bm == Texture(1));
    CHECK(*nm == Texture(2));
    CHECK_FALSE(fx::ReadArchiveEntry(built->archive, "pawn\\pl\\pl00\\motion\\pl00wp02", 0x76820D81).has_value());
    CHECK(built->archive[6] == 3);  // two textures and the model
}

TEST_CASE("no unique's archive without the model, from a file that is no archive, or with a model it cannot read", "[gun-models]") {
    std::vector<std::string> log;
    const Bytes other = fx::WriteArchive({{"pawn\\wp\\wp03\\model\\wp0300", gunmodel::kTypeModel, Model({})}});
    CHECK_FALSE(gunmodel::BuildBesideArchive(other, "pawn\\wp\\wp02\\model\\wp0200", "red9", &log).has_value());
    CHECK_FALSE(log.empty());
    CHECK_FALSE(gunmodel::BuildBesideArchive(Bytes(100, 0), "pawn\\wp\\wp02\\model\\wp0200", "red9", nullptr).has_value());
    Bytes broken = Model({"a"});
    Put32(broken, 0x20, 1000);  // more textures than the model holds
    const Bytes withBroken = fx::WriteArchive({{"pawn\\wp\\wp02\\model\\wp0200", gunmodel::kTypeModel, broken}});
    CHECK_FALSE(gunmodel::BuildBesideArchive(withBroken, "pawn\\wp\\wp02\\model\\wp0200", "red9", nullptr).has_value());
    CHECK(gunmodel::ModelTextures(broken).empty());
}
