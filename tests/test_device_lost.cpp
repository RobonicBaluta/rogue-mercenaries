// A device lost while the game locks a dynamic buffer (adapters/re5/src/device_lost.h; Mew's crash on Discord,
// "game crash on ancient ruins": `D3DERR_DEVICELOST : mpVertexBuffer->Lock(0,0,&mpVertexData,D3DLOCK_DISCARD |
// D3DLOCK_NOSYSLOCK)` five times, each a few seconds into a match).
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstring>
#include <set>
#include <vector>

#include "../adapters/re5/src/device_lost.h"
#include "../adapters/re5/src/shot_guard.h"

using namespace rmre5::devicelost;

TEST_CASE("the mod's buffer locks pass the flags the game's did", "[render]") {
    // 0x005ECE00: `push 0x800` (static), `push 0x2800` (dynamic), `push 0x1800` (dynamic, its byte argument set).
    CHECK(VertexLockFlags(0x0, false) == 0x800u);
    CHECK(VertexLockFlags(0x0, true) == 0x800u);
    CHECK(VertexLockFlags(kFlagDynamic, false) == 0x2800u);
    CHECK(VertexLockFlags(kFlagDynamic, true) == 0x1800u);
    CHECK(VertexLockFlags(kFlagDynamic | 0x40u | 0x1u, false) == 0x2800u);  // other bits of the buffer's flags
    // 0x005ED080: `push 0x800`, `push 0x2800`.
    CHECK(IndexLockFlags(0x0) == 0x800u);
    CHECK(IndexLockFlags(kFlagDynamic) == 0x2800u);
    CHECK(IndexLockFlags(kFlagDynamic | 0x40u) == 0x2800u);
}

TEST_CASE("only a lost device takes spare memory; any other error stays the game's", "[render]") {
    CHECK(AnswerFor(kOk, true) == Answer::Data);
    CHECK(AnswerFor(kOk, false) == Answer::Data);
    CHECK(AnswerFor(kDeviceLost, true) == Answer::Spare);
    CHECK(AnswerFor(kDeviceLost, false) == Answer::Game);  // no spare memory to be had: as before
    for (std::uint32_t hr : {0x88760869u /* D3DERR_DEVICENOTRESET */, 0x8876086Cu /* D3DERR_INVALIDCALL */,
                             0x8007000Eu /* E_OUTOFMEMORY */, 0x8876017Cu /* D3DERR_OUTOFVIDEOMEMORY */,
                             0x88760827u /* D3DERR_DRIVERINTERNALERROR */}) {
        INFO(hr);
        CHECK(AnswerFor(static_cast<std::int32_t>(hr), true) == Answer::Game);
    }
}

TEST_CASE("spare memory: a writable, page-aligned block per buffer, kept when outgrown", "[render]") {
    SpareBlocks spare;
    CHECK(spare.For(0x1000, 0) == nullptr);
    CHECK(spare.For(0x1000, SpareBlocks::kMaxBytes + 1) == nullptr);

    // The frame build's vertices and indices, locked together (0x00458236, 0x0045823B).
    auto* vertices = static_cast<std::uint8_t*>(spare.For(0x0D4F0010, 0x80000));
    auto* indices = static_cast<std::uint8_t*>(spare.For(0x0D4F0040, 0x20000));
    REQUIRE(vertices != nullptr);
    REQUIRE(indices != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(vertices) % SpareBlocks::kAlign == 0);
    CHECK(reinterpret_cast<std::uintptr_t>(indices) % SpareBlocks::kAlign == 0);
    CHECK((vertices + 0x80000 <= indices || indices + 0x20000 <= vertices));  // never the same memory
    std::memset(vertices, 0xAB, 0x80000);
    std::memset(indices, 0xCD, 0x20000);
    CHECK(vertices[0x7FFFF] == 0xAB);

    // The same buffer next frame: the same block; a smaller lock fits in it.
    CHECK(spare.For(0x0D4F0010, 0x80000) == vertices);
    CHECK(spare.For(0x0D4F0010, 0x100) == vertices);

    // Outgrown: a new block, the old one still held (a caller may still be writing into it).
    const std::size_t before = spare.Held();
    auto* bigger = static_cast<std::uint8_t*>(spare.For(0x0D4F0010, 0x100000));
    REQUIRE(bigger != nullptr);
    CHECK(bigger != vertices);
    CHECK(spare.Held() == before + 0x100000);
    std::memset(bigger, 0x11, 0x100000);
    CHECK(vertices[0] == 0xAB);
}

TEST_CASE("spare memory: with every slot taken the rest share one block", "[render]") {
    SpareBlocks spare;
    std::vector<void*> own;
    for (std::uintptr_t i = 0; i < SpareBlocks::kSlots; ++i) own.push_back(spare.For(0x10000000 + i * 0x40, 64));
    const std::set<void*> distinct(own.begin(), own.end());
    CHECK(distinct.size() == SpareBlocks::kSlots);
    void* first = spare.For(0x20000000, 64);
    void* second = spare.For(0x20000040, 4096);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(distinct.count(first) == 0);
    CHECK(distinct.count(second) == 0);
    std::memset(second, 0, 4096);
    // A buffer that has a slot keeps its own.
    CHECK(spare.For(0x10000000, 64) == own.front());
    CHECK(spare.For(0x10000000 + (SpareBlocks::kSlots - 1) * 0x40, 64) == own.back());
}

// Present out of memory (Discord "Sherry crash overrun", 2026-12-13: ERR08 twice on a stage's first frame, Present said
// E_OUTOFMEMORY with half the address space free): the game hears a lost device and resets, a few times in a row at most.
TEST_CASE("Present's out of memory is a lost device to the game, three times in a row at most", "[render]") {
    PresentMemory memory;
    // Anything else is as it was.
    CHECK(memory.Answer(kOk) == kOk);
    CHECK(memory.Answer(kDeviceLost) == kDeviceLost);
    for (std::uint32_t hr : {0x88760869u /* D3DERR_DEVICENOTRESET */, 0x8876086Cu /* D3DERR_INVALIDCALL */,
                             0x88760827u /* D3DERR_DRIVERINTERNALERROR */, 0x887A0005u /* DXGI_ERROR_DEVICE_REMOVED */}) {
        INFO(hr);
        CHECK(memory.Answer(static_cast<std::int32_t>(hr)) == static_cast<std::int32_t>(hr));
    }
    CHECK(memory.Total() == 0);
    // Both out-of-memory codes the game's check ends on (0x0045B3F0: ERR08).
    CHECK(memory.Answer(kOutOfMemory) == kDeviceLost);
    CHECK(memory.InARow() == 1);
    CHECK(memory.Answer(kOk) == kOk);  // a few good frames are not a cure
    CHECK(memory.Answer(kOutOfVideoMemory) == kDeviceLost);
    CHECK(memory.Answer(kOutOfMemory) == kDeviceLost);
    CHECK(memory.InARow() == PresentMemory::kMaxInARow);
    // The resets did not help: the game's own error, as before; and again for every one after it.
    CHECK(memory.Answer(kOutOfMemory) == kOutOfMemory);
    CHECK(memory.Answer(kOutOfVideoMemory) == kOutOfVideoMemory);
    CHECK(memory.Total() == 5);
}

TEST_CASE("Present's out of memory: a cure (enough good frames) starts a new row", "[render]") {
    PresentMemory memory;
    for (int row = 0; row < 4; ++row) {
        INFO(row);
        for (int i = 0; i < PresentMemory::kMaxInARow; ++i) CHECK(memory.Answer(kOutOfMemory) == kDeviceLost);
        for (int i = 0; i < PresentMemory::kCuredFrames; ++i) memory.Answer(kOk);
    }
    CHECK(memory.Total() == 4 * PresentMemory::kMaxInARow);
    // One frame short of a cure: the row goes on.
    PresentMemory shortOfIt;
    for (int i = 0; i < PresentMemory::kMaxInARow; ++i) CHECK(shortOfIt.Answer(kOutOfMemory) == kDeviceLost);
    for (int i = 0; i < PresentMemory::kCuredFrames - 1; ++i) shortOfIt.Answer(kOk);
    CHECK(shortOfIt.Answer(kOutOfMemory) == kOutOfMemory);
    // Lost frames between are no cure either (the game is resetting).
    PresentMemory resetting;
    for (int i = 0; i < PresentMemory::kMaxInARow; ++i) CHECK(resetting.Answer(kOutOfMemory) == kDeviceLost);
    for (int i = 0; i < PresentMemory::kCuredFrames * 2; ++i) resetting.Answer(kDeviceLost);
    CHECK(resetting.Answer(kOutOfMemory) == kOutOfMemory);
}

// "black screen after arena 39.c" (2026-12-16): the reset's first wait for the card polled for good.
TEST_CASE("the wait for the card ends, answered or not", "[render]") {
    std::uint32_t now = 0xFFFFFF00u;  // the tick count wraps on the way
    std::uint32_t polls = 0, spins = 0;
    const auto clock = [&] { return now; };
    const auto nap = [&](std::uint32_t ms) {
        spins += ms == 0;
        now += ms == 0 ? 1 : ms;
    };
    CardWaits waits;
    CHECK(waits.LimitMs() == CardWaits::kFirstMs);
    const CardWait quick = WaitForCard([&] { return ++polls < 20; }, clock, nap, waits.LimitMs());
    CHECK(quick.answered);
    CHECK(quick.ms == 19);
    waits.Ended(quick.answered);
    CHECK(waits.LimitMs() == CardWaits::kFirstMs);

    spins = 0;
    const CardWait never = WaitForCard([] { return true; }, clock, nap, waits.LimitMs());
    CHECK_FALSE(never.answered);
    CHECK(never.ms == CardWaits::kFirstMs);
    CHECK(spins == CardWaits::kSpinMs);  // then it leaves the processor alone
    waits.Ended(never.answered);
    CHECK(waits.LimitMs() == CardWaits::kNextMs);  // the reset's two others do not cost three seconds each
    CHECK(WaitForCard([] { return true; }, clock, nap, waits.LimitMs()).ms == CardWaits::kNextMs);
    waits.DeviceReset();
    CHECK(waits.LimitMs() == CardWaits::kFirstMs);  // a new device answers again
    waits.Ended(false);
    waits.Ended(true);
    CHECK(waits.LimitMs() == CardWaits::kFirstMs);
    CHECK(WaitForCard([] { return false; }, clock, nap, 0).answered);
}

// The shot pass's hook (adapters/re5/src/shot_guard.h): a tester's crash at 0x007787F8 read a sold gun's vtable as
// FC069F81 (Discord "Sherry crash overrun", 2026-12-13), the Deck's as 1.0f and once at 0x00778831 (2026-12-05).
TEST_CASE("an object looks alive only with a vtable in the game's data and code at the slot the pass calls", "[physics]") {
    using rmre5::shotguard::LooksLikeObject;
    constexpr std::uintptr_t kPhysicsVtable = 0x00F59B90;  // sBioHavok's: a real vtable in the game's data
    constexpr std::uintptr_t kCode = 0x00778700;           // a function in the game's code
    CHECK(LooksLikeObject(kPhysicsVtable, kCode));
    CHECK_FALSE(LooksLikeObject(0xFC069F81u, kCode));  // the tester's freed gun
    CHECK_FALSE(LooksLikeObject(0x3F800000u, kCode));  // the Deck's: 1.0f
    CHECK_FALSE(LooksLikeObject(0, 0));                // freed and zeroed
    CHECK_FALSE(LooksLikeObject(kPhysicsVtable + 2, kCode));  // not aligned
    CHECK_FALSE(LooksLikeObject(kCode, kCode));               // a vtable in code is not one
    CHECK_FALSE(LooksLikeObject(kPhysicsVtable, 0x3F800000u));  // the slot is not code
    CHECK_FALSE(LooksLikeObject(kPhysicsVtable, kPhysicsVtable));
}

TEST_CASE("a shot the pass would fault on: its entry, its gun, the cast to uWeapon, the gun's owner", "[physics]") {
    using namespace rmre5::shotguard;
    constexpr std::uintptr_t kVtable = 0x00F59B90;
    constexpr std::uintptr_t kCode = 0x00778700;
    ShotRead live;
    live.gun = 0x0BFDCE20;
    live.vtable = kVtable;
    live.slot = kCode;
    live.weapon = true;
    CHECK(CheckShot(live) == ShotFault::None);  // a gun with no owner: the pass goes on without one

    ShotRead noGun;
    CHECK(CheckShot(noGun) == ShotFault::None);  // the pass skips a shot with no gun
    ShotRead badEntry;
    badEntry.entry = false;
    CHECK(CheckShot(badEntry) == ShotFault::Entry);

    ShotRead freed = live;
    freed.vtable = 0xFC069F81u;  // 0x007787F8
    CHECK(CheckShot(freed) == ShotFault::Gun);

    ShotRead destroyed = live;
    destroyed.weapon = false;  // a base class's vtable left by the destructors: 0x00778831
    CHECK(CheckShot(destroyed) == ShotFault::NotWeapon);

    ShotRead owned = live;
    owned.owner = 0x0A000000;
    owned.ownerVtable = kVtable;
    owned.ownerSlot = kCode;
    CHECK(CheckShot(owned) == ShotFault::None);
    owned.ownerVtable = 0x3F800000u;  // the owner freed while its shot waited: 0x0077883D
    CHECK(CheckShot(owned) == ShotFault::Owner);
    owned.ownerVtable = 0;  // the owner could not be read (ReadShot's fallback of 1)
    CHECK(CheckShot(owned) == ShotFault::Owner);
}
