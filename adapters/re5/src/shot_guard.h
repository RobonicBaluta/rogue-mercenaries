#pragma once

// A frame's shot that names a gun that is gone. The physics system (sBioHavok) keeps the frame's shots, each with the gun
// that fired it, for its shot pass (re5::addr::kFnPhysicsShotPass, research/re5-engine-map.md "The physics system's
// shots"). For each shot the pass calls the gun's vtable +0x10 (its type info, 0x007787F8), casts it to uWeapon by walking
// that type info's parents and reads the owner at +0xFDC with no check (0x00778831: a gun that is not a uWeapon faults
// there), then calls the owner's vtable +0x10 (0x0077883D). A gun freed before the pass faults it: the Deck twice
// (2026-12-05, 0x007787F8 with a vtable of 1.0f and 0x00778831, after the paused shop sold the gun in the hands) and a
// tester as Schoolgirl Sherry (Discord "Sherry crash overrun" 1581746723901014047, 2026-12-13, 0.3.8a, 19:42:15: a vtable
// of FC069F81 the frame after the route was picked; the shop had sold the VZ61 in the hands and the drop at the sale,
// DropPausedShots, logged nothing). A freed object's memory either holds garbage or, its destructors having run, a base
// class's vtable (uWeapon's destructor 0x00B95C20 writes uItem's, uPawn's, ... over it): the first fails the vtable test,
// the second the cast. Whatever freed it, the mod's hook on the pass makes the pass's own checks first, without running
// game code, and drops the frame's shots, the way the step drops them after its pass, when one would fault: only that
// frame's pushes on loose objects are lost.

#include <cstdint>

namespace rmre5::shotguard {

// re5dx9.exe's fixed image (re5_layout.h kImageBase, kExpectedSizeOfImage): its code, then its read-only data with the
// vtables (sBioHavok's at 0x00F59B90; all 140 uWeapon classes' in .rdata, 0x00F4A000-0x010CA000).
constexpr std::uintptr_t kCodeBegin = 0x00401000;
constexpr std::uintptr_t kCodeEnd = 0x00F4A000;
constexpr std::uintptr_t kImageEnd = 0x00400000 + 0x01929000;
constexpr std::uintptr_t kPassCallsSlot = 0x10;  // the vtable slot the pass calls on each gun and its owner (type info)

/// Whether an object looks alive: its vtable (its first dword) in the game's data, aligned, and the function at the slot
/// the pass calls in the game's code.
constexpr bool LooksLikeObject(std::uintptr_t vtable, std::uintptr_t slot) {
    return vtable >= kCodeEnd && vtable < kImageEnd && (vtable & 3u) == 0 && slot >= kCodeBegin && slot < kCodeEnd;
}

/// What the pass reads from one shot, read by the hook (each 0 when it cannot be read).
struct ShotRead {
    bool entry = true;               // the shot's entry itself could be read
    std::uintptr_t gun = 0;          // 0: no gun, the pass skips the shot
    std::uintptr_t vtable = 0;
    std::uintptr_t slot = 0;         // the gun's vtable +0x10
    bool weapon = false;             // its type info's parents hold uWeapon (the pass's cast; engine::IsKindOf)
    std::uintptr_t owner = 0;        // the gun's +0xFDC; 0: the pass goes on without one
    std::uintptr_t ownerVtable = 0;
    std::uintptr_t ownerSlot = 0;
};

enum class ShotFault {
    None,       // the pass reads it safely
    Entry,      // the shot's entry cannot be read (the game's own clear would fault on it too)
    Gun,        // the gun's memory is not an object (0x007787F8)
    NotWeapon,  // an object, but not a uWeapon (0x00778831: a destroyed gun keeps a base class's vtable)
    Owner,      // the gun's owner is not an object (0x0077883D)
};

constexpr ShotFault CheckShot(const ShotRead& s) {
    if (!s.entry) return ShotFault::Entry;
    if (s.gun == 0) return ShotFault::None;
    if (!LooksLikeObject(s.vtable, s.slot)) return ShotFault::Gun;
    if (!s.weapon) return ShotFault::NotWeapon;
    if (s.owner != 0 && !LooksLikeObject(s.ownerVtable, s.ownerSlot)) return ShotFault::Owner;
    return ShotFault::None;
}

}  // namespace rmre5::shotguard
