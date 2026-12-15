// What a Majini needs loaded besides its class and arm (majini_loads.h; the Deck's crashes of 2026-12-05).
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include "../adapters/re5/src/majini_loads.h"
#include "../adapters/re5/src/majini_look.h"

using namespace rmre5;

namespace {
bool Has(const std::vector<std::uint32_t>& forms, std::uint32_t id) { return std::find(forms.begin(), forms.end(), id) != forms.end(); }

// The game's own resource lists (0x1B entries each, read from the exe: 0x00F6FDC8 uEm10, 0x00F6FEB0 uEm1d), as {path, class}.
enum Kind : std::uintptr_t { Model = 1, Montage, Hit, Adjust, Sound, Motion, Shape, Weight, Chain, Cloth, Joint, MotionSe, Attribute, Adhesion, Effect, ChainCol, Neck };
constexpr std::uintptr_t kLow = 100, kBody = 101, kFighterSound = 102, kFighterSe = 103, kFirstMotion = 110;
constexpr std::uintptr_t kLookBody = 201, kLookSound = 202, kLookSe = 203, kFighterAdjust = 1, kLookAdjust = 2;

std::vector<UnitResource> FighterList() {
    std::vector<UnitResource> l{{kLow, Model}, {kBody, Model}, {kBody, Montage}, {1, Hit}, {kFighterAdjust, Adjust}, {kFighterSound, Sound}};
    for (std::uintptr_t g = 0; g < 10; ++g) l.push_back({g == 7 ? 0 : kFirstMotion + g, Motion});  // em10_g00..g09, no g07
    for (const UnitResource& r : {UnitResource{kBody, Shape}, {kBody, Weight}, {0, Chain}, {0, Cloth}, {0, Cloth}, {1, Joint},
                                  {kFighterSe, MotionSe}, {1, Attribute}, {1, Adhesion}, {1, Effect}, {0, ChainCol}}) l.push_back(r);
    return l;
}

std::vector<UnitResource> LookList() {
    std::vector<UnitResource> l{{kLookBody, Model}, {kLookBody, Montage}, {1, Hit}, {kLookAdjust, Adjust}, {kLookSound, Sound}};
    for (int g = 0; g < 10; ++g) l.push_back({0, Motion});  // a bystander's: ten empty places
    for (const UnitResource& r : {UnitResource{kLookBody, Shape}, {kBody, Weight}, {0, Chain}, {0, Cloth}, {0, Cloth}, {1, Joint},
                                  {kLookSe, MotionSe}, {1, Attribute}, {1, Adhesion}, {1, Effect}, {0, ChainCol}, {1, Neck}}) l.push_back(r);
    return l;
}

int Take(std::vector<UnitResource>& look, const std::vector<UnitResource>& fighter) {
    return TakeFighterParts(look.data(), look.size(), fighter.data(), fighter.size(), {Motion, Sound, MotionSe, Adjust});
}
}  // namespace

TEST_CASE("A Majini arm loads every form the game can turn it into, on any stage", "[resources]") {
    // The Deck's stage-202 arena: uEm12 armed with 0x7015F made a uWp6f (0x16F), never loaded there.
    const auto f15F = MajiniArmForms(0x7015F);
    CHECK(Has(f15F, 0x7015F));
    CHECK(Has(f15F, 0x7016F));
    CHECK(f15F.size() == 2);
    // 0x160: one-handed it is made a 0x15F; in chapter 3 a 0x163, whose own form is 0x16F.
    const auto f160 = MajiniArmForms(0x70160);
    for (const std::uint32_t id : {0x70160u, 0x7015Fu, 0x70163u, 0x7016Fu}) CHECK(Has(f160, id));
    CHECK(f160.size() == 4);
    CHECK(MajiniArmForms(0x70163) == std::vector<std::uint32_t>{0x70163, 0x7016F});
    CHECK(MajiniArmForms(0x70161) == std::vector<std::uint32_t>{0x70161, 0x70165});
    // Arms the game never changes stay alone; so do ids that are no arm.
    CHECK(MajiniArmForms(0x70151) == std::vector<std::uint32_t>{0x70151});
    CHECK(MajiniArmForms(0x70176) == std::vector<std::uint32_t>{0x70176});
    CHECK(MajiniArmForms(0x6015F) == std::vector<std::uint32_t>{0x6015F});
}

TEST_CASE("Every Majini class brings the objects its set records would", "[resources]") {
    // The Wesker arena's adds (uEm10, uEm11) died needing om1202.
    for (const char* name : {"uEm10", "uEm11", "uEm12", "uEm13", "uEm14", "uEm15", "uEm1d", "uEm1e", "uEm1f", "uEm21", "uEm92"}) {
        CHECK(IsMajiniClass(name));
    }
    for (const char* name : {"uEm16", "uEm20", "uEm22", "uEm30", "uEm81", "uOm1202", "", "uEm1"}) CHECK_FALSE(IsMajiniClass(name));
    CHECK(std::string_view(kMajiniArchives[0]) == "uOm1202");
    CHECK(std::string_view(kMajiniArchives[1]) == "uOm1203");
}

// Discord "Enemies T-Posing" (1582348532029853796, 2026-12-15): the Kijuju looks' own lists have no motions.
TEST_CASE("A Kijuju look keeps its body and takes its Majini's motions, sounds and collision, each in its own slot", "[director][resources]") {
    CHECK(std::string_view(LookFighter("uEm1d")) == "uEm10");
    CHECK(std::string_view(LookFighter("uEm1e")) == "uEm11");
    for (const char* name : {"uEm10", "uEm11", "uEm12", "uEm1f", "uEm21", "uEm1", ""}) CHECK(LookFighter(name) == nullptr);

    std::vector<UnitResource> look = LookList();
    const std::vector<UnitResource> fighter = FighterList();
    REQUIRE(look.size() == 27);
    REQUIRE(fighter.size() == 27);
    CHECK(Take(look, fighter) == 12);  // nine motion lists, the two sound banks and the collision body
    // The loader counts the empty place too: slot n is em10_g0n, g07 none, as a uEm10 has them.
    std::uintptr_t slot = 0;
    for (const UnitResource& r : look) {
        if (r.type != Motion) continue;
        INFO("motion slot " << slot);
        CHECK(r.path == (slot == 7 ? 0 : kFirstMotion + slot));
        ++slot;
    }
    CHECK(slot == 10);
    // Its body stays its own, and nothing of the fighter's far-away body comes along.
    const std::vector<UnitResource> before = LookList();
    for (std::size_t i = 0; i < look.size(); ++i) {
        INFO("entry " << i);
        CHECK(look[i].type == before[i].type);
        if (look[i].type == Sound) CHECK(look[i].path == kFighterSound);
        else if (look[i].type == MotionSe) CHECK(look[i].path == kFighterSe);
        else if (look[i].type == Adjust) CHECK(look[i].path == kFighterAdjust);
        else if (look[i].type != Motion) CHECK(look[i].path == before[i].path);
    }
}

TEST_CASE("The women's look takes after uEm11, whose list has no far-away body before its own", "[director][resources]") {
    // uEm11's list (0x00F6FF90) begins as uEm1e's does, one place earlier than uEm10's, and ends with the neck.
    std::vector<UnitResource> fighter = FighterList();
    fighter.erase(fighter.begin());
    fighter.push_back({1, Neck});
    REQUIRE(fighter.size() == 27);
    std::vector<UnitResource> look = LookList();
    CHECK(Take(look, fighter) == 12);
    for (std::size_t i = 0; i < look.size(); ++i) {
        INFO("entry " << i);
        CHECK(look[i].type == fighter[i].type);
        if (look[i].type == Motion) CHECK(look[i].path == fighter[i].path);
    }
    CHECK(look[0].path == kLookBody);
}

TEST_CASE("A look is loaded with its fighter and reads as it once placed", "[director][resources]") {
    CHECK(FieldedClass("uEm1d") == "uEm10");
    CHECK(FieldedClass("uEm1e") == "uEm11");
    CHECK(FieldedClass("uEm12") == "uEm12");
    const auto with = [](std::vector<std::string> classes) {
        AddLookFighters(classes);
        return classes;
    };
    using List = std::vector<std::string>;
    CHECK(with({"uEm1d", "uEm30"}) == List{"uEm1d", "uEm30", "uEm10"});
    CHECK(with({"uEm1e", "uEm1d", "uEm1e"}) == List{"uEm1e", "uEm1d", "uEm1e", "uEm11", "uEm10"});  // each once
    CHECK(with({"uEm10", "uEm1d"}) == List{"uEm10", "uEm1d"});                                      // there already
    CHECK(with({"uEm12", "uEm20"}) == List{"uEm12", "uEm20"});                                      // no look: as it was
    CHECK(with({}).empty());
}

TEST_CASE("Lists that do not line up leave the look's own as it was", "[director][resources]") {
    const auto same = [](const std::vector<UnitResource>& a, const std::vector<UnitResource>& b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                          [](const UnitResource& x, const UnitResource& y) { return x.path == y.path && x.type == y.type; });
    };
    std::vector<UnitResource> look = LookList();
    // A fighter with a motion slot fewer would put every later list in the wrong slot.
    std::vector<UnitResource> fewer = FighterList();
    fewer.erase(fewer.begin() + 6);
    CHECK(Take(look, fewer) == 0);
    CHECK(same(look, LookList()));
    // A "fighter" without motions (a bystander itself) is none.
    CHECK(Take(look, LookList()) == 0);
    CHECK(same(look, LookList()));
}
