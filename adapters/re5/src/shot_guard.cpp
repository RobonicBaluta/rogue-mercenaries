// The physics system's shot pass, with the frame's shots dropped first when the pass would fault on one (shot_guard.h).
#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cstdint>

#include "engine.h"
#include "hook_create.h"
#include "hooks.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "shot_guard.h"

namespace rmre5 {

namespace {

using ShotPassFn = void(__thiscall*)(void* physics);
ShotPassFn g_origShotPass = nullptr;
std::atomic<int> g_drops{0};

struct GoneShot {
    int index = -1;  // -1: the pass reads every shot safely
    int count = 0;
    shotguard::ShotFault fault = shotguard::ShotFault::None;
    shotguard::ShotRead read;
};

// What the pass reads from one shot, without running game code (the type info from the GetDTI stub, engine::IsKindOf).
// A pointer is never 1: that fallback tells a read that faulted from a 0 read.
shotguard::ShotRead ReadShot(std::uintptr_t entry) {
    shotguard::ShotRead s;
    const auto gun = entry ? ReadOr<std::uintptr_t>(entry + re5::off::kPhysicsShotGun, 1) : 1;
    if (gun == 1) {
        s.entry = false;
        return s;
    }
    s.gun = gun;
    if (!gun) return s;
    s.vtable = ReadOr<std::uintptr_t>(gun, 0);
    s.slot = s.vtable ? ReadOr<std::uintptr_t>(s.vtable + shotguard::kPassCallsSlot, 0) : 0;
    if (!shotguard::LooksLikeObject(s.vtable, s.slot)) return s;
    s.weapon = engine::IsKindOf(gun, re5::addr::kDtiUWeapon);
    if (!s.weapon) return s;
    s.owner = ReadOr<std::uintptr_t>(gun + re5::off::kWeaponOwner, 1);
    if (s.owner) {
        s.ownerVtable = ReadOr<std::uintptr_t>(s.owner, 0);
        s.ownerSlot = s.ownerVtable ? ReadOr<std::uintptr_t>(s.ownerVtable + shotguard::kPassCallsSlot, 0) : 0;
    }
    return s;
}

// The frame's first shot the pass would fault on.
GoneShot FindGoneShot(std::uintptr_t physics) {
    GoneShot out;
    out.count = ReadOr<std::int32_t>(physics + re5::off::kPhysicsShotCount, 0);
    const auto array = ReadOr<std::uintptr_t>(physics + re5::off::kPhysicsShots, 0);
    if (out.count <= 0 || out.count > 4096 || !array) return out;
    for (int i = 0; i < out.count; ++i) {
        const auto entry = ReadOr<std::uintptr_t>(array + static_cast<std::uintptr_t>(i) * 4, 0);
        const shotguard::ShotRead read = ReadShot(entry);
        const shotguard::ShotFault fault = shotguard::CheckShot(read);
        if (fault != shotguard::ShotFault::None) {
            out.index = i;
            out.fault = fault;
            out.read = read;
            return out;
        }
    }
    return out;
}

const char* FaultText(shotguard::ShotFault fault) {
    switch (fault) {
        case shotguard::ShotFault::Entry: return "an entry that cannot be read";
        case shotguard::ShotFault::Gun: return "a gun that is gone";
        case shotguard::ShotFault::NotWeapon: return "a gun that is no longer a gun (destroyed)";
        case shotguard::ShotFault::Owner: return "a gun whose owner is gone";
        default: return "nothing wrong";
    }
}

// sBioHavok's vtable +0x54 (thiscall, no arguments), called by its base's step 0x00D08060 every physics step; the step
// drops the frame's shots after it.
void __fastcall ShotPassDetour(void* physics, void* /*edx*/) {
    const auto self = reinterpret_cast<std::uintptr_t>(physics);
    const GoneShot gone = FindGoneShot(self);
    if (gone.index < 0) {
        g_origShotPass(physics);
        return;
    }
    // An entry that cannot be read would fault the game's clear too: then the pass alone is skipped. Otherwise the shots
    // are dropped and read again: if they could not be (the drop faulted and is off, or the game's physics system is
    // another object than this one), the pass is skipped this frame instead; the step drops them after it as always.
    if (gone.fault != shotguard::ShotFault::Entry) engine::DropQueuedShots();
    const bool dropped = gone.fault != shotguard::ShotFault::Entry && FindGoneShot(self).index < 0;
    const int n = g_drops.fetch_add(1) + 1;
    if (n <= 10 || n % 100 == 0) {
        const bool owner = gone.fault == shotguard::ShotFault::Owner;
        RM_LOGW("physics: shot %d of %d names %s (%s %08X, vtable %08X): %s (%d this session)", gone.index + 1, gone.count,
                FaultText(gone.fault), owner ? "owner" : "object", static_cast<unsigned>(owner ? gone.read.owner : gone.read.gun),
                static_cast<unsigned>(owner ? gone.read.ownerVtable : gone.read.vtable),
                dropped ? "the frame's shots dropped before the shot pass" : "the shot pass skipped this frame", n);
    }
    if (dropped) g_origShotPass(physics);
}

}  // namespace

bool InstallShotPassGuard() {
    if (!engine::Caps().physicsShots) {
        RM_LOGW("physics: the shot pass is not the known code; a shot whose gun is gone stays the game's crash");
        return false;
    }
    // Not one of the functions Photo Mode checks (scripts/photo_mode_overlap.py): hooked with the others.
    MH_STATUS status = CreateHookWaiting(reinterpret_cast<void*>(re5::addr::kFnPhysicsShotPass), reinterpret_cast<void*>(&ShotPassDetour),
                                     reinterpret_cast<void**>(&g_origShotPass));
    if (status == MH_OK) status = MH_QueueEnableHook(reinterpret_cast<void*>(re5::addr::kFnPhysicsShotPass));
    if (status != MH_OK) {
        RM_LOGE("hook physics shot pass at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnPhysicsShotPass),
                MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook physics shot pass at 0x%08X queued (a shot whose gun is gone is dropped)",
            static_cast<unsigned>(re5::addr::kFnPhysicsShotPass));
    return true;
}

}  // namespace rmre5
