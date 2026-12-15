#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "rm/characters.h"
#include "rm/common.h"
#include "rm/director.h"
#include "rm/economy.h"
#include "rm/perks.h"
#include "rm/routes.h"
#include "rm/missions.h"
#include "rm/stops.h"
#include "rm/weapons.h"

namespace rm {

class Content;

/// Raw JSON text of the five content files (used by tests and LoadFromDirectory).
struct ContentSources {
    std::string perks;       // perks.json
    std::string weapons;     // weapons.json
    std::string characters;  // characters.json
    std::string routes;      // routes.json
    std::string economy;     // economy.json
    std::string loadouts;    // loadouts.json (optional; defaults apply when empty)
    std::string maps;        // maps.json (optional; the director only runs on listed maps)
    std::string stops;       // stops.json (optional; no "?" stops without it)
    std::string missions;    // missions.json (optional; no style missions without it)
    std::string skills;      // skills.json (optional; no character skills without it)
};

/// A content folder's files: each one's name, its ContentSources field and whether it must be there (the others are
/// optional: their defaults apply, or their feature is off). The one list LoadFromDirectory and the game read (2026-12-02:
/// the adapter's own list had neither stops.json nor missions.json, so no "?" stop and no mission ever came in a game).
struct ContentFile {
    const char* name;
    std::string ContentSources::*field;
    bool required;
};
const std::vector<ContentFile>& ContentFiles();
/// A content folder's files read into ContentSources; each required one it cannot read is named in `errors`.
ContentSources ReadContentSources(const std::filesystem::path& directory, std::vector<std::string>* errors = nullptr);

/// Starting loadout roll (configs/loadouts.json). A run spends `budget` points: the weapon
/// first (by category), then random equipment while points remain; the rest becomes supplies.
/// Without a loadouts file the budget is 0: one starting weapon is still rolled, nothing else.
struct EquipmentDef {
    std::string id;
    std::string name;
    std::int64_t cost = 0;
    int max_count = 1;
    /// Adapter item id to put into the game's inventory (-1 = tracked by the run only).
    std::int64_t game_item = -1;
    /// Shop price in supplies; 0 = never sold or offered as a reward.
    std::int64_t price = 0;
    /// Units handed out by one reward pick.
    int bundle = 1;
    /// Ammo for these weapons only (base ids): offered while the run holds one of them, never
    /// in the starting loadout (empty = always).
    std::vector<std::string> for_weapons;
    /// Items the shop and the rewards can hand out: priced and backed by a game item.
    [[nodiscard]] bool Offerable() const { return price > 0 && game_item >= 0; }
};
/// An item a run can hold that the shop never sells (an egg, the G+G mix, the launcher's other rounds): what one unit is
/// worth in Naira (loadouts.json values). Selling pays half, as for the catalog's (rm::ItemSaleValue).
struct ItemValueDef {
    std::int64_t game_item = -1;
    std::string name;
    std::int64_t price = 0;
};
struct LoadoutConfig {
    std::int64_t budget = 0;
    std::int64_t default_weapon_cost = 0;
    /// Distinct equipment entries one roll may add (0 = no cap). The game's inventory has
    /// few free slots next to the character's own weapons and ammo.
    int max_items = 0;
    StringMap<std::int64_t> weapon_cost;  // by weapon category name
    std::vector<EquipmentDef> equipment;
    std::vector<ItemValueDef> values;
    [[nodiscard]] const EquipmentDef* FindEquipment(std::string_view id) const {
        for (const EquipmentDef& e : equipment) {
            if (e.id == id) return &e;
        }
        return nullptr;
    }
    [[nodiscard]] const ItemValueDef* FindValue(std::int64_t game_item) const {
        for (const ItemValueDef& v : values) {
            if (v.game_item == game_item) return &v;
        }
        return nullptr;
    }
};

/// `content` is set only when there are no errors. Errors are human-readable, one problem
/// per line, prefixed with the file and the offending entry.
struct ContentLoadResult {
    std::shared_ptr<const Content> content;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;

    [[nodiscard]] bool ok() const { return content != nullptr && errors.empty(); }
};

/// Immutable, validated game content. Validation rejects duplicate ids, unknown references,
/// out-of-range numbers, unknown keys, unsupported effect/condition/affix kinds, unknown
/// capability names and exclusion setups that make a perk impossible to pick.
/// exclusive_with is normalised to be symmetric; requires_capabilities gains implied entries.
class Content {
public:
    static ContentLoadResult LoadFromDirectory(const std::filesystem::path& directory);
    static ContentLoadResult LoadFromStrings(const ContentSources& sources);

    [[nodiscard]] const std::vector<PerkDef>& perks() const { return perks_; }
    [[nodiscard]] const std::vector<WeaponBaseDef>& weapons() const { return weapons_; }
    [[nodiscard]] const std::vector<AffixDef>& affixes() const { return affixes_; }
    [[nodiscard]] const std::vector<UniqueAffixDef>& unique_affixes() const { return uniques_; }
    /// weapons.json "named": the named guns.
    [[nodiscard]] const std::vector<NamedWeaponDef>& named_weapons() const { return named_; }
    /// weapons.json "elements" (every element, once each, when present).
    [[nodiscard]] const std::vector<ElementDef>& elements() const { return elements_; }
    /// The element's numbers; `evolved`: its evolution's (weapons.json "evolved"), else its own.
    [[nodiscard]] const ElementDef* FindElement(Element e, bool evolved = false) const {
        if (evolved) {
            for (const ElementDef& d : evolved_elements_) {
                if (d.element == e) return &d;
            }
        }
        for (const ElementDef& d : elements_) {
            if (d.element == e) return &d;
        }
        return nullptr;
    }
    [[nodiscard]] const std::vector<CharacterDef>& characters() const { return characters_; }
    [[nodiscard]] const std::vector<RouteDef>& routes() const { return routes_; }
    [[nodiscard]] const EconomyConfig& economy() const { return economy_; }
    [[nodiscard]] const LoadoutConfig& loadouts() const { return loadouts_; }
    [[nodiscard]] const std::vector<MapDef>& maps() const { return maps_; }
    /// stops.json: the "?" stops (rm/stops.h); disabled without the file.
    [[nodiscard]] const StopsConfig& stops() const { return stops_; }
    /// missions.json: a style stage's 20-second missions (rm/missions.h); disabled without the file.
    [[nodiscard]] const MissionsConfig& missions() const { return missions_; }
    /// skills.json: the characters' skills (rm/characters.h SkillsConfig), already on the skins' builds; off without the file.
    [[nodiscard]] const SkillsConfig& skills() const { return skills_; }
    [[nodiscard]] const MapDef* FindMapByStage(int stage) const {
        for (const MapDef& m : maps_) {
            if (m.stage == stage) return &m;
        }
        for (const MapDef& m : hidden_maps_) {
            if (m.stage == stage) return &m;
        }
        return nullptr;
    }
    /// Arenas only a run's plan names (El Gigante's, EconomyConfig::ProjectBingo::Giant): found by FindMapByStage, never in maps().
    [[nodiscard]] const std::vector<MapDef>& hidden_maps() const { return hidden_maps_; }

    [[nodiscard]] const MapDef* FindMap(std::string_view id) const {
        for (const MapDef& m : maps_) {
            if (m.id == id) return &m;
        }
        return nullptr;
    }

    [[nodiscard]] const PerkDef* FindPerk(std::string_view id) const;
    [[nodiscard]] const WeaponBaseDef* FindWeapon(std::string_view id) const;
    [[nodiscard]] const CharacterDef* FindCharacter(std::string_view id) const;
    [[nodiscard]] const RouteDef* FindRoute(std::string_view id) const;
    [[nodiscard]] const UniqueAffixDef* FindUnique(std::string_view id) const;
    [[nodiscard]] const NamedWeaponDef* FindNamedWeapon(std::string_view id) const;

    /// Highest difficulty tier among enabled routes.
    [[nodiscard]] int MaxRouteTier() const;

private:
    friend class ContentBuilder;

    std::vector<PerkDef> perks_;
    std::vector<WeaponBaseDef> weapons_;
    std::vector<AffixDef> affixes_;
    std::vector<UniqueAffixDef> uniques_;
    std::vector<NamedWeaponDef> named_;
    std::vector<ElementDef> elements_;
    std::vector<ElementDef> evolved_elements_;
    std::vector<CharacterDef> characters_;
    std::vector<RouteDef> routes_;
    EconomyConfig economy_;
    LoadoutConfig loadouts_;
    std::vector<MapDef> maps_;
    std::vector<MapDef> hidden_maps_;
    StopsConfig stops_;
    MissionsConfig missions_;
    SkillsConfig skills_;

    StringMap<std::size_t> perk_index_;
    StringMap<std::size_t> weapon_index_;
    StringMap<std::size_t> character_index_;
    StringMap<std::size_t> route_index_;
    StringMap<std::size_t> unique_index_;
    StringMap<std::size_t> named_index_;
};

}  // namespace rm
