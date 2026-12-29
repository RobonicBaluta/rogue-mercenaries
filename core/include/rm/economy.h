#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rm/common.h"
#include "rm/director.h"
#include "rm/rarity.h"

namespace rm {

/// Arena performance grade.
enum class Rating { S = 0, A = 1, B = 2, C = 3 };
inline constexpr std::size_t kRatingCount = 4;
std::string_view RatingName(Rating r);
std::optional<Rating> ParseRating(std::string_view name);
constexpr std::size_t RatingIndex(Rating r) { return static_cast<std::size_t>(r); }

/// Tunables from configs/economy.json. Defaults are only placeholders; the loader requires
/// every section so balance changes are always explicit in data.
struct EconomyConfig {
    struct Run {
        int arena_count = 3;
        std::string starting_route;
        std::int64_t starting_supplies = 0;
        /// When false (default) only kills attributed to the player reduce the enemy budget; when
        /// true every enemy death counts and pays out (solo play: explosions, hazards).
        bool non_player_kills_count_toward_budget = false;
        int max_reroll_tokens = 2;
    } run;

    struct Rewards {
        int choices = 3;
        RarityWeights rarity_weights{};
        /// Added to the route rarity_bonus when generating the post-arena offer.
        std::array<double, kRatingCount> rating_rarity_bonus{};
        double perk_weight = 70.0;
        double weapon_weight = 20.0;
        double supplies_weight = 10.0;
        double item_weight = 0.0;  // inventory items from loadouts.json (needs the inventory capability)
        std::int64_t supplies_bundle = 30;
        /// A named gun's chance in a reward offer (weapons.json "named"; the user's round-1 pick, 2026-11-30: "they would drop
        /// rarely, mostly from bosses and champions"): after a boss arena, after a champion, after any other arena.
        struct Named {
            double boss = 0.0;
            double champion = 0.0;
            double other = 0.0;
        } named;
        /// The arena's rank on its offer (the user, 2026-12-01, after an S+ offered junk and a B a Legendary: "yeah do so" to
        /// the floor by rank): its best gun, perk or Naira at least `floor` (by marks passed: none, C, B, A, S, S+), Legendary
        /// in place of an Epic floor by `floor_legendary`; at S+ no Common gun or Naira (`splus_no_common`); below
        /// `legendary_from` marks no Legendary. Off without the section.
        struct Rank {
            bool enabled = false;
            std::array<Rarity, 6> floor{Rarity::Common, Rarity::Common, Rarity::Common, Rarity::Common, Rarity::Common, Rarity::Common};
            double floor_legendary = 0.0;
            bool splus_no_common = false;
            int legendary_from = 0;
        } rank;
    } rewards;

    struct WeaponRarityRule {
        int affix_count = 0;
        double magnitude_mult = 1.0;
        int unique_count = 0;
        int element_count = 0;
        bool element_evolved = false;  // its element plays its evolution (weapons.json "evolved")
    };
    std::array<WeaponRarityRule, kRarityCount> weapon_rarity{};

    /// Refining a gun one tier up (rm::RefineWeapon): a reward choice now and then (always after
    /// an arena rated `reward_rating` or better), a shop offer now and then, and sometimes a
    /// chest's (on the gun in hand). Legendary is the top until `exotic_unlocked_by` (a
    /// ProfileStats::bosses_beaten key) is beaten. Prices by the tier reached.
    struct Refine {
        bool enabled = false;
        double reward_chance = 0.0;
        std::string reward_rating = "S";
        double reward_rated_chance = 1.0;  // the chance of it after an arena at reward_rating or better
        StringMap<double> shop_chance_by_length;  // a run length's own shop chance, in place of the scaled one
        int chances_for_arenas = 0;  // the chances are for a run of this many arenas; a longer run's are scaled down to match (0: never)
        double shop_chance = 0.0;
        double chest_chance = 0.0;
        std::array<std::int64_t, kRarityCount> price{};
        std::string exotic_unlocked_by;
    } refine;

    struct Upgrades {
        int max_level = 5;
        /// cost_to_next[L-1] = supplies to go from level L to L+1 (size max_level-1).
        std::vector<std::int64_t> cost_to_next;
        /// Percent damage per level above 1.
        double damage_pct_per_level = 8.0;
    } upgrades;

    struct Supplies {
        /// Need not be whole: kills pay it exactly, adding up (run_controller.cpp KillShare).
        double per_kill = 2.0;
        std::int64_t per_arena_clear = 25;
    } supplies;

    struct Credits {
        std::int64_t per_kill = 1;
        std::int64_t per_arena_clear = 20;
        std::int64_t run_complete_bonus = 50;
        /// Fraction of pending credits banked when the run fails or is abandoned.
        double death_rate = 0.5;
        std::array<double, kRatingCount> rating_mult{1.5, 1.25, 1.0, 0.75};
    } credits;

    struct RatingRules {
        double s_time_fraction = 1.0;   // time <= par * this scores 2 time points
        double a_time_fraction = 1.5;   // time <= par * this scores 1 time point
        double low_damage_fraction = 0.35;  // damage/hp_max <= this scores 1 damage point (0 dmg = 2)
        // Score climb (2026-11-29, the user's pick on the page "Rating rework"; rm/score.h): the arena's letter from a
        // score built up from 0. `enabled` false: the time and damage points above.
        struct Score {
            bool enabled = true;
            double hp_per_point = 6.0;     // a kill's points: the enemy's health / this (a Majini's 600: 100)
            double default_points = 100.0; // without its health
            int min_points = 50;
            int max_points = 2500;
            int boss_points = 5000;
            double elite_mult = 2.0;
            double chain_seconds = 3.5;    // a kill within this of the last one keeps the chain (the HUD's chain)
            int chain_full = 10;           // the chain that pays chain_max
            double chain_max = 2.0;
            double clean_step_seconds = 10.0;  // the clean streak: clean_step for each of these without a hit
            double clean_step = 0.1;
            double clean_max = 0.5;
            double untouched_bonus = 0.25; // at the clear: no hit all arena
            double quick_per_second = 0.01;  // each second under par, up to quick_max
            double quick_max = 0.30;
            int finisher_points = 500;     // the last kill in melee
            double par_mult = 2.0;         // the arena's par: its enemies' own points times this
            std::array<double, 5> marks{0.40, 0.60, 0.80, 1.00, 1.30};  // C, B, A, S, S+ as shares of par
            double plus_credits_mult = 1.25;  // S+: the clear's credits once more by this
            // A taunt with a live enemy near (the Taunts workshop's qp-effect, 2026-12-29; RunController::TauntNear): within
            // taunt_meters, once each taunt_cooldown seconds a player, it keeps the chain going (no points) and a style stage's
            // clock gains taunt_style_seconds. taunt_meters 0: off.
            double taunt_meters = 4.0;
            double taunt_cooldown = 12.0;
            double taunt_style_seconds = 1.0;
        } score;
    } rating;

    struct Damage {
        double outgoing_min = 0.25;
        double outgoing_max = 5.0;
        double incoming_min = 0.25;
        double incoming_max = 4.0;
        /// A hit on a player held in an enemy's grab by anyone but the grabber takes at most this share of the maximum
        /// health, after every multiplier (IncomingContext::held). 0: no cap.
        double held_hit_max_fraction = 0.0;
        double default_crit_multiplier = 1.5;
        double max_crit_chance = 0.75;
    } damage;

    struct Shop {
        double heal_fraction = 0.5;
        std::int64_t heal_price = 25;
        std::int64_t reroll_price = 20;
        /// NEW STOCK: replaces every offer (a fresh weapon upgrade among them) for this many
        /// supplies, `restock_price_step` more for each one already bought in the visit (a build's
        /// free ones come first). 0: no paid restock.
        std::int64_t restock_price = 0;
        std::int64_t restock_price_step = 0;
        std::array<std::int64_t, kRarityCount> perk_price{};
        std::array<std::int64_t, kRarityCount> weapon_price{};
        int perk_offers = 2;
        int item_offers = 0;  // distinct inventory items on sale (price from loadouts.json)
        /// What a recovery item (the game's category 3: eggs, the herbs' other mixes) the catalog does not list sells for, a
        /// unit (0: nothing). The game gives a run items the shop never sells (a chicken's eggs, a mix made in the item box).
        std::int64_t unlisted_sale = 0;
        /// A gun's price from the game's own (WeaponBaseDef::game_price): weapon_price[rarity] is the price of a gun the
        /// game sells for weapon_reference_price; another one's scales with its own, past weapon_ease_above by the square
        /// root (the Gatling's 50000 is not 12 times the P8's). 0: every gun at weapon_price.
        std::int64_t weapon_reference_price = 0;
        std::int64_t weapon_ease_above = 0;
    } shop;

    /// The run map (rm::GenerateRunMap): nodes per layer after the starting arena.
    struct RunMapConfig {
        int width = 3;
    } run_map;

    /// Chests (the adapter opens one for each time-bonus pickup during an arena): supplies
    /// always, plus a catalog item (item_chance) or a weapon the match can place (weapon_chance).
    /// On a director map the arena places `per_arena` of the map's chest positions.
    struct Chests {
        int per_arena = 3;
        std::int64_t supplies_base = 10;
        std::int64_t supplies_per_arena = 5;
        double item_chance = 0.6;
        double weapon_chance = 0.1;
    } chests;

    /// Enemy threat (ROADMAP M3.4, written by scripts/write_threats.py): the first arena is level
    /// 1, later arenas their route's tier plus later_arena_bonus, up to max_level. Disabled: every
    /// enemy of the map, as before.
    struct EnemyThreat {
        bool enabled = false;
        int later_arena_bonus = 1;
        int max_level = 4;
        std::vector<int> max_alive_by_level;  // index level - 1; empty: the map's own max_alive
        int specials_from_level = 3;
        ThreatTable table;

        /// The level of a run's `arena`-th arena (1-based) on a route of `tier`; 0 when disabled.
        [[nodiscard]] int Level(int arena, int tier) const {
            if (!enabled) return 0;
            return std::clamp(tier + (arena > 1 ? later_arena_bonus : 0), 1, std::max(1, max_level));
        }
        [[nodiscard]] ArenaThreat ForArena(int arena, int tier) const {
            ArenaThreat out;
            out.level = Level(arena, tier);
            if (out.level <= 0) return out;
            if (static_cast<std::size_t>(out.level) <= max_alive_by_level.size()) {
                out.max_alive = max_alive_by_level[static_cast<std::size_t>(out.level - 1)];
            }
            out.specials_from = specials_from_level;
            out.table = table;
            return out;
        }
    } enemy_threat;

    /// Run-planned rosters (ROADMAP M3.3, rm::PlanRunRosters): when a run starts, every arena of
    /// its map from `from_arena` on (boss arenas aside) adds enemy classes of other maps to its
    /// map's own, its "guests": up to `normal_guests` normal ones and, where the arena's threat
    /// lets specials in, `special_guests` specials, within `max_classes` classes in all and at or
    /// under the arena's threat level, preferring classes the run has not fielded yet. A guest is
    /// its home map's roster entry (`guests`: class -> home map key; only listed classes travel);
    /// guests take `normal_share` of the normal picks and `special_share` of the special ones.
    /// The adapter loads exactly each arena's classes with its stage. Disabled: every arena
    /// fields its own map's enemies.
    struct RunRosters {
        bool enabled = false;
        int from_arena = 2;
        int normal_guests = 1;
        int special_guests = 1;
        int max_classes = 5;
        /// By threat level (index level - 1; the user, 2026-11-30: "more guests per arena ... by threat level"): these
        /// counts in place of normal_guests, special_guests and max_classes; a level past a list keeps its last; an empty
        /// list, or threat levels off, keeps the flat count.
        std::vector<int> normal_guests_by_level;
        std::vector<int> special_guests_by_level;
        std::vector<int> max_classes_by_level;
        [[nodiscard]] static int ByLevel(const std::vector<int>& by, int level, int flat) {
            if (by.empty() || level <= 0) return flat;
            return by[std::min(by.size(), static_cast<std::size_t>(level)) - 1];
        }
        [[nodiscard]] int NormalGuests(int level) const { return ByLevel(normal_guests_by_level, level, normal_guests); }
        [[nodiscard]] int SpecialGuests(int level) const { return ByLevel(special_guests_by_level, level, special_guests); }
        [[nodiscard]] int MaxClasses(int level) const { return ByLevel(max_classes_by_level, level, max_classes); }
        double normal_share = 0.35;
        double special_share = 0.5;
        /// Guests that join every arena from this threat level on (class -> level), ahead of the others and
        /// whatever the class cap: the dogs from the bigger tiers (the user, 2026-11-24). Each must be a guest.
        StringMap<int> always_from_level;
        StringMap<int> guests;
    } run_rosters;

    /// Keys (M8): a chest opens only with a key (one used per chest), except for a build with
    /// chest_keys_exempt. Kills of the listed enemy classes (prefixes, e.g. "uEm1" = the Majini)
    /// drop one with drop_chance. Disabled: chests open freely.
    /// Elite enemies (2026-11-23, the user: "Elite enemies get unlocked once you beat stage 12, those get an
    /// element like our weapons, and all of them have a special effect that you'll have to overcome, nothing of
    /// getting inmunity or negating damage or geeting more hp"). Once the profile holds `unlock` (a stats.bosses_beaten
    /// key), a regular enemy the director spawns from arena `from_arena` on (1-based) is an elite by `chance` +
    /// `chance_per_arena` an arena after it (at most `max_chance`), with one of `elements`. Its threat is the
    /// adapter's, by element: incendiary's hits burn the player, shock charges and bursts, cryo's hits slow,
    /// explosive blows up after its death, toxic leaves a poison cloud. Its kill pays `supplies_mult` times.
    struct Elites {
        std::string unlock = "boss:uEm82";
        int from_arena = 1;
        double chance = 0.0;
        double chance_per_arena = 0.0;
        double max_chance = 0.0;
        std::vector<std::string> elements;
        double supplies_mult = 1.0;
        double aura_every = 1.5;       // its element's look this often
        double burn_seconds = 3.0;     // incendiary: the player burns this long after its hit
        double burn_fraction = 0.03;   // ... losing this much of their health a second
        double shock_every = 7.0;      // shock: a burst this often
        double shock_charge = 1.0;     // ... sparking this long first
        double shock_radius = 350.0;   // ... reaching players this near (cm)
        double shock_fraction = 0.10;  // ... for this much of their health
        double chill_seconds = 3.0;    // cryo: the player is slowed this long after its hit
        double chill_slow = 0.4;       // ... by this much of their speed
        double blast_delay = 1.2;      // explosive: it blows up this long after its death
        double blast_radius = 300.0;
        double blast_fraction = 0.25;  // ... this much of a player's health
        double blast_enemy_damage = 800.0;  // ... and this much to the enemies around
        double cloud_seconds = 5.0;    // toxic: its death leaves a cloud this long
        double cloud_radius = 300.0;
        double cloud_fraction = 0.04;  // ... a player in it loses this much of their health a second
        /// Mini-bosses (2026-11-28): when `affixes` is not empty an elite rolls one of them instead of an element: one of
        /// armored, swift, regenerating, vampiric, volatile. At most max_alive alive at once (0: no limit), hp_mult times
        /// its health, scale times its size, a key on its kill (key; within keys.max). The affixes' own numbers below.
        std::vector<std::string> affixes;
        int max_alive = 0;
        double hp_mult = 1.0;
        double scale = 1.0;
        bool key = false;
        double armored_damage = 0.35;    // armored: the share of a hit it takes while its armor holds ...
        double armor_fraction = 0.4;     // ... which breaks after this much of its health in hits
        double swift_speed = 1.35;       // swift: its motions this much faster
        double regen_per_second = 0.02;  // regenerating: this much of its health back a second ...
        double regen_after = 3.0;        // ... once unhurt this long
        double vampiric_heal = 2.0;      // vampiric: its hit on a player heals it this many times the damage
    } elites;

    struct Keys {
        bool enabled = false;
        double drop_chance = 0.0;
        std::vector<std::string> classes;
        int start = 0;
        int max = 9;
    } keys;

    /// Supply crates (the Ammo on Bosses workshop, 2026-12-10; adapters/re5/src/supply_crates.h): a player dry in a boss
    /// arena (every arena with the Supply Line perk) gets a crate at a free chest spot after `wait_seconds`, between
    /// `min_distance` and `max_distance` of them (engine units, 100 a metre). Breaking it with the player within `reach`
    /// starts the take: standing still (within `still_radius`) for `take_seconds` gives `rounds` (gun class -> rounds) for
    /// one of their guns drawn at random. Disabled: no crates.
    struct SupplyCrates {
        bool enabled = false;
        double wait_seconds = 2.0;
        double take_seconds = 3.0;
        double still_radius = 120.0;
        double reach = 300.0;
        double min_distance = 600.0;
        double max_distance = 3000.0;
        StringMap<int> rounds;
        /// A boss arena's crates (the Better Resupply on Bosses workshop, 2026-12-25): `rounds` (gun class -> rounds: a
        /// handgun stack's worth at the shop's prices); one comes once what the player's guns and case hold is worth less
        /// than `low_share` of a crate (0: when dry, as elsewhere), at the free chest spot between min_distance and
        /// `max_distance` of the player farthest from the boss. No `rounds`: a boss arena's crates are the others'.
        struct Boss {
            StringMap<int> rounds;
            double low_share = 0.0;
            double max_distance = 2000.0;
        } boss;
    } supply_crates;

    /// Local co-op (M10, 2026-11-17): with two players an arena's enemy budget is enemy_mult times
    /// as large and a boss's health boss_hp_mult times; a player down comes back in the next arena
    /// with revive_health of their health. max_players: the seats a run takes.
    /// An enemy class's health when the director spawns it (economy.json "enemy_health"; 2026-11-23, the
    /// user: "the fat majini and the tribal big majini seem to have normal health"): the game's own
    /// Mercenaries set data (mLife). The Majini variants the director places with cSetInfoEm10 otherwise
    /// take a Majini's 1000. A class not listed keeps what it spawns with.
    StringMap<int> enemy_health;
    /// The share of an enemy class's hits the player takes (economy.json "enemy_damage"; 2026-11-28, the user of the
    /// dogs: "they hit too hard"). A class not listed hits as it does; times the route's and the perks' multipliers.
    StringMap<double> enemy_damage;

    /// Online runs' champion fights (economy.json "champions"; 2026-11-29, the user's pick on the Online Co-op Decisions
    /// page: real bosses online once they are seen on both machines, champion fights until then). Where an offline run
    /// fights a boss (the ladder's boss arenas, endless every boss_every), a run made with RunControllerOptions::champions
    /// fights its arena's own heavyweight alone: the first class of `classes` its map's roster holds, its `hp` times
    /// hp_mult and the arena's boss multipliers (the ladder's, co-op's). At each falling share of its health in `add_at`
    /// it calls in `adds` of the map's regular enemies. A champion beaten is no boss beaten (no ladder unlock).
    struct Champions {
        struct Class {
            std::string unit_class;
            std::string name;
            int hp = 0;
            /// > 0: this class's own multiplier in place of the section's hp_mult (the New Enemies workshop, 2026-12-12, q.balance
            /// "scale": "The Big Man and Gatling start lower (x1.2, not x1.5), so an arena-2 champion stays a quick fight").
            double hp_mult = 0.0;
            /// A champion boss's title over its name ("THE BUTCHER"; quick pick pq-titles); empty: its name alone.
            std::string title;
            /// false: offline only (a new heavyweight, until it is seen on both PCs): online champion fights skip it.
            bool online = true;
        };
        std::vector<Class> classes;  // in priority: a map's champion is the first its roster holds
        double hp_mult = 1.5;
        [[nodiscard]] double HpMultOf(const Class& c) const { return c.hp_mult > 0.0 ? c.hp_mult : hp_mult; }
        std::vector<double> add_at;  // falling shares of its health (each once)
        int adds = 4;
        /// Its adds by the arena's threat level (index level - 1; a level past the list keeps its last; empty: `adds`). The New
        /// Enemies workshop, q.balance "scale": "Its adds come from the arena's threat".
        std::vector<int> adds_by_level;
        [[nodiscard]] int AddsAt(int level) const {
            if (adds_by_level.empty() || level <= 0) return adds;
            return adds_by_level[std::min(adds_by_level.size(), static_cast<std::size_t>(level)) - 1];
        }
        /// Its health follows the run (q.balance "scale": "x1.0 at arena 2, about x1.5 by arena 10"): 1 + growth_per_arena an
        /// arena past growth_from_arena, at most growth_max. 0 growth_per_arena: the ladder's boss multiplier, as before.
        int growth_from_arena = 2;
        double growth_per_arena = 0.0;
        double growth_max = 2.0;
        [[nodiscard]] double Growth(int arena) const {
            if (!(growth_per_arena > 0.0)) return 1.0;
            return std::clamp(1.0 + growth_per_arena * std::max(0, arena - growth_from_arena), 1.0, std::max(1.0, growth_max));
        }
        /// A route champion's pay grows with its health (q.balance "scale": "its pay grows with its health"): its arena's
        /// route_reward_mult times Growth.
        bool pay_with_health = false;
        /// The route champion as a champion boss (q.cboss "route", 2026-12-12): its title, `affixes` of the elites' affixes
        /// (one from affix_arenas[0], two from affix_arenas[1]; an Ascension band can give more), the boss bar's phases (its adds
        /// at add_at), enraged under enrage_at (enrage_speed times its motions), and after each chunk of its health
        /// pause_seconds when it can't be hurt and stands still (the user's note: "give him also some invulnerability seconds
        /// (in which he's inactive) after each chunk"). Its rewards are at least `floor`, its named-gun chance the story
        /// boss's (pq-named). Offline route champions only.
        struct Boss {
            bool enabled = false;
            std::vector<int> affix_arenas;      // the arena each next affix comes from (6, 10)
            std::vector<std::string> affixes;   // drawn from (the elites' mini-boss affixes)
            double enrage_at = 0.0;             // its health share under which it is enraged (0: never)
            double enrage_speed = 1.0;
            double pause_seconds = 0.0;
            std::string floor = "epic";         // its reward offer's lowest best (a rarity id)
            bool named_as_boss = true;
        } boss;
        /// Offline route champions (the user, 2026-11-30, on the Content Roadmap: champion fights as a route choice, "some
        /// route forks offer a champion arena for better rewards"): from arena `route_from_arena` on, each fork layer that
        /// is no boss layer and does not follow one that held a champion has this chance of one champion node (a map with a
        /// champion), whose supplies and rewards are `route_reward_mult` times. 0: none. Online runs keep theirs where a
        /// boss would be.
        double route_chance = 0.0;
        int route_from_arena = 2;
        double route_reward_mult = 1.5;
        /// That chance for a fork with a map that is a champion's home (MapDef::home_of), and the champion is his there: "THE
        /// BUTCHER the Floodlight Yard. They can still turn up elsewhere" (the New Maps and Arenas workshop, 2026-12-15).
        double home_chance = 0.0;
        [[nodiscard]] double RouteChance(bool home) const { return home ? std::max(route_chance, home_chance) : route_chance; }
        /// The champion at home on a map (MapDef::home_of); nullptr without one.
        [[nodiscard]] const Class* Home(const MapDef& map, bool online_run = false) const {
            if (map.home_of.empty()) return nullptr;
            for (const Class& c : classes) {
                if (c.unit_class == map.home_of && (c.online || !online_run)) return &c;
            }
            return nullptr;
        }
        /// The champion of a map: the one at home there, else the first its roster holds; nullptr when it holds none of the
        /// classes (online: none of those with `online`).
        [[nodiscard]] const Class* For(const MapDef& map, bool online_run = false) const {
            if (const Class* home = Home(map, online_run)) return home;
            for (const Class& c : classes) {
                if (online_run && !c.online) continue;
                for (const MapEnemy& e : map.roster) {
                    if (e.unit_class == c.unit_class) return &c;
                }
            }
            return nullptr;
        }
    } champions;

    /// The anchor monster's grab (uEm27, Lost in Nightmares' Executioner; the New Maps and Arenas workshop, 2026-12-15): the
    /// game lets only a partner free the player, then it kills. `presses` of the button in time free them for `hurt` of their
    /// most health (rm::GrabMash); too slow and it kills as the game has it.
    struct AnchorGrab {
        bool enabled = false;
        int presses = 12;
        double hurt = 0.5;
    } anchor_grab;

    /// Night and fog versions of today's maps (the New Maps and Arenas workshop, 2026-12-15: "the same Village at night, the
    /// Port in fog: the light and fog of a stage changed"): an arena of a run may be fought in a look, its map's light and fog
    /// changed and nothing else (rm::PlanLooks; no boss arena, no stop). The adapter changes what the game's own light areas
    /// give its picture every frame (adapters/re5/src/scene_look.h), so each number is against the map's own.
    struct MapLooks {
        struct Look {
            std::string id;
            std::string name;  // on the run map and the route's line: "Night"
            std::string line;  // as the arena begins
            double weight = 1.0;
            std::vector<int> maps;  // the map keys it fits: those under an open sky
            double light = 1.0;        // the picture's brightness, of the map's own (0.5: half as bright)
            double least_light = 0.0;  // the game brightens a scene darker than this no further (in its own light units)
            double saturation = 1.0;   // the picture's colour: 1 its own, 0 grey
            std::array<double, 3> tint{1.0, 1.0, 1.0};  // the whole picture's red, green and blue, times this
            // Fog from `fog_start` to `fog_end` (game units, 100 a metre), hiding at most `fog_most` of what is past it, in
            // `fog_color` as bright as `fog_share` of the map's own fog, `fog_least` at least.
            double fog_start = 0.0;
            double fog_end = 10000.0;
            double fog_most = 0.5;
            std::array<double, 3> fog_color{1.0, 1.0, 1.0};
            double fog_share = 1.0;
            double fog_least = 0.0;
            // The picture darker on some of its maps after the game's own exposure (map key, times this 0.1..1): a map whose
            // day light is baked in bright, whose exposure brightens the night back (Discord "Night Mode Is Weird",
            // MrPatriot 2026-12-24: the Checkpoint's "floor is too bright for it to be night").
            std::vector<std::pair<int, double>> dim;
            [[nodiscard]] double DimOn(int map) const {
                for (const auto& [key, times] : dim) {
                    if (key == map) return times;
                }
                return 1.0;
            }
        };
        static constexpr std::size_t kMost = 8;  // the arena heartbeat names one in a byte (online_arena_codec.h)
        bool enabled = false;
        double chance = 0.0;  // of an arena whose map fits one
        std::vector<Look> looks;
        [[nodiscard]] const Look* Find(std::string_view id) const {
            for (const Look& l : looks) {
                if (l.id == id) return &l;
            }
            return nullptr;
        }
    } map_looks;

    /// Big ones breaking in (the user, 2026-11-30, on the Content Roadmap: "the big ones as events", "A Giant Majini or
    /// Chainsaw Majini breaking into an arena midway"): planned with the run (rm::PlanBreakIns), each arena from
    /// `from_arena` on at threat level `from_level` or more (no boss or champion arena) has `chance` of one: a class of
    /// `classes` (champions' classes, for their names and health; each a travelling guest) that neither its map nor its
    /// guests hold, at or under its level. It loads with the stage and comes once `at` of the arena's budget is dead,
    /// past the alive cap, with its champion's hp times `hp_mult`; it is one of the arena's kills. Online too since 2026-12-23
    /// (desk new-enemies-online: the host makes it when both PCs hold its class).
    struct BreakIns {
        bool enabled = false;
        int from_arena = 3;
        int from_level = 3;
        double chance = 0.35;
        double at = 0.5;
        double hp_mult = 1.0;
        std::vector<std::string> classes;
        // What a stop's hunter (Hunted) is, said after the choice (the user, 2026-12-04: "the text should say "the executioner is
        // coming" or "you hear a chainsaw in the distance" or "you sense a hiden being""): a line for each class, `warning` for
        // any other. Into a boss arena it comes with the boss as an elite (`boss_elite`).
        std::vector<std::pair<std::string, std::string>> warnings;
        std::string warning = "You sense a hidden being.";
        bool boss_elite = true;
    } break_ins;

    /// The daily run (rm/daily.h; the user, 2026-11-30, on the Content Roadmap: "one seed a day for everyone, its character
    /// and route fixed, your best score kept"). A day's seed draws a character (none in `exclude`, no tester's or disabled
    /// one), one of its own outfits (no mod's, none in `exclude`) and a length of `lengths` (by weight), whatever the
    /// profile has opened: everyone gets the same. `fixed_character` false: the player picks who as for START RUN (the
    /// day still fixes the length and the run map). `retries` false: one attempt a day (a started one counts). A daily's
    /// boss wins open nothing on the ladder unless `ladder` (a new player's daily would skip it); its boss arenas offer
    /// every boss of their tier, easy and hard, the same for everyone, and no finale. The profile keeps `keep_days` days.
    /// `fixed_perks` (the user's pick on the leaderboards plan, 2026-12-02: "The day draws the perks too"): the day also
    /// draws one perk a slot for its character (DailyPlan::perks), played whatever the player has equipped or unlocked.
    /// `mods_from` (the Daily Run with Modded Characters workshop, 2026-12-27, "pool=all"): from that day ("YYYY-MM-DD") on,
    /// the draw takes the mods' outfits and the modded characters too, each character as likely as another; the days before
    /// keep the game's own outfits. Empty: never a mod's.
    struct Daily {
        bool enabled = false;
        bool fixed_character = true;
        bool fixed_perks = false;
        bool retries = false;
        bool ladder = false;
        std::vector<std::pair<std::string, double>> lengths;  // a ladder length's id and its weight
        StringSet exclude;  // character or skin ids never drawn
        int keep_days = 30;
        std::string mods_from;  // the first day that draws the mods' outfits too ("": never)
    } daily;

    /// The style mode (rm/style.h; the user's design, 2026-12-01, on the Content Roadmap's round 2: "you have a couple of
    /// minutes with no extension, to get over waves like in mercenaries, to accumulate rank for that stage, your style
    /// determines what upgrades you get in lootbox style packages ... the better the rank less worst boxes are in the
    /// roulette and on S+ you get 2 or 3 best loot boxes"; the card's pick "Only a style rank": points from style alone, the
    /// run ends on a rank, no Credits). STYLE RUN plays `stages` arenas of `seconds` each, no time added, the director
    /// sending enemies until the time is up (no bosses, no champions). Its style gauge climbs a letter (D, C, B, A, S) every
    /// `step` points: `kill_gain` a kill, times `melee_gain` in melee and `big_gain` for an elite or a big one (`big_hp`
    /// health or more), times `repeat_gain` when its kind (melee, a gun's category) is one of the last `variety` kills';
    /// it drains `drain` points a second (by letter) and falls `hit_letters` letters on a hit. A kill pays its points (Score
    /// climb's KillPoints) times its letter's `mult`. A stage's rank is its points on its par (`par_per_second` a second,
    /// times 1 + `par_per_level` for each threat level above the first) at `marks` (C, B, A, S, S+). Then the roulette
    /// (`wheel`, by rank: none, C, B, A, S; how many boxes of each of `tiers`, worst first) stops on one box; S+ gives
    /// `splus_min`..`splus_max` boxes of the best tier. A box holds `loot` rewards rolled at its tier, every one taken (a gun
    /// in a box of the best tier is a named one by `named_chance`). The last stage opens none. The run banks no Credits;
    /// its rank is its points on the stages' par.
    struct Style {
        bool enabled = false;
        int stages = 6;
        double seconds = 120.0;
        double step = 100.0;
        std::array<double, 5> drain{6.0, 8.0, 10.0, 13.0, 16.0};  // gauge points a second, by letter (D first)
        std::array<double, 5> mult{1.0, 1.5, 2.0, 2.5, 3.0};      // a kill's points times this, by letter
        double kill_gain = 30.0;
        double melee_gain = 1.5;
        double big_gain = 2.0;
        int big_hp = 2000;
        double repeat_gain = 0.4;
        int variety = 3;
        int hit_letters = 1;
        double par_per_second = 60.0;
        double par_per_level = 0.25;
        std::array<double, 5> marks{0.40, 0.60, 0.80, 1.00, 1.30};
        std::array<Rarity, 5> tiers{Rarity::Common, Rarity::Uncommon, Rarity::Rare, Rarity::Epic, Rarity::Legendary};
        std::array<std::array<int, 5>, 5> wheel{};  // [rank: none, C, B, A, S][tier]
        int splus_min = 2;
        int splus_max = 3;
        int loot = 3;
        double named_chance = 0.35;
    } style;

    struct Coop {
        /// A pair's numbers (online and split screen).
        double enemy_mult = 1.5;
        /// How many may be alive at once, times this (the map's max_alive and the arena's threat
        /// cap; the user, 2026-11-21: "up a bit the amount of enemies at 1 time for the coop").
        double alive_mult = 1.3;
        double boss_hp_mult = 1.6;
        double revive_health = 0.5;
        int max_players = 2;
        /// A group of three or four online ("groups"; the 4 player online workshop, answered 2026-12-29: three x2.5 enemies,
        /// x1.75 at once, bosses x2.1; four x3.0, x2.0, x2.6). A group with no entry of its own takes the biggest below it.
        struct Group {
            int players = 3;
            double enemy_mult = 1.0;
            double alive_mult = 1.0;
            double boss_hp_mult = 1.0;
        };
        std::vector<Group> groups;

        /// The numbers for `players` together (a pair's for 2 or fewer: callers apply them only to two or more).
        [[nodiscard]] Group For(int players) const {
            Group g{2, enemy_mult, alive_mult, boss_hp_mult};
            for (const Group& more : groups) {
                if (more.players <= players && more.players > g.players) g = more;
            }
            return g;
        }
    } coop;

    /// Nightmare bosses (economy.json "nightmare"; the Boss Alternative workshop, answered 2026-12-17: "you only get 2 options
    /// 1 is simple boss and you get any of the stage options or the elite variant"). Each boss arena of an offline run offers two
    /// different bosses of its length drawn alike (doors "two", draw "dice"): one as it is, the other a Nightmare, harder by
    /// its own difficulty (`own`) or by a mutator drawn for it. The Nightmare shows once that arena's simple boss was beaten
    /// (open "ladder") and is the length's ":hard" win: it opens the next length and the finale. Pay: pay "perk".
    struct Nightmare {
        bool enabled = false;
        std::string name = "Nightmare";  // before the boss's name ("Nightmare Jill")
        struct Mutator {
            std::string id;    // one of kNightmareMutators (rm/nightmare.h)
            std::string name;  // on its chip ("Swift")
            std::string text;  // what it does, one sentence
            StringSet never;   // boss classes it is never drawn for
        };
        std::vector<Mutator> mutators;
        double swift_speed = 1.35;
        double burn_seconds = 3.0;          // burning: how long a hit of its burns (the incendiary elites' fire)
        std::string escort_class;           // escort: this many of this class at each falling share of its health
        int escort_count = 4;
        std::vector<double> escort_at;
        double last_stand_at = 0.33;
        double last_stand_speed = 1.35;
        std::string hunter_class;           // hunter: a class of `champions` that walks in with it
        /// A boss's own difficulty. One without has a mutator drawn instead.
        struct Own {
            std::string boss;  // its class ("uEm84")
            std::string text;  // what it does, for the poster
            /// Another boss beside it: its class and name, its share of the boss's health, the share of its hits the player
            /// takes, and how much faster the one left goes once the other fell. Both have to fall.
            std::string second_class;
            std::string second_name;
            double second_hp = 1.0;
            double second_damage = 1.0;
            double left_speed = 1.0;
            /// Its tint, so the two are told apart (it looks like the boss): "" none, "clone" violet (Jill's clone; the
            /// config's `true`), "ash" a pale, dead grey (El Gigante's second; the Nightmare El Gigante workshop, 2026-12-23).
            std::string second_tint;
            /// When it comes: "" with the boss; "climb" once the boss's first climb is done (El Gigante's second, the workshop's
            /// "climb": RunController::CallNightmareSecond), or once the boss fell, whichever is first.
            std::string second_after;
            std::string second_line;  // said as it walks in ("" none; El Gigante's second: "The ground shakes again.")
            /// The second boss's own tuning (the boss tuning keys; Jill's clone: the Nightmare Jill workshop, 2026-12-18: Jill's
            /// flinch rule, the gunner, the team moves). Empty: the game's own behaviour.
            StringMap<std::vector<double>> second_tuning;
            double SecondTuning(const std::string& key, double fallback) const {
                const auto it = second_tuning.find(key);
                return it != second_tuning.end() && !it->second.empty() ? it->second.front() : fallback;
            }
            /// Enemies that hold the arena with it: `crew_alive` at once, a fallen one replaced after crew_refill seconds, as long
            /// as a boss stands. The first crew_paid of them pay, so a boss left standing is no Naira farm.
            std::string crew_class;
            int crew_alive = 0;
            double crew_refill = 0.0;
            int crew_paid = 0;
            double crew_ammo = 0.0;  // each of the crew's deaths gives the nearest player this share of a shop bundle of ammo
            /// The crew in packs (the Nightmare U-8 rework workshop, answered 2026-12-28; the ask: "lickers instantly spawn and
            /// give you no room to breath"): none with the boss; `crew_alive` at once crew_first seconds after the boss is out,
            /// the next pack crew_refill seconds after the last of one fell (not each one as it falls), each from the map's
            /// points farthest from the players. crew_line is said crew_warn seconds before a pack comes ("" none). The
            /// boss's trips and scenes stop the clock (HoldNightmareAdds).
            bool crew_packs = false;
            double crew_first = 0.0;
            std::string crew_line;
            double crew_warn = 0.0;
            /// false: their grabs never finish a player (the same workshop: a Licker's pounce ends in its flinch, never its kill;
            /// the adapter turns the kill away).
            bool crew_finish = true;
            StringMap<std::vector<double>> tuning;  // over its map's (MapBoss::tuning)
        };
        std::vector<Own> own;
        struct Pay {
            double reward_mult = 1.5;  // its Naira
            std::string floor = "epic";  // its reward's lowest best
            int keys = 1;
            int run_perks = 3;            // after the reward, a pick of this many run-only perks (0: none)
            double last_credits_mult = 1.5;  // on a run's last arena, where no reward follows: the run's Credits times this
        } pay;
        int mixed_after = 13;  // past this arena of an endless run a Nightmare has a mutator on top (stack "endless"; 0: never)
        int only_from = 24;    // from this arena of an endless run there is no simple one (p-late; 0: never)
        [[nodiscard]] const Mutator* Find(std::string_view id) const {
            for (const Mutator& m : mutators) {
                if (m.id == id) return &m;
            }
            return nullptr;
        }
        [[nodiscard]] const Own* OwnOf(std::string_view unit_class) const {
            for (const Own& o : own) {
                if (o.boss == unit_class) return &o;
            }
            return nullptr;
        }
    } nightmare;

    /// The run lengths a player climbs (the user's ladder, 2026-11-07). A length first ends on its
    /// easy boss; beating it adds the hard ones as a choice; beating a hard one unlocks the length
    /// whose `unlocked_by` names it. A longer run also fights every shorter length's boss at that
    /// length's arena (the user, 2026-11-08: "you get 1 on 4 one on 8 and one on 12"), each with its
    /// own choice and health. The finale is one more arena after its `after` length's boss, in a run
    /// that beat a hard boss of every length in `needs_hard` ("if you take both alternate routes,
    /// then you get 13th stage"). Keys: "<length id>:easy", "<length id>:hard", "finale"
    /// (ProfileStats::bosses_beaten). Arenas from `growth_from_arena` on get harder a step each.
    /// Disabled: runs are run.arena_count long and end on any boss map.
    struct Ladder {
        bool enabled = false;
        struct Length {
            std::string id;
            std::string name;
            int arenas = 4;          // the boss arena included
            int easy_boss = -1;      // boss map keys (maps.json "stage" of a map with a boss)
            // Its alternates ("hard_boss": one map key or a list; empty: none), all offered once the
            // easy boss is beaten; beating any of them is the length's ":hard" (the user's 8: Mkono or
            // Jill, 2026-11-08).
            std::vector<int> hard_bosses;
            [[nodiscard]] bool IsHard(int key) const {
                return std::find(hard_bosses.begin(), hard_bosses.end(), key) != hard_bosses.end();
            }
            std::string unlocked_by;  // a beaten key; empty: open from the start
            double boss_hp_mult = 1.0;
        };
        std::vector<Length> lengths;  // in order of their arenas, each longer than the one before
        struct Finale {
            int boss = -1;  // -1: none
            std::string after;
            std::vector<std::string> needs_hard;  // lengths whose hard boss the run itself beat
            double boss_hp_mult = 1.0;
        } finale;
        /// Endless (the user, 2026-11-19: "add endless mode"; a player's "arenas will go on until
        /// death"): a run with no last arena. Its map reaches `boss_every` arenas ahead, the last of
        /// them a boss, and grows by `boss_every` more each time that boss falls; it ends when the
        /// players fall (or quit). Its bosses take the open lengths in turn, shortest first, each with
        /// the choices and boss_hp_mult a run of that length has (the easy boss, the hard ones once
        /// it is beaten), then the finale's boss once "finale" is beaten; each time round they have
        /// boss_hp_per_round more health. Rewards, refines and builds are paced as in a run of
        /// `paced_as`. A boss beaten here counts as beaten ("boss:<class>"), not for the ladder.
        struct Endless {
            std::string id;  // empty: no endless length
            std::string name = "Endless";
            std::string unlocked_by;  // a beaten key; empty: open from the start
            int boss_every = 4;
            double boss_hp_per_round = 0.25;
            std::string paced_as;  // a length id; empty: the longest length
            // Past arena `scramble_after` (the user, 2026-12-04: "after 13th stage we should just scramble them, and you get less
            // and less options and they are selected at random"): each boss arena offers bosses drawn at random among every
            // open one (the open lengths' choices and the finale's once beaten), as many as scramble_choices says for it (the
            // first scrambled boss arena the first count, then the next, the last for every one after); each keeps its own
            // length's boss_hp_mult with boss_hp_per_round more each time round. 0: never (the lengths in turn).
            int scramble_after = 0;
            std::vector<int> scramble_choices{3, 2, 1};
            [[nodiscard]] bool Is(std::string_view length_id) const { return !id.empty() && length_id == id; }
        } endless;
        // The game keeps health in 16 bits: a boss scaled past this has this much, and the player's damage to it is divided
        // by how far past it was, so its health still counts (the user, 2026-12-04: "the question is, do they scale?"). 0: none.
        int boss_hp_cap = 0;
        int growth_from_arena = 5;
        double incoming_per_arena = 0.0;   // enemies hit harder by this much a step
        double toughness_per_arena = 0.0;  // the player's damage is divided by 1 + this a step
        int budget_per_arena = 0;          // more enemies a step
        [[nodiscard]] const Length* Find(std::string_view id) const {
            for (const Length& l : lengths) {
                if (l.id == id) return &l;
            }
            return nullptr;
        }
        /// The lengths whose boss a run of `id` fights, at their own arenas: every length up to and
        /// including it (shortest first). Empty for an unknown id.
        [[nodiscard]] std::vector<const Length*> BossTiers(std::string_view id) const {
            std::vector<const Length*> out;
            const Length* target = Find(id);
            if (target == nullptr) return out;
            for (const Length& l : lengths) {
                if (l.arenas <= target->arenas) out.push_back(&l);
            }
            return out;
        }
        /// The length whose boss a run of `id` fights at `arena` (1-based); nullptr when none.
        [[nodiscard]] const Length* TierAt(std::string_view id, int arena) const {
            for (const Length* l : BossTiers(id)) {
                if (l->arenas == arena) return l;
            }
            return nullptr;
        }
        /// Steps of growth at `arena` (1-based): 0 before growth_from_arena.
        [[nodiscard]] int Steps(int arena) const { return enabled && arena >= growth_from_arena ? arena - growth_from_arena + 1 : 0; }
    } ladder;

    /// Ascension (rm/ascension.h; the user's Ascension Workshop, 2026-12-08). Level 1 opens once the profile holds `unlock`
    /// (a stats.bosses_beaten key: Uroboros Wesker) from a run that is no daily. One ladder for the profile: a win of a
    /// `climb_lengths` length (its last arena cleared; an endless run once past `endless_climb_arenas`) at the profile's
    /// top level opens the next, up to `levels` (the user's pick: "Only a Marathon win"). A run at level n plays with the
    /// first n `debuffs`, pays `credits_per_level` more Credits a level, and the boards rank its score `score_per_level`
    /// higher a level (the service's own copy of the number). Never in a daily or style run.
    struct Ascension {
        bool enabled = false;
        std::string unlock = "boss:uEm82";
        int levels = 15;
        std::vector<std::string> climb_lengths;
        int endless_climb_arenas = 12;
        double credits_per_level = 0.10;
        double score_per_level = 0.10;
        struct Debuff {
            std::string id;    // one of rm::AscensionDebuffIds()
            std::string name;  // "Thin wallet"
            std::string text;  // "Kills and clears pay 25% less Naira."
            StringMap<double> numbers;
            std::vector<double> add_at;  // bosses: the shares of health that call in adds
        };
        std::vector<Debuff> debuffs;  // level n plays with the first n
        /// The levels there are: `levels`, at most one a debuff.
        [[nodiscard]] int Levels() const {
            return enabled ? std::min(levels, static_cast<int>(debuffs.size())) : 0;
        }
        /// Bands on top of the debuffs (the New Enemies workshop, 2026-12-12, q.bands "bands": "each band of five changes the
        /// creatures"). From from_level on (each band adds to the ones below): elites may roll on these specials (b-elites, "A
        /// Licker beta, an Adjule or a Bui Kichwa can roll as the elite"), these specials come this many at a time (b-lickers,
        /// "two or three at a time"), this plaga form is among every arena's from threat 2 ("common Kipepeo"), a champion boss
        /// has at least this many affixes, the mods folder's heavyweights join (b-mods-late, the user's yes: "only from
        /// Ascension 6"), and every arena gets one of these heavyweights as a special (b-heavies, A11-15). `text`: the select
        /// tile's line (pq-tile).
        struct Band {
            int from_level = 0;
            std::string text;
            StringSet bow_elites;
            StringMap<int> packs;
            int common_plaga = 0;
            int champion_affixes = 0;
            bool mod_heavyweights = false;
            std::vector<std::string> heavy_specials;
        };
        std::vector<Band> bands;  // rising from_level
    } ascension;

    /// Plagas by threat (the New Enemies workshop, 2026-12-12, q.plagas "threat": "Any map's Majini can burst. More heads burst
    /// as the threat rises (1 in 7 at threat 1, 1 in 3 at 3 and 4), and the dangerous forms wait: Duvalia from threat 2, Kipepeo
    /// and Bui Kichwa from 3"). Each arena of a run is planned its forms (rm::PlanPlagas): the first form (Cephalo) and up to
    /// extra_forms of the others its threat level lets in (each loads with the stage, so a few, not all); a Majini of
    /// `carriers` the director spawns there carries one of them by chance_by_level, none otherwise (its descriptor's
    /// mPlagaType; the map's own profiles' plaga is replaced). Online too since 2026-12-23 (desk new-enemies-online: both PCs load
    /// the next arena's forms; RE5's own enemy message carries the type).
    struct Plagas {
        bool enabled = false;
        StringSet carriers;
        std::vector<double> chance_by_level;  // index level - 1; past the list its last
        struct Form {
            int type = 0;            // mPlagaType: 1 Cephalo, 2 Duvalia, 4 Kipepeo, 8 Bui Kichwa
            std::string unit_class;  // its class (uEm0d ...), loaded with the stage
            std::string name;
            int from_level = 1;
        };
        std::vector<Form> forms;  // the first is every arena's
        int extra_forms = 2;
        [[nodiscard]] double ChanceAt(int level) const {
            if (chance_by_level.empty()) return 0.0;
            const std::size_t i = std::min(chance_by_level.size(), static_cast<std::size_t>(std::max(1, level))) - 1;
            return chance_by_level[i];
        }
        [[nodiscard]] const Form* FindType(int type) const {
            for (const Form& f : forms)
                if (f.type == type) return &f;
            return nullptr;
        }
    } plagas;

    /// Enemy variants (q.variants "named": "A Majini made different by what it carries and one rule"; q.often "growing": "One
    /// kind an arena at threat 1 and 2, two kinds at 3 and 4. About 1 enemy in 8 is a variant"). Each arena from from_arena on
    /// is planned kinds_by_level kinds (rm::PlanVariants) among those its threat level lets in and its roster can wear; a
    /// regular enemy of a kind's classes is one by `chance` (no elite, no special). A kind's fields go into its descriptor (the
    /// shield, the dynamite), and the adapter plays its rule: hp_mult times its health, scale times its size, speed times its
    /// motions, vampiric_heal times a hit's damage back, a death blast when blast. Online too since 2026-12-23 (desk
    /// new-enemies-online: the heartbeat's units block names each one for the partner's copy).
    struct Variants {
        bool enabled = false;
        int from_arena = 2;
        double chance = 0.125;
        std::vector<int> kinds_by_level;  // index level - 1; past the list its last
        struct Kind {
            std::string id;
            std::string name;  // "Bomber"
            std::string text;  // ARENA INTEL's line
            StringSet classes;
            int from_level = 1;
            SpawnFields fields;
            double hp_mult = 1.0;
            double scale = 1.0;
            double speed = 1.0;
            double vampiric_heal = 0.0;
            bool blast = false;
        };
        std::vector<Kind> kinds;
        [[nodiscard]] int KindsAt(int level) const {
            if (kinds_by_level.empty()) return 0;
            return kinds_by_level[std::min(kinds_by_level.size(), static_cast<std::size_t>(std::max(1, level))) - 1];
        }
        [[nodiscard]] const Kind* Find(std::string_view id) const {
            for (const Kind& k : kinds)
                if (k.id == id) return &k;
            return nullptr;
        }
    } variants;

    /// Enemies from the mods folder (q.modjoin "own", 2026-12-12: "NEMESIS is a new heavyweight: a champion, a break-in and a
    /// champion boss, with his stats. His look is only in the arena where he plays"). Each wears one of `bases` (its mod's
    /// archives stand in for the game's in that arena alone) with its own health, speed and rules: `affixes` (elite affixes it
    /// always has, regen_* its own regeneration), `rule` ("mutate_half": speed_after times faster from half its health;
    /// "call_two": two Majini come when it shouts), and its banner names its maker (pq-credit). `heavy`: a heavyweight (a
    /// break-in, a champion boss, a band's special); otherwise a variant of its base (every one of that class in its arena
    /// wears it, hp_mult times its health). Joins runs from Ascension `from_ascension` (b-mods-late, the user's yes).
    struct EnemyMod {
        std::string id;
        std::string name;    // "Nemesis"
        std::vector<std::string> bases;  // the classes it can wear ("uEm23")
        bool heavy = true;
        int hp = 0;            // a heavyweight's health (a champion's before the run's growth; a break-in's as it is)
        double hp_mult = 1.0;  // a variant: its base's health times this
        double speed = 1.0;    // its motions this times the game's
        std::vector<std::string> affixes;
        double regen_per_second = 0.0;  // > 0: its regenerating's own numbers (else the elites')
        double regen_after = 0.0;
        std::string rule;
        double speed_after = 1.0;  // mutate_half's
        std::string title;   // a champion boss's title
        std::string line;    // its break-in line ("S.T.A.R.S...")
        std::string text;    // ARENA INTEL's line the first time
        int from_ascension = 0;
        double chance = 0.5;  // an eligible arena's chance of it (a break-in of its base, a champion of its base, a variant)
        // Its mod: where to get it (mods\Enemies\<drop_folder>: every .arc there dresses its bases where it plays; `files`, if
        // listed: the archives that must be there for it to count as found).
        std::string mod_name, author, url, download, drop_folder;
        std::vector<std::string> files;
        [[nodiscard]] bool Wears(std::string_view unit_class) const {
            return std::find(bases.begin(), bases.end(), unit_class) != bases.end();
        }
    };
    std::vector<EnemyMod> enemy_mods;
    [[nodiscard]] const EnemyMod* FindEnemyMod(std::string_view id) const {
        for (const EnemyMod& m : enemy_mods)
            if (m.id == id) return &m;
        return nullptr;
    }

    /// The first time a player meets a kind (pq-new: "the box says NEW and how it fights in one line"): its key (an enemy class,
    /// "variant:<id>", "mod:<id>") to its name and line.
    struct EnemyNote {
        std::string name;
        std::string text;
    };
    StringMap<EnemyNote> enemy_notes;

    /// Project Bingo (desk project-bingo-re4-enemies, answered 2026-12-15): the RE4 enemies of Cixon64's mod, their own models,
    /// moves and voices, from the player's own download in mods\Enemies\<drop_folder> (never in our package). Offline runs
    /// that are no daily only, and only while the adapter says the mod runs (RunController::SetProjectBingo): without it a run
    /// is what it was. Planned last with the run (rm/project_bingo.h PlanProjectBingo), on RunMapNode::bingo.
    struct ProjectBingo {
        bool enabled = false;
        std::string mod_name, author, url, drop_folder;
        std::string plugin;                // its DLL ("re4_enemies.dll")
        std::vector<std::string> credits;  // everybody the run's end names
        /// LOS ILUMINADOS (where "arena", when "any", zealots "robes"): a fork's arena whose every regular enemy is a Zealot,
        /// at most one node in each per_arenas arenas, its pay reward_mult times; now and then the Leader among them.
        struct Cult {
            std::string name;  // the arena's ("Los Iluminados")
            std::string line;  // said as it starts ("You hear chanting.")
            int from_arena = 3;
            int per_arenas = 4;
            double chance = 0.0;        // each such group of arenas has its node by this chance
            double reward_mult = 1.0;
            std::vector<int> maps;      // the maps it is fought on when the run's pool holds one (the RE4 fan maps, once in); else its node's
            // The "Los Iluminados on every map" workshop (2026-12-25, https://claude.ai/artifact/NQx2A3e9WmiVB43HPyNAfu): its
            // arena goes to one of those by this chance ("coin": 0.5), else it stays on its node's map; 1: always.
            double home_chance = 1.0;
            // ... "few": in ordinary arenas from from_arena on, this share of the regular enemies a Zealot (0: none).
            double mix_share = 0.0;
            std::string line_away;      // said instead of `line` when its arena is on none of its own maps ("": `line` there too)
            std::string unit_class;     // the game's class the mod builds a Zealot on ("uEm10")
            std::vector<std::int64_t> arms;  // what they carry, drawn alike (one listed twice comes twice as often)
            int max_alive = 0;          // > 0: at most this many at once, whatever the map and the threat allow
            std::string zealot_name, leader_name;
            double hp_mult = 1.0;       // a Zealot's health, times a Majini's
            double leader_hp_mult = 1.0;
            double leader_weight = 0.0;  // the Leader's weight in the picks beside a Zealot's 1; one alive at a time
            double guard_radius = 0.0;   // Zealots this near the standing Leader (engine units)
            double guard_cut = 0.0;      // ... take this share less damage
            std::vector<std::string> friends;  // enemy_mods ids that may break in there, when found
            double friend_chance = 0.0;
        } cult;
        /// The Bella Sisters (sisters "pair"): both break in together once `at` of the arena's enemies is dead; when one falls
        /// the other moves enrage_speed times as fast.
        struct Sisters {
            std::string name;
            std::string line;
            int from_level = 3;
            double chance = 0.0;    // each arena that can have them has them by this chance, in its break-in's place
            double at = 0.5;
            double min_span = 0.0;  // not on a map whose spawn points span less than this (engine units, corner to corner)
            std::string unit_class;
            int hp = 0;             // each one's
            double enrage_speed = 1.0;
        } sisters;
        /// El Gigante (giant "boss", cut "quarter"): a hard boss of `length`, on a map of his own (`key`, a copy of the arena
        /// `map` found by Content::FindMapByStage alone: no list, rotation or editor shows it).
        struct Giant {
            int key = -1;
            int map = -1;
            std::string length;
            std::string unit_class;
            std::string name;
            std::string article;
            std::string line;
            std::string music;
            int hp = 0;
            std::vector<std::array<double, 3>> points;  // where he may appear, of the map's points
            // His fight (the user's "split", 2026-12-16; adapters/re5/src/bingo_cuts.h): shots take shot_share of his health and he
            // kneels, a climb cut_share; and again, until nothing is left. The damage it takes until he kneels: kneel_mult times
            // his full health, retry_mult of that when the climb was missed. parasite_hp: each parasite's that comes out of him.
            double shot_share = 0.15;
            double cut_share = 0.35;
            double kneel_mult = 0.8;
            double retry_mult = 0.5;
            int parasite_hp = 1000;
        } giant;
        [[nodiscard]] bool IsGiant(int map_key) const { return enabled && giant.key >= 0 && map_key == giant.key; }
    } project_bingo;

    /// Nemesis as a boss (desk nemesis-as-a-boss; the workshop answered 2026-12-25, https://claude.ai/artifact/XozXw3sDXawYUGbiRVD2rR):
    /// with his mod found in the mods folder (`mod`, an enemy_mods id) he is one of `length`'s hard bosses, from Ascension 0, alone,
    /// in three acts. His arena: the fan map `fan_map` (a fan_maps.known id) under `fan_key` when it plays here (offline, its maker
    /// credited), else map `map` under `key` (a campaign area's number, so that it plays online too), always in the look `look`.
    /// Content::FindMapByStage finds both; no list, rotation or editor shows them (as El Gigante's). `boss`: a maps.json boss
    /// block, its phases his knees and its tuning his acts (rockets_from, hunt_from, ...: adapters/re5 nemesis_fight.h).
    struct Nemesis {
        bool enabled = false;
        std::string mod;
        std::string length;
        int key = -1;
        int map = -1;
        std::string arena_name;  // that arena's ("" the map's own): never another map's, online tells maps by their names
        std::string look;
        int fan_key = -1;
        std::string fan_map;
        MapBoss boss;
        [[nodiscard]] bool Is(int map_key) const { return enabled && map_key >= 0 && (map_key == key || map_key == fan_key); }
    } nemesis;

    /// Fan-made maps out of mods\Maps (rm/fan_maps.h; the New Maps and Arenas workshop, 2026-12-15): which downloads are known by
    /// name and maker, and how heavy one may be for a game without the 4GB Patch. Any other map found there plays too, under
    /// its own name.
    struct FanMaps {
        bool enabled = false;
        /// A game limited to 2 GB of memory has about 600 MB of it free in a menu: the most such a map may take there (its
        /// archive, its textures and the rest of it, MB).
        double plain_file_mb = 0.0, plain_textures_mb = 0.0, plain_heap_mb = 0.0;
        /// The most grenades and herbs of its maker's own that such a map keeps, spread over it; its guns, ammo and sprays never
        /// stay (the Things I've Noticed workshop, 2026-12-16).
        int floor_grenades = 12, floor_herbs = 14;
        struct Known {
            std::string id;    // "fan_the_alleyway"
            std::string name;  // the menus'
            std::string match;  // of a download with several maps: the word in its folder's or its own name that tells this one
            bool cult = false;  // an RE4 map: Los Iluminados' home
            std::string mod_name, author, url, drop_folder;
            /// Its page's number, the last of its url ("1072"): the downloads carry it in their names.
            [[nodiscard]] std::string Number() const { return url.substr(url.find_last_of('/') + 1); }
        };
        std::vector<Known> known;
    } fan_maps;

    /// More flash grenades where plagas are common (pq-flash): from threat level from_level the shop's and chests' flash grenade
    /// (item `item`) is weight_mult times as likely.
    struct FlashGrenades {
        std::string item;
        int from_level = 0;
        double weight_mult = 1.0;
    } flash_grenades;
};

/// Grades an arena: time points (2/1/0 vs par) + damage points (2 no damage, 1 low, 0).
/// 4 = S, 3 = A, 2 = B, otherwise C. Any death forces C.
Rating ComputeRating(const EconomyConfig::RatingRules& rules, double time_seconds,
                     double par_seconds, double damage_taken, double hp_max, int deaths);

/// Supplies to raise a weapon from current_level to current_level+1 (nullopt at max level).
/// An uncapped weapon (a skin build's) keeps levelling: past the cost table each level costs
/// the table's last step plus half of it per level beyond.
std::optional<std::int64_t> UpgradeCost(const EconomyConfig& economy, int current_level, bool uncapped = false);
/// A shop's chance of offering a refine in a run of this length (each NEW STOCK rolls it again).
double RefineShopChance(const EconomyConfig::Refine& refine, std::string_view length_id, int arena_count);

/// Naira as players read it: as it is below 10000, then "12.5K", "125K", "1.2M" (rounded down, never more than there is).
std::string FormatNaira(std::int64_t amount);
/// The Naira sign (U+20A6, UTF-8) and an amount after it as FormatNaira reads it: "₦2000", "₦12.5K", "-₦150" (the user,
/// 2026-11-29: "Make naira the actual symbol instead of the name").
inline constexpr const char* kNairaSign = "\xE2\x82\xA6";
std::string NairaText(std::int64_t amount);
/// Credits as the menus write them (the SHOP, STATISTICS; the user, 2026-12-02): the whole amount with its thousands
/// grouped and the word after it, "1,080 credits", "1 credit".
std::string CreditsText(std::int64_t amount);

/// Damage bonus (fraction) contributed by weapon level: (level-1) * damage_pct_per_level / 100.
double LevelDamageBonus(const EconomyConfig& economy, int level);

enum class TxResult { Applied, AlreadyApplied, InvalidAmount, InsufficientFunds, InvalidId };
std::string_view TxResultName(TxResult r);

/// Balance with an idempotency log. Every mutation names a transaction id; re-applying an
/// id is a no-op reporting AlreadyApplied. Negative amounts and overdrafts are rejected, so
/// the balance can never go below zero.
class Ledger {
public:
    Ledger() = default;
    explicit Ledger(std::int64_t opening_balance);

    TxResult Credit(std::string_view tx_id, std::int64_t amount);
    TxResult Debit(std::string_view tx_id, std::int64_t amount);
    /// Reverts an applied transaction (used to roll back a debit when the grant step fails).
    /// Refuses if the id is unknown or reverting would make the balance negative.
    bool Rollback(std::string_view tx_id);

    [[nodiscard]] std::int64_t balance() const { return balance_; }
    [[nodiscard]] bool Contains(std::string_view tx_id) const;
    /// Applied transaction id -> signed delta.
    [[nodiscard]] const StringMap<std::int64_t>& transactions() const { return transactions_; }

    /// Rebuilds a ledger from persisted state (balance must be >= 0).
    static Ledger Restore(std::int64_t balance, StringMap<std::int64_t> transactions);

private:
    std::int64_t balance_ = 0;
    StringMap<std::int64_t> transactions_;
};

}  // namespace rm
