#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../adapters/re5/src/mod_file_scan.h"
#include "rm/zip.h"
#include "test_support.h"

namespace fs = std::filesystem;

namespace {

void WriteArc(const fs::path& path, const std::string& tail) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    const std::string bytes = std::string("ARC\0", 4) + tail;
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

TEST_CASE("manually extracted and ZIP extracted mods are found under their drop folder", "[modfiles]") {
    rm::test::TempDir dir("mod-file-scan");
    const fs::path mods = dir.path() / "mods";
    const fs::path drop = mods / "Skins" / "Chris - RE6";
    const std::string sharedName = "uPl00ChrisCos2.arc";

    // A user extracted the download themselves, leaving its nativePC_MT tree below the folder OPEN ITS FOLDER opens.
    const fs::path manual = drop / "Manual extraction" / "nativePC_MT" / "Image" / "Archive" / sharedName;
    WriteArc(manual, "manual");

    // Another mod has a corrupt same-named file; the real file inside the pointed-to folder must win.
    const fs::path unrelated = mods / "Old download" / "nativePC_MT" / "Image" / "Archive" / sharedName;
    fs::create_directories(unrelated.parent_path());
    { std::ofstream out(unrelated, std::ios::binary); out << "not an RE5 archive"; }

    // A ZIP's nested package root is retained by extraction, as Windows tar and the Deck ZIP reader do.
    const fs::path zip = drop / "Chris RE6.zip";
    const std::string zippedName = "uPl01ShebaCos4.arc";
    REQUIRE(rm::WriteStoredZip(zip, {{"Chris RE6/nativePC_MT/Image/Archive/" + zippedName, std::string("ARC\0", 4) + "zip"}}).ok());
    const fs::path extracted = drop / "Chris RE6";
    REQUIRE(rm::ExtractZip(zip, extracted).ok());

    // In-progress extraction folders are deliberately invisible to discovery.
    WriteArc(mods / ".rm-unpack-123" / "nativePC_MT" / "Image" / "Archive" / "temporary.arc", "partial");

    const rmre5::modfiles::FileIndex index = rmre5::modfiles::IndexFiles(mods);
    const auto manualFiles = index.find("upl00chriscos2.arc");
    REQUIRE(manualFiles != index.end());
    REQUIRE(manualFiles->second.size() == 2);
    auto preferred = manualFiles->second;
    rmre5::modfiles::PreferFolder(preferred, drop);
    CHECK(rmre5::modfiles::IsBelowFolder(preferred.front(), drop));
    CHECK(rmre5::modfiles::IsArcFile(preferred.front()));
    CHECK_FALSE(rmre5::modfiles::IsArcFile(preferred.back()));

    const auto zippedFiles = index.find("upl01shebacos4.arc");
    REQUIRE(zippedFiles != index.end());
    REQUIRE(zippedFiles->second.size() == 1);
    CHECK(rmre5::modfiles::IsBelowFolder(zippedFiles->second.front(), drop));
    CHECK(rmre5::modfiles::IsArcFile(zippedFiles->second.front()));
    CHECK(index.find("temporary.arc") == index.end());
}

TEST_CASE("A folder past 260 characters neither hides itself nor stops the walk before the folders after it", "[modfiles]") {
    // A tester's logs of 2026-12-02 on 0.3.4c: Jack Krauser Reimagined unpacked in Skins\Krauser - Face Paint put most
    // of its files past 260 characters; the walk stopped there, and Leon, Piers, Rebecca, Sherry, Wesker and every
    // gun pack after it were "not found".
    rm::test::TempDir dir("mod-file-scan-long");
    namespace mf = rmre5::modfiles;
    const fs::path mods = dir.path() / "mods";
    const fs::path krauser = mods / "Skins" / "Krauser - Face Paint" / "Jack Krauser Reimagined-112-1-05-1701040018 (1)";
    fs::path deep = krauser;
    for (int i = 0; i < 4; ++i) deep /= "Sheva (Tribal) - Face paint & Beret version - No Cutscene support " + std::to_string(i);
    deep /= "nativePC_MT/Image/Archive";
    REQUIRE((deep / "uPl01ShebaCos1.arc").native().size() > 300);
    // Made the long way, as Windows' tar makes them.
    fs::path at = dir.path();
    for (const auto& part : deep.lexically_relative(dir.path())) {
        at /= part;
        CreateDirectoryW(mf::LongForm(at).c_str(), nullptr);
    }
    {
        std::ofstream out(mf::LongForm(deep / "uPl01ShebaCos1.arc"), std::ios::binary);
        out.write("ARC\0long", 8);
    }
    WriteArc(mods / "Skins" / "Leon - Darkside Chronicles and Jacket" / "Leon dsc" / "nativePC_MT" / "Image" / "Archive" / "uPl00ChrisNormal.arc", "leon");
    WriteArc(mods / "Skins" / "Wesker - RE4" / "uPl03WeskerCos2.arc", "wesker");
    WriteArc(mods / "Weapons" / "RE4 VR Weapon Pack" / "uWp02.arc", "red9");

    mf::WalkReport report;
    const mf::FileIndex index = mf::IndexFiles(mods, &report);
    CHECK(report.unreadable == 0);
    for (const char* name : {"upl00chrisnormal.arc", "upl03weskercos2.arc", "uwp02.arc", "upl01shebacos1.arc"}) {
        INFO(name);
        CHECK(index.count(name) == 1);
    }
    const auto longOne = index.find("upl01shebacos1.arc");
    REQUIRE(longOne != index.end());
    const fs::path found = longOne->second.front();
    CHECK(found.native().rfind(L"\\\\?\\", 0) == 0);           // handed out in the form that opens
    CHECK(mf::IsArcFile(found));
    CHECK(mf::PlainPath(found).native().rfind(L"\\\\?\\", 0) != 0);
    CHECK(mf::IsBelowFolder(found, mods / "Skins" / "Krauser - Face Paint"));
    std::error_code ec;
    CHECK(fs::file_size(found, ec) == 8);
    // A short path stays as it was.
    CHECK(index.find("uwp02.arc")->second.front().native().rfind(L"\\\\?\\", 0) != 0);
    // A walk to a limited depth: the archives two folders down a mod's folder, as the unpacker looks for them.
    int shallow = 0;
    mf::WalkFiles(mods / "Skins" / "Leon - Darkside Chronicles and Jacket", 1, [&](const fs::path&, int) { ++shallow; });
    CHECK(shallow == 0);  // its file is four folders down
    // TempDir's own removal can't pass 260 characters: the long folder goes the long way first.
    fs::remove_all(mf::LongForm(krauser), ec);
}
