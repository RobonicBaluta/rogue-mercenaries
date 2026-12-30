#pragma once

// The taunts' set in a fight (the Taunts workshop, desk taunts, 2026-12-29, https://claude.ai/artifact/UBjBoKwmkJww11SqCJwSLK;
// the user's ask: "you should be able to wear and use multiple taunts, including the base one from the character"). Their
// picks: four slots, one a D-pad direction (t-count "four"); a tap of the taunt (L3 + R3, the keyboard's taunt key) plays the
// top one, a hold opens the wheel and the D-pad (or 1 to 4) picks (t-pick "taphold"); OWN TAUNT is everyone's (t-own "free");
// the partner sees the one played (qp-partner, with its name over their head).
//
// Here: the tap and the hold, the wheel's pick and its time, and the message that tells the partner's PC which taunt a provoke
// plays (protocol 34, "RMB1", bound to the session and the arena as the supply crates' are; an older build lets it go to the
// game, which ignores it, and plays its own taunt on the copy). No engine: taunts_drive.inc plays them.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

#include "online_inventory_codec.h"
#include "rm/crates.h"

namespace rmre5::tauntset {

inline constexpr unsigned short kPadCombo = 0x0040 | 0x0080;  // XInput's two stick clicks (L3 + R3): the game's taunt
inline constexpr unsigned short kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008;
inline constexpr unsigned short kDpad = kDpadUp | kDpadDown | kDpadLeft | kDpadRight;
inline constexpr double kHoldSeconds = 0.5;   // held this long: the wheel
inline constexpr double kWheelSeconds = 2.0;  // the wheel stays this long once let go, for a pick
inline constexpr double kAskedFor = 1.0;      // a taunt asked for is the one the next provoke plays within this

// The map editor's own L3 + R3 hold (map_editor.cpp) waits while the set has the combo (in a run's arena).
inline std::atomic<bool> g_padTaken{false};

/// The slot a D-pad press picks (UP, RIGHT, DOWN, LEFT: the set's order), -1 none or two at once.
inline int SlotOfDpad(unsigned short pressed) {
    switch (pressed & kDpad) {
        case kDpadUp: return 0;
        case kDpadRight: return 1;
        case kDpadDown: return 2;
        case kDpadLeft: return 3;
        default: return -1;
    }
}

/// What a step asks for.
struct Out {
    int play = -1;           // the slot to play now (-1 none)
    bool opened = false;     // the wheel opened this step
    bool closed = false;     // ... closed (a pick, its time, the taunt pressed again)
};

/// One player's taunt button and wheel, tick by tick.
class Wheel {
public:
    /// `down` the taunt held now (the pad's combo or the key), `pick` a slot picked this step (a D-pad or a number pressed: -1
    /// none), `set` the set worn, `may` whether the player may taunt now (a run's arena, in control). With one taunt or none in
    /// the set a press plays it at once (no wheel to wait for).
    Out Step(bool down, int pick, const rm::crates::TauntSet& set, bool may, double now) {
        Out o;
        const bool pressed = down && !was_;
        const bool released = !down && was_;
        was_ = down;
        if (!may) {
            if (open_) o.closed = true;
            open_ = held_ = false;
            return o;
        }
        if (open_) {
            const bool expired = !down && now > openUntil_;
            if (pick >= 0 && pick < rm::crates::kTauntSlots && !set[static_cast<std::size_t>(pick)].empty()) {
                o.play = pick;
                o.closed = true;
                open_ = held_ = false;
                eaten_ = down;
                return o;
            }
            if (pressed || expired) {  // the taunt again: closed, nothing played
                o.closed = true;
                open_ = held_ = false;
                eaten_ = down;
                return o;
            }
            if (released) openUntil_ = now + kWheelSeconds;
            return o;
        }
        if (eaten_) {  // the press that closed the wheel is no tap as it is let go
            eaten_ = down;
            return o;
        }
        if (pressed) {
            if (rm::crates::TauntsIn(set) <= 1) {
                o.play = rm::crates::TapSlot(set);
                eaten_ = true;
                return o;
            }
            held_ = true;
            downAt_ = now;
            return o;
        }
        if (held_ && released) {
            held_ = false;
            o.play = rm::crates::TapSlot(set);
            return o;
        }
        if (held_ && down && now - downAt_ >= kHoldSeconds) {
            held_ = false;
            open_ = true;
            openUntil_ = now + kWheelSeconds;
            o.opened = true;
        }
        return o;
    }
    /// Not live (no arena): nothing kept; a button held is no press when it comes back.
    void Idle(bool down) {
        *this = {};
        was_ = down;
        eaten_ = down;
    }
    [[nodiscard]] bool Open() const { return open_; }
    [[nodiscard]] bool Holding() const { return held_; }

private:
    bool was_ = false;
    bool held_ = false;     // pressed, the tap or the hold not known yet
    bool open_ = false;
    bool eaten_ = false;    // a press used already (the wheel's close, a one-taunt set's play): its release is nothing
    double downAt_ = 0.0;
    double openUntil_ = 0.0;
};

/// The taunt a slot holds ("" none), and whether it is the character's own.
inline const std::string& InSlot(const rm::crates::TauntSet& set, int slot) {
    static const std::string none;
    return slot >= 0 && slot < rm::crates::kTauntSlots ? set[static_cast<std::size_t>(slot)] : none;
}

// ---- the message: which taunt this provoke plays --------------------------------------------------------------------------
inline constexpr std::uint16_t kProtocol = 34;
inline constexpr std::size_t kPacketSize = 64;
inline constexpr std::size_t kIdBytes = 24;  // the taunt's id, zero padded (kOwnTaunt for the character's own)
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

struct Tag {
    std::string name;
    double until = 0.0;
    std::uintptr_t actor = 0;
    bool Shows(std::uintptr_t current, double now) const {
        return current && current == actor && !name.empty() && now <= until;
    }
};

struct Taunt {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = false;
    std::string id;              // a Pose id or kOwnTaunt
    std::uint8_t relayedSeat = 0;  // 0 direct, 1..3 guest whose action the host forwards
    bool operator==(const Taunt&) const = default;
};
inline bool Valid(const Taunt& t) {
    if (t.relayedSeat && (!t.fromHost || t.relayedSeat >= 4)) return false;
    if (!t.epoch || !t.sequence || t.id.empty() || t.id.size() >= kIdBytes) return false;
    return std::all_of(t.id.begin(), t.id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

/// The wire: 15, the slot, protocol 34, 0, "RMB1", the two challenges, the arena's epoch, the sequence; the direction (1 the
/// host's, 2 the guest's), two zero bytes, relay seat, the id (24 bytes, zero padded). Decode encodes again and compares.
inline bool Encode(const Binding& b, const Taunt& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'B'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.fromHost ? 1 : 2;
    p[39] = m.relayedSeat;
    std::memcpy(p.data() + 40, m.id.data(), m.id.size());
    return true;
}

inline bool Decode(const Binding& b, const Packet& p, Taunt& out) {
    using namespace online_inventory;
    if (p[36] != 1 && p[36] != 2) return false;
    Taunt m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = p[36] == 1;
    m.relayedSeat = p[39];
    const char* id = reinterpret_cast<const char*>(p.data() + 40);
    m.id.assign(id, strnlen(id, kIdBytes));
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the partner's newest taunt of this arena (an older or a repeated one changes nothing).
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;
    Taunt latest{};
    bool Accept(const Taunt& m) {
        if (!Valid(m)) return false;
        if (m.epoch != epoch) {
            *this = {};
            epoch = m.epoch;
        } else if (m.sequence <= sequence) {
            return false;
        }
        sequence = m.sequence;
        latest = m;
        return true;
    }
};

/// The partner's copy entered its provoke at `entered` (this PC's clock): the taunt it plays. A message heard within kAskedFor
/// of it (before or after) is theirs; else their set's top one (their wire), else their own.
inline std::string PartnerTaunt(const std::optional<Taunt>& heard, double heardAt, double entered, const rm::crates::TauntSet& theirs) {
    if (heard && heardAt >= entered - kAskedFor && heardAt <= entered + kAskedFor) return heard->id;
    const int top = rm::crates::TapSlot(theirs);
    return top >= 0 ? theirs[static_cast<std::size_t>(top)] : std::string(rm::crates::kOwnTaunt);
}

}  // namespace rmre5::tauntset
