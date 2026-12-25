#pragma once

// START AT (the Online: Next Moves workshop's B1, 2026-12-11, the user's pick: "Test builds' ONLINE CO-OP gets a START AT row
// under TEST BUILD: arena 1 (a normal run), 4, 8 or 12. The run opens at that boss with a loadout for its place (guns at its
// level, Naira for one shop) and posts nothing"; and o-bosses: "Uroboros Aheri at arena 8 ..., Uroboros Wesker at 12 ...,
// then Wesker's finale. B1 is how we test them."). The pure part: the row's values (a normal run, then each boss an online
// run fights at its own arena 4, 8 or 12, so ARENA 8 can be Aheri, Mkono or Jill), the run length that reaches it, the
// profile a START AT run plans with, the lobby's chip and the enemy budget both machines expect. The host picks; its lobby
// publishes the arena (online_sessions SetHostStartAt / HostLobbyStartAt) and the boss's stage as its arena (the host's
// HOST ARENA, as any); the run itself is HostSession::SetStartAt and RunController::StartAtArena. No game or network calls.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"
#include "rm/profile.h"

namespace rmre5::online_start_at {

// The arenas a START AT run may open at (arena 1: a normal run).
inline constexpr std::array<int, 4> kArenas{1, 4, 8, 12};
inline bool Valid(int arena) { return std::find(kArenas.begin(), kArenas.end(), arena) != kArenas.end(); }

// One value of the row: arena 1 (stage -1), or a boss's stage at its length's arena; `nightmare` (NIGHTMARE online, 2026-12-23,
// desk nightmare-online): that boss as its Nightmare (RunController::StartAtArena's), right after the boss as it is.
struct Choice {
    int arena = 1;
    int stage = -1;
    bool nightmare = false;
    bool operator==(const Choice& o) const { return arena == o.arena && stage == o.stage && nightmare == o.nightmare; }
};

// Whether `stage` is a boss the ladder fights at `arena` (a length of that many arenas: its easy boss or one of its hard ones)
// and one an online run fights (`online`: online_bosses::SupportedStages(), empty with the bosses off).
inline bool Fits(const rm::EconomyConfig& economy, int arena, int stage, const std::vector<int>& online) {
    if (arena <= 1 || !Valid(arena) || !economy.ladder.enabled || stage < 0) return false;
    if (std::find(online.begin(), online.end(), stage) == online.end()) return false;
    for (const auto& length : economy.ladder.lengths) {
        if (length.arenas != arena) continue;
        if (length.easy_boss == stage) return true;
        if (std::find(length.hard_bosses.begin(), length.hard_bosses.end(), stage) != length.hard_bosses.end()) return true;
        // Nemesis beside his length's hard bosses (desk nemesis-as-a-boss: "a hard boss at arena 4").
        if (economy.nemesis.enabled && economy.nemesis.length == length.id && economy.nemesis.key == stage) return true;
    }
    return false;
}

// The row's values in order: a normal run, then for arena 4, 8 and 12 each length's easy boss and then its hard ones, those
// an online run fights, each followed by its Nightmare (with the Nightmares on).
// `nemesis`: Nemesis at his arena too (desk nemesis-as-a-boss; his mod in the host's mods folder, so its run can open there: the
// plan counts the arena's easy boss beaten, PlanProfile).
inline std::vector<Choice> Choices(const rm::EconomyConfig& economy, const std::vector<int>& online, bool nemesis = false) {
    std::vector<Choice> out{Choice{}};
    for (const int arena : kArenas) {
        if (arena <= 1 || !economy.ladder.enabled) continue;
        for (const auto& length : economy.ladder.lengths) {
            if (length.arenas != arena) continue;
            std::vector<int> stages{length.easy_boss};
            stages.insert(stages.end(), length.hard_bosses.begin(), length.hard_bosses.end());
            if (nemesis && economy.nemesis.enabled && economy.nemesis.length == length.id) stages.push_back(economy.nemesis.key);
            for (const int stage : stages) {
                const Choice c{arena, stage};
                if (Fits(economy, arena, stage, online) && std::find(out.begin(), out.end(), c) == out.end()) {
                    out.push_back(c);
                    if (economy.nightmare.enabled) out.push_back(Choice{arena, stage, true});
                }
            }
        }
    }
    return out;
}

// Where `current` is among `choices` (0, a normal run, when it is not).
inline std::size_t IndexOf(const std::vector<Choice>& choices, const Choice& current) {
    const auto it = std::find(choices.begin(), choices.end(), current);
    return it == choices.end() ? 0 : static_cast<std::size_t>(it - choices.begin());
}

// The value `step` places from `current` (left -1, right +1, A +1), wrapping round; one no longer listed starts from arena 1.
inline Choice Step(const std::vector<Choice>& choices, const Choice& current, int step) {
    if (choices.empty()) return Choice{};
    const int n = static_cast<int>(choices.size());
    const int at = static_cast<int>(IndexOf(choices, current));
    return choices[static_cast<std::size_t>(((at + step) % n + n) % n)];
}

// The row's value: "ARENA 1" or "ARENA 8   UROBOROS AHERI" (the boss's name in capitals, as the menus show names; a Nightmare's
// its Nightmare's name: "ARENA 8   NIGHTMARE JILL").
inline std::string Label(const Choice& c, std::string_view bossName) {
    const bool boss = c.arena > 1 && Valid(c.arena);
    std::string out = "ARENA " + std::to_string(boss ? c.arena : 1);
    if (boss && !bossName.empty()) {
        out += "   ";
        for (const char ch : bossName) out += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return out;
}

// The run length a START AT run is: `chosen` (the host's RUN LENGTH) when it is a length that reaches `arena`, else the
// shortest that does (an endless choice: the shortest too); empty when none does.
inline std::string Length(const rm::EconomyConfig& economy, int arena, std::string_view chosen) {
    if (const auto* own = economy.ladder.Find(chosen); own != nullptr && own->arenas >= arena) return own->id;
    const rm::EconomyConfig::Ladder::Length* best = nullptr;
    for (const auto& length : economy.ladder.lengths)
        if (length.arenas >= arena && (best == nullptr || length.arenas < best->arenas)) best = &length;
    return best != nullptr ? best->id : std::string();
}

// The profile a START AT run plans with (the host's, never saved): every shorter length's bosses beaten, so the run's length
// is open, and the arena's own length's easy one, so its run map offers that length's hard bosses beside its easy one (Aheri
// and Jill beside Mkono at 8).
inline rm::Profile PlanProfile(rm::Profile profile, const rm::EconomyConfig& economy, int arena) {
    for (const auto& tier : economy.ladder.lengths) {
        if (tier.arenas > arena) continue;
        profile.stats.bosses_beaten.insert(tier.id + ":easy");
        if (tier.arenas < arena) profile.stats.bosses_beaten.insert(tier.id + ":hard");
    }
    return profile;
}

// Both machines' expected enemy budget at the start: a boss arena's is its boss alone (Director: "its death is the whole
// budget"), whatever its route; a Nightmare's its second boss with it (online_nightmare::StartBudget).
inline constexpr std::uint32_t kBudget = 1;

// The lobby's chip on both cards (testbuild::kLobbyChip's words, the arena in place of more enemies).
inline std::string LobbyChip(int arena, bool nightmare = false) {
    return "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 START AT ARENA " + std::to_string(arena) + (nightmare ? " NIGHTMARE" : "");
}

}  // namespace rmre5::online_start_at
