// The New Enemies workshop (desk new-enemies, answered 2026-12-12): plagas by threat, enemy variants, Ascension's bands
// (BOW elites, packs, heavyweights on every map), the mods folder's enemies and the champion boss's affixes, planned with the
// run so each arena's stage loads what it will field.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "rm/common.h"
#include "rm/economy.h"
#include "rm/rng.h"
#include "rm/routes.h"

namespace rm {

class Content;

/// What the run's planning of its new enemies depends on besides the content.
struct NewEnemyContext {
    int threat_add = 0;        // Ascension's Higher threat (as BeginArena raises each arena's level)
    int common_plaga = 0;      // an Ascension band's form among every arena's from threat 2 (0: none)
    std::vector<std::string> heavy_specials;  // an Ascension band's heavyweights: one in every arena
    StringSet installed_mods;  // the enemy mods (EconomyConfig::EnemyMod ids) whose files the adapter found
    int ascension = 0;         // the run's Ascension level (EnemyMod::from_ascension)
    bool mod_heavyweights = false;  // an Ascension band lets the mods folder's heavyweights in (b-mods-late: from A6)
};

/// A node's threat level as BeginArena will hold its arena to (0: threat levels off).
int NodeLevel(const Content& content, const RunMapNode& node, int arena, int threat_add);

/// Plagas by threat (EconomyConfig::Plagas): each node that is no boss arena gets its forms: the first form and up to
/// extra_forms of the others its level lets in (ctx.common_plaga first from level 2). Clears every node when off.
void PlanPlagas(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx);

/// Variants (EconomyConfig::Variants): each node from from_arena on that is no boss arena or champion fight gets KindsAt(level)
/// distinct kinds among those at or under its level whose classes its map or its normal guests field. Plan the guests first.
/// Clears every node when off.
void PlanVariants(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx);

/// An Ascension band's heavyweights (ctx.heavy_specials, b-heavies "A11-15"): each node from run_rosters.from_arena on that
/// is no boss arena or champion fight and fields none of them gets one as a guest (one that travels). Plan the run's guests
/// first and its break-ins after.
void PlanHeavySpecials(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx);

/// The mods folder's enemies (EconomyConfig::EnemyMod) in ctx.installed_mods, from their from_ascension (a heavyweight only
/// with ctx.mod_heavyweights): a heavyweight takes
/// a node's break-in, champion fight or band special of one of its bases by its chance (one draw each eligible node); a
/// variant a node whose map or guests field its base. One mod a node. Plan guests, heavy specials, champions and break-ins
/// first. Clears every node's mod_enemy first.
void PlanEnemyMods(const Content& content, Rng& rng, RunMap& map, const NewEnemyContext& ctx);

/// A champion boss's affixes at `arena` (EconomyConfig::Champions::Boss): one for each of affix_arenas reached, at least
/// `at_least` (an Ascension band's), drawn without repeats from its affixes by the seed's own stream for that arena.
std::vector<std::string> ChampionBossAffixes(const EconomyConfig::Champions& champions, std::uint64_t seed, int arena, int at_least);

}  // namespace rm
