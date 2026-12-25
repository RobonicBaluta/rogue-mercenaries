// The mods folder's downloads as they are unpacked (adapters/re5/src/mod_unpack.h; a tester's report of 2026-12-02 on
// 0.3.4c): an archive's kind from its first bytes, and the MOD screen's line for a mod's own folder only, with what to do
// when its download could not be unpacked.
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/mod_unpack.h"
#include "test_support.h"

using namespace rmre5;

namespace {

std::filesystem::path Write(const std::filesystem::path& dir, const char* name, const std::string& bytes) {
    const auto p = dir / name;
    rm::test::WriteText(p, bytes);
    return p;
}

}  // namespace

TEST_CASE("A download's kind comes from its first bytes, not its name", "[modfiles]") {
    rm::test::TempDir dir("mod_unpack_kind");
    CHECK(modunpack::KindOf(Write(dir.path(), "a.zip", std::string("PK\x03\x04rest", 8))) == modunpack::Kind::Zip);
    CHECK(modunpack::KindOf(Write(dir.path(), "empty.zip", std::string("PK\x05\x06", 4))) == modunpack::Kind::Zip);
    // Jack Krauser Reimagined's download is named .rar and is a ZIP.
    CHECK(modunpack::KindOf(Write(dir.path(), "Jack Krauser Reimagined.rar", std::string("PK\x03\x04", 4))) == modunpack::Kind::Zip);
    CHECK(modunpack::KindOf(Write(dir.path(), "rar5.rar", std::string("Rar!\x1A\x07\x01\x00", 8))) == modunpack::Kind::Rar);
    CHECK(modunpack::KindOf(Write(dir.path(), "rar4.rar", std::string("Rar!\x1A\x07\x00", 7))) == modunpack::Kind::Rar);
    CHECK(modunpack::KindOf(Write(dir.path(), "a.7z", std::string("7z\xBC\xAF\x27\x1C\x00\x04", 8))) == modunpack::Kind::SevenZip);
    CHECK(modunpack::KindOf(Write(dir.path(), "page.zip", "<html>not an archive</html>")) == modunpack::Kind::Unknown);
    CHECK(modunpack::KindOf(Write(dir.path(), "short.rar", "Ra")) == modunpack::Kind::Unknown);
    CHECK(modunpack::KindOf(dir.path() / "missing.zip") == modunpack::Kind::Unknown);
}

TEST_CASE("A mod's MOD screen speaks of the downloads in its own folder only", "[modfiles]") {
    const std::filesystem::path mods = "C:/Games/Resident Evil 5/RogueMercenaries/mods";
    const auto wesker = mods / "Skins" / "Wesker - RE4";
    const auto sherry = mods / "Skins" / "Sherry - Asia";
    std::vector<modunpack::Status> unpacks;
    modunpack::Status vr;
    vr.archive = mods / "Weapons" / "RE4 VR Weapon Pack" / "RE4 VR Weapon Pack.rar";
    vr.done = true;
    vr.kind = modunpack::Kind::Rar;
    vr.why = "tar.exe: Error opening archive: Unrecognized archive format";
    unpacks.push_back(vr);
    // The tester's report: every MOD screen said the RE4 VR pack could not be unpacked. Wesker's says nothing of it.
    CHECK(modunpack::FolderNote(unpacks, wesker).empty());
    CHECK(modunpack::FolderNote(unpacks, mods / "Weapons" / "RE4 VR Weapon Pack").find("RE4 VR Weapon Pack.rar") != std::string::npos);

    modunpack::Status own;
    own.archive = sherry / "Sherry over Jill [Asia + Multi Replacement].rar";
    own.kind = modunpack::Kind::Rar;
    unpacks.push_back(own);
    CHECK(modunpack::FolderNote(unpacks, sherry) == "Unpacking Sherry over Jill [Asia + Multi Replacement].rar...");
    CHECK(modunpack::FolderNote(unpacks, wesker).empty());
    // A download one folder down (a ZIP that held a RAR) counts for its mod's folder.
    modunpack::Status nested;
    nested.archive = wesker / "Albert Wesker RE4" / "Wesker.rar";
    nested.done = true;
    nested.kind = modunpack::Kind::Rar;
    nested.why = "it has a password";
    unpacks.push_back(nested);
    const std::string note = modunpack::FolderNote(unpacks, wesker);
    CHECK(note.find("Wesker.rar") != std::string::npos);
    CHECK(note.find("(it has a password)") != std::string::npos);
    CHECK(note.find("CHECK AGAIN") != std::string::npos);
    // A folder whose name starts like another's is not inside it.
    CHECK(modfiles::IsBelowFolder(sherry / "a.rar", mods / "Skins" / "Sherry - Asia"));
    CHECK_FALSE(modfiles::IsBelowFolder(mods / "Skins" / "Sherry - Asia 2" / "a.rar", mods / "Skins" / "Sherry - Asia"));
}

TEST_CASE("A failed download says why and what to do, or to download it again", "[modfiles]") {
    modunpack::Status s;
    s.archive = "C:/mods/Skins/Piers - Super Piers/Super Piers Nivans Revamped.rar";
    s.done = true;
    s.kind = modunpack::Kind::Rar;
    s.why = "its next part is missing (put every part in the folder)";
    CHECK(modunpack::FailureText(s) == "Could not unpack Super Piers Nivans Revamped.rar (its next part is missing (put every part in the "
                                       "folder)). Extract it into this folder yourself, then press CHECK AGAIN.");
    s.kind = modunpack::Kind::SevenZip;
    s.why.clear();
    CHECK(modunpack::FailureText(s) == "Could not unpack Super Piers Nivans Revamped.rar. Extract it into this folder yourself, then press CHECK AGAIN.");
    s.why = "tar.exe: Error reading data: Truncated input file";
    CHECK(modunpack::FailureText(s).find("(tar.exe: Error reading data: Truncated input file)") != std::string::npos);
    s.kind = modunpack::Kind::Unknown;
    CHECK(modunpack::FailureText(s).find("download it again") != std::string::npos);
    s.kind = modunpack::Kind::Zip;
    s.why = "out of memory";
    CHECK(modunpack::FailureText(s) ==
          "Could not unpack Super Piers Nivans Revamped.rar (out of memory). Extract it into this folder yourself, then press CHECK AGAIN.");

    CHECK(modunpack::FirstLine("\r\n  \ntar.exe: Error opening archive: Unrecognized archive format\r\nmore") ==
          "tar.exe: Error opening archive: Unrecognized archive format");
    CHECK(modunpack::FirstLine("").empty());
    CHECK(modunpack::FirstLine(std::string(300, 'x')).size() == 160);
}

// Rogue Launcher unpacks a caught download (desk costume-mods-inside) with the game's own note and folder name, so the game
// takes it as unpacked and never makes a second copy.
TEST_CASE("A download unpacks beside itself, its folder's note naming it", "[modfiles]") {
    rm::test::TempDir dir("mod_unpack_dest");
    const auto archive = Write(dir.path(), "Chris RE6.zip", std::string("PK\x03\x04", 4));
    const std::string stamp = modunpack::ArchiveStamp(archive);
    CHECK(stamp.rfind("RM-MOD-UNPACK-V2\n" + rm::PathText(archive.lexically_normal()) + "\n4\n", 0) == 0);
    CHECK(modunpack::UnpackDestination(dir.path(), archive) == dir.path() / "Chris RE6");
    // A folder of that name that is the player's own: the unpacking goes beside it.
    std::filesystem::create_directories(dir.path() / "Chris RE6");
    CHECK_FALSE(modunpack::MarkerBelongsToArchive(dir.path() / "Chris RE6", archive));
    CHECK(modunpack::UnpackDestination(dir.path(), archive) == dir.path() / "Chris RE6 (Rogue Mercenaries)");
    // With this download's note it is its own again.
    rm::test::WriteText(modunpack::UnpackMarker(dir.path() / "Chris RE6"), stamp);
    CHECK(modunpack::ReadUnpackMarker(dir.path() / "Chris RE6") == stamp);
    CHECK(modunpack::MarkerBelongsToArchive(dir.path() / "Chris RE6", archive));
    CHECK(modunpack::UnpackDestination(dir.path(), archive) == dir.path() / "Chris RE6");
    CHECK(modunpack::IsModArchive(archive));
    CHECK_FALSE(modunpack::IsModArchive(dir.path() / "uPl00ChrisCos2.arc"));
    // Rogue Launcher spells the game's folder as Steam's files have it (c:/program files (x86)/steam...), the game as
    // Windows started it: one note either way, so the game does not unpack the launcher's download again.
    const std::string path = rm::PathText(archive.lexically_normal());
    CHECK(modunpack::SameStamp(stamp, "RM-MOD-UNPACK-V2\n" + modfiles::LowerAscii(path) + stamp.substr(17 + path.size())));
    CHECK(modunpack::SameStamp("RM-MOD-UNPACK-V2\n\\\\?\\" + path + stamp.substr(17 + path.size()), stamp));
    CHECK_FALSE(modunpack::SameStamp(modfiles::LowerAscii(stamp), stamp));  // the header is not a path
    CHECK_FALSE(modunpack::SameStamp(stamp, stamp.substr(0, stamp.size() - 1) + "1\n"));  // another time
    CHECK_FALSE(modunpack::SameStamp(stamp, "RM-MOD-UNPACK-V2\n" + path + "\n5\n" + stamp.substr(stamp.rfind('\n', stamp.size() - 2) + 1)));  // another size
    CHECK_FALSE(modunpack::SameStamp("", stamp));
}
