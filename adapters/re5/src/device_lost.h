// A device lost while the game locks a dynamic buffer. A tester's crash (Mew, #bug-reports "game crash on ancient ruins",
// 2026-12-02 four times and 2026-12-04 once, 0.3.4g and 0.3.6): `D3DERR_DEVICELOST : mpVertexBuffer->Lock(0,0,
// &mpVertexData,D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK)`, each time a few seconds into a match, from the renderer's frame
// build (0x004581F0) through its dynamic vertex buffer lock (0x005ECE00). That lock hands Lock's result to the game's
// D3D result check (0x0045B3F0), which ends the game on any error. A device lost at the frame's Present is another story:
// the game marks it (0x00454F44), stops drawing and resets the device once TestCooperativeLevel allows (0x00452E80); that
// PC did so mid-arena at 19:03:55 the same evening. Direct3D 9 promises that a lock succeeds on a lost device; on that
// PC's driver a DISCARD lock that waits on a hung GPU (a driver reset) returned the error instead.
//
// The mod's own lock (device_lost.cpp) does what the game's did and, when Lock says D3DERR_DEVICELOST, hands the frame
// spare memory instead: the buffer is not marked locked (+0xC bit 0x8000), so the game's unlock code never runs Unlock
// on it, and the frame goes on to its Present, where the game's own reset takes over.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace rmre5::devicelost {

constexpr std::int32_t kOk = 0;
constexpr std::int32_t kDeviceLost = static_cast<std::int32_t>(0x88760868u);  // D3DERR_DEVICELOST

// The game's buffer (vertex and index alike, made by 0x005ECEB0 / 0x005ECFD0): +0xC flags, +0x10 the IDirect3D*Buffer9,
// +0x14 the locked data, +0x18 its size in bytes.
constexpr std::uint32_t kFlagDynamic = 0x2;     // made D3DUSAGE_DYNAMIC: locked with DISCARD or NOOVERWRITE
constexpr std::uint32_t kFlagLocked = 0x8000;   // between the lock and the unlock

constexpr std::uint32_t kLockNoOverwrite = 0x1000;  // D3DLOCK_NOOVERWRITE
constexpr std::uint32_t kLockDiscard = 0x2000;      // D3DLOCK_DISCARD
constexpr std::uint32_t kLockNoSysLock = 0x800;     // D3DLOCK_NOSYSLOCK

/// The flags the game's vertex buffer lock (0x005ECE00) passes: a static buffer NOSYSLOCK; a dynamic one DISCARD, or
/// NOOVERWRITE when its caller adds to what the frame wrote (its byte argument).
constexpr std::uint32_t VertexLockFlags(std::uint32_t bufferFlags, bool append) {
    if (!(bufferFlags & kFlagDynamic)) return kLockNoSysLock;
    return kLockNoSysLock | (append ? kLockNoOverwrite : kLockDiscard);
}

/// The index buffer lock's (0x005ED080): the same without the append.
constexpr std::uint32_t IndexLockFlags(std::uint32_t bufferFlags) {
    return (bufferFlags & kFlagDynamic) ? (kLockNoSysLock | kLockDiscard) : kLockNoSysLock;
}

enum class Answer {
    Data,   // Lock worked: the buffer's own memory, marked locked (the game's unlock follows)
    Spare,  // the device is lost: spare memory, not marked locked (no unlock follows)
    Game,   // anything else: the game's own lock again, which reports it as before (its fatal error)
};

/// What the mod's lock does with Lock's result. `spare` is whether spare memory could be had for this buffer.
constexpr Answer AnswerFor(std::int32_t hr, bool spare) {
    if (hr == kOk) return Answer::Data;
    if (hr == kDeviceLost && spare) return Answer::Spare;
    return Answer::Game;
}

/// Memory a frame writes into while the device is lost, one block per game buffer so two buffers locked together (the
/// frame build's vertices and indices, 0x005EC3A0's copy from one to the other) never share. Blocks are only ever added:
/// one that is outgrown stays alive, as a caller may still be writing into it, and with every slot taken the buffers
/// share one more block. Aligned to a page, as a driver's memory is (the game's SSE writes need 16 bytes). Not
/// thread-safe: the caller holds a lock.
class SpareBlocks {
public:
    static constexpr std::size_t kSlots = 32;
    static constexpr std::size_t kMaxBytes = std::size_t{64} << 20;  // over that, no spare memory (the game's error)
    static constexpr std::size_t kAlign = 4096;

    /// At least `bytes` of writable memory for the buffer at `buffer`; nullptr for 0 bytes or over kMaxBytes.
    void* For(std::uintptr_t buffer, std::size_t bytes) {
        if (bytes == 0 || bytes > kMaxBytes) return nullptr;
        Slot* slot = nullptr;
        for (Slot& s : slots_) {
            if (s.buffer == buffer) {
                slot = &s;
                break;
            }
        }
        if (!slot) {
            for (Slot& s : slots_) {
                if (s.buffer == 0) {
                    s.buffer = buffer;
                    slot = &s;
                    break;
                }
            }
        }
        if (!slot) slot = &shared_;  // every slot taken
        if (slot->bytes < bytes) {
            auto block = std::make_unique<std::uint8_t[]>(bytes + kAlign);
            const auto raw = reinterpret_cast<std::uintptr_t>(block.get());
            slot->data = reinterpret_cast<void*>((raw + kAlign - 1) & ~static_cast<std::uintptr_t>(kAlign - 1));
            slot->bytes = bytes;
            held_ += bytes;
            kept_.push_back(std::move(block));
        }
        return slot->data;
    }

    /// Bytes asked for in all, the outgrown blocks included.
    std::size_t Held() const { return held_; }

private:
    struct Slot {
        std::uintptr_t buffer = 0;
        void* data = nullptr;
        std::size_t bytes = 0;
    };
    Slot slots_[kSlots];
    Slot shared_;
    std::size_t held_ = 0;
    std::vector<std::unique_ptr<std::uint8_t[]>> kept_;
};

}  // namespace rmre5::devicelost
