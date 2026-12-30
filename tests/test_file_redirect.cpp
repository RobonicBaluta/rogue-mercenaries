// Which file the game reads for a path (file_redirect_match.h): a worn mod skin's file stands in for the game's own, never
// for the mods folder's own copies (the user, 2026-11-30: "for Hunk I got Re6 chris?", "sherry once was sherry, but then
// I tried again and I got Claire?").
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/file_redirect_match.h"

using rmre5::fileredirect::FileRedirectFor;
using rmre5::fileredirect::FileTailMatches;
using rmre5::fileredirect::InsideFolder;
using rmre5::fileredirect::LowerPath;
using rmre5::fileredirect::Redirect;

namespace {

const std::wstring kMods = LowerPath(L"D:\\steamapps\\common\\Resident Evil 5\\RogueMercenaries\\mods");
const std::wstring kHunkFile = L"D:\\steamapps\\common\\Resident Evil 5\\RogueMercenaries\\mods\\HUNK RE2 Remake\\HUNK RE2 Remake [Chris STARS]"
                               L"\\nativePC_MT\\Image\\Archive\\uPl00ChrisCos2.arc";

std::vector<Redirect> HunkWorn() { return {{L"image\\archive\\upl00chriscos2.arc", kHunkFile}}; }

}  // namespace

TEST_CASE("A finish queued before a lobby pick changes still opens during the stage load", "[mods][online]") {
    const auto tail = LowerPath(L"Image/Archive/rmFinish_fwp01arctic.arc");
    const auto path = L"nativepc_mt\\" + tail;
    auto active = HunkWorn();
    active.push_back({tail, L"generated\\finish\\fwp01arctic.arc"});
    std::vector<Redirect> noneWorn;
    rmre5::fileredirect::KeepQueuedFinishes(active, noneWorn);
    REQUIRE(noneWorn.size() == 1);
    const auto* queued = FileRedirectFor(path, noneWorn, kMods);
    REQUIRE(queued);
    CHECK(queued->target == active.back().target);
    std::vector<Redirect> changed{{tail, L"new.arc"}};
    rmre5::fileredirect::KeepQueuedFinishes(noneWorn, changed);
    REQUIRE(changed.size() == 1);
    CHECK(changed.front().target == L"new.arc");
}

TEST_CASE("A worn skin's file stands in for the game's own file of that name", "[mods]") {
    const auto redirects = HunkWorn();
    const auto game = LowerPath(L"D:\\steamapps\\common\\Resident Evil 5\\nativePC_MT\\Image\\Archive\\uPl00ChrisCos2.arc");
    const Redirect* r = FileRedirectFor(game, redirects, kMods);
    REQUIRE(r != nullptr);
    CHECK(r->target == kHunkFile);
    // As the game names it too: forward slashes, any case, a relative path.
    CHECK(FileRedirectFor(LowerPath(L"nativePC_MT/Image/Archive/UPL00CHRISCOS2.ARC"), redirects, kMods) != nullptr);
    // Another file, or the same name past a folder boundary, is not it.
    CHECK(FileRedirectFor(LowerPath(L"nativePC_MT\\Image\\Archive\\uPl00ChrisCos3.arc"), redirects, kMods) == nullptr);
    CHECK(FileRedirectFor(LowerPath(L"nativePC_MT\\Image\\BArchive\\uPl00ChrisCos2.arc"), redirects, kMods) == nullptr);
}

TEST_CASE("The mods folder's own copies of a worn skin's file are read as themselves", "[mods]") {
    const auto redirects = HunkWorn();
    // The scan reads every same-named file there by its own size: Chris RE6's, Leon's jacket and HUNK's own.
    for (const wchar_t* path : {L"D:\\steamapps\\common\\Resident Evil 5\\RogueMercenaries\\mods\\Chris RE6-90-1-0-0-1657687462\\Chris STARS RE6"
                                L"\\nativePC_MT\\Image\\Archive\\uPl00ChrisCos2.arc",
                                L"D:\\steamapps\\common\\Resident Evil 5\\RogueMercenaries\\mods\\Leon Definitive Edition\\Leon jacket"
                                L"\\nativePC_MT\\Image\\Archive\\uPl00ChrisCos2.arc",
                                kHunkFile.c_str()}) {
        CHECK(FileRedirectFor(LowerPath(path), redirects, kMods) == nullptr);
    }
    // Before 2026-11-30 (no folder of its own) they all read as HUNK's file: the bug.
    CHECK(FileRedirectFor(LowerPath(L"D:\\steamapps\\common\\Resident Evil 5\\RogueMercenaries\\mods\\Chris RE6\\nativePC_MT\\Image\\Archive"
                                    L"\\uPl00ChrisCos2.arc"),
                          redirects, std::wstring()) != nullptr);
}

TEST_CASE("Inside a folder means below it, not a sibling of a longer name", "[mods]") {
    CHECK(InsideFolder(LowerPath(L"D:\\RE5\\RogueMercenaries\\mods\\x\\a.arc"), LowerPath(L"D:\\RE5\\RogueMercenaries\\mods")));
    CHECK_FALSE(InsideFolder(LowerPath(L"D:\\RE5\\RogueMercenaries\\modsx\\a.arc"), LowerPath(L"D:\\RE5\\RogueMercenaries\\mods")));
    CHECK_FALSE(InsideFolder(LowerPath(L"D:\\RE5\\RogueMercenaries\\mods"), LowerPath(L"D:\\RE5\\RogueMercenaries\\mods")));
    CHECK_FALSE(InsideFolder(LowerPath(L"D:\\RE5\\nativePC_MT\\Image\\Archive\\a.arc"), std::wstring()));
    CHECK(FileTailMatches(L"image\\archive\\a.arc", L"image\\archive\\a.arc"));
    CHECK_FALSE(FileTailMatches(L"d:\\x\\image\\archive\\a.arc", L"sound\\"));  // a folder's tail is not a file's
}
