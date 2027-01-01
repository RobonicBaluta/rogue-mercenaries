#include <catch_amalgamated.hpp>
#include <cstring>
#include "../adapters/re5/src/aim_laser.h"
#include "nlohmann/json.hpp"

#include "../adapters/re5/src/gameplay_options.h"
#include "../adapters/re5/src/aim_menu.h"
#include "../adapters/re5/src/settings_reset.h"
#include "../adapters/re5/src/settings_tabs.h"
#include "../adapters/re5/src/value_rows.h"

namespace gp = rmre5::gameplay;
using namespace gp;

TEST_CASE("GAME keeps both lenses, the stage tint and the independent walk across restarts", "[gameplay-options]") {
    namespace tabs = rmre5::settingstabs;
    for (const char* key : {tabs::kField, tabs::kAimView, tabs::kTint, tabs::kAimWalk}) {
        const int row = tabs::PlaceOf(key);
        REQUIRE(row >= 0);
        REQUIRE(row < static_cast<int>(std::size(tabs::kPlaces)));
        CHECK(std::string_view(tabs::kPlaces[row].tab) == tabs::kGameTab);
    }
    Options old;
    nlohmann::json j = {{"sniper_normal_aim", true}};
    Load(j, old);
    CHECK(old == Options{0, 0, Tint::Original, false});
    for (int i = 0; i < kViews; ++i) {
        Options want{ViewAt(i), ViewAt(kViews - 1 - i), static_cast<Tint>(i % 3), i % 2 != 0};
        Save(j, want);
        Options got;
        Load(nlohmann::json::parse(j.dump()), got);
        CHECK(got == want);
        CHECK(j["sniper_normal_aim"] == true);
    }
    Load(nlohmann::json{{"aim_view", 99}, {"field_of_view", 13}, {"move_while_aiming", "false"}, {"colour_tint", 9}}, old);
    CHECK(old == Options{52, 0, Tint::Original, false});
    Load(nlohmann::json{{"aim_view", 20}, {"field_of_view", 20}, {"move_while_aiming", true}, {"colour_tint", "neutral"}}, old);
    CHECK(old == Options{60, 60, Tint::Neutral, true});
    Save(j, old);
    CHECK(j["field_of_view"] == 60);
    CHECK(j["aim_view"] == 60);
    Load(j, old);
    CHECK(old == Options{60, 60, Tint::Neutral, true});
    CHECK(Label(0) == "ORIGINAL");
    CHECK(ViewAt(rmre5::valuerows::Step(0, -1, kViews)) == 60);
    CHECK(ViewAt(rmre5::valuerows::Step(ViewIndex(60), 1, kViews)) == 0);
    for (int i = 1; i < kViews; ++i) {
        const int angle = 40 + (i - 1) * 2;
        CHECK(ViewAt(i) == angle);
        CHECK(ViewIndex(angle) == i);
        CHECK(Label(angle) == std::to_string(angle) + "°");
    }
}

TEST_CASE("Original is a no-op, shoulder zoom is independent and event cameras are left to RE5", "[gameplay-options]") {
    for (auto action : {Action::Aim, Action::Travel, Action::Reload, Action::Other})
        CHECK(View(48, 0, 0, action, false) == 48);
    CHECK(View(48, 60, 42, Classify(3), false) == 60);
    CHECK(View(32, 60, 0, Classify(0x1c), false) == 32);
    CHECK(View(32, 60, 42, Classify(0x1e), false) == 42);
    CHECK(View(40, 60, 42, Classify(0x21), false) == 42);
    CHECK(View(12, 60, 42, Classify(0x21), true) == 12);
    CHECK(View(32, 52, 42, Classify(0x1f), false) == 52);
    CHECK(View(12, 60, 60, Action::Aim, true) == 12);
    for (int id : {-1, 0x16, 0x23, 0x27, 0x6d, 0x6e, 999})
        CHECK(View(40, 60, 60, Classify(id), false) == 40);
    CHECK(View(179, 60, 60, Action::Travel, false) == 179);
    CHECK(ProjectionScale(42, 42) == 1);
    CHECK(ProjectionScale(40, 60) == Catch::Approx(0.630415).margin(0.00001));
}

TEST_CASE("The angle on the row holds through both halves of a pickup and pick-up-and-use", "[gameplay-options]") {
    for (int id : {0x57, 0x58, 0x59, 0x5a}) {
        REQUIRE(Classify(id) == Action::Pickup);
        for (float native : {32.f, 40.f, 45.f}) {
            CHECK(View(native, 60, 44, Classify(id), false) == 60);
            CHECK(View(native, 40, 60, Classify(id), false) == 40);
            CHECK(View(native, 0, 60, Classify(id), false) == native);
        }
    }
    CHECK(ProjectionScale(45, 40) > 1);
}

TEST_CASE("Original, Soft and Neutral use only the stage's own grade", "[gameplay-options]") {
    // s100_a00 input levels (type 10). The stage has more green because it clips less of that channel.
    const Colour levels{0.131f, 0.075f, 0.15f};
    CHECK(Balance(levels, Tint::Original) == levels);
    const auto soft = Balance(levels, Tint::Soft), neutral = Balance(levels, Tint::Neutral);
    CHECK(neutral[0] == neutral[1]);
    CHECK(neutral[1] == neutral[2]);
    CHECK(neutral[0] == Catch::Approx(0.356 / 3).margin(1.e-6));
    for (int c = 0; c < 3; ++c) CHECK(soft[c] == Catch::Approx((levels[c] + neutral[c]) / 2));
    CHECK(ColourStep(0, 2));
    CHECK(ColourStep(1, 4));
    CHECK(ColourStep(2, 10));
    CHECK(ColourStep(3, 7));
    CHECK_FALSE(ColourStep(3, 14));
    CHECK_FALSE(ColourStep(10, 4));
    CHECK_FALSE(ColourStep(12, 8));
    CHECK_FALSE(ColourStep(13, 8));
}

TEST_CASE("The same walk switch works in Rogue and regular RE5 for the local player, never in Versus", "[gameplay-options]") {
    for (int mode : {0, 2, 3, 4, 5}) CHECK(Playing(mode));
    for (int mode : {-1, 1, 6}) CHECK_FALSE(Playing(mode));
    const auto on = MovementFor(true, true, false, false);
    CHECK(on.walk);
    CHECK(on.withEm);
    for (const auto off : {MovementFor(false, true, false, false), MovementFor(true, false, false, false)}) {
        CHECK_FALSE(off.walk);
        CHECK_FALSE(off.withEm);
    }
    for (int own : {0, 1}) {
        const std::array<int, 2> controls{own == 0 ? 0 : 2, own == 1 ? 0 : 2};
        for (int slot = 0; slot < 2; ++slot)
            CHECK((on.walk && LocalControl(controls[slot])) == (own == slot));
    }
    CHECK_FALSE(LocalControl(1));
    CHECK_FALSE(LocalControl(-1));
}

TEST_CASE("The plugin keeps its own category and only one movement handler runs", "[gameplay-options]") {
    for (bool wanted : {false, true}) {
        const auto plugin = MovementFor(wanted, true, true, true);
        CHECK_FALSE(plugin.walk);
        CHECK(plugin.withEm);
        const auto hooksOff = MovementFor(wanted, true, true, false);
        CHECK(hooksOff.walk == wanted);
        CHECK(hooksOff.withEm);
    }
}

TEST_CASE("Walking uses the stick opposite aim on each control layout, even when vanilla movement is idle", "[gameplay-options]") {
    const Axes left{1, 0}, right{0, -1};
    for (int layout : {0, 1, 2, 3}) {
        const bool aimsRight = layout == 1 || layout == 3;
        const auto free = WalkStick(layout, false, left, right);
        CHECK(free.right == (aimsRight ? 1 : 0));
        CHECK(free.forward == (aimsRight ? 0 : -1));
        const auto zoom = WalkStick(layout, true, {1, 1}, {-1, -1});
        CHECK(zoom.right == (aimsRight ? 1 : -1));
        CHECK(zoom.forward == 0);
        const auto aimOnly = WalkStick(layout, false, aimsRight ? Axes{} : left, aimsRight ? right : Axes{});
        CHECK(aimOnly.right == 0);
        CHECK(aimOnly.forward == 0);
    }
    CHECK(WalkStick(-1, false, left, right).right == 0);
    CHECK(WalkStick(4, false, left, right).forward == 0);
    CHECK(InputOpen(0, 0, true, false, false, true));
    CHECK_FALSE(InputOpen(0, 0, true, false, false, false));
    CHECK_FALSE(InputOpen(0x200, 0, true, false, false, true));
    CHECK_FALSE(InputOpen(0, 0, true, true, false, true));
}

TEST_CASE("A walking step is relative to the camera. Diagonals, low frame rates and paused input cannot speed it up", "[gameplay-options]") {
    for (int fps : {30, 60, 120, 240}) {
        const auto step = Stride({1, 1}, 0, -250, 1.0f / fps);
        CHECK(std::hypot(step.x, step.z) * fps == Catch::Approx(95).margin(0.001));
        CHECK(step.x > 0);
        CHECK(step.z < 0);
    }
    CHECK(Stride({0, -1}, 3, 0, 0.01f).x == Catch::Approx(-0.95));
    CHECK(Stride({0, 0.5f}, 3, 0, 0.01f).x == Catch::Approx(0.475));
    CHECK(Stride({1, 0}, 0, 1, 0.2f).x == Catch::Approx(-4.75));
    CHECK(Stride({1, 1}, 0, 0, 0.01f).x == 0);
    CHECK(Stride({1, 1}, 0, 1, 0).x == 0);
    CHECK(Stride({}, 1, 0, 0.01f).x == 0);
}

TEST_CASE("Knife, turrets, cover and input holds cannot reuse a weapon walk", "[gameplay-options]") {
    for (int id : {0x1b, 0x1c, 0x1e, 0x1f, 0x23, 0x27, 0x6d, 0x6e}) {
        const bool allowed = std::find(kWeaponActions.begin(), kWeaponActions.end(), id) != kWeaponActions.end();
        CHECK(allowed == (id <= 0x1f));
    }
    CHECK(FreeStance(0));
    for (unsigned state : {0x100u, 0x400u, 0x4000u}) CHECK_FALSE(FreeStance(state));
    CHECK(InputOpen(0, 0, false, false, false));
    for (unsigned flag : {0x200u, 0x400u, 0x1000u, 0x10000000u}) CHECK_FALSE(InputOpen(flag, 0, false, false, false));
    CHECK_FALSE(InputOpen(0, 0x800000, false, false, false));
    CHECK_FALSE(InputOpen(0, 0, true, false, false));
    CHECK_FALSE(InputOpen(0, 0, false, true, false));
    CHECK_FALSE(InputOpen(0, 0, false, false, true));
}

TEST_CASE("Stock co-op gets regular resolved positions and the last step on release", "[gameplay-options]") {
    for (int fps : {30, 60, 120, 240}) {
        PositionClock clock;
        const float dt = 1.f / fps;
        int sent = 0;
        for (int i = 0; i < fps * 5; ++i) if (clock.Due(true, dt)) ++sent;
        CHECK(sent == 49);
        CHECK(clock.Due(false, dt));
        CHECK_FALSE(clock.Due(false, dt));
        CHECK_FALSE(clock.Due(true, dt));
        CHECK(clock.Due(false, dt));
    }
}

TEST_CASE("The foot targets alternate without changing the weapon pose", "[gameplay-options]") {
    CHECK(FootOffset(0, {0, 1}, false).up == 0);
    CHECK(FootOffset(0, {0, 1}, false).z - FootOffset(26, {0, 1}, false).z == Catch::Approx(26));
    CHECK(FootOffset(21, {1, 0}, false).x == Catch::Approx(-8));
    CHECK(FootOffset(13, {0, -1}, false).up == 0);
    CHECK(FootOffset(13, {0, -1}, true).up == Catch::Approx(7));
    CHECK(FootOffset(39, {-1, 0}, false).up == Catch::Approx(7));
    Gait feet;
    feet.Advance({}, 0.03f);
    CHECK(feet.weight == 0);
    for (int i = 0; i < 10; ++i) feet.Advance({1, 0}, 0.016f);
    CHECK(feet.phase == 10);
    feet.Advance({-1, 0}, 0.016f);
    CHECK(feet.direction.x > 0);
    feet.Advance({}, 0.016f);
    CHECK(feet.weight > 0);
    for (int i = 0; i < 10; ++i) feet.Advance({}, 0.016f);
    CHECK(feet.weight == 0);
    CHECK(feet.phase == 0);
    feet.Advance({100, 0}, 0.016f);
    CHECK(feet.weight == 0);
}

namespace sight = rmre5::aim;

TEST_CASE("Only a supported shoulder weapon can take over the sight and steering", "[gameplay-options][native-laser]") {
    using namespace sight;
    // Grenade, incendiary, flash, proximity bomb, knives, stun rod, flamethrower, egg and empty hands.
    for (unsigned item : {0x106u, 0x107u, 0x108u, 0x10Au, 0x101u, 0x10Eu, 0x122u, 0x121u, 0x100u, 0x401u}) {
        CAPTURE(item);
        REQUIRE(SightWeapon(item, 0, 0) == Weapon::None);
        for (auto display : {Sight::Original, Sight::Laser, Sight::Both, Sight::Crosshair}) {
            sight::Options o;
            o.free = true;
            o.sight = display;
            for (bool mouse : {false, true})
                CHECK(Present(o, SightWeapon(item, 0, 0), mouse, true, true) == Presentation::Original);
        }
    }
    CHECK(SightWeapon(0x102, 0, 1) == Weapon::Gun);
    CHECK(SightWeapon(0x10C, 0, 1) == Weapon::Gun);  // grenade launcher
    CHECK(SightWeapon(0x105, 1, 1) == Weapon::None);
    CHECK(SightWeapon(0x105, 0, 1) == Weapon::Gun);
    CHECK(SightWeapon(0x10F, 0, 0) == Weapon::Bow);
    CHECK(SightWeapon(0x10F, 0, 1) == Weapon::Gun);
    CHECK(SightWeapon(0x102, 0, -1) == Weapon::None);
    for (int action : {0x1b, 0x1c, 0x1e}) CHECK(ShoulderAction(action));
    for (int action : {0, 0x1d, 0x1f, 0x20, 0x21}) CHECK_FALSE(ShoulderAction(action));
    sight::Options o;
    for (bool mouse : {false, true}) {
        o.sight = Sight::Laser;
        CHECK(Present(o, Weapon::Gun, mouse, true, true) == Presentation::Laser);
        CHECK(Present(o, Weapon::Gun, mouse, false, true) == Presentation::Original);
        CHECK(Present(o, Weapon::Gun, mouse, true, false) == Presentation::Original);
        CHECK(Present(o, Weapon::Bow, mouse, true, false) == Presentation::Original);
        o.free = true;
        CHECK(Present(o, Weapon::Bow, mouse, true, false) == (mouse ? Presentation::Mark : Presentation::Original));
        o.free = false;
        o.sight = Sight::Both;
        CHECK(Present(o, Weapon::Gun, mouse, true, true) == Presentation::Both);
        CHECK(Present(o, Weapon::Bow, mouse, true, false) == Presentation::Mark);
        o.sight = Sight::Crosshair;
        CHECK(Present(o, Weapon::Gun, mouse, true, true) == Presentation::Mark);
    }
}

namespace {
struct LaserFixture {
    std::array<unsigned char, 4096> bytes{};
    template<class T> bool Read(std::uintptr_t at, T& out) const {
        if (at > bytes.size() - sizeof(T)) return false;
        std::memcpy(&out, bytes.data() + at, sizeof(T));
        return true;
    }
    template<class T> bool Write(std::uintptr_t at, const T& in) {
        if (at > bytes.size() - sizeof(T)) return false;
        std::memcpy(bytes.data() + at, &in, sizeof(T));
        return true;
    }
    template<class T> T Get(std::uintptr_t at) const {
        T out{};
        REQUIRE(Read(at, out));
        return out;
    }
};
}

TEST_CASE("The native laser keeps RE5 visibility, fade, sprite opacity and the next viewport's colours", "[gameplay-options][native-laser]") {
    using namespace re5::off;
    using namespace sight;
    LaserFixture m;
    constexpr std::uintptr_t laser = 0x100, parts = 0x500, sprite = 0xa00, next = 0xb00;
    const auto set = [&](std::uintptr_t offset, const auto& value) { REQUIRE(m.Write(laser + offset, value)); };
    set(kLaserHasDot, std::uint8_t{1});
    set(kLaserPartCount, std::uint16_t{1});
    set(kLaserParts, parts);
    m.Write(parts, sprite);
    m.Write(sprite + kLaserSpriteNext, next);
    m.Write(next + kLaserSpriteNext, sprite);  // cycle
    using Pair = std::array<std::uint32_t, 2>;
    const Pair red{0x80ff0000, 0xa0400000};
    for (auto p : {sprite, next}) m.Write(p + kLaserSpriteColours, red);
    for (auto offset : kLaserColours) {
        set(offset, Light{.5f, .125f, 0});
        set(offset + 12, .75f);
    }
    const Light end{1,2,3}, hit{4,5,6};
    CHECK(ValidSegment(end, hit));
    CHECK_FALSE(ValidSegment(hit, hit));
    CHECK_FALSE(ValidSegment(hit, {NAN,0,0}));
    CHECK_FALSE(ValidSegment({INFINITY,0,0}, hit));
    set(kLaserEnd, end);
    const auto before = m.bytes;
    {
        NativeLaser edit(m, laser, {0,0,255}, &hit, LaserStage::Owner);
        CHECK(m.Get<Light>(laser + kLaserEnd) == hit);
        CHECK(m.Get<std::uint8_t>(laser + kLaserShowLocal) == 1);
        for (auto offset : kLaserColours) {
            CHECK(m.Get<Light>(laser + offset) == Light{0,0,.5f});
            CHECK(m.Get<float>(laser + offset + 12) == .75f);
        }
        for (auto p : {sprite, next}) CHECK(m.Get<Pair>(p + kLaserSpriteColours) == Pair{0x800000ff, 0xa0000040});
    }
    CHECK(m.bytes == before);
    {
        NativeLaser other(m, laser, {0,255,0}, &hit, LaserStage::OtherView);
        CHECK(m.Get<Light>(laser + kLaserEnd) == hit);
        CHECK(m.Get<std::uint8_t>(laser + kLaserShowLocal) == 0);
        CHECK(m.Get<Pair>(sprite + kLaserSpriteColours) == red);
        CHECK(m.Get<Light>(laser + kLaserColours[0]) == Light{.5f,.125f,0});
    }
    CHECK(m.bytes == before);
    {
        NativeLaser update(m, laser, {0,255,0}, nullptr, LaserStage::Update);
        CHECK(m.Get<Light>(laser + kLaserEnd) == end);
        CHECK(m.Get<std::uint8_t>(laser + kLaserShowLocal) == 0);
        CHECK(m.Get<Pair>(sprite + kLaserSpriteColours) == red);
        CHECK(m.Get<Light>(laser + kLaserColours[0]) == Light{0,.5f,0});
    }
    CHECK(m.bytes == before);
    for (bool special : {true, false}) {
        set(kLaserSpecial, std::uint8_t(special));
        m.Write(parts + kLaserPartKind, std::uint8_t(!special));
        NativeLaser edit(m, laser, {0,255,0}, nullptr, LaserStage::Owner);
        CHECK(m.Get<Pair>(sprite + kLaserSpriteColours) == red);
    }
    m.Write(parts + kLaserPartKind, std::uint8_t{0});
    {
        NativeLaser edit(m, laser, {0,255,0}, nullptr, LaserStage::Owner);
        m.Write(sprite + kLaserSpriteColours, Pair{0,0});
    }
    CHECK(m.Get<Pair>(sprite + kLaserSpriteColours) == Pair{0,0});
}

TEST_CASE("Free aim leaves the view still across most of the picture and turns only on overflow", "[gameplay-options]") {
    CHECK(sight::MouseMotion({2, 1}, 1, false) == sight::Cursor{2, -1});
    CHECK(sight::MouseMotion({2, 1}, 2, false) == sight::Cursor{-2, 1});
    CHECK(sight::MouseMotion({2, 1}, 3, false) == sight::Cursor{-2, -1});
    CHECK(sight::MouseMotion({2, 1}, 3, true) == sight::Cursor{2, 1});
    CHECK_FALSE(sight::RecentDraw(99, 0));
    CHECK(sight::RecentDraw(1000, 990));
    CHECK_FALSE(sight::RecentDraw(1000, 500));
    sight::Sweep s;
    CHECK(s.Move({.62f, -.68f}, true, .016f) == sight::Cursor{});
    const auto spill = s.Move({.18f, -.22f}, true, .016f);
    CHECK(std::abs(spill.x - .10f) < .001f);
    CHECK(std::abs(spill.y + .20f) < .001f);
    CHECK(s.Move({}, true, .016f) == sight::Cursor{});
    CHECK(s.Move({-.2f, .4f}, true, .016f) == sight::Cursor{});
    s = {};
    CHECK(s.Move({1, 1}, false, .016f) == sight::Cursor{});
    CHECK(s.cursor.x < .05f);
    const auto here = s.cursor;
    CHECK(s.Move({NAN, 1}, true, .016f) == sight::Cursor{});
    CHECK(s.cursor == here);
    CHECK(sight::Extent(60, 16.f / 9) > 35);
    CHECK(sight::Extent(60, 1) < 23);
    CHECK(sight::Follow(.25f, .5f, .375f) == .25f);
    CHECK(sight::Follow(.25f, -.5f, .375f) == -.125f);
}

TEST_CASE("Aiming defaults survive old settings and the two editors keep separate colours and controls", "[gameplay-options]") {
    using sight::Row;
    sight::Profiles p;
    nlohmann::json j = {{"sniper_normal_aim", true}};
    sight::Load(j, p);
    CHECK(p == sight::Profiles{});
    CHECK_FALSE(p[0].Custom());
    CHECK(p[0].shape == sight::Shape::Cross);
    int seat = 0;
    CHECK_FALSE(sight::Step(p, seat, Row::Pointer, 1));
    for (auto r : {Row::Display, Row::Gap, Row::Weight, Row::Size}) REQUIRE(sight::Step(p, seat, r, 1));
    CHECK(p[0].Cross());
    CHECK_FALSE(sight::WithEm(p, true, true));
    REQUIRE(sight::Step(p, seat, Row::Seat, 1));
    CHECK(seat == 1);
    for (auto r : {Row::Camera, Row::Pointer, Row::Form, Row::Dot}) REQUIRE(sight::Step(p, seat, r, 1));
    CHECK_FALSE(sight::WithEm(p, true, false));
    CHECK_FALSE(sight::WithEm(p, false, true));
    CHECK(sight::WithEm(p, true, true));
    p[1].colour.index = p[1].laser.index = sight::kCustom;
    for (auto r : {Row::Red, Row::Blue, Row::BeamRed}) REQUIRE(sight::Step(p, seat, r, 1));
    CHECK(p[1].colour.Value()[2] == 0);
    CHECK(p[1].laser.Value()[0] == 0);
    const auto page = sight::Menu(p, 1, true, true);
    REQUIRE(page.aimPreview);
    CHECK(*page.aimPreview == p[1]);
    const auto rows = sight::Rows(p[1]);
    CHECK(std::find(rows.begin(), rows.end(), Row::Gap) == rows.end());
    CHECK(std::find(rows.begin(), rows.end(), Row::BeamGreen) != rows.end());
    sight::Save(j, p);
    sight::Profiles back;
    sight::Load(nlohmann::json::parse(j.dump()), back);
    CHECK(back == p);
    CHECK(j["sniper_normal_aim"] == true);
    j["aiming"][0] = {{"free", 1}, {"shape", -1}, {"colour", 12}, {"rgb", {0, 256, 2}}, {"size", 999}};
    sight::Profiles safe;
    sight::Load(j, safe);
    CHECK(safe[0] == sight::Options{});
    CHECK(safe[1] == p[1]);
}

TEST_CASE("Reset replaces only menu preferences, can fail safely and Undo restores the prior snapshot once", "[gameplay-options]") {
    rmre5::MenuReset reset;
    rmre5::Settings settings;
    settings.aiming[1].free = true;
    settings.gameplay.walk = true;
    settings.overlayKey = 7;
    settings.discordLobbies = "no";
    settings.lastPartner = "previous";
    settings.musicOffered = {"reunion"};
    settings.everythingUnlocked = true;
    const auto fail = [](const auto&) { return false; };
    const auto save = [](const auto&) { return true; };
    CHECK_FALSE(reset.Apply(settings, fail));
    CHECK_FALSE(reset.CanUndo());
    CHECK(settings.gameplay.walk);
    REQUIRE(reset.Apply(settings, save));
    CHECK(settings.aiming == sight::Profiles{});
    CHECK_FALSE(settings.gameplay.walk);
    CHECK(settings.everythingUnlocked);
    CHECK(settings.musicOffered == std::vector<std::string>{"reunion"});
    CHECK(settings.discordLobbies == "no");
    settings.lastPartner = "new";
    settings.aiming[0].gap = 18;
    CHECK_FALSE(reset.Apply(settings, fail));
    CHECK(reset.CanUndo());
    REQUIRE(reset.Apply(settings, save));
    CHECK_FALSE(reset.CanUndo());
    CHECK(settings.aiming[1].free);
    CHECK(settings.gameplay.walk);
    CHECK(settings.aiming[0] == sight::Options{});
    CHECK(settings.overlayKey == 7);
    CHECK(settings.lastPartner == "new");
    REQUIRE(reset.Apply(settings, save));
    reset.Close();
    CHECK_FALSE(reset.CanUndo());
    CHECK_FALSE(settings.aiming[1].free);
}
