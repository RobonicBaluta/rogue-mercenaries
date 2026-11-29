// The very last enemy of an arena (2026-11-29, the user: "lately there's always 1 enemy left that you can't find"; the
// Deck's 27 Nov logs: 7 of 11 arenas sat 70 to 104 s at one enemy, a Licker 8 to 15 m away "in his sight" never moved and
// finished after 92 s). It is pulled nearer once when far and unhurt for a while, then finished; and anywhere, unhurt for
// kLoneGiveUpSeconds, it is finished (an enemy that can be found and reached gets hurt in a minute; the last-enemy markers
// show it after kMarkLastQuiet). Finishing is invisible; teleports in sight were the complaint (2026-11-04, 2026-11-18).
#pragma once

namespace rmre5 {

constexpr double kLoneFarSeconds = 20.0;     // the very last enemy, unhurt this long and ...
constexpr float kLoneFar = 1500.0f;          // ... this far away (or 8 m away on another floor), is pulled in
constexpr float kLoneOtherFloorFar = 800.0f;
constexpr double kLoneQuietSeconds = 40.0;   // ... or unhurt this long and not near
constexpr float kLoneNear = 1000.0f;
constexpr double kLonePullEvery = 20.0;      // seconds between two steps (30 until 2026-11-29)
constexpr int kMaxLonePulls = 1;             // then, still far and unhurt, it is finished (2 until 2026-11-29)
constexpr double kLoneGiveUpSeconds = 60.0;  // unhurt this long anywhere: finished

enum class LoneStep { Wait, Pull, Finish };

// `unhurt`: seconds since it was last hurt (or since it became the last one, or since its last pull); `away`: units to the
// nearest player; `pulls`: pulls so far (a try with no point out of sight counts); `sinceStep`: seconds since the last pull.
inline LoneStep LastEnemyStep(double unhurt, float away, bool otherFloor, int pulls, double sinceStep) {
    if (unhurt >= kLoneGiveUpSeconds) return LoneStep::Finish;
    const bool distant = (unhurt > kLoneFarSeconds && (away > kLoneFar || (otherFloor && away > kLoneOtherFloorFar))) ||
                     (unhurt > kLoneQuietSeconds && away > kLoneNear);
    if (!distant || sinceStep < kLonePullEvery) return LoneStep::Wait;
    return pulls >= kMaxLonePulls ? LoneStep::Finish : LoneStep::Pull;
}

}  // namespace rmre5
