// Two players in one costume slot, each in their own look (rm/costume_looks.h; the user, 2026-12-07, after Piers (a mod in
// Barry's slot 16) with Barry online: "the one that selected barry see 2 barry's and the one that selected Piers sees 2
// Piers's"): who wears their own look, the slot's class archive, and the archive of a look's model, textures and face renamed.
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/costume_looks.h"
#include "rm/effects.h"

using namespace rm;
using rm::looks::Bytes;

namespace {

void Put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
}

// A model laid out where the builder reads it: "MOD\0" (0x19C), the texture count at +0x20, the table's offset at +0x34, then
// 64 bytes a path; other data after.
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

Bytes Fill(std::size_t size, std::uint8_t fill) { return Bytes(size, fill); }

std::string Field(const Bytes& model, std::size_t i) {
    const auto* p = reinterpret_cast<const char*>(model.data() + 0x40 + i * 64);
    return std::string(p, strnlen(p, 64));
}

std::vector<bool> Own(const std::vector<looks::LookWearer>& players) { return looks::OwnLooks(players); }

}  // namespace

TEST_CASE("who wears their own look: a later player in a slot the first wears in another skin", "[costume-looks]") {
    // The user's match: the PC as Piers (its own player first) with Barry; the Deck as Barry with Piers.
    CHECK(Own({{"piers_asia", 16}, {"barry_stars", 16}}) == std::vector<bool>{false, true});
    CHECK(Own({{"barry_stars", 16}, {"piers_asia", 16}}) == std::vector<bool>{false, true});
    // Two Piers skins in the one slot: two looks.
    CHECK(Own({{"piers_asia", 16}, {"piers_retro", 16}}) == std::vector<bool>{false, true});
    // The same skin twice is one look; other slots are their own class.
    CHECK(Own({{"barry_stars", 16}, {"barry_stars", 16}}) == std::vector<bool>{false, false});
    CHECK(Own({{"leon_dsc", 0}, {"barry_stars", 16}}) == std::vector<bool>{false, false});
    // A partner not known yet, or a skin with no slot, wears nothing of its own.
    CHECK(Own({{"piers_asia", 16}, {"", 16}}) == std::vector<bool>{false, false});
    CHECK(Own({{"piers_asia", 16}, {"odd", -1}}) == std::vector<bool>{false, false});
    CHECK(Own({{"", 16}, {"barry_stars", 16}}) == std::vector<bool>{false, false});
    CHECK(Own({}).empty());
    // Chris BSAA and Leon in slot 0, HUNK in slot 2: Leon wears his own; a third in slot 0 too.
    CHECK(Own({{"chris_bsaa", 0}, {"hunk_re2r", 2}, {"leon_dsc", 0}, {"chris_bsaa", 0}}) == std::vector<bool>{false, false, true, false});
}

TEST_CASE("each costume slot's class archive", "[costume-looks]") {
    CHECK(looks::CostumeArchive(0) == "uPl00ChrisNormal");
    CHECK(looks::CostumeArchive(4) == "uPl01ShebaCos2");  // Clubbin' (Ada's red dress over it)
    CHECK(looks::CostumeArchive(5) == "uPl01ShebaCos1");  // Tribal (Krauser over it)
    CHECK(looks::CostumeArchive(14) == "uPl00ChrisCos3");  // Warrior (Mr. Death over it)
    CHECK(looks::CostumeArchive(16) == "uPl06BarryNormal");
    CHECK(looks::CostumeArchive(17) == "uPl07RebeccaNormal");
    CHECK(looks::CostumeArchive(-1).empty());
    CHECK(looks::CostumeArchive(18).empty());
}

TEST_CASE("a class archive's body model and face list, past its effect models", "[costume-looks]") {
    // As Sheva Fairy Tale's: effect models first, the body under pawn\pl, the face's list among the motions.
    const Bytes archive = fx::WriteArchive({
        {"effect\\mod\\001f\\md001f_04", looks::kTypeModel, Model({})},
        {"pawn\\pl\\pl00\\motion\\pl01damage", looks::kTypeMotionList, Fill(16, 1)},
        {"pawn\\pl\\pl23\\model\\pl2300", looks::kTypeModel, Model({})},
        {"pawn\\pl\\pl01\\face\\face", looks::kTypeMotionList, Fill(16, 2)},
    });
    REQUIRE_FALSE(archive.empty());
    CHECK(looks::BodyModelPath(archive) == "pawn\\pl\\pl23\\model\\pl2300");
    CHECK(looks::FaceListPath(archive) == "pawn\\pl\\pl01\\face\\face");
    // The head alone (the table) is enough.
    const Bytes head(archive.begin(), archive.begin() + 8 + 4 * 80);
    CHECK(looks::BodyModelPath(head) == "pawn\\pl\\pl23\\model\\pl2300");
    // Josh's first class keeps its body under pawn\em; nothing for a file that is no archive.
    const Bytes josh = fx::WriteArchive({{"pawn\\em\\em88\\model\\em8800", looks::kTypeModel, Model({})}});
    CHECK(looks::BodyModelPath(josh) == "pawn\\em\\em88\\model\\em8800");
    CHECK(looks::FaceListPath(josh).empty());
    CHECK(looks::BodyModelPath(Bytes(64, 0)).empty());
}

TEST_CASE("a look's archive: its body model, the textures it names and its face, renamed", "[costume-looks]") {
    // Like the Piers Asia mod's uPl06BarryNormal.arc: the body at Barry's path naming its own folder's textures (one name in
    // another case, one named twice, one leaf also in another folder) and one of another archive's; its face list; and the
    // rest of the class (motions, sounds), which the look leaves to the slot.
    const Bytes model = Model({"pawn\\pl\\pl10\\mode4\\pl1000_00Face_BM", "pawn\\pl\\pl10\\mode4\\pl1000_04shats_MM",
                               "effect\\tex\\0004\\tx0004_BM", "pawn\\pl\\pl10\\mode4\\pl1000_00Face_BM",
                               "pawn\\pl\\pl1c\\model\\pl1000_00Face_BM"});
    const Bytes archive = fx::WriteArchive({
        {"pawn\\pl\\pl00\\motion\\pl06action", looks::kTypeMotionList, Fill(40, 9)},
        {"pawn\\pl\\pl10\\mode4\\pl1000_00Face_BM", looks::kTypeTexture, Fill(48, 1)},
        {"pawn\\pl\\pl10\\mode4\\pl1000_04Shats_MM", looks::kTypeTexture, Fill(48, 2)},
        {"pawn\\pl\\pl1c\\model\\pl1000_00Face_BM", looks::kTypeTexture, Fill(48, 3)},
        {"pawn\\pl\\pl1c\\face\\face", looks::kTypeMotionList, Fill(64, 7)},
        {"pawn\\pl\\pl1c\\model\\pl1c00", looks::kTypeModel, model},
    });
    REQUIRE_FALSE(archive.empty());
    std::vector<std::string> log;
    const auto built = looks::BuildLookArchive(archive, "pawn\\pl\\pl1c\\model\\pl1c00", "pawn\\pl\\pl1c\\face\\face", "piers_asia", &log);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(built.has_value());
    const std::string folder = looks::LookFolder("piers_asia");
    CHECK(folder.rfind("pawn\\pl\\rm\\l", 0) == 0);
    CHECK(folder.size() == std::string("pawn\\pl\\rm\\l12345678").size());
    CHECK(looks::LookArchiveName("piers_asia") == "rmLook_piers_asia");
    CHECK(built->model_from == "pawn\\pl\\pl1c\\model\\pl1c00");
    CHECK(built->model_to == folder + "\\pl1c00");
    CHECK(built->face_from == "pawn\\pl\\pl1c\\face\\face");
    CHECK(built->face_to == folder + "\\face");
    CHECK(built->textures_renamed == 4);
    CHECK(built->textures_kept == 1);
    // The model under its new path, its fields renamed (the same texture twice the same; the other folder's same leaf
    // numbered), the shared one as it was, the rest of it untouched.
    const auto copied = fx::ReadArchiveEntry(built->archive, built->model_to, looks::kTypeModel);
    REQUIRE(copied.has_value());
    REQUIRE(copied->size() == model.size());
    CHECK(Field(*copied, 0) == folder + "\\pl1000_00Face_BM");
    CHECK(Field(*copied, 1) == folder + "\\pl1000_04shats_MM");
    CHECK(Field(*copied, 2) == "effect\\tex\\0004\\tx0004_BM");
    CHECK(Field(*copied, 3) == folder + "\\pl1000_00Face_BM");
    CHECK(Field(*copied, 4) == folder + "\\pl1000_00Face_BM_1");
    CHECK(std::equal(model.begin() + 0x40 + 5 * 64, model.end(), copied->begin() + 0x40 + 5 * 64));
    CHECK(std::equal(model.begin(), model.begin() + 0x40, copied->begin()));
    // Each texture once under its new path, the face's list as it was; nothing else of the class.
    const auto face1 = fx::ReadArchiveEntry(built->archive, folder + "\\pl1000_00Face_BM", looks::kTypeTexture);
    const auto shats = fx::ReadArchiveEntry(built->archive, folder + "\\pl1000_04shats_MM", looks::kTypeTexture);
    const auto face2 = fx::ReadArchiveEntry(built->archive, folder + "\\pl1000_00Face_BM_1", looks::kTypeTexture);
    const auto face = fx::ReadArchiveEntry(built->archive, built->face_to, looks::kTypeMotionList);
    REQUIRE(face1.has_value());
    REQUIRE(shats.has_value());
    REQUIRE(face2.has_value());
    REQUIRE(face.has_value());
    CHECK(*face1 == Fill(48, 1));
    CHECK(*shats == Fill(48, 2));
    CHECK(*face2 == Fill(48, 3));
    CHECK(*face == Fill(64, 7));
    CHECK(archive[6] == 6);
    CHECK(built->archive[6] == 5);  // three textures, the face and the model
    CHECK_FALSE(fx::ReadArchiveEntry(built->archive, "pawn\\pl\\pl00\\motion\\pl06action", looks::kTypeMotionList).has_value());
    // The game's own skin builds the same way, from the game's archive (Barry beside Piers): another folder of its own.
    CHECK(looks::LookFolder("barry_stars") != folder);
}

TEST_CASE("a look without a face list keeps the slot's face; no look without its body model", "[costume-looks]") {
    std::vector<std::string> log;
    const Bytes faceless = fx::WriteArchive({{"pawn\\pl\\pl1c\\model\\pl1c00", looks::kTypeModel, Model({})}});
    const auto built = looks::BuildLookArchive(faceless, "PAWN\\PL\\PL1C\\MODEL\\PL1C00", "pawn\\pl\\pl1c\\face\\face", "piers_retro", &log);
    REQUIRE(built.has_value());
    CHECK(built->face_from.empty());
    CHECK(built->face_to.empty());
    CHECK(built->model_to == looks::LookFolder("piers_retro") + "\\PL1C00");
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("no face motion list") != std::string::npos; }));
    // The body at another path, no archive at all, no path given, or a model it cannot read: nothing.
    const Bytes other = fx::WriteArchive({{"pawn\\pl\\pl1d\\model\\pl1d00", looks::kTypeModel, Model({})}});
    CHECK_FALSE(looks::BuildLookArchive(other, "pawn\\pl\\pl1c\\model\\pl1c00", "", "piers_asia", nullptr).has_value());
    CHECK_FALSE(looks::BuildLookArchive(Bytes(100, 0), "pawn\\pl\\pl1c\\model\\pl1c00", "", "piers_asia", nullptr).has_value());
    CHECK_FALSE(looks::BuildLookArchive(faceless, "", "", "piers_asia", nullptr).has_value());
    Bytes broken = Model({"a"});
    Put32(broken, 0x20, 1000);
    const Bytes withBroken = fx::WriteArchive({{"pawn\\pl\\pl1c\\model\\pl1c00", looks::kTypeModel, broken}});
    CHECK_FALSE(looks::BuildLookArchive(withBroken, "pawn\\pl\\pl1c\\model\\pl1c00", "", "piers_asia", nullptr).has_value());
}

TEST_CASE("a look's renamed texture always fits its 64-byte field", "[costume-looks]") {
    const std::string longLeaf(50, 'x');
    const std::string path = "pawn\\pl\\pl10\\" + longLeaf;  // 63 characters: the most a field holds
    REQUIRE(path.size() == 63);
    const Bytes model = Model({path});
    const Bytes archive = fx::WriteArchive({
        {path, looks::kTypeTexture, Fill(32, 4)},
        {"pawn\\pl\\pl1c\\model\\pl1c00", looks::kTypeModel, model},
    });
    REQUIRE_FALSE(archive.empty());
    const auto built = looks::BuildLookArchive(archive, "pawn\\pl\\pl1c\\model\\pl1c00", "", "piers_asia", nullptr);
    REQUIRE(built.has_value());
    const auto copied = fx::ReadArchiveEntry(built->archive, built->model_to, looks::kTypeModel);
    REQUIRE(copied.has_value());
    const std::string to = Field(*copied, 0);
    CHECK(to.size() < 64);
    CHECK(to == looks::LookFolder("piers_asia") + "\\t1");
    CHECK(fx::ReadArchiveEntry(built->archive, to, looks::kTypeTexture) == Fill(32, 4));
}
