// A named grenade launcher's picture in every cut the launcher draws (2026-12-14, the user: "Thunderclap icon changes to
// normal grenade launcher when loading it through the inventory"): launcher_pictures.h. A launcher's record draws the picture
// of the rounds it holds, or its record's own with none; each round's cut keeps its round's shell over the named gun's.
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/launcher_pictures.h"
#include "../adapters/re5/src/online_start_items.h"
#include "test_support.h"

namespace {
using rm::dxt::Rgba;
namespace lp = rmre5::launcherpics;
constexpr int N = 102;

std::vector<Rgba> Blank() { return std::vector<Rgba>(static_cast<std::size_t>(N) * N); }
Rgba& At(std::vector<Rgba>& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
const Rgba& At(const std::vector<Rgba>& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
void Fill(std::vector<Rgba>& p, int x0, int y0, int x1, int y1, Rgba c) {
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) At(p, x, y) = c;
}
bool Same(Rgba a, Rgba b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

constexpr Rgba kGun{90, 90, 90, 255};
constexpr Rgba kShell{230, 120, 30, 255};
constexpr Rgba kOwn{40, 40, 50, 255};

// The game's round picture in small: the launcher across the cut (its grip reaching down into the corner's row band but
// not wholly in the corner) and the round's shell, apart from it, in the bottom left.
std::vector<Rgba> GameRound() {
    std::vector<Rgba> p = Blank();
    Fill(p, 10, 10, 100, 40, kGun);   // the body
    Fill(p, 50, 40, 60, 90, kGun);    // the grip, down past y 60 but right of the corner
    Fill(p, 30, 40, 52, 44, kGun);    // a stock piece reaching left to x 30 above the corner
    Fill(p, 70, 86, 80, 96, kGun);    // a piece of the gun on its own, low but right of the corner
    Fill(p, 20, 40, 38, 64, kGun);    // the foregrip, down into the corner (the game's: x 19..39, y 60..71), joined to the body
    Fill(p, 5, 66, 34, 96, kShell);   // the shell
    At(p, 4, 66) = {230, 120, 30, 90};  // its soft edge
    return p;
}
}  // namespace

TEST_CASE("A launcher's record draws one of seven pictures; any other gun its own", "[items]") {
    CHECK(lp::kRecord == rmre5::start_items::kGrenadeLauncher);
    for (const std::uint32_t item : lp::kPictures) {
        INFO(item);
        CHECK(rmre5::start_items::RecordItemId(item) == lp::kRecord);  // each is filed as the launcher's record
        CHECK(lp::IsRoundPicture(item) == rmre5::start_items::IsLauncherRounds(item));
        CHECK(lp::PicturesOf(item).size() == lp::kPictures.size());
    }
    CHECK_FALSE(lp::IsRoundPicture(lp::kRecord));
    CHECK(lp::PicturesOf(0x0103) == std::vector<std::uint32_t>{0x0103});
    CHECK(lp::PicturesOf(0x010D) == std::vector<std::uint32_t>{0x010D});  // the rocket launcher is no grenade launcher
    // The shipped grenade launcher is one of them, so a named gun on it (Thunderclap) paints all seven.
    std::ifstream in(rm::test::ConfigDir() / "weapons.json");
    const nlohmann::json weapons = nlohmann::json::parse(in);
    bool found = false;
    for (const auto& w : weapons.at("weapons")) {
        if (w.at("id") != "grenade_launcher") continue;
        found = true;
        CHECK(lp::IsPicture(w.at("game_item").get<std::uint32_t>()));
    }
    CHECK(found);
    bool thunderclap = false;
    for (const auto& n : weapons.at("named")) thunderclap = thunderclap || (n.at("id") == "thunderclap" && n.at("base") == "grenade_launcher");
    CHECK(thunderclap);
}

TEST_CASE("Every launcher picture has its own cut in the item picture sheet, the record's the plain launcher's", "[items]") {
    std::ifstream in(rm::test::ConfigDir() / "item_pictures.json");
    const nlohmann::json pictures = nlohmann::json::parse(in).at("pictures");
    std::set<std::pair<int, int>> corners;
    for (const std::uint32_t item : lp::kPictures) {
        char key[8];
        std::snprintf(key, sizeof(key), "0x%04X", item);
        INFO(key);
        REQUIRE(pictures.contains(key));
        const auto& r = pictures.at(key);
        CHECK(r.at(2).get<int>() - r.at(0).get<int>() == N);
        CHECK(r.at(3).get<int>() - r.at(1).get<int>() == N);
        corners.insert({r.at(0).get<int>(), r.at(1).get<int>()});
    }
    CHECK(corners.size() == lp::kPictures.size());
    // The HUD layout's wp0c (cp_life_360), the item box's item_12e.
    CHECK(pictures.at("0x010C") == nlohmann::json::array({714, 102, 816, 204}));
    CHECK(pictures.at("0x0125") == nlohmann::json::array({204, 102, 306, 204}));
}

TEST_CASE("A round's shell goes over the named launcher's picture, nothing else of the game's", "[items]") {
    const std::vector<Rgba> game = GameRound();
    std::vector<Rgba> own = Blank();
    Fill(own, 2, 20, 100, 80, kOwn);  // the named gun, under where the shell sits too
    const std::vector<bool> mask = lp::ShellMask(game, N);
    CHECK(mask[static_cast<std::size_t>(80) * N + 20]);
    CHECK(mask[static_cast<std::size_t>(66) * N + 4]);  // the soft edge is the shell's
    CHECK_FALSE(mask[static_cast<std::size_t>(20) * N + 20]);  // the gun's body
    CHECK_FALSE(mask[static_cast<std::size_t>(80) * N + 55]);  // its grip, below y 60 but out of the corner
    CHECK_FALSE(mask[static_cast<std::size_t>(42) * N + 32]);  // the stock piece, in the corner's columns above it
    CHECK_FALSE(mask[static_cast<std::size_t>(90) * N + 75]);  // the gun's piece on its own, right of the corner
    CHECK_FALSE(mask[static_cast<std::size_t>(62) * N + 25]);  // the foregrip inside the corner, part of the gun

    const std::vector<Rgba> out = lp::WithShell(own, game, N);
    REQUIRE(out.size() == own.size());
    CHECK(Same(At(out, 20, 80), kShell));      // the shell over the gun
    CHECK(Same(At(out, 20, 30), kOwn));        // the named gun where the game's gun was
    CHECK(Same(At(out, 55, 70), kOwn));        // the game's grip not drawn
    CHECK(Same(At(out, 90, 90), Rgba{}));      // empty stays empty
    CHECK(Same(At(out, 75, 90), Rgba{}));      // the game's piece of the gun not drawn
    CHECK(Same(At(out, 25, 62), kOwn));        // nor its foregrip in the corner
    const Rgba edge = At(out, 4, 66);          // the shell's soft edge blended over the named gun
    CHECK(edge.a == 255);
    CHECK(edge.r > kOwn.r);
    CHECK(edge.r < kShell.r);
}

TEST_CASE("The record's own picture has no shell: the named launcher's picture as it is", "[items]") {
    std::vector<Rgba> plain = GameRound();
    Fill(plain, 0, 60, 40, N, Rgba{});  // no shell
    std::vector<Rgba> own = Blank();
    Fill(own, 2, 20, 100, 80, kOwn);
    const std::vector<Rgba> out = lp::WithShell(own, plain, N);
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (!Same(out[i], own[i])) FAIL("pixel " << i << " changed");
    }
    // A picture of another size (an unreadable sheet) leaves it too.
    CHECK(lp::WithShell(own, std::vector<Rgba>(10), N).size() == own.size());
    CHECK(Same(lp::WithShell(own, std::vector<Rgba>(10), N)[static_cast<std::size_t>(20) * N + 20], kOwn));
}
