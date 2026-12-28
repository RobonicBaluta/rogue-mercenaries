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

// ---- A look online (2026-12-28, desk next-things-for-online, R "the Kijuju Majini") -------------------------------------------
// Online the host makes every enemy, and RE5's enemy message (event 6) has the partner's game make its copy (the receiver
// 0x0078FD40). The message names a dynamic enemy's class by its id (DTI +0x20: packet bytes 0x14, 0x0A..0x0B, 0x15) and carries
// its look number (unit +0x1930, byte 0x16). A look is a unit of its fighter's class wearing the look's table (only the resource
// list and the start differ; GetDTI is the fighter's), so it went as a plain uEm10 or uEm11 with the fighter's look of that
// number. The host marks a look's message with one of these ids instead: none of the game's (the class table at 0x012386A0
// holds neither, the dump, 2026-12-28) nor Project Bingo's (online_bingo.h, 0x7F524201..05). The partner's lookup answers the
// look's fighter, and its sEnemy::Create detour puts the look's table on the unit made right after the create, as the host's
// spawn does: the start (table +0x14) reads the resource list at the unit's first move, after the receiver has set its fields.
// A game without this mod's lookup makes nothing for them, so the host marks a look only once the partner's readiness pulse
// says its PC dresses it (DressedLooks, online_new_enemies::Extras::looks), else the plain fighter on both PCs.
// research/re5-engine-map.md "A dynamic enemy's copy, step by step".
inline constexpr std::uint32_t kLookNetClassBase = 0x7F524B00;  // "\x7FRK" and the look's number
inline constexpr const char* kLooks[] = {"uEm1d", "uEm1e"};

/// The message's class id for a look (0: not a look).
inline std::uint32_t LookNetClass(std::string_view look) {
    for (std::size_t i = 0; i < std::size(kLooks); ++i)
        if (look == kLooks[i]) return kLookNetClassBase + static_cast<std::uint32_t>(i) + 1u;
    return 0;
}

/// The look's bit in the guest's word on what it dresses (online_new_enemies::Extras::looks); 0: not a look.
inline std::uint8_t LookBit(std::string_view look) {
    for (std::size_t i = 0; i < std::size(kLooks); ++i)
        if (look == kLooks[i]) return static_cast<std::uint8_t>(1u << i);
    return 0;
}

/// The look a message's class id names ("uEm1d"); nullptr for any other id (the game's, another mod's).
inline const char* LookOfNetClass(std::uint32_t id) {
    if (id <= kLookNetClassBase || id > kLookNetClassBase + std::size(kLooks)) return nullptr;
    return kLooks[id - kLookNetClassBase - 1u];
}

/// The host's spawn of a look (director::Spawn). In its own body when its table is ready; online only when its message can be
/// marked (`messageOurs`: this PC's send and lookup are this mod's) and the partner's PC said it dresses the look
/// (`partnerDresses`: its pulse's Extras::looks, DressedLooks there), else the plain fighter on both PCs: unmarked, the message
/// names the fighter, and a dressed one would be plain on the partner's PC alone. A game whose lookup is not this mod's makes
/// nothing for a marked message: the partner's word is what keeps that enemy from being missing there.
struct HostLook {
    bool dress = false;
    std::uint32_t netClass = 0;  // the message's class id (online, dressed); 0: the unit's own
    const char* why = "";        // why a look comes plain
};
inline HostLook HostLookPlan(std::string_view look, bool tableReady, bool online, bool messageOurs, bool partnerDresses) {
    HostLook out;
    if (LookFighter(look) == nullptr) return out;
    if (!tableReady) out.why = "its table could not be made from this game's code";
    else if (online && !messageOurs) out.why = "RE5's enemy message is not this mod's on this PC";
    else if (online && !partnerDresses) out.why = "the partner's PC has not said it dresses it";
    else out.dress = true;
    if (out.dress && online) out.netClass = LookNetClass(look);
    return out;
}

/// The partner's PC, for a message whose class id names a look: the class its receiver makes (the look's fighter; the Town
/// Majini, which every online arena loads, when the fighter's archive is not in memory here) and whether the unit made takes the
/// look's table (the table made from this game's code, the look's archive with its fighter's in memory here). A plain one
/// fights the same, in the fighter's clothes.
struct GuestLook {
    const char* look = nullptr;  // nullptr: not a look's id (the game's own lookup goes on)
    const char* make = nullptr;
    bool dress = false;
    const char* why = "";  // why it comes plain
};
inline GuestLook GuestLookPlan(std::uint32_t id, bool tableReady, bool lookLoaded, bool fighterLoaded) {
    GuestLook out;
    out.look = LookOfNetClass(id);
    if (out.look == nullptr) return out;
    out.make = fighterLoaded ? LookFighter(out.look) : "uEm10";
    if (!fighterLoaded) out.why = "its fighter's archive is not in memory here";
    else if (!tableReady) out.why = "its table could not be made from this game's code";
    else if (!lookLoaded) out.why = "its archive is not in memory here";
    else out.dress = true;
    return out;
}

/// What a PC holds of a look: its table made from this game's code (with sEnemy::Create's detour to put it on), its archive
/// and its fighter's in memory.
struct LookHeld {
    bool tableReady = false;
    bool lookLoaded = false;
    bool fighterLoaded = false;
};

/// The looks this PC dresses the host's copies in (Extras::looks, the guest's readiness pulse): none unless the receiver's
/// lookup is this mod's (`lookupOurs`), then each GuestLookPlan dresses with what this PC holds (`heldOf(look)` -> LookHeld).
/// The same plan the receiver's lookup follows (director ResolveLook), so the word and the copy agree.
template <class HeldOf>
inline std::uint8_t DressedLooks(bool lookupOurs, HeldOf heldOf) {
    std::uint8_t bits = 0;
    if (!lookupOurs) return bits;
    for (const char* look : kLooks) {
        const LookHeld h = heldOf(look);
        if (GuestLookPlan(LookNetClass(look), h.tableReady, h.lookLoaded, h.fighterLoaded).dress)
            bits = static_cast<std::uint8_t>(bits | LookBit(look));
    }
    return bits;
}

/// Whether the unit sEnemy::Create just made takes the look's table: the class the lookup answered for this message, the first
/// unit made since that answer (one message makes one), its table still the fighter's (the game's).
inline bool TakesLook(std::uintptr_t createdDti, std::uintptr_t answeredDti, std::uintptr_t unit, std::uintptr_t unitTable,
                      std::uintptr_t fighterTable, std::uintptr_t madeBefore) {
    return unit != 0 && madeBefore == 0 && answeredDti != 0 && createdDti == answeredDti && fighterTable != 0 && unitTable == fighterTable;
}

}  // namespace rmre5
