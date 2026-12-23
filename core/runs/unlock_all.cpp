#include "rm/unlock_all.h"

#include <algorithm>
#include <string>

#include "rm/content.h"
#include "rm/profile.h"
#include "rm/project_bingo.h"

namespace rm {

std::string_view ProfileFileName(bool everything_unlocked) { return everything_unlocked ? "profile.unlocked.json" : "profile.json"; }

void UnlockEverything(Profile& profile, const Content& content) {
    for (const CharacterDef& character : content.characters()) {
        profile.unlocked_characters.insert(character.id);
        for (const SkinDef& skin : character.skins) profile.unlocked_characters.insert(skin.id);  // skins share the set
    }
    for (const PerkDef& perk : content.perks()) profile.unlocked_perks.insert(perk.id);
    for (const WeaponBaseDef& weapon : content.weapons()) profile.unlocked_weapons.insert(weapon.id);
    const EconomyConfig& economy = content.economy();
    for (const auto& length : economy.ladder.lengths) {
        profile.stats.bosses_beaten.insert(length.id + ":easy");
        profile.stats.bosses_beaten.insert(length.id + ":hard");
    }
    profile.stats.bosses_beaten.insert("finale");
    // Project Bingo's El Gigante beaten: his Nightmare is drawn only after his plain win (the Nightmare El Gigante workshop).
    if (economy.project_bingo.giant.key >= 0) profile.stats.bosses_beaten.insert("boss:" + std::string(bingo::kElGigante));
    if (!economy.refine.exotic_unlocked_by.empty()) profile.stats.bosses_beaten.insert(economy.refine.exotic_unlocked_by);
    // Every Ascension level (the user's page: "The unlocked package opens every level. Its runs still never post.").
    profile.ascension.open = std::max(profile.ascension.open, economy.ascension.Levels());
    // Every level open, but the runs start at OFF: "your highest" would make the unlocked package's every run the hardest.
    if (profile.ascension.pick < 0) profile.ascension.pick = 0;
    (void)profile.credits.Credit("test:everything_unlocked", 99999);  // once: the ledger keeps the id
}

}  // namespace rm
