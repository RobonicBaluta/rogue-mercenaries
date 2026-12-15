// The Kijuju Town looks (uEm1d the men, uEm1e the women; the New Enemies workshop) are Chapter 1-1's scripted bystanders in
// the game, not fighters: their resource lists (0x00F6FEB0, 0x00F70070) name no motion list and a bank of 13 motion sounds (a
// fighter's has 132), and their AI's start (0x0097E1B0) holds them in cEm10ActWalkNoMotion until something hits them. Fielded
// as themselves they stood in a T-pose for the whole arena (the user, 2026-12-14; Discord "Enemies T-Posing"
// 1582348532029853796, 2026-12-15: "uEm1d stuck 182 s"). So the director fields the Majini each is derived from and dressed
// as, with the look's own body: its resource list, with the motions, the sounds and the collision body taken from the
// fighter's (the men's own is 50 wide where every Majini's is 40: it would catch where the others pass).
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5 {

/// The Majini a Kijuju look is fielded as: the class whose body, joints and motions it shares; nullptr for any other class.
inline const char* LookFighter(std::string_view unitClass) {
    if (unitClass == "uEm1d") return "uEm10";
    if (unitClass == "uEm1e") return "uEm11";
    return nullptr;
}

/// The class a unit placed for `unitClass` reads as in the game (engine::ClassName): a look's fighter, else the class itself.
inline std::string FieldedClass(const std::string& unitClass) {
    const char* fighter = LookFighter(unitClass);
    return fighter != nullptr ? fighter : unitClass;
}

/// Puts each look's fighter in a list of classes to load, once: its archive holds the motions and sounds the look takes.
inline void AddLookFighters(std::vector<std::string>& classes) {
    for (std::size_t i = 0, n = classes.size(); i < n; ++i) {
        const char* fighter = LookFighter(classes[i]);
        if (fighter == nullptr) continue;
        bool there = false;
        for (const std::string& c : classes) there = there || c == fighter;
        if (!there) classes.emplace_back(fighter);
    }
}

/// One entry of a unit's resource list as the game keeps it (8 bytes there): a path, 0 where that slot stays empty, and the
/// resource's class (its DTI). The loader (0x00BC2810) gives the nth rMotionList of the list to motion slot n.
struct UnitResource {
    std::uintptr_t path = 0;
    std::uintptr_t type = 0;
};

/// Puts the fighter's entries of `types` in the look's list, the nth of a type in its nth place (the lists differ in length:
/// uEm10's begins with a far-away body the look has none of). Returns how many of them name a resource; 0, with the look's
/// list left as it was, when a type has another number of places in the two lists or the fighter names none of it.
inline int TakeFighterParts(UnitResource* look, std::size_t lookCount, const UnitResource* fighter, std::size_t fighterCount,
                            std::initializer_list<std::uintptr_t> types) {
    const auto places = [](const UnitResource* list, std::size_t count, std::uintptr_t type, bool named) {
        std::size_t n = 0;
        for (std::size_t i = 0; i < count; ++i) n += list[i].type == type && (!named || list[i].path != 0) ? 1 : 0;
        return n;
    };
    for (const std::uintptr_t type : types) {
        if (places(look, lookCount, type, false) != places(fighter, fighterCount, type, false)) return 0;
        if (places(fighter, fighterCount, type, true) == 0) return 0;
    }
    int taken = 0;
    for (const std::uintptr_t type : types) {
        std::size_t from = 0;
        for (std::size_t i = 0; i < lookCount; ++i) {
            if (look[i].type != type) continue;
            while (fighter[from].type != type) ++from;
            look[i].path = fighter[from++].path;
            taken += look[i].path != 0 ? 1 : 0;
        }
    }
    return taken;
}

}  // namespace rmre5
