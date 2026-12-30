// Drone flight modes and a drone you can see (desk drone-flight-modes-and-a-drone-you-can-s; adapters/re5/src/drone_flight.h):
// LEVEL, ANGLE and ACRO, the pads' two layouts and the keyboard's throttle, the throttle at 0 at every start, ANGLE holding its
// height and ACRO falling, crashes and their 2 s, the flip and the brake, the FPV camera, the stats, the bump's pick, the hints
// and the drone's message to the partner's PC with its smoothing and its sound's reach.
#include <cmath>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/drone_flight.h"
#include "../adapters/re5/src/online_match_roster.h"
#include "../adapters/re5/src/drone_sound.h"

namespace df = rmre5::dronefly;
namespace dv = rmre5::droneview;
using Catch::Approx;
using df::Flight;
using df::PadLayout;
using df::Vec3;

namespace {

const dv::Binding kHost{4, 9, 345, 678, 21}, kGuest{9, 4, 678, 345, 21};

// A flat floor at y 0 inside x -5000..5000, and a wall across x = 1000 from z -500 to 500, up to 300 high.
dv::Collide Yard() {
    dv::Collide c;
    c.blocked = [](const Vec3& a, const Vec3& b, Vec3& hit) {
        if ((a[0] - 1000.0f) * (b[0] - 1000.0f) < 0.0f) {
            const float t = (1000.0f - a[0]) / (b[0] - a[0]);
            const float z = a[2] + (b[2] - a[2]) * t, y = a[1] + (b[1] - a[1]) * t;
            if (z >= -500.0f && z <= 500.0f && y <= 300.0f) {
                hit = {1000.0f, y, z};
                return true;
            }
        }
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
const dv::Box kOpen{};

// Flies `seconds` at 60 ticks a second from `t0`; the last tick's result.
df::StepResult Fly(df::Fpv& s, Flight f, const df::Sticks& in, double seconds, double& now) {
    df::StepResult r;
    const int ticks = static_cast<int>(std::lround(seconds * 60.0));
    for (int i = 0; i < ticks; ++i) {
        now += 1.0 / 60.0;
        const df::StepResult one = df::Step(s, f, in, 1.0 / 60.0, now, kOpen, Yard());
        if (one.crashed) r.crashed = true;
        if (one.landed) r.landed = true;
        if (one.wall) r.wall = true;
        r.impact = std::max(r.impact, one.impact);
    }
    return r;
}

df::Sticks Throttle(float t) {
    df::Sticks in;
    in.throttle = t;
    return in;
}

bool Near(const Vec3& a, const Vec3& b, float eps = 1.0e-3f) { return dv::Length(dv::Sub(a, b)) < eps; }

}  // namespace

TEST_CASE("drone flight: the modes' names, keys and their round with D-pad up and down", "[drone-flight]") {
    CHECK(std::string(df::FlightName(Flight::Level)) == "LEVEL");
    CHECK(std::string(df::FlightName(Flight::Angle)) == "ANGLE");
    CHECK(std::string(df::FlightName(Flight::Acro)) == "ACRO");
    CHECK(df::FlightFromKey("acro") == Flight::Acro);
    CHECK(df::FlightFromKey("sport", Flight::Angle) == Flight::Angle);
    CHECK(df::NextFlight(Flight::Level) == Flight::Angle);
    CHECK(df::NextFlight(Flight::Acro) == Flight::Level);
    CHECK(df::NextFlight(Flight::Level, -1) == Flight::Acro);
    CHECK(df::LayoutFromKey("radio") == PadLayout::Radio);
    CHECK(df::LayoutFromKey("mode2") == PadLayout::Trigger);
    CHECK(std::string(df::LayoutName(PadLayout::Radio)) == "RADIO");
}

TEST_CASE("drone flight: the turns agree with the drone view's yaw, and come back from the body", "[drone-flight]") {
    for (const float yaw : {0.0f, 0.7f, -2.1f, 3.0f}) {
        const df::Quat q = df::Level(yaw);
        CHECK(Near(df::Rotate(q, df::kAhead), dv::Ahead(yaw, 0.0f)));
        CHECK(Near(df::Rotate(q, df::kRight), dv::RightOf(yaw)));
        CHECK(df::YawOf(q) == Approx(dv::Wrap(yaw)).margin(1e-4));
    }
    // Nose up 0.3: its nose over the horizon; right side down 0.4: its right under it.
    const df::Quat q = df::FromAngles(1.0f, 0.3f, 0.4f);
    CHECK(df::NoseUp(q) == Approx(0.3f).margin(1e-4));
    CHECK(df::Rotate(q, df::kRight)[1] < -0.3f);
    CHECK(df::YawOf(q) == Approx(1.0f).margin(1e-4));
    // Straight down: the way its top faces.
    CHECK(df::YawOf(df::FromAngles(0.5f, -df::kPi / 2.0f, 0.0f)) == Approx(0.5f).margin(1e-3));
}

TEST_CASE("drone flight: TRIGGER and RADIO lay the pad out as asked", "[drone-flight]") {
    df::Pad p;
    p.lx = 0.2f;
    p.ly = 0.6f;
    p.rx = -0.5f;
    p.ry = 0.3f;
    p.rt = 0.8f;
    p.lt = 0.1f;
    // TRIGGER: RT the throttle, LS tilts, RS across turns, LT brakes.
    const df::Sticks t = df::FromPad(p, PadLayout::Trigger, Flight::Acro);
    CHECK(t.throttle == 0.8f);
    CHECK(t.pitch == 0.6f);
    CHECK(t.roll == 0.2f);
    CHECK(t.yaw == -0.5f);
    CHECK(t.down == 0.1f);
    // RADIO: the left stick's upper half the throttle, its sides turn; the right stick tilts.
    const df::Sticks r = df::FromPad(p, PadLayout::Radio, Flight::Acro);
    CHECK(r.throttle == 0.6f);
    CHECK(r.yaw == 0.2f);
    CHECK(r.roll == -0.5f);
    CHECK(r.pitch == 0.3f);
    // The stick under the middle: nothing in ACRO ("down: nothing"), down in ANGLE.
    p.ly = -0.7f;
    p.lt = 0.0f;
    CHECK(df::FromPad(p, PadLayout::Radio, Flight::Acro).throttle == 0.0f);
    CHECK(df::FromPad(p, PadLayout::Radio, Flight::Acro).down == 0.0f);
    CHECK(df::FromPad(p, PadLayout::Radio, Flight::Angle).down == Approx(0.7f));
    // At rest the throttle reads 0 in both.
    CHECK(df::FromPad(df::Pad{}, PadLayout::Trigger, Flight::Acro).throttle == 0.0f);
    CHECK(df::FromPad(df::Pad{}, PadLayout::Radio, Flight::Acro).throttle == 0.0f);
}

TEST_CASE("drone flight: Space's throttle climbs to full in 0.6 s and drops back to 0 when let go", "[drone-flight]") {
    df::KeyThrottle k;
    for (int i = 0; i < 18; ++i) k.Step(true, 1.0 / 60.0);
    CHECK(k.value == Approx(0.5f).margin(0.02));
    for (int i = 0; i < 30; ++i) k.Step(true, 1.0 / 60.0);
    CHECK(k.value == 1.0f);
    for (int i = 0; i < 16; ++i) k.Step(false, 1.0 / 60.0);
    CHECK(k.value == 0.0f);
    // ANGLE's mouse leans it and lets it come back level.
    df::MouseStick m;
    m.Step(0.0f, -100.0f, 1.0 / 60.0);  // pushed away: forward
    CHECK(m.y > 0.5f);
    for (int i = 0; i < 120; ++i) m.Step(0.0f, 0.0f, 1.0 / 60.0);
    CHECK(std::fabs(m.y) < 0.02f);
}

TEST_CASE("drone flight: ACRO falls at throttle 0, a third hovers, full climbs; it waits in the air until pushed", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 1500.0f, 0.0f}, 0.0f, Flight::Acro);
    CHECK(s.phase == df::Phase::Waiting);
    // Waiting: nothing moves, whatever the time.
    Fly(s, Flight::Acro, Throttle(0.0f), 1.0, now);
    CHECK(s.at[1] == Approx(1500.0f));
    // Pushed: it lifts.
    Fly(s, Flight::Acro, Throttle(1.0f), 0.5, now);
    CHECK(s.phase == df::Phase::Flying);
    CHECK(s.at[1] > 1500.0f);
    // A third: about level flight (it slows to a near stop up and down).
    Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), 3.0, now);
    const float y = s.at[1];
    Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), 1.0, now);
    CHECK(std::fabs(s.at[1] - y) < 60.0f);
    // 0: it falls.
    Fly(s, Flight::Acro, Throttle(0.0f), 0.5, now);
    CHECK(s.v[1] < -300.0f);
}

TEST_CASE("drone flight: a throttle held as it starts counts as 0 until it is let go", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 500.0f, 0.0f}, 0.0f, Flight::Angle);
    Fly(s, Flight::Angle, Throttle(1.0f), 1.0, now);
    CHECK(s.at[1] == Approx(500.0f).margin(1.0));  // RT still held from before: it holds its height
    Fly(s, Flight::Angle, Throttle(0.0f), 0.1, now);
    Fly(s, Flight::Angle, Throttle(1.0f), 1.0, now);
    CHECK(s.at[1] > 700.0f);  // let go and pulled again: it climbs
    df::Start(s, {0.0f, 500.0f, 0.0f}, 0.0f, Flight::Acro);
    Fly(s, Flight::Acro, Throttle(1.0f), 1.0, now);
    CHECK(s.phase == df::Phase::Waiting);  // ACRO the same: it never flew off
    CHECK(s.at[1] == Approx(500.0f));
}

TEST_CASE("drone flight: ANGLE holds its height at 0, climbs with the throttle, sinks with LT, and levels when let go", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 800.0f, 0.0f}, 0.0f, Flight::Angle);
    Fly(s, Flight::Angle, Throttle(0.0f), 2.0, now);
    CHECK(s.at[1] == Approx(800.0f).margin(1.0));
    Fly(s, Flight::Angle, Throttle(1.0f), 1.0, now);
    CHECK(s.at[1] > 1100.0f);
    df::Sticks down;
    down.down = 1.0f;
    const float before = s.at[1];
    Fly(s, Flight::Angle, down, 1.0, now);
    CHECK(s.at[1] < before - 100.0f);
    CHECK(s.v[1] == Approx(-df::kAngleSink).margin(20.0));
    // The stick forward: it leans (at most 35 degrees) and flies ahead (+z at yaw 0), carrying its speed.
    df::Sticks fwd;
    fwd.pitch = 1.0f;
    Fly(s, Flight::Angle, fwd, 4.0, now);
    CHECK(df::Lean(s.q) == Approx(df::kAngleTilt).margin(0.02));
    CHECK(s.v[2] > 800.0f);
    CHECK(s.v[2] * 0.036f < 45.0f);  // about 40 km/h at most
    // Let go: level again in under a second, still moving, slowing.
    Fly(s, Flight::Angle, df::Sticks{}, 0.8, now);
    CHECK(df::Lean(s.q) < 0.02f);
    CHECK(s.v[2] > 100.0f);
    Fly(s, Flight::Angle, df::Sticks{}, 6.0, now);
    CHECK(std::fabs(s.v[2]) < 60.0f);
}

TEST_CASE("drone flight: ACRO stays where it is turned, tops out near 60 km/h, and the brake levels and slows it", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 1800.0f, -4000.0f}, 0.0f, Flight::Acro);
    Fly(s, Flight::Acro, Throttle(0.0f), 0.1, now);
    Fly(s, Flight::Acro, Throttle(0.5f), 0.2, now);
    // A short push forward tips the nose down and it stays there.
    df::Sticks tip = Throttle(0.5f);
    tip.pitch = 1.0f;
    Fly(s, Flight::Acro, tip, 0.15, now);
    const float lean = df::Lean(s.q);
    CHECK(lean > 0.4f);
    Fly(s, Flight::Acro, Throttle(0.5f), 0.5, now);
    CHECK(df::Lean(s.q) == Approx(lean).margin(0.01));
    CHECK(df::NoseUp(s.q) < -0.4f);
    // Full power, nose down: it speeds up, but no faster than about 60 km/h.
    Fly(s, Flight::Acro, Throttle(1.0f), 1.5, now);
    CHECK(dv::Length(s.v) * 0.036f < 62.0f);
    CHECK(dv::Length(s.v) * 0.036f > 30.0f);
    // The brake.
    df::Sticks brake = Throttle(0.4f);
    brake.down = 1.0f;
    const float fast = dv::Length(s.v);
    Fly(s, Flight::Acro, brake, 0.5, now);
    CHECK(df::Lean(s.q) < 0.1f);
    CHECK(dv::Length(s.v) < fast * 0.5f);
}

TEST_CASE("drone flight: B flips it all the way round toward its lean, the throttle stays the pilot's", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 1800.0f, 0.0f}, 0.0f, Flight::Acro);
    Fly(s, Flight::Acro, Throttle(0.0f), 0.1, now);
    Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), 0.2, now);
    const df::Quat before = s.q;
    df::Sticks flip = Throttle(1.0f / 3.0f);
    flip.flip = true;
    Fly(s, Flight::Acro, flip, 1.0 / 60.0, now);
    // Half way: upside down; at the end, as it was.
    Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), df::kFlipSeconds / 2.0 - 1.0 / 60.0, now);
    CHECK(df::Lean(s.q) > 2.6f);
    CHECK(s.throttle == Approx(1.0f / 3.0f));
    Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), df::kFlipSeconds / 2.0 + 0.05, now);
    CHECK(s.flipLeft == 0.0f);
    CHECK(std::fabs(df::Mul(df::Conj(before), s.q).w) > 0.999f);
}

TEST_CASE("drone flight: into a wall fast it crashes, tumbles to the floor and is up again 2 s later, the throttle at 0", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {700.0f, 150.0f, 0.0f}, 0.0f, Flight::Acro);
    s.phase = df::Phase::Flying;
    s.released = true;
    s.v = {800.0f, 0.0f, 0.0f};  // about 29 km/h at the wall at x 1000
    const df::StepResult r = Fly(s, Flight::Acro, Throttle(1.0f / 3.0f), 0.5, now);
    CHECK(r.crashed);
    CHECK(s.phase == df::Phase::Crashed);
    CHECK(s.at[0] < 1000.0f);
    Fly(s, Flight::Acro, Throttle(0.0f), 1.5, now);
    CHECK(s.at[1] == Approx(df::kRestHeight).margin(1.0));  // on the floor
    CHECK(s.phase == df::Phase::Crashed);
    REQUIRE(s.downAt > 0.0);
    CHECK(df::CrashLeft(s, now) == Approx(df::kCrashShown - (now - s.downAt)));  // 2 s from where it landed
    Fly(s, Flight::Acro, Throttle(1.0f), df::CrashLeft(s, now) - 0.05, now);
    CHECK(s.phase == df::Phase::Crashed);
    Fly(s, Flight::Acro, Throttle(1.0f), 0.1, now);  // the throttle held as it comes back: still 0
    CHECK(s.phase == df::Phase::Waiting);
    CHECK(df::Lean(s.q) < 1e-3f);
    CHECK(s.at[1] == Approx(df::kRestHeight).margin(1.0));
    Fly(s, Flight::Acro, Throttle(0.0f), 0.1, now);
    Fly(s, Flight::Acro, Throttle(0.8f), 0.5, now);
    CHECK(s.at[1] > 50.0f);  // pushed again: it lifts off from where it landed
}

TEST_CASE("drone flight: a crash high up tumbles all the way down, then its 2 s; never longer than 6 s", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 1800.0f, 0.0f}, 0.0f, Flight::Acro);  // 18 m up
    s.phase = df::Phase::Flying;
    s.released = true;
    df::Bumped(s, now);
    CHECK(df::CrashLeft(s, now) == Approx(df::kCrashShown));
    Fly(s, Flight::Acro, Throttle(0.0f), 2.1, now);
    CHECK(s.phase == df::Phase::Crashed);  // 2 s on: still in the air, not up there
    CHECK(s.at[1] > 100.0f);
    CHECK(df::CrashLeft(s, now) == Approx(df::kCrashShown));
    double landed = -1.0;
    for (int i = 0; i < 600 && landed < 0.0; ++i) {
        Fly(s, Flight::Acro, Throttle(0.0f), 1.0 / 60.0, now);
        if (s.onFloor) landed = now;
    }
    REQUIRE(landed > 0.0);
    CHECK(s.at[1] == Approx(df::kRestHeight).margin(1.0));
    Fly(s, Flight::Acro, Throttle(0.0f), df::kCrashShown - 0.1, now);
    CHECK(s.phase == df::Phase::Crashed);
    Fly(s, Flight::Acro, Throttle(0.0f), 0.2, now);
    CHECK(s.phase == df::Phase::Waiting);  // up from where it landed
    CHECK(s.at[1] == Approx(df::kRestHeight).margin(1.0));
    // No floor reached (held on a ledge it can't leave): up 6 s after the crash anyway.
    df::Fpv held;
    held.phase = df::Phase::Crashed;
    held.crashedAt = 10.0;
    CHECK(df::CrashLeft(held, 12.0) == Approx(df::kCrashShown));
    CHECK(df::CrashLeft(held, 15.5) == Approx(0.5));
    CHECK(df::CrashLeft(held, 16.5) == 0.0);
}

TEST_CASE("drone flight: off a roof's edge it sinks to 20 m over the street, not all at once; over no floor it goes no lower", "[drone-flight]") {
    // A roof 15 m high for x under 0, the street at 0 past it.
    dv::Collide c;
    c.blocked = [](const Vec3&, const Vec3&, Vec3&) { return false; };
    c.floor = [](float x, float y, float z, float& floorY) {
        (void)z;
        floorY = x < 0.0f && y >= 1500.0f ? 1500.0f : 0.0f;
        return y >= floorY;
    };
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {-100.0f, 3000.0f, 0.0f}, 0.0f, Flight::Angle);  // 15 m over the roof
    s.v = {500.0f, 0.0f, 0.0f};
    float lowest = s.at[1], biggest = 0.0f;
    for (int i = 0; i < 60; ++i) {
        now += 1.0 / 60.0;
        const float before = s.at[1];
        df::Step(s, Flight::Angle, df::Sticks{}, 1.0 / 60.0, now, kOpen, c);
        biggest = std::max(biggest, before - s.at[1]);
        lowest = std::min(lowest, s.at[1]);
    }
    CHECK(s.at[0] > 0.0f);                                      // past the edge
    CHECK(biggest < df::kCeilingSink / 60.0f + 1.0f);           // never a drop in one tick
    CHECK(lowest > 2000.0f + 1.0f);                             // still on its way down a second on
    for (int i = 0; i < 180; ++i) {
        now += 1.0 / 60.0;
        df::Step(s, Flight::Angle, df::Sticks{}, 1.0 / 60.0, now, kOpen, c);
    }
    CHECK(s.at[1] == Approx(2000.0f).margin(1.0));  // 20 m over the street
    // Nowhere a floor (it began over none): ACRO at 0 holds where it is, and a crash there is up 2 s on.
    dv::Collide none;
    none.blocked = [](const Vec3&, const Vec3&, Vec3&) { return false; };
    none.floor = [](float, float, float, float&) { return false; };
    df::Fpv a;
    df::Start(a, {0.0f, 500.0f, 0.0f}, 0.0f, Flight::Acro);
    a.phase = df::Phase::Flying;
    a.released = true;
    for (int i = 0; i < 60; ++i) {
        now += 1.0 / 60.0;
        df::Step(a, Flight::Acro, Throttle(0.0f), 1.0 / 60.0, now, kOpen, none);
    }
    CHECK(a.at[1] == Approx(500.0f));
    df::Bumped(a, now);
    for (int i = 0; i < 150; ++i) {
        now += 1.0 / 60.0;
        df::Step(a, Flight::Acro, Throttle(0.0f), 1.0 / 60.0, now, kOpen, none);
    }
    CHECK(a.phase == df::Phase::Waiting);
    CHECK(a.at[1] == Approx(500.0f).margin(1.0));
}

TEST_CASE("drone flight: a wall grazed at 20 km/h slides it along, straight or slanted; into it at 20 km/h crashes", "[drone-flight]") {
    double now = 0.0;
    const float speed = 20.0f / 0.036f, slant = 0.1745f;  // 20 km/h, 10 degrees
    {
        df::Fpv s;
        df::Start(s, {985.0f, 150.0f, -300.0f}, 0.0f, Flight::Angle);
        s.v = {speed * std::sin(slant), 0.0f, speed * std::cos(slant)};
        const df::StepResult r = Fly(s, Flight::Angle, df::Sticks{}, 0.4, now);
        CHECK_FALSE(r.crashed);
        CHECK(r.wall);
        CHECK(r.impact < df::kCrashSpeed);
        CHECK(s.at[0] < 1000.0f);
        CHECK(s.at[2] > -150.0f);  // it went on along the wall
    }
    // A wall across the slant x + z = 1000, up to 3 m, over a floor at 0.
    dv::Collide c;
    c.blocked = [](const Vec3& a, const Vec3& b, Vec3& hit) {
        const float fa = a[0] + a[2] - 1000.0f, fb = b[0] + b[2] - 1000.0f;
        if (fa < 0.0f && fb >= 0.0f) {
            const float t = fa / (fa - fb);
            const Vec3 at{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
            if (at[1] <= 300.0f) {
                hit = at;
                return true;
            }
        }
        if (b[1] < 0.0f && a[1] >= 0.0f) {
            const float t = a[1] / (a[1] - b[1]);
            hit = {a[0] + (b[0] - a[0]) * t, 0.0f, a[2] + (b[2] - a[2]) * t};
            return true;
        }
        return false;
    };
    c.floor = [](float, float y, float, float& floorY) {
        floorY = 0.0f;
        return y >= 0.0f;
    };
    const float r2 = 0.70710678f;
    const auto fly = [&](df::Fpv& s, double seconds) {
        df::StepResult all;
        for (int i = 0; i < static_cast<int>(seconds * 60.0); ++i) {
            now += 1.0 / 60.0;
            const df::StepResult one = df::Step(s, Flight::Angle, df::Sticks{}, 1.0 / 60.0, now, kOpen, c);
            all.crashed = all.crashed || one.crashed;
            all.wall = all.wall || one.wall;
            all.impact = std::max(all.impact, one.impact);
        }
        return all;
    };
    {
        df::Fpv s;
        df::Start(s, {400.0f, 150.0f, 550.0f}, 0.0f, Flight::Angle);  // 35 cm from it
        // Along it (x up, z down), 10 degrees into it.
        s.v = {speed * (std::cos(slant) * r2 + std::sin(slant) * r2), 0.0f, speed * (-std::cos(slant) * r2 + std::sin(slant) * r2)};
        const float alongBefore = s.at[0] - s.at[2];
        const df::StepResult r = fly(s, 1.0);
        CHECK_FALSE(r.crashed);
        CHECK(r.wall);
        CHECK(r.impact < df::kCrashSpeed);
        CHECK(s.at[0] + s.at[2] < 1000.0f);
        CHECK((s.at[0] - s.at[2]) - alongBefore > 400.0f);  // it slid on along the slanted wall
    }
    {
        df::Fpv s;
        df::Start(s, {400.0f, 150.0f, 550.0f}, 0.0f, Flight::Angle);
        s.v = {speed * r2, 0.0f, speed * r2};  // straight into it
        const df::StepResult r = fly(s, 0.5);
        CHECK(r.crashed);
        CHECK(r.impact == Approx(speed).epsilon(0.1));
    }
}

TEST_CASE("drone flight: slower bumps stop it or slide it along the wall, no crash", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {900.0f, 150.0f, 0.0f}, 0.0f, Flight::Angle);
    s.v = {300.0f, 0.0f, 200.0f};  // 13 km/h toward the wall, and along it
    const df::StepResult r = Fly(s, Flight::Angle, df::Sticks{}, 0.6, now);
    CHECK_FALSE(r.crashed);
    CHECK(r.wall);
    CHECK(s.at[0] < 1000.0f);
    CHECK(s.at[2] > 30.0f);  // it slid along
}

TEST_CASE("drone flight: onto the floor fast it crashes, gently it lands", "[drone-flight]") {
    double now = 0.0;
    df::Fpv s;
    df::Start(s, {0.0f, 400.0f, 0.0f}, 0.0f, Flight::Acro);
    s.phase = df::Phase::Flying;
    s.released = true;
    // 4 m with the throttle at 0: about 32 km/h onto the floor.
    CHECK(Fly(s, Flight::Acro, Throttle(0.0f), 1.5, now).crashed);
    df::Start(s, {0.0f, 100.0f, 0.0f}, 0.0f, Flight::Angle);
    df::Sticks down;
    down.down = 1.0f;  // 3.5 m a second down: under 15 km/h
    const df::StepResult r = Fly(s, Flight::Angle, down, 1.0, now);
    CHECK_FALSE(r.crashed);
    CHECK(r.landed);
    CHECK(s.at[1] == Approx(df::kRestHeight));
    CHECK(s.onFloor);
}

TEST_CASE("drone flight: the FPV camera sits in its nose, tilted up 10 or 25 degrees, and banks with it", "[drone-flight]") {
    df::Fpv s;
    df::Start(s, {0.0f, 500.0f, 0.0f}, 0.0f, Flight::Acro);
    Vec3 eye{}, target{}, up{};
    df::Camera(s, Flight::Acro, eye, target, up);
    const Vec3 d = dv::Sub(target, eye);
    CHECK(std::asin(d[1] / dv::Length(d)) == Approx(df::kUptiltAcro).margin(1e-3));
    df::Camera(s, Flight::Angle, eye, target, up);
    const Vec3 d2 = dv::Sub(target, eye);
    CHECK(std::asin(d2[1] / dv::Length(d2)) == Approx(df::kUptiltAngle).margin(1e-3));
    // Rolled right: the picture's up leans right (toward the body's right).
    s.q = df::FromAngles(0.0f, 0.0f, 0.5f);
    df::Camera(s, Flight::Angle, eye, target, up);
    CHECK(df::Dot(up, dv::RightOf(0.0f)) > 0.4f);
    // 100 degrees across on a 16:9 screen.
    CHECK(df::VerticalFov(100.0f, 16.0f / 9.0f) == Approx(67.7f).margin(0.2));
}

TEST_CASE("drone flight: the stats, the line at the clear, the bump's pick and its 10 s", "[drone-flight]") {
    df::Stats st;
    st.Moved({0.0f, 0.0f, 0.0f}, {300.0f, 0.0f, 400.0f});
    st.Moved({0.0f, 0.0f, 0.0f}, {10000.0f, 0.0f, 0.0f});  // a jump: no flight
    st.Speed(1611.0f);
    st.crashes = 3;
    CHECK(st.metres == Approx(5.0f));
    CHECK(df::StatsLine(st) == "DRONE: 5 M FLOWN   TOP 58 KM/H   3 CRASHES");
    CHECK(df::StatsLine(df::Stats{412.0f, 12.0f, 1}) == "DRONE: 412 M FLOWN   TOP 12 KM/H   1 CRASH");
    CHECK(df::StatsLine(df::Stats{2.0f, 9.0f, 0}).find("NO CRASHES") != std::string::npos);
    CHECK_FALSE(df::Stats{}.Any());
    const std::vector<Vec3> feet{{0.0f, 0.0f, 0.0f}, {300.0f, 0.0f, 0.0f}, {40.0f, 0.0f, 0.0f}};
    CHECK(df::BumpTarget({30.0f, 120.0f, 0.0f}, feet) == 2);
    CHECK(df::BumpTarget({30.0f, 250.0f, 0.0f}, feet) == -1);  // over their heads
    CHECK(df::BumpTarget({150.0f, 120.0f, 0.0f}, feet) == -1);
    CHECK_FALSE(df::BumpReady(5.0, 14.0));
    CHECK(df::BumpReady(5.0, 15.0));
    st.blasts = 1;
    CHECK(df::StatsLine(st) == "DRONE: 5 M FLOWN   TOP 58 KM/H   3 CRASHES   1 BLAST");
    st.blasts = 2;
    CHECK(df::StatsLine(st) == "DRONE: 5 M FLOWN   TOP 58 KM/H   3 CRASHES   2 BLASTS");
    CHECK(df::Stats{0.0f, 0.0f, 0, 1}.Any());
}

TEST_CASE("drone flight: the blast is charged at the start and every 30 s after, only in ANGLE and ACRO, 4 m round", "[drone-flight]") {
    const double never = -100.0;  // the arena's start: no blast yet
    CHECK(df::BlastReady(Flight::Angle, never, 0.0));
    CHECK(df::BlastReady(Flight::Acro, never, 0.0));
    CHECK_FALSE(df::BlastReady(Flight::Level, never, 0.0));  // "only when you are using the angle or acro"
    CHECK_FALSE(df::BlastReady(Flight::Acro, 10.0, 39.9));
    CHECK(df::BlastReady(Flight::Acro, 10.0, 40.0));         // "once every 30 seconds"
    CHECK(df::BlastLeft(10.0, 17.0) == Approx(23.0));
    CHECK(df::BlastLeft(10.0, 45.0) == 0.0);
    // More players, a longer charge (2026-12-29): 45 s with three, 60 s with four, a pair's 30.
    CHECK(df::BlastEvery(1) == 30.0);
    CHECK(df::BlastEvery(2) == 30.0);
    CHECK(df::BlastEvery(3) == 45.0);
    CHECK(df::BlastEvery(4) == 60.0);
    CHECK_FALSE(df::BlastReady(Flight::Acro, 10.0, 40.0, 3));
    CHECK(df::BlastReady(Flight::Acro, 10.0, 55.0, 3));
    CHECK_FALSE(df::BlastReady(Flight::Acro, 10.0, 69.9, 4));
    CHECK(df::BlastReady(Flight::Acro, 10.0, 70.0, 4));
    CHECK(df::BlastLeft(10.0, 17.0, 4) == Approx(53.0));
    // Its reach: 4 m from the impact to each enemy's middle (90 cm over its feet).
    const std::vector<Vec3> feet{{0.0f, 0.0f, 0.0f}, {380.0f, 90.0f, 0.0f}, {0.0f, 0.0f, 420.0f}, {NAN, 0.0f, 0.0f}, {-200.0f, -300.0f, 0.0f}};
    const std::vector<int> reach = df::BlastTargets({0.0f, 90.0f, 0.0f}, feet);
    CHECK(reach == std::vector<int>{0, 1, 4});  // 3.9 m: in; 4.2 m and the one with no place: not; 3 m below, 2 m aside: in
    CHECK(df::BlastTargets({0.0f, 90.0f, 0.0f}, {{-200.0f, -300.0f, 0.0f}}) == std::vector<int>{0});
    // A crash with no enemy in reach keeps the charge (wall crashes don't waste it); charged, one in reach: it blows up.
    CHECK_FALSE(df::BlastsAt(Flight::Acro, never, 0.0, {2000.0f, 90.0f, 0.0f}, feet));
    CHECK(df::BlastsAt(Flight::Acro, never, 0.0, {50.0f, 50.0f, 0.0f}, feet));
    CHECK_FALSE(df::BlastsAt(Flight::Acro, 0.0, 29.0, {50.0f, 50.0f, 0.0f}, feet));
    CHECK_FALSE(df::BlastsAt(Flight::Level, never, 0.0, {50.0f, 50.0f, 0.0f}, feet));
    CHECK_FALSE(df::BlastsAt(Flight::Angle, never, 0.0, {50.0f, 50.0f, 0.0f}, {}));
    // It kills a normal Majini (1000 health) outright.
    CHECK(df::kBlastDamage >= 1000);
}

TEST_CASE("drone flight: into an enemy charged it blows up (a boss too), else the bump (never a boss), each on its own clock", "[drone-flight]") {
    const std::vector<Vec3> feet{{0.0f, 0.0f, 0.0f}, {1000.0f, 0.0f, 0.0f}};
    const std::vector<char> bossFirst{1, 0}, none{0, 0};
    const Vec3 atFirst{20.0f, 120.0f, 0.0f}, atSecond{1020.0f, 120.0f, 0.0f}, nowhere{500.0f, 120.0f, 0.0f};
    // Contact and wall/floor impacts must agree with the charge shown on the HUD.
    for (int players : {2, 3, 4}) {
        const double ready = 10.0 + 15.0 * players;
        for (const auto flight : {Flight::Angle, Flight::Acro}) {
            for (double now : {40.0, ready - 0.1, ready}) {
                const bool charged = now >= ready;
                CHECK((df::BlastLeft(10.0, now, players) == 0) == charged);
                CHECK(df::BlastsAt(flight, 10.0, now, atFirst, feet, players) == charged);
                const auto hit = df::PickContact(flight, 10.0, -100.0, now, atFirst, feet, bossFirst, true, players);
                CHECK(hit.kind == (charged ? df::Contact::Blast : df::Contact::None));
                const auto ordinary = df::PickContact(flight, 10.0, -100.0, now, atSecond, feet, bossFirst, true, players);
                CHECK(ordinary.kind == (charged ? df::Contact::Blast : df::Contact::Bump));
            }
        }
    }
    // Charged: the blast, on a boss as on anyone.
    df::ContactPick p = df::PickContact(Flight::Acro, -100.0, -100.0, 0.0, atFirst, feet, bossFirst, true);
    CHECK(p.kind == df::Contact::Blast);
    CHECK(p.target == 0);
    // Not charged (or LEVEL, or the guest's BOMB OFF): the bump, and not on the boss.
    p = df::PickContact(Flight::Acro, 0.0, -100.0, 10.0, atSecond, feet, bossFirst, true);
    CHECK(p.kind == df::Contact::Bump);
    CHECK(p.target == 1);
    CHECK(df::PickContact(Flight::Acro, 0.0, -100.0, 10.0, atFirst, feet, bossFirst, true).kind == df::Contact::None);
    CHECK(df::PickContact(Flight::Angle, -100.0, -100.0, 0.0, atFirst, feet, bossFirst, false).kind == df::Contact::None);
    p = df::PickContact(Flight::Angle, -100.0, -100.0, 0.0, atFirst, feet, none, false);
    CHECK(p.kind == df::Contact::Bump);
    CHECK(p.target == 0);
    // The bump's 10 s; nobody there: nothing.
    CHECK(df::PickContact(Flight::Acro, 0.0, 5.0, 10.0, atSecond, feet, none, true).kind == df::Contact::None);
    CHECK(df::PickContact(Flight::Acro, -100.0, -100.0, 0.0, nowhere, feet, none, true).kind == df::Contact::None);
}

TEST_CASE("drone flight: the partner's PC shows a blast heard within 3 s, not one held back longer", "[drone-flight]") {
    CHECK(df::BlastTenths(-100.0, 0.0) == 255);   // none yet
    CHECK(df::BlastTenths(10.0, 10.04) == 0);
    CHECK(df::BlastTenths(10.0, 12.5) == 25);
    CHECK(df::BlastTenths(10.0, 600.0) == 255);
    CHECK(df::BlastFresh(df::BlastTenths(10.0, 12.9)));
    CHECK_FALSE(df::BlastFresh(df::BlastTenths(10.0, 13.2)));
    CHECK_FALSE(df::BlastFresh(255));
}

TEST_CASE("drone flight: the buttons the strip shows for each mode and layout", "[drone-flight]") {
    df::KeyNames k;
    const auto labels = [](const std::vector<dv::Hint>& h) {
        std::string s;
        for (const auto& x : h) s += x.button + ":" + x.label + " ";
        return s;
    };
    const std::string acro = labels(df::Hints(Flight::Acro, true, PadLayout::Trigger, k));
    CHECK(acro.find("RT:THROTTLE") != std::string::npos);
    CHECK(acro.find("LT:BRAKE") != std::string::npos);
    CHECK(acro.find("B:FLIP") != std::string::npos);
    CHECK(acro.find("D-PAD:MODE") != std::string::npos);
    CHECK(acro.find("X:HORN") != std::string::npos);
    const std::string angle = labels(df::Hints(Flight::Angle, true, PadLayout::Radio, k));
    CHECK(angle.find("RS:TILT") != std::string::npos);
    CHECK(angle.find("LT:DOWN") != std::string::npos);
    CHECK(angle.find("FLIP") == std::string::npos);
    const std::string keys = labels(df::Hints(Flight::Acro, false, PadLayout::Trigger, k));
    CHECK(keys.find("SPACE:THROTTLE") != std::string::npos);
    CHECK(keys.find("MOUSE:TILT") != std::string::npos);
    CHECK(keys.find("Q:FLIP") != std::string::npos);
    CHECK(keys.find("R:MODE") != std::string::npos);
    CHECK(keys.find("H:HORN") != std::string::npos);
    CHECK(labels(df::Hints(Flight::Level, true, PadLayout::Trigger, k)).find("LB:FASTER") != std::string::npos);
    CHECK(df::Hints(Flight::Level, true, PadLayout::Trigger, k, false).front().label == "PING");
}

TEST_CASE("drone flight: the drone's message crosses whole, only the partner's direction, newest only", "[drone-flight]") {
    df::Pose p;
    p.epoch = 21;
    p.sequence = 7;
    p.fromHost = false;
    p.flying = true;
    p.crashed = true;
    p.flight = Flight::Acro;
    p.throttle = 200;
    p.horns = 3;
    p.at = {123.5f, -40.25f, 9000.0f};
    p.q = df::FromAngles(0.4f, -0.2f, 0.9f);
    p.metres = 412;
    p.topKmh = 58;
    p.crashes = 3;
    p.bumps = 2;
    p.bumpAt = {10.0f, 120.0f, -5.0f};
    p.blasts = 4;
    p.blastTenths = 7;
    p.blastAt = {-77.0f, 15.5f, 3210.0f};
    df::Packet packet{};
    static_assert(df::kPacketSize == 92);
    REQUIRE(df::Encode(kGuest, p, packet));
    CHECK(packet[4] == 'R');
    CHECK(packet[7] == '3');
    CHECK(packet[65] == 4);
    CHECK(packet[66] == 7);
    CHECK(packet[67] == 0);
    CHECK(packet[2] == df::kProtocol);
    df::Pose got;
    REQUIRE(df::Decode(kHost, packet, got));
    df::Pose relay = got;
    relay.relayedSeat = 3;
    df::Packet forwarded{};
    CHECK_FALSE(df::Encode(kGuest, relay, forwarded));
    relay.fromHost = true;
    REQUIRE(df::Encode(kHost, relay, forwarded));
    df::Pose received;
    REQUIRE(df::Decode(kGuest, forwarded, received));
    CHECK(received.relayedSeat == 3);
    CHECK(received.sequence == p.sequence);
    relay.relayedSeat = 4;
    CHECK_FALSE(df::Encode(kHost, relay, forwarded));
    df::Pose want = p;
    want.q = df::Travelled(p.q);
    CHECK(got == want);
    CHECK(std::fabs(df::Mul(df::Conj(p.q), df::Normalised(got.q)).w) > 0.99999f);
    // Another session's, or a flipped bit: refused.
    CHECK_FALSE(df::Decode(dv::Binding{4, 9, 345, 679, 21}, packet, got));
    df::Packet bad = packet;
    bad[37] |= 0x80;
    CHECK_FALSE(df::Decode(kHost, bad, got));
    // Not sent for another arena, nor broken.
    df::Pose other = p;
    other.epoch = 22;
    CHECK_FALSE(df::Encode(kGuest, other, packet));
    other = p;
    other.at[0] = NAN;
    CHECK_FALSE(df::Encode(kGuest, other, packet));
    // The inbox: newer replaces older, a repeat is nothing, a new arena starts again.
    df::Inbox in;
    CHECK(in.Accept(p));
    CHECK_FALSE(in.Accept(p));
    df::Pose older = p;
    older.sequence = 3;
    CHECK_FALSE(in.Accept(older));
    df::Pose next = p;
    next.epoch = 22;
    next.sequence = 1;
    CHECK(in.Accept(next));
    CHECK(in.latest.epoch == 22);
    // The stats travel.
    df::Pose s;
    df::PutStats(s, df::Stats{412.4f, 57.6f, 3, 2});
    CHECK(df::StatsOf(s) == df::Stats{412.0f, 58.0f, 3, 2});
    // A blast's place that is no place: not sent.
    other = p;
    other.blastAt[1] = INFINITY;
    CHECK_FALSE(df::Encode(kGuest, other, packet));
}

TEST_CASE("drone flight: the partner's PC catches the drone up smoothly and hears it within 15 m", "[drone-flight]") {
    df::Shown sh;
    sh.Toward({0.0f, 100.0f, 0.0f}, df::Level(0.0f), 1.0 / 60.0);
    CHECK(sh.at[1] == 100.0f);  // the first: at once
    sh.Toward({100.0f, 100.0f, 0.0f}, df::Level(0.5f), 1.0 / 60.0);
    CHECK(sh.at[0] > 5.0f);
    CHECK(sh.at[0] < 30.0f);
    for (int i = 0; i < 60; ++i) sh.Toward({100.0f, 100.0f, 0.0f}, df::Level(0.5f), 1.0 / 60.0);
    CHECK(sh.at[0] == Approx(100.0f).margin(0.1));
    CHECK(df::YawOf(sh.q) == Approx(0.5f).margin(1e-3));
    sh.Toward({2000.0f, 100.0f, 0.0f}, df::Level(0.5f), 1.0 / 60.0);
    CHECK(sh.at[0] == 2000.0f);  // a jump: at once
    CHECK(df::HeardAt(100.0f) == 1.0f);
    CHECK(df::HeardAt(800.0f) > 0.2f);
    CHECK(df::HeardAt(1500.0f) == 0.0f);
    CHECK(df::HeardAt(3000.0f) == 0.0f);
}

TEST_CASE("drone flight: LEVEL's body leans the way it moves", "[drone-flight]") {
    const df::Quat still = df::LevelBody(0.0f, {0.0f, 0.0f, 0.0f});
    CHECK(df::Lean(still) < 1e-4f);
    const df::Quat ahead = df::LevelBody(0.0f, {0.0f, 0.0f, 1250.0f});
    CHECK(df::NoseUp(ahead) == Approx(-df::kLevelLean).margin(1e-3));
}

TEST_CASE("drone flight: the keyboard and the mouse with the pad: Space, Ctrl, W S, A D, the mouse in each mode", "[drone-flight]") {
    df::KeyThrottle keys;
    df::MouseStick mouse;
    df::FlyInput in;
    in.throttleKey = true;
    in.tipKeys = 1.0f;
    in.turnKeys = -1.0f;
    in.mouseRight = 100.0f;
    df::Sticks s = df::Combine(in, Flight::Angle, PadLayout::Trigger, keys, mouse, 0.15);
    CHECK(s.throttle == Approx(0.25f));  // a quarter of the way to full in 0.15 s
    CHECK(s.pitch == 1.0f);             // W: forward
    CHECK(s.yaw == -1.0f);              // A: left
    CHECK(s.roll > 0.3f);               // the mouse to the right leans it right
    CHECK(s.mousePitch == 0.0f);
    // The pad's trigger over a lower key throttle; Ctrl is ANGLE's down.
    in = {};
    in.pad.rt = 0.9f;
    in.downKey = true;
    s = df::Combine(in, Flight::Angle, PadLayout::Trigger, keys, mouse, 1.0 / 60.0);
    CHECK(s.throttle == Approx(0.9f));
    CHECK(s.down == 1.0f);
    // ACRO: the mouse turns it at once (pushed away: the nose down), W at half the stick's rate.
    in = {};
    in.mouseDown = -40.0f;
    in.tipKeys = 1.0f;
    s = df::Combine(in, Flight::Acro, PadLayout::Trigger, keys, mouse, 1.0 / 60.0);
    CHECK(s.mousePitch == Approx(40.0f * df::kMouseTiltRate));
    CHECK(s.pitch == Approx(df::kKeyRateShare));
    // A screen open: nothing, and Space's throttle falls back.
    in = {};
    in.throttleKey = true;
    in.pad.rt = 1.0f;
    in.blocked = true;
    s = df::Combine(in, Flight::Acro, PadLayout::Trigger, keys, mouse, 0.5);
    CHECK(s.throttle == 0.0f);
    CHECK(keys.value == 0.0f);
}

TEST_CASE("drone flight: the drone's buttons press once; one held as it starts or through a screen is no press", "[drone-flight]") {
    df::Buttons b;
    df::FlyInput in;
    in.hornDown = true;
    CHECK_FALSE(b.Tick(in).horn);  // held as it started
    in.hornDown = false;
    CHECK_FALSE(b.Tick(in).horn);
    in.hornDown = true;
    CHECK(b.Tick(in).horn);
    CHECK_FALSE(b.Tick(in).horn);  // still held
    in = {};
    (void)b.Tick(in);
    in.nextDown = in.prevDown = true;
    const df::Buttons::Pressed both = b.Tick(in);
    CHECK(both.next);
    CHECK_FALSE(both.prev);  // R and the D-pad down at once: one step
    in = {};
    in.flipDown = true;
    in.blocked = true;
    CHECK_FALSE(b.Tick(in).flip);
    in.blocked = false;
    CHECK_FALSE(b.Tick(in).flip);  // the B that closed the screen
}

namespace {
// The note's cycles a second: the output's rising zero crossings over `n` samples.
double Crossings(const std::vector<std::int16_t>& pcm) {
    int up = 0;
    for (std::size_t i = 1; i < pcm.size(); ++i) {
        if (pcm[i - 1] < 0 && pcm[i] >= 0) ++up;
    }
    return up * static_cast<double>(rmre5::dronesound::kRate) / static_cast<double>(pcm.size());
}
double Energy(const std::vector<std::int16_t>& pcm) {
    double e = 0.0;
    for (const std::int16_t v : pcm) e += static_cast<double>(v) * v;
    return pcm.empty() ? 0.0 : e / static_cast<double>(pcm.size());
}
}  // namespace

TEST_CASE("drone flight: its whine is higher and louder with the throttle, the horn buzzes 0.6 s, silence closes the stream", "[drone-flight]") {
    namespace ds = rmre5::dronesound;
    ds::Synth synth;
    CHECK(synth.Silent());
    std::vector<std::int16_t> low(ds::kRate / 2), high(ds::kRate / 2), out(ds::kRate / 2);
    synth.loud[0] = 1.0f;
    synth.throttle[0] = 0.0f;
    synth.Render(out.data(), static_cast<int>(out.size()));  // settles
    synth.Render(low.data(), static_cast<int>(low.size()));
    synth.throttle[0] = 1.0f;
    synth.Render(out.data(), static_cast<int>(out.size()));
    synth.Render(high.data(), static_cast<int>(high.size()));
    CHECK(Crossings(high) > Crossings(low) * 1.8);
    CHECK(Energy(high) > Energy(low));
    CHECK_FALSE(synth.Silent());
    // Let go: it fades out in a moment and goes silent.
    synth.loud[0] = 0.0f;
    synth.Render(out.data(), static_cast<int>(out.size()));
    CHECK(synth.Silent());
    synth.Render(out.data(), 2000);
    CHECK(Energy({out.begin(), out.begin() + 2000}) == 0.0);
    // The horn alone: heard for 0.6 s, then silence.
    synth.Horn(1.0f);
    CHECK_FALSE(synth.Silent());
    std::vector<std::int16_t> horn(static_cast<std::size_t>(ds::kRate * ds::kHornSeconds));
    synth.Render(horn.data(), static_cast<int>(horn.size()));
    CHECK(Energy(horn) > 1.0e6);
    synth.Render(out.data(), 2000);
    CHECK(Energy({out.begin(), out.begin() + 2000}) == 0.0);
    CHECK(synth.Silent());
    // The blast's boom: loud at once, still heard a second on, then silence after 1.6 s.
    synth.Boom(1.0f);
    CHECK_FALSE(synth.Silent());
    std::vector<std::int16_t> boom(static_cast<std::size_t>(ds::kRate * ds::kBoomSeconds));
    synth.Render(boom.data(), static_cast<int>(boom.size()));
    const std::size_t tenth = static_cast<std::size_t>(ds::kRate / 10);
    CHECK(Energy({boom.begin(), boom.begin() + static_cast<std::ptrdiff_t>(tenth)}) > Energy(horn) * 0.1);
    CHECK(Energy({boom.begin() + static_cast<std::ptrdiff_t>(ds::kRate), boom.begin() + static_cast<std::ptrdiff_t>(ds::kRate + tenth)}) > 0.0);
    synth.Render(out.data(), 2000);
    CHECK(Energy({out.begin(), out.begin() + 2000}) == 0.0);
    CHECK(synth.Silent());
    // The DRONE row at OFF: nothing, whatever plays.
    synth.gain = 0.0f;
    synth.loud[1] = 1.0f;
    synth.Crash(1.0f);
    synth.Render(out.data(), static_cast<int>(out.size()));
    CHECK(Energy(out) == 0.0);
}

// 2026-12-25, the Deck on Wi-Fi as guest: the host's drone sent 15 poses a second into RE5's queue to the partner as the link
// stalled (8098 of 8192 bytes). They go 15 a second on a near-empty queue, 5 a second while it holds a few messages, none past
// 1 KB.
TEST_CASE("drone flight: the poses thin out as RE5's queue to the partner fills", "[drone-flight]") {
    // An empty or nearly empty queue: every pose (the sender's own 15 a second).
    df::PoseTimers toP4;
    for (std::uint32_t tick : {1000u, 1200u, 1400u}) {
        for (int pilot : {1, 2}) {
            CHECK(toP4.Due(pilot, 500, tick));
            toP4.Sent(pilot, tick);
            CHECK_FALSE(toP4.Due(pilot, 500, tick + 60));
            CHECK_FALSE(toP4.Due(pilot, df::kQueueMost + 1, tick + 200));
        }
    }
    CHECK(df::PoseGoes(0, 0.0));
    CHECK(df::PoseGoes(df::kQueueEasy, 1.0 / 15.0));
    // A few messages waiting: about 5 a second, the sender's third try after a pose (0.187 s on a 15.6 ms clock) goes, its
    // second (0.133 s) not.
    CHECK_FALSE(df::PoseGoes(df::kQueueEasy + 1, 1.0 / 15.0));
    CHECK_FALSE(df::PoseGoes(600, 2.0 / 15.0));
    CHECK(df::PoseGoes(600, 0.187));
    CHECK(df::PoseGoes(600, 0.2));
    CHECK(df::PoseGoes(df::kQueueMost, 0.5));
    // Past 1 KB: none, however long since the last.
    CHECK_FALSE(df::PoseGoes(df::kQueueMost + 1, 100.0));
    CHECK_FALSE(df::PoseGoes(8098, 100.0));
}

TEST_CASE("a busy four-player link still forwards both other pilots to each recipient", "[drone-flight][online]") {
    rmre5::online_roster::Group host;
    host.players = 4;
    host.localRunSeat = 0;
    const auto drained = static_cast<std::uint32_t>(GENERATE(500, 1000));
    std::array<df::PoseTimers, 4> timers{};
    std::array<df::PoseRelay, 4> relays{};
    std::array<std::array<df::Inbox, 4>, 4> views{};
    const auto linkTo = [](int guest) {
        return dv::Binding{0, static_cast<std::uint8_t>(guest), 100, static_cast<std::uint64_t>(100 + guest), 21};
    };
    const auto linkBack = [](int guest) {
        return dv::Binding{static_cast<std::uint8_t>(guest), 0, static_cast<std::uint64_t>(100 + guest), 100, 21};
    };
    for (std::uint32_t seq = 1; seq <= 12; ++seq) {
        const auto now = 1000u + (seq - 1) * 200u;
        for (int pilot = 1; pilot <= 3; ++pilot) {
            df::Pose sent;
            sent.epoch = 21;
            sent.sequence = seq;
            sent.flying = true;
            sent.q = df::FromAngles(0, 0, 0);
            sent.at = {100.0f * pilot, 50.0f, 20.0f};
            df::Packet packet{};
            df::Pose relay;
            REQUIRE(df::Encode(linkBack(pilot), sent, packet));
            REQUIRE(df::Decode(linkTo(pilot), packet, relay));
            const int sender = host.SignalSeat(true, pilot - 1, relay.relayedSeat);
            REQUIRE(sender == pilot);
            REQUIRE(views[0][sender].Accept(relay));
            relay.fromHost = true;
            relay.relayedSeat = static_cast<std::uint8_t>(sender);
            for (int recipient = 1; recipient <= 3; ++recipient) {
                if (recipient == pilot) continue;
                REQUIRE(relays[recipient].Queue(relay, now));
            }
        }
        for (int recipient = 1; recipient <= 3; ++recipient) {
            auto guest = host;
            guest.localRunSeat = recipient;
            auto& link = timers[recipient];
            auto queued = drained;
            relays[recipient].Flush(21, now, [&](const df::Pose& relay) {
                const auto pilot = relay.relayedSeat;
                CAPTURE(recipient, pilot, seq, queued);
                if (!link.Due(pilot, queued, now)) return false;
                df::Packet packet{};
                REQUIRE(df::Encode(linkTo(recipient), relay, packet));
                queued += static_cast<std::uint32_t>(packet.size());
                link.Sent(pilot, now);
                df::Pose received;
                REQUIRE(df::Decode(linkBack(recipient), packet, received));
                const int source = guest.SignalSeat(false, 0, received.relayedSeat);
                REQUIRE(source == pilot);
                REQUIRE(views[recipient][source].Accept(received));
                CHECK_FALSE(views[recipient][source].Accept(received));
                return true;
            });
            CHECK(queued == drained + (drained == 1000 ? 1u : 2u) * df::kPacketSize);
        }
        for (int recipient = 0; recipient <= 3; ++recipient) {
            for (int pilot = 1; pilot <= 3; ++pilot) {
                const auto& view = views[recipient][pilot];
                if (pilot == recipient) CHECK(view.sequence == 0);
                else {
                    if (drained == 1000 && recipient) CHECK(view.sequence >= seq - 1);
                    else CHECK(view.sequence == seq);
                    if (view.sequence) CHECK(view.latest.at[0] == 100.0f * pilot);
                }
            }
        }
    }
}

TEST_CASE("a held drone pose retries without another update but expires with its flight or arena", "[drone-flight][online]") {
    df::PoseRelay relay;
    df::Pose pose;
    pose.epoch = 21;
    pose.sequence = 9;
    pose.fromHost = pose.flying = true;
    pose.relayedSeat = 2;
    pose.q = df::FromAngles(0, 0, 0);
    REQUIRE(relay.Queue(pose, 500));
    relay.Flush(21, 500, [](const auto&) { return false; });
    int sent = 0;
    const auto send = [&](const auto& p) { CHECK(p.sequence == 9); ++sent; return true; };
    relay.Flush(21, 700, send);
    relay.Flush(21, 720, send);
    CHECK(sent == 1);
    REQUIRE(relay.Queue(pose, 800));
    relay.Flush(21, 1800, send);
    REQUIRE(relay.Queue(pose, 1900));
    relay.Flush(22, 1930, send);
    CHECK(sent == 1);
}
