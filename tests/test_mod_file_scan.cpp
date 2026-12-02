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
