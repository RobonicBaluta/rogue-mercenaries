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
constexpr std::int32_t kOutOfMemory = static_cast<std::int32_t>(0x8007000Eu);       // E_OUTOFMEMORY
constexpr std::int32_t kOutOfVideoMemory = static_cast<std::int32_t>(0x8876017Cu);  // D3DERR_OUTOFVIDEOMEMORY

/// Present out of memory. A tester's game stopped with "ERR08 : Memory overrun" on a stage's first frame, twice, as
/// Schoolgirl Sherry (Discord "Sherry crash overrun" 1581746723901014047, 2026-12-13, 0.3.8a): the driver's Present said
/// E_OUTOFMEMORY with 2.5 GB of the 4 GB address space free (the game large-address-aware) and, in a later log (0.3.9c,
/// 2026-12-16), 221 MB of a 7,238 MB graphics budget in use: no memory had run out, the card had failed on a model whose
/// parts point past its vertices (model_guard.h). The game's D3D result check (0x0045B3F0) ends the game with ERR08 on E_OUTOFMEMORY and
/// D3DERR_OUTOFVIDEOMEMORY alone. Told D3DERR_DEVICELOST instead, the game takes its own way back from a lost device
/// (0x00454F44 marks it; 0x00452E80 sees TestCooperativeLevel's D3D_OK as "reset now", releases its D3DPOOL_DEFAULT
/// resources and resets the device), which that PC already went through about twice a session. A few in a row with no
/// good frames between them (the reset did not help) go to the game as they always did: its ERR08.
class PresentMemory {
public:
    static constexpr int kMaxInARow = 3;       // resets tried before the game hears it
    static constexpr int kCuredFrames = 300;   // presented frames (about 5 s) after which the next failure starts a new row

    /// What the game's Present returns for `hr`: the same, or kDeviceLost for an out of memory a reset may cure.
    std::int32_t Answer(std::int32_t hr) {
        if (hr != kOutOfMemory && hr != kOutOfVideoMemory) {
            if (hr == kOk && goodFrames_ < kCuredFrames) ++goodFrames_;
            return hr;
        }
        if (goodFrames_ >= kCuredFrames) inARow_ = 0;
        goodFrames_ = 0;
        ++total_;
        if (inARow_ >= kMaxInARow) return hr;
        ++inARow_;
        return kDeviceLost;
    }
    /// The resets tried in the current row (1 to kMaxInARow), and every out of memory this session.
    int InARow() const { return inARow_; }
    int Total() const { return total_; }

private:
    int inARow_ = 0;
    int goodFrames_ = kCuredFrames;
    int total_ = 0;
};

/// The renderer's wait for the card (0x004559A0): it asks the card to mark the end of its work and polls until it has,
/// without a limit. The device reset waits that way three times. Discord "black screen after arena 39.c"
/// (1582702674384658544, 2026-12-16): Present lost the device 0.3 s into an arena, the reset began, and the driver never
/// answered the first wait: no frame again, the screen black until the player closed the game (and once more where the
/// device was only called lost, PresentMemory above). Nothing depends on the answer: the reset lets go of its resources and
/// asks the driver for a new device either way. So the wait ends.
class CardWaits {
public:
    static constexpr std::uint32_t kFirstMs = 3000;  // longer than Windows gives a hung card (2 s) before it restarts it
    static constexpr std::uint32_t kNextMs = 200;    // the next ones, once the card let one pass
    static constexpr std::uint32_t kSpinMs = 50;     // polled without a pause for so long, as the game does; then every ms

    std::uint32_t LimitMs() const { return silent_ ? kNextMs : kFirstMs; }
    void Ended(bool answered) { silent_ = !answered; }
    void DeviceReset() { silent_ = false; }

private:
    bool silent_ = false;
};

struct CardWait {
    bool answered = false;
    std::uint32_t ms = 0;
};

/// How long a Reset that says the device is still lost is tried again: the game takes that answer for its fatal error,
/// and a card that did not answer the wait above may still be restarting.
constexpr std::uint32_t kResetAgainMs = 5000;

/// Polls `busy` until it says no or `limitMs` are over on `clock` (ms, may wrap); `nap` sleeps so many ms between.
template <class Busy, class Clock, class Nap>
CardWait WaitForCard(Busy busy, Clock clock, Nap nap, std::uint32_t limitMs) {
    CardWait wait;
    const std::uint32_t start = clock();
    while (busy()) {
        wait.ms = clock() - start;
        if (wait.ms >= limitMs) return wait;
        nap(wait.ms < CardWaits::kSpinMs ? 0u : 1u);
    }
    wait.ms = clock() - start;
    wait.answered = true;
    return wait;
}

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
