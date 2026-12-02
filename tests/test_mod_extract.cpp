// The mod's own unpacker (adapters/re5/src/mod_extract.cpp; the user's pick of 2026-12-02, "yes, build it into the mod"):
// RAR through UnRAR 7.3.2, 7z through the LZMA SDK 26.06, every file written by the mod under a safe name. The archives
// are tests/fixtures/archives (make_archives.py).
#include <catch_amalgamated.hpp>

#include <windows.h>

#include <string>

#include "../adapters/re5/src/mod_extract.h"
#include "test_support.h"

using namespace rmre5;

namespace {

std::filesystem::path Archives() { return rm::test::ConfigDir().parent_path() / "tests" / "fixtures" / "archives"; }

std::string Expected(const char* rel) {
    if (std::string(rel) == "readme.txt") return "hello from a mod\r\n";
    std::string big;
    for (int i = 0; i < 3000; ++i) big += static_cast<char>((i * 131 + (i >> 7)) & 0xFF);
    return big + std::string(9000, 'A');
}

std::string ReadLong(const std::filesystem::path& p) {
    HANDLE h = CreateFileW(modextract::LongPath(p).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "<missing>";
    std::string out(1 << 16, '\0');
    DWORD got = 0;
    ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(h);
    out.resize(got);
    return out;
}

}  // namespace

TEST_CASE("Names in an archive stay below the folder they unpack into", "[modfiles]") {
    using modextract::SafeRelative;
    CHECK(SafeRelative(L"a/b/c.arc") == std::filesystem::path(L"a\\b\\c.arc"));
    CHECK(SafeRelative(L"a\\b\\c.arc") == std::filesystem::path(L"a\\b\\c.arc"));
    CHECK(SafeRelative(L"./a//b/./c") == std::filesystem::path(L"a\\b\\c"));
    CHECK(SafeRelative(L"../escape.txt").empty());
    CHECK(SafeRelative(L"sub/../../up.txt").empty());
    CHECK(SafeRelative(L"C:/abs.txt") == std::filesystem::path(L"abs.txt"));
    CHECK(SafeRelative(L"/rooted/x") == std::filesystem::path(L"rooted\\x"));
    CHECK(SafeRelative(L"\\\\?\\C:\\x\\y") == std::filesystem::path(L"x\\y"));
    CHECK(SafeRelative(L"bad?name*.txt") == std::filesystem::path(L"bad_name_.txt"));
    CHECK(SafeRelative(L"stream:ads") == std::filesystem::path(L"stream_ads"));
    CHECK(SafeRelative(L"CON.txt") == std::filesystem::path(L"_CON.txt"));
    CHECK(SafeRelative(L"com1") == std::filesystem::path(L"_com1"));
    CHECK(SafeRelative(L"trailing. /x") == std::filesystem::path(L"trailing\\x"));
    CHECK(SafeRelative(L"").empty());
    CHECK(SafeRelative(L"/./").empty());
}

TEST_CASE("A RAR unpacks with the mod's own reader: folders, files and their bytes", "[modfiles]") {
    rm::test::TempDir dir("mod_extract_rar");
    const auto out = dir.path() / "out";
    const auto r = modextract::ExtractRar(Archives() / "stored.rar", out);
    INFO(r.error);
    REQUIRE(r.ok);
    CHECK(r.files == 2);
    CHECK(std::filesystem::is_directory(out / "sub"));
    CHECK(ReadLong(out / "readme.txt") == Expected("readme.txt"));
    CHECK(ReadLong(out / "sub" / "data.bin") == Expected("sub/data.bin"));
}

TEST_CASE("A RAR's names that climb out, a drive, a device or bad characters stay inside", "[modfiles]") {
    rm::test::TempDir dir("mod_extract_escape");
    const auto out = dir.path() / "inner" / "out";
    std::filesystem::create_directories(out.parent_path());
    const auto r = modextract::ExtractRar(Archives() / "escape.rar", out);
    INFO(r.error);
    REQUIRE(r.ok);
    CHECK(ReadLong(out / "ok" / "inside.txt") == "inside");
    // "C:/abs.txt": UnRAR itself renames a drive's colon before the mod sees the name; wherever it lands, it is inside.
    bool drive = false;
    for (const auto& e : std::filesystem::recursive_directory_iterator(out)) {
        if (e.is_regular_file() && ReadLong(e.path()) == "drive") drive = true;
    }
    CHECK(drive);
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir.path())) {
        if (e.is_regular_file()) CHECK(e.path().lexically_relative(out).native().rfind(L"..", 0) != 0);
    }
    CHECK(ReadLong(out / "_CON.txt") == "device");
    CHECK(ReadLong(out / "bad_name_.txt") == "chars");
    CHECK_FALSE(std::filesystem::exists(dir.path() / "inner" / "escape.txt"));
    CHECK_FALSE(std::filesystem::exists(dir.path() / "up.txt"));
    CHECK_FALSE(std::filesystem::exists(dir.path() / "inner" / "up.txt"));
    CHECK(r.files == 4);
}

TEST_CASE("A 7z unpacks with the mod's own reader: LZMA2 and PPMd; bzip2 and big blocks are refused by name", "[modfiles]") {
    for (const char* name : {"lzma2.7z", "ppmd.7z"}) {
        rm::test::TempDir dir("mod_extract_7z");
        const auto out = dir.path() / "out";
        const auto r = modextract::Extract7z(Archives() / name, out, 64ull << 20);
        INFO(name << ": " << r.error);
        REQUIRE(r.ok);
        CHECK(r.files == 2);
        CHECK(ReadLong(out / "readme.txt") == Expected("readme.txt"));
        CHECK(ReadLong(out / "sub" / "data.bin") == Expected("sub/data.bin"));
    }
    rm::test::TempDir dir("mod_extract_7z_refused");
    const auto bz = modextract::Extract7z(Archives() / "bzip2.7z", dir.path() / "bz", 64ull << 20);
    CHECK_FALSE(bz.ok);
    CHECK(bz.error.find("bzip2") != std::string::npos);
    const auto big = modextract::Extract7z(Archives() / "lzma2.7z", dir.path() / "big", 1024);
    CHECK_FALSE(big.ok);
    CHECK(big.error.find("bigger than the game can unpack") != std::string::npos);
}

TEST_CASE("The unpacker writes past 260 characters, and says why a file is not its kind", "[modfiles]") {
    rm::test::TempDir dir("mod_extract_long");
    std::filesystem::path out = dir.path();
    for (int i = 0; i < 6; ++i) out /= std::wstring(40, static_cast<wchar_t>(L'a' + i));
    REQUIRE(out.wstring().size() > 260);
    // Its parents, made the long way: CreateDirectoryW through LongPath, one by one.
    std::filesystem::path at = dir.path();
    for (const auto& part : out.lexically_relative(dir.path())) {
        at /= part;
        CreateDirectoryW(modextract::LongPath(at).c_str(), nullptr);
    }
    const auto r = modextract::ExtractRar(Archives() / "stored.rar", out / "mod");
    INFO(r.error);
    REQUIRE(r.ok);
    CHECK(ReadLong(out / "mod" / "sub" / "data.bin") == Expected("sub/data.bin"));

    const auto notRar = modextract::ExtractRar(Archives() / "lzma2.7z", dir.path() / "x");
    CHECK_FALSE(notRar.ok);
    CHECK_FALSE(notRar.error.empty());
    const auto not7z = modextract::Extract7z(Archives() / "stored.rar", dir.path() / "y", 64ull << 20);
    CHECK_FALSE(not7z.ok);
    CHECK(not7z.error.find("not a valid 7z") != std::string::npos);
    // TempDir's removal can't pass 260 characters: the long folder goes the long way first.
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(modextract::LongPath(dir.path() / std::wstring(40, L'a'))), ec);
}
