#pragma once

// Bounded, fixed-width diagnostic compatibility packet. No game pointers or platform
// dependencies here, so malformed input and both sides of the exchange can be tested.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

#include "online_identity.h"
#include "online_match_roster.h"

namespace rmre5::netprobe::wire {

constexpr std::size_t kVersionBytes = 32;
constexpr std::size_t kDigestBytes = 64;
constexpr std::size_t kPacketSize = 152;
using Packet = std::array<std::uint8_t, kPacketSize>;

struct Hello {
    std::uint8_t slot = 0xFF;
    std::uint64_t nonce = 0;
    std::uint64_t echo = 0;
    online::Identity identity;
};

// Once a peer challenge is bound, replacing either its slot or challenge invalidates
// the exchange. A retransmitted older hello may lack an echo; it must not undo an
// already acknowledged challenge from the same peer.
inline bool ChangedPeer(std::uint8_t priorSlot, std::uint64_t priorNonce, const Hello& hello) {
    return priorNonce != 0 && (priorSlot != hello.slot || priorNonce != hello.nonce);
}
inline bool Acknowledged(bool previouslyCompatible, std::uint64_t localNonce, std::uint64_t echoedNonce) {
    return localNonce != 0 && (previouslyCompatible || echoedNonce == localNonce);
}

inline bool ValidVersion(const std::string& s) {
    return !s.empty() && s.size() < kVersionBytes &&
           std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= 0x21 && c <= 0x7E; });
}

inline bool ValidDigest(const std::string& s) {
    return s.size() == kDigestBytes && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
    });
}

inline bool ValidIdentity(const online::Identity& i) {
    return i.valid() && ValidVersion(i.modVersion) && ValidVersion(i.adapterVersion) && ValidDigest(i.configSha256);
}

// Encode version bytes so Steam's text comparison also distinguishes case and separators.
inline std::string LobbyCompatibilityTag(const online::Identity& identity) {
    if (!ValidIdentity(identity)) return {};
    std::string tag;
    constexpr char hex[] = "0123456789ABCDEF";
    for (const std::string* version : {&identity.modVersion, &identity.adapterVersion}) {
        for (const unsigned char c : *version) {
            tag.push_back(hex[c >> 4]);
            tag.push_back(hex[c & 15]);
        }
        tag.push_back('-');
    }
    return tag + identity.configSha256;
}

inline std::uint64_t Read64(const std::uint8_t* bytes) {
    std::uint64_t result = 0;
    for (int i = 0; i < 8; ++i) result |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
    return result;
}

inline void Write64(std::uint8_t* bytes, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

inline std::string FixedString(const std::uint8_t* bytes, std::size_t size) {
    const auto* end = std::find(bytes, bytes + size, std::uint8_t{0});
    if (end == bytes + size || std::any_of(end, bytes + size, [](std::uint8_t b) { return b != 0; })) return {};
    return std::string(reinterpret_cast<const char*>(bytes), reinterpret_cast<const char*>(end));
}

inline bool Encode(const Hello& hello, Packet& packet) {
    if (hello.slot >= 16 || hello.nonce == 0 || !ValidIdentity(hello.identity)) return false;
    packet.fill(0);
    packet[0] = 15; packet[1] = hello.slot; packet[2] = 3;
    packet[4] = 'R'; packet[5] = 'M'; packet[6] = 'H'; packet[7] = '2';
    Write64(packet.data() + 8, hello.nonce);
    Write64(packet.data() + 16, hello.echo);
    std::memcpy(packet.data() + 24, hello.identity.modVersion.data(), hello.identity.modVersion.size());
    std::memcpy(packet.data() + 56, hello.identity.adapterVersion.data(), hello.identity.adapterVersion.size());
    std::memcpy(packet.data() + 88, hello.identity.configSha256.data(), kDigestBytes);
    return true;
}

inline bool Decode(const std::uint8_t* bytes, std::size_t size, Hello& hello) {
    if (!bytes || size != kPacketSize || bytes[0] != 15 || bytes[1] >= 16 || bytes[2] != 3 || bytes[3] != 0 ||
        bytes[4] != 'R' || bytes[5] != 'M' || bytes[6] != 'H' || bytes[7] != '2') return false;
    Hello result;
    result.slot = bytes[1];
    result.nonce = Read64(bytes + 8);
    result.echo = Read64(bytes + 16);
    result.identity.modVersion = FixedString(bytes + 24, kVersionBytes);
    result.identity.adapterVersion = FixedString(bytes + 56, kVersionBytes);
    result.identity.configSha256 = std::string(reinterpret_cast<const char*>(bytes + 88), kDigestBytes);
    if (!result.nonce || !ValidIdentity(result.identity)) return false;
    hello = std::move(result);
    return true;
}

// Pairs retain the 152-byte RMH2 packet. A group never accepts a pair challenge, even during a join.
using GroupPacket = std::array<std::uint8_t, kPacketSize + online_roster::kMaxPlayers>;
inline bool EncodeGroup(const online_roster::Group& group, const Hello& hello, GroupPacket& packet) {
    const auto roster = online_roster::DescribeSeats(group);
    Packet base{};
    if (!roster || hello.slot != group.members[group.localRunSeat] || !Encode(hello, base)) return false;
    std::copy(base.begin(), base.end(), packet.begin());
    packet[7] = '3';
    std::copy(roster->begin(), roster->end(), packet.begin() + kPacketSize);
    return true;
}

inline bool DecodePeer(const online_roster::Group& group, int peer, const std::uint8_t* bytes, std::size_t size, Hello& hello) {
    if (group.Pair())
        return peer == 0 && bytes && size == kPacketSize && online_roster::PeerFor(group, bytes[1]) == peer &&
               Decode(bytes, size, hello);
    const auto roster = online_roster::DescribeSeats(group);
    if (!roster || !bytes || size != GroupPacket{}.size() || bytes[7] != '3' ||
        peer < 0 || peer >= group.Peers() || online_roster::PeerFor(group, bytes[1]) != peer ||
        !std::equal(roster->begin(), roster->end(), bytes + kPacketSize)) return false;
    Packet base{};
    std::copy_n(bytes, kPacketSize, base.begin());
    base[7] = '2';
    return Decode(base.data(), base.size(), hello);
}

}  // namespace rmre5::netprobe::wire
