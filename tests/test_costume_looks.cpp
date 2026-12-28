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

using From = looks::LookFrom;
std::vector<From> Sources(const std::vector<looks::LookWearer>& players) { return looks::LookSources(players); }
// A mod skin whose mod is in this mods folder, one whose mod is not, and a game skin.
looks::LookWearer ModHere(const std::string& skin, std::int64_t slot) { return {skin, slot, true, true}; }
looks::LookWearer ModAway(const std::string& skin, std::int64_t slot) { return {skin, slot, true, false}; }
looks::LookWearer Game(const std::string& skin, std::int64_t slot) { return {skin, slot, false, true}; }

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

TEST_CASE("where each look comes from: a partner's mod not here in a slot this PC's mod holds wears the game's costume", "[costume-looks]") {
    // Online, both in Barry's slot 16: this PC's player as Piers (its mod here), the partner in another mod of that slot whose
    // mod is not here: the slot shows Piers, so the partner's look is built from the game's own uPl06BarryNormal (not Piers).
    CHECK(Sources({ModHere("piers_asia", 16), ModAway("hunk_slot16", 16)}) == std::vector<From>{From::Slot, From::GameSlot});
    // Their mod here: their own look from it, as before; the game's Barry beside a mod: the game's archive is that skin's own.
    CHECK(Sources({ModHere("piers_asia", 16), ModHere("hunk_slot16", 16)}) == std::vector<From>{From::Slot, From::Skin});
    CHECK(Sources({ModHere("piers_asia", 16), Game("barry_stars", 16)}) == std::vector<From>{From::Slot, From::Skin});
    CHECK(Sources({Game("barry_stars", 16), ModHere("piers_asia", 16)}) == std::vector<From>{From::Slot, From::Skin});
    // The slot is the game's own here (its first wearer the game's skin, or a mod not here): a partner whose mod is not here
    // shows in it already, no look of their own.
    CHECK(Sources({Game("barry_stars", 16), ModAway("piers_asia", 16)}) == std::vector<From>{From::Slot, From::Slot});
    CHECK(Sources({ModAway("piers_retro", 16), ModAway("piers_asia", 16)}) == std::vector<From>{From::Slot, From::Slot});
    // The same skin twice, other slots, a partner not known yet: the slot's.
    CHECK(Sources({ModHere("piers_asia", 16), ModAway("piers_asia", 16)}) == std::vector<From>{From::Slot, From::Slot});
    CHECK(Sources({ModHere("leon_dsc", 0), ModAway("hunk_slot16", 16)}) == std::vector<From>{From::Slot, From::Slot});
    CHECK(Sources({ModHere("piers_asia", 16), ModAway("", 16)}) == std::vector<From>{From::Slot, From::Slot});
    CHECK(Sources({}).empty());
    // The slot's first wearer decides, past a player of another slot.
    CHECK(Sources({ModHere("leon_dsc", 0), Game("hunk_re2r", 2), ModAway("chris_other", 0)}) ==
          std::vector<From>{From::Slot, From::Slot, From::GameSlot});
    CHECK(Sources({Game("chris_bsaa", 0), ModHere("leon_dsc", 0), ModAway("chris_other", 0)}) ==
          std::vector<From>{From::Slot, From::Skin, From::Slot});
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

// Each player's own motion lists (rm/costume_looks.h; Discord "P2 Claire's Melee Attacks Change Based on What Character P1 is
// Using", 2026-12-13): Claire Ultimate (a mod over Jill BSAA, her melee ported from Mercenaries 3D) as player 2 kicked as Jill
// whenever player 1 played Battle Suit Jill, whose archive holds the same list paths.
TEST_CASE("own motion lists: the skin's lists another player's archive holds at the same path with other data", "[costume-looks]") {
    const std::string action = "pawn\\pl\\pl01\\motion\\pl02action";
    const std::string damage = "pawn\\pl\\pl01\\motion\\pl01damage";
    const std::string face = "pawn\\pl\\pl02\\face\\face";
    // Claire's uPl02JillCos1.arc: her own melee and face, Jill's damage; a model and a texture beside them.
    const Bytes claire = fx::WriteArchive({
        {"pawn\\pl\\rmcl\\model\\pl0200", looks::kTypeModel, Model({})},
        {action, looks::kTypeMotionList, Fill(300, 0xC1)},
        {damage, looks::kTypeMotionList, Fill(120, 0xD0)},
        {face, looks::kTypeMotionList, Fill(80, 0xC2)},
        {"pawn\\pl\\rmcl\\model\\tex_BM", looks::kTypeTexture, Fill(16, 1)},
    });
    // The game's uPl02JillCos2.arc (Battle Suit), its paths in another case: Jill's action, the same damage, her face.
    const Bytes battleSuit = fx::WriteArchive({
        {"PAWN\\PL\\PL01\\MOTION\\PL02ACTION", looks::kTypeMotionList, Fill(300, 0x1A)},
        {"PAWN\\PL\\PL01\\MOTION\\PL01DAMAGE", looks::kTypeMotionList, Fill(120, 0xD0)},
        {face, looks::kTypeMotionList, Fill(64, 0x2F)},
        {"pawn\\pl\\pl21\\model\\pl2100", looks::kTypeModel, Model({})},
    });
    REQUIRE_FALSE(claire.empty());
    REQUIRE_FALSE(battleSuit.empty());
    std::vector<std::string> log;
    const auto mine = looks::BuildMovesArchive(claire, {battleSuit}, "claire_ultimate", &log);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(mine.has_value());
    const std::string folder = looks::MovesFolder("claire_ultimate");
    CHECK(folder.rfind("pawn\\pl\\rm\\m", 0) == 0);
    CHECK(folder.size() == std::string("pawn\\pl\\rm\\m12345678").size());
    CHECK(folder.substr(12) == looks::LookFolder("claire_ultimate").substr(12));  // the look's hash, another letter
    CHECK(folder != looks::LookFolder("claire_ultimate"));
    CHECK(looks::MovesArchiveName("claire_ultimate") == "rmMoves_claire_ultimate");
    // The action list (her melee) and the face differ; the damage list is the same data: the one copy in memory serves both.
    REQUIRE(mine->lists.size() == 2);
    CHECK(mine->lists[0] == std::make_pair(action, folder + "\\pl02action"));
    CHECK(mine->lists[1] == std::make_pair(face, folder + "\\face"));
    CHECK(mine->archive[6] == 2);
    CHECK(fx::ReadArchiveEntry(mine->archive, folder + "\\pl02action", looks::kTypeMotionList) == Fill(300, 0xC1));
    CHECK(fx::ReadArchiveEntry(mine->archive, folder + "\\face", looks::kTypeMotionList) == Fill(80, 0xC2));
    CHECK_FALSE(fx::ReadArchiveEntry(mine->archive, folder + "\\pl01damage", looks::kTypeMotionList).has_value());
    // Battle Suit Jill's side the same way: her own two from the game's archive, in her folder (whichever list the game kept,
    // each plays her own).
    const auto hers = looks::BuildMovesArchive(battleSuit, {claire}, "jill_battle_suit", nullptr);
    REQUIRE(hers.has_value());
    REQUIRE(hers->lists.size() == 2);
    CHECK(hers->lists[0].first == "PAWN\\PL\\PL01\\MOTION\\PL02ACTION");
    CHECK(hers->lists[0].second == looks::MovesFolder("jill_battle_suit") + "\\PL02ACTION");
    CHECK(hers->lists[1].first == face);
    CHECK(fx::ReadArchiveEntry(hers->archive, looks::MovesFolder("jill_battle_suit") + "\\PL02ACTION", looks::kTypeMotionList) == Fill(300, 0x1A));
}

TEST_CASE("own motion lists: nothing when no list differs; one leaf twice; a broken archive", "[costume-looks]") {
    const std::string action = "pawn\\pl\\pl00\\motion\\pl00action";
    // Excella beside Claire: no path in common. The game's Jill BSAA beside Battle Suit Jill: the same lists. Nothing either way.
    const Bytes excella = fx::WriteArchive({{"pawn\\pl\\pl01\\motion\\pl05action", looks::kTypeMotionList, Fill(90, 5)}});
    const Bytes jill1 = fx::WriteArchive({{"pawn\\pl\\pl01\\motion\\pl02action", looks::kTypeMotionList, Fill(90, 2)}});
    const Bytes jill2 = fx::WriteArchive({{"pawn\\pl\\pl01\\motion\\pl02action", looks::kTypeMotionList, Fill(90, 2)}});
    std::vector<std::string> log;
    const auto none = looks::BuildMovesArchive(jill1, {excella, jill2}, "jill_bsaa", &log);
    REQUIRE(none.has_value());
    CHECK(none->lists.empty());
    CHECK(none->archive.empty());
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("no motion list") != std::string::npos; }));
    CHECK(looks::BuildMovesArchive(jill1, {}, "jill_bsaa", nullptr)->lists.empty());
    // The same bytes but one longer list: different. Two "face" lists from two folders (Piers Injured): the second numbered.
    const Bytes injured = fx::WriteArchive({
        {"pawn\\pl\\pl00\\face\\face", looks::kTypeMotionList, Fill(40, 1)},
        {"pawn\\pl\\pl1c\\face\\face", looks::kTypeMotionList, Fill(40, 2)},
        {action, looks::kTypeMotionList, Fill(64, 3)},
    });
    const Bytes barry = fx::WriteArchive({
        {"pawn\\pl\\pl00\\face\\face", looks::kTypeMotionList, Fill(41, 1)},
        {"pawn\\pl\\pl1c\\face\\face", looks::kTypeMotionList, Fill(40, 9)},
        {action, looks::kTypeMotionList, Fill(64, 3)},
    });
    const auto piers = looks::BuildMovesArchive(injured, {barry}, "piers_injured", nullptr);
    REQUIRE(piers.has_value());
    const std::string folder = looks::MovesFolder("piers_injured");
    REQUIRE(piers->lists.size() == 2);
    CHECK(piers->lists[0].second == folder + "\\face");
    CHECK(piers->lists[1].second == folder + "\\face_1");
    CHECK(fx::ReadArchiveEntry(piers->archive, folder + "\\face_1", looks::kTypeMotionList) == Fill(40, 2));
    // Beside a partner whose first face is the same, only the second is copied, under the same name as before: a name always
    // holds one list of the skin, whoever the partner (an archive kept from an earlier load never puts the wrong face on).
    const Bytes barrySameFirst = fx::WriteArchive({
        {"pawn\\pl\\pl00\\face\\face", looks::kTypeMotionList, Fill(40, 1)},
        {"pawn\\pl\\pl1c\\face\\face", looks::kTypeMotionList, Fill(40, 9)},
    });
    const auto second = looks::BuildMovesArchive(injured, {barrySameFirst}, "piers_injured", nullptr);
    REQUIRE(second.has_value());
    REQUIRE(second->lists.size() == 1);
    CHECK(second->lists[0] == std::make_pair(std::string("pawn\\pl\\pl1c\\face\\face"), folder + "\\face_1"));
    CHECK(fx::ReadArchiveEntry(second->archive, folder + "\\face_1", looks::kTypeMotionList) == Fill(40, 2));
    CHECK_FALSE(fx::ReadArchiveEntry(second->archive, folder + "\\face", looks::kTypeMotionList).has_value());
    // Not an archive, its own or another's: nothing built (the log says which).
    log.clear();
    CHECK_FALSE(looks::BuildMovesArchive(Bytes(100, 0), {barry}, "piers_injured", &log).has_value());
    CHECK_FALSE(looks::BuildMovesArchive(injured, {Bytes(10, 0)}, "piers_injured", &log).has_value());
    CHECK(log.size() == 2);
    // A list whose data does not inflate: nothing.
    Bytes broken = injured;
    broken[8 + 64 + 4] = 3;  // the first entry's packed size: 3 bytes of a zlib stream
    CHECK_FALSE(looks::BuildMovesArchive(broken, {barry}, "piers_injured", nullptr).has_value());
}

TEST_CASE("own motion lists: an archive of a costume archive's lists alone, from its head and their packed bytes", "[costume-looks]") {
    const Bytes full = fx::WriteArchive({
        {"pawn\\pl\\pl02\\model\\pl0200", looks::kTypeModel, Model({})},
        {"pawn\\pl\\pl01\\motion\\pl02action", looks::kTypeMotionList, Fill(500, 7)},
        {"pawn\\pl\\pl02\\model\\tex_BM", looks::kTypeTexture, Fill(4000, 8)},
        {"pawn\\pl\\pl02\\face\\face", looks::kTypeMotionList, Fill(70, 9)},
    });
    REQUIRE_FALSE(full.empty());
    const Bytes head(full.begin(), full.begin() + 8 + 4 * 80);
    const std::vector<looks::ListSpan> spans = looks::ListSpans(head);
    REQUIRE(spans.size() == 2);
    CHECK(spans[0].path == "pawn\\pl\\pl01\\motion\\pl02action");
    CHECK(spans[0].size == 500);
    CHECK(spans[1].path == "pawn\\pl\\pl02\\face\\face");
    std::vector<Bytes> packed;
    for (const looks::ListSpan& s : spans) packed.emplace_back(full.begin() + static_cast<std::ptrdiff_t>(s.at), full.begin() + static_cast<std::ptrdiff_t>(s.at + s.packed));
    const Bytes lists = looks::ListsArchive(spans, packed);
    REQUIRE_FALSE(lists.empty());
    CHECK(lists.size() < full.size());
    CHECK(fx::ReadArchiveEntry(lists, "pawn\\pl\\pl01\\motion\\pl02action", looks::kTypeMotionList) == Fill(500, 7));
    CHECK(fx::ReadArchiveEntry(lists, "pawn\\pl\\pl02\\face\\face", looks::kTypeMotionList) == Fill(70, 9));
    CHECK_FALSE(fx::ReadArchiveEntry(lists, "pawn\\pl\\pl02\\model\\pl0200", looks::kTypeModel).has_value());
    // The builder reads it as the whole archive.
    const Bytes other = fx::WriteArchive({{"pawn\\pl\\pl02\\face\\face", looks::kTypeMotionList, Fill(70, 1)}});
    const auto built = looks::BuildMovesArchive(lists, {other}, "claire_ultimate", nullptr);
    REQUIRE(built.has_value());
    REQUIRE(built->lists.size() == 1);
    CHECK(built->lists[0].first == "pawn\\pl\\pl02\\face\\face");
    // Spans and bytes that do not match: nothing.
    CHECK(looks::ListsArchive(spans, {packed[0]}).empty());
    std::vector<Bytes> wrong = packed;
    wrong[1].pop_back();
    CHECK(looks::ListsArchive(spans, wrong).empty());
    CHECK(looks::ListSpans(Bytes(40, 0)).empty());
}
