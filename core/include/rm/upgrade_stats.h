#pragma once

// What a shop upgrade or a refine does to a gun, line by line (the user's Shop Upgrade workshop, 2026-12-07: "weapon upgrades
// should tell you what statistics upgadre you get so basically now -> after, refinement, when open should have a small
// animation revealing the affix"). Their answers: only what changes, in percent from the gun's start; a refine's new bonus
// stays secret until it is bought or picked, the rest of it is shown.

#include <string>
#include <vector>

#include "rm/gun_levels.h"
#include "rm/weapons.h"

namespace rm {

class Content;

/// One line: its label in capitals and the two values as the shop writes them ("DAMAGE", "+8%", "+16%").
struct StatChange {
    std::string label;
    std::string now;
    std::string after;
    bool operator==(const StatChange&) const = default;
};

/// What an upgrade of `gun` from `level` to level + 1 moves that the content knows: the damage its level adds, then its
/// per_level extras (the special guns'), each only where it changes. The game's own tables' lines (rounds, reload, fire
/// rate, piercing, critical) are the adapter's (GunTableChanges).
std::vector<StatChange> UpgradeStats(const Content& content, const WeaponInstance& gun, int level);
/// A gun's per_level extras at `steps_now` and `steps_after` levels above 1, each only where it changes.
std::vector<StatChange> LevelPerkChanges(const WeaponLevelPerks& per_level, int steps_now, int steps_after);
/// The game's own level tables between two sets of levels: rounds (a count), reload time, fire rate and critical (percents
/// from the gun's level 0), piercing (enemies a shot goes through), each only where it changes. Levels outside the tables
/// give no line.
std::vector<StatChange> GunTableChanges(const GunLevelTables& tables, const GunStatLevels& now, const GunStatLevels& after);

/// A refine's parts: the sure ones (the rarity it reaches, its bonuses now -> after, an element to choose at Epic, its
/// element's evolution at Legendary) and what it adds by chance (new bonuses, new legendary effects): the secret until it is
/// bought or picked as a reward. A refine is rolled when it is offered either way.
struct RefineSummary {
    Rarity from = Rarity::Common;
    Rarity to = Rarity::Common;
    std::vector<StatChange> grow;    // its bonuses, now -> after
    struct Gain {
        bool effect = false;  // a legendary effect (else a bonus or an element)
        std::string text;     // DescribeAffix's or DescribeElement's line
    };
    std::vector<Gain> gains;
    std::string element;          // the sure element part: "Choose its element: ...", "Incendiary evolves into ..." ("" none)
    bool element_choice = false;  // an element to choose after it (RunController::ChooseElement)
};
/// A gun's lines as the menus write them: its element first (evolved, or the choice it waits for), then its legendary
/// effects, then its bonuses (the shop's and the rewards' gun detail, joined; the online screens write them on each PC).
std::vector<std::string> WeaponLines(const WeaponInstance& w, const Content& content);
/// `now` is the gun as it is (nullptr: unknown, nothing grows), `refined` the gun one tier up (rm::RefineWeapon).
RefineSummary DescribeRefine(const WeaponInstance* now, const WeaponInstance& refined, const Content& content);
/// The refine in one text, for the rewards' and the shop's line, the online rows and the logs: "Becomes Epic." then its
/// bonuses' growth, its gains (only when `reveal`; else `secret`, "A new bonus, revealed when you buy it."), its element.
std::string RefineText(const RefineSummary& refine, const Content& content, bool reveal, const std::string& secret);

}  // namespace rm
