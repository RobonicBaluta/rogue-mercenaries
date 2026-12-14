#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"

namespace rm {

/// Ascension (the user's Ascension Workshop, 2026-12-08: "ascension levels once you finish uroboros wesker, basically each
/// ascension you get a debuff that makes the run harder"). Level 0 is the game as it was; a run at level n plays with the
/// first n debuffs of EconomyConfig::Ascension::debuffs, each kept by the levels above it. What a level's debuffs come to,
/// the numbers each part of the run reads (1, 0 or -1: unchanged):
struct AscensionMods {
    int level = 0;
    double supplies_mult = 1.0;       // wallet: kills and clears pay this times their Naira
    double heal_fraction = -1.0;      // heal: the shop's heal gives back this share of health (-1: the shop's own)
    bool elites_from_start = false;   // elites: they can come from the first arena ...
    double elite_chance_mult = 1.0;   // ... this times as often ...
    int elite_max_alive = 0;          // ... this many alive at once (0: the config's)
    double price_mult = 1.0;          // prices: every shop price this times, NEW STOCK included
    double incoming_mult = 1.0;       // hits: enemies' damage to the players this times
    double budget_mult = 1.0;         // crowd: this times the enemies an arena ...
    int alive_add = 0;                // ... and this many more alive at once
    int reward_choices = 0;           // choices: the reward after an arena offers this many (0: the config's)
    int threat_add = 0;               // threat: every arena this many threat levels up
    double enemy_hp_mult = 1.0;       // hides: regular enemies' health this times
    double boss_hp_mult = 1.0;        // bosses: a boss's health this times ...
    std::vector<double> boss_add_at;  // ... and as it falls past each of these shares of it ...
    int boss_adds = 0;                // ... it calls in this many of the map's regular enemies
    bool cursed_start = false;        // cursed: the run starts with one of the "?" stops' curses
    int break_in_from_arena = 0;      // breakins: a big one can break in from this arena (0: the config's) ...
    double break_in_chance = -1.0;    // ... this likely (-1: the config's)
    int break_in_from_level = 0;      // ... from this threat level (0: the config's)
    double enemy_speed = 1.0;         // swift: regular enemies' motions this much faster
    double key_drop_mult = 1.0;       // keys: keys drop this times as often
    bool empty_start = false;         // broke: the run starts with no Naira
    int shop_rerolls = -1;            // rerolls: at most this many rerolls bought in a shop (-1: the config's)
    // Its bands (EconomyConfig::Ascension::Band, the New Enemies workshop), each reached one adding to those below:
    int band = 0;                             // how many bands it reached
    StringSet bow_elites;                     // specials that may roll as elites
    StringMap<int> packs;                     // specials kept this many at a time
    int common_plaga = 0;                     // a plaga form among every arena's from threat 2
    int champion_affixes = 0;                 // a champion boss's affixes at least
    bool mod_heavyweights = false;            // the mods folder's heavyweights join
    std::vector<std::string> heavy_specials;  // one of these in every arena
    std::vector<std::string> band_texts;      // each band's line (the select tile's, pq-tile)

    [[nodiscard]] bool any() const { return level > 0; }
};

/// The debuffs a level plays with (its first `level` debuffs, clamped to the ladder's levels) and their numbers.
AscensionMods ResolveAscension(const EconomyConfig::Ascension& config, int level);

/// The debuff ids the code knows (each with its own numbers in economy.json), for the loader.
const std::vector<std::string_view>& AscensionDebuffIds();
/// The numbers a debuff id reads (the loader refuses any other key).
std::vector<std::string_view> AscensionDebuffKeys(std::string_view id);

}  // namespace rm
