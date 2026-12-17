#pragma once

#include <functional>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "rm/rng.h"

namespace rm {

class Content;
struct PerkDef;

struct RouteModifiers {
    double incoming_damage_mult = 1.0;
    double outgoing_damage_mult = 1.0;
    double par_time_seconds = 180.0;
};

/// An encounter route (configs/routes.json): which arena variant to fight next and how it pays.
struct RouteDef {
    std::string id;
    std::string name;
    std::string description;
    bool enabled = true;
    int difficulty_tier = 1;  // 1..3
    int enemy_budget = 0;     // finite number of player kills that completes the arena
    double reward_mult = 1.0;   // scales supplies (per kill, clear, bundles)
    double rarity_bonus = 0.0;  // shifts reward/shop rarity weights (see ShiftRarityWeights)
    double elite_chance = 0.0;  // reserved: must be 0 until an adapter supports elites
    double credit_mult = 1.0;
    /// Chance that this route is offered carrying a curse perk (risk for reward).
    double curse_chance = 0.0;
    RouteModifiers modifiers;
};

/// One option on the route-selection screen: a node of the next layer of the run map. A
/// non-empty curse is granted when chosen.
struct RouteChoice {
    std::string route_id;
    std::string curse_perk_id;
    int map_key = -1;  // the arena (maps.json "stage" key); -1: the adapter picks one
    int node = -1;     // the node's index in its layer
};

/// Shared co-op rule. Wait for every vote, then draw among the players' picks
/// if they disagree. Returns -1 for an incomplete vote.
int ResolveRouteVote(std::span<const int> picks);

/// One arena of the run map: where (map key) and how it is fought (route: tier, budget, rewards).
struct RunMapNode {
    int map_key = -1;
    std::string route_id;
    std::vector<int> next;  // the nodes of the following layer it leads to
    /// Enemy classes of other maps this arena adds to its map's own (ROADMAP M3.3,
    /// rm::PlanRunRosters); empty: the map's own roster.
    std::vector<std::string> guests;
    /// A champion fight (EconomyConfig::Champions; online runs made with RunControllerOptions::champions): the map's own
    /// heavyweight alone, where an offline run would fight a boss.
    bool champion = false;
    /// A big one breaking in midway (EconomyConfig::BreakIns, rm::PlanBreakIns): its class; empty: none.
    std::string break_in;
    /// A "?" stop (rm/stops.h MarkStops): a scene with choices in place of the arena; its map is where it is (its
    /// picture, and the arena of a fight it turns into).
    bool stop = false;
    /// Plagas by threat (EconomyConfig::Plagas, rm::PlanPlagas): the mPlagaType forms its Majini may carry (each loads with
    /// the stage); empty: its map's own profiles'.
    std::vector<int> plagas;
    /// Variants (EconomyConfig::Variants, rm::PlanVariants): the kinds its regular enemies may be; empty: none.
    std::vector<std::string> variants;
    /// An enemy from the mods folder (EconomyConfig::EnemyMod, rm::PlanEnemyMods): its id; it is this arena's break-in or
    /// champion (a heavyweight), its band special, or every one of its base class here (a variant). Empty: none.
    std::string mod_enemy;
    /// Project Bingo (EconomyConfig::ProjectBingo, rm/project_bingo.h): "cult" (Los Iluminados: every regular enemy a Zealot)
    /// or "sisters" (the Bella Sisters break in midway). Empty: none.
    std::string bingo;
    /// What that mark took the place of: given back (rm::GiveBack) when the mod's enemies cannot come after all.
    struct Taken {
        std::vector<std::string> guests;
        std::string break_in;
        std::vector<int> plagas;
        std::vector<std::string> variants;
    };
    Taken taken;
    /// The look its map is fought in (EconomyConfig::MapLooks, rm::PlanLooks): night, fog; empty: the map's own. Read it
    /// with rm::LookOf.
    std::string look;
    /// A Nightmare boss (EconomyConfig::Nightmare, rm/nightmare.h): "own" (its boss's own difficulty) and the ids of its
    /// mutators; empty: the boss as it is, or no boss arena.
    std::vector<std::string> nightmare;
};

/// The arenas of a run, generated when it starts: one layer per arena, the first holding only
/// the starting arena. The start leads to every node of layer 1; every other node to two
/// neighbouring nodes of the next layer, whose tiers differ (a safer and a harder option), so a
/// choice also decides which arenas can follow.
struct RunMap {
    std::vector<std::vector<RunMapNode>> layers;
};

/// economy run.arena_count layers of economy run_map.width nodes. Layer 0 is the starting route
/// on `first` (or an arena drawn from `arenas` when -1); layer d >= 1 alternates the d-th and
/// (d+1)-th lowest enabled tiers (the highest repeats). Arenas come from `arenas` (map keys the
/// adapter can load; empty: every map_key stays -1), distinct within a layer and never the
/// arena a node is reached from, while there are enough of them; none comes twice on a run's map until every other that fits
/// its node has come (the New Maps and Arenas workshop, 2026-12-15, "repeat"). Boss arenas (maps with a
/// boss) only fill the last layer: up to `width` of them, reached from every node before, fought
/// with a route of the highest tier.
RunMap GenerateRunMap(const Content& content, Rng& rng, const std::vector<int>& arenas, int first);

/// A run's shape from its ladder length (EconomyConfig::Ladder): `layers` arenas in all, its last
/// fought layer exactly `bosses` (in this order: the easy one, then the hard ones when open), and
/// when `finale` >= 0 one more layer after them with that boss map alone. `earlier_bosses` puts
/// boss layers inside the run too (arena number, 1-based, to its bosses in order): the shorter
/// lengths' bosses at their own arenas (the user, 2026-11-08: "you get 1 on 4 one on 8 and one on
/// 12"). Every node of a boss layer leads to every node of the next layer.
struct RunMapPlan {
    int layers = 4;
    std::vector<int> bosses;
    int finale = -1;
    std::map<int, std::vector<int>> earlier_bosses;
    /// The line the arenas are drawn from, among those used as often on this map: `fresh` first (a pack's maps this player has
    /// not fought on yet, one a layer, so a run can pass by each), then the rest, then `last` (the last run's).
    std::set<int> fresh;
    std::set<int> last;
    /// An endless run's map grown: its layers so far, taken as they are (so the new ones count what they hold). nullptr: none.
    const std::vector<std::vector<RunMapNode>>* kept = nullptr;
    int boss_width = 0;  // > 0: a boss layer holds up to this many, not the map's width (El Gigante beside three others)
};
RunMap GenerateRunMap(const Content& content, Rng& rng, const std::vector<int>& arenas, int first, const RunMapPlan& plan);
/// Whether two map keys are different files of one stage (MapDef::SharesStage: a fan map and the stage it is made over).
bool SharesStage(const Content& content, int a, int b);

/// Rolls the curses of route choices: a choice whose route has curse_chance may carry one curse
/// accepted by `curse_allowed`, different from the other choices' curses.
void RollRouteCurses(const Content& content, Rng& rng, std::vector<RouteChoice>& choices,
                     const std::function<bool(const PerkDef&)>& curse_allowed);

}  // namespace rm
