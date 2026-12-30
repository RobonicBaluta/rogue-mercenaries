#pragma once

// Supply crates in online co-op (desk online-2, the Online: Next Moves workshop of 2026-12-10/11: o-parity "Solo's boss-arena
// extras online", S1 "both": "Both see both crates. Your crate is gold on your screen and blue on your partner's (HOST 1'S
// SUPPLY). Only its owner takes it; your partner breaking it puts it back, as in split screen.")
//
// Each PC runs its own player's crate as solo does (supply_crates.h: dry, a crate at a free chest spot a walk away, break it,
// stand still, the rounds into its own grid through the online guarded delivery) and tells the partner about it about three
// times a second: this message (protocol 23, "RMU1", bound to the session and the arena as the chest messages are,
// online_chest_codec.h). The partner's PC stands a statue of its own at that spot while the crate stands, marks it blue with
// the owner's name, and puts it back when its own player breaks it. The host's message also carries what only the host's run
// knows (it keeps both seats' perks and the stops; the guest's PC has no copy of them): a boss or champion fight, the guest's
// Supply Line, the Quartermaster's Bet, the guest's take length (Scavenger), and each seat's curses for the curse card (the
// Curse HUD Notification workshop, 2026-12-20: the guest's own, and online "your partner's curse under yours"; curse_wire.h),
// and what the guest's shots cost it under Frailty (the Frailty Rework workshop; curse_toll.h: the host settles its hits).
// No engine, no transport.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "curse_wire.h"
#include "online_inventory_codec.h"

namespace rmre5::online_supply {

inline constexpr std::uint16_t kProtocol = 23;
inline constexpr std::size_t kPacketSize = 64;
// Nine legal stacks can exceed 65535 even before combining the players' bags.
inline constexpr int kMaxBagRounds = static_cast<int>(online_inventory::kCells) * online_inventory::kMaxCount;
static_assert(kMaxBagRounds <= 0xFFFFFF);
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

enum class State : std::uint8_t { None, Standing, Taking };

/// One player's crate as its owner's PC has it.
struct Crate {
    State state = State::None;
    std::uint8_t spot = 0;         // its chest spot: the arena map's chests (maps.json), by index
    std::uint8_t progress = 0;     // a take's share, 0..100 (Taking only)
    std::array<float, 3> at{};     // the spot (the receiving PC checks it against its own map)
    bool operator==(const Crate&) const = default;
};

struct Message {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = false;
    Crate crate;
    // The host's only (the guest's message has none of them):
    bool fightArena = false;            // a boss or a champion fight: crates for both
    bool guestSupplyLine = false;       // the guest's seat has Supply Line: crates for it in every arena
    bool noAmmoDrops = false;           // the Quartermaster's Bet keeps ammo out of this arena: no crates for either
    std::uint8_t guestTakePercent = 0;  // the guest's take, percent of take_seconds (Scavenger: 50); 1..255
    std::array<std::uint32_t, 2> curses{};  // each seat's curses (cursecard::Pack of a Wire; seat 0 the host's, 1 the guest's)
    std::uint16_t guestToll = 0;            // the health the guest's guns cost it this arena so far (cursetoll::ToWire)
    // The guest's only (2026-12-22, card E): its player's rounds kept under the Quartermaster's Bet (round_bet.h Rounds), which
    // the host's run pays with its own; -1 not counted.
    std::int32_t rounds = -1;
    // ... and the Signal Flare's crate broken open on its PC this arena (online_flare.h): taken for both by the host's run.
    bool flareCrate = false;
    // Host to a group guest. Each other guest in seat order, using SiteCode below.
    std::array<std::uint8_t, 2> others{};
    bool operator==(const Message&) const = default;
};

inline constexpr std::size_t kMaxSpots = 64;

// A broken crate has no visible statue during its take, but its owner still needs the site if interrupted.
// Codes 1..64 stand, 65..128 are being taken. Zero releases the site.
inline std::uint8_t SiteCode(const Crate& crate, bool onMap) {
    if (!onMap || crate.state == State::None || crate.spot >= kMaxSpots) return 0;
    return static_cast<std::uint8_t>(crate.spot + 1 + (crate.state == State::Taking ? kMaxSpots : 0));
}
inline int SiteIndex(std::uint8_t code) {
    if (!code || code > 2 * kMaxSpots) return -1;
    return static_cast<int>((code - 1) % kMaxSpots);
}
inline bool StandingSite(std::uint8_t code) { return code && code <= kMaxSpots; }

inline bool Valid(const Crate& c) {
    if (c.state > State::Taking || c.progress > 100 || c.spot >= kMaxSpots) return false;
    if (c.state == State::None) return c.spot == 0 && c.progress == 0 && c.at == std::array<float, 3>{};
    if (c.state == State::Standing && c.progress != 0) return false;
    return std::all_of(c.at.begin(), c.at.end(), [](float v) { return std::isfinite(v) && std::fabs(v) < 1.0e7f; });
}
inline bool Valid(const Message& m) {
    if (!m.epoch || !m.sequence || !Valid(m.crate)) return false;
    for (const auto spot : m.others) if (spot && (!m.fromHost || SiteIndex(spot) < 0)) return false;
    if (m.fromHost) {
        return m.rounds == -1 && !m.flareCrate && m.guestTakePercent != 0 && std::all_of(m.curses.begin(), m.curses.end(), [](std::uint32_t c) {
                   return c < (1u << 31) && cursecard::Valid(cursecard::Unpack(c));
               });
    }
    return !m.fightArena && !m.guestSupplyLine && !m.noAmmoDrops && m.guestTakePercent == 0 && m.curses == std::array<std::uint32_t, 2>{} &&
           m.guestToll == 0 && m.rounds >= -1 && m.rounds <= kMaxBagRounds;
}

namespace detail {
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

/// The wire: 15, the slot, protocol 23, 0, "RMU1", the two challenges, the arena's epoch, the sequence; the direction (1 the
/// host's, 2 the guest's), the crate's state, spot and progress, its position; the host's flags (1 a fight, 2 the guest's Supply
/// Line, 4 the Bet), the guest's take percent, each seat's curses in four bytes (54-57 the host's, 58-61 the guest's), and
/// what the guest's guns cost it in two (62-63). The guest's message: its flags (1 its rounds counted, 2 the Signal Flare's
/// crate broken open there) and its rounds kept in 62-63 plus the high byte in 61 (unused on the guest until 65536).
/// Every other byte is 0 (Decode encodes again and compares).
inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'U'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.fromHost ? 1 : 2;
    p[37] = static_cast<std::uint8_t>(m.crate.state);
    p[38] = m.crate.spot;
    p[39] = m.crate.progress;
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 40 + i * 4, detail::Bits(m.crate.at[i]));
    if (!m.fromHost) {
        if (m.rounds >= 0) {
            p[52] = 1;
            p[61] = static_cast<std::uint8_t>(m.rounds >> 16);
            p[62] = static_cast<std::uint8_t>(m.rounds & 0xFF);
            p[63] = static_cast<std::uint8_t>((m.rounds >> 8) & 0xFF);
        }
        if (m.flareCrate) p[52] = static_cast<std::uint8_t>(p[52] | 2);
        return true;
    }
    p[52] = static_cast<std::uint8_t>((m.fightArena ? 1 : 0) | (m.guestSupplyLine ? 2 : 0) | (m.noAmmoDrops ? 4 : 0));
    // Preserve the native 64-byte envelope. Only a host can set bit 3. In that case the
    // direction, crate state and spot keep their low 2, 2 and 6 bits, leaving 14 for the relay.
    // Flags 4 and 5 store the remaining high bit of each site code.
    if (m.others[0] || m.others[1]) {
        p[52] |= static_cast<std::uint8_t>(8 | ((m.others[0] & 128) >> 3) | ((m.others[1] & 128) >> 2));
        p[36] |= static_cast<std::uint8_t>((m.others[0] & 63) << 2);
        p[37] |= static_cast<std::uint8_t>((m.others[1] & 63) << 2);
        p[38] |= static_cast<std::uint8_t>((m.others[0] & 64) | ((m.others[1] & 64) << 1));
    }
    p[53] = m.guestTakePercent;
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t i = 0; i < 4; ++i) p[54 + s * 4 + i] = static_cast<std::uint8_t>((m.curses[s] >> (8 * i)) & 0xFFu);
    }
    p[62] = static_cast<std::uint8_t>(m.guestToll & 0xFFu);
    p[63] = static_cast<std::uint8_t>(m.guestToll >> 8);
    return true;
}

/// Decoded with this machine's binding, then encoded again as the peer would have: the envelope, the direction and every
/// unused byte must match.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    using namespace online_inventory;
    const bool relay = (p[52] & 8) != 0;
    const auto direction = relay ? (p[36] & 3) : p[36];
    if (direction != 1 && (relay || direction != 2)) return false;
    Message m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = direction == 1;
    m.crate.state = static_cast<State>(relay ? p[37] & 3 : p[37]);
    m.crate.spot = static_cast<std::uint8_t>(relay ? p[38] & 63 : p[38]);
    if (relay) {
        m.others[0] = static_cast<std::uint8_t>((p[36] >> 2) | (p[38] & 64) | ((p[52] & 16) << 3));
        m.others[1] = static_cast<std::uint8_t>((p[37] >> 2) | ((p[38] >> 1) & 64) | ((p[52] & 32) << 2));
    }
    m.crate.progress = p[39];
    for (std::size_t i = 0; i < 3; ++i) m.crate.at[i] = detail::Float(Read32(p.data() + 40 + i * 4));
    if (!m.fromHost) {  // the guest's: its rounds kept, if counted (every other byte 0, as Encode checks)
        m.rounds = (p[52] & 1) != 0 ? static_cast<std::int32_t>(p[62] | (p[63] << 8) | (p[61] << 16)) : -1;
        m.flareCrate = (p[52] & 2) != 0;
    } else {
        m.fightArena = (p[52] & 1) != 0;
        m.guestSupplyLine = (p[52] & 2) != 0;
        m.noAmmoDrops = (p[52] & 4) != 0;
        m.guestTakePercent = p[53];
        for (std::size_t s = 0; s < 2; ++s) {
            m.curses[s] = static_cast<std::uint32_t>(p[54 + s * 4]) | (static_cast<std::uint32_t>(p[55 + s * 4]) << 8) |
                          (static_cast<std::uint32_t>(p[56 + s * 4]) << 16) | (static_cast<std::uint32_t>(p[57 + s * 4]) << 24);
        }
        m.guestToll = static_cast<std::uint16_t>(p[62] | (p[63] << 8));
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the peer's newest message of this arena (an older or a repeated one changes nothing).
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

// ---- the rules ----------------------------------------------------------------------------------------------------------
/// Where crates drop online: as solo (supply::CratesHere), a fight arena for everyone (online's boss arenas: a real boss or a
/// champion fight, as the host's run has it) and every arena for a player with Supply Line; none while the Quartermaster's
/// Bet keeps ammo out ("nothing drops ammo: not kills, not crates").
inline bool CratesOnline(bool enabled, bool fightArena, bool supplyLine, bool noAmmoDrops) {
    return enabled && !noAmmoDrops && (fightArena || supplyLine);
}

/// A take multiplier (SkinBuild::supply_take_mult) on the wire, and back: percent, 1..255.
inline std::uint8_t TakePercent(double mult) {
    if (!std::isfinite(mult)) return 100;
    return static_cast<std::uint8_t>(std::clamp(std::lround(mult * 100.0), 1L, 255L));
}
inline double TakeMult(std::uint8_t percent) { return percent ? percent / 100.0 : 1.0; }

// Site codes by run seat. The owner's own spot travels in Crate.
using GroupSpots = std::array<std::uint8_t, 4>;
inline std::array<std::uint8_t, 2> Relay(const GroupSpots& spots, int recipient) {
    std::array<std::uint8_t, 2> other{};
    if (recipient < 1 || recipient > 3) return other;
    int at = 0;
    for (int s = 1; s <= 3; ++s) if (s != recipient) other[at++] = spots[s];
    return other;
}
inline GroupSpots ForGuest(const std::array<std::uint8_t, 2>& other, int mine) {
    GroupSpots spots{};
    if (mine < 1 || mine > 3) return spots;
    int at = 0;
    for (int s = 1; s <= 3; ++s) if (s != mine) spots[s] = other[at++];
    return spots;
}
inline bool EarlierClaim(const GroupSpots& spots, int mine, int spot) {
    for (int s = 0; s < mine && s < 4; ++s) if (SiteIndex(spots[s]) == spot) return true;
    return false;
}
/// The partner's crate, shown on this PC: a statue of this PC's own while it stands (a take under way: the owner broke it).
/// `onMap`: its spot is the arena map's chest spot `spot` here too (a PC with another map file shows nothing).
inline bool ShowPartnerCrate(const Crate& c, bool onMap) { return c.state == State::Standing && onMap; }

/// The partner's crate is at the spot of this PC's own: the guest's moves (the host's stays), so the two never share a statue.
inline bool MustMove(const Crate& mine, const Crate& partner, bool localIsHost) {
    return !localIsHost && mine.state != State::None && partner.state != State::None && mine.spot == partner.spot;
}

/// A message spot's position matches this PC's map spot (within 4 units, as the chest sites are checked).
inline bool SameSpot(const std::array<float, 3>& a, const std::array<double, 3>& b) {
    for (std::size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(a[i]) || std::fabs(static_cast<double>(a[i]) - b[i]) > 4.0) return false;
    }
    return true;
}

}  // namespace rmre5::online_supply
