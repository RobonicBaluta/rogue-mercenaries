#pragma once

// RE5's answer to the host's member list as a Duo match starts (events 0x18 "match" and 0x19 "match other" in the network
// object's handler 0x00798100, build 11465250), judged again from what the handler read, for the log line that says why a
// PC's game refused the match (2026-12-23, lobby 109775244189015183: the guest's game got "match other", left 34 ms later
// and the run stopped while the next arena loaded; the logs could not say why).
//
// The handler, for a result >= 0: the count (capped at 16) to +0x12D8 and the members to +0x12C8; a list of 2 or more sets
// the verdict +0x12C4 to 1 when this PC's member (+0x58) is in it, then, with a verdict other than 0 (one left from before
// counts), the seat check 0x00795580 runs; else the verdict is -1. A result below 0 is the verdict itself. The seat check
// runs unless the game work's mode (+0x58) is 0, 3 or 4: each seat i of 0..3 that is ready (game work +0x620 + i*4 == 2) and
// of a playing kind (+0x630 + i*4 is 1 or 2) needs its member, the first m of 0..15 whose record byte (network + m*0x70 +
// 0xA4) has its top bit set and seat i in its low two bits (0x00795150; 0xFF when none), in the list, else the verdict is -1.
// The lobby's ready wait (0x00A43670, state 0x1E) takes -1 to its error 0x12 and leaves the session.
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace rmre5::match_check {

inline constexpr int kMembers = 16;
inline constexpr int kSeats = 4;

struct View {
    std::int32_t result = 0;      // the event's result (below 0: a failure, stored as the verdict)
    std::int32_t count = 0;       // the event's member count, as it came
    std::array<std::uint8_t, kMembers> list{};  // the host's member list (the first `count`, at most 16)
    std::uint8_t own = 0xFF;      // this PC's member (network +0x58)
    std::int32_t before = 0;      // the verdict before the event (+0x12C4)
    std::int32_t mode = -1;       // the game work's +0x58 (the seat check skipped for 0, 3 and 4)
    std::array<std::int32_t, kSeats> seatState{};  // game work +0x620 + i*4 (2: ready)
    std::array<std::int32_t, kSeats> seatKind{};   // game work +0x630 + i*4 (1, 2: a player's)
    std::array<std::uint8_t, kMembers> seatByte{}; // each member record's +0xA4 (top bit: seated; low two bits: the seat)
};

enum class Why : std::uint8_t {
    Accepted,     // this PC is in the list and every ready seat's member too
    Failed,       // the event's own result is below 0
    Alone,        // a list of fewer than 2
    NotListed,    // this PC's member is not in the list (nor a verdict from before)
    SeatMissing,  // a ready seat's member is not in the list (0xFF: no member record holds that seat)
};

struct Judgement {
    std::int32_t verdict = 0;  // what RE5 leaves at +0x12C4: 1 accepted, -1 refused (or the failed result)
    Why why = Why::Accepted;
    int seat = -1;             // SeatMissing: the seat
    int member = -1;           // SeatMissing: its member (255: none)
};

inline int Count(const View& v) { return v.count > kMembers - 1 ? kMembers : v.count; }

inline bool Listed(const View& v, std::uint8_t member) {
    const int count = Count(v);
    for (int i = 0; i < count; ++i)
        if (v.list[static_cast<std::size_t>(i)] == member) return true;
    return false;
}

// 0x00795150: the first member whose record holds the seat, 0xFF when none.
inline std::uint8_t SeatMember(const View& v, int seat) {
    for (int m = 0; m < kMembers; ++m) {
        const std::uint8_t b = v.seatByte[static_cast<std::size_t>(m)];
        if ((b & 0x80) && (b & 3) == seat) return static_cast<std::uint8_t>(m);
    }
    return 0xFF;
}

inline Judgement Judge(const View& v) {
    Judgement j;
    if (v.result < 0) return {v.result, Why::Failed};
    if (Count(v) <= 1) return {-1, Why::Alone};
    j.verdict = Listed(v, v.own) ? 1 : v.before;
    if (j.verdict == 0) return {-1, Why::NotListed};
    if (j.verdict < 0) j.why = Why::NotListed;  // a refusal left from before stands whatever the seats say
    if (v.mode == 0 || v.mode == 3 || v.mode == 4) return j;
    for (int i = 0; i < kSeats; ++i) {
        const auto s = static_cast<std::size_t>(i);
        if (v.seatState[s] != 2 || (v.seatKind[s] != 1 && v.seatKind[s] != 2)) continue;
        const std::uint8_t member = SeatMember(v, i);
        if (!Listed(v, member)) return {-1, Why::SeatMissing, i, member};
    }
    return j;
}

inline std::string Reason(const Judgement& j, const View& v) {
    char text[160];
    switch (j.why) {
        case Why::Accepted:
            return j.verdict == 1 && !Listed(v, v.own) ? "accepted on a verdict left from before (this PC not in the list)" : "accepted";
        case Why::Failed: std::snprintf(text, sizeof text, "refused: the event failed (result 0x%08X)", static_cast<unsigned>(v.result)); return text;
        case Why::Alone: std::snprintf(text, sizeof text, "refused: a list of %d member(s)", static_cast<int>(v.count)); return text;
        case Why::NotListed:
            std::snprintf(text, sizeof text, "refused: this PC's member %u is not in the list%s", static_cast<unsigned>(v.own),
                          v.before < 0 && Count(v) > 1 ? " (a refusal left from before stands)" : "");
            return text;
        case Why::SeatMissing:
            if (j.member == 0xFF) std::snprintf(text, sizeof text, "refused: seat %d is ready but no member record holds it", j.seat);
            else std::snprintf(text, sizeof text, "refused: seat %d's member %d is not in the list", j.seat, j.member);
            return text;
    }
    return "?";
}

// The facts in one line: "list [0 1], this PC 1, seats 2/2 2/2 0/0 0/0, members' seats 0:0 1:1, mode 2, before 0".
inline std::string Facts(const View& v) {
    std::string out = "list [";
    const int count = Count(v);
    for (int i = 0; i < count; ++i) out += (i ? " " : "") + std::to_string(v.list[static_cast<std::size_t>(i)]);
    out += "], this PC " + std::to_string(v.own) + ", seats (state/kind)";
    for (int i = 0; i < kSeats; ++i)
        out += " " + std::to_string(v.seatState[static_cast<std::size_t>(i)]) + "/" + std::to_string(v.seatKind[static_cast<std::size_t>(i)]);
    out += ", members' seats";
    bool any = false;
    for (int m = 0; m < kMembers; ++m) {
        const std::uint8_t b = v.seatByte[static_cast<std::size_t>(m)];
        if (!(b & 0x80)) continue;
        out += " " + std::to_string(m) + ":" + std::to_string(b & 3);
        any = true;
    }
    if (!any) out += " none";
    out += ", mode " + std::to_string(v.mode) + ", before " + std::to_string(v.before);
    return out;
}

}  // namespace rmre5::match_check
