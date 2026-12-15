// The hold of the gun in the hands, after the mod's own change of weapon (mod.cpp TakeOutOfHand, DriveHandsHold).
//
// How the hands hold a gun is a motion list in the player's slot 5 (aiming, walking and firing with it). The game's change of
// weapon (0x00B73B50) puts it there from the new gun's own unit, which holds one list for Chris's body and one for Sheva's
// (0x00B5A7A0). A gun given in the same tick has no live unit yet: the game then returns without a word and the hands keep
// the old gun's hold until the next change of weapon. IcedCovfefe's report (Discord "Wonky aiming animation", 2026-12-14):
// Assignment Ada, over Tribal Sheva, aimed her M92F like a longbow, Claire Ultimate, over BSAA Jill, like an MP5. Every skin
// whose own pistol is made at the start for a costume that holds a long gun started so.
//
// So after such a change the hold is looked at each tick until the gun's unit has its list, which then goes into the slot.
#pragma once

#include <cstdint>

namespace rmre5::handshold {

enum class Step {
    Wait,    // the gun has no list yet
    Put,     // its list is there and the hands hold another: put it in the slot (once; the hold is then settled)
    Done,    // the hands hold the gun its own way
    Drop,    // another match, another player or another thing in the hands: the game's own change sets that hold
    GiveUp,  // the gun never got a list
};

struct Look {
    bool here = false;            // the same match, with that player still in it
    bool held = false;            // the same gun is still the one in the hands
    std::uintptr_t gunList = 0;   // the gun's list for this body (0: none yet)
    std::uintptr_t handsList = 0; // what the player's slot holds
    double waited = 0.0;          // seconds since the change, pauses left out (no unit loads in one)
};

constexpr double kGiveUpSeconds = 20.0;

inline Step Next(const Look& look) {
    if (!look.here || !look.held) return Step::Drop;
    if (look.gunList == 0) return look.waited > kGiveUpSeconds ? Step::GiveUp : Step::Wait;
    return look.gunList == look.handsList ? Step::Done : Step::Put;
}

// The motion slot of a weapon's unit that holds the player's motions with it, by the player's body (uPlayer +0x1AF8: 0
// Chris's, else Sheva's; `mov eax, [eax + ecx*4 + 0xA8C]` at 0x00B5A7E1, the lists from +0xA88).
constexpr int GunSlotFor(std::uint8_t body) { return body != 0 ? 2 : 1; }

}  // namespace rmre5::handshold
