// A style stage's missions (the user's Style Missions Workshop answers, 2026-12-02,
// https://claude.ai/artifact/VeiAyTmKiX1aQiLRnQhKWy): one mission at a time, 30 seconds on and 5 off, the first 10 seconds
// into the stage (three a 120-second stage; 20 on and 10 off until 2026-12-03, the user: "they go away too fast, you don't
// have time to complete"); only ones the player can finish come up; done, the style gauge jumps a letter
// and pays points times the letter's multiplier, each mission in a row a quarter more (up to x2); missed, nothing is lost
// but the streak; the counts grow through the run; each player has their own. configs/missions.json holds the list and
// the numbers; the run controller keeps a seat's state in its arena (ArenaMetrics::missions).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rm {

enum class MissionKind {
    Kills,      // `count` kills of the mission's sort (MissionDef::melee: melee only)
    Category,   // `count` kills with one gun type the player carries ({category})
    Mixed,      // kills with `count` different kinds (melee is one)
    Chain,      // `count` kills, each within chain_seconds of the last
    Untouched,  // `count` kills without being hit (a hit fails it)
    Big,        // `count` elites or big ones
    Double,     // `count` times two kills within double_seconds
    Frozen,     // `count` frozen enemies killed (a Cryo gun carried)
    Element,    // `count` kills with an elemental gun (one carried)
    Edge,       // `count` kills under edge_fraction of the health (offered that low)
    Climb,      // the gauge at climb_letter (offered below it)
    Headshots,  // `count` headshot kills
    Behind,     // `count` melee kills from behind
    Showboat,   // `count` times a melee kill, then a taunt within showboat_seconds
    Knee,       // `count` melee kills of an enemy shot in the leg within knee_seconds
    Combo,      // in order: a melee kill, a headshot kill, a taunt (`count` times)
    Grenade,    // `count` times two kills with one grenade (within double_seconds)
};

struct MissionDef {
    std::string id;    // "m.closeup"
    std::string name;  // "Close and Personal"
    std::string ask;   // "{n} melee kills": {n} the count, {category} the gun type
    MissionKind kind = MissionKind::Kills;
    int count_first = 1;  // stage 1's count
    int count_last = 1;   // the last stage's (the stages between in a straight line)
    double weight = 1.0;
    bool melee = false;  // Kills: only melee kills
};

struct MissionsConfig {
    bool enabled = false;
    double first_at = 10.0;  // seconds into the stage of the first
    double length = 30.0;    // each one's time
    double gap = 5.0;        // between two
    // Guns a gun type mission never asks for (weapons.json ids): the rocket launcher's one shot an arena asked "4 kills with
    // a launcher" of HUNK twice in one stage (the user's style run on the Deck, 2026-12-03).
    std::vector<std::string> category_skip;
    int letters = 1;         // gauge letters a done mission adds
    int points = 300;        // times the gauge letter's multiplier
    double streak_step = 0.25;
    double streak_max = 2.0;
    double chain_seconds = 3.0;
    double double_seconds = 0.5;
    double edge_fraction = 1.0 / 3.0;
    double showboat_seconds = 3.0;
    double knee_seconds = 4.0;
    int climb_letter = 3;  // A
    std::vector<MissionDef> missions;

    [[nodiscard]] const MissionDef* Find(std::string_view id) const;
};

/// What a seat can do when a mission is drawn: only missions it can finish come up.
struct MissionContext {
    std::vector<std::string> categories;  // the gun types it carries (WeaponCategoryName)
    bool cryo = false;                    // a Cryo gun carried
    bool element = false;                 // any elemental gun carried
    double hp_fraction = 1.0;
    bool big_alive = false;  // an elite or a big one on the field
    int letter = 0;          // the gauge's letter
    int stage = 1;
    int stages = 6;
};

/// One kill as a mission sees it.
struct MissionKill {
    double now = 0.0;
    std::string kind;  // "melee" or the gun's type
    bool melee = false;
    bool big = false;
    bool frozen = false;
    bool elemental = false;
    bool headshot = false;
    bool behind = false;
    bool knee = false;
    bool grenade = false;
    double hp_fraction = 1.0;
};

/// A seat's missions in a stage.
struct MissionState {
    int slot = -1;     // the slot last drawn (MissionSlot::index)
    std::string id;    // the mission under way or last ("" none yet)
    std::string name;
    std::string text;      // its ask, the count filled in
    std::string category;  // a Category mission's gun type
    int target = 0;
    int progress = 0;
    double started = 0.0;
    double ends = 0.0;
    bool done = false;
    bool failed = false;
    double done_at = -100.0;
    double failed_at = -100.0;
    double last_kill = -100.0;       // Chain, Double, Grenade: the last kill; Showboat: the last melee kill
    std::vector<std::string> kinds;  // Mixed
    int step = 0;                    // Combo: 0 melee kill next, 1 headshot kill, 2 taunt
    // The stage's tally.
    int given = 0;
    int finished = 0;
    int streak = 0;  // done in a row
    std::int64_t points = 0;
    std::int64_t last_points = 0;  // the last done one's
    [[nodiscard]] bool Open(double now) const { return !id.empty() && !done && !failed && now < ends; }
};

namespace missions {

/// A mission's count at `stage` of `stages`: count_first to count_last in a straight line.
int CountFor(const MissionDef& m, int stage, int stages);
/// Its ask with the count and the gun type filled in.
std::string Text(const MissionDef& m, int count, std::string_view category);
/// The pay's multiplier with `streak` missions done in a row before it: 1 + streak_step each, up to streak_max.
double StreakMult(const MissionsConfig& c, int streak);

struct MissionSlot {
    int index = -1;  // -1 before the first
    bool active = false;
    double start = 0.0;
    double end = 0.0;
};
/// The slot at `t` seconds into a stage of `stage_seconds`: index 0 from first_at, each length + gap long; a slot that
/// would end after the stage does not start.
MissionSlot SlotAt(const MissionsConfig& c, double t, double stage_seconds);

/// Whether `m` can be finished in `ctx`.
bool Possible(const MissionsConfig& c, const MissionDef& m, const MissionContext& ctx);
/// The mission for a slot: by `seed` and the slot, among the possible ones but `previous` (weights), and for a Category
/// one its gun type (`category`). Null when none is possible.
const MissionDef* Draw(const MissionsConfig& c, const MissionContext& ctx, std::uint64_t seed, int slot, std::string_view previous,
                       std::string* category);

/// Starts `m` in `s` for the slot (the tally kept).
void Start(MissionState& s, const MissionDef& m, int slot, int count, std::string_view category, double start, double end);
/// The events: each true when the mission just got done (progress at target).
bool OnKill(const MissionsConfig& c, MissionState& s, const MissionDef& m, const MissionKill& k);
/// A hit taken: an Untouched mission fails.
void OnHit(MissionState& s, const MissionDef& m, double now);
bool OnTaunt(const MissionsConfig& c, MissionState& s, const MissionDef& m, double now);
bool OnLetter(const MissionsConfig& c, MissionState& s, const MissionDef& m, int letter, double now);

std::string_view KindName(MissionKind k);
bool KindFromName(std::string_view name, MissionKind& out);

}  // namespace missions
}  // namespace rm
