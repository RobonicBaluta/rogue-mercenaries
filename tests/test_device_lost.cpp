// A device lost while the game locks a dynamic buffer (adapters/re5/src/device_lost.h; Mew's crash on Discord,
// "game crash on ancient ruins": `D3DERR_DEVICELOST : mpVertexBuffer->Lock(0,0,&mpVertexData,D3DLOCK_DISCARD |
// D3DLOCK_NOSYSLOCK)` five times, each a few seconds into a match).
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstring>
#include <set>
#include <vector>

#include "../adapters/re5/src/device_lost.h"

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
