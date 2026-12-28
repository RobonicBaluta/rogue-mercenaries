#pragma once

#include <set>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "rm/common.h"
#include "rm/rng.h"

namespace rm {

/// Named spawn settings the adapter writes into the enemy's descriptor (weapon, plaga type,
/// mask, ...). Names and meaning belong to the adapter; the core only picks one.
using SpawnFields = std::vector<std::pair<std::string, double>>;

/// One way the game itself spawned this enemy type (surveyed), picked by weight.
struct EnemyProfile {
    double weight = 1.0;
    SpawnFields fields;
};

/// One enemy type a map can host (its model is loaded there). `profiles` are the variants
/// the game used there; without them, `arms` are the weapon ids seen (empty = the default).
struct MapEnemy {
    std::string unit_class;          // engine class, e.g. "uEm10"
    std::vector<std::int64_t> arms;  // descriptor weapon ids
    std::vector<EnemyProfile> profiles;
    int min_tier = 1;                // first route tier that may use it
    double weight = 1.0;
    /// The stage's special enemy (the big ones the game itself spawns one at a time): never a
    /// normal pick; once `MapDef::special_after` of the budget is dead, kept at `max_alive`
    /// (default 1) until the budget runs out. Its kills count like any other.
    bool special = false;
    /// Bound to the ground: it cannot jump a wall or a fence (the dogs; a special is too). With the map's special_points it
    /// comes only from those (the user, 2026-12-02: "some enemies like dogs or mini-bosses like executioners can't [jump
    /// over]").
    bool ground = false;
    /// A special: kept at this many (default 1). A normal entry: at most this many alive at once (0: no cap; the
    /// dogs, the user 2026-11-24: "maybe too many dogs at the same time at least for SP"); times coop.alive_mult with
    /// two players.
    int max_alive = 0;
    /// A guest (ROADMAP M3.3, rm::WithGuests): the map key of the map whose roster entry this is;
    /// -1 for the map's own enemies.
    int home = -1;
    /// Offline runs only (maps.json "offline"): an online run's arena leaves it out (RunController::ArenaMap), and so do its
    /// loads. No shipped entry has it since 2026-12-28: Lost in Nightmares' Executioner went online on 2026-12-23, the Kijuju
    /// looks (`look`) on 2026-12-28 (their copy on the partner's PC made in their own body: the adapter's majini_look.h).
    bool offline = false;
    /// Another look of the map's own Majini (maps.json "look"; the New Enemies workshop's g-town: the Town Majini in the
    /// campaign's Kijuju clothes, uEm1d and uEm1e): it fights like them, so it is no kind of its own and leaves run_rosters'
    /// class cap to the guests (rm::PlanRunRosters).
    bool look = false;
    /// Looks (mMontageNo) the game's own placements give this class (maps.json "montages"): one of them, picked at the
    /// spawn, when the picked profile names none. The Kijuju Town Majini have no random look: every placement of theirs in
    /// the game's data names one (s100, s102: uEm1e 0..2, uEm1d 28 of 0..47), and spawned without one they stood still in a
    /// T-pose with no lower body (the user, 2026-12-14, adapter.log `director: uEm1e still 78 s`). Empty: the descriptor's
    /// own, a random look (-1, as every Mercenaries placement of uEm10 has).
    std::vector<std::int64_t> montages;
    /// A mod's own enemy built on unit_class (rm/project_bingo.h: a Zealot on uEm10): the adapter makes that one
    /// (SpawnRequest::form). Empty: the game's.
    std::string form;
    double hp_mult = 1.0;  // its health, times its class's (SpawnRequest::hp_mult)
    /// > 0: this share of the regular picks beside the others the director may field at the moment, whatever their weights,
    /// threat level and caps (the Zealots among the Majini, rm::MixZealots); `weight` then only has to be above 0. An entry
    /// added to the map's own: the map's lowest threat (ThreatTable::Lowest) leaves it out.
    double share = 0.0;
};

/// Enemies a boss calls in (MapBoss phases): `count` of `unit_class`.
struct BossAdd {
    std::string unit_class;
    int count = 1;
};
/// A boss's second wind (the user, 2026-11-22, Midnight Wesker: "I want him to kneel and that it looks
/// like he's dead, then he should get back up and play some voiceline and call in some enemies"): the
/// first death goes to phases[0] instead, the next to phases[1], and the one after the last is real.
/// The boss stays down `down_seconds` (it cannot be hurt), then gets up with `hp_fraction` of its
/// health and its adds come. The actions are the adapter's (engine action names; empty: none).
struct BossPhase {
    double down_seconds = 6.0;
    double hp_fraction = 1.0;
    std::string down_action;  // played as it goes down ("looks dead")
    std::string rise_action;  // played as it gets up (a taunt with its voice line)
    std::vector<BossAdd> adds;
    /// > 0: the adds come one by one, this many seconds apart, a boss among them last (the user, 2026-11-28: "Wesker 13
    /// stage make bosses appear 1 by 1"); 0: all as the down ends.
    double add_every = 0.0;
    /// It takes its second form while down (the user, 2026-11-22, Uroboros Wesker: "when he dies we bump
    /// it to a second phase where he enters that natural second phase"): the down lasts while its down
    /// action plays, at least down_seconds; then the adapter gives the form (Uroboros Wesker: his second
    /// form's moves on his own body; the story's StageChange left him unhittable).
    bool transform = false;
};
/// A boss (ROADMAP M6): on its map the director spawns only the boss, and the arena clears when
/// it dies. Runs end on a boss arena when one is in their pool.
struct MapBoss {
    std::string unit_class;  // engine class, e.g. "uEm40"
    std::string name;        // shown in the route menu and on the HUD
    int hp = 0;              // > 0: its health once spawned (the game's own suits story weapons)
    std::string article = "the";  // before its name in a sentence ("the Uroboros"; "" for a person)
    /// Where the story sets it (its set's position): it appears there, not at a map point
    /// (2026-11-08, the user: "spawn ... where they are supposed to be").
    std::optional<std::array<double, 3>> spawn;
    std::optional<double> facing;  // its set's turn about Y (radians), with a spawn
    /// With a spawn: it appears once the player comes within `trigger` of it (0: at once), or
    /// `trigger_wait` seconds after the director's first tick, whichever comes first (0: no limit).
    double trigger = 0.0;
    double trigger_wait = 0.0;
    /// With a spawn, instead of `trigger`: it appears once the player is inside this box (min x, y,
    /// z, max x, y, z): the story's own trigger for it (the Uroboros' s103 "uro shtuugen").
    std::optional<std::array<double, 6>> trigger_box;
    std::vector<BossPhase> phases;  // its deaths before the real one (BossPhase)
    /// The track its arena plays, the campaign's own for this boss (a stream's file name, "s_bgm001": the game's stage
    /// music tables name it; Content Roadmap round 3, 2026-12-01, the user's pick: "Each boss arena plays the track the
    /// campaign plays for that boss"). Empty: the rotation's.
    std::string music;
    /// How the adapter makes it harder (the user's picks, 2026-11-22, the boss tuning board): numbers
    /// by name, each checked against kBossTuningKeys. Uroboros Wesker: second_form_at (his health
    /// share when his second form starts), body_damage (the share of a body hit he takes), rage_every
    /// and rage_seconds, specials_every, arm_dance (0: his arm dance is never his). Jill: attack_chance (6 chances, far to near), fire_cooldown_max
    /// (seconds), melee_every and melee_range, wide_fire_every, flinch_only_explosives, dodge_chance
    /// and dodge_aim_seconds.
    StringMap<std::vector<double>> tuning;
    std::string form;  // a mod's own enemy built on unit_class (MapEnemy::form: El Gigante); empty: the game's
    /// A tuning value (its first number), or `fallback` when not set.
    [[nodiscard]] double Tuning(std::string_view key, double fallback = 0.0) const {
        const auto it = tuning.find(std::string(key));
        return it != tuning.end() && !it->second.empty() ? it->second.front() : fallback;
    }
    /// Its key among the bosses beaten ("boss:uEm40"; a mod's own by its form, never the game's of that class).
    [[nodiscard]] std::string Key() const { return "boss:" + (form.empty() ? unit_class : form); }
    /// Its name in a sentence: "the Uroboros", "Wesker".
    [[nodiscard]] std::string Phrase() const { return article.empty() ? name : article + " " + name; }
};

/// A map the director can run an arena on (configs/maps.json).
struct MapDef {
    std::string id;
    std::string name;
    /// Mercenaries maps: the stage index 0..7; campaign areas: their stage number (100 and up),
    /// which the adapter's host loads in place of a Mercenaries stage.
    int stage = -1;
    /// The stage the engine loads for it, when that is not `stage`'s own number (-1): one fight's yard of a long campaign
    /// area is a map of its own (the user, 2026-12-15, the New Maps and Arenas workshop, "cut": one arena per fight), several
    /// of them on one stage; El Gigante's arena is the Village under a key of its own (EconomyConfig::ProjectBingo::Giant).
    /// `stage` stays the map's key everywhere; only what hands a stage to the engine or reads the
    /// loaded one back asks LoadedStage.
    int loads = -1;
    [[nodiscard]] int LoadedStage() const { return loads >= 0 ? loads : stage; }
    /// The yard's bounds, across the floor and in height (engine units): a player who leaves them has `seconds` to turn round
    /// or is put back (the workshop's "edge"; rm::YardWatch). None: the whole stage is the arena.
    struct Area {
        std::array<double, 3> min{};
        std::array<double, 3> max{};
        [[nodiscard]] bool Holds(double x, double y, double z, double margin = 0.0) const {
            return x >= min[0] + margin && x <= max[0] - margin && y >= min[1] && y <= max[1] && z >= min[2] + margin &&
                   z <= max[2] - margin;
        }
    };
    std::optional<Area> area;
    /// The map pack that brought it (1 and up; 0: the maps before the packs). An added map carries the NEW tag until this
    /// player's first win there and comes first in line until they have fought there once (the workshop's p-new, p-first).
    int pack = 0;
    /// A fan-made map out of the player's own mods\Maps folder (rm/fan_maps.h; the same workshop: "Each fan map is its own arena
    /// beside the stage it replaces"): its file is a Mercenaries stage's, `loads`, made over. Only in this player's own runs, never
    /// in a daily run or on the Style boards, where others have to fight on the same maps; online (2026-12-28) only the ones both
    /// PCs have (the host's session's pool, RunController::FanMapPlays).
    struct Fan {
        std::string maker;    // who made it ("" not known): credited as its arena starts
        int hourglasses = 0;  // its own Bonus Time pickups; none: the mod puts its own there, as on a campaign map
        bool cult = false;    // an RE4 map: Los Iluminados' home (EconomyConfig::ProjectBingo::Cult)
    };
    std::optional<Fan> fan;
    /// A hidden arena made over a fan map (Nemesis' cemetery, EconomyConfig::Nemesis): that fan map's key, whose files the adapter
    /// reads for it; -1 none.
    int fan_of = -1;
    /// The look it is always fought in (EconomyConfig::MapLooks; Nemesis' Public Assembly at night), whatever the look's own maps
    /// are: rm::LookOf. Empty: the run's plan's (a boss arena: none).
    std::string look;
    /// Whether the stage has no Bonus Time hourglasses of its own: the mod puts them in (the Hourglasses everywhere workshop).
    [[nodiscard]] bool NeedsHourglasses() const { return fan ? fan->hourglasses == 0 : LoadedStage() >= 100; }
    /// Whether the other map is another file of the same stage (a fan map and the one it is made over, or two such): the game
    /// tells them apart by the stage's number alone.
    [[nodiscard]] bool SharesStage(const MapDef& other) const {
        return stage != other.stage && (fan.has_value() || other.fan.has_value()) && LoadedStage() == other.LoadedStage();
    }
    /// The champion (EconomyConfig::Champions class) at home here (the workshop's p-home: THE BUTCHER at the Floodlight Yard):
    /// this map's champion is that one, and a fork with the map offers him more often (Champions::home_chance).
    std::string home_of;
    bool rotation = true;  // runs may pick it (false keeps it for tests)
    /// Where the player starts (campaign areas: the game picks one of the area's entrances at
    /// random, so the adapter moves the player here when an arena begins far from it).
    std::optional<std::array<double, 3>> start;
    /// Where player 2 starts in a co-op run (the map editor's; none: at `start`, by player 1).
    std::optional<std::array<double, 3>> start2;
    std::vector<std::array<double, 3>> points;  // spawn positions known to be on walkable ground
    /// Points (of `points`, within half a metre) only the small enemies use: a big one (a special,
    /// a boss's add that is a special or has its own health) is never spawned or moved there, as
    /// long as another point will do (the user, 2026-11-22, the Engine Room's lower floor: "there's
    /// a stair, minibosses can't jump it or use the stairs so they get blocked there").
    std::vector<std::array<double, 3>> small_only_points;
    /// Points (of `points`, within half a metre) for the big ones and the ground-bound (a special, a boss's add with its own
    /// health, a roster entry with `ground`): while the map has any they come only from these, the points placed where they
    /// can reach the players (the user, 2026-12-02: "since I place manually spawns, I can make it so I can have spawns for
    /// specially enemies, so I know for a fact that they can't get stuck"). The map editor marks them.
    std::vector<std::array<double, 3>> special_points;
    std::vector<std::array<double, 3>> chests;  // chest positions (where the game puts its time bonuses)
    std::vector<MapEnemy> roster;
    /// Archives (Image\Archive\<name>) the adapter loads with the arena's enemies: everything the
    /// roster's own stage loads for them (weapons they carry, plagas, effects), for maps whose
    /// stage does not load them itself (campaign areas).
    std::vector<std::string> preload;
    /// A campaign area's own object layouts holding its ladders (`s500_IDf01_Ins`): a Mercenaries
    /// match skips them, so the adapter files them and builds their ladders.
    std::vector<std::string> layouts;
    /// Objects of the area not built (set record names or their start, any case: the Engine
    /// Room's `om0955_ido00`): a door its campaign opens with a lever that a run never pulls.
    std::vector<std::string> hide_models;
    /// Places where the game's "jump down" is refused (the user, 2026-11-24, of the Drilling Facilities' boat:
    /// "it is why people get stuck sometime by pressing jump down"): the player who starts one within `radius`
    /// (engine units, across the floor) of `at` stands again where they were.
    struct JumpBlock {
        std::array<double, 3> at{};
        double radius = 0.0;
    };
    std::vector<JumpBlock> no_jump_down;
    /// Water a share of the regular enemies come up out of (the user's pick for the Stilt Village, 2026-12-17, the Map Pack 3
    /// workshop, "but no dogs down!"): spots on the water's own floor that the story's climb out from. They are no points of
    /// the map, so nothing else is put there: no chest, hourglass or crate, no player sent back, no enemy moved out of a wall.
    struct Water {
        std::vector<std::array<double, 3>> points;
        std::vector<std::string> classes;  // those who may; never a special, a ground-bound one or a boss
        double share = 0.0;                // of them, 0..1
        int attribute = 0;                 // bits added to the spawn's mAttribute (8: crouched under, then up)
    };
    std::optional<Water> water;
    int max_alive = 8;
    /// Its ways are too narrow for a crowd (the Oil Refinery, the user's pick: "Nine enemies at once"): max_alive holds with two
    /// players and Ascension's Crowded too. Only a big one breaking in, a guard or an add comes on top, as everywhere.
    bool narrow = false;
    double min_player_distance = 800.0;  // engine units; points closer than this are avoided
    double max_player_distance = 0.0;    // > 0: points farther than this are avoided (large areas)
    double special_after = 0.25;         // share of the budget dead before specials join
    int max_specials = 1;                // specials alive at once on tier 1 (+1 per tier above)
    std::optional<MapBoss> boss;         // a boss arena (the roster is not used)
};

/// How dangerous an enemy is (ROADMAP M3.4): 1 a Majini with a blade or bare hands, 2 big blades,
/// fire, bows and handguns, 3 explosives, stun rods, shotguns and the big specials, 4 machine
/// guns, rockets, gatlings and the chainsaw. A spawn's threat is the higher of its class's and
/// its weapon's (economy.json enemy_threat, written by scripts/write_threats.py).
struct ThreatTable {
    int none = 1;      // no weapon (no arm, or the arm 0x70100)
    int fallback = 2;  // a class or weapon not listed
    std::unordered_map<int, int> weapons;  // by weapon class: the arm 0x701NN's NN
    StringMap<int> classes;
    /// A class's weight in the director's picks at each threat level (index level - 1), times its roster weight
    /// (economy enemy_threat "class_weight_by_level"; the user, 2026-11-24, of the dogs: "specially for the later
    /// stages get them to appear more ... like bigger tiers"). A class not listed, or a level past the list: 1.
    StringMap<std::vector<double>> class_weight;
    [[nodiscard]] double ClassWeight(const std::string& unit_class, int level) const;
    /// The most of a class one arena fields (economy enemy_threat "max_per_arena"; the user, 2026-11-30, of the Reapers:
    /// "keep their existence a bit on the low side, only one per arena, no more"): once that many have come (failed
    /// spawns aside) it is not picked again that arena. A class not listed: no cap.
    StringMap<int> max_per_arena;
    [[nodiscard]] int MaxPerArena(const std::string& unit_class) const {
        const auto it = max_per_arena.find(unit_class);
        return it != max_per_arena.end() ? it->second : 0;
    }

    [[nodiscard]] int Weapon(std::int64_t arm) const;
    [[nodiscard]] int Class(const std::string& unit_class) const;
    [[nodiscard]] int Of(const MapEnemy& enemy, std::int64_t arm) const;
    /// Each variant of an entry with its weight: its profiles, else its arms, else the class alone.
    [[nodiscard]] std::vector<std::pair<int, double>> Variants(const MapEnemy& enemy) const;
    [[nodiscard]] int Lowest(const MapEnemy& enemy) const;
    /// The mildest enemy a map's normal (not special) roster can field; 0 for a boss map.
    [[nodiscard]] int Lowest(const MapDef& map) const;
};

/// The weapon a profile gives (its "arm" field), -1 without one.
std::int64_t ProfileArm(const EnemyProfile& profile);

/// What an arena may field (the run builds it from economy enemy_threat).
struct ArenaThreat {
    int level = 0;          // 0: no limit (every enemy, the map's max_alive, specials by tier)
    int max_alive = 0;      // > 0: at most this many alive at once (within the map's own)
    int specials_from = 1;  // the stage's specials join from this level on
    ThreatTable table;
    double boss_hp_mult = 1.0;  // a boss's health times this (its ladder length's, EconomyConfig::Ladder)
    /// Elites (EconomyConfig::Elites): a regular enemy (no boss, no special, no add) is one by this chance,
    /// with one of these elements (element names). 0: none (and no roll: the seed's spawns stay as they were).
    double elite_chance = 0.0;
    std::vector<std::string> elite_elements;
    std::vector<std::string> elite_affixes;  // not empty: an elite rolls one of these (a mini-boss) instead of an element
    int elite_max_alive = 0;                 // > 0: at most this many elites alive (or asked for) at once
    /// Specials that may roll as elites too (Ascension's bands, b-elites: "A Licker beta, an Adjule or a Bui Kichwa can roll as
    /// the elite"); a regular enemy always may.
    StringSet elite_specials;
    /// Plagas by threat (EconomyConfig::Plagas, RunMapNode::plagas): a Majini of `plaga_carriers` carries one of these
    /// mPlagaType forms by plaga_chance (drawn alike), none otherwise; its profile's own is replaced. Empty: the profiles'.
    std::vector<int> plaga_forms;
    double plaga_chance = 0.0;
    StringSet plaga_carriers;
    /// Variants (EconomyConfig::Variants, RunMapNode::variants): a regular enemy (no boss, special, add or elite) of one of
    /// these kinds' classes is that kind by variant_chance (one of them, drawn alike), its fields written over its profile's.
    struct Variant {
        std::string id;
        StringSet classes;
        SpawnFields fields;
    };
    std::vector<Variant> variants;
    double variant_chance = 0.0;
    /// An enemy from the mods folder (EconomyConfig::EnemyMod, RunMapNode::mod_enemy): every spawn of these classes here is it
    /// (SpawnRequest::mod_enemy). Empty: none.
    std::string mod_enemy;
    StringSet mod_classes;
    /// A big one breaking in midway (EconomyConfig::BreakIns, planned with the run: RunMapNode::break_in; the user,
    /// 2026-11-30: "the big ones as events"): once `at` of the budget is dead it is the next spawn, past the alive cap,
    /// with `hp` (> 0) and its `name` for the adapter's banner. It is one of the budget's kills.
    struct BreakIn {
        MapEnemy enemy;
        int hp = 0;
        double at = 0.5;
        std::string name;
        /// Another one coming with it, at a point of its own, with the same health (the Bella Sisters: `name` names
        /// the two). Each is one of the budget's kills; a budget with room for one gets the first alone.
        std::optional<MapEnemy> partner;
    };
    std::optional<BreakIn> break_in;
    /// One enemy on a spot of its own (the Signal Flare's crate: "the crate lands in your next arena, with an elite on it"):
    /// the arena's first spawn, at `at` (not a map point), past the alive cap, an elite of `elite` (empty: a regular one).
    /// It is one of the budget's kills; three failed spawns drop it.
    struct Guard {
        MapEnemy enemy;
        std::array<double, 3> at{};
        std::string elite;
    };
    std::optional<Guard> guard;
    /// > 0: a timed arena of this many seconds (a style stage, EconomyConfig::Style): the specials join and the big one breaks
    /// in at their shares of its time from the first tick, not of the budget (which only has to outlast the time).
    double timed_seconds = 0.0;
};

/// What the adapter must create now. `ticket` identifies the request until it is answered.
struct SpawnRequest {
    std::uint64_t ticket = 0;
    std::string unit_class;
    std::int64_t arm = -1;
    std::array<double, 3> pos{};
    SpawnFields fields;  // from the picked profile (empty = adapter defaults)
    int hp = 0;          // > 0: the unit's health once spawned (bosses, a boss's add that is a boss itself)
    bool boss = false;
    bool add = false;    // a boss's add (Director::AddWave): not part of the budget
    std::optional<double> facing;  // a boss's story turn (MapBoss::facing); else the adapter's choice
    int seat = -1;       // the player it was placed for (PlayerSpot::seat); -1: no player known
    std::string elite;   // an elite's element (ArenaThreat::elite_chance); empty: a regular enemy
    bool break_in = false;      // ArenaThreat::break_in: the big one breaking in
    std::string break_in_name;  // ... its name for the banner ("Chainsaw Majini")
    std::string variant;        // ArenaThreat::variants: its kind's id; empty: none
    int plaga = -1;             // ArenaThreat::plaga_forms: the mPlagaType it carries (0 none); -1: its profile's own
    std::string mod_enemy;      // ArenaThreat::mod_enemy: the mods folder's enemy it is; empty: the game's own
    bool called = false;        // an enemy's call for help (CallIn, or an add of AddSpec::called): a regular enemy to the adapter
    bool second_boss = false;   // the boss's second (AddSpec::second): a boss itself, with its name in break_in_name
    bool crew = false;          // one of the boss's crew (AddSpec::crew)
    std::string form;           // MapEnemy::form, MapBoss::form: a mod's own enemy built on unit_class; empty: the game's
    double hp_mult = 1.0;       // MapEnemy::hp_mult: its health, times its class's
};

/// A standing player the spawns are shared between (co-op: each standing one; solo: the one).
struct PlayerSpot {
    int seat = 0;
    std::array<double, 3> pos{};
};

/// Runs one arena: `budget` enemies in total, at most `max_alive` at once, refilled as they
/// die. Only units it spawned count. Deterministic for a given seed. On a boss map the boss is
/// the only unit (budget 1).
class Director {
public:
    /// A spawn point the adapter takes (e.g. out of the player's sight, open to him).
    using PointFilter = std::function<bool(const std::array<double, 3>&)>;

    /// `threat` (level > 0) holds the arena to enemies at or under its level: entries and
    /// variants above it are left out (a map with nothing that mild fields its mildest), at most
    /// threat.max_alive are alive at once, and specials join only from threat.specials_from.
    Director(const MapDef& map, int budget, int tier, std::uint64_t seed, ArenaThreat threat = {});

    /// Requests to spawn now. `player` (when known) steers spawns away from the player; points
    /// `prefer` takes come first when given (any point when it takes none).
    std::vector<SpawnRequest> Tick(double now, const std::optional<std::array<double, 3>>& player,
                                   const PointFilter& prefer = {});
    /// The same with every standing player: each spawn goes to the player with the fewest of our
    /// units (alive or asked for), the other's turn when even, at a point picked for that player and
    /// not too close to any other (the user, 2026-11-22, co-op: "they have a tendency for rushing 1
    /// player and letting the other with nothing, they should spawn evenly"). A waiting boss
    /// appears once any player comes near.
    std::vector<SpawnRequest> Tick(double now, const std::vector<PlayerSpot>& players, const PointFilter& prefer = {});
    /// Our units (alive or asked for, adds too) placed for that seat.
    [[nodiscard]] int ForSeat(int seat) const;
    /// The adapter created the request's unit; `unit_id` is how its death will be reported.
    void Spawned(std::uint64_t ticket, const std::string& unit_id);
    /// The adapter could not create it; the slot goes back to the budget (the point is
    /// avoided after repeated failures). `counted` false: not a failure, only not yet (online, a new enemy waiting for the
    /// partner's PC to say it holds it): no point, water spot or retry of a break-in, guard, partner or add is used up.
    void SpawnFailed(std::uint64_t ticket, bool counted = true);
    /// An already spawned main-arena unit was authoritatively removed without
    /// a confirmed death. Return its spawn quota without counting a kill or
    /// awarding effects. Boss arenas and boss adds require separate handling.
    bool RetireMissing(const std::string& unit_id);
    /// The adapter cannot create this class at all here (its archive is not loaded): it is not
    /// picked again this arena. Call SpawnFailed for the request as well.
    void Unavailable(const std::string& unit_class);
    [[nodiscard]] bool IsUnavailable(const std::string& unit_class) const { return unavailable_.count(unit_class) != 0; }
    /// A unit died or vanished. True (once) when it was one of ours (an add's death too: it is
    /// ours, but it does not count toward the budget; ask IsAdd first).
    bool Died(const std::string& unit_id);
    /// One enemy a boss calls in: its roster entry (its home map's) and, > 0, its health before the
    /// arena's boss_hp_mult (another map's boss: that boss's health).
    struct AddSpec {
        MapEnemy enemy;
        int hp = 0;
        std::string elite;      // an elite's element or affix (SpawnRequest::elite); empty: a regular one
        std::string banner;     // a break-in's name for the banner (SpawnRequest::break_in_name); empty: an ordinary add
        bool with_boss = false; // waits until the boss has been asked for (a stop's hunter comes with him)
        bool called = false;    // an enemy's call for help (the Shrieker's): regular enemies outside the budget, no boss's adds
        bool second = false;    // a second boss beside the first (a Nightmare's, rm/nightmare.h): the arena waits for it too
        bool crew = false;      // a Nightmare's crew (CrewOut): counted apart from its other adds
        bool on_call = false;   // waits until CallSecondBoss (El Gigante's second: after the first one's first climb)
        bool farthest = false;  // from the map's point farthest from every player (a Nightmare's crew pack: room to breathe)
    };
    /// The second boss: none asked for, on its way, standing, fallen, or written off (three failed spawns, its class not loaded
    /// here, the boss itself never made): the arena then clears on the first alone.
    enum class SecondBoss { None, Coming, Standing, Fallen, Gone };
    [[nodiscard]] SecondBoss second_boss() const { return second_; }
    [[nodiscard]] bool IsSecondBoss(const std::string& unit_id) const { return !second_unit_.empty() && unit_id == second_unit_; }
    /// None after all (the boss's arena became another fight, ReplaceBoss): it is not asked for any more.
    void DropSecondBoss();
    /// Written off while still waiting for its point (not yet asked of the adapter): Gone, the arena clears on the first.
    /// False when it isn't waiting so (none, asked for, standing, fallen, gone).
    bool WriteOffSecondBoss();
    /// Its health in this arena, as BossHp (0 without one).
    [[nodiscard]] int SecondBossHp() const;
    /// A second boss on call (AddSpec::on_call) comes from now on, at a map point as any. False when none waits for a call.
    bool CallSecondBoss();
    /// It is still on call: coming, but not asked for until CallSecondBoss (no write-off while it waits so).
    [[nodiscard]] bool SecondOnCall() const;
    /// The crew out (alive or asked for, or waiting to be).
    [[nodiscard]] int CrewOut() const;
    [[nodiscard]] bool IsCrew(const std::string& unit_id) const { return crew_alive_.count(unit_id) != 0; }
    /// The boss calls in `adds` from `at` on (a BossPhase): they come from map points like any spawn
    /// (outside the alive cap), but are not part of the budget, so the arena still clears on the boss.
    void AddWave(std::vector<AddSpec> adds, double at);
    /// No add comes while held (a Nightmare's boss out of the player's reach or in a scene): those asked for wait, and come
    /// once let go. A second boss is never held: the arena waits for it.
    void HoldAdds(bool held) { adds_held_ = held; }
    /// An enemy's call for help in a regular arena (the Shrieker's, EnemyMod rule "call_two"; the user, 2026-12-18: "when they
    /// died they didn't count on the enemy counter"): `count` more of `enemy` join the budget and come from `at` on, all at
    /// once, past the alive cap and the refill pause, each at a map point. Once asked for they are the budget's like any
    /// other (counted dead, moved when stuck, retired, written off); one whose spawn fails leaves its place to the next
    /// spawn. How many joined: none in a boss arena (AddWave's adds there) or once the director has given up. `grow` false
    /// (online, 2026-12-23: the heartbeat's target is the arena's opening count): they come out of the budget's places not
    /// asked for yet (a break-in's or a guard's kept), the count unchanged; fewer when fewer are left.
    int CallIn(const MapEnemy& enemy, int count, double at, bool grow = true);
    /// Called in (CallIn) and not asked of the adapter yet: their places are kept from every other spawn.
    [[nodiscard]] int calls_waiting() const { return static_cast<int>(called_queue_.size()); }
    /// True while `unit_id` is a live add.
    [[nodiscard]] bool IsAdd(const std::string& unit_id) const { return adds_alive_.count(unit_id) > 0; }
    [[nodiscard]] int adds_alive() const { return static_cast<int>(adds_alive_.size()); }
    [[nodiscard]] int adds_waiting() const { return static_cast<int>(adds_queued_.size() + adds_pending_.size()); }
    /// The boss's health in this arena (its MapBoss hp times the arena's boss_hp_mult; 0 without one).
    [[nodiscard]] int BossHp() const;
    /// The arena's boss health multiplier (ArenaThreat::boss_hp_mult).
    [[nodiscard]] double boss_hp_mult() const { return threat_.boss_hp_mult; }
    /// Another boss in the boss's place (online, 2026-12-09: a boss the other machine never saw becomes its arena's
    /// champion fight): its spawn, out or asked for, is forgotten without a death (the adapter removes the unit), and the
    /// next tick asks for `boss` at a map point (no story spot, no wait, no phases). False without a boss, once one of the
    /// budget died, or for a boss without a class or health.
    bool ReplaceBoss(MapBoss boss);
    /// One of our units cannot reach the player (behind a door, on a ledge): it gets another
    /// point, within reach of the player when one is known and one `accept` takes (when given),
    /// and its own point is not used again this arena. Empty: no such point (nothing changes),
    /// or not our unit. The adapter moves it there. `nearest`: the point closest to the player that
    /// is not too close, and the unit's own point stays usable (a pull, not a bad point).
    std::optional<std::array<double, 3>> Relocate(const std::string& unit_id,
                                                  const std::optional<std::array<double, 3>>& player,
                                                  const PointFilter& accept = {}, bool nearest = false);
    [[nodiscard]] int relocations() const { return relocations_; }
    /// The map editor changed this map's points during the arena: the spawns from now on use
    /// `points` (empty: unchanged). Units already out keep where they are; the points' failures
    /// and the points units came from are forgotten.
    void ReplacePoints(std::vector<std::array<double, 3>> points);
    /// Points (of the map's, by position) a ground-bound one can walk to the players from: the adapter's check against the
    /// game's collision, for maps without special_points of their own (the user, 2026-12-14: "Dogs can spawn outside the
    /// normal map where only normal majini can climb"). While the map has no special points the big and ground-bound ones
    /// come from these as they would from special points, and a ground-bound regular one (the dogs) from no other point:
    /// with none of these usable, or none found yet while `checking`, another enemy comes in its place (and it after all
    /// when the roster has no other). Empty and not checking: as before.
    void SetGroundPoints(const std::vector<std::array<double, 3>>& points, bool checking);
    [[nodiscard]] std::size_t ground_points() const { return ground_points_.size(); }
    /// Whether one of our live units is a ground-bound regular one (a dog: MapEnemy::ground, not special), an add too, for the
    /// adapter's rescue of one stuck outside (stuck_enemies.h GroundClosing). False for a unit not ours or not live. Such an
    /// add is the one add Relocate moves (to a point the ground-bound come from, nothing else of its kept).
    [[nodiscard]] bool GroundBound(const std::string& unit_id) const;
    /// Whether one of our live units that started in the map's water (MapDef::water) is still down there at `height`, for the
    /// adapter's rescue of one that cannot get out, however near the player stands (stuck_enemies.h StuckFar).
    [[nodiscard]] bool InWater(const std::string& unit_id, double height) const;
    /// Picks `count` distinct chest positions of the map for this arena (all of them when the
    /// map has fewer); they stay available as chests().
    const std::vector<std::array<double, 3>>& PickChests(int count);
    [[nodiscard]] const std::vector<std::array<double, 3>>& chests() const { return chests_; }
    /// Bonus Time hourglasses for a map that has none of its own (rm/missions.h BonusTimeConfig; the Hourglasses everywhere
    /// workshop, 2026-12-15): `count` spots among the map's chest spots this arena's chests leave free, drawn by `seed` (its
    /// own dice: the director's are not touched), never right at a player's start (`start`, `start2`), the second well away from
    /// the first. One chest spot is left free (a supply crate's) while the map's own points (walkable ground, away from the
    /// chests and the starts) can stand in. `near_start`: the free spot nearest `start` instead (a boss's arena). `taken`: spots
    /// something else has (a stop's ring, its crate). `arrivals`: where the players stand, for a map without a `start`. Call it
    /// after PickChests; they stay available as hourglasses().
    const std::vector<std::array<double, 3>>& PickHourglasses(int count, std::uint64_t seed, bool near_start,
                                                              const std::vector<std::array<double, 3>>& taken,
                                                              const std::vector<std::array<double, 3>>& arrivals = {});
    [[nodiscard]] const std::vector<std::array<double, 3>>& hourglasses() const { return hourglasses_; }

    [[nodiscard]] int budget() const { return budget_; }
    [[nodiscard]] int dead() const { return dead_; }
    [[nodiscard]] int alive() const { return static_cast<int>(alive_.size()); }
    /// How many may stand at once: the map's cap, under the threat level's (each already times co-op's alive_mult with two
    /// players). Logged at an arena's start (arena_started's max_alive; online, "online combat: started").
    [[nodiscard]] int alive_cap() const {
        const int map = map_.max_alive > 1 ? map_.max_alive : 1;
        return threat_.max_alive > 0 && threat_.max_alive < map ? threat_.max_alive : map;
    }
    [[nodiscard]] int pending() const { return static_cast<int>(pending_.size()); }
    /// A boss with a story spot that waits for the player to come near (as of the last Tick).
    [[nodiscard]] bool WaitingForPlayer() const { return boss_waiting_; }
    /// A big one (a champion, a break-in, a big add) held back in the last Tick while the adapter is still learning the map's
    /// ground points and knows none yet (SetGroundPoints): a spawn on its way, not one that failed. The check gives up within
    /// a minute; a boss at a map point alone in its arena (a champion fight's champion: nothing comes in his place) waits
    /// kGroundWaitAlone at most (MrPatriot's "Coop Champion is a Coward", 2026-12-25: on the Ship Deck the check reached no
    /// point, and the online host ended the run after 30 s without an enemy).
    [[nodiscard]] bool WaitingForGround() const { return ground_held_; }
    /// Seconds from the arena's first tick a boss at a map point alone in its arena waits for the ground check, then comes
    /// from the map's points as before the check (the maps where it works reach their first point in 4-16 s, the logs of 2026-12-24).
    static constexpr double kGroundWaitAlone = 20.0;
    [[nodiscard]] int remaining() const { return budget_ - dead_; }
    [[nodiscard]] bool complete() const { return dead_ >= budget_; }
    [[nodiscard]] const MapDef& map() const { return map_; }
    /// The arena's threat level (0: none), and the level spawns are held to (the map's mildest
    /// when that is above the arena's).
    [[nodiscard]] int threat_level() const { return threat_.level; }
    [[nodiscard]] double elite_chance() const { return threat_.elite_chance; }
    /// The specials that may roll as elites here (ArenaThreat::elite_specials: Ascension's BOW elites).
    [[nodiscard]] const StringSet& elite_specials() const { return threat_.elite_specials; }
    [[nodiscard]] int pick_level() const { return pick_level_; }
    /// ArenaThreat::break_in asked for (or dropped: its class not loaded here, or three failed spawns).
    [[nodiscard]] bool break_in_done() const { return break_in_done_; }
    /// Spawns kept failing (the adapter's give-up, 2026-12-09: six within 30 s, as online's): no more of the budget is asked
    /// for; the arena is complete once those already out are dead. Returns how many of the budget were never made (0 when
    /// all were); a later call writes off only what was given back since (a spawn that failed after it, one retired missing).
    /// Boss adds are not part of the budget and still come; a call for help not asked for yet (CallIn) is written off.
    int GiveUp();
    [[nodiscard]] bool given_up() const { return given_up_; }

private:
    const MapEnemy* PickEnemy(bool skipGround = false);  // skipGround: a regular one not ground-bound, or none (SetGroundPoints)
    const MapEnemy* PickSpecial();
    [[nodiscard]] bool AtClassCap(const std::string& unit_class) const;  // ThreatTable::max_per_arena reached
    void Uncount(std::uint64_t ticket);                                // a request given back: its class counts one less
    void FillVariant(const MapEnemy& enemy, SpawnRequest& r);          // its arm and profile, within the arena's threat
    void FillMontage(const MapEnemy& enemy, SpawnRequest& r);          // a look from MapEnemy::montages, when none is set
    [[nodiscard]] double Share(const MapEnemy& enemy) const;  // the part of an entry this arena may field
    [[nodiscard]] bool Fits(int threat) const { return pick_level_ <= 0 || threat <= pick_level_; }
    [[nodiscard]] int Active(const MapEnemy* enemy) const;  // alive + pending of that roster entry
    int PickPoint(const std::optional<std::array<double, 3>>& player, const PointFilter& accept = {}, bool nearest = false);
    [[nodiscard]] std::size_t PickSeat(const std::vector<PlayerSpot>& players) const;  // an index into players
    // `big`: a special or a boss's big add, kept off the map's small_only_points while another will do.
    int PickPointFor(const std::vector<PlayerSpot>& players, std::size_t who, const PointFilter& prefer, bool big = false, bool ground = false);
    // AddSpec::farthest: the usable point farthest from every player (the preferred first; -1 with no player known).
    // `avoid`: the point this add failed at last (skipped while another will do).
    int PickFarPoint(const std::vector<PlayerSpot>& players, const PointFilter& prefer, bool big, bool ground, int avoid = -1);
    [[nodiscard]] bool SpecialPoint(const std::array<double, 3>& p) const;
    [[nodiscard]] bool GroundPoint(const std::array<double, 3>& p) const;
    // The points the big and ground-bound ones come from: the map's special points, without them the ground points.
    [[nodiscard]] bool HasBoundPoints() const { return !map_.special_points.empty() || !ground_points_.empty(); }
    [[nodiscard]] bool BoundPoint(const std::array<double, 3>& p) const {
        return !map_.special_points.empty() ? SpecialPoint(p) : GroundPoint(p);
    }
    // A ground-bound regular one comes only from a ground point (SetGroundPoints).
    [[nodiscard]] bool GroundOnly() const { return map_.special_points.empty() && (ground_checking_ || !ground_points_.empty()); }
    // Closer than min_player_distance to a standing player (the ground points are few and near the players at first).
    [[nodiscard]] bool NearAPlayer(const std::array<double, 3>& p, const std::vector<PlayerSpot>& players) const;
    [[nodiscard]] bool SmallOnly(const std::array<double, 3>& p) const;
    [[nodiscard]] bool BossWaits(double now, const std::optional<std::array<double, 3>>& player) const;
    [[nodiscard]] double Elapsed() const;  // seconds from the first tick to the last


    MapDef map_;
    std::vector<MapEnemy> own_roster_;  // a boss arena: the map's roster (map_'s is the boss alone)
    int budget_ = 0;
    int tier_ = 1;
    ArenaThreat threat_;
    int pick_level_ = 0;
    Rng rng_;
    // Plagas' and variants' own draws (ArenaThreat::plaga_forms, variants): rng_'s sequence stays what it was without them.
    Rng plaga_rng_;
    Rng variant_rng_;
    void RollPlagaAndVariant(const MapEnemy& enemy, SpawnRequest& r);
    // MapDef::water, with draws of its own as well: whether this one comes up out of it, `r` then placed there.
    Rng water_rng_;
    bool FromWater(const MapEnemy& enemy, const std::vector<PlayerSpot>& players, SpawnRequest& r);
    std::set<std::uint64_t> water_tickets_;
    int last_water_ = -1;
    int water_stuck_ = 0;  // moved out of the water, or never in it: at kWaterStuck the rest of the arena's come on foot
    std::uint64_t next_ticket_ = 1;
    int requested_ = 0;  // spawns asked for and not failed (alive + pending + dead)
    int dead_ = 0;
    double next_spawn_time_ = 0.0;
    int last_point_ = -1;
    double last_now_ = 0.0;
    double first_tick_ = -1.0;  // the first Tick's time (a boss's trigger_wait counts from it)
    bool boss_waiting_ = false;
    StringMap<std::uint64_t> alive_;                 // unit id -> ticket
    std::set<std::uint64_t> elite_tickets_;          // tickets rolled as elites (ArenaThreat::elite_max_alive)
    std::vector<std::pair<std::uint64_t, int>> pending_;  // ticket -> point index
    std::vector<int> point_failures_;
    std::unordered_map<std::uint64_t, const MapEnemy*> ticket_enemy_;  // pending and alive tickets
    std::unordered_map<std::uint64_t, int> ticket_point_;               // alive tickets: their point
    std::unordered_map<std::uint64_t, int> ticket_seat_;                // pending and alive tickets (adds too): their player
    int last_seat_ = -1;                                                // the seat the last spawn went to
    int relocations_ = 0;
    std::vector<std::array<double, 3>> chests_;
    std::vector<std::array<double, 3>> hourglasses_;
    std::vector<std::array<double, 3>> ground_points_;  // SetGroundPoints
    bool ground_checking_ = false;
    bool ground_held_ = false;  // a big one held back for the ground check in the last Tick (WaitingForGround)
    StringSet unavailable_;  // classes the adapter cannot create on this stage
    StringMap<int> class_requested_;  // class -> spawns asked for and not given back this arena (max_per_arena)
    bool break_in_done_ = false;      // ArenaThreat::break_in asked for, or dropped
    bool guard_done_ = false;         // ArenaThreat::guard asked for, or dropped
    int guard_tries_ = 0;             // its failed spawns (the third drops it)
    std::uint64_t guard_ticket_ = 0;
    double guard_retry_at_ = 0.0;     // a refused guard tries again from then (not in the frame it failed)
    bool given_up_ = false;           // GiveUp: the budget cut to what was asked for
    int break_in_tries_ = 0;          // its failed spawns (the third drops it)
    std::uint64_t break_in_ticket_ = 0;
    bool partner_done_ = false;       // BreakIn::partner asked for, or dropped
    int partner_tries_ = 0;
    std::uint64_t partner_ticket_ = 0;
    double partner_retry_at_ = 0.0;
    struct QueuedAdd {
        AddSpec spec;
        double at = 0.0;
        int tries = 0;
        int point = -1;  // the map point it was asked at (AddSpec::farthest: a failed spawn counts against it, the retry avoids it)
    };
    struct CalledIn {
        const MapEnemy* enemy = nullptr;  // in called_enemies_
        double at = 0.0;
    };
    std::vector<CalledIn> called_queue_;   // CallIn's, not asked for yet (their budget places kept)
    std::deque<MapEnemy> called_enemies_;  // their roster entries (a deque: ticket_enemy_ points into it)
    std::vector<QueuedAdd> adds_queued_;                           // not asked for yet
    bool adds_held_ = false;                                       // HoldAdds
    bool second_called_ = false;                                   // CallSecondBoss
    std::unordered_map<std::uint64_t, QueuedAdd> adds_pending_;   // ticket -> the add asked for
    StringMap<std::uint64_t> adds_alive_;                          // unit id -> ticket
    StringSet ground_adds_;                                        // the ground-bound adds alive (a champion's dogs: GroundBound)
    StringSet crew_alive_;                                         // the crew among the adds alive (AddSpec::crew)
    SecondBoss second_ = SecondBoss::None;
    std::string second_unit_;  // its unit once spawned (kept after its death)
    int second_hp_ = 0;        // AddSpec::hp
};

}  // namespace rm
