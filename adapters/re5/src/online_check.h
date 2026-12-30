#pragma once

// The ONLINE CHECK card (desk online-3, the Online: what broke workshop, S1 "off", 2026-12-20: test builds show it "only when
// health, guns or perks differ from what they should be"). What this player would have solo is reckoned here from a run of its
// own (the outfit, the equipped perks, the gun the start leaves in hand), apart from the host's session and the messages, and
// held against what the game has: their health's maximum, the guns in the bag, the perks the host's run plays for them. Pure:
// online_check.inc reads the game and draws the card.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "online_start_items.h"
#include "rm/content.h"
#include "rm/run_controller.h"

namespace rmre5::online_check {

/// What solo gives this player as a run starts.
struct Want {
    double health = 1.0;              // the share of the game's own maximum
    std::vector<std::uint32_t> guns;  // as the bag's records hold them (RecordItemId); knives left out
    std::set<std::string> perks;      // ids
};

inline std::uint32_t RecordOf(const rm::Content& content, const std::string& weapon) {
    const rm::WeaponBaseDef* w = weapon.empty() ? nullptr : content.FindWeapon(weapon);
    return w != nullptr && w->game_item >= 0 ? start_items::RecordItemId(static_cast<std::uint32_t>(w->game_item)) : 0u;
}
inline bool IsGun(const rm::Content& content, std::uint32_t record) {
    return record != 0 && !start_items::IsKnife(record) && start_items::WeaponFor(content, record) != nullptr;
}

/// `seat`: the player's unlocks and equipped perks (a co-op daily's: the day's). `startGun`: the record solo's start would leave
/// in hand (PlanStartingHands with everything loaded; 0: not known, and no gun is asked for). None when no run starts with them.
inline std::optional<Want> WantOf(const std::shared_ptr<const rm::Content>& content, const rm::OnlineSeatContext& seat,
                                  const rm::Capabilities& caps, const std::string& character, const std::string& skin, std::uint32_t startGun) {
    if (!content) return std::nullopt;
    rm::RunControllerOptions options;
    options.capabilities = caps;
    rm::RunController run(content, rm::Profile{}, options);
    if (!run.SetOnlineSeatContext(0, seat).ok() || !run.StartRun(character, 1, skin).ok()) return std::nullopt;
    const rm::SkinBuild build = run.state().character.build;
    Want want;
    want.health = build.max_health_mult * (1.0 + run.state().stats.max_health) *
                  std::max(0.1, 1.0 + run.PerkEffectSum(rm::EffectKind::MaxHealthMult, &rm::EffectParams::value));
    for (const auto& [id, stacks] : run.state().perks)
        if (stacks > 0) want.perks.insert(id);
    const rm::WeaponBaseDef* start = startGun != 0 ? start_items::WeaponFor(*content, startGun) : nullptr;
    if (start == nullptr) return want;
    std::set<std::uint32_t> guns;
    const std::uint32_t held = start_items::RecordItemId(startGun);
    if (!run.SwapStartingWeapon(start->id).ok()) return want;
    const bool replaced = RecordOf(*content, run.StartingGunReplacedBy()) != 0;
    if (IsGun(*content, held)) guns.insert(held);
    for (const auto& item : run.state().loadout.items)
        if (item.game_item >= 0) guns.insert(start_items::RecordItemId(static_cast<std::uint32_t>(item.game_item)));
    bool granted = false;  // a perk gives the gun in hand too: it stays
    for (const auto& grant : run.ConsumeItemGrants()) {
        const std::uint32_t record = start_items::RecordItemId(static_cast<std::uint32_t>(grant.game_item));
        granted = granted || record == held;
        guns.insert(record);
    }
    // As offline's start settles the gun in hand: a perk's takes its place, and an outfit with its own guns alone keeps no other.
    std::vector<std::string> own = build.more_starting_weapons;
    if (!build.starting_weapon.empty()) own.push_back(build.starting_weapon);
    const bool isOwn = std::find(own.begin(), own.end(), start->id) != own.end();
    if ((replaced && !build.only_build_weapons) || (build.only_build_weapons && !own.empty() && !isOwn && !granted)) guns.erase(held);
    for (const std::uint32_t gun : guns)
        if (IsGun(*content, gun)) want.guns.push_back(gun);
    return want;
}

/// What the game has.
struct Have {
    int baseMax = 0, max = 0;  // the game's own maximum, this player's now (0: not read)
    std::optional<std::vector<std::uint32_t>> guns;  // the bag's records (anything in it)
    std::optional<std::set<std::string>> perks;      // observed in the host session or guest's local shadow
};

struct Row {
    std::string bad, should;  // "Health 1,000", "should be 1,500"
    bool operator==(const Row&) const = default;
};

inline std::string Thousands(int n) {
    std::string s = std::to_string(std::abs(n));
    for (int at = static_cast<int>(s.size()) - 3; at > 0; at -= 3) s.insert(static_cast<std::size_t>(at), ",");
    return n < 0 ? "-" + s : s;
}

/// What differs, the worst first (health, guns, perks); empty when all is as solo has it. `who` names another player's perks
/// ("Sheva: "), "" for this one's.
inline std::vector<Row> Differences(const rm::Content& content, const Want& want, const Have& have, const std::string& who = {}) {
    std::vector<Row> rows;
    if (have.baseMax > 0 && have.max > 0) {
        const int should = std::clamp(static_cast<int>(std::lround(have.baseMax * want.health)), 1, 32767);
        if (std::abs(have.max - should) > 1) rows.push_back({who + "Health " + Thousands(have.max), "should be " + Thousands(should)});
    }
    if (have.guns) {
        const auto name = [&](std::uint32_t record) {
            const rm::WeaponBaseDef* w = start_items::WeaponFor(content, record);
            return w != nullptr ? w->name : std::string("a gun");
        };
        std::set<std::uint32_t> bag, wanted(want.guns.begin(), want.guns.end());
        for (const std::uint32_t item : *have.guns)
            if (IsGun(content, start_items::RecordItemId(item))) bag.insert(start_items::RecordItemId(item));
        std::vector<std::uint32_t> missing, extra;
        std::set_difference(wanted.begin(), wanted.end(), bag.begin(), bag.end(), std::back_inserter(missing));
        std::set_difference(bag.begin(), bag.end(), wanted.begin(), wanted.end(), std::back_inserter(extra));
        for (std::size_t i = 0; i < std::max(missing.size(), extra.size()); ++i) {
            if (i >= missing.size()) rows.push_back({who + name(extra[i]), "not in solo's bag"});
            else rows.push_back({who + name(missing[i]) + " missing", i < extra.size() ? name(extra[i]) + " instead" : std::string()});
        }
    }
    if (have.perks) {
        for (const std::string& id : want.perks) {
            if (have.perks->count(id) != 0) continue;
            const rm::PerkDef* perk = content.FindPerk(id);
            rows.push_back({who + (perk != nullptr ? perk->name : id) + " missing", "equipped in PERKS"});
        }
        for (const std::string& id : *have.perks) {
            if (want.perks.count(id)) continue;
            const auto* perk = content.FindPerk(id);
            rows.push_back({who + (perk ? perk->name : id), "not equipped in solo"});
        }
    }
    return rows;
}

// A host checks its session and every guest. A guest owns only its local shadow.
template <class Bridge, class Inspect>
inline void StartupSeats(const Bridge& bridge, int players, int own, Inspect inspect) {
    if (own < 0 || own >= players || players > 4) return;
    inspect(own, &bridge.LocalSelection());
    if (own == 0)
        for (int seat = 1; seat < players; ++seat) inspect(seat, bridge.PeerSelection(seat - 1));
}

// The selection does not equip a Cursed start. Compare against this seat's startup grant,
// whether kept from a previous run or rolled from the run seed, in addition to its loadout.
inline std::set<std::string> PlayedPerks(const rm::RunController& run, Want& want) {
    if (run.Ascension().cursed_start) {
        for (const auto& [id, note] : run.state().curse_notes)
            if (note.source == "ascension") want.perks.insert(id);
    }
    std::set<std::string> out;
    for (const auto& [id, stacks] : run.state().perks)
        if (stacks > 0) out.insert(id);
    return out;
}

/// For the log and the desk: "Health 1,000 (should be 1,500); Px4 missing (MP5 instead)".
inline std::string Line(const std::vector<Row>& rows) {
    std::string out;
    for (const Row& r : rows) out += (out.empty() ? "" : "; ") + r.bad + (r.should.empty() ? "" : " (" + r.should + ")");
    return out;
}

}  // namespace rmre5::online_check
