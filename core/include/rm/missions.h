// A style stage's missions (the user's Style Missions Workshop answers, 2026-12-02,
// https://claude.ai/artifact/VeiAyTmKiX1aQiLRnQhKWy): one mission at a time, 30 seconds on and 5 off, the first 10 seconds
// into the stage (three a 120-second stage; 20 on and 10 off until 2026-12-03, the user: "they go away too fast, you don't
// have time to complete"); only ones the player can finish come up; done, the style gauge jumps a letter
// and pays points times the letter's multiplier, each mission in a row a quarter more (up to x2); missed, nothing is lost
// but the streak; the counts grow through the run; each player has their own. configs/missions.json holds the list and
// the numbers; the run controller keeps a seat's state in its arena (ArenaMetrics::missions).
#pragma once

#include <array>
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
    // Bonus Time cards of a boss's arena (the Hourglasses everywhere workshop, 2026-12-15; IsBossKind): never drawn
    // anywhere else, as no other card is drawn there.
    BossBurst,      // "Pour It On": `count` percent of the boss's health taken
    BossUntouched,  // "Untouchable": `count` seconds without a hit (a hit fails it)
    BossMixed,      // "Mixed Arsenal": the boss hurt with `count` different weapon types (melee is one, grenades one)
    BossTaunt,      // "Show Off": a taunt within boss_taunt_meters of it, then `count` seconds without a hit (a hit: taunt again)
    // Bonus Time cards for two players (the Hourglasses online workshop, 2026-12-17, https://claude.ai/artifact/LbwADbgAU3X1Aa29F7WN6p;
    // IsPairKind): never drawn for one player, nor with the partner down.
    PairTag,    // "Tag Team": `count` enemies hurt by one player and finished by the other
    PairStep,   // "In Step": `count` times a kill each, within step_seconds of one another
    PairShare,  // "Fair Share": `count` kills each
    PairTaunt,  // "High Five": `count` times both taunt, within high_five_meters and high_five_seconds of each other
    PairBoss,   // "Double Trouble", a boss's arena: each takes `count` percent of its health
    Relay, SharedTakedowns, DuoBurst,  // online groups of three or four, any two standing seats
};

/// Drawn in a boss's arena only, and nothing else is drawn there.
constexpr bool IsBossKind(MissionKind k) {
    return k == MissionKind::BossBurst || k == MissionKind::BossUntouched || k == MissionKind::BossMixed || k == MissionKind::BossTaunt ||
           k == MissionKind::PairBoss || k == MissionKind::DuoBurst;
}
/// The ones a taunt finishes (their card names the taunt's buttons: the keyboard's is the mod's, adapter taunt_key.h).
constexpr bool AsksTaunt(MissionKind k) {
    return k == MissionKind::Showboat || k == MissionKind::Combo || k == MissionKind::BossTaunt || k == MissionKind::PairTaunt;
}
/// The five for two players.
constexpr bool IsPairKind(MissionKind k) {
    return k == MissionKind::Relay || k == MissionKind::SharedTakedowns || k == MissionKind::DuoBurst ||
           k == MissionKind::PairTag || k == MissionKind::PairStep || k == MissionKind::PairShare || k == MissionKind::PairTaunt ||
           k == MissionKind::PairBoss;
}

struct MissionDef {
    std::string id;    // "m.closeup"
    std::string name;  // "Close and Personal"
    std::string ask;   // "{n} melee kills": {n} the count, {category} the gun type
    MissionKind kind = MissionKind::Kills;
    int count_first = 1;  // stage 1's count
    int count_last = 1;   // the last stage's (the stages between in a straight line)
    double weight = 1.0;
    bool melee = false;  // Kills: only melee kills
    // Bonus Time (BonusTimeConfig, the user's answers "by mission" and "by how hard it is"): its card's length when a
    // normal run's Bonus Time starts it (20 to 60), and the seconds a style stage gains when it is done (5 to 20).
    double seconds = 30.0;
    double bonus_seconds = 10.0;
};

/// Mercenaries' Bonus Time pickup (the game's item 0x0608: picked up, 30 seconds in which every kill in a combo scores at
/// least 1,000 of the game's own points, research/re5-engine-map.md) as runs use it (the user's Hourglass Missions answers,
/// 2026-12-04, https://claude.ai/artifact/6DUR1mKqdi272uCq4hNpKQ; "THE ONES THAT GIVE YOU MORE POINTS IN NORMAL MERCENARIES
/// FOR A TIME ... THOSE are the ones I want to add missions to! and those should give more time on STYLE mode").
/// A normal run: picked up, it starts a card from the style list (Climb aside) lasting its mission's `seconds`; a new one
/// replaces a card under way (nothing paid). Done: a share of the arena's par on its score (at its clear), the Naira of
/// `naira_chest_mult` chests (paid at once, as a chest pays) and the next reward a rarity better. Missed: the next arena's
/// enemies a little more (a small curse).
/// Two players, split screen and online (the user's Hourglasses online answers, 2026-12-17,
/// https://claude.ai/artifact/LbwADbgAU3X1Aa29F7WN6p): both players' kills count on the one card; one picked up while it runs
/// waits and starts with its full time `next_delay` seconds after it (the result shown first; a waiting card that never
/// starts costs nothing); done, the next reward is better for both; only a hit on the one who picked it up fails Untouchable
/// (Show Off: on the one who taunted). The cards for two (IsPairKind) come `pair_share` of the time, beside the others.
/// The maps that have none get theirs from the mod (the user's Hourglasses everywhere answers, 2026-12-15,
/// https://claude.ai/artifact/M17khFiFKmucWQHLpvC7JL): `campaign_per_arena` on a campaign map, at chest spots its chests leave
/// free, drawn anew each arena from the run's seed (Director::PickHourglasses), and `boss_per_arena` in a boss's arena, near
/// the player's start. In a boss's (or a champion's) arena the card is one of the four boss missions (MissionKind::Boss...),
/// and it starts once the boss is out. Anywhere else a card never asks for more kills than enemies still to come
/// (missions::KillsNeeded). Online a campaign map gets `online_per_arena`.
/// A style stage: picked up, `pickup_seconds` on its clock; a style mission done adds its `bonus_seconds`, one missed
/// takes `miss_seconds`; the stage gains at most `stage_cap` in all, the seconds over it are worth `spare_second_points`
/// each at the run's end; once its clock lets them, `finale_cards` more cards come, harder and paying more.
struct BonusTimeConfig {
    bool enabled = false;
    std::int64_t game_item = 0x0608;
    double par_share = 0.10;
    double naira_chest_mult = 2.0;
    double reward_tier_up = 1.0;
    double miss_enemy_mult = 1.15;
    int campaign_per_arena = 2;
    int online_per_arena = 3;  // campaign_per_arena's online ("three online, two solo")
    int boss_per_arena = 1;
    double sign_meters = 15.0;         // within this many metres a hourglass shows its sign (0: no signs)
    // The sign hides while you fight (the user's Hourglass pointer answers, 2026-12-18; the adapter's hourglass_signs.h): an
    // enemy within sign_fight_meters (and sign_near_seconds after it left), or a hit either way in the last sign_hit_seconds.
    // Its arrow, while it is behind you, stops once it stood on your screen with its mark for sign_seen_seconds.
    double sign_fight_meters = 8.0;
    double sign_hit_seconds = 4.0;
    double sign_near_seconds = 1.0;
    double sign_seen_seconds = 0.5;
    double sign_fade_in = 0.5;    // AFTER FIGHTS's fade in and out (ALWAYS cuts, as the sign always did)
    double sign_fade_out = 0.25;
    double boss_taunt_meters = 10.0;   // Show Off: how near the boss the taunt counts
    double pair_share = 0.34;          // two players: how often a card is one of those for two
    double step_seconds = 3.0;         // In Step: the two kills at most this far apart
    double high_five_meters = 5.0;     // High Five: the two taunts at most this far apart
    double high_five_seconds = 3.0;
    double next_delay = 2.5;           // two players: a waiting card starts this long after the one before it ended
    // Bosses a knife or a kick does not reach (their classes): Mixed Arsenal never counts on melee there.
    std::vector<std::string> no_melee_bosses;
    double pickup_seconds = 30.0;
    double stage_cap = 45.0;
    double miss_seconds = 5.0;
    int finale_cards = 1;
    double finale_count_mult = 1.5;
    double finale_pay_mult = 2.0;
    std::int64_t spare_second_points = 50;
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
    BonusTimeConfig bonus_time;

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
    bool style = true;       // a style stage (a normal run's Bonus Time card: no gauge, so no Climb)
    int enemies_left = -1;   // a Bonus Time card: the enemies still to come, those on the field included (-1: no limit)
    // A boss's or a champion's arena (the run fills in `boss` and `melee_reaches`): the boss on the field (the adapter's; a
    // card picked up before it waits for it), its health's share, whether the player carries a grenade.
    bool boss = false;
    bool boss_here = false;
    double boss_hp = 1.0;
    bool melee_reaches = true;
    bool grenades = false;
    int players = 1;  // standing in the arena
    int team_size = 0;  // includes downed seats. Zero when the caller supplied only the standing count.
    bool TeamCards() const { return !style && players >= 2; }
    bool PairCards() const { return TeamCards() && players == 2 && (!team_size || team_size == 2); }
};

/// One kill as a mission sees it.
struct MissionKill {
    double now = 0.0;
    int seat = 0;          // the killer's
    unsigned standing = 0xFu;
    int helper = -1;
    unsigned hurt_by = 0;  // the seats whose hits hurt the enemy, a bit each (Tag Team)
    std::string kind;  // "melee" or the gun's type
    bool melee = false;
    bool big = false;
    bool frozen = false;
    bool elemental = false;
    bool headshot = false;
    bool behind = false;
    bool knee = false;
    bool grenade = false;
    bool boss = false;  // the arena's boss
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
    double last_kill = -100.0;       // Chain, Double, Grenade: the last kill; Showboat: the last melee kill; BossTaunt: the taunt
    std::vector<std::string> kinds;  // Mixed, BossMixed
    int step = 0;                    // Combo: 0 melee kill next, 1 headshot kill, 2 taunt; BossTaunt: 1 once taunted
    // BossBurst: the percent of its health taken so far, and the boss's health as last seen (-1: not yet).
    double amount = 0.0;
    double boss_hp = -1.0;
    double boss_hp_max = 0.0;
    // The cards for two: each player's kills (PairShare) or percent of the boss's health (PairBoss), and each one's last
    // kill (PairStep) or taunt (PairTaunt; BossTaunt's seat is `by`).
    std::array<double, 4> seat_amount{};
    // Each possible duo has its own chain. A third seat cannot fill a gap or break an existing chain.
    std::array<std::uint8_t, 6> burst_hits{}, burst_last{};
    int contributor = -1, helper = -1;  // last scoring seat and Tag Team assist
    double credit_at = -100.0;
    std::array<double, 2> seat_at{-100.0, -100.0};
    int by = -1;  // BossTaunt: who taunted
    // The stage's tally.
    int given = 0;
    int finished = 0;
    int streak = 0;  // done in a row
    std::int64_t points = 0;
    std::int64_t last_points = 0;  // the last done one's
    [[nodiscard]] bool Open(double now) const { return !id.empty() && !done && !failed && now < ends; }
};

namespace missions {

/// The marks a mission with `count` fills: `count` from each player for PairShare and PairBoss, one for a Climb.
int Marks(const MissionDef& m, int count);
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
/// How many slots a stage of `stage_seconds` holds, each ending inside it (three in 120 seconds).
int SlotsIn(const MissionsConfig& c, double stage_seconds);

/// The kills `m` asks for with `count` (two a Double, a grenade, an In Step or a Fair Share; a Combo's melee and headshot
/// kills; none for a boss's; one for a High Five: it needs an enemy still alive).
int KillsNeeded(const MissionDef& m, int count);
/// Whether `m` can be finished in `ctx`: a boss's missions only in a boss's arena (`ctx.boss`) and no other there; elsewhere
/// never one that needs more kills than `ctx.enemies_left`. Tag Team needs two standing players in a normal
/// run. The other pair cards count exactly two seats and need a two-player run.
bool Possible(const MissionsConfig& c, const MissionDef& m, const MissionContext& ctx);
/// The mission for a slot: by `seed` and the slot, among the possible ones but `previous` (weights), and for a Category
/// one its gun type (`category`). Null when none is possible. With two players, one of those for two BonusTimeConfig's
/// `pair_share` of the time (its own dice: one player's draws are as they were).
const MissionDef* Draw(const MissionsConfig& c, const MissionContext& ctx, std::uint64_t seed, int slot, std::string_view previous,
                       std::string* category);

/// Starts `m` in `s` for the slot (the tally kept).
void Start(MissionState& s, const MissionDef& m, int slot, int count, std::string_view category, double start, double end);
/// The events: each true when the mission just got done (progress at target).
bool OnKill(const MissionsConfig& c, MissionState& s, const MissionDef& m, const MissionKill& k);
/// A hit taken: an Untouched mission fails.
void OnHit(MissionState& s, const MissionDef& m, double now);
/// A taunt of `seat`'s, `boss_meters` from the boss (-1: none on the field) and `partner_meters` from the other player (-1:
/// none in the arena).
bool OnTaunt(const MissionsConfig& c, MissionState& s, const MissionDef& m, double now, double boss_meters = -1.0, int seat = 0,
             double partner_meters = -1.0);
/// `seat`'s hits took `percent` of the boss's health: PairBoss.
bool OnBossHurt(MissionState& s, const MissionDef& m, int seat, double percent, double now);
/// A hit on the boss by a player's weapon of `kind` ("melee", "grenade" or the gun's type): BossMixed.
bool OnBossHit(MissionState& s, const MissionDef& m, std::string_view kind, double now);
/// A boss card's clock, each frame, with the boss's health (`hp_max` 0: none on the field): what the seconds and the health
/// lost since the last call bring. Call it before letting the card's time run out.
bool OnBossTick(MissionState& s, const MissionDef& m, double now, double hp, double hp_max);
/// The boss went down (between two phases, its health refilled after it): what it had left counts for BossBurst, once.
bool OnBossDown(MissionState& s, const MissionDef& m, double now);
/// `seconds` a boss card's clock does not run (the boss cannot be hurt: down between two phases, a champion's pause).
void Hold(MissionState& s, const MissionDef& m, double seconds);
bool OnLetter(const MissionsConfig& c, MissionState& s, const MissionDef& m, int letter, double now);

std::string_view KindName(MissionKind k);
bool KindFromName(std::string_view name, MissionKind& out);

}  // namespace missions
}  // namespace rm
