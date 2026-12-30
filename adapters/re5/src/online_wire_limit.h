#pragma once

// What RE5's own network can carry, as its code has it (2026-12-21; research/online-coop.md, "How big a message may be").
// NetworkSession sends a custom message (its vtable +0x4C, 0x0041B970) through a queue of 0x2000 bytes for each partner, in
// order: 7 bytes of header, the kind, the message. The datagram builder (0x0041A2D0) puts whole queued messages into a
// datagram of at most 0x300 bytes, up to 0x400 once the link is measured (0x00420B10), after its own 0x16 bytes; it never cuts
// a message. One too big for that datagram never leaves: it stays first in the queue, nothing behind it is sent either, and
// once the queue is full RE5 drops the partner by itself (0x80030032). That was the reward's 1016 bytes (the user's four runs
// of 2026-12-21, each closed a few seconds after the guest left the stage clear); 832 bytes passed only on a measured link.
// No game memory here: net_probe.cpp's SendToPartner is the one place that sends.
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rmre5::online_wire {

inline constexpr std::size_t kDatagram = 0x300;      // the smallest a link gives; 0x400 at most, once measured
inline constexpr std::size_t kDatagramHeader = 0x16;
inline constexpr std::size_t kMessageHeader = 3 + 1; // in the datagram: the length, the flags, the kind
// The longest message of ours that always leaves: 742 bytes.
inline constexpr std::size_t kMostMessage = kDatagram - kDatagramHeader - kMessageHeader;
static_assert(kMostMessage == 742);
constexpr bool Fits(std::size_t size) { return size > 0 && size <= kMostMessage; }

// The queue: a message takes 8 bytes more there, until the partner has it. Ours leave the last part of it to the game's own
// messages; only a run's last word (Say::Last) goes into that too, all but its end.
inline constexpr std::size_t kQueued = 7 + 1;
inline constexpr std::size_t kGamesShare = 0x400;
inline constexpr std::size_t kLastShare = 0x100;
constexpr std::size_t QueuedBytes(std::size_t size, std::size_t count = 1) {
    constexpr std::size_t max = std::numeric_limits<std::size_t>::max();
    if (size > max - kQueued) return max;
    const std::size_t each = size + kQueued;
    return count > max / each ? max : count * each;
}
constexpr bool RoomFor(std::size_t used, std::size_t capacity, std::size_t size, std::size_t count = 1,
                       std::size_t left = kGamesShare) {
    constexpr std::size_t max = std::numeric_limits<std::size_t>::max();
    if (used > capacity || left > capacity - used || size > max - kQueued) return false;
    const std::size_t each = size + kQueued;
    return count <= (capacity - used - left) / each;
}

// Again: said again by its sender until it is answered or outdated. Pulse: the pair's own word each second (the arena's
// snapshot and readiness: 5 seconds without one and the pair is lost; the handshake: 12). Last: said once (the match stopped,
// this PC no longer ready).
enum class Say { Again, Pulse, Last };
// Keep space for readiness and the largest HUD, including uneven deposits in a pair.
inline constexpr std::size_t kPulseShare = (652 + kQueued) + (736 + kQueued);

// What goes into the queue now. Messages that only say something together (the shop's 8, a reward's parts) go in all at once or
// not at all. While such a group waits for room the others leave it theirs, or on a bad link they would fill each gap; but a
// pulse waits for nobody, and the others always leave it its share (2026-12-21: a group that pulses waited for, or a queue full
// to the same mark for all, left the arena without its word for more than its 5 seconds on a slow link).
class Gate {
public:
    bool Takes(std::size_t used, std::size_t capacity, std::size_t size, std::size_t count, std::uint32_t nowMs, Say say = Say::Again) {
        if (say == Say::Last) return RoomFor(used, capacity, size, count, kLastShare);
        if (say == Say::Pulse) return RoomFor(used, capacity, size, count);
        if (group_ && nowMs - askedAt_ > kForgetMs) group_ = 0;  // its sender no longer asks
        if (count == 1) {
            if (used > capacity || group_ > capacity - used) return false;
            return RoomFor(used + group_, capacity, size, 1, kGamesShare + kPulseShare);
        }
        const bool room = RoomFor(used, capacity, size, count);
        const std::size_t bytes = QueuedBytes(size, count);
        if (bytes >= group_) {
            group_ = room ? 0 : bytes;
            askedAt_ = nowMs;
        }
        return room;
    }
private:
    static constexpr std::uint32_t kForgetMs = 2000;
    std::size_t group_ = 0;  // the bytes of the group that waits
    std::uint32_t askedAt_ = 0;
};

// When something long is said again: at once when it changed, then every 3 seconds (2026-12-21; each second until then), for a
// partner that was not listening yet; half a second after a try that found no room.
class Repeat {
public:
    void Changed() { next_ = 0.0; }
    bool Due(double now) const { return now >= next_; }
    void Said(double now, bool went) { next_ = now + (went ? 3.0 : 0.5); }
private:
    double next_ = 0.0;
};

}  // namespace rmre5::online_wire
