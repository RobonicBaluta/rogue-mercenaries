#pragma once

// Drone view (desk drone-view, the ask "Drone view or behind ally camera when downed online"; the user's answers on the
// workshop "Drone view when you're down", 2026-12-23, https://claude.ai/artifact/GyW3FZptj8p3McLpKxk5MP, every pick mine):
//   camera "both": "You start behind your partner. Y switches to the drone and back."
//   follow "chase": "It sits about 3 m behind them, a little higher than the game's camera. The right stick (or the mouse)
//          turns it around them. Let go, and it swings back behind them after 2 s."
//   range  "arena": "Anywhere over the arena's floor, up to 20 m high."
//   ping   "ping": "A (or E, or a left click) marks whatever is in the middle of your screen. That's an enemy, and then the mark
//          follows it, or a spot. Your partner sees the mark with its distance for 5 s and hears a short cue. You can ping once
//          every 2 s at most. It works in both cameras."
//   hud    "strip": "The top line as today. Your partner's name, health and the enemies left are at the bottom left, and the
//          buttons at the bottom right."
// The second read's fixes (2026-12-23): a button held as a screen closes is no press; the drone's walls on both of the
// level's meshes; no floor under it, its height stays; the right stick's own dead zone; PARTNER hidden with no partner.
// Discord "Spectator Mode is on Drugs" (MrPatriot, 0.4.0, 2026-12-24: "weird wall detection and rotates and stops in places
// that are supposedly open space"): the box is the online arena's own map's and takes in both players (another map's held it in
// the open); walls and roofs are the seen mesh's only (the walked one has walls only characters meet), the floor either mesh's;
// the mouse turns it a third as fast.
// Decided on the page without asking: online only; it starts when this PC's player is down for good (the host's fallen seats,
// YOU ARE DOWN) and ends with the arena; the drone flies at about running speed (faster with LB or Shift), stops at walls (the
// game's own segment query), stays half a metre to 20 m above the floor and does nothing in the arena; the camera follows the
// human partner only; the partner's screen changes only by the pings.
//
// Here: which camera is on, the chase camera's turn and swing back, the drone's flight inside the arena's bounds (walls and
// floors asked through Collide), the ping's pick and cooldown, the partner's snap to an enemy, the button hints, and the ping's
// message (protocol 26, "RMD1", bound to the session and the arena as the supply crates' are). No engine, no transport: the
// game's side is drone_view_drive.inc.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "online_inventory_codec.h"

namespace rmre5::droneview {

using Vec3 = std::array<float, 3>;  // engine units (cm), Y up

// ---- what it is made of -------------------------------------------------------------------------------------------------
// Yaw as engine::TurnTo takes it: atan2(x, z), so ahead is (sin yaw, 0, cos yaw) and the screen's right (-cos yaw, 0, sin yaw)
// (the game's right-handed camera, rm::screenfx::LookAtRH).
inline constexpr float kChaseDistance = 320.0f;   // "about 3 m behind them"
inline constexpr float kChasePivot = 150.0f;      // it turns about their shoulders ...
inline constexpr float kChaseLookAhead = 300.0f;  // ... and looks 3 m past them: they stand a little under the middle, which
                                                  // is ahead of them (a ping there marks what they face)
inline constexpr float kChasePitch = 0.30f;       // "a little higher than the game's camera": 17 degrees down on them
inline constexpr float kChaseWallMargin = 30.0f;  // a wall between: the camera this far in front of it
inline constexpr float kChaseNearest = 60.0f;     // ... but never inside their head
inline constexpr double kSwingBackAfter = 2.0;    // "Let go, and it swings back behind them after 2 s"
inline constexpr float kSwingBackRate = 3.0f;     // its swing back, per second
inline constexpr float kFollowRate = 5.0f;        // how fast it comes round behind them as they turn, per second
inline constexpr float kStickTurn = 2.6f;         // radians a second at full stick
inline constexpr float kStickPitch = 1.6f;
inline constexpr float kMouseTurn = 0.0015f;      // radians per mouse count (0.0045 until 2026-12-24: 200 to 400 degrees an inch
                                                  // of a gaming mouse, the view spun at a touch; Discord "Spectator Mode is on
                                                  // Drugs", 1585704936266661909)
inline constexpr float kOrbitPitchMin = -0.45f;   // the turn's height, from kChasePitch: down to level ...
inline constexpr float kOrbitPitchMax = 0.90f;    // ... up to steeply over them
inline constexpr float kDroneSpeed = 500.0f;      // "about running speed", cm a second
inline constexpr float kDroneClimb = 350.0f;
inline constexpr float kDroneFast = 2.5f;         // LB or Shift held
inline constexpr float kDroneFloorGap = 50.0f;    // "half a metre above the floor"
inline constexpr float kDroneCeiling = 2000.0f;   // "up to 20 m high"
inline constexpr float kDroneSettle = 25.0f;      // over 20 m (off a roof's edge, the floor lower): it sinks this much a step
inline constexpr float kDroneFloorSearch = 3000.0f;  // how far down it looks for the floor: none, the arena's edge
inline constexpr float kDroneWallMargin = 40.0f;  // it stops this far short of a wall
inline constexpr float kDronePitchMin = -1.45f, kDronePitchMax = 1.20f;
inline constexpr float kDroneLook = 500.0f;       // its target this far ahead of it
inline constexpr float kAreaMargin = 500.0f;      // past the map's bounds (MapDef::area) by 5 m at most
inline constexpr float kPointsMargin = 1000.0f;   // a map without bounds: 10 m past its spawns and chests
inline constexpr float kStickDead = 0.24f;        // XInput's own dead zone, about (the left stick's, 7849)
inline constexpr float kRightStickDead = 0.265f;  // the right stick's (8689): a stick that drifts a little is no turn
inline constexpr double kPingEvery = 2.0;         // "once every 2 s at most"
inline constexpr double kPingShown = 5.0;         // "for 5 s"
inline constexpr float kPingReach = 6000.0f;      // 60 m
inline constexpr float kPingConeTan = 0.07f;      // an enemy within 4 degrees of the screen's middle ...
inline constexpr float kPingConeMin = 80.0f;      // ... or 80 cm of its line
inline constexpr float kPingSnap = 200.0f;        // the partner's PC: the enemy within 2 m of an enemy ping is it
inline constexpr int kPingSightChecks = 4;        // enemies asked for a line of sight, nearest the middle first
inline constexpr double kPingResendFor = 1.0;     // a ping is sent again for a second (the newest only)
inline constexpr double kPingResendEvery = 0.25;
inline constexpr float kPi = 3.14159265f;

inline float Wrap(float a) {
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a + kPi, 2.0f * kPi);
    if (a < 0.0f) a += 2.0f * kPi;
    return a - kPi;
}
inline Vec3 Ahead(float yaw, float pitch) {
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
}
inline Vec3 RightOf(float yaw) { return {-std::cos(yaw), 0.0f, std::sin(yaw)}; }
inline float Length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
inline float Across(const Vec3& a, const Vec3& b) { return std::hypot(b[0] - a[0], b[2] - a[2]); }
inline Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 AddScaled(const Vec3& a, const Vec3& d, float k) { return {a[0] + d[0] * k, a[1] + d[1] * k, a[2] + d[2] * k}; }
inline bool Finite(const Vec3& v) {
    return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x) && std::fabs(x) < 1.0e7f; });
}

// A stick's axis (-32768..32767) as -1..1, nothing inside the dead zone and full at the edge.
inline float StickAxis(int raw, float dead = kStickDead) {
    const float v = std::clamp(static_cast<float>(raw) / 32767.0f, -1.0f, 1.0f);
    const float a = std::fabs(v);
    if (a <= dead) return 0.0f;
    return std::copysign((a - dead) / (1.0f - dead), v);
}
// A trigger (0..255) as 0..1, past XInput's own threshold.
inline float TriggerAxis(int raw) { return raw <= 30 ? 0.0f : std::min(1.0f, (raw - 30) / 225.0f); }

/// One tick's input, the pad's and the keyboard's together.
struct Input {
    float moveX = 0.0f, moveY = 0.0f;    // the left stick or W A S D: right, ahead (-1..1)
    float turnX = 0.0f, turnY = 0.0f;    // the right stick: right, up (-1..1)
    float mouseX = 0.0f, mouseY = 0.0f;  // the mouse's counts this tick: right, down
    float climb = 0.0f;                  // up less down (-1..1): RT and LT, Space and Ctrl
    bool fast = false;                   // LB or Shift
    bool switchDown = false;             // Y or F held
    bool pingDown = false;               // A, E or the left button held
    bool blocked = false;                // a screen or the pause has the buttons: nothing counts, and a button still held as
                                         // it closes (the A that closed it) is no press
    [[nodiscard]] bool Turning() const { return turnX != 0.0f || turnY != 0.0f || mouseX != 0.0f || mouseY != 0.0f; }
};

// ---- which camera ---------------------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t { Off, Chase, Drone };
inline const char* ModeName(Mode m) { return m == Mode::Chase ? "behind the partner" : m == Mode::Drone ? "the drone" : "off"; }

/// Which camera is on. A button held as it begins is no press (Y held as the player fell does not switch at once).
class View {
public:
    /// Each tick: `down` this PC's player is down for good in an online arena (the host's fallen seats), `partner` the
    /// partner's player is on this PC to follow. True when the camera changed.
    bool Tick(bool down, bool partner, const Input& in) {
        const Mode before = mode_;
        if (!down) {
            mode_ = Mode::Off;
            switchWas_ = pingWas_ = true;
            return before != mode_;
        }
        if (mode_ == Mode::Off) {
            mode_ = partner ? Mode::Chase : Mode::Drone;
            switchWas_ = in.switchDown || in.blocked;
            pingWas_ = in.pingDown || in.blocked;
            return true;
        }
        if (in.blocked) {
            switchWas_ = pingWas_ = true;
            if (mode_ == Mode::Chase && !partner) mode_ = Mode::Drone;
            return before != mode_;
        }
        const bool press = in.switchDown && !switchWas_;
        switchWas_ = in.switchDown;
        if (press) mode_ = mode_ == Mode::Chase || !partner ? Mode::Drone : Mode::Chase;
        else if (mode_ == Mode::Chase && !partner) mode_ = Mode::Drone;  // the partner's player gone from this PC: the drone
        return before != mode_;
    }
    /// A ping's button pressed this tick (not held from before).
    bool PingPressed(const Input& in) {
        if (in.blocked) {
            pingWas_ = true;
            return false;
        }
        const bool press = mode_ != Mode::Off && in.pingDown && !pingWas_;
        pingWas_ = in.pingDown;
        return press;
    }
    [[nodiscard]] Mode mode() const { return mode_; }

private:
    Mode mode_ = Mode::Off;
    bool switchWas_ = true, pingWas_ = true;
};

// ---- behind the partner ---------------------------------------------------------------------------------------------------
/// The chase camera: behind the partner, coming round as they turn; the right stick or the mouse turns it about them, and two
/// seconds after the last turn it swings back.
struct Chase {
    bool started = false;
    float yaw = 0.0f;  // behind whom it sits: the partner's facing, followed
    float yawOffset = 0.0f, pitchOffset = 0.0f;
    double lastTurn = -100.0;

    void Step(float partnerYaw, const Input& in, double dt, double now) {
        dt = std::clamp(dt, 0.0, 0.25);
        if (!started) {
            started = true;
            yaw = Wrap(partnerYaw);
        }
        yaw = Wrap(yaw + Wrap(partnerYaw - yaw) * std::min(1.0f, kFollowRate * static_cast<float>(dt)));
        if (in.Turning()) {
            // Right turns the view right (its yaw down); the stick up looks up (the camera lower), the mouse down looks down.
            yawOffset = Wrap(yawOffset - in.turnX * kStickTurn * static_cast<float>(dt) - in.mouseX * kMouseTurn);
            pitchOffset = std::clamp(pitchOffset - in.turnY * kStickPitch * static_cast<float>(dt) + in.mouseY * kMouseTurn,
                                     kOrbitPitchMin, kOrbitPitchMax);
            lastTurn = now;
        } else if (now - lastTurn >= kSwingBackAfter) {
            const float k = 1.0f - std::exp(-kSwingBackRate * static_cast<float>(dt));
            yawOffset -= yawOffset * k;
            pitchOffset -= pitchOffset * k;
            if (std::fabs(yawOffset) < 1.0e-3f) yawOffset = 0.0f;
            if (std::fabs(pitchOffset) < 1.0e-3f) pitchOffset = 0.0f;
        }
    }
    [[nodiscard]] float ViewYaw() const { return Wrap(yaw + yawOffset); }
    [[nodiscard]] float Elevation() const { return kChasePitch + pitchOffset; }
    /// What it turns about: the partner's shoulders (`feet` their position); the wall check looks from here to the eye.
    static Vec3 Pivot(const Vec3& feet) { return {feet[0], feet[1] + kChasePivot, feet[2]}; }
    /// Where it looks from and at, before the wall check.
    void Place(const Vec3& feet, Vec3& eye, Vec3& target) const {
        const Vec3 pivot = Pivot(feet);
        eye = AddScaled(pivot, Ahead(ViewYaw(), -Elevation()), -kChaseDistance);
        target = AddScaled(pivot, Vec3{std::sin(ViewYaw()), 0.0f, std::cos(ViewYaw())}, kChaseLookAhead);
    }
};

/// A wall between the partner and the camera, hit at `hit`: the camera in front of it (kChaseWallMargin), never nearer
/// them than kChaseNearest.
inline Vec3 PullIn(const Vec3& target, const Vec3& eye, const Vec3& hit, float margin = kChaseWallMargin) {
    const Vec3 d = Sub(eye, target);
    const float length = Length(d);
    if (length < 1.0f) return eye;
    const float keep = std::max(kChaseNearest, Length(Sub(hit, target)) - margin);
    if (keep >= length) return eye;
    return AddScaled(target, d, keep / length);
}

// ---- the drone ------------------------------------------------------------------------------------------------------------
/// Where the drone may be across the floor.
struct Box {
    float minX = -1.0e7f, minZ = -1.0e7f, maxX = 1.0e7f, maxZ = 1.0e7f;
    [[nodiscard]] bool Holds(float x, float z) const { return x >= minX && x <= maxX && z >= minZ && z <= maxZ; }
    void Keep(float& x, float& z) const {
        x = std::clamp(x, minX, maxX);
        z = std::clamp(z, minZ, maxZ);
    }
    /// Wider, to take in (x, z) and `margin` round it.
    void Take(float x, float z, float margin = 0.0f) {
        minX = std::min(minX, x - margin);
        maxX = std::max(maxX, x + margin);
        minZ = std::min(minZ, z - margin);
        maxZ = std::max(maxZ, z + margin);
    }
};
/// The map's own bounds (MapDef::area), kAreaMargin wider.
inline Box BoxOfArea(const std::array<double, 3>& min, const std::array<double, 3>& max) {
    return {static_cast<float>(min[0]) - kAreaMargin, static_cast<float>(min[2]) - kAreaMargin,
            static_cast<float>(max[0]) + kAreaMargin, static_cast<float>(max[2]) + kAreaMargin};
}
/// A map without bounds: its spawns, chests and starts, kPointsMargin wider; none, `around` and 40 m each way.
inline Box BoxOfPoints(const std::vector<std::array<double, 3>>& points, const Vec3& around) {
    if (points.empty()) return {around[0] - 4000.0f, around[2] - 4000.0f, around[0] + 4000.0f, around[2] + 4000.0f};
    Box b{1.0e7f, 1.0e7f, -1.0e7f, -1.0e7f};
    for (const auto& p : points) {
        b.minX = std::min(b.minX, static_cast<float>(p[0]));
        b.maxX = std::max(b.maxX, static_cast<float>(p[0]));
        b.minZ = std::min(b.minZ, static_cast<float>(p[2]));
        b.maxZ = std::max(b.maxZ, static_cast<float>(p[2]));
    }
    // Where the camera is starts inside it, whatever the points say.
    b.minX = std::min(b.minX, around[0]) - kPointsMargin;
    b.maxX = std::max(b.maxX, around[0]) + kPointsMargin;
    b.minZ = std::min(b.minZ, around[2]) - kPointsMargin;
    b.maxZ = std::max(b.maxZ, around[2]) + kPointsMargin;
    return b;
}
/// The box widened to take in where the players stand, `margin` round each: a map's bounds or points that leave out where
/// someone is are not the arena's edge there (another map's points held the drone in the middle of Public Assembly, Discord
/// "Spectator Mode is on Drugs", 1585704936266661909, 2026-12-24).
inline Box TakingIn(Box box, const std::vector<Vec3>& players, float margin) {
    for (const Vec3& p : players) {
        if (Finite(p)) box.Take(p[0], p[2], margin);
    }
    return box;
}

/// The floor under the drone from the two meshes' hits looking down (`y` its height): the higher of them, but a seen surface
/// above the drone is over it (an awning's underside), not its floor: taken as one, the drone could neither climb (the roof
/// check met the underside) nor sink (the floor's gap held it). The walked mesh's is looked for from a little above, as
/// before (a ramp ahead a little higher than the drone is its floor).
inline std::optional<float> FloorOf(std::optional<float> walked, std::optional<float> seen, float y) {
    if (seen && *seen > y) seen.reset();
    if (walked && seen) return std::max(*walked, *seen);
    return walked ? walked : seen;
}

/// The level, as the drone asks it (the game's segment query on the adapter's side: walls and roofs as they are seen, the
/// floor on either of the level's meshes).
struct Collide {
    /// True when the segment from `from` to `to` meets a wall, a roof or a floor; `hit` where.
    std::function<bool(const Vec3& from, const Vec3& to, Vec3& hit)> blocked;
    /// The floor under (x, z), looking down from height y (from a little above it) as far as kDroneFloorSearch; false: none.
    std::function<bool(float x, float y, float z, float& floorY)> floor;
};

struct FlyResult {
    Vec3 at{};
    bool wall = false;     // a wall stopped it (or slid it along)
    Vec3 hit{};            // ... where it met it first (the log's)
    bool edge = false;     // no floor under where it went, or the arena's bounds: it stayed
    bool bounds = false;   // ... the bounds (the box) held it
    bool floorSeen = false;
    float floorY = 0.0f;   // the floor under it (floorSeen)
};

/// One step of the drone from `from` toward `want`: inside `box`, short of walls (sliding along one), only over a floor, and
/// between kDroneFloorGap and kDroneCeiling above it, under any roof.
inline FlyResult Fly(const Vec3& from, const Vec3& want, const Box& box, const Collide& c) {
    FlyResult r;
    r.at = from;
    Vec3 to = want;
    if (!box.Holds(to[0], to[2])) r.edge = r.bounds = true;
    box.Keep(to[0], to[2]);
    // Across, at its own height: a wall stops it short; it then slides along it (each of the two ways alone, the longer).
    const auto across = [&](float x, float z, bool& hitWall) {
        Vec3 goal{x, from[1], z};
        Vec3 hit{};
        hitWall = false;
        if (c.blocked && Across(from, goal) > 0.5f && c.blocked(from, goal, hit)) {
            hitWall = true;
            if (!r.wall) r.hit = hit;
            const float planned = Across(from, goal);
            const float keep = std::max(0.0f, Across(from, hit) - kDroneWallMargin);
            const float k = planned > 0.0f ? std::min(1.0f, keep / planned) : 0.0f;
            goal = {from[0] + (goal[0] - from[0]) * k, from[1], from[2] + (goal[2] - from[2]) * k};
        }
        return goal;
    };
    Vec3 pos = from;
    const float planned = Across(from, to);
    if (planned > 0.5f) {
        bool wall = false;
        Vec3 next = across(to[0], to[2], wall);
        if (wall) {
            r.wall = true;
            bool wx = false, wz = false;
            const Vec3 alongX = across(to[0], from[2], wx), alongZ = across(from[0], to[2], wz);
            for (const Vec3& slide : {alongX, alongZ}) {
                if (Across(from, slide) > Across(from, next)) next = slide;
            }
        }
        float floorY = 0.0f;
        if (Across(from, next) > 0.5f) {
            // Over a floor no more than 20 m under it (kDroneCeiling): off a ledge over a deeper drop it would sink there and
            // could not climb back over the ledge (walls are the seen mesh's since 2026-12-24, so the walked one's unseen
            // walls no longer keep it from the edge).
            if (c.floor && c.floor(next[0], from[1], next[2], floorY) && floorY >= from[1] - kDroneCeiling) {
                pos[0] = next[0];
                pos[2] = next[2];
            } else {
                r.edge = true;  // nothing under it there (or far below): the arena ends
            }
        }
    }
    // Up and down: between the floor under it and 20 m above it, a roof or the floor stopping it short. No floor under it (a
    // camera that began over none): its height stays, so it never climbs or sinks without a limit. Over 20 m (the floor lower,
    // off a roof's edge): it sinks there kDroneSettle a step, not all at once.
    float y = from[1];
    float floorY = 0.0f;
    if (c.floor && c.floor(pos[0], std::max(pos[1], from[1]), pos[2], floorY)) {
        r.floorSeen = true;
        r.floorY = floorY;
        const float top = floorY + kDroneCeiling;
        y = std::max(to[1], floorY + kDroneFloorGap);
        if (y > top) y = std::max(top, std::min(y, from[1] - kDroneSettle));
    }
    if (std::fabs(y - from[1]) > 0.1f && c.blocked) {
        const Vec3 a{pos[0], from[1], pos[2]}, b{pos[0], y, pos[2]};
        Vec3 hit{};
        if (c.blocked(a, b, hit)) {
            if (!r.wall) r.hit = hit;
            r.wall = true;
            y = y > from[1] ? std::max(from[1], hit[1] - kDroneWallMargin) : std::min(from[1], hit[1] + kDroneWallMargin);
        }
    }
    pos[1] = y;
    r.at = pos;
    return r;
}

/// The drone: where it is and where it looks.
struct Drone {
    Vec3 at{};
    float yaw = 0.0f, pitch = 0.0f;
    /// It starts where the camera was, looking the same way.
    void Start(const Vec3& eye, const Vec3& target) {
        at = eye;
        const Vec3 d = Sub(target, eye);
        yaw = std::hypot(d[0], d[2]) > 1.0f ? std::atan2(d[0], d[2]) : 0.0f;
        pitch = std::clamp(std::atan2(d[1], std::max(1.0f, std::hypot(d[0], d[2]))), kDronePitchMin, kDronePitchMax);
    }
    void Turn(const Input& in, double dt) {
        const float t = static_cast<float>(std::clamp(dt, 0.0, 0.25));
        yaw = Wrap(yaw - in.turnX * kStickTurn * t - in.mouseX * kMouseTurn);
        pitch = std::clamp(pitch + in.turnY * kStickPitch * t - in.mouseY * kMouseTurn, kDronePitchMin, kDronePitchMax);
    }
    /// Where the input would take it this tick (before the level has its say): across the floor the way it looks, up and down.
    [[nodiscard]] Vec3 Wanted(const Input& in, double dt) const {
        const float t = static_cast<float>(std::clamp(dt, 0.0, 0.25));
        const float boost = in.fast ? kDroneFast : 1.0f;
        float mx = std::clamp(in.moveX, -1.0f, 1.0f), my = std::clamp(in.moveY, -1.0f, 1.0f);
        const float m = std::hypot(mx, my);
        if (m > 1.0f) {
            mx /= m;
            my /= m;
        }
        const Vec3 ahead{std::sin(yaw), 0.0f, std::cos(yaw)}, right = RightOf(yaw);
        Vec3 out = at;
        for (int i = 0; i < 3; i += 2) out[static_cast<std::size_t>(i)] += (ahead[static_cast<std::size_t>(i)] * my + right[static_cast<std::size_t>(i)] * mx) * kDroneSpeed * boost * t;
        out[1] += std::clamp(in.climb, -1.0f, 1.0f) * kDroneClimb * boost * t;
        return out;
    }
    [[nodiscard]] Vec3 Target() const { return AddScaled(at, Ahead(yaw, pitch), kDroneLook); }
};

// ---- pings ----------------------------------------------------------------------------------------------------------------
enum class PingKind : std::uint8_t { None = 0, Enemy = 1, Spot = 2 };

/// The enemy nearest the screen's middle (`dir` from `eye`, a unit vector): ahead, within kPingReach, within the cone; those
/// nearest the middle asked first whether the camera sees them (`visible`, at most kPingSightChecks). Its index, or -1.
inline int PickEnemy(const Vec3& eye, const Vec3& dir, const std::vector<Vec3>& enemies, const std::function<bool(int)>& visible) {
    struct Near {
        int index;
        float angle;
    };
    std::vector<Near> ahead;
    for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
        const Vec3 d = Sub(enemies[static_cast<std::size_t>(i)], eye);
        const float along = d[0] * dir[0] + d[1] * dir[1] + d[2] * dir[2];
        if (along <= 50.0f || along > kPingReach) continue;
        const Vec3 off = AddScaled(d, dir, -along);
        const float side = Length(off);
        if (side > std::max(kPingConeMin, along * kPingConeTan)) continue;
        ahead.push_back({i, side / along});
    }
    std::sort(ahead.begin(), ahead.end(), [](const Near& a, const Near& b) { return a.angle < b.angle; });
    for (std::size_t k = 0; k < ahead.size() && k < static_cast<std::size_t>(kPingSightChecks); ++k) {
        if (!visible || visible(ahead[k].index)) return ahead[k].index;
    }
    return -1;
}

/// The partner's PC: the enemy an enemy ping is about, the nearest within kPingSnap of where it was; -1 none.
inline int Snap(const Vec3& at, const std::vector<Vec3>& enemies) {
    int best = -1;
    float bestD = kPingSnap;
    for (int i = 0; i < static_cast<int>(enemies.size()); ++i) {
        const float d = Length(Sub(enemies[static_cast<std::size_t>(i)], at));
        if (d <= bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

inline bool PingReady(double lastPing, double now) { return now - lastPing >= kPingEvery; }
inline bool PingShown(double since, double now) { return since >= 0.0 && now >= since && now - since < kPingShown; }

// ---- the button hints -----------------------------------------------------------------------------------------------------
struct Hint {
    std::string button;  // "Y", "RS", "F", "MOUSE"
    std::string label;   // "DRONE", "PING"
};
/// The keyboard's keys as the KEYS tab names them.
struct KeyNames {
    std::string switchKey = "F", ping = "E", up = "SPACE", down = "CTRL", fast = "SHIFT", move = "WASD";
};
/// What the strip's corner shows: the pad's buttons or the keyboard's, for the camera that is on. `partner` false (their
/// player not on this PC): the drone has no PARTNER to switch to.
inline std::vector<Hint> Hints(Mode mode, bool pad, const KeyNames& k, bool partner = true) {
    if (mode == Mode::Off) return {};
    const bool drone = mode == Mode::Drone;
    std::vector<Hint> out;
    if (pad) {
        if (!drone) return {{"Y", "DRONE"}, {"A", "PING"}, {"RS", "TURN"}};
        out = {{"Y", "PARTNER"}, {"A", "PING"}, {"LS", "FLY"}, {"RS", "TURN"}, {"RT", "UP"}, {"LT", "DOWN"}, {"LB", "FASTER"}};
    } else {
        if (!drone) return {{k.switchKey, "DRONE"}, {k.ping, "PING"}, {"MOUSE", "TURN"}};
        out = {{k.switchKey, "PARTNER"}, {k.ping, "PING"}, {k.move, "FLY"}, {"MOUSE", "TURN"}, {k.up, "UP"}, {k.down, "DOWN"},
               {k.fast, "FASTER"}};
    }
    if (!partner) out.erase(out.begin());
    return out;
}

// ---- the message ----------------------------------------------------------------------------------------------------------
inline constexpr std::uint16_t kProtocol = 26;
inline constexpr std::size_t kPacketSize = 52;
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

/// A ping from the downed player's PC to the partner's.
struct Ping {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = false;
    PingKind kind = PingKind::None;
    Vec3 at{};                   // the enemy's chest or the spot
    std::uint8_t relayedSeat = 0;  // 0 direct, 1..3 guest whose action the host forwards
    bool operator==(const Ping&) const = default;
};
inline bool Valid(const Ping& p) {
    if (p.relayedSeat && (!p.fromHost || p.relayedSeat >= 4)) return false;
    return p.epoch && p.sequence && (p.kind == PingKind::Enemy || p.kind == PingKind::Spot) && Finite(p.at);
}

// Every pilot owns one independently expiring marker. A retry never moves it back from
// the tracked enemy to the position in the original packet or resets its lifetime.
struct TeamMarks {
    struct Mark {
        std::uint32_t sequence = 0;
        double since = -1.0;
        std::uintptr_t unit = 0;
        Vec3 at{};
    };
    std::uint64_t epoch = 0;
    std::array<Mark, 4> marks{};

    void Begin(std::uint64_t arena) {
        if (arena != epoch) { epoch = arena; marks = {}; }
    }
    bool Hear(int seat, const Ping& ping, double now) {
        if (seat < 0 || seat >= 4 || ping.epoch != epoch || ping.sequence <= marks[seat].sequence) return false;
        marks[seat] = {ping.sequence, now, 0, ping.at};
        return true;
    }
    bool Visible(std::uint64_t arena, double now) const {
        if (!arena || epoch != arena) return false;
        return std::any_of(marks.begin(), marks.end(), [now](const Mark& m) { return PingShown(m.since, now); });
    }
};

namespace detail {
inline std::uint32_t Bits(float v) {
    std::uint32_t b = 0;
    std::memcpy(&b, &v, sizeof(b));
    return b;
}
inline float Float(std::uint32_t b) {
    float v = 0.0f;
    std::memcpy(&v, &b, sizeof(v));
    return v;
}
}  // namespace detail

/// The wire: 15, the slot, protocol 26, 0, "RMD1", the two challenges, the arena's epoch, the sequence; the direction (1 the
/// host's, 2 the guest's), the kind (1 an enemy, 2 a spot), zero, relay seat, the position. Decode encodes again and compares.
inline bool Encode(const Binding& b, const Ping& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'D'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.fromHost ? 1 : 2;
    p[39] = m.relayedSeat;
    p[37] = static_cast<std::uint8_t>(m.kind);
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 40 + i * 4, detail::Bits(m.at[i]));
    return true;
}

inline bool Decode(const Binding& b, const Packet& p, Ping& out) {
    using namespace online_inventory;
    if (p[36] != 1 && p[36] != 2) return false;
    Ping m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = p[36] == 1;
    m.kind = static_cast<PingKind>(p[37]);
    m.relayedSeat = p[39];
    for (std::size_t i = 0; i < 3; ++i) m.at[i] = detail::Float(Read32(p.data() + 40 + i * 4));
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the partner's newest ping of this arena (an older or a repeated one changes nothing).
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;
    Ping latest{};
    bool Accept(const Ping& m) {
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

}  // namespace rmre5::droneview
