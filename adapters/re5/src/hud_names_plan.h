#pragma once

// Two players on one base character, each with its own name under its ring (the user, 2026-12-06: "we appeared as Chris on
// eachothers screen and the UI said Chris"; the workshop "Two Players, One Name": own picture per player, the character's
// name, online and split screen together, Piers's BARRY in the same work).
//
// The game draws a ring's name from one picture per base character (Chris, Sheva, Jill, Wesker, Barry here: the ones a mod
// character stands on), so two players on one base read one name. Each base now has a second spot for a name picture, the
// same size as its own box (hud_names.json "spares"): Chris's in Sheva's box and Sheva's in Chris's (nobody stands on the
// other base then), Jill's and Wesker's in free room of the item sheet, Barry's in Excella's box. When two players on one
// base need two names, one keeps the base's own box and the other's name goes in the spare spot, and only that player's ring
// sprites (each cockpit's own, so split screen too) are pointed at it.
//
// Pure: the plan from the players the game lists; hud_names.cpp does the textures and sprites.

#include <array>
#include <string>
#include <vector>

namespace rmre5::hudnames {

/// The base characters whose name pictures the mod writes: Chris, Sheva, Jill, Wesker, Barry.
constexpr int kBases = 5;
/// Their game character ids (the class id's character, the cockpit's name sprite tables' columns): Chris 0, Sheva 1, Jill 2,
/// Wesker 3, Josh 4, Excella 5, Barry 6, Rebecca 7.
constexpr int kBaseCharacter[kBases] = {0, 1, 2, 3, 6};
constexpr const char* kBaseNames[kBases] = {"chris", "sheva", "jill", "wesker", "barry"};
constexpr int kGameCharacters = 8;
constexpr const char* kGameCharacterNames[kGameCharacters] = {"chris", "sheva", "jill", "wesker", "josh", "excella", "barry", "rebecca"};

/// The base index of a game character id (-1: not one the mod names).
constexpr int BaseOfCharacter(int character) {
    for (int b = 0; b < kBases; ++b) {
        if (kBaseCharacter[b] == character) return b;
    }
    return -1;
}

/// The game character id of a name ("excella" -> 5; -1: none).
inline int GameCharacterOf(const std::string& name) {
    for (int c = 0; c < kGameCharacters; ++c) {
        if (name == kGameCharacterNames[c]) return c;
    }
    return -1;
}

/// A player the game lists, in its slot order: its game character (-1: unknown) and the name picture it wants ("" the
/// game's own: a game character, a computer partner, or one with no picture of its own).
struct PlanUnit {
    int character = -1;
    std::string name;
};

/// Each base's spare spot: whether hud_names.json has one, and the game characters whose own name box it borrows (it is
/// free only while nobody listed stands on them).
struct SpareRule {
    bool exists = false;
    std::vector<int> borrows;
};

struct Plan {
    std::array<std::string, kBases> main;   // the base's own box ("" the game's name)
    std::array<std::string, kBases> spare;  // the spare spot ("" left as the game's)
    std::vector<bool> useSpare;             // per unit: its ring's sprites point at its base's spare spot
};

/// Who keeps each base's box and who gets the spare. One name on a base: in its box. Two names: the game's own keeps its
/// box (its picture is only there), else the first listed; the other's goes in the spare spot when it is free, else both
/// read the game's name (as before this work). A third name on one base (no mode has three players) reads the box's.
inline Plan PlanNames(const std::vector<PlanUnit>& units, const std::array<SpareRule, kBases>& spares) {
    Plan plan;
    plan.useSpare.assign(units.size(), false);
    bool present[kGameCharacters] = {};
    for (const PlanUnit& u : units) {
        if (u.character >= 0 && u.character < kGameCharacters) present[u.character] = true;
    }
    for (int b = 0; b < kBases; ++b) {
        std::vector<std::string> names;  // distinct, in listing order
        for (const PlanUnit& u : units) {
            if (u.character != kBaseCharacter[b]) continue;
            bool seen = false;
            for (const std::string& n : names) seen = seen || n == u.name;
            if (!seen) names.push_back(u.name);
        }
        const auto i = static_cast<std::size_t>(b);
        if (names.empty()) continue;
        if (names.size() == 1) {
            plan.main[i] = names.front();
            continue;
        }
        std::string keeper = names.front();
        for (const std::string& n : names) {
            if (n.empty()) keeper.clear();
        }
        std::string other;
        for (const std::string& n : names) {
            if (n != keeper) {
                other = n;
                break;
            }
        }
        const SpareRule& rule = spares[i];
        bool free = rule.exists;
        for (int c : rule.borrows) {
            if (c >= 0 && c < kGameCharacters && present[c]) free = false;
        }
        if (!free) continue;  // both read the game's name
        plan.main[i] = keeper;
        plan.spare[i] = other;
        for (std::size_t k = 0; k < units.size(); ++k) {
            if (units[k].character == kBaseCharacter[b] && units[k].name == other) plan.useSpare[k] = true;
        }
    }
    return plan;
}

}  // namespace rmre5::hudnames
