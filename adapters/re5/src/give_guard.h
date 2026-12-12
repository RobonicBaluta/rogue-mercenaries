#pragma once

// Guns stay with the player who has them during a run (Discord bug report "Sharing guns results in gun reverting to
// common", TarantulaFudge, 2026-12-11: "we trade guns, but they seem to lose effects and upgrades when transferred between
// players"; the user's answer there: "guns should not be traded at the moment").
//
// Why a traded gun turned common: a gun's rarity, effects, element and levels belong to the seat that earned it
// (rm::RunState::weapons, one list per seat; online, the host session's seat), and the mod finds a gun's roll from the
// player who holds its record (mod.cpp RecordGunOf). The game's Give moves only the record: the receiver's seat has no
// gun of that base, so the gun read as a plain common one, and the giver's seat kept a roll with no record. Online, the
// receiving PC makes the record from the item and its count only (0x00C65A10), so the gun's levels were gone as well.
//
// The fix refuses the transfer the way the game itself does (0x007E7780 returns 2 when the partner already holds that gun):
// the hand-over motion plays and the gun stays with its owner. Ammo, herbs, sprays and grenades are still given. A gun the
// partner holds out in exchange (the game's swap when their grid is full: record state 3) is put back the game's way
// (0x00C4BCE0 sets state 3 to 0) and the give goes on without the exchange: it stacks, finds a free cell, or stays with the
// giver (online: comes back to them) when there is no room. Refusing the whole give there would leave the mark on, and every
// later give to that player refused with it.
// re5_layout.h kFnGiveItem / kFnNetGiveItem, research/re5-engine-map.md "Giving an item to the partner".
#include <cstdint>

namespace rmre5::give_guard {

/// The weapon group's items that stack (the game's stack merge 0x00C4E640 takes exactly these): the hand, incendiary and
/// flash grenades (0x0106..0x0108) and the other stacking throwables. They have no roll, so they are still given.
inline constexpr bool Throwable(std::uint32_t item) {
    switch (item) {
        case 0x0106: case 0x0107: case 0x0108: case 0x010A: case 0x0136: case 0x013C: case 0x013D: case 0x013E:
            return true;
        default:
            return false;
    }
}

/// A gun (every weapon a run rolls: handguns to the stun rod and the grenade launcher's record), not the knife or a throwable.
inline constexpr bool Gun(std::uint32_t item) {
    return (item >> 8) == 1 && item != 0x0101 && !Throwable(item);
}

enum class Verdict {
    Give,         // not a run, or nothing with a roll changes hands
    GunGiven,     // the record handed over is a gun: refused
    GunOffered,   // the partner holds a gun out in exchange (the game's swap: record state 3): put back, then given
};

/// The game's Give of `given` (the giver's record) with `offered` coming back (the partner's record held out in exchange; 0:
/// none), while `runOn` (a run's match: solo, split screen or online).
inline constexpr Verdict Judge(bool runOn, std::uint32_t given, std::uint32_t offered) {
    if (!runOn) return Verdict::Give;
    if (Gun(given)) return Verdict::GunGiven;
    if (Gun(offered)) return Verdict::GunOffered;
    return Verdict::Give;
}

inline constexpr const char* VerdictText(Verdict v) {
    switch (v) {
        case Verdict::GunGiven: return "refused: a gun stays with its owner in a run";
        case Verdict::GunOffered: return "the gun held out in exchange is put back; given without the exchange";
        default: return "given";
    }
}

}  // namespace rmre5::give_guard
