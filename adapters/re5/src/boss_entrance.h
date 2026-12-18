// The boss Jill's entrance (Discord #bug-reports "jill static in boss fight", raidmoderev2, 0.3.9b, 2026-12-17 23:16): her
// entrance, cEm84ActAppear, is the story's leap off the Monarch Room's balcony. Its motion (em84act 0x28, 223 frames: the "come
// here" wave, then a back flip) carries her root 5.5 m straight back and 6.5 m down; on a floor the floor stops the drop and
// she lands about 3.7 m behind where she stood (the tester's other entrances: 3.7 m in 4.2 s each). Its update (0x00947240)
// waits for that landing (the unit's +0x115C & 3) before its landing motion and her Wait. Spawned facing the player on the
// corridor point (1195, 1, -190), she flipped back past the floor's edge, dropped the whole 6.5 m (to -649), and waited for a
// landing that never came: the stuck rescue moved her back onto the floor 12 s in and she stood there in her entrance for
// three minutes, never attacking, never hurt, until the RUN card ended the arena.
//
// So a boss with such an entrance faces, as it spawns, a way with floor along that path behind it (the player's way first,
// then turned further and further from it); and the boss Jill still in her entrance well past its length is put back where
// she was placed if she fell under it, and handed to her brain (her Wait), as her entrance ends itself.
// Nightmare Jill's clone (uEm83) has an entrance too (cEm83ActAppear, em83act 0x32: 5.65 m straight back, no drop); it ends
// with its motion, not on a landing, so it never stands stuck, but it can slide off an edge: it faces the same way.
#pragma once

#include <cmath>
#include <optional>
#include <string_view>

namespace rmre5::bossentrance {

/// A boss class's entrance: how far behind it the floor has to reach, and the checks along it.
struct Entrance {
    std::string_view cls;
    float reach;  // engine units behind it the floor is needed to
    float step;   // a floor check this far apart along it
};

/// The boss Jill lands about 3.7 m back (her root comes back down to the floor's height there): the floor to 4 m. The clone
/// slides the whole 5.65 m. Eight checks each, so a gap narrower than a step can slip between them only.
inline constexpr Entrance kEntrances[] = {{"uEm84", 400.0f, 50.0f}, {"uEm83", 560.0f, 70.0f}};

inline const Entrance* EntranceOf(std::string_view cls) {
    for (const Entrance& e : kEntrances) {
        if (e.cls == cls) return &e;
    }
    return nullptr;
}

inline constexpr float kPi = 3.14159265358979f;
inline constexpr int kTurns = 12;  // 30 degrees apart: the player's way, then +-30, +-60 ... 180

/// The nth way to try (n from 0 to kTurns - 1): `towards` first, then 30 degrees either side, further each time, 180 last.
inline float Turned(float towards, int n) {
    const int k = (n + 1) / 2;
    const float side = (n % 2 == 1) ? 1.0f : -1.0f;
    float f = towards + side * static_cast<float>(k) * (kPi / 6.0f);
    while (f > kPi) f -= 2.0f * kPi;
    while (f <= -kPi) f += 2.0f * kPi;
    return f;
}

/// The way it faces: the first of the turns with floor all along its entrance behind it. `floorBehind(x, z)` says whether
/// there is a floor at (x, z) within a step of its feet. Facing f looks along (sin f, cos f) (director.h SpawnSpec::facing),
/// so its entrance goes along (-sin f, -cos f). nullopt: no way has the floor.
template <class FloorBehind>
std::optional<float> PickFacing(const Entrance& e, float x, float z, float towards, FloorBehind floorBehind, int* turnsTried = nullptr) {
    for (int n = 0; n < kTurns; ++n) {
        if (turnsTried) *turnsTried = n + 1;
        const float f = Turned(towards, n);
        const float bx = -std::sin(f), bz = -std::cos(f);
        bool floor = true;
        for (float d = e.step; floor && d <= e.reach + 0.5f; d += e.step) floor = floorBehind(x + bx * d, z + bz * d);
        if (floor) return f;
    }
    return std::nullopt;
}

/// Degrees between two facings (0..180), for the log.
inline float DegreesApart(float a, float b) {
    float d = std::fabs(a - b);
    while (d > 2.0f * kPi) d -= 2.0f * kPi;
    if (d > kPi) d = 2.0f * kPi - d;
    return d * 180.0f / kPi;
}

// ---- Her entrance overdue -------------------------------------------------------------------------------------------------
/// Her entrance takes about 4.3 s (the tester's: 4.23, 4.25, 4.26 s from cEm84ActAppear to her next action); past this, with
/// the world running and her motion playing, it waits for a landing that is not coming. Her motion held (the mod's HoldStill:
/// a Wesker's transformation scene holds every enemy 4 s, a big Uroboros hit 0.7 s; the game's own freezes) is not counted.
inline constexpr double kOverdue = 7.0;

/// The seconds a tick adds to her entrance: none while the world is paused or her body's motion is held (layer 0 at speed 0),
/// and at most half a second for one tick (a hitch is no time she played).
inline double LiveSeconds(double dt, bool paused, float motionSpeed) {
    if (paused || !(motionSpeed > 0.0f) || !(dt > 0.0)) return 0.0;
    return dt < 0.5 ? dt : 0.5;
}
/// Fallen under the point she was placed at by more than this: put back there first (her drop is 6.5 m).
inline constexpr float kUnder = 250.0f;
/// Her Wait refused: asked again this often, this many times.
inline constexpr double kRetry = 1.0;
inline constexpr int kTries = 5;

/// The boss Jill's entrance: "cEm84ActAppear".
inline bool InEntrance(std::string_view action) { return action == "cEm84ActAppear"; }

/// What to do with her entrance: nothing yet, or end it (handing her to her Wait), after putting her back on her floor first
/// when she fell under it.
enum class Step { Wait, End, PutBackAndEnd };

/// `live`: the seconds of her entrance with the world running; `y`, `placedY`: her height and the point she was placed at
/// (spawned, or moved by a rescue) when known; `tries`: her Wait asked for so far, `sinceTry`: seconds since the last ask.
inline Step Next(double live, bool placedKnown, float y, float placedY, int tries, double sinceTry) {
    if (live < kOverdue || tries >= kTries || (tries > 0 && sinceTry < kRetry)) return Step::Wait;
    return placedKnown && y < placedY - kUnder ? Step::PutBackAndEnd : Step::End;
}

}  // namespace rmre5::bossentrance
