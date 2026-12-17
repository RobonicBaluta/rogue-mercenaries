// The game's controller calls, followed wherever another mod sends them (2026-12-17, a Nexus player through the user, desk
// bug-from-nexus: "player2 cannot move there controller to select a character", "it says no controller found"; their log:
// "pads 0", "START RUN input was not identified"). RE3Controls (Nexus 1141, its own xinput1_3.dll, read from its source,
// v1.9) points the game's import slot for XInputGetState at a function inside itself about three seconds after the window
// shows. The mod listens on the DLL's exported XInputGetState, which the game then never calls again: no pad was seen,
// player 2's menu, the specials' buttons and the input held back under a menu all went with it.
//
// The game has one way to the pads: the slot (re5_layout.h kImportXInputGetState, read by one jump). This watches it; once
// it has held a function that is neither the export the mod hooked nor the mod's own for a while, the mod's own goes in
// front and calls that one (hooks_input.cpp FollowPadCalls). Nothing here knows Windows, so the tests run it, the calls
// themselves too (ThroughSlot, ThroughExport). XInputGetCapabilities' slot is not followed: only the developer's virtual
// pads answer there.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace rmre5::xroute {

/// A slot is taken over once it has held the same function this long: RE3Controls writes it again whenever it changed for
/// two to four seconds after its first write, and going in meanwhile would only have the two write over each other.
constexpr std::uint64_t kSettleMs = 3000;
/// A mod that keeps putting its own back is left alone after this many times (the log says so).
constexpr int kMaxTakes = 6;

enum class Act : std::uint8_t {
    None,
    Take,    // put the mod's own function in the slot, in front of what it holds
    GiveUp,  // it was put back too often: said once, then nothing more
};

/// What to do about the slot, looked at now and then.
class Watch {
public:
    /// `slot` what it holds, `hooked` the export the mod's hook is on (0: none: nothing is followed, as with the developer's
    /// input hooks off), `ours` the mod's own function for the slot.
    Act Look(std::uintptr_t slot, std::uintptr_t hooked, std::uintptr_t ours, std::uint64_t nowMs) {
        if (slot != seen_) {
            seen_ = slot;
            since_ = nowMs;
        }
        if (hooked == 0 || slot == 0 || slot == ours || slot == hooked || gaveUp_) return Act::None;
        if (nowMs - since_ < kSettleMs) return Act::None;
        if (takes_ >= kMaxTakes) {
            gaveUp_ = true;
            return Act::GiveUp;
        }
        return Act::Take;
    }
    /// A try at taking the slot over, whether the write went in or not (one that failed is tried again at the next look,
    /// up to kMaxTakes tries in all).
    void Taken() { ++takes_; }
    int Takes() const { return takes_; }

private:
    std::uintptr_t seen_ = 0;
    std::uint64_t since_ = 0;
    int takes_ = 0;
    bool gaveUp_ = false;
};

/// The functions the slot held as the mod went in front, oldest first. A mod that goes in front of ours later and calls
/// what it found (ours) comes back in here one call deeper: that call goes to the one before, never round in a circle.
template <class Fn>
class Chain {
public:
    /// The slot's function from now on; the same one again adds nothing. False when there is no room (kMaxTakes of them).
    bool Add(Fn next) {
        const int n = count_.load(std::memory_order_relaxed);
        if (n > 0 && links_[static_cast<std::size_t>(n - 1)] == next) return true;
        if (next == nullptr || n >= kMaxTakes) return false;
        links_[static_cast<std::size_t>(n)] = next;
        count_.store(n + 1, std::memory_order_release);
        return true;
    }
    /// What a call `depth` deep (0: the game's own) goes on to; nullptr past the oldest.
    Fn At(int depth) const {
        const int i = count_.load(std::memory_order_acquire) - 1 - depth;
        return depth >= 0 && i >= 0 ? links_[static_cast<std::size_t>(i)] : nullptr;
    }

private:
    std::array<Fn, kMaxTakes> links_{};
    std::atomic<int> count_{0};
};

/// How deep this thread is in the mod's own XInputGetState functions (thread_local in the adapter).
struct Depth {
    int calls = 0;  // the export's hook and the slot's function, nested
    int link = 0;   // the chain's next function for a call through the slot
};

/// A call through the slot: on to the newest function the slot held, then, as calls come back in, to the older ones;
/// `fallback` (the hooked export) past the oldest. One in the slot now in front of ours has called ours, so it has run
/// already and is passed over. The mod's part (`read`, given the result) happens on the outermost call only.
template <class Fn, class Read, class... Args>
auto ThroughSlot(Depth& d, const Chain<Fn>& chain, Fn inSlot, Fn ours, Fn fallback, Read&& read, Args... args)
    -> decltype(fallback(args...)) {
    int link = d.link;
    Fn next = chain.At(link);
    if (next != nullptr && next == inSlot && inSlot != ours) next = chain.At(++link);
    if (next == nullptr) next = fallback;
    const int saved = d.link;
    d.link = link + 1;
    ++d.calls;
    auto result = next(args...);
    --d.calls;
    d.link = saved;
    return d.calls == 0 ? read(result) : result;
}

/// A call of the hooked export: the mod's part only when no call of the mod's is under way on this thread (a function in
/// the slot that asks the export, inside ThroughSlot, is read once, by the outer call).
template <class Fn, class Read, class... Args>
auto ThroughExport(Depth& d, Fn original, Read&& read, Args... args) -> decltype(original(args...)) {
    ++d.calls;
    auto result = original(args...);
    --d.calls;
    return d.calls == 0 ? read(result) : result;
}

}  // namespace rmre5::xroute
