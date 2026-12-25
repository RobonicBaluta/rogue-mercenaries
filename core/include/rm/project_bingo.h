// Project Bingo (desk project-bingo-re4-enemies, the user's answers of 2026-12-15): the RE4 enemies of Cixon64's mod in a run.
// Los Iluminados (a fork's arena of Zealots and their Leader), the Bella Sisters breaking in together, and El Gigante as a hard
// boss (arena 8, on the Savanna, since 2026-12-16). Planned with the run, last, so nothing else of a run moves when the mod is there; and nothing at all without it.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"
#include "rm/director.h"
#include "rm/economy.h"
#include "rm/routes.h"

namespace rm {

class Content;

namespace bingo {
// RunMapNode::bingo, and the parts the adapter reports ready (RunController::SetBingoReady).
inline constexpr std::string_view kCult = "cult";
inline constexpr std::string_view kSisters = "sisters";
inline constexpr std::string_view kGiant = "giant";
// A few Zealots among an ordinary arena's own enemies (Cult::mix_share; the "Los Iluminados on every map" workshop's "few",
// 2026-12-25): the cult's files, no arena of theirs.
inline constexpr std::string_view kZealots = "zealots";
/// The part whose files `part` needs read (kZealots: the cult's); any other, its own.
constexpr std::string_view FilesOf(std::string_view part) { return part == kZealots ? kCult : part; }
// MapEnemy::form and SpawnRequest::form: which of the mod's enemies.
inline constexpr std::string_view kZealot = "zealot";
inline constexpr std::string_view kLeader = "leader";
inline constexpr std::string_view kSisterA = "sister_a";
inline constexpr std::string_view kSisterB = "sister_b";
inline constexpr std::string_view kElGigante = "el_gigante";
}  // namespace bingo

/// What the planning depends on besides the content.
struct ProjectBingoContext {
    // The mod runs (the adapter), this run may have its enemies (offline, no daily, no style) and the game the room for them.
    bool cult = false;
    bool sisters = false;
    bool zealots = false;  // ... and a few Zealots among ordinary arenas' enemies (Cult::mix_share)
    // Its first tests (adapter.json "test_project_bingo"): every open node of arena 2 is the cult's and of arena 3 the Sisters'.
    bool test = false;
    int threat_add = 0;        // Ascension's Higher threat
    StringSet installed_mods;  // enemy mods found (Cult::friends)
    std::vector<int> pool;     // the run's maps (Cult::maps)
};

/// The spawn points' reach across the floor, corner to corner (engine units); 0 without points.
double MapSpan(const MapDef& map);

/// Marks the run map's nodes (RunMapNode::bingo), each from a stream of its own by its place, so a grown endless map keeps the
/// earlier ones' marks. "cult": in each group of Cult::per_arenas arenas, by its chance, one node of a fork from from_arena on
/// that is no boss arena, champion fight or stop; its guests, break-in, plagas, variants and mod enemy go, a friend may break
/// in; on one of its own maps (Cult::maps, the RE4 fan maps) by Cult::home_chance when the run has one. "sisters": any other
/// such node at Sisters::from_level or more on a map wide enough, by chance, in its break-in's place (never where a mod's enemy
/// already plays; nor does the cult). "zealots": every other such node from Cult::from_arena on, nothing of it taken (the
/// arena gets its Zealots at its start: MixZealots). Plan everything else first. A part that is not there marks nothing. What
/// a mark takes the place of stays in RunMapNode::taken.
void PlanProjectBingo(const Content& content, std::uint64_t seed, RunMap& map, const ProjectBingoContext& ctx);
/// The node as it was before its mark (the mod is gone, or its files do not fit): an ordinary arena, on the map it has now.
void GiveBack(RunMapNode& node);

/// The cult arena's roster: the Zealots and their Leader.
std::vector<MapEnemy> CultRoster(const EconomyConfig::ProjectBingo& cfg);
/// An ordinary arena's roster with the cult's Zealot (no Leader) among its regular enemies, weighted to Cult::mix_share of
/// their picks; unchanged with no regular enemy or no share. The director makes no elite, plaga or variant of it.
void MixZealots(std::vector<MapEnemy>& roster, const EconomyConfig::ProjectBingo& cfg);
/// The line Los Iluminados' arena starts with on the map `stage`: Cult::line on one of their own (Cult::maps, an RE4 fan
/// map), Cult::line_away elsewhere (when set).
const std::string& CultLine(const Content& content, int stage);
/// The Bella Sisters as a break-in: one and her partner. hp_mult: two players' (EconomyConfig::Coop::boss_hp_mult).
ArenaThreat::BreakIn SistersBreakIn(const EconomyConfig::ProjectBingo& cfg, double hp_mult);
/// El Gigante's arena: the map it is fought on under his own key, with him as its boss.
MapDef GiantMap(const EconomyConfig::ProjectBingo& cfg, const MapDef& on);

}  // namespace rm
