#pragma once

// What a supply perk hands a skin at the run's start, and the words the menus show for it.
//
// The user's Wesker Supply Perk workshop (2026-12-09), from the ask "he can't get the S&W so he gets something else, but
// it confuses people, make a way to solve all our issues with this while still having a supply perk": every skin's supply
// gun is one it can hold (perks.json "skin_effects" names another for a skin that cannot hold the perk's own), and the
// PERKS and SHOP rows say exactly what the worn skin gets, from this same lookup (so a row cannot name one gun while the
// run hands over another).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rm/characters.h"
#include "rm/content.h"
#include "rm/perks.h"
#include "rm/rarity.h"

namespace rm {

/// The game item the build hands out for `item` (its items_as: Safari Chris's bombs for grenades), else `item`.
std::int64_t ItemAsGameItem(const SkinBuild& build, std::int64_t item);

/// A supply perk's gun for a build: `listed` the gun of the perk's item (already through ItemAsGameItem), `given` the one
/// the build really gets. A gun the build cannot use comes as a usable gun of its kind, the build's own list first (the
/// Perk Workshop, 2026-11-24); none such: `given` is null. Both null: the item is no gun.
struct PerkGun {
    const WeaponBaseDef* listed = nullptr;
    const WeaponBaseDef* given = nullptr;
};
PerkGun PerkGunFor(const Content& content, const SkinBuild& build, std::int64_t item);

/// Whether the build's damage favours the gun's kind (category_damage above 0): a supply perk's gun then comes epic, not
/// rare (RunController::SettleStartingGuns).
bool FavouredKind(const SkinBuild& build, const WeaponBaseDef& gun);

/// The perk's start-item effects for a skin: its skin_effects' list for that skin, else its own item_on_start effects.
std::vector<const EffectDef*> StartItemEffects(const PerkDef& perk, std::string_view skin_id);

/// One item a supply perk hands over at the run's start.
struct SupplyGift {
    std::int64_t game_item = -1;            // after items_as, a gun the build cannot hold swapped for its stand-in
    int count = 1;
    const WeaponBaseDef* gun = nullptr;     // the gun, when the item is one
    const WeaponBaseDef* listed = nullptr;  // the perk's own gun, when a stand-in came in its place
};

/// Everything a supply perk hands a build. `nothing`: a gun the build cannot hold and no stand-in, so none of the perk's
/// items come (rounds for a gun the player never holds).
struct SupplyGifts {
    std::vector<SupplyGift> items;
    bool nothing = false;
    /// The first gun among them (a supply perk hands over one), else null.
    [[nodiscard]] const SupplyGift* Gun() const;
};
SupplyGifts SupplyGiftsFor(const Content& content, const PerkDef& perk, const SkinBuild& build, std::string_view skin_id,
                           int stacks = 1);

/// Whether a supply perk hands over a gun to any skin (its row is then written from the gifts).
bool GivesGun(const Content& content, const PerkDef& perk);

/// What a gun supply perk gives a skin of `character`, in words for the PERKS rows: "STARS Wesker starts with a Lightning
/// Hawk and 6 magnum rounds.", "RE4 Wesker starts with his Lightning Hawk made Epic, and 6 magnum rounds.". The skin is
/// named when the perk's gift differs between the character's skins. Empty when the perk hands over no gun (its own
/// description stands).
std::string SupplyGunText(const Content& content, const PerkDef& perk, const CharacterDef& character, const SkinDef& skin);

/// The perk's row where no skin is worn yet (the SHOP): what most of the character's skins get, then each other skin's gun
/// ("As STARS, a Lightning Hawk."). Empty when the perk hands over no gun.
std::string SupplyGunShopText(const Content& content, const PerkDef& perk);

/// What a gun supply perk handed over, for the first arena's start line (the HUD's messages, whose font has '+'):
/// "Lightning Hawk + 6 magnum rounds", "Lightning Hawk made Epic + 6 magnum rounds". Empty when the perk hands over no gun
/// or nothing at all.
std::string SupplyStartLine(const Content& content, const PerkDef& perk, const SkinBuild& build, std::string_view skin_id,
                            int stacks = 1);

}  // namespace rm
