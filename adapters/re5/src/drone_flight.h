#pragma once

// Drone flight modes and a drone you can see (desk drone-flight-modes-and-a-drone-you-can-s; the user's ask, 2026-12-25: "in
// settings add the drone settings, for it to be 'flat', 'stabilized' ... and 'sport', or free ... that works like a real drone
// would, you know the FPV drone way of working ... the throttle on controller base position should be 0 ... can it be a
// physical thing?"). Their answers on the workshop "Drone flight modes" (https://claude.ai/artifact/A1yJB66cDyzwditafdXnno):
//   modes  "three": LEVEL (today's level camera), ANGLE (tilts to fly, carries its speed, needs throttle, levels itself when
//          you let go: no flips), ACRO (full FPV: no levelling, flips and rolls);
//   names  "hobby": LEVEL, ANGLE, ACRO, as on a real flight controller;
//   switch "both": MOD SETTINGS > KEYS' DRONE FLIGHT row sets the mode it starts in; D-pad up (R) cycles them in the air;
//   pad    "setting": both layouts, a DRONE PAD row picks TRIGGER (RT the throttle, LS tilts, RS turns, LT brakes) or RADIO
//          (Mode 2: the left stick's upper half the throttle, its middle 0, its sides turn; the right stick tilts);
//   keys   "space": Space the throttle (held it climbs to full, let go it drops back to 0), the mouse tilts, A and D turn,
//          Ctrl brakes;
//   rest   "per-mode": ANGLE holds its height at 0 (the throttle climbs), ACRO falls (0 is no power; a third hovers);
//   crash  "tumble": a hit faster than about 15 km/h tumbles it to the floor, CRASHED, and 2 s later it takes off again from
//          where it landed, the throttle at 0; slower bumps just stop it;
//   lens   "fpv": about 100 degrees across, tilted up 10 degrees in ANGLE and 25 in ACRO;
//   extras osd, flip, stats, horn: the FPV screen (speed, height, a throttle bar, the mode), B (Q) flips in ACRO toward the
//          way it leans, the drone's stats at the clear, a horn that buzzes on the partner's PC (the ping's 2 s wait);
//   seen   "partner": the partner's PC draws it where it flies (about 15 times a second, smoothed between);
//   touch  "bump": flying fast into an enemy makes it flinch for a moment and the drone crashes; not again for 10 s; bosses
//          ignore it;
//   model  "standin" (a plain quadcopter now, the user's own when it comes; their note: "change the colors to something more
//          in line with our mod");
//   sound  "both": the pilot hears the whine following the throttle, the partner louder the closer it is, silent past about
//          15 m; their note: "and a setting in audio to make it lower" (SOUND's DRONE row).
// Decided on the page without asking: the modes are the drone's alone (the camera behind the partner stays); the same arena,
// floor and 20 m ceiling; real drone numbers to start with (real gravity, 35 degrees at most in ANGLE, ACRO about 60 km/h
// with a little drag); pings in every mode; the throttle 0 at every start (the drone's, a mode change, a crash's end): nothing
// climbs or flies off until it is pushed; the pilot never sees their own drone's body.
// Decided here: ANGLE's LT (Ctrl) takes it down (its throttle is a climb; RADIO's stick under the middle too), ACRO's brakes;
// W and S tip it too on the keyboard; an ACRO drone that starts in the air waits where it is until the throttle is pushed;
// D-pad down cycles the modes the other way.
//
// Here: the modes, the pads' layouts, the FPV flight (attitude, thrust, drag, walls and floors through droneview::Collide,
// crashes, the flip, the brake), its camera, the stats, the bump's pick, the hints, and the drone's message to the partner
// ("RMD3", protocol 27: where it is and how it lies, its throttle, horn, stats, bumps and blasts), with the partner's smoothing. No
// engine: drone_view_drive.inc drives it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "drone_view.h"

namespace rmre5::dronefly {

namespace dv = rmre5::droneview;
using Vec3 = dv::Vec3;

// ---- the modes -------------------------------------------------------------------------------------------------------------
enum class Flight : std::uint8_t { Level = 0, Angle = 1, Acro = 2 };
inline constexpr int kFlights = 3;
inline const char* FlightName(Flight f) { return f == Flight::Angle ? "ANGLE" : f == Flight::Acro ? "ACRO" : "LEVEL"; }
inline const char* FlightKey(Flight f) { return f == Flight::Angle ? "angle" : f == Flight::Acro ? "acro" : "level"; }
inline Flight FlightFromIndex(int i) { return static_cast<Flight>(std::clamp(i, 0, kFlights - 1)); }
inline Flight FlightFromKey(std::string_view key, Flight fallback = Flight::Level) {
    if (key == "level") return Flight::Level;
    if (key == "angle") return Flight::Angle;
    if (key == "acro") return Flight::Acro;
    return fallback;
}
/// D-pad up (R): the next mode, round; D-pad down: the one before.
inline Flight NextFlight(Flight f, int step = 1) {
    return FlightFromIndex(((static_cast<int>(f) + step) % kFlights + kFlights) % kFlights);
}
inline bool IsFpv(Flight f) { return f != Flight::Level; }

enum class PadLayout : std::uint8_t { Trigger = 0, Radio = 1 };
inline constexpr int kLayouts = 2;
inline const char* LayoutName(PadLayout p) { return p == PadLayout::Radio ? "RADIO" : "TRIGGER"; }
inline const char* LayoutKey(PadLayout p) { return p == PadLayout::Radio ? "radio" : "trigger"; }
inline PadLayout LayoutFromIndex(int i) { return static_cast<PadLayout>(std::clamp(i, 0, kLayouts - 1)); }
inline PadLayout LayoutFromKey(std::string_view key, PadLayout fallback = PadLayout::Trigger) {
    if (key == "trigger") return PadLayout::Trigger;
    if (key == "radio") return PadLayout::Radio;
    return fallback;
}

// ---- the body -------------------------------------------------------------------------------------------------------------
/// The drone's model the partner's PC draws: the mod's own archive (RogueMercenaries\configs\models\rmDrone.arc, made by
/// scripts/drone_model; read as Image\Archive\rmDrone.arc with the online arenas' loads) and the model inside it.
inline constexpr const char* kArchive = "rmDrone";
inline constexpr const wchar_t* kArchiveFile = L"configs\\models\\rmDrone.arc";
inline constexpr const char* kModel = "pawn\\wp\\rm\\drone\\model\\drone00";

// ---- the numbers -----------------------------------------------------------------------------------------------------------
// Engine units are centimetres; seconds; radians.
inline constexpr float kGravity = 981.0f;
inline constexpr float kThrustMax = 3.0f * kGravity;  // a third of the throttle hovers ("Hovering takes about a third")
inline constexpr float kAcroDrag = 0.0010f;           // quadratic: full power in a 70 degree dive tops out near 60 km/h
inline constexpr float kAcroLinearDrag = 0.08f;
inline constexpr float kAcroRate = 7.0f;              // 400 degrees a second at full stick, pitch and roll
inline constexpr float kAcroYawRate = 4.0f;           // 230 degrees a second
inline constexpr float kExpo = 0.55f;                 // a stick's middle gentler than its edge (rates "expo")
inline constexpr float kKeyRateShare = 0.5f;          // W and S in ACRO: half the stick's rate
inline constexpr float kAngleTilt = 0.6109f;          // "A tilt of at most 35 degrees in the self-levelling mode"
inline constexpr float kAngleTiltRate = 8.0f;         // how fast it leans to the stick and back to level, per second
inline constexpr float kAngleYawRate = 3.0f;
inline constexpr float kAngleClimb = 450.0f;          // full throttle climbs 4.5 m a second
inline constexpr float kAngleSink = 350.0f;           // LT (Ctrl) sinks 3.5 m a second
inline constexpr float kAngleVerticalRate = 4.0f;
inline constexpr float kAngleDrag = 0.00055f;         // 35 degrees tops out near 40 km/h
inline constexpr float kAngleLinearDrag = 0.35f;      // it coasts, and stops a few seconds after it levels
inline constexpr float kCrashSpeed = 15.0f / 0.036f;  // "faster than a walk, about 15 km/h": 417 cm a second
inline constexpr double kCrashShown = 2.0;            // "after 2 s it lifts off from where it landed": 2 s on the floor
inline constexpr double kCrashLongest = 6.0;          // up again this long after the crash, whether or not it reached a floor
inline constexpr double kBumpEvery = 10.0;            // "You can't do it again for 10 s"
// The blast (desk drone-explodes-on-impact-every-30-s; the user, 2026-12-25: "what about once every 30 seconds that the drone
// can explode on impact? only when you are using on the angle or acro"): ANGLE and ACRO only, charged as the arena's drone
// first flies, then BlastEvery(players) after each; a crash or a flight into an enemy with the charge ready and an enemy in reach.
inline constexpr double kBlastEvery = 30.0;
// With more players its charge takes longer (the 4 player online workshop, 2026-12-29, the user: "make it more cooldown if
// there's more players, so its more balanced"): 45 s with three, 60 s with four; a pair and a player alone keep 30 s.
inline constexpr double BlastEvery(int players) { return players >= 4 ? 60.0 : players == 3 ? 45.0 : kBlastEvery; }
inline constexpr float kBlastRadius = 400.0f;         // its reach from the impact to an enemy's middle: 4 m
inline constexpr float kBlastMiddle = 90.0f;          // an enemy's middle over its feet
inline constexpr int kBlastDamage = 1000;             // a Majini's whole health (Barry's Demolition Charge: 1500 within 5 m)
inline constexpr int kBlastFreshTenths = 30;          // the partner's PC shows a blast heard within 3 s of it (one held back longer: not)
inline constexpr float kBumpAcross = 55.0f;           // an enemy's body: this far across from its middle ...
inline constexpr float kBumpLow = 20.0f, kBumpHigh = 190.0f;  // ... from just over its feet to over its head
inline constexpr float kRestHeight = 8.0f;            // on the floor, its middle this high
inline constexpr float kFpvWallMargin = 25.0f;        // its body's half width
inline constexpr float kCeilingSink = 500.0f;         // over a floor more than 20 m down (off a roof's edge): down to 20 m this fast
inline constexpr float kWallProbe = 5.0f;             // a wall's face: two more casts this far beside the one that met it ...
inline constexpr float kWallProbeBack = 100.0f;       // ... from this far back along the way it came (met at a slant, the wall is
                                                      // then farther from there than the casts are apart, down to 3 degrees)
inline constexpr float kFlipSeconds = 0.45f;
inline constexpr float kBrakeLevel = 6.0f;            // ACRO's brake: toward level, per second at full LT ...
inline constexpr float kBrakeSlow = 2.5f;             // ... and its speed down
inline constexpr float kUptiltAngle = 0.1745f;        // 10 degrees
inline constexpr float kUptiltAcro = 0.4363f;         // 25 degrees
inline constexpr float kFpvFovAcross = 100.0f;        // degrees
inline constexpr float kThrottleRise = 1.0f / 0.6f;   // Space held: full in 0.6 s ...
inline constexpr float kThrottleFall = 4.0f;          // ... let go: 0 in a quarter of a second
inline constexpr float kMouseTiltRate = 0.0025f;      // ACRO: radians a mouse count
inline constexpr float kMouseStick = 0.006f;          // ANGLE: a count moves the tilt this much of the stick ...
inline constexpr float kMouseStickBack = 2.2f;        // ... and it eases back to the middle, per second
inline constexpr float kArmThrottle = 0.08f;          // an ACRO drone that waits lifts off past this
inline constexpr float kReleaseThrottle = 0.04f;      // the throttle counts once it was under this since the start
inline constexpr float kLevelLean = 0.25f;            // LEVEL: the body leans this far at full speed (the partner sees it)
inline constexpr float kPi = 3.14159265f;

// ---- turns ------------------------------------------------------------------------------------------------------------------
/// A turn (a unit quaternion, x y z w): from the drone's body to the world.
struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    bool operator==(const Quat&) const = default;
};
// The body's axes in its own frame, as the game's yaw has them (droneview::Ahead, RightOf): ahead +Z, up +Y, the screen's right -X.
inline constexpr Vec3 kAhead{0.0f, 0.0f, 1.0f}, kUp{0.0f, 1.0f, 0.0f}, kRight{-1.0f, 0.0f, 0.0f};

inline Quat Mul(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat Conj(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Quat Normalised(const Quat& q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > 1.0e-6f) || !std::isfinite(n)) return {};
    return {q.x / n, q.y / n, q.z / n, q.w / n};
}
inline Quat AxisAngle(const Vec3& axis, float angle) {
    const float s = std::sin(angle * 0.5f);
    return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle * 0.5f)};
}
inline Vec3 Rotate(const Quat& q, const Vec3& v) {
    // v + 2w (u x v) + 2 u x (u x v)
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t{2.0f * (u[1] * v[2] - u[2] * v[1]), 2.0f * (u[2] * v[0] - u[0] * v[2]), 2.0f * (u[0] * v[1] - u[1] * v[0])};
    return {v[0] + q.w * t[0] + (u[1] * t[2] - u[2] * t[1]), v[1] + q.w * t[1] + (u[2] * t[0] - u[0] * t[2]),
            v[2] + q.w * t[2] + (u[0] * t[1] - u[1] * t[0])};
}
inline Quat Slerp(Quat a, const Quat& b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0.0f) {
        a = {-a.x, -a.y, -a.z, -a.w};
        d = -d;
    }
    t = std::clamp(t, 0.0f, 1.0f);
    if (d > 0.9995f) return Normalised({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
    const float th = std::acos(std::clamp(d, -1.0f, 1.0f)), s = std::sin(th);
    const float ka = std::sin((1.0f - t) * th) / s, kb = std::sin(t * th) / s;
    return Normalised({a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb});
}
/// Its yaw (as droneview's: atan2(x, z) of ahead), its nose up (+) and its right side down (+): yaw about the world's up,
/// then the nose about its right, then the roll about its nose.
inline Quat FromAngles(float yaw, float pitch, float roll) {
    return Normalised(Mul(Mul(AxisAngle(kUp, yaw), AxisAngle(kRight, pitch)), AxisAngle(kAhead, roll)));
}
/// Level, facing `yaw`.
inline Quat Level(float yaw) { return AxisAngle(kUp, yaw); }
/// Which way it faces across the floor: its nose's, or with the nose straight up or down, its top's (the way it would fly).
inline float YawOf(const Quat& q) {
    const Vec3 f = Rotate(q, kAhead);
    if (std::hypot(f[0], f[2]) > 0.2f) return std::atan2(f[0], f[2]);
    const Vec3 u = Rotate(q, kUp);
    const float s = f[1] < 0.0f ? 1.0f : -1.0f;
    return std::atan2(u[0] * s, u[2] * s);
}
/// How far its nose is above the horizon (radians, nose up +).
inline float NoseUp(const Quat& q) { return std::asin(std::clamp(Rotate(q, kAhead)[1], -1.0f, 1.0f)); }
/// How far it leans off level (0 level, pi upside down).
inline float Lean(const Quat& q) { return std::acos(std::clamp(Rotate(q, kUp)[1], -1.0f, 1.0f)); }

inline Vec3 Add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 Scale(const Vec3& a, float k) { return {a[0] * k, a[1] * k, a[2] * k}; }
inline float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// ---- input -----------------------------------------------------------------------------------------------------------------
/// A stick's softer middle (ACRO's rates).
inline float Expo(float x) {
    x = std::clamp(x, -1.0f, 1.0f);
    return x * (1.0f - kExpo) + x * x * x * kExpo;
}

/// One tick's flying input in ANGLE and ACRO, the pad's and the keyboard's together.
struct Sticks {
    float throttle = 0.0f;  // 0..1
    float pitch = 0.0f;     // -1..1, forward (nose down) +
    float roll = 0.0f;      // -1..1, right +
    float yaw = 0.0f;       // -1..1, right +
    float down = 0.0f;      // 0..1: ANGLE sinks, ACRO brakes
    float mousePitch = 0.0f, mouseRoll = 0.0f;  // ACRO: radians this tick from the mouse, forward +, right +
    bool flip = false;      // pressed this tick (ACRO)
};

/// The pad's axes, past their dead zones: the sticks -1..1 (right, up), the triggers 0..1.
struct Pad {
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f, rt = 0.0f, lt = 0.0f;
};
/// The pad as the DRONE PAD row lays it out. TRIGGER: RT the throttle, LS tilts, RS across turns, LT brakes (ANGLE: down).
/// RADIO (Mode 2): the left stick's upper half the throttle (the middle 0, under it nothing; ANGLE: down), its sides turn, the
/// right stick tilts; LT as TRIGGER's.
inline Sticks FromPad(const Pad& p, PadLayout layout, Flight flight) {
    Sticks s;
    if (layout == PadLayout::Radio) {
        s.throttle = std::clamp(p.ly, 0.0f, 1.0f);
        s.yaw = p.lx;
        s.roll = p.rx;
        s.pitch = p.ry;
        s.down = std::max(p.lt, flight == Flight::Angle ? std::clamp(-p.ly, 0.0f, 1.0f) : 0.0f);
    } else {
        s.throttle = p.rt;
        s.pitch = p.ly;
        s.roll = p.lx;
        s.yaw = p.rx;
        s.down = p.lt;
    }
    return s;
}

/// Space's throttle: held it climbs to full in 0.6 s, let go it drops back to 0 in a quarter of a second.
struct KeyThrottle {
    float value = 0.0f;
    void Step(bool held, double dt) {
        const float t = static_cast<float>(std::clamp(dt, 0.0, 0.25));
        value = held ? std::min(1.0f, value + kThrottleRise * t) : std::max(0.0f, value - kThrottleFall * t);
    }
};
/// ANGLE's mouse: its counts lean the drone as a stick held where the mouse went, easing back to the middle once it rests.
struct MouseStick {
    float x = 0.0f, y = 0.0f;  // right, forward
    void Step(float countsRight, float countsDown, double dt) {
        const float t = static_cast<float>(std::clamp(dt, 0.0, 0.25));
        const float back = std::exp(-kMouseStickBack * t);
        x = std::clamp(x * back + countsRight * kMouseStick, -1.0f, 1.0f);
        y = std::clamp(y * back - countsDown * kMouseStick, -1.0f, 1.0f);  // the mouse pushed away (up) tips it forward
    }
};

/// One tick's raw input for the drone's own buttons and the FPV modes: the pad's axes, the keyboard's and the mouse's.
struct FlyInput {
    Pad pad;
    bool throttleKey = false;  // DRONE UP (Space): ANGLE's and ACRO's throttle
    bool downKey = false;      // DRONE DOWN (Ctrl): ANGLE down, ACRO's brake
    float tipKeys = 0.0f;      // RE5's MOVE FORWARD +1, MOVE BACK -1 (W, S)
    float turnKeys = 0.0f;     // TURN RIGHT +1, TURN LEFT -1 (D, A)
    float mouseRight = 0.0f, mouseDown = 0.0f;  // the mouse's counts this tick
    bool flipDown = false;     // B or DRONE FLIP (Q) held
    bool hornDown = false;     // X or DRONE HORN (H)
    bool nextDown = false;     // D-pad up or DRONE MODE (R)
    bool prevDown = false;     // D-pad down
    bool blocked = false;      // a screen or the pause has the buttons
};

/// The pad's (in its DRONE PAD layout), the keyboard's and the mouse's together, for ANGLE or ACRO. Space's throttle and the
/// mouse's stick (ANGLE) are steps of their own each tick.
inline Sticks Combine(const FlyInput& in, Flight flight, PadLayout layout, KeyThrottle& keys, MouseStick& mouse, double dt) {
    Sticks s = FromPad(in.pad, layout, flight);
    keys.Step(in.throttleKey && !in.blocked, dt);
    if (in.blocked) return Sticks{};
    s.throttle = std::max(s.throttle, keys.value);
    if (in.downKey) s.down = 1.0f;
    s.yaw = std::clamp(s.yaw + in.turnKeys, -1.0f, 1.0f);
    if (flight == Flight::Angle) {
        mouse.Step(in.mouseRight, in.mouseDown, dt);
        s.pitch = std::clamp(s.pitch + mouse.y + in.tipKeys, -1.0f, 1.0f);
        s.roll = std::clamp(s.roll + mouse.x, -1.0f, 1.0f);
    } else {
        mouse = {};
        s.pitch = std::clamp(s.pitch + in.tipKeys * kKeyRateShare, -1.0f, 1.0f);
        s.mousePitch = -in.mouseDown * kMouseTiltRate;  // the mouse pushed away tips the nose down
        s.mouseRoll = in.mouseRight * kMouseTiltRate;
    }
    return s;
}

/// The drone's own buttons, a press each (one held as the view starts, or through a screen, is none).
class Buttons {
public:
    struct Pressed {
        bool flip = false, horn = false, next = false, prev = false;
    };
    Pressed Tick(const FlyInput& in) {
        Pressed p;
        if (in.blocked) {
            Hold();
            return p;
        }
        p.flip = in.flipDown && !flip_;
        p.horn = in.hornDown && !horn_;
        p.next = in.nextDown && !next_;
        p.prev = in.prevDown && !prev_ && !p.next;
        flip_ = in.flipDown;
        horn_ = in.hornDown;
        next_ = in.nextDown;
        prev_ = in.prevDown;
        return p;
    }
    void Hold() { flip_ = horn_ = next_ = prev_ = true; }

private:
    bool flip_ = true, horn_ = true, next_ = true, prev_ = true;
};

// ---- the flight ------------------------------------------------------------------------------------------------------------
enum class Phase : std::uint8_t { Flying, Waiting, Crashed };

/// The drone in ANGLE or ACRO.
struct Fpv {
    Vec3 at{};
    Vec3 v{};                  // cm a second
    Quat q{};
    float yaw = 0.0f, pitch = 0.0f, roll = 0.0f;  // ANGLE's own lean (its turn is made from them)
    Phase phase = Phase::Flying;
    double crashedAt = -100.0;
    double downAt = -1.0;      // a crash's tumble reached the floor at (-1: still falling); up again kCrashShown after
    Vec3 spin{};               // the body's tumble while crashed (radians a second, about its own x, y, z)
    float throttle = 0.0f;     // as flown this tick
    bool released = false;     // the throttle was back near 0 since the start: until then it counts as 0
    bool onFloor = false;
    float flipLeft = 0.0f;     // radians of a flip still to turn
    Vec3 flipAxis{};           // ... about this axis of its own (x nose over, z a roll)
    bool floorSeen = false;
    float floorY = 0.0f;
};

/// It starts where `eye` is, facing as from `eye` to `target`, level and still, the throttle at 0 until it is let go of.
/// ACRO waits there until the throttle is pushed.
inline void Start(Fpv& s, const Vec3& eye, float yaw, Flight flight) {
    s = Fpv{};
    s.at = eye;
    s.yaw = dv::Wrap(yaw);
    s.q = Level(s.yaw);
    s.phase = flight == Flight::Acro ? Phase::Waiting : Phase::Flying;
}

struct StepResult {
    bool crashed = false;   // a crash began this tick
    bool landed = false;    // it touched the floor gently this tick
    bool wall = false;      // a wall stopped or slid it
    bool edge = false;      // no floor under where it went, or the box: it stayed
    bool bounds = false;    // ... the box
    float impact = 0.0f;    // the speed it hit at (a crash's or a stop's), cm a second
    Vec3 hit{};
};

namespace detail {
inline Vec3 Clamp3(const Vec3& v, float most) {
    const float n = dv::Length(v);
    return n > most && n > 0.0f ? Scale(v, most / n) : v;
}
// A crash: it bounces back a little and tumbles, a spin of its own from the way it was going (no dice: the same crash tumbles
// the same way on the partner's PC as the poses arrive, and the tests can say how).
inline void BeginCrash(Fpv& s, double now) {
    const float speed = dv::Length(s.v);
    const Vec3 local{Dot(s.v, Rotate(s.q, kRight)), Dot(s.v, Rotate(s.q, kUp)), Dot(s.v, Rotate(s.q, kAhead))};
    s.phase = Phase::Crashed;
    s.crashedAt = now;
    s.downAt = -1.0;
    s.spin = {local[2] >= 0.0f ? -9.0f : 9.0f, local[0] >= 0.0f ? 4.0f : -4.0f, local[0] >= 0.0f ? 7.0f : -7.0f};
    if (speed < 1.0f) s.spin = {-6.0f, 3.0f, 5.0f};
    s.v = Scale(s.v, -0.25f);
    s.flipLeft = 0.0f;
    s.onFloor = false;
}
}  // namespace detail

/// It flew into an enemy (the bump): a crash where it is.
inline void Bumped(Fpv& s, double now) { detail::BeginCrash(s, now); }

namespace detail {
inline Quat Turned(const Quat& q, const Vec3& bodyRates, float dt) {
    const float a = dv::Length(bodyRates) * dt;
    if (a < 1.0e-7f) return q;
    const Vec3 axis = Scale(bodyRates, 1.0f / dv::Length(bodyRates));
    return Normalised(Mul(q, AxisAngle(axis, a)));
}
}  // namespace detail

namespace detail {
/// The face of what the move from `from` to `to` met at `hit`: two more casts along the move, kWallProbe beside the first (one
/// across it, one over it, either side), from kWallProbeBack back along it, and the plane through the three hits; `n` its
/// normal toward `from`. False when no cast on a side meets it near `hit` (an edge, a corner) or the three lie in a line.
inline bool WallFace(const dv::Collide& c, const Vec3& from, const Vec3& to, const Vec3& hit, Vec3& n) {
    const Vec3 d = dv::Sub(to, from);
    const float len = dv::Length(d);
    if (!(len > 0.0f)) return false;
    const Vec3 dir = Scale(d, 1.0f / len);
    Vec3 across = Cross(dir, kUp);
    if (dv::Length(across) < 0.1f) across = Cross(dir, kAhead);  // a move straight up or down
    across = Scale(across, kWallProbe / dv::Length(across));
    Vec3 over = Cross(across, dir);
    over = Scale(over, kWallProbe / dv::Length(over));
    const Vec3 back = dv::AddScaled(hit, dir, -kWallProbeBack);  // the way it came: open air
    const auto beside = [&](const Vec3& offset, Vec3& at) {
        for (const float side : {1.0f, -1.0f}) {
            const Vec3 start = dv::AddScaled(back, offset, side);
            if (c.blocked(start, dv::AddScaled(start, dir, 2.0f * kWallProbeBack), at) && dv::Length(dv::Sub(at, hit)) < kWallProbeBack) {
                return true;
            }
        }
        return false;
    };
    Vec3 a{}, b{};
    if (!beside(across, a) || !beside(over, b)) return false;
    Vec3 face = Cross(dv::Sub(a, hit), dv::Sub(b, hit));
    const float m = dv::Length(face);
    if (!(m > 1.0f)) return false;
    face = Scale(face, 1.0f / m);
    if (Dot(face, d) > 0.0f) face = Scale(face, -1.0f);
    n = face;
    return dv::Finite(n);
}
}  // namespace detail

/// The move of one tick from `s.at` by `s.v * dt` through the level: the box (it stays inside, that way's speed gone), a
/// floor under it (none across: it stays, as LEVEL does; none under where it is: it goes no lower), the 20 m ceiling (off a
/// roof's edge it sinks to it at kCeilingSink), walls and roofs (into them faster than kCrashSpeed, the speed square to their
/// face: a crash unless `crashes` is false; slower: it slides along, or stops), and the floor (onto it faster than
/// kCrashSpeed: a crash; slower: it lands).
inline StepResult Move(Fpv& s, float dt, const dv::Box& box, const dv::Collide& c, double now, bool crashes = true) {
    StepResult r;
    const bool wasOnFloor = s.onFloor;
    Vec3 want = dv::AddScaled(s.at, s.v, dt);
    if (!box.Holds(want[0], want[2])) {
        r.edge = r.bounds = true;
        const float x = want[0], z = want[2];
        box.Keep(want[0], want[2]);
        if (want[0] != x) s.v[0] = 0.0f;
        if (want[2] != z) s.v[2] = 0.0f;
    }
    float floorY = 0.0f;
    const float lookFrom = std::max(s.at[1], want[1]);
    bool floor = c.floor && c.floor(want[0], lookFrom, want[2], floorY);
    if (!floor && dv::Across(s.at, want) > 0.5f) {
        // Nothing under where it would go (the arena's edge): it stays across, as LEVEL does.
        r.edge = true;
        want[0] = s.at[0];
        want[2] = s.at[2];
        s.v[0] = s.v[2] = 0.0f;
        floor = c.floor && c.floor(want[0], lookFrom, want[2], floorY);
    }
    s.floorSeen = floor;
    bool heldUp = false;  // no floor under it at all: it goes no lower (it would fall out of the level)
    if (floor) {
        s.floorY = floorY;
        const float top = floorY + dv::kDroneCeiling;
        if (want[1] > top) {
            // At the ceiling it stops; over a floor far below (off a roof's edge) it sinks to it, not all at once.
            want[1] = std::max(top, std::min(want[1], s.at[1] - kCeilingSink * dt));
            s.v[1] = std::min(s.v[1], 0.0f);
        }
    } else if (want[1] < s.at[1]) {
        want[1] = s.at[1];
        s.v[1] = std::max(s.v[1], 0.0f);
        heldUp = true;
    }
    const float speed = dv::Length(s.v);
    Vec3 hit{};
    if (c.blocked && dv::Length(dv::Sub(want, s.at)) > 0.5f && c.blocked(s.at, want, hit)) {
        const bool floorHit = floor && hit[1] <= floorY + 15.0f && want[1] < s.at[1];
        r.hit = hit;
        // Into a wall: the speed square to its face (a graze slides); its face not found: the whole speed.
        Vec3 face{};
        const bool faced = !floorHit && detail::WallFace(c, s.at, want, hit, face);
        r.impact = floorHit ? std::max(-s.v[1], 0.0f) : faced ? std::max(-Dot(s.v, face), 0.0f) : speed;
        if (crashes && r.impact > kCrashSpeed) {
            // Back off from where it met it, its body's half width.
            const Vec3 d = dv::Sub(want, s.at);
            const float n = dv::Length(d);
            const float keep = std::max(0.0f, dv::Length(dv::Sub(hit, s.at)) - kFpvWallMargin);
            s.at = n > 0.0f ? dv::AddScaled(s.at, d, keep / n) : s.at;
            if (floor) s.at[1] = std::max(s.at[1], floorY + kRestHeight);
            detail::BeginCrash(s, now);
            r.crashed = true;
            return r;
        }
        if (!floorHit) r.wall = true;
        // Slower: along the face it met (the move and the speed into it taken out), if that way is clear ...
        bool slidAlong = false;
        if (faced) {
            const Vec3 d = dv::Sub(want, s.at);
            const Vec3 slid = Add(s.at, dv::Sub(d, Scale(face, Dot(d, face))));
            Vec3 h{};
            if (dv::Finite(slid) && dv::Length(dv::Sub(slid, s.at)) > 0.5f && !c.blocked(s.at, slid, h)) {
                s.v = dv::Sub(s.v, Scale(face, std::min(Dot(s.v, face), 0.0f)));
                want = slid;
                slidAlong = true;
            }
        }
        if (!slidAlong) {
            // ... else the way that goes farthest of the three with one way left out, that way's speed gone.
            Vec3 best = s.at;
            int dropped = -1;
            for (int axis = 0; axis < 3; ++axis) {
                Vec3 tryTo = want;
                tryTo[static_cast<std::size_t>(axis)] = s.at[static_cast<std::size_t>(axis)];
                Vec3 h{};
                if (dv::Length(dv::Sub(tryTo, s.at)) <= 0.5f || c.blocked(s.at, tryTo, h)) continue;
                if (dv::Length(dv::Sub(tryTo, s.at)) > dv::Length(dv::Sub(best, s.at))) {
                    best = tryTo;
                    dropped = axis;
                }
            }
            if (dropped >= 0) {
                s.v[static_cast<std::size_t>(dropped)] = 0.0f;
            } else {
                s.v = {0.0f, 0.0f, 0.0f};
            }
            want = best;
        }
    }
    if (floor && want[1] < floorY + kRestHeight) {
        const float onto = std::max(-s.v[1], 0.0f);
        if (crashes && onto > kCrashSpeed) {
            s.at = {want[0], floorY + kRestHeight, want[2]};
            r.impact = onto;
            r.hit = s.at;
            detail::BeginCrash(s, now);
            r.crashed = true;
            return r;
        }
        want[1] = floorY + kRestHeight;
        s.v[1] = std::max(s.v[1], 0.0f);
        const float rub = std::exp(-6.0f * dt);  // it scrapes to a stop on the floor
        s.v[0] *= rub;
        s.v[2] *= rub;
        s.onFloor = true;
    } else {
        s.onFloor = heldUp || (floor && want[1] <= floorY + kRestHeight + 1.0f);
    }
    if (s.onFloor && !wasOnFloor) r.landed = true;
    if (dv::Finite(want)) s.at = want;
    return r;
}

/// Seconds until a crashed drone is up again: kCrashShown once it is on the floor (all of it while it still falls), and never
/// past kCrashLongest from the crash (no floor reached).
inline double CrashLeft(const Fpv& s, double now) {
    const double floor = s.downAt >= 0.0 ? kCrashShown - (now - s.downAt) : kCrashShown;
    return std::max(0.0, std::min(floor, kCrashLongest - (now - s.crashedAt)));
}

/// One tick of ANGLE or ACRO (`flight` either), `now` the clock's seconds.
inline StepResult Step(Fpv& s, Flight flight, const Sticks& in, double dt, double now, const dv::Box& box, const dv::Collide& c) {
    const float t = static_cast<float>(std::clamp(dt, 0.0, 0.1));
    StepResult r;
    float throttle = std::clamp(in.throttle, 0.0f, 1.0f);
    if (!s.released) {
        if (throttle < kReleaseThrottle) s.released = true;
        throttle = 0.0f;  // "Nothing climbs or flies off until you push it"
    }
    s.throttle = throttle;
    if (s.phase == Phase::Crashed) {
        s.throttle = 0.0f;
        // It tumbles down to the floor and lies there; after kCrashShown it is up again, level, the throttle at 0.
        s.v[1] -= kGravity * t;
        s.v = Scale(s.v, std::exp(-0.6f * t));
        s.q = detail::Turned(s.q, s.spin, t);
        if (s.onFloor) s.spin = Scale(s.spin, std::exp(-6.0f * t));
        r = Move(s, t, box, c, now, false);
        if (r.wall) s.v = {0.0f, 0.0f, 0.0f};
        if (s.onFloor && s.downAt < 0.0) s.downAt = now;
        if (CrashLeft(s, now) <= 0.0) {
            s.yaw = YawOf(s.q);
            s.q = Level(s.yaw);
            s.pitch = s.roll = 0.0f;
            s.v = {0.0f, 0.0f, 0.0f};
            s.spin = {0.0f, 0.0f, 0.0f};
            s.phase = flight == Flight::Acro ? Phase::Waiting : Phase::Flying;
            s.released = false;
            s.throttle = 0.0f;
        }
        return r;
    }
    if (flight == Flight::Angle) {
        s.phase = Phase::Flying;
        s.yaw = dv::Wrap(s.yaw - std::clamp(in.yaw, -1.0f, 1.0f) * kAngleYawRate * t);
        const float k = 1.0f - std::exp(-kAngleTiltRate * t);
        s.pitch += (-std::clamp(in.pitch, -1.0f, 1.0f) * kAngleTilt - s.pitch) * k;
        s.roll += (std::clamp(in.roll, -1.0f, 1.0f) * kAngleTilt - s.roll) * k;
        s.q = FromAngles(s.yaw, s.pitch, s.roll);
        // Across: the lean pushes it as a real drone holding its height (g tan of the lean), with the air's drag.
        const Vec3 thrust = Rotate(s.q, kUp);
        const float lift = std::max(0.3f, thrust[1]);
        Vec3 across{s.v[0], 0.0f, s.v[2]};
        const float n = dv::Length(across);
        Vec3 a{kGravity * thrust[0] / lift, 0.0f, kGravity * thrust[2] / lift};
        a = dv::AddScaled(a, across, -(kAngleDrag * n + kAngleLinearDrag));
        s.v[0] += a[0] * t;
        s.v[2] += a[2] * t;
        // Up and down: the throttle climbs, LT sinks, nothing holds its height.
        const float wantUp = throttle * kAngleClimb - std::clamp(in.down, 0.0f, 1.0f) * kAngleSink;
        s.v[1] += (wantUp - s.v[1]) * (1.0f - std::exp(-kAngleVerticalRate * t));
    } else {
        // ACRO: the sticks turn it at a rate (none levels it), the thrust along its top, gravity, the air's drag.
        if (s.phase == Phase::Waiting) {
            s.yaw = dv::Wrap(s.yaw - Expo(in.yaw) * kAcroYawRate * t);
            s.q = Level(s.yaw);
            s.v = {0.0f, 0.0f, 0.0f};
            if (throttle <= kArmThrottle) {
                // It waits where it is (in the air too) until the throttle is pushed.
                float floorY = 0.0f;
                s.floorSeen = c.floor && c.floor(s.at[0], s.at[1], s.at[2], floorY);
                if (s.floorSeen) s.floorY = floorY;
                return r;
            }
            s.phase = Phase::Flying;
        }
        // The turn's rate in the body's own x y z (its right is -x): the stick forward turns the nose down (+x), right rolls the
        // right side down (+z), right turns it right (-y).
        Vec3 rates{Expo(in.pitch) * kAcroRate, -Expo(in.yaw) * kAcroYawRate, Expo(in.roll) * kAcroRate};
        if (in.flip && s.flipLeft <= 0.0f) {
            // "a full flip toward the way you're leaning": the stick's way, else the way it leans, else forward.
            float fwd = in.pitch, side = in.roll;
            if (std::fabs(fwd) < 0.2f && std::fabs(side) < 0.2f) {
                const Vec3 nose = Rotate(s.q, kAhead), right = Rotate(s.q, kRight);
                fwd = -nose[1];   // the nose under the horizon: leaning forward
                side = -right[1];  // the right side down: leaning right
                if (std::fabs(fwd) < 0.05f && std::fabs(side) < 0.05f) fwd = 1.0f;
            }
            if (std::fabs(fwd) >= std::fabs(side)) s.flipAxis = {fwd >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};  // nose over (or back)
            else s.flipAxis = {0.0f, 0.0f, side >= 0.0f ? 1.0f : -1.0f};                                   // a roll
            s.flipLeft = 2.0f * kPi;
        }
        if (s.flipLeft > 0.0f) {
            const float rate = 2.0f * kPi / kFlipSeconds;
            const float turn = std::min(s.flipLeft, rate * t);
            s.flipLeft -= turn;
            rates = {s.flipAxis[0] * turn / std::max(t, 1.0e-4f), rates[1], s.flipAxis[2] * turn / std::max(t, 1.0e-4f)};
        }
        s.q = detail::Turned(s.q, rates, t);
        if (in.mousePitch != 0.0f || in.mouseRoll != 0.0f) {
            s.q = Normalised(Mul(s.q, Mul(AxisAngle(kRight, -in.mousePitch), AxisAngle(kAhead, in.mouseRoll))));
        }
        const float brake = std::clamp(in.down, 0.0f, 1.0f);
        if (brake > 0.0f && s.flipLeft <= 0.0f) {
            // "pulls it level and slows it"
            s.q = Slerp(s.q, Level(YawOf(s.q)), std::min(1.0f, brake * kBrakeLevel * t));
            s.v = Scale(s.v, std::exp(-brake * kBrakeSlow * t));
        }
        if (s.onFloor && throttle <= kArmThrottle) s.q = Slerp(s.q, Level(YawOf(s.q)), std::min(1.0f, 8.0f * t));  // it sits on the floor
        const Vec3 thrust = Scale(Rotate(s.q, kUp), throttle * kThrustMax);
        const float n = dv::Length(s.v);
        Vec3 a = Add(thrust, {0.0f, -kGravity, 0.0f});
        a = dv::AddScaled(a, s.v, -(kAcroDrag * n + kAcroLinearDrag));
        s.v = dv::AddScaled(s.v, a, t);
        s.yaw = YawOf(s.q);
    }
    s.v = detail::Clamp3(s.v, 4000.0f);
    return Move(s, t, box, c, now);
}

/// The FPV camera: in its nose, tilted up (ANGLE 10 degrees, ACRO 25), banking with it.
inline void Camera(const Fpv& s, Flight flight, Vec3& eye, Vec3& target, Vec3& up) {
    const float tilt = flight == Flight::Acro ? kUptiltAcro : kUptiltAngle;
    const Quat cam = Mul(s.q, AxisAngle(kRight, tilt));
    eye = Add(s.at, Rotate(s.q, {0.0f, 2.0f, 8.0f}));
    target = dv::AddScaled(eye, Rotate(cam, kAhead), dv::kDroneLook);
    up = Rotate(cam, kUp);
}
/// The vertical field of view (degrees) that shows `across` degrees across at `aspect` (width / height).
inline float VerticalFov(float across, float aspect) {
    if (!(aspect > 0.1f) || !std::isfinite(aspect)) aspect = 16.0f / 9.0f;
    return 2.0f * std::atan(std::tan(across * 0.5f * kPi / 180.0f) / aspect) * 180.0f / kPi;
}

/// LEVEL's body as the partner sees it: facing its yaw, leaning a little the way it moves (`v` from its last moves).
inline Quat LevelBody(float yaw, const Vec3& v) {
    const Vec3 ahead{std::sin(yaw), 0.0f, std::cos(yaw)}, right = dv::RightOf(yaw);
    const float fwd = std::clamp(Dot(v, ahead) / (dv::kDroneSpeed * dv::kDroneFast), -1.0f, 1.0f);
    const float side = std::clamp(Dot(v, right) / (dv::kDroneSpeed * dv::kDroneFast), -1.0f, 1.0f);
    return FromAngles(yaw, -fwd * kLevelLean, side * kLevelLean);
}

// ---- the stats, the bump ---------------------------------------------------------------------------------------------------
/// "how far you flew, your top speed and your crashes", in the arena.
struct Stats {
    float metres = 0.0f;
    float topKmh = 0.0f;
    int crashes = 0;
    int blasts = 0;
    /// A tick's move (a jump of more than 30 m, a new start, is no flight).
    void Moved(const Vec3& from, const Vec3& to) {
        const float d = dv::Length(dv::Sub(to, from));
        if (std::isfinite(d) && d < 3000.0f) metres += d / 100.0f;
    }
    void Speed(float cmPerSecond) {
        if (std::isfinite(cmPerSecond)) topKmh = std::max(topKmh, std::min(cmPerSecond * 0.036f, 250.0f));
    }
    [[nodiscard]] bool Any() const { return metres >= 1.0f || crashes > 0 || blasts > 0; }
    bool operator==(const Stats&) const = default;
};
/// "DRONE: 412 M FLOWN   TOP 58 KM/H   3 CRASHES" (and "   2 BLASTS" when it blew up)
inline std::string StatsLine(const Stats& s) {
    const int m = static_cast<int>(std::lround(std::max(0.0f, s.metres)));
    const int top = static_cast<int>(std::lround(std::max(0.0f, s.topKmh)));
    const std::string crashes = s.crashes == 0 ? "NO CRASHES" : s.crashes == 1 ? "1 CRASH" : std::to_string(s.crashes) + " CRASHES";
    const std::string blasts = s.blasts <= 0 ? "" : s.blasts == 1 ? "   1 BLAST" : "   " + std::to_string(s.blasts) + " BLASTS";
    return "DRONE: " + std::to_string(m) + " M FLOWN   TOP " + std::to_string(top) + " KM/H   " + crashes + blasts;
}

/// The enemy the drone flies into (`feet` each one's feet): within kBumpAcross across, between kBumpLow and kBumpHigh over its
/// feet; the nearest across. -1: none.
inline int BumpTarget(const Vec3& at, const std::vector<Vec3>& feet) {
    int best = -1;
    float bestD = kBumpAcross;
    for (int i = 0; i < static_cast<int>(feet.size()); ++i) {
        const Vec3& f = feet[static_cast<std::size_t>(i)];
        if (!dv::Finite(f)) continue;
        const float up = at[1] - f[1];
        if (up < kBumpLow || up > kBumpHigh) continue;
        const float d = dv::Across(at, f);
        if (d <= bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}
inline bool BumpReady(double lastBump, double now) { return now - lastBump >= kBumpEvery; }

/// The blast's charge: ready BlastEvery(players) after the last (`lastBlast` -100 before the arena's first: ready), and only
/// in ANGLE and ACRO. `players`: the run's group.
inline bool BlastReady(Flight f, double lastBlast, double now, int players = 2) {
    return IsFpv(f) && now - lastBlast >= BlastEvery(players);
}
/// Seconds until it is charged again (0: ready).
inline double BlastLeft(double lastBlast, double now, int players = 2) {
    return std::max(0.0, BlastEvery(players) - (now - lastBlast));
}
/// The enemies a blast at `at` reaches (`feet` each one's feet): their middles within kBlastRadius.
inline std::vector<int> BlastTargets(const Vec3& at, const std::vector<Vec3>& feet) {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(feet.size()); ++i) {
        const Vec3& f = feet[static_cast<std::size_t>(i)];
        const Vec3 middle{f[0], f[1] + kBlastMiddle, f[2]};
        if (dv::Finite(f) && dv::Length(dv::Sub(middle, at)) <= kBlastRadius) out.push_back(i);
    }
    return out;
}
/// An impact at `at` (a crash, or a flight into an enemy) blows it up: the charge ready and an enemy in reach (a crash with
/// nobody near keeps the charge).
inline bool BlastsAt(Flight f, double lastBlast, double now, const Vec3& at, const std::vector<Vec3>& feet, int players = 2) {
    return BlastReady(f, lastBlast, now, players) && !BlastTargets(at, feet).empty();
}
/// The last blast's age as it travels: tenths of a second, 255 at most (and before the first).
inline std::uint8_t BlastTenths(double lastBlast, double now) {
    const double t = (now - lastBlast) * 10.0;
    return static_cast<std::uint8_t>(std::isfinite(t) ? std::clamp(std::lround(t), 0L, 255L) : 255L);
}
/// A blast the partner's PC hears of now: shown if it is fresh (a pose held back in RE5's queue can bring it late).
inline bool BlastFresh(std::uint8_t tenths) { return tenths <= kBlastFreshTenths; }

/// A flight into an enemy faster than a run (`feet` each one's, `bosses` 1 for a boss): charged (and `blastOn`), it blows up
/// on any of them, a boss too; else the bump, not on a boss (it flies through them), once every kBumpEvery.
enum class Contact { None, Blast, Bump };
struct ContactPick {
    Contact kind = Contact::None;
    int target = -1;  // into `feet`
};
inline ContactPick PickContact(Flight f, double lastBlast, double lastBump, double now, const Vec3& at, const std::vector<Vec3>& feet,
                               const std::vector<char>& bosses, bool blastOn, int players = 2) {
    if (blastOn && BlastReady(f, lastBlast, now, players)) {
        if (const int i = BumpTarget(at, feet); i >= 0) return {Contact::Blast, i};
    }
    if (!BumpReady(lastBump, now)) return {};
    std::vector<Vec3> notBoss;
    std::vector<int> which;
    for (std::size_t k = 0; k < feet.size(); ++k) {
        if (k < bosses.size() && bosses[k]) continue;
        notBoss.push_back(feet[k]);
        which.push_back(static_cast<int>(k));
    }
    const int i = BumpTarget(at, notBoss);
    if (i < 0) return {};
    return {Contact::Bump, which[static_cast<std::size_t>(i)]};
}

// ---- the hints -------------------------------------------------------------------------------------------------------------
/// The keyboard's names for the drone's keys (the KEYS tab's).
struct KeyNames {
    dv::KeyNames base;
    std::string mode = "R", flip = "Q", horn = "H", tip = "WS", turn = "AD";
};
/// The buttons for the drone in `flight` (the camera behind the partner keeps droneview::Hints): the pad's in its DRONE PAD
/// layout or the keyboard's. `partner` false: no PARTNER to switch to.
inline std::vector<dv::Hint> Hints(Flight flight, bool pad, PadLayout layout, const KeyNames& k, bool partner = true) {
    std::vector<dv::Hint> out;
    if (pad) {
        out.push_back({"Y", "PARTNER"});
        out.push_back({"A", "PING"});
        if (flight == Flight::Level) {
            out.insert(out.end(), {{"LS", "FLY"}, {"RS", "TURN"}, {"RT", "UP"}, {"LT", "DOWN"}, {"LB", "FASTER"}});
        } else if (layout == PadLayout::Radio) {
            out.insert(out.end(), {{"LS", flight == Flight::Angle ? "THROTTLE, DOWN, TURN" : "THROTTLE, TURN"}, {"RS", "TILT"}});
            out.push_back({"LT", flight == Flight::Angle ? "DOWN" : "BRAKE"});
        } else {
            out.insert(out.end(), {{"RT", "THROTTLE"}, {"LS", "TILT"}, {"RS", "TURN"}});
            out.push_back({"LT", flight == Flight::Angle ? "DOWN" : "BRAKE"});
        }
        if (flight == Flight::Acro) out.push_back({"B", "FLIP"});
        out.push_back({"D-PAD", "MODE"});
        out.push_back({"X", "HORN"});
    } else {
        out.push_back({k.base.switchKey, "PARTNER"});
        out.push_back({k.base.ping, "PING"});
        if (flight == Flight::Level) {
            out.insert(out.end(), {{k.base.move, "FLY"}, {"MOUSE", "TURN"}, {k.base.up, "UP"}, {k.base.down, "DOWN"}, {k.base.fast, "FASTER"}});
        } else {
            out.insert(out.end(), {{k.base.up, "THROTTLE"}, {"MOUSE", "TILT"}, {k.tip, "TIP"}, {k.turn, "TURN"}});
            out.push_back({k.base.down, flight == Flight::Angle ? "DOWN" : "BRAKE"});
        }
        if (flight == Flight::Acro) out.push_back({k.flip, "FLIP"});
        out.push_back({k.mode, "MODE"});
        out.push_back({k.horn, "HORN"});
    }
    if (!partner) out.erase(out.begin());
    return out;
}

// ---- the message -----------------------------------------------------------------------------------------------------------
inline constexpr std::uint16_t kProtocol = 27;
inline constexpr std::size_t kPacketSize = 92;  // 80 until the blast (RMD2), 2026-12-25
using Packet = std::array<std::uint8_t, kPacketSize>;
using dv::Binding;
inline constexpr double kSendEvery = 1.0 / 15.0;  // "about 15 times a second"
inline constexpr double kGoneAfter = 1.0;         // the partner's PC: no word for a second, the drone is put away

// The poses as RE5's queue to the partner fills (its reliable queue, 8 KB; RE5 drops the partner when it is full): about 15 a
// second while it is nearly empty, 5 a second while it holds a few messages, none past kQueueMost. 2026-12-25, the Deck on
// Wi-Fi as guest: the host flew its drone through arena 1's end, 15 poses a second (92 B each, more than the arena's own
// 652 B a second) went while the queue held up to 1 KB; then the link stalled, the queue reached 8098 of 8192 and the run
// stopped. The poses are a look: fewer of them on a slow link leave its room to the fight's messages.
inline constexpr std::uint32_t kQueueEasy = 256;   // bytes waiting in RE5's queue: up to here, every pose goes
inline constexpr std::uint32_t kQueueMost = 1024;  // past here, none
// In between, about 5 a second: the sender tries every 1/15 s and GetTickCount moves in 10-16 ms steps, so its third try
// after a pose measures 0.187 s to 0.2 s (0.2 here let the fourth go, under 4 a second).
inline constexpr double kSendEveryBusy = 0.18;
/// Whether a pose goes now, with `queued` bytes in RE5's queue to the partner and `sinceSent` seconds since the last that went.
inline bool PoseGoes(std::uint32_t queued, double sinceSent) {
    if (queued > kQueueMost) return false;
    return queued <= kQueueEasy || sinceSent >= kSendEveryBusy;
}
// Per receiving link, the busy-queue timer belongs to the individual pilot. A P2 pose
// sent first on every tick must not take all P3's chances to reach P4.
struct PoseTimers {
    std::array<std::uint32_t, 4> last{};
    bool Due(int pilot, std::uint32_t queued, std::uint32_t now) const {
        if (pilot < 0 || pilot >= 4) return false;
        return PoseGoes(queued, last[pilot] ? (now - last[pilot]) / 1000.0 : 100.0);
    }
    void Sent(int pilot, std::uint32_t now) {
        if (pilot >= 0 && pilot < 4) last[pilot] = now ? now : 1;
    }
};
inline constexpr float kHornHeard = 1500.0f;      // the whine is heard up to 15 m away (the horn too)
inline constexpr float kHornNear = 200.0f;        // ... at its loudest within 2 m
inline constexpr double kHornEvery = 2.0;         // "it would have the ping's 2 s wait"

/// Where the downed player's drone is, from their PC to the partner's.
struct Pose {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = false;
    bool flying = false;         // the drone camera is on: the body is out
    bool crashed = false;
    bool waiting = false;        // ACRO, waiting for the throttle
    Flight flight = Flight::Level;
    std::uint8_t throttle = 0;   // 0..255 (LEVEL: what its speed would take)
    std::uint8_t horns = 0;      // how many times its horn went (a new one: the buzz)
    Vec3 at{};
    Quat q{};                    // a unit turn; as it arrives, four shorts' worth (Travelled)
    std::uint16_t metres = 0;    // the stats
    std::uint8_t topKmh = 0;
    std::uint8_t crashes = 0;
    std::uint8_t bumps = 0;      // how many enemies it flew into (a new one: the host makes the one at bumpAt flinch)
    Vec3 bumpAt{};
    std::uint8_t blasts = 0;     // how many times it blew up (a new one: its explosion at blastAt on the partner's PC)
    std::uint8_t blastTenths = 255;  // the last blast's age (BlastTenths; BlastFresh: shown)
    Vec3 blastAt{};
    // 0 is a direct pose. Only a host can forward another guest's pose to a teammate.
    std::uint8_t relayedSeat = 0;
    bool operator==(const Pose&) const = default;
};
inline bool Valid(const Pose& p) {
    const float n = p.q.x * p.q.x + p.q.y * p.q.y + p.q.z * p.q.z + p.q.w * p.q.w;
    return (!p.relayedSeat || (p.fromHost && p.relayedSeat <= 3)) &&
           p.epoch && p.sequence && static_cast<int>(p.flight) < kFlights && dv::Finite(p.at) && dv::Finite(p.bumpAt) && dv::Finite(p.blastAt) &&
           n > 0.9f && n < 1.1f;
}
// One outbox per receiving guest. Keep only the newest pose per pilot and give the next
// opening to the pilot after the last successful send, even if all senders update together.
struct PoseRelay {
    std::array<Pose, 4> pending{};
    std::array<std::uint32_t, 4> received{};
    int next = 0;

    bool Queue(const Pose& pose, std::uint32_t now) {
        if (!pose.fromHost || !Valid(pose)) return false;
        pending[pose.relayedSeat] = pose;
        received[pose.relayedSeat] = now;
        return true;
    }

    template <class Send>
    void Flush(std::uint64_t epoch, std::uint32_t now, Send send) {
        const int start = next;
        for (int i = 0; i < 4; ++i) {
            const int pilot = (start + i) % 4;
            auto& pose = pending[pilot];
            if (!pose.sequence) continue;
            const auto age = now - received[pilot];
            if (pose.epoch != epoch || age >= 1000u) {
                pose = {};
                continue;
            }
            Pose outgoing = pose;
            outgoing.blastTenths = static_cast<std::uint8_t>(std::min<std::uint32_t>(255, pose.blastTenths + age / 100u));
            if (!send(outgoing)) continue;
            pose = {};
            next = (pilot + 1) % 4;
        }
    }
};

/// The stats as they travel.
inline void PutStats(Pose& p, const Stats& s) {
    p.metres = static_cast<std::uint16_t>(std::clamp(std::lround(s.metres), 0L, 65535L));
    p.topKmh = static_cast<std::uint8_t>(std::clamp(std::lround(s.topKmh), 0L, 255L));
    p.crashes = static_cast<std::uint8_t>(std::clamp(s.crashes, 0, 255));
    p.blasts = static_cast<std::uint8_t>(std::clamp(s.blasts, 0, 255));
}
inline Stats StatsOf(const Pose& p) { return {static_cast<float>(p.metres), static_cast<float>(p.topKmh), p.crashes, p.blasts}; }

namespace detail {
inline std::int16_t Short(float v) { return static_cast<std::int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)); }
inline float FromShort(std::int16_t v) { return static_cast<float>(v) / 32767.0f; }
inline void Write16(std::uint8_t* p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}
inline std::uint16_t Read16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
}  // namespace detail

/// The turn as it travels: four shorts (Pose::q as the partner's PC gets it; Normalised before use).
inline Quat Travelled(const Quat& q) {
    return {detail::FromShort(detail::Short(q.x)), detail::FromShort(detail::Short(q.y)), detail::FromShort(detail::Short(q.z)),
            detail::FromShort(detail::Short(q.w))};
}

/// The wire: 15, the slot, protocol 27, 0, "RMD3", the two challenges, the arena's epoch, the sequence; the direction (1 the
/// host's, 2 the guest's), the flags (1 flying, 2 crashed, 4 waiting; the mode in bits 4-5), the throttle, the horns; the
/// position; the turn (four shorts); the metres, the top speed, the crashes; the bumps, the blasts, the last blast's age, a
/// zero byte, the bump's place, the last blast's place.
/// Decode encodes again and compares.
inline bool Encode(const Binding& b, const Pose& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'D'; p[7] = '3';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.relayedSeat ? static_cast<std::uint8_t>(2 + m.relayedSeat) : m.fromHost ? 1 : 2;
    p[37] = static_cast<std::uint8_t>((m.flying ? 1 : 0) | (m.crashed ? 2 : 0) | (m.waiting ? 4 : 0) | (static_cast<int>(m.flight) << 4));
    p[38] = m.throttle;
    p[39] = m.horns;
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 40 + i * 4, dv::detail::Bits(m.at[i]));
    const std::array<float, 4> parts{m.q.x, m.q.y, m.q.z, m.q.w};  // a unit turn (Valid), as it is: Decode's own encodes the same
    for (std::size_t i = 0; i < 4; ++i) detail::Write16(p.data() + 52 + i * 2, static_cast<std::uint16_t>(detail::Short(parts[i])));
    detail::Write16(p.data() + 60, m.metres);
    p[62] = m.topKmh;
    p[63] = m.crashes;
    p[64] = m.bumps;
    p[65] = m.blasts;
    p[66] = m.blastTenths;
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 68 + i * 4, dv::detail::Bits(m.bumpAt[i]));
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 80 + i * 4, dv::detail::Bits(m.blastAt[i]));
    return true;
}

inline bool Decode(const Binding& b, const Packet& p, Pose& out) {
    using namespace online_inventory;
    if (p[36] < 1 || p[36] > 5) return false;
    if ((p[37] >> 4) >= kFlights || (p[37] & 0xC8) != 0) return false;
    Pose m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = p[36] != 2;
    if (p[36] > 2) m.relayedSeat = static_cast<std::uint8_t>(p[36] - 2);
    m.flying = (p[37] & 1) != 0;
    m.crashed = (p[37] & 2) != 0;
    m.waiting = (p[37] & 4) != 0;
    m.flight = static_cast<Flight>(p[37] >> 4);
    m.throttle = p[38];
    m.horns = p[39];
    for (std::size_t i = 0; i < 3; ++i) m.at[i] = dv::detail::Float(Read32(p.data() + 40 + i * 4));
    std::array<float, 4> parts{};
    for (std::size_t i = 0; i < 4; ++i) parts[i] = detail::FromShort(static_cast<std::int16_t>(detail::Read16(p.data() + 52 + i * 2)));
    m.q = {parts[0], parts[1], parts[2], parts[3]};
    m.metres = detail::Read16(p.data() + 60);
    m.topKmh = p[62];
    m.crashes = p[63];
    m.bumps = p[64];
    m.blasts = p[65];
    m.blastTenths = p[66];
    for (std::size_t i = 0; i < 3; ++i) m.bumpAt[i] = dv::detail::Float(Read32(p.data() + 68 + i * 4));
    for (std::size_t i = 0; i < 3; ++i) m.blastAt[i] = dv::detail::Float(Read32(p.data() + 80 + i * 4));
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the partner's newest pose of this arena (an older or a repeated one changes nothing).
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;
    Pose latest{};
    bool Accept(const Pose& m) {
        if (!Valid(m)) return false;
        if (m.epoch != epoch) {
            *this = {};
            epoch = m.epoch;
        } else if (m.sequence <= sequence) {
            return false;
        }
        sequence = m.sequence;
        latest = m;
        return true;
    }
};

/// The partner's PC: the drone drawn between the poses, catching up with the newest (about a tenth of a second behind); a
/// jump of more than 5 m (a new start) is taken at once.
struct Shown {
    bool on = false;
    Vec3 at{};
    Quat q{};
    void Toward(const Vec3& to, const Quat& turn, double dt) {
        if (!on || dv::Length(dv::Sub(to, at)) > 500.0f) {
            on = true;
            at = to;
            q = Normalised(turn);
            return;
        }
        const float k = 1.0f - std::exp(-12.0f * static_cast<float>(std::clamp(dt, 0.0, 0.25)));
        at = dv::AddScaled(at, dv::Sub(to, at), k);
        q = Slerp(q, turn, k);
    }
};

/// How loud the partner hears the drone at `distance` (cm), 0..1: whole within 2 m, nothing past 15 m.
inline float HeardAt(float distance) {
    if (!std::isfinite(distance) || distance >= kHornHeard) return 0.0f;
    if (distance <= kHornNear) return 1.0f;
    const float k = 1.0f - (distance - kHornNear) / (kHornHeard - kHornNear);
    return k * k;
}

}  // namespace rmre5::dronefly
