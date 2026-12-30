#pragma once

// Session-bound, minimal per-player run selection. This never transports a
// profile, Steam identity, credits, statistics or unrelated progress. Catalogs
// are the identical content's relevant paid perk/weapon IDs, sorted by bytes;
// each peer supplies the same digest of those catalogs after the content hash
// handshake. This codec validates shape, not content, unlock ownership, actual
// player costume or cryptographic peer authenticity. The caller must validate
// all of those against local content and the live network player before use.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "online_inventory_codec.h"

namespace rmre5::online_selection {

using online_inventory::Binding;
using online_inventory::Decision;
constexpr std::size_t kIdSize = 64;
constexpr std::size_t kPerkSlots = 3; // style, supply, support
constexpr std::size_t kCatalogMax = 256;
constexpr std::size_t kBitsBytes = kCatalogMax / 8;
constexpr std::size_t kDigestBytes = 32;
constexpr std::size_t kHeaderSize = 48;
constexpr std::size_t kPacketSize = kHeaderSize + (2 + kPerkSlots) * kIdSize + kDigestBytes + 2 * kBitsBytes;
// Fixed v1 bit order matches rm::cap::kAll: outgoing_damage, incoming_damage,
// kill_events, heal, melee_detect, weapon_id, enemy_hp, inventory, director.
// A different order or more capabilities requires a new wire version.
constexpr std::uint16_t kKnownCapabilityBits = 0x01FF;
using Packet = std::array<std::uint8_t, kPacketSize>;
using Bits = std::array<std::uint8_t, kBitsBytes>;
using Digest = std::array<std::uint8_t, kDigestBytes>;

struct Selection {
    std::string character;
    std::string skin;
    std::array<std::string, kPerkSlots> equipped{};
    std::uint16_t perkCount = 0;
    std::uint16_t weaponCount = 0;
    std::uint16_t capabilities = 0;
    Digest catalogDigest{};
    Bits unlockedPerks{};
    Bits unlockedWeapons{};
    // Ascension's kept curse of this player (AscensionRecord::kept_curse's first): 1 + its index in the stops' curses (the
    // shipped stops.json, the same file on both PCs: the content hash says so), 0 none. Header byte 44 (2026-12-28, "Online:
    // the next batch"); bytes 45-46 stay zero.
    std::uint8_t keptCurse = 0;
    // Group continuations only. One plus the seat in this PC's own checkpoint. Pairs keep the old packet.
    std::uint8_t savedOwner = 0;
    bool operator==(const Selection&) const = default;
};

inline bool ValidId(const std::string& id, bool required) {
    return (!required || !id.empty()) && id.size() < kIdSize &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
           });
}
inline bool ValidBits(const Bits& bits, std::uint16_t count) {
    if (count > kCatalogMax) return false;
    for (std::size_t i = count; i < kCatalogMax; ++i)
        if (bits[i / 8] & (1u << (i % 8))) return false;
    return true;
}
inline bool Valid(const Selection& s) {
    if (s.savedOwner > 4 || !ValidId(s.character, true) || !ValidId(s.skin, true) ||
        !std::any_of(s.catalogDigest.begin(), s.catalogDigest.end(), [](std::uint8_t x) { return x != 0; }) ||
        (s.capabilities & ~kKnownCapabilityBits) != 0 ||
        !ValidBits(s.unlockedPerks, s.perkCount) || !ValidBits(s.unlockedWeapons, s.weaponCount)) return false;
    for (std::size_t i = 0; i < kPerkSlots; ++i) {
        if (!ValidId(s.equipped[i], false)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (!s.equipped[i].empty() && s.equipped[i] == s.equipped[j]) return false;
    }
    return true;
}
inline bool Empty(const Selection& s) {
    return s.character.empty() && s.skin.empty() &&
           std::all_of(s.equipped.begin(), s.equipped.end(), [](const std::string& id) { return id.empty(); }) &&
           !s.perkCount && !s.weaponCount && !s.capabilities && !s.keptCurse && !s.savedOwner &&
           std::all_of(s.catalogDigest.begin(), s.catalogDigest.end(), [](std::uint8_t v) { return v == 0; }) &&
           std::all_of(s.unlockedPerks.begin(), s.unlockedPerks.end(), [](std::uint8_t v) { return v == 0; }) &&
           std::all_of(s.unlockedWeapons.begin(), s.unlockedWeapons.end(), [](std::uint8_t v) { return v == 0; });
}

// Caller hashes the canonical sorted catalogs as specified by its protocol and
// compares the exact digest and counts before looking up any transmitted bit.
inline bool MatchesCatalog(const Selection& s, const Digest& digest, std::size_t perks, std::size_t weapons) {
    return Valid(s) && perks <= kCatalogMax && weapons <= kCatalogMax && s.catalogDigest == digest &&
           s.perkCount == perks && s.weaponCount == weapons;
}
inline bool ValidCatalog(const std::vector<std::string>& catalog) {
    if (catalog.size() > kCatalogMax || !std::is_sorted(catalog.begin(), catalog.end()) ||
        std::adjacent_find(catalog.begin(), catalog.end()) != catalog.end() ||
        !std::all_of(catalog.begin(), catalog.end(), [](const std::string& id) { return ValidId(id, true); })) return false;
    return true;
}
// SHA-256 of these exact bytes is the digest shared on the wire. Counts and ID
// byte lengths are little-endian uint16; IDs are lowercase ASCII without NUL.
inline bool CatalogBytes(const std::vector<std::string>& perks, const std::vector<std::string>& weapons,
                         std::vector<std::uint8_t>& out, const std::vector<std::string>& packs = {}) {
    if (!ValidCatalog(perks) || !ValidCatalog(weapons) || !ValidCatalog(packs) ||
        weapons.size() + packs.size() > kCatalogMax) return false;
    std::vector<std::uint8_t> bytes{'R', 'M', 'S', '-', 'C', 'A', 'T', 'A', 'L', 'O', 'G', '-', '1', 0};
    auto append16 = [&](std::size_t value) { bytes.push_back(static_cast<std::uint8_t>(value)); bytes.push_back(static_cast<std::uint8_t>(value >> 8)); };
    auto appendCatalog = [&](const std::vector<std::string>& catalog) {
        append16(catalog.size());
        for (const auto& id : catalog) { append16(id.size()); bytes.insert(bytes.end(), id.begin(), id.end()); }
    };
    appendCatalog(perks);
    appendCatalog(weapons);
    // Groups bind the extra weapon bits to the exact sorted list of pack uniques. Pairs keep their original digest.
    if (!packs.empty()) appendCatalog(packs);
    out = std::move(bytes);
    return true;
}
inline bool BuildBits(const std::vector<std::string>& catalog, const std::vector<std::string>& unlocked, Bits& out) {
    if (!ValidCatalog(catalog)) return false;
    Bits result{};
    for (std::size_t i = 0; i < catalog.size(); ++i)
        if (std::find(unlocked.begin(), unlocked.end(), catalog[i]) != unlocked.end()) result[i / 8] |= std::uint8_t(1u << (i % 8));
    out = result;
    return true;
}
inline bool Unlocked(const Bits& bits, std::size_t count, std::size_t index) {
    return count <= kCatalogMax && index < count && (bits[index / 8] & (1u << (index % 8))) != 0;
}

// Only the suffix of the weapon bitset records installed packs. It cannot grant an ordinary weapon unlock.
template <class Ids>
inline bool PutPacks(Selection& s, const std::vector<std::string>& packs, const Ids& installed) {
    if (!ValidCatalog(packs) || s.weaponCount + packs.size() > kCatalogMax ||
        !ValidBits(s.unlockedWeapons, s.weaponCount)) return false;
    for (const auto& id : packs) {
        const auto i = s.weaponCount++;
        if (installed.count(id)) s.unlockedWeapons[i / 8] |= static_cast<std::uint8_t>(1u << (i % 8));
    }
    return true;
}

template <class Ids>
inline bool ReadPacks(const Selection& s, const std::vector<std::string>& packs, Ids& installed) {
    if (s.weaponCount < packs.size() || !ValidBits(s.unlockedWeapons, s.weaponCount)) return false;
    installed.clear();
    const auto offset = s.weaponCount - packs.size();
    for (std::size_t i = 0; i < packs.size(); ++i)
        if (Unlocked(s.unlockedWeapons, s.weaponCount, offset + i)) installed.insert(packs[i]);
    return true;
}

enum class Type : std::uint8_t { Selection = 1, Accepted = 2, Rejected = 3 };
struct Message {
    std::uint8_t senderSlot = 0xFF;
    std::uint8_t ownerSlot = 0xFF;
    Type type = Type::Selection;
    std::uint64_t senderChallenge = 0;
    std::uint64_t recipientChallenge = 0;
    std::uint64_t epoch = 0;
    std::uint32_t revision = 1; // exactly one locked selection per arena
    Selection selection{};
};
inline bool Valid(const Message& m) {
    if (m.senderSlot >= 16 || m.ownerSlot >= 16 || !m.senderChallenge || !m.recipientChallenge || !m.epoch || m.revision != 1) return false;
    if (m.type == Type::Selection) return m.senderSlot == m.ownerSlot && Valid(m.selection);
    return (m.type == Type::Accepted || m.type == Type::Rejected) && m.senderSlot != m.ownerSlot && Empty(m.selection);
}
inline bool Encode(const Message& m, Packet& packet) {
    if (!Valid(m)) return false;
    packet.fill(0);
    packet[0] = 15; packet[1] = m.senderSlot; packet[2] = 7;
    packet[4] = 'R'; packet[5] = 'M'; packet[6] = 'S'; packet[7] = '1';
    online_inventory::Write64(packet.data() + 8, m.senderChallenge);
    online_inventory::Write64(packet.data() + 16, m.recipientChallenge);
    online_inventory::Write64(packet.data() + 24, m.epoch);
    online_inventory::Write32(packet.data() + 32, m.revision);
    packet[36] = static_cast<std::uint8_t>(m.type); packet[37] = m.ownerSlot;
    online_inventory::Write16(packet.data() + 38, m.selection.perkCount);
    online_inventory::Write16(packet.data() + 40, m.selection.weaponCount);
    online_inventory::Write16(packet.data() + 42, m.selection.capabilities);
    packet[44] = m.selection.keptCurse;
    packet[47] = m.selection.savedOwner;
    auto writeId = [&](std::size_t at, const std::string& id) {
        std::copy(id.begin(), id.end(), packet.begin() + static_cast<std::ptrdiff_t>(at));
    };
    writeId(48, m.selection.character); writeId(112, m.selection.skin);
    for (std::size_t i = 0; i < kPerkSlots; ++i) writeId(176 + i * kIdSize, m.selection.equipped[i]);
    std::copy(m.selection.catalogDigest.begin(), m.selection.catalogDigest.end(), packet.begin() + 368);
    std::copy(m.selection.unlockedPerks.begin(), m.selection.unlockedPerks.end(), packet.begin() + 400);
    std::copy(m.selection.unlockedWeapons.begin(), m.selection.unlockedWeapons.end(), packet.begin() + 432);
    return true;
}
inline bool ReadId(const std::uint8_t* p, std::string& id) {
    const auto* end = std::find(p, p + kIdSize, std::uint8_t{0});
    if (end == p + kIdSize || std::any_of(end, p + kIdSize, [](std::uint8_t c) { return c != 0; })) return false;
    id.assign(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(end));
    return true;
}
inline bool Decode(const std::uint8_t* p, std::size_t size, Message& out) {
    if (!p || size != kPacketSize || p[0] != 15 || p[2] != 7 || p[3] ||
        p[4] != 'R' || p[5] != 'M' || p[6] != 'S' || p[7] != '1') return false;
    for (std::size_t i = 45; i < 47; ++i) if (p[i]) return false;
    Message m;
    m.senderSlot = p[1]; m.senderChallenge = online_inventory::Read64(p + 8);
    m.recipientChallenge = online_inventory::Read64(p + 16); m.epoch = online_inventory::Read64(p + 24);
    m.revision = online_inventory::Read32(p + 32); m.type = static_cast<Type>(p[36]); m.ownerSlot = p[37];
    m.selection.perkCount = online_inventory::Read16(p + 38); m.selection.weaponCount = online_inventory::Read16(p + 40);
    m.selection.capabilities = online_inventory::Read16(p + 42);
    m.selection.keptCurse = p[44];
    m.selection.savedOwner = p[47];
    if (!ReadId(p + 48, m.selection.character) || !ReadId(p + 112, m.selection.skin)) return false;
    for (std::size_t i = 0; i < kPerkSlots; ++i) if (!ReadId(p + 176 + i * kIdSize, m.selection.equipped[i])) return false;
    std::copy(p + 368, p + 400, m.selection.catalogDigest.begin());
    std::copy(p + 400, p + 432, m.selection.unlockedPerks.begin());
    std::copy(p + 432, p + 464, m.selection.unlockedWeapons.begin());
    if (!Valid(m)) return false;
    out = std::move(m);
    return true;
}
inline bool FromPeer(const Binding& b, const Message& m) {
    return online_inventory::Valid(b) && Valid(m) && m.senderSlot == b.peerSlot && m.epoch == b.epoch &&
           m.senderChallenge == b.peerChallenge && m.recipientChallenge == b.localChallenge &&
           (m.type == Type::Selection ? m.ownerSlot == b.peerSlot : m.ownerSlot == b.localSlot);
}

class Sender {
public:
    explicit Sender(Binding b) : binding_(b) {}
    bool Begin(const Selection& selection) {
        if (!online_inventory::Valid(binding_) || begun_) return false;
        Message m{binding_.localSlot, binding_.localSlot, Type::Selection, binding_.localChallenge,
                  binding_.peerChallenge, binding_.epoch, 1, selection};
        if (!Valid(m)) return false;
        message_ = std::move(m); begun_ = pending_ = true; return true;
    }
    const Message* Pending() const { return pending_ ? &message_ : nullptr; }
    bool OnAck(const Message& m) {
        if (!pending_ || !FromPeer(binding_, m) || (m.type != Type::Accepted && m.type != Type::Rejected)) return false;
        pending_ = false; accepted_ = m.type == Type::Accepted; rejected_ = !accepted_; return true;
    }
    bool Accepted() const { return accepted_; }
    bool Rejected() const { return rejected_; }
private:
    Binding binding_;
    Message message_{};
    bool begun_ = false, pending_ = false, accepted_ = false, rejected_ = false;
};

// Inspect is side-effect-free. Validate the real player, catalog, unlocks and
// perk categories before Commit; duplicates receive the same ACK without reuse.
class Receiver {
public:
    explicit Receiver(Binding b) : binding_(b) {}
    Decision Inspect(const Message& m) const {
        if (!FromPeer(binding_, m) || m.type != Type::Selection) return Decision::Reject;
        if (!resolved_) return Decision::New;
        if (!(m.selection == last_)) return Decision::Reject;
        return accepted_ ? Decision::Duplicate : Decision::Refused;
    }
    bool Commit(const Message& m, bool accepted) {
        if (Inspect(m) != Decision::New) return false;
        last_ = m.selection; resolved_ = true; accepted_ = accepted; return true;
    }
    bool Acknowledge(const Message& m, Message& ack) const {
        const auto decision = Inspect(m);
        if (decision != Decision::Duplicate && decision != Decision::Refused) return false;
        ack = {binding_.localSlot, binding_.peerSlot, accepted_ ? Type::Accepted : Type::Rejected,
               binding_.localChallenge, binding_.peerChallenge, binding_.epoch, 1, {}};
        return true;
    }
private:
    Binding binding_;
    Selection last_{};
    bool resolved_ = false, accepted_ = false;
};
}  // namespace rmre5::online_selection
