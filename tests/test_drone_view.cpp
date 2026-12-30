// Drone view (desk drone-view; adapters/re5/src/drone_view.h): the camera a downed online player gets. Which camera is on and
// what switches it, the chase camera behind the partner (its turn and its swing back after 2 s, a wall between), the drone's
// flight (walls, floors, 0.5 m to 20 m above the floor, the arena's bounds), the ping's pick and cooldown, the partner's snap,
// the button hints and the ping's message.
#include <cmath>
#include <tuple>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/drone_view.h"
#include "rm/screen_fx.h"

namespace dv = rmre5::droneview;
using Catch::Approx;
using dv::Mode;
using dv::Vec3;

namespace {

const dv::Binding kHost{4, 9, 345, 678, 21}, kGuest{9, 4, 678, 345, 21};

// A flat floor at y 0 everywhere inside x -5000..5000, and a wall across x = 1000 from z -500 to 500, up to 300 high.
dv::Collide Yard() {
    dv::Collide c;
    c.blocked = [](const Vec3& a, const Vec3& b, Vec3& hit) {
        // The wall.
        if ((a[0] - 1000.0f) * (b[0] - 1000.0f) < 0.0f) {
            const float t = (1000.0f - a[0]) / (b[0] - a[0]);
            const float z = a[2] + (b[2] - a[2]) * t, y = a[1] + (b[1] - a[1]) * t;
            if (z >= -500.0f && z <= 500.0f && y <= 300.0f) {
                hit = {1000.0f, y, z};
                return true;
            }
        }
        // The floor.
        if (b[1] < 0.0f && a[1] >= 0.0f) {
            const float t = a[1] / (a[1] - b[1]);
            hit = {a[0] + (b[0] - a[0]) * t, 0.0f, a[2] + (b[2] - a[2]) * t};
            return true;
        }
        return false;
    };
    c.floor = [](float x, float y, float z, float& floorY) {
        (void)z;
        if (std::fabs(x) > 5000.0f || y < 0.0f) return false;
        floorY = 0.0f;
        return true;
    };
    return c;
}

dv::Input Pressing(bool sw, bool ping) {
    dv::Input in;
    in.switchDown = sw;
    in.pingDown = ping;
    return in;
}

}  // namespace

TEST_CASE("drone view: behind the partner as you go down, Y switches to the drone and back, off with the arena", "[drone-view]") {
    dv::View v;
    CHECK(v.mode() == Mode::Off);
    CHECK_FALSE(v.Tick(false, true, {}));
    // Down for good, Y already held as you fell: behind the partner, and the held Y is no press.
    CHECK(v.Tick(true, true, Pressing(true, false)));
    CHECK(v.mode() == Mode::Chase);
    CHECK_FALSE(v.Tick(true, true, Pressing(true, false)));
    CHECK(v.mode() == Mode::Chase);
    CHECK_FALSE(v.Tick(true, true, Pressing(false, false)));
    // Y: the drone; Y again: behind the partner.
    CHECK(v.Tick(true, true, Pressing(true, false)));
    CHECK(v.mode() == Mode::Drone);
    CHECK_FALSE(v.Tick(true, true, Pressing(false, false)));
    CHECK(v.Tick(true, true, Pressing(true, false)));
    CHECK(v.mode() == Mode::Chase);
    // The partner's player gone from this PC: the drone, and Y keeps it there.
    CHECK(v.Tick(true, false, Pressing(false, false)));
    CHECK(v.mode() == Mode::Drone);
    CHECK_FALSE(v.Tick(true, false, Pressing(true, false)));
    CHECK(v.mode() == Mode::Drone);
    // The next arena: off.
    CHECK(v.Tick(false, true, {}));
    CHECK(v.mode() == Mode::Off);
    // No partner to follow as you fall: the drone at once.
    dv::View alone;
    alone.Tick(true, false, {});
    CHECK(alone.mode() == Mode::Drone);
}

TEST_CASE("drone view: a button still held as a screen closes is no press", "[drone-view]") {
    dv::View v;
    v.Tick(true, true, Pressing(false, false));
    REQUIRE(v.mode() == Mode::Chase);
    dv::Input blocked;
    blocked.blocked = true;
    // The pause (or a card asking for A) has the buttons; A and Y close it and are still held on the first free tick.
    CHECK_FALSE(v.Tick(true, true, blocked));
    CHECK_FALSE(v.PingPressed(blocked));
    CHECK_FALSE(v.Tick(true, true, Pressing(true, true)));
    CHECK(v.mode() == Mode::Chase);
    CHECK_FALSE(v.PingPressed(Pressing(true, true)));
    // Let go and press again: they count.
    CHECK_FALSE(v.Tick(true, true, Pressing(false, false)));
    CHECK_FALSE(v.PingPressed(Pressing(false, false)));
    CHECK(v.Tick(true, true, Pressing(true, true)));
    CHECK(v.PingPressed(Pressing(true, true)));
    CHECK(v.mode() == Mode::Drone);
    // Going down behind a screen: the view starts, but nothing held then is a press.
    dv::View late;
    late.Tick(true, true, blocked);
    CHECK(late.mode() == Mode::Chase);
    CHECK_FALSE(late.Tick(true, true, Pressing(true, false)));
    CHECK(late.mode() == Mode::Chase);
}

TEST_CASE("drone view: a ping is a press, not a held button, and only while down", "[drone-view]") {
    dv::View v;
    CHECK_FALSE(v.PingPressed(Pressing(false, true)));  // not down
    v.Tick(true, true, Pressing(false, true));          // A held as you fell
    CHECK_FALSE(v.PingPressed(Pressing(false, true)));
    CHECK_FALSE(v.PingPressed(Pressing(false, false)));
    CHECK(v.PingPressed(Pressing(false, true)));
    CHECK_FALSE(v.PingPressed(Pressing(false, true)));
    // Once every 2 s at most, shown for 5 s.
    CHECK(dv::PingReady(-100.0, 0.0));
    CHECK_FALSE(dv::PingReady(10.0, 11.9));
    CHECK(dv::PingReady(10.0, 12.0));
    CHECK(dv::PingShown(10.0, 14.9));
    CHECK_FALSE(dv::PingShown(10.0, 15.0));
    CHECK_FALSE(dv::PingShown(-1.0, 1.0));
}

TEST_CASE("drone view: the chase camera sits 3 m behind and above, turns with the stick and swings back 2 s after", "[drone-view]") {
    dv::Chase c;
    dv::Input none;
    c.Step(0.0f, none, 0.016, 0.0);  // the partner faces +z
    Vec3 eye{}, target{};
    c.Place({100.0f, 0.0f, 200.0f}, eye, target);
    CHECK(target[1] == Approx(dv::kChasePivot));
    CHECK(eye[2] < target[2]);                       // behind them
    CHECK(eye[0] == Approx(100.0f).margin(0.01));
    CHECK(eye[1] > target[1]);                       // higher, looking down on them
    CHECK(target[2] == Approx(200.0f + dv::kChaseLookAhead));  // and past them
    CHECK(dv::Length(dv::Sub(eye, dv::Chase::Pivot({100.0f, 0.0f, 200.0f}))) == Approx(dv::kChaseDistance));

    // The right stick right for half a second: the view turns right (its yaw down), the camera off to their left.
    dv::Input right;
    right.turnX = 1.0f;
    for (int i = 0; i < 30; ++i) c.Step(0.0f, right, 1.0 / 60.0, 1.0 + i / 60.0);
    CHECK(c.yawOffset < -1.0f);
    c.Place({0.0f, 0.0f, 0.0f}, eye, target);
    CHECK(eye[0] > 0.0f);  // the screen's right is -x facing +z: the camera went round to +x, their left
    // Let go: it holds for 2 s ...
    const float held = c.yawOffset;
    for (int i = 0; i < 60; ++i) c.Step(0.0f, none, 1.0 / 60.0, 1.5 + i / 60.0);
    CHECK(c.yawOffset == Approx(held));
    // ... then swings back behind them.
    for (int i = 0; i < 180; ++i) c.Step(0.0f, none, 1.0 / 60.0, 3.6 + i / 60.0);
    CHECK(std::fabs(c.yawOffset) < 0.05f);
    // The mouse turns it too, and its height stays between level and steeply over them.
    dv::Input mouse;
    mouse.mouseY = 100000.0f;
    c.Step(0.0f, mouse, 0.016, 10.0);
    CHECK(c.pitchOffset == Approx(dv::kOrbitPitchMax));
    mouse.mouseY = -100000.0f;
    c.Step(0.0f, mouse, 0.016, 10.1);
    CHECK(c.pitchOffset == Approx(dv::kOrbitPitchMin));
}

TEST_CASE("drone view: the chase camera comes round behind the partner as they turn", "[drone-view]") {
    dv::Chase c;
    dv::Input none;
    c.Step(0.0f, none, 0.016, 0.0);
    for (int i = 0; i < 120; ++i) c.Step(3.0f, none, 1.0 / 60.0, i / 60.0);
    CHECK(c.yaw == Approx(3.0f).margin(0.02));
    // Across the half turn (from just under pi to just over -pi) the short way.
    for (int i = 0; i < 120; ++i) c.Step(-3.0f, none, 1.0 / 60.0, 2.0 + i / 60.0);
    CHECK(c.yaw == Approx(-3.0f).margin(0.02));
    CHECK(dv::Wrap(7.0f) == Approx(7.0f - 2.0f * dv::kPi));
}

TEST_CASE("drone view: a wall between the partner and the camera brings it in front of the wall", "[drone-view]") {
    const Vec3 target{0.0f, 150.0f, 0.0f}, eye{0.0f, 250.0f, -300.0f};
    const Vec3 hit{0.0f, 200.0f, -150.0f};
    const Vec3 in = dv::PullIn(target, eye, hit);
    CHECK(dv::Length(dv::Sub(in, target)) == Approx(dv::Length(dv::Sub(hit, target)) - dv::kChaseWallMargin));
    // A wall right behind them: no nearer than kChaseNearest.
    const Vec3 close = dv::PullIn(target, eye, {0.0f, 152.0f, -5.0f});
    CHECK(dv::Length(dv::Sub(close, target)) == Approx(dv::kChaseNearest));
    // A wall past the camera changes nothing.
    const Vec3 beyond = dv::PullIn(target, eye, {0.0f, 300.0f, -450.0f});
    CHECK(beyond == eye);
}

TEST_CASE("drone view: the drone flies the way it looks at running speed, faster with LB", "[drone-view]") {
    dv::Drone d;
    d.Start({0.0f, 300.0f, 0.0f}, {0.0f, 300.0f, 100.0f});
    CHECK(d.yaw == Approx(0.0f));
    CHECK(d.pitch == Approx(0.0f));
    dv::Input in;
    in.moveY = 1.0f;
    const Vec3 a = d.Wanted(in, 1.0 / 60.0);
    CHECK(a[2] == Approx(dv::kDroneSpeed / 60.0f));
    in.fast = true;
    CHECK(d.Wanted(in, 1.0 / 60.0)[2] == Approx(dv::kDroneSpeed * dv::kDroneFast / 60.0f));
    // Right is -x facing +z; a diagonal is no faster than straight.
    dv::Input side;
    side.moveX = 1.0f;
    CHECK(d.Wanted(side, 0.1)[0] < 0.0f);
    side.moveY = 1.0f;
    const Vec3 diag = d.Wanted(side, 0.1);
    CHECK(dv::Across(d.at, diag) == Approx(dv::kDroneSpeed * 0.1f));
    // RT up, LT down.
    dv::Input up;
    up.climb = 1.0f;
    CHECK(d.Wanted(up, 0.1)[1] == Approx(300.0f + dv::kDroneClimb * 0.1f));
    // The stick turns it; it looks no further up or down than its limits.
    dv::Input look;
    look.turnY = 1.0f;
    for (int i = 0; i < 200; ++i) d.Turn(look, 0.05);
    CHECK(d.pitch == Approx(dv::kDronePitchMax));
    CHECK(dv::StickAxis(5000) == 0.0f);
    CHECK(dv::StickAxis(8400) > 0.0f);                          // past the left stick's dead zone ...
    CHECK(dv::StickAxis(8400, dv::kRightStickDead) == 0.0f);    // ... inside the right stick's
    CHECK(dv::StickAxis(32767, dv::kRightStickDead) == Approx(1.0f));
    CHECK(dv::StickAxis(32767) == Approx(1.0f));
    CHECK(dv::StickAxis(-32768) == Approx(-1.0f));
    CHECK(dv::TriggerAxis(20) == 0.0f);
    CHECK(dv::TriggerAxis(255) == Approx(1.0f));
}

TEST_CASE("drone view: the drone stops at walls and slides along them, stays over a floor and inside the arena", "[drone-view]") {
    const dv::Collide yard = Yard();
    const dv::Box box{-3000.0f, -3000.0f, 3000.0f, 3000.0f};
    // Into the wall at x = 1000: it stops kDroneWallMargin short.
    dv::FlyResult r = dv::Fly({900.0f, 200.0f, 0.0f}, {1100.0f, 200.0f, 0.0f}, box, yard);
    CHECK(r.wall);
    CHECK(r.at[0] == Approx(1000.0f - dv::kDroneWallMargin));
    // Into it at a slant: it slides along it (z goes on).
    r = dv::Fly({950.0f, 200.0f, 0.0f}, {1050.0f, 200.0f, 100.0f}, box, yard);
    CHECK(r.wall);
    CHECK(r.at[0] <= 1000.0f);
    CHECK(r.at[2] == Approx(100.0f));
    // Over the wall's top (300 high) it flies on.
    r = dv::Fly({900.0f, 400.0f, 0.0f}, {1100.0f, 400.0f, 0.0f}, box, yard);
    CHECK_FALSE(r.wall);
    CHECK(r.at[0] == Approx(1100.0f));
    // The arena's bounds: kept inside them.
    r = dv::Fly({2990.0f, 200.0f, 0.0f}, {3100.0f, 200.0f, 0.0f}, box, yard);
    CHECK(r.edge);
    CHECK(r.at[0] == Approx(3000.0f));
    // No floor under where it would go: it stays.
    const dv::Box wide{-9000.0f, -9000.0f, 9000.0f, 9000.0f};
    r = dv::Fly({4990.0f, 200.0f, 0.0f}, {5100.0f, 200.0f, 0.0f}, wide, yard);
    CHECK(r.edge);
    CHECK(r.at[0] == Approx(4990.0f));
}

TEST_CASE("drone view: half a metre above the floor at the lowest, 20 m at the highest", "[drone-view]") {
    const dv::Collide yard = Yard();
    const dv::Box box{-3000.0f, -3000.0f, 3000.0f, 3000.0f};
    dv::FlyResult r = dv::Fly({0.0f, 60.0f, 0.0f}, {0.0f, 20.0f, 0.0f}, box, yard);
    CHECK(r.floorSeen);
    CHECK(r.at[1] == Approx(dv::kDroneFloorGap));
    r = dv::Fly({0.0f, 1990.0f, 0.0f}, {0.0f, 2100.0f, 0.0f}, box, yard);
    CHECK(r.at[1] == Approx(dv::kDroneCeiling));
    // A roof over it: it stops under it.
    dv::Collide roofed = yard;
    roofed.blocked = [base = yard.blocked](const Vec3& a, const Vec3& b, Vec3& hit) {
        if (a[1] < 500.0f && b[1] >= 500.0f) {
            hit = {a[0], 500.0f, a[2]};
            return true;
        }
        return base(a, b, hit);
    };
    r = dv::Fly({0.0f, 450.0f, 0.0f}, {0.0f, 520.0f, 0.0f}, box, roofed);
    CHECK(r.wall);
    CHECK(r.at[1] == Approx(500.0f - dv::kDroneWallMargin));
    // No floor under it (a camera that began over none): neither up nor down.
    const dv::Box wide{-9000.0f, -9000.0f, 9000.0f, 9000.0f};
    r = dv::Fly({6000.0f, 300.0f, 0.0f}, {6000.0f, 900.0f, 0.0f}, wide, yard);
    CHECK_FALSE(r.floorSeen);
    CHECK(r.at[1] == Approx(300.0f));
    r = dv::Fly({6000.0f, 300.0f, 0.0f}, {6000.0f, -900.0f, 0.0f}, wide, yard);
    CHECK(r.at[1] == Approx(300.0f));
    // Over 20 m (off a roof's edge, the floor lower): it sinks there a step at a time, not at once; down at its own pace faster.
    r = dv::Fly({0.0f, 3000.0f, 0.0f}, {0.0f, 3000.0f, 0.0f}, box, yard);
    CHECK(r.at[1] == Approx(3000.0f - dv::kDroneSettle));
    r = dv::Fly({0.0f, 3000.0f, 0.0f}, {0.0f, 3100.0f, 0.0f}, box, yard);
    CHECK(r.at[1] == Approx(3000.0f - dv::kDroneSettle));
    r = dv::Fly({0.0f, 3000.0f, 0.0f}, {0.0f, 2900.0f, 0.0f}, box, yard);
    CHECK(r.at[1] == Approx(2900.0f));
    r = dv::Fly({0.0f, 2010.0f, 0.0f}, {0.0f, 2010.0f, 0.0f}, box, yard);
    CHECK(r.at[1] == Approx(dv::kDroneCeiling));
}

TEST_CASE("drone view: the arena's box from its bounds, or from its points", "[drone-view]") {
    const dv::Box area = dv::BoxOfArea({-1000.0, 0.0, -2000.0}, {1000.0, 500.0, 2000.0});
    CHECK(area.minX == Approx(-1000.0f - dv::kAreaMargin));
    CHECK(area.maxZ == Approx(2000.0f + dv::kAreaMargin));
    const dv::Box pts = dv::BoxOfPoints({{100.0, 0.0, 100.0}, {900.0, 0.0, -300.0}}, {500.0f, 300.0f, 2000.0f});
    CHECK(pts.minX == Approx(100.0f - dv::kPointsMargin));
    CHECK(pts.maxX == Approx(900.0f + dv::kPointsMargin));
    CHECK(pts.maxZ == Approx(2000.0f + dv::kPointsMargin));  // where the camera was is inside
    CHECK(pts.Holds(500.0f, 2000.0f));
    const dv::Box none = dv::BoxOfPoints({}, {0.0f, 0.0f, 0.0f});
    CHECK(none.Holds(3900.0f, -3900.0f));
    CHECK_FALSE(none.Holds(4100.0f, 0.0f));
}

// Discord "Spectator Mode is on Drugs" (1585704936266661909, MrPatriot, 0.4.0, 2026-12-24): Public Assembly's arena got the
// Civilian Checkpoint's points (x 5260..12873, z 373..8120) and the camera's spot, and the drone was held at x 895 and z -627,
// the middle of the square where both players stood. Where the players are is inside the box, 10 m round them.
TEST_CASE("drone view: the box takes in where the players stand, whatever the map's points say", "[drone-view]") {
    const std::vector<std::array<double, 3>> checkpoint = {{5259.7, 0.0, 630.5}, {12831.0, 0.0, 5368.6}, {10380.4, 89.9, 372.6},
                                                           {11665.7, 52.9, 8120.0}, {12872.7, 0.0, 4788.9}};
    const Vec3 camera{1895.0f, 300.0f, -400.0f};
    const dv::Box points = dv::BoxOfPoints(checkpoint, camera);
    CHECK_FALSE(points.Holds(765.0f, -682.0f));  // the old box: the players' own spot outside it
    const std::vector<Vec3> players = {{765.0f, 43.0f, -682.0f}, {700.0f, 43.0f, -980.0f}};
    const dv::Box box = dv::TakingIn(points, players, dv::kPointsMargin);
    CHECK(box.Holds(765.0f, -682.0f));
    CHECK(box.minX == Approx(700.0f - dv::kPointsMargin));
    CHECK(box.minZ == Approx(-980.0f - dv::kPointsMargin));
    CHECK(box.maxX == Approx(points.maxX));  // the far side as the points had it
    // The drone flies on across the square there (the old box held it at x 895).
    const dv::FlyResult r = dv::Fly({1262.0f, 200.0f, -535.0f}, {800.0f, 200.0f, -725.0f}, box, Yard());
    CHECK_FALSE(r.edge);
    CHECK(r.at[0] == Approx(800.0f));
    const dv::FlyResult old = dv::Fly({1262.0f, 200.0f, -535.0f}, {800.0f, 200.0f, -725.0f}, points, Yard());
    CHECK(old.edge);
    CHECK(old.bounds);
    // A player not read (not finite) changes nothing; a bounds map's box takes in the camera with no margin.
    const dv::Box same = dv::TakingIn(points, {{std::nanf(""), 0.0f, 0.0f}}, dv::kPointsMargin);
    CHECK(same.minX == Approx(points.minX));
    CHECK(same.minZ == Approx(points.minZ));
    dv::Box area = dv::BoxOfArea({-1000.0, 0.0, -1000.0}, {1000.0, 0.0, 1000.0});
    area = dv::TakingIn(area, {{2000.0f, 0.0f, 0.0f}}, 0.0f);
    CHECK(area.maxX == Approx(2000.0f));
}

TEST_CASE("drone view: what held the drone, the box or no floor, and where it met a wall", "[drone-view]") {
    const dv::Collide yard = Yard();
    const dv::Box box{-3000.0f, -3000.0f, 3000.0f, 3000.0f};
    dv::FlyResult r = dv::Fly({2990.0f, 200.0f, 0.0f}, {3100.0f, 200.0f, 0.0f}, box, yard);
    CHECK(r.edge);
    CHECK(r.bounds);
    const dv::Box wide{-9000.0f, -9000.0f, 9000.0f, 9000.0f};
    r = dv::Fly({4990.0f, 200.0f, 0.0f}, {5100.0f, 200.0f, 0.0f}, wide, yard);
    CHECK(r.edge);
    CHECK_FALSE(r.bounds);  // no floor there, the box is wide
    r = dv::Fly({950.0f, 200.0f, 0.0f}, {1050.0f, 200.0f, 100.0f}, box, yard);
    CHECK(r.wall);
    CHECK(r.hit[0] == Approx(1000.0f));  // the wall at x 1000, met on the way to (1050, 100)
    CHECK(r.hit[2] == Approx(50.0f));
    r = dv::Fly({0.0f, 200.0f, 0.0f}, {100.0f, 200.0f, 0.0f}, box, yard);
    CHECK_FALSE(r.wall);
    CHECK_FALSE(r.edge);
}

// The second read's (2026-12-24): an awning just over the drone is no floor (it could neither climb nor sink under one), and a
// ledge over a drop deeper than 20 m is an edge (it would sink below the ledge and never climb back over it).
TEST_CASE("drone view: the floor under it is the higher mesh's, never a roof just over it; no ledge over a drop past 20 m", "[drone-view]") {
    CHECK(dv::FloorOf(0.0f, 120.0f, 200.0f).value_or(-1.0f) == Approx(120.0f));  // a car's roof (only the seen mesh has its top)
    CHECK(dv::FloorOf(0.0f, 210.0f, 200.0f).value_or(-1.0f) == Approx(0.0f));    // an awning 10 cm over it: the ground
    CHECK_FALSE(dv::FloorOf(std::nullopt, 210.0f, 200.0f).has_value());
    CHECK(dv::FloorOf(30.0f, std::nullopt, 200.0f).value_or(-1.0f) == Approx(30.0f));
    CHECK_FALSE(dv::FloorOf(std::nullopt, std::nullopt, 200.0f).has_value());

    // A ledge at x 1000: the floor at 0 before it, `drop` below after it.
    const auto ledge = [](float drop) {
        dv::Collide c;
        c.blocked = [](const Vec3&, const Vec3&, Vec3&) { return false; };
        c.floor = [drop](float x, float y, float z, float& floorY) {
            (void)y;
            (void)z;
            floorY = x < 1000.0f ? 0.0f : -drop;
            return true;
        };
        return c;
    };
    const dv::Box box{-9000.0f, -9000.0f, 9000.0f, 9000.0f};
    dv::FlyResult r = dv::Fly({990.0f, 100.0f, 0.0f}, {1010.0f, 100.0f, 0.0f}, box, ledge(2500.0f));
    CHECK(r.edge);
    CHECK_FALSE(r.bounds);
    CHECK(r.at[0] == Approx(990.0f));
    // 15 m down: over it, and back over the ledge from there.
    r = dv::Fly({990.0f, 100.0f, 0.0f}, {1010.0f, 100.0f, 0.0f}, box, ledge(1500.0f));
    CHECK_FALSE(r.edge);
    CHECK(r.at[0] == Approx(1010.0f));
    r = dv::Fly(r.at, {990.0f, 100.0f, 0.0f}, box, ledge(1500.0f));
    CHECK(r.at[0] == Approx(990.0f));
}

// The mouse: an inch of a gaming mouse (some 1000 counts) turns the view 50 to 120 degrees, not 258 as it did (0.0045 a
// count: the view spun at a touch, the same report).
TEST_CASE("drone view: the mouse turns the camera at a gaming mouse's pace", "[drone-view]") {
    dv::Drone d;
    d.Start({0.0f, 200.0f, 0.0f}, {0.0f, 200.0f, 500.0f});
    dv::Input in;
    in.mouseX = 100.0f;  // a tenth of an inch at 1000 counts an inch
    d.Turn(in, 1.0 / 60.0);
    const float degrees = std::fabs(dv::Wrap(d.yaw)) * 180.0f / dv::kPi;
    CHECK(degrees > 5.0f);
    CHECK(degrees < 12.0f);
    dv::Chase c;
    c.Step(0.0f, dv::Input{}, 1.0 / 60.0, 0.0);
    c.Step(0.0f, in, 1.0 / 60.0, 0.1);
    CHECK(std::fabs(c.yawOffset) * 180.0f / dv::kPi == Approx(degrees));
}

// The picture stays level (2026-12-25, Discord "Spectator Camera Has Withdrawals now", MrPatriot: "it tilts weirdly, rotating
// one way and the other depending on positioning"). The view was built with the up the game's camera kept, square to that
// camera's own view: kept for the drone's or the chase camera's, it turned the picture about its middle by up to as much as the
// game's camera looked down, one way or the other as the two directions parted. The scene camera now writes the up of its own
// view (rm::screenfx::LevelUp, areacams::SetSceneCamera).
TEST_CASE("drone view: the picture stays level whichever way the camera looks", "[drone-view]") {
    namespace fx = rm::screenfx;
    // The game's own cameras keep the up square to their view, as their arcs: lines logged it (2026-12-23, 2026-12-18).
    const float flatEye[3] = {8089.0f, 277.0f, -7231.0f}, flatTarget[3] = {7920.0f, 256.0f, -6951.0f};
    float up[3] = {};
    REQUIRE(fx::LevelUp(flatEye, flatTarget, up));
    CHECK(up[0] == Approx(-0.03f).margin(0.01f));
    CHECK(up[1] == Approx(1.00f).margin(0.01f));
    CHECK(up[2] == Approx(0.05f).margin(0.01f));
    const float eye[3] = {-948.0f, 288.0f, -3060.0f}, gameTarget[3] = {-872.0f, 228.0f, -2921.0f};  // 21 degrees down
    REQUIRE(fx::LevelUp(eye, gameTarget, up));
    CHECK(up[0] == Approx(0.17f).margin(0.01f));
    CHECK(up[1] == Approx(0.93f).margin(0.01f));
    CHECK(up[2] == Approx(0.31f).margin(0.01f));
    const float gameUp[3] = {0.17f, 0.93f, 0.31f};
    CHECK(fx::RollDegrees(eye, gameTarget, gameUp) == Approx(0.0f).margin(1.0f));  // level for its own view
    const float gameYaw = std::atan2(76.0f, 139.0f);
    const auto lookAt = [&](float yaw, float pitch, float out[3]) {
        const Vec3 a = dv::Ahead(yaw, pitch);
        for (std::size_t k = 0; k < 3; ++k) out[k] = eye[k] + 500.0f * a[k];
    };
    // That up kept for a camera looking level a quarter turn to the left or the right of it tilts the picture 21 degrees, one way
    // and the other: what the drone and the chase camera did.
    float left[3], right[3];
    lookAt(gameYaw + dv::kPi / 2.0f, 0.0f, left);
    lookAt(gameYaw - dv::kPi / 2.0f, 0.0f, right);
    const float rollLeft = fx::RollDegrees(eye, left, gameUp), rollRight = fx::RollDegrees(eye, right, gameUp);
    CHECK(std::fabs(rollLeft) == Approx(20.7f).margin(1.5f));
    CHECK(std::fabs(rollRight) == Approx(20.7f).margin(1.5f));
    CHECK(rollLeft * rollRight < 0.0f);
    // Each view's own up keeps every way the drone can look level: square to the view (as the game keeps its own), and the
    // picture the one the world's straight up gives, its side with no height.
    for (int turn = 0; turn < 12; ++turn) {
        for (const float pitch : {dv::kDronePitchMin, -0.5f, 0.0f, 0.5f, dv::kDronePitchMax}) {
            float target[3], mine[3];
            lookAt(static_cast<float>(turn) * dv::kPi / 6.0f, pitch, target);
            REQUIRE(fx::LevelUp(eye, target, mine));
            const Vec3 ahead = dv::Ahead(static_cast<float>(turn) * dv::kPi / 6.0f, pitch);
            CHECK(mine[0] * ahead[0] + mine[1] * ahead[1] + mine[2] * ahead[2] == Approx(0.0f).margin(1.0e-5f));
            CHECK(std::sqrt(mine[0] * mine[0] + mine[1] * mine[1] + mine[2] * mine[2]) == Approx(1.0f).margin(1.0e-5f));
            CHECK(mine[1] > 0.0f);
            const fx::Mat4 view = fx::LookAtRH(eye, target, mine);
            CHECK(view[4] == Approx(0.0f).margin(1.0e-5f));  // the side axis's height
            const float straight[3] = {0.0f, 1.0f, 0.0f};
            const fx::Mat4 level = fx::LookAtRH(eye, target, straight);
            for (std::size_t i = 0; i < 16; ++i) CHECK(view[i] == Approx(level[i]).margin(1.0e-3f));
        }
    }
    // Straight down has no level: (0, 1, 0), and nothing to measure.
    const float below[3] = {eye[0], eye[1] - 500.0f, eye[2]};
    CHECK_FALSE(fx::LevelUp(eye, below, up));
    CHECK(up[1] == 1.0f);
    CHECK(fx::RollDegrees(eye, below, gameUp) == 0.0f);
    CHECK_FALSE(fx::LevelUp(eye, eye, up));
}

TEST_CASE("drone view: a ping takes the enemy nearest the screen's middle that the camera sees", "[drone-view]") {
    const Vec3 eye{0.0f, 200.0f, 0.0f}, dir{0.0f, 0.0f, 1.0f};
    const std::vector<Vec3> enemies = {
        {300.0f, 200.0f, 1000.0f},   // 17 degrees off: outside the cone
        {40.0f, 200.0f, 2000.0f},    // 1 degree off
        {-10.0f, 200.0f, 1500.0f},   // nearer the middle still
        {0.0f, 200.0f, -500.0f},     // behind
        {0.0f, 200.0f, 7000.0f},     // too far
    };
    CHECK(dv::PickEnemy(eye, dir, enemies, nullptr) == 2);
    // The nearest to the middle behind a wall: the next one.
    CHECK(dv::PickEnemy(eye, dir, enemies, [](int i) { return i != 2; }) == 1);
    CHECK(dv::PickEnemy(eye, dir, enemies, [](int) { return false; }) == -1);
    // Close by, the cone is at least 80 cm across.
    CHECK(dv::PickEnemy(eye, dir, {{70.0f, 200.0f, 200.0f}}, nullptr) == 0);
    // The partner's PC: the enemy within 2 m of where the ping was.
    CHECK(dv::Snap({0.0f, 0.0f, 0.0f}, {{500.0f, 0.0f, 0.0f}, {150.0f, 0.0f, 0.0f}, {120.0f, 0.0f, 50.0f}}) == 2);
    CHECK(dv::Snap({0.0f, 0.0f, 0.0f}, {{500.0f, 0.0f, 0.0f}}) == -1);
}

TEST_CASE("drone view: the corner's hints, the pad's or the keyboard's, for the camera that is on", "[drone-view]") {
    CHECK(dv::Hints(Mode::Off, true, {}).empty());
    const auto chase = dv::Hints(Mode::Chase, true, {});
    REQUIRE(chase.size() == 3);
    CHECK(chase[0].button == "Y");
    CHECK(chase[0].label == "DRONE");
    CHECK(chase[1].button == "A");
    const auto drone = dv::Hints(Mode::Drone, true, {});
    CHECK(drone[0].label == "PARTNER");
    CHECK(drone.size() == 7);
    dv::KeyNames k;
    k.switchKey = "G";
    k.ping = "MOUSE 4";
    const auto keys = dv::Hints(Mode::Chase, false, k);
    CHECK(keys[0].button == "G");
    CHECK(keys[1].button == "MOUSE 4");
    CHECK(keys[2].button == "MOUSE");
    CHECK(dv::Hints(Mode::Drone, false, k)[2].button == "WASD");
    // The partner's player not on this PC: the drone has no PARTNER to switch to.
    const auto alone = dv::Hints(Mode::Drone, true, {}, false);
    CHECK(alone.size() == 6);
    CHECK(alone[0].label == "PING");
}

TEST_CASE("drone view: the ping goes across as it was sent, to the arena's other PC only", "[drone-view]") {
    dv::Ping host{21, 3, true, dv::PingKind::Enemy, {1200.5f, -30.0f, 845.25f}};
    dv::Ping guest{21, 8, false, dv::PingKind::Spot, {-400.0f, 10.0f, 77.0f}};
    for (const auto& [from, to, sent] : {std::tuple{kHost, kGuest, host}, std::tuple{kGuest, kHost, guest}}) {
        dv::Packet p{};
        REQUIRE(dv::Encode(from, sent, p));
        CHECK(p[2] == dv::kProtocol);
        CHECK(p[4] == 'R');
        CHECK(p[6] == 'D');
        dv::Ping got;
        REQUIRE(dv::Decode(to, p, got));
        CHECK(got == sent);
        dv::Ping mine;
        CHECK_FALSE(dv::Decode(from, p, mine));
        // A byte changed anywhere it must be 0, or another arena's binding: refused.
        dv::Packet bent = p;
        bent[38] = 1;
        CHECK_FALSE(dv::Decode(to, bent, mine));
        dv::Binding other = to;
        other.epoch = 22;
        CHECK_FALSE(dv::Decode(other, p, mine));
    }
    // Nothing to say, or a position that is no number: not sent.
    dv::Packet p{};
    dv::Ping bad = host;
    bad.kind = dv::PingKind::None;
    CHECK_FALSE(dv::Encode(kHost, bad, p));
    bad = host;
    bad.at[1] = std::nanf("");
    CHECK_FALSE(dv::Encode(kHost, bad, p));
    bad = host;
    bad.epoch = 99;  // not this arena's
    CHECK_FALSE(dv::Encode(kHost, bad, p));
    CHECK(dv::kPacketSize == 52);
}

TEST_CASE("drone view: the partner keeps the newest ping of the arena", "[drone-view]") {
    dv::Inbox in;
    dv::Ping a{21, 3, false, dv::PingKind::Spot, {1.0f, 2.0f, 3.0f}};
    CHECK(in.Accept(a));
    CHECK_FALSE(in.Accept(a));  // the same again (it is sent again for a second)
    dv::Ping older = a;
    older.sequence = 2;
    CHECK_FALSE(in.Accept(older));
    dv::Ping newer = a;
    newer.sequence = 4;
    newer.kind = dv::PingKind::Enemy;
    CHECK(in.Accept(newer));
    CHECK(in.latest == newer);
    // The next arena starts again.
    dv::Ping next{22, 1, false, dv::PingKind::Spot, {0.0f, 0.0f, 0.0f}};
    CHECK(in.Accept(next));
    CHECK(in.epoch == 22);
    CHECK(in.sequence == 1);
}

TEST_CASE("the host relays P3's Ping to P4 independently of its own sequence", "[drone-view][online]") {
    const dv::Binding hostForP3{4, 7, 345, 777, 21}, p3{7, 4, 777, 345, 21};
    dv::Ping sent{21, 1, false, dv::PingKind::Enemy, {100, 50, 25}}, relay, received;
    dv::Packet packet{};
    REQUIRE(dv::Encode(p3, sent, packet));
    REQUIRE(dv::Decode(hostForP3, packet, relay));
    relay.relayedSeat = 2;
    CHECK_FALSE(dv::Encode(p3, relay, packet));
    relay.fromHost = true;
    REQUIRE(dv::Encode(kHost, relay, packet));
    REQUIRE(dv::Decode(kGuest, packet, received));
    CHECK(received == relay);
    std::array<dv::Inbox, 4> incoming{};
    REQUIRE(incoming[received.relayedSeat].Accept(received));
    CHECK_FALSE(incoming[received.relayedSeat].Accept(received));
    sent.fromHost = true;
    REQUIRE(dv::Encode(kHost, sent, packet));
    REQUIRE(dv::Decode(kGuest, packet, received));
    CHECK(incoming[received.relayedSeat].Accept(received));
    CHECK(incoming[2].latest == relay);
    CHECK(incoming[0].latest == sent);
}

TEST_CASE("P2 and P3 ping different enemies on one tick and their marks expire separately", "[drone-view][online]") {
    dv::TeamMarks display;
    display.Begin(21);
    for (const int seat : {1, 2}) {
        dv::Ping sent{21, 1, true, dv::PingKind::Enemy, {100.0f * seat, 10, 5}, static_cast<std::uint8_t>(seat)};
        dv::Packet packet{};
        REQUIRE(dv::Encode(kHost, sent, packet));
        dv::Ping received;
        REQUIRE(dv::Decode(kGuest, packet, received));
        REQUIRE(display.Hear(received.relayedSeat, received, 10.0));
        CHECK_FALSE(display.Hear(received.relayedSeat, received, 11.0));
    }
    CHECK(display.marks[1].at[0] == 100.0f);
    CHECK(display.marks[2].at[0] == 200.0f);
    CHECK(display.Visible(21, 14.9));
    CHECK(display.Hear(2, {21, 2, true, dv::PingKind::Spot, {300, 10, 5}, 2}, 14.0));
    CHECK_FALSE(dv::PingShown(display.marks[1].since, 15.0));
    CHECK(dv::PingShown(display.marks[2].since, 15.0));
    display.Begin(22);
    CHECK_FALSE(display.Visible(22, 15.0));
}
