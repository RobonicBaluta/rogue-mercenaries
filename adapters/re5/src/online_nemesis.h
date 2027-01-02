#pragma once

// Nemesis' fight in online co-op (desk nemesis-as-a-boss, answered 2026-12-25: "Online in the same build: the host's mod decides,
// both PCs fight the same acts"). The host's run fights him: his acts, when he is on a knee, which player his rocket's laser
// settles on and where it lands, and when the hunt brings him back behind a player. The guest's PC sees his unit as the host's
// copy. The host updates it three times a second, more often during aim and flight, with this message (protocol 28, "RMN1",
// bound to the session and the arena as the supply crates' are, online_supply.h). With it the guest's PC draws the laser line
// on its own screen and, when a new rocket lands, sets off the blast there for its own player (each PC hurts its own player,
// as a copy's blast does). A state, not a stream: a lost one is made good by the next, and a rocket counts by its number.
// Only the host sends it. No engine, no transport.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "online_inventory_codec.h"
#include "nemesis_rocket.h"

namespace rmre5::online_nemesis {

inline constexpr std::uint16_t kProtocol = 28;
inline constexpr std::size_t kPacketSize = 80;
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

/// No Nemesis fight on (the act's value): everything else in the message is zero.
inline constexpr std::uint8_t kNoFight = 255;
inline constexpr std::uint8_t kLastAct = 2;  // his acts 0..2: the gatling, the rockets, the hunt (his phases passed)

/// The two points describe the laser during aim and lock. In flight the
/// same six floats hold the launch tail and moving nose. A guest missing
/// the first update can still recover both the muzzle and direction.
enum class State : std::uint8_t { None, Aiming, Locked, Flying };

struct Aim {
    State state = State::None;
    std::uint8_t seat = 0;           // target run seat, host first
    std::array<float, 3> from{};     // his gun
    std::array<float, 3> to{};       // where the line points
    bool operator==(const Aim&) const = default;
};

inline Aim InFlight(const rocket::Flight& f, std::uint8_t seat) {
    return {State::Flying,seat,rocket::Along(f.start,f.axis,-rocket::kLength),f.nose};
}

inline rocket::Point MuzzleOf(const Aim& shot) {
    return rocket::Along(shot.from,rocket::Direction(shot.from,shot.to),rocket::kLength);
}

struct Message {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = true;        // only the host's run sends it
    std::uint8_t act = kNoFight;
    bool down = false;           // on a knee: he cannot be hurt
    bool nightmare = false;      // his Nightmare (its own tuning: the guest's banners and blasts as the host's)
    Aim aim;
    std::uint16_t blast = 0;           // the rockets landed this arena (0 none yet; 65535 is followed by 1: NextBlast)
    std::array<float, 3> blastAt{};    // ... where the last one landed
    std::uint8_t blastSeat = 0;        // ... whom it was aimed at
    std::uint8_t hunts = 0;            // the times he came back behind a player this arena (255 is followed by 1: NextHunt)
    std::uint8_t huntSeat = 0;         // ... the last one's player
    std::uint8_t players = 2;
    bool operator==(const Message&) const = default;
};

/// The counters' next values: they never come back to 0, which means "none yet".
inline std::uint16_t NextBlast(std::uint16_t blast) { return blast == 0xFFFF ? 1 : static_cast<std::uint16_t>(blast + 1); }
inline std::uint8_t NextHunt(std::uint8_t hunts) { return hunts == 0xFF ? 1 : static_cast<std::uint8_t>(hunts + 1); }

/// The guest's: the message names a rocket it has not set off yet (`seen`: the number of the last one it did, 0 none).
inline bool NewBlast(std::uint16_t seen, const Message& m) { return m.act != kNoFight && m.blast != 0 && m.blast != seen; }
/// ... a return behind a player it has not said yet.
inline bool NewHunt(std::uint8_t seen, const Message& m) { return m.act != kNoFight && m.hunts != 0 && m.hunts != seen; }

namespace detail {
inline bool Finite(const std::array<float, 3>& v) {
    return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x) && std::fabs(x) < 1.0e7f; });
}
inline bool Zero(const std::array<float, 3>& v) { return v == std::array<float, 3>{}; }
inline std::uint32_t Bits(float v) {
    std::uint32_t b = 0;
    std::memcpy(&b, &v, sizeof(b));
    return b;
}
inline float Float(std::uint32_t b) {
    float v = 0.0f;
    std::memcpy(&v, &b, sizeof(v));
    return v;
}
}  // namespace detail

inline bool Valid(const Aim& a, int players = 2) {
    if (a.state > State::Flying || a.seat >= players || !detail::Finite(a.from) || !detail::Finite(a.to)) return false;
    if (a.state == State::Flying) {
        const float span = rocket::Length(rocket::Minus(a.to,a.from));
        return span >= rocket::kLength-1.0f && span <= rocket::kLength+rocket::kLimit+1.0f;
    }
    return a.state != State::None || (a.seat == 0 && detail::Zero(a.from) && detail::Zero(a.to));
}

inline bool Valid(const Message& m) {
    if (!m.epoch || !m.sequence || !m.fromHost || m.players < 2 || m.players > 4) return false;
    if (m.act == kNoFight) {
        Message none;
        none.epoch = m.epoch;
        none.sequence = m.sequence;
        none.players = m.players;
        return m == none;
    }
    if (m.act > kLastAct || !Valid(m.aim, m.players) || m.blastSeat >= m.players || m.huntSeat >= m.players || !detail::Finite(m.blastAt)) return false;
    if (m.blast == 0 && (m.blastSeat != 0 || !detail::Zero(m.blastAt))) return false;
    return m.hunts != 0 || m.huntSeat == 0;
}

/// The wire: 15, the slot, protocol 28, 0, "RMN1", the two challenges, the arena's epoch, the sequence; the direction (1, the
/// host's: nothing else is sent), the act, the flags (1 down, 2 and 4 the aim's state, 8 its seat, 16 the last blast's seat,
/// 32 the last hunt's seat, 64 his Nightmare), the hunts, the blast's number (40-41); the aim's two points (44-55, 56-67) and where the last
/// blast landed (68-79). Every other byte is 0 (Decode encodes again and compares).
inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'N'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = 1;
    p[37] = m.act;
    p[38] = static_cast<std::uint8_t>((m.down ? 1 : 0) | (static_cast<std::uint8_t>(m.aim.state) << 1) | ((m.aim.seat & 1) << 3) |
                                      ((m.blastSeat & 1) << 4) | ((m.huntSeat & 1) << 5) | (m.nightmare ? 64 : 0));
    p[39] = m.hunts;
    p[40] = static_cast<std::uint8_t>(m.blast & 0xFFu);
    p[41] = static_cast<std::uint8_t>(m.blast >> 8);
    if (m.players > 2) {
        // The three high seat bits and roster size use the two spare bytes. Pairs retain their original encoding.
        p[42] = static_cast<std::uint8_t>((m.aim.seat >> 1) | (m.blastSeat & 2) | ((m.huntSeat & 2) << 1));
        p[43] = m.players;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        Write32(p.data() + 44 + i * 4, detail::Bits(m.aim.from[i]));
        Write32(p.data() + 56 + i * 4, detail::Bits(m.aim.to[i]));
        Write32(p.data() + 68 + i * 4, detail::Bits(m.blastAt[i]));
    }
    return true;
}

/// Decoded with this machine's binding, then encoded again as the peer would have: the envelope, the direction and every
/// unused byte must match. A message that is not the host's is refused.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    using namespace online_inventory;
    if (p[36] != 1) return false;
    Message m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = true;
    m.act = p[37];
    m.down = (p[38] & 1) != 0;
    m.aim.state = static_cast<State>((p[38] >> 1) & 3);
    m.aim.seat = static_cast<std::uint8_t>((p[38] >> 3) & 1);
    m.blastSeat = static_cast<std::uint8_t>((p[38] >> 4) & 1);
    m.huntSeat = static_cast<std::uint8_t>((p[38] >> 5) & 1);
    m.players = p[43] ? p[43] : 2;
    m.aim.seat |= static_cast<std::uint8_t>((p[42] & 1) << 1);
    m.blastSeat |= static_cast<std::uint8_t>(p[42] & 2);
    m.huntSeat |= static_cast<std::uint8_t>((p[42] & 4) >> 1);
    m.nightmare = (p[38] & 64) != 0;
    m.hunts = p[39];
    m.blast = static_cast<std::uint16_t>(p[40] | (p[41] << 8));
    for (std::size_t i = 0; i < 3; ++i) {
        m.aim.from[i] = detail::Float(Read32(p.data() + 44 + i * 4));
        m.aim.to[i] = detail::Float(Read32(p.data() + 56 + i * 4));
        m.blastAt[i] = detail::Float(Read32(p.data() + 68 + i * 4));
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The guest's side: the host's newest message of this arena (an older or a repeated one changes nothing).
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;
    Message latest{};
    bool Accept(const Message& m) {
        if (!Valid(m)) return false;
        if (m.epoch != epoch) {
            *this = {};
            epoch = m.epoch;
        } else if (m.sequence <= sequence) {
            return m.sequence == sequence && m == latest;
        }
        sequence = m.sequence;
        latest = m;
        return true;
    }
};

}  // namespace rmre5::online_nemesis
