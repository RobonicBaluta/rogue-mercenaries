// The charms' and special guns' pictures made when the game runs from the player's own item pictures and the mod's parts
// (2026-11-29, the user: "yes, make the charms at run time too"; nothing of the game is shipped): made_pictures.h.
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/made_pictures.h"
#include "rm/content.h"
#include "test_support.h"

namespace {
using rm::dxt::Rgba;
using rmre5::made::Pixels;
constexpr int N = rmre5::made::kSize;

Pixels Blank() { return Pixels(rmre5::made::kPixels); }
Rgba& At(Pixels& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
const Rgba& At(const Pixels& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
// A stand-in picture: an opaque disc of `colour` about the frame's middle, transparent around it.
Pixels Disc(Rgba colour, float radius) {
    Pixels p = Blank();
    for (int y = 0; y < N; ++y) {
        for (int x = 0; x < N; ++x) {
            const float dx = x + 0.5f - N * 0.5f, dy = y + 0.5f - N * 0.5f;
            if (dx * dx + dy * dy <= radius * radius) At(p, x, y) = colour;
        }
    }
    return p;
}
}  // namespace

TEST_CASE("A charm's picture is made from its name; another name is a file of the mod's", "[items]") {
    const auto* virus = rmre5::made::Find("uroboros_virus.png");
    REQUIRE(virus);
    CHECK(virus->recipe == rmre5::made::Recipe::UroborosVirus);
    CHECK(virus->bases[0] == 0x0305);
    CHECK(rmre5::made::BaseCount(*virus) == 1);
    CHECK(rmre5::made::Find("uroboros_virus") == virus);
    const auto* tool = rmre5::made::Find("reloading_tool.png");
    REQUIRE(tool);
    CHECK(rmre5::made::BaseCount(*tool) == 3);
    CHECK(rmre5::made::Find("grapple_gun.png")->bases[0] == 0x011E);
    CHECK(rmre5::made::Find("samurai_edge.png")->bases[0] == 0x0102);
    CHECK(rmre5::made::Find("fidelity_card.png") == nullptr);
    CHECK(rmre5::made::Find("flamethrower.png") == nullptr);
    CHECK(rmre5::made::Find("") == nullptr);
}

TEST_CASE("The mod ships each made picture's parts and none of the pictures made from the game's", "[items]") {
    const auto charms = rm::test::ConfigDir() / "charms";
    for (const auto& m : rmre5::made::kMade) {
        INFO(std::string(m.name));
        CHECK(std::filesystem::exists(charms / std::string(m.parts)));
        CHECK_FALSE(std::filesystem::exists(charms / (std::string(m.name) + ".png")));
        CHECK(std::filesystem::exists(rm::test::ConfigDir() / "icons" / (std::string(m.icon) + ".png")));
    }
    // Every charm the content names has its picture: made here, or a file of the mod's.
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    std::set<std::string> pictures;
    for (const auto& character : loaded.content->characters()) {
        for (const auto& skin : character.skins) {
            for (const auto& c : skin.build.charms) pictures.insert(c.picture);
        }
    }
    for (const auto& perk : loaded.content->perks()) {
        if (perk.build) {
            for (const auto& c : perk.build->charms) pictures.insert(c.picture);
        }
    }
    CHECK(pictures.size() >= 4);
    for (const std::string& picture : pictures) {
        INFO(picture);
        if (picture.empty()) continue;
        CHECK((rmre5::made::Find(picture) != nullptr || std::filesystem::exists(charms / picture)));
    }
}

TEST_CASE("The Uroboros Virus is the herb's vial, its green liquid turned black and violet, the tendrils over it", "[items]") {
    Pixels vial = Blank();
    At(vial, 40, 70) = {60, 200, 70, 255};    // the green liquid, lit
    At(vial, 50, 30) = {240, 240, 240, 255};  // the glass and cap: no green
    At(vial, 41, 70) = {60, 200, 70, 0};      // transparent stays so
    Pixels tendrils = Blank();
    At(tendrils, 45, 80) = {14, 4, 22, 255};
    At(vial, 45, 80) = {60, 200, 70, 255};
    const auto made = rmre5::made::Make(*rmre5::made::Find("uroboros_virus"), {vial}, tendrils);
    REQUIRE(made.size() == rmre5::made::kPixels);
    const Rgba liquid = At(made, 40, 70);
    CHECK(liquid.a == 255);
    CHECK(liquid.g < 60);          // no longer green
    CHECK(liquid.b > liquid.g);    // a violet sheen
    CHECK(liquid.r > liquid.g);
    CHECK(At(made, 50, 30).r == 240);  // the glass as it was
    CHECK(At(made, 41, 70).a == 0);
    CHECK(At(made, 45, 80).r == 14);   // a tendril over the liquid
    CHECK(At(made, 45, 80).b == 22);
}

TEST_CASE("The Grapple Gun is the M93R at 90/102 toward the bottom right, the hook and its cable over it", "[items]") {
    // The M93R: one opaque grey square at its frame's middle.
    Pixels m93r = Blank();
    for (int y = 41; y < 61; ++y) {
        for (int x = 41; x < 61; ++x) At(m93r, x, y) = {80, 80, 80, 255};
    }
    Pixels hook = Blank();
    At(hook, 11, 21) = {150, 152, 158, 255};
    const auto made = rmre5::made::Make(*rmre5::made::Find("grapple_gun"), {m93r}, hook);
    REQUIRE(made.size() == rmre5::made::kPixels);
    // The square's middle (51, 51) lands at (10 + 51 * 90 / 102, 12 + 51 * 90 / 102) = (55, 57).
    CHECK(At(made, 55, 57).a == 255);
    CHECK(At(made, 55, 57).r == 80);
    // Its left edge (41) lands at 10 + 41 * 90 / 102 = 46.2: left of it is empty; its right edge (61) at 63.8.
    CHECK(At(made, 44, 57).a == 0);
    CHECK(At(made, 47, 57).a == 255);
    CHECK(At(made, 65, 57).a == 0);
    // The hook is on top, where the gun is not.
    CHECK(At(made, 11, 21).r == 150);
    CHECK(At(made, 11, 21).a == 255);
}

TEST_CASE("The Reloading Tool fans the flame, acid and nitrogen rounds over the mod's press", "[items]") {
    const Pixels flame = Disc({220, 40, 30, 255}, 10.0f), acid = Disc({60, 200, 60, 255}, 10.0f), nitrogen = Disc({220, 220, 230, 255}, 10.0f);
    Pixels press = Blank();
    for (int y = 74; y < 88; ++y) {
        for (int x = 18; x < 86; ++x) At(press, x, y) = {58, 60, 66, 255};
    }
    const auto made = rmre5::made::Make(*rmre5::made::Find("reloading_tool"), {flame, acid, nitrogen}, press);
    REQUIRE(made.size() == rmre5::made::kPixels);
    // Each round's middle at its place: the flame round left, the acid one high in the middle, the nitrogen one right.
    CHECK(At(made, 42, 46).r == 220);
    CHECK(At(made, 42, 46).g == 40);
    CHECK(At(made, 51, 31).g == 200);
    CHECK(At(made, 78, 46).b == 230);
    // A round is 62/102 of its picture: the disc's radius 10 is about 6 there.
    CHECK(At(made, 42 + 8, 46).a == 0);
    CHECK(At(made, 42 + 4, 46).a == 255);
    // The press shows under them, and nothing is drawn where neither is.
    CHECK(At(made, 20, 85).r == 58);
    CHECK(At(made, 2, 2).a == 0);

    // The flame round is turned 18 degrees counter-clockwise: a mark 20 pixels below its picture's middle (12.16 at 62/102)
    // lands below and to the right of the round's middle, (42 + 12.16 sin 18, 46 + 12.16 cos 18) = (45.8, 57.6), not to
    // the left (38.2, 57.6), where nothing else is drawn.
    Pixels marked = flame;
    for (int y = 0; y < N; ++y) {
        for (int x = 0; x < N; ++x) {
            const float dx = x + 0.5f - 51.0f, dy = y + 0.5f - 71.0f;
            if (dx * dx + dy * dy <= 25.0f) At(marked, x, y) = {20, 20, 240, 255};
        }
    }
    const auto turned = rmre5::made::Make(*rmre5::made::Find("reloading_tool"), {marked, acid, nitrogen}, press);
    CHECK(At(turned, 45, 57).b == 240);
    CHECK(At(turned, 38, 57).a == 0);
}

TEST_CASE("A made picture needs every base and the parts at the item picture's size", "[items]") {
    const auto& tool = *rmre5::made::Find("reloading_tool");
    const Pixels ok = Blank();
    CHECK(rmre5::made::Make(tool, {ok, ok}, ok).empty());          // a base missing
    CHECK(rmre5::made::Make(tool, {ok, ok, Pixels(10)}, ok).empty());
    CHECK(rmre5::made::Make(tool, {ok, ok, ok}, Pixels(10)).empty());
    CHECK(rmre5::made::Make(tool, {ok, ok, ok}, ok).size() == rmre5::made::kPixels);
    CHECK(rmre5::made::Make(*rmre5::made::Find("samurai_edge"), {ok}, ok).size() == rmre5::made::kPixels);
}
