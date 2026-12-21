// Every local player's build for the stage loads (UpdatePreloads). Mr.Worlds' split-screen run, 2026-12-12 (Discord
// #bug-reports "Second player (splitscreen co-op) move animations not working", 1581397430753042532): player 1 Ada, player 2
// Battle Suit Jill. Her Twin Fury logged "special: no boss move for dual_smg (uEm84 not loaded)" and played no animation,
// though its shots still landed, and the first arena's load list had no uEm84. The loads asked for player 1's build only (the
// run's active seat, or the menu's pick before the run). So player 2's borrowed moves (the boss Jill's for Twin Fury, the boss
// Wesker's for Midnight Wesker's dash and burst, Reunion Josh's straight, Josh's backup, the Uroboros) loaded only when player
// 1 played the same: "It doesn't seem to happen when both players select the same character."
#pragma once

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "rm/characters.h"
#include "rm/run_state.h"

namespace rmre5::preloads {

/// One local player as the loads see them.
struct Player {
    std::string character;                 // the character id
    std::string skin;                      // the skin id
    const rm::SkinBuild* build = nullptr;  // in a run: the seat's own build; before it: the picked skin's
    const rm::SkinBuild* trait = nullptr;  // before the run: the character's starting perk's build (Krauser's Mutated Arm)
    bool in_run = false;                   // a run's seat (else the menu's pick, the run not begun)
};

/// Every seat of a running run, in seat order, whichever is active: the active seat's state is in RunState's own fields,
/// the others' wait in RunState::seats.
inline std::vector<Player> RunSeats(const rm::RunState& s, int seat_count) {
    std::vector<Player> out;
    const int count = std::max(1, seat_count);
    for (int i = 0; i < count; ++i) {
        if (i == s.active_seat) {
            out.push_back({s.character_id, s.skin_id, &s.character.build, nullptr, true});
        } else if (i < static_cast<int>(s.seats.size())) {
            const rm::PlayerSeat& seat = s.seats[static_cast<std::size_t>(i)];
            out.push_back({seat.character_id, seat.skin_id, &seat.character.build, nullptr, true});
        }
    }
    return out;
}

/// The bosses whose motion lists a character's specials borrow (StartBossMove): their archive, loaded with the run's stages.
struct BossSource {
    const char* character;  // the run's character id
    const char* archive;    // loaded with the run's stages
    const char* list;
};
inline constexpr BossSource kBossSources[] = {
    {"jill", "uEm84", "pawn\\em\\em84\\motion\\em84atk"},
    {"wesker", "uEm80", "pawn\\em\\em80\\motion\\em80"},
    {"krauser", "uEm80", "pawn\\em\\em80\\motion\\em80"},  // his Mutated Arm's thrust (2026-11-30)
};
inline const BossSource* BossSourceOf(std::string_view character) {
    for (const BossSource& s : kBossSources) {
        if (character == s.character) return &s;
    }
    return nullptr;
}

/// The boss archive a player's moves borrow from (nullptr: none). `borrows(kind)`: a special of that kind plays a boss's
/// motions (a skill chain plays the character's own: no boss). Before the run, the character's trait may bring one.
template <class Borrows>
const char* BossArchiveOf(const Player& p, Borrows&& borrows) {
    const BossSource* source = BossSourceOf(p.character);
    if (source == nullptr || p.build == nullptr) return nullptr;
    for (int slot = 0; slot < rm::kSpecialSlots; ++slot) {  // every button of the build (Battle Suit Jill's four, 2026-12-14)
        if (borrows(p.build->Special(slot).kind)) return source->archive;
    }
    for (int slot = 0; !p.in_run && p.trait != nullptr && slot < rm::kSpecialSlots; ++slot) {
        if (borrows(p.trait->Special(slot).kind)) return source->archive;
    }
    return nullptr;
}

/// What `of(player)` names (an archive or a class; nullptr: nothing) for every player, each name once, in the players' order;
/// `partner` (the online partner, nullptr: none) after them: this PC plays that player's moves on its copy of them (2026-12-21:
/// a partner's Twin Fury and Mutated Arm had no motions here).
template <class Of>
std::vector<const char*> EachOnce(const std::vector<Player>& players, Of&& of, const Player* partner = nullptr) {
    std::vector<const char*> out;
    const auto add = [&out](const char* name) {
        if (name == nullptr) return;
        if (std::none_of(out.begin(), out.end(), [name](const char* n) { return std::strcmp(n, name) == 0; })) out.push_back(name);
    };
    for (const Player& p : players) add(of(p));
    if (partner != nullptr) add(of(*partner));
    return out;
}

/// The player's skin turns (Midnight Wesker's Uroboros): a charm of the build (in a run, the run's TransformCharm), or before
/// the run a charm of the character's starting perk.
inline bool Turns(const Player& p) {
    const auto turns = [&p](const rm::SkinBuild* b) {
        return b != nullptr && std::any_of(b->charms.begin(), b->charms.end(),
                                           [&p](const rm::CharmDef& c) { return c.transform.Any() && c.transform.skin == p.skin; });
    };
    return turns(p.build) || (!p.in_run && turns(p.trait));
}

}  // namespace rmre5::preloads
