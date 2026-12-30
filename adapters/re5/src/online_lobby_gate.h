#pragma once

// A joiner without the mod (2026-12-10, from the 9 Dec tester logs, decided on the Online: The Next Level workshop without
// asking): a player with no Rogue Mercenaries found SUPER HOT's public lobby through RE5's own search, took its one seat (a
// Rogue guest's Browse join failed at that moment, dialog=32), was ready, and the host's READY started the match with them;
// with no Rogue handshake the match ended ten seconds later ("diagnostic status 6"). Rogue's handshake ran only in a match.
//
// Now each machine says hello in the Rogue lobby itself: once a second a short custom message of the mod's kind 15 (the
// native parser logs and ignores a kind it does not know, research/online-coop.md "Custom messages"), with its mod version.
// The host's start waits for its partner's hello; a partner that has said none within kGraceSeconds of joining is refused:
// the host's screen says so and RE5's start is never pressed for them. No address of the game's to remove a member is
// known (NetworkSessionManagerSteam::putCustomMessageTerminateSession, 0x00411BE0, has never been read for its arguments or
// what the receiver does), so the member stays in RE5's lobby until they leave; the lobby stays the host's, open for a Rogue
// partner once the seat is free. No game memory here.
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

#include "online_handshake_codec.h"

namespace rmre5::online_lobby_gate {

// ---- The hello on the wire: kind 15, the sender's member slot, protocol 21, "RML1", the mod version (32 bytes) ----------
inline constexpr std::uint16_t kProtocol = 21;
inline constexpr std::size_t kPacketSize = 40;
using Packet = std::array<std::uint8_t, kPacketSize>;

struct Hello {
    std::uint8_t slot = 0xFF;
    std::string modVersion;
};

inline bool Encode(const Hello& hello, Packet& packet) {
    if (hello.slot >= 16 || !netprobe::wire::ValidVersion(hello.modVersion)) return false;
    packet.fill(0);
    packet[0] = 15;
    packet[1] = hello.slot;
    packet[2] = static_cast<std::uint8_t>(kProtocol & 0xFF);
    packet[3] = static_cast<std::uint8_t>(kProtocol >> 8);
    packet[4] = 'R'; packet[5] = 'M'; packet[6] = 'L'; packet[7] = '1';
    std::memcpy(packet.data() + 8, hello.modVersion.data(), hello.modVersion.size());
    return true;
}

inline bool Decode(const std::uint8_t* bytes, std::size_t size, Hello& hello) {
    if (!bytes || size != kPacketSize || bytes[0] != 15 || bytes[1] >= 16 || bytes[2] != (kProtocol & 0xFF) ||
        bytes[3] != (kProtocol >> 8) || bytes[4] != 'R' || bytes[5] != 'M' || bytes[6] != 'L' || bytes[7] != '1') return false;
    Hello result;
    result.slot = bytes[1];
    result.modVersion = netprobe::wire::FixedString(bytes + 8, netprobe::wire::kVersionBytes);
    if (!netprobe::wire::ValidVersion(result.modVersion)) return false;
    hello = std::move(result);
    return true;
}

// ---- The host's check of its partner ------------------------------------------------------------------------------------
// A Rogue guest says hello within a second of its lobby; a few more for a slow link before the host refuses (the 9 Dec
// stranger had been in the lobby 11 s, and ready, when the host's READY started the match).
inline constexpr double kGraceSeconds = 6.0;
// A hello heard this long before RE5's lobby showed the partner still counts (the guest's lobby may be up a frame earlier).
inline constexpr double kHelloBeforeJoin = 1.0;

// Only current guests count, and a previous occupant's hello expires before a
// five-second countdown can complete. One chatty peer cannot vouch for the others.
template<class History>
bool AllGuestsHeard(const online_roster::Group& group, const History& heard, std::uint32_t now, const std::string& version) {
    if (!group.Host() || group.players < 2 || group.players > 4) return false;
    for (int i = 1; i < group.players; ++i) {
        const auto m = group.members[i];
        if (m >= heard.size() || !heard[m].at || now - heard[m].at > 4000 || heard[m].modVersion != version) return false;
    }
    return true;
}

enum class Verdict { NoPartner, Checking, Rogue, Refused };

inline const char* Name(Verdict v) {
    switch (v) {
        case Verdict::NoPartner: return "no partner";
        case Verdict::Checking: return "checking";
        case Verdict::Rogue: return "Rogue";
        case Verdict::Refused: return "refused";
    }
    return "?";
}

// Fed each tick while the host's Rogue lobby is up: whether RE5's lobby shows a partner (autopilot::RogueLobbyPartnerState,
// -1 for an empty seat: until 2026-12-20 RE5's 0, nobody, was read as a partner and every empty lobby was "refused") and when
// the partner's last hello was heard (seconds on the same clock; negative: none yet). A partner who leaves starts over; a
// late hello turns a refusal back (the refusal only holds the start, so nothing is lost).
struct Gate {
    double partnerSince = -1.0;

    Verdict Step(bool partnerHere, double lastHelloAt, double now) {
        if (!partnerHere) {
            partnerSince = -1.0;
            return Verdict::NoPartner;
        }
        if (partnerSince < 0.0) partnerSince = now;
        if (lastHelloAt >= 0.0 && lastHelloAt >= partnerSince - kHelloBeforeJoin) return Verdict::Rogue;
        return now - partnerSince >= kGraceSeconds ? Verdict::Refused : Verdict::Checking;
    }
};

// The host's start waits while its partner is not known to have the mod.
inline bool HoldsStart(Verdict v) { return v == Verdict::Checking || v == Verdict::Refused; }

}  // namespace rmre5::online_lobby_gate
