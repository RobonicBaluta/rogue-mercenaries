#pragma once

// NIGHTMARE online (desk nightmare-online, 2026-12-23; the "Online: the same run as solo" workshop's o-nightmare, the user's
// pick: "Second bosses, crews and mutators on both PCs"): the pure part. The host's run plans its Nightmares as a solo run's
// (RunController::NightmareRuns with the online bosses on); its arena plays the second boss, crew, escort and hunter through
// the online director; the guest's PC learns a Nightmare's traits from the run map's nodes (online_screens::MapNode::traits),
// its travel from the view's destination byte, and its fight from the heartbeat's Nightmare block (ArenaNightmare: the boss's
// and the second's network ids, the second's health, who fell). Here: the traits as one byte, what each PC loads with a boss's
// stage, START AT's budget, the route row's short pays line and the heartbeat block's states. No game or network calls.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"
#include "rm/nightmare.h"

namespace rmre5::online_nightmare {

// A Nightmare's traits as a byte: bit 0 its own difficulty, bit 1 + i rm::nightmare::kMutators[i]; 0: no Nightmare.
inline constexpr std::uint8_t kOwnBit = 1;
inline constexpr std::uint8_t kAllTraits = static_cast<std::uint8_t>((1u << (1 + std::size(rm::nightmare::kMutators))) - 1u);

inline std::uint8_t TraitMask(const std::vector<std::string>& traits) {
    std::uint8_t mask = 0;
    for (const std::string& t : traits) {
        if (t == rm::nightmare::kOwn) mask = static_cast<std::uint8_t>(mask | kOwnBit);
        for (std::size_t i = 0; i < std::size(rm::nightmare::kMutators); ++i)
            if (t == rm::nightmare::kMutators[i]) mask = static_cast<std::uint8_t>(mask | (2u << i));
    }
    return mask;
}

inline std::vector<std::string> TraitsOf(std::uint8_t mask) {
    std::vector<std::string> out;
    if (mask & kOwnBit) out.emplace_back(rm::nightmare::kOwn);
    for (std::size_t i = 0; i < std::size(rm::nightmare::kMutators); ++i)
        if (mask & (2u << i)) out.emplace_back(rm::nightmare::kMutators[i]);
    return out;
}

inline bool ValidMask(std::uint8_t mask) { return (mask & ~kAllTraits) == 0; }

// The classes a boss's stage loads for its Nightmare (UpdatePreloads): with its traits known (`mask`; 0: the boss as it is,
// nothing), what they bring (rm::nightmare::Classes); not known (the session's first arena: START AT, a saved run going on),
// whatever its Nightmare could bring: its own difficulty's second boss and crew, the escort and the hunter unless never drawn
// for it.
inline std::vector<std::string> Loads(const rm::EconomyConfig::Nightmare& cfg, std::string_view bossClass, std::optional<std::uint8_t> mask) {
    if (!cfg.enabled || bossClass.empty()) return {};
    if (mask) return *mask ? rm::nightmare::Classes(cfg, bossClass, TraitsOf(*mask)) : std::vector<std::string>{};
    std::vector<std::string> out;
    const auto add = [&](const std::string& c) {
        if (!c.empty() && std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    };
    if (const auto* own = cfg.OwnOf(bossClass)) {
        add(own->second_class);
        add(own->crew_class);
    }
    const auto drawable = [&](std::string_view id) {
        const auto* m = cfg.Find(id);
        return m != nullptr && m->never.count(std::string(bossClass)) == 0;
    };
    if (drawable(rm::nightmare::kEscort)) add(cfg.escort_class);
    if (drawable(rm::nightmare::kHunter)) add(cfg.hunter_class);
    return out;
}

// START AT's enemy budget both PCs expect: a boss arena's boss alone, and as a Nightmare its second boss with it (a boss with
// its own difficulty is always its own Nightmare at a START AT arena: rm::nightmare::DrawTraits).
inline std::uint32_t StartBudget(const rm::EconomyConfig::Nightmare& cfg, std::string_view bossClass, bool nightmare) {
    const auto* own = nightmare && cfg.enabled ? cfg.OwnOf(bossClass) : nullptr;
    return own != nullptr && !own->second_class.empty() ? 2u : 1u;
}

// A boss arena's pays line (RunController::BossPays) in the route row's detail (online_intermission::kDetailLimit, 56): "Naira
// x1.80, a reward Epic or better, a key, and one of 3 run perks" as "Naira x1.80, Epic or better, a key, 3 run perks".
inline std::string ShortPays(std::string pays, std::size_t limit = 56) {
    const auto replace = [&pays](std::string_view from, std::string_view to) {
        if (const auto at = pays.find(from); at != std::string::npos) pays.replace(at, from.size(), to);
    };
    replace(", a reward ", ", ");
    replace(", and one of ", ", ");
    replace(" and your reward", ", a reward");
    if (pays.size() > limit) pays.resize(limit);
    return pays;
}

// ---- the heartbeat's Nightmare block (online_arena_codec.h ArenaNightmare) ----------------------------------------------
inline constexpr std::uint8_t kBossFell = 1;     // the Nightmare boss is beaten
inline constexpr std::uint8_t kSecondFell = 2;   // its second boss is beaten
inline constexpr std::uint8_t kSecondGone = 4;   // its second never came: the boss goes faster in its place
inline constexpr std::uint8_t kScene = 8;        // a scene of the boss's holds its others still (their hits on players taken away)
inline constexpr std::uint8_t kEnraged = 16;     // last stand: the boss goes faster now
inline constexpr std::uint8_t kCrewSoon = 32;    // its crew's next pack is due (Own::crew_warn): the guest says Own::crew_line
inline constexpr std::uint8_t kAllStates = 63;

// What the guest's PC does with its copy of the boss or the second boss from the host's states.
// The one left once the other fell goes left_speed faster (EconomyConfig::Nightmare::Own::left_speed).
inline bool Alone(std::uint8_t state, bool second) {
    return second ? (state & kBossFell) != 0 && (state & kSecondFell) == 0 : (state & kSecondFell) != 0 && (state & kBossFell) == 0;
}
// A boss whose own death would end the fight for everyone (a Jill's: rm's NightmareFallSafe) keeps its last point while the
// other stands; at it the host counts it beaten and it leaves in a burst.
inline bool FallSafe(std::string_view cls) { return cls == "uEm44"; }
inline bool KeepsLastPoint(std::string_view bossClass, bool secondStands) { return secondStands && !FallSafe(bossClass); }

}  // namespace rmre5::online_nightmare
