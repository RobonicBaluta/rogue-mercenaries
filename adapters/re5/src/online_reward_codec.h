#pragma once

// One host-authored reward offer and one owner choice. Acknowledgement means
// only that the caller committed the real choice; this codec grants nothing.
// The game's receiver and UI must validate text/content and establish the live
// host, peer and fresh challenges before using the message. Challenges are not
// cryptographic authentication.
#include "wire_text.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "online_gun_traits.h"
#include "online_inventory_codec.h"
#include "online_wire_limit.h"

namespace rmre5::online_reward {
using online_inventory::Binding;
using online_inventory::Decision;
// Four since 2026-12-20: Shade in the Ruins' Pray ("your next reward offers four choices") online too (the Online: Next Moves
// workshop: "the online reward screen gets a fourth row"). The packet kept its 832 bytes then (under 0x400, as every message of
// ours, so the game's send and receive treat it as before): three rows of 256 bytes, or, for an offer of four, four of 192
// with a shorter title and detail (RowLayout). Identity (kind, id) and rarity keep their fields.
constexpr std::size_t kMaxChoices = 4;
constexpr std::uint8_t kReroll = kMaxChoices;
inline std::uint64_t NextOffer(std::uint64_t id) { return id == UINT64_MAX ? 1 : id + 1; }
constexpr std::size_t kHeaderSize = 64;
constexpr std::size_t kChoiceSize = 256;
constexpr std::size_t kRowsSize = 3 * kChoiceSize;
// 1016 bytes since 2026-12-20 (the "Online: the same run as solo" workshop, desk next-online-work, R1 "solo": a refine as a
// reward shows solo's panel, then the REFINED card): after the rows, one offer's gun traits (online_gun_traits.h): its choice
// plus one, a mask (1 its gun, 2 its refined gun), those guns, zero after them. Too long
// for one message of RE5's (online_wire_limit.h): it goes in parts (parts::Cut, parts::Joiner below).
constexpr std::size_t kTraitsSize = 184;
constexpr std::size_t kPacketSize = kHeaderSize + kRowsSize + kTraitsSize;
constexpr std::uint8_t kTraitGun = 1, kTraitRefined = 2;
using Packet = std::array<std::uint8_t, kPacketSize>;
// An offer's rows on the wire: kind 16, id 32, title, detail, rarity 16.
struct RowLayout {
    std::size_t rows, size, title, detail;
    std::size_t TitleAt() const { return 48; }
    std::size_t DetailAt() const { return 48 + title; }
    std::size_t RarityAt() const { return size - 16; }
};
constexpr RowLayout LayoutFor(std::size_t count) {
    return count <= 3 ? RowLayout{3, kChoiceSize, 64, 128} : RowLayout{4, kRowsSize / 4, 48, 80};
}
static_assert(LayoutFor(3).rows * LayoutFor(3).size == kRowsSize && LayoutFor(4).rows * LayoutFor(4).size == kRowsSize);
static_assert(48 + LayoutFor(4).title + LayoutFor(4).detail + 16 == LayoutFor(4).size);

struct Offer {
    std::string kind;    // strictly bounded printable presentation fields
    std::string id;
    std::string title;
    std::string detail;
    std::string rarity;
    // One offer's traits at most (the bytes after the rows): a refine's gun as held (`gun`) and after (`refined`), else a gun's.
    online_traits::Gun gun;
    online_traits::Gun refined;
    bool operator==(const Offer&) const = default;
};
// The traits' bytes after the choice byte (its mask and guns).
inline std::size_t TraitsBytes(const Offer& o) { return 1 + online_traits::Size(o.gun) + online_traits::Size(o.refined); }
inline bool HasTraits(const Offer& o) { return o.gun.known || o.refined.known; }
enum class Type : std::uint8_t { Offers = 1, Choice = 2, Accepted = 3, Rejected = 4, ResultsReady = 5, ResultsReadyAck = 6 };
struct Message {
    std::uint8_t senderSlot = 0xFF;
    std::uint8_t ownerSlot = 0xFF;
    Type type = Type::Offers;
    std::uint64_t senderChallenge = 0;
    std::uint64_t recipientChallenge = 0;
    std::uint64_t epoch = 0;
    std::uint64_t offerId = 0;
    std::uint64_t intentId = 0;
    std::uint8_t count = 0;
    std::uint8_t choice = 0xFF;
    std::array<Offer, kMaxChoices> offers{};
    std::uint32_t rerollTokens = 0;
};
inline bool Text(const std::string& s, std::size_t limit, bool required) {
    return (!required || !s.empty()) && s.size() < limit && wiretext::Allowed(s);
}

// A presentation line cut to fit a field of `limit` bytes (its text below `limit`): at a whole bonus ("; ") or word when one
// ends past half of it, never inside the Naira sign, "..." after it. Text that fits stays as it is.
inline std::string Clip(std::string s, std::size_t limit) {
    if (s.size() < limit || limit < 8) return s;
    const std::size_t room = limit - 4;  // "..." and the field's terminator
    std::size_t cut = room;
    if (const std::size_t semi = s.rfind("; ", room); semi != std::string::npos && semi > limit / 2) cut = semi;
    else if (const std::size_t space = s.rfind(' ', room); space != std::string::npos && space > limit / 2) cut = space;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // a UTF-8 sequence's middle
    s.resize(cut);
    return s + "...";
}

// A chosen reward's effects as its owner's grid must show them (the reward screen's verifyEffects): Naira, a refine (the host's
// run changed the gun) and a perk (the Signal Flare's crate's, 2026-12-22) put nothing in the grid; an item and a gun (a named
// gun its base gun) do.
inline bool EffectsMatch(const std::string& kind, bool itemReward) {
    if (kind == "supplies" || kind == "refine" || kind == "perk") return !itemReward;
    return (kind == "item" || kind == "weapon" || kind == "named") && itemReward;
}
// The online reward screen's kinds (its delivery's Supports): items, Naira and guns (M11b B5; a named gun, 2026-12-11, its base
// gun's item in the grid, the host playing its traits) and the refine card (2026-12-19: the host's run refines the gun, as the
// online shop's refine). Perks stay off it, save the Signal Flare's crate's (ResultsBridge::PublishOffers).
inline bool OnRewardScreen(const std::string& kind) {
    return kind == "item" || kind == "supplies" || kind == "weapon" || kind == "named" || kind == "refine";
}

// The wire's offer of one of the core's reward choices (rm::OfferView's fields). A named gun (weapons.json "named", 2026-12-11,
// the Online: Next Moves workshop: "Named guns online come as solo's") goes as kind "named" with its named id, so each
// screen shows it as solo's: its base gun's item and picture, its own name, WEAPON under it. A gun's bonuses (its detail) are
// cut to the field: presentation only, its identity is its kind and id. A refine (the refine card, 2026-12-19, desk online-2's
// o-parity) goes with its gun's base id (`baseId`) in place of the run's instance id, which only the host's run knows: both
// screens show the gun's own picture; the host's run refines the gun the offer names.
inline Offer OfferOf(const std::string& kind, const std::string& id, const std::string& title, const std::string& detail,
                     const std::string& rarity, const std::string& namedId, const std::string& baseId = {}) {
    const bool gun = kind == "weapon";
    const bool named = gun && !namedId.empty();
    const bool refine = kind == "refine";
    const std::string shown = named ? namedId : refine && !baseId.empty() ? baseId : id.empty() ? kind : id;
    return {named ? std::string("named") : kind, shown, Clip(title, 64), gun || refine ? Clip(detail, 128) : detail, rarity};
}
inline bool Empty(const Offer& o) {
    return o.kind.empty() && o.id.empty() && o.title.empty() && o.detail.empty() && o.rarity.empty() && !HasTraits(o);
}
// An offer cut to an offer of `count` rows (its title and detail to that layout's fields): presentation only.
inline Offer Fit(Offer o, std::size_t count) {
    const RowLayout l = LayoutFor(count);
    o.title = Clip(std::move(o.title), l.title);
    o.detail = Clip(std::move(o.detail), l.detail);
    return o;
}
inline bool Valid(const Message& m) {
    if (m.senderSlot >= 16 || m.ownerSlot >= 16 || !m.senderChallenge || !m.recipientChallenge || !m.epoch || !m.offerId) return false;
    if (m.type != Type::Offers && m.type != Type::Choice && m.type != Type::Accepted && m.type != Type::Rejected &&
        m.type != Type::ResultsReady && m.type != Type::ResultsReadyAck) return false;
    if ((m.type == Type::Choice || m.type == Type::ResultsReady) != (m.senderSlot == m.ownerSlot)) return false;
    if (m.type == Type::Offers) {
        if (!m.count || m.count > kMaxChoices || m.intentId || m.choice != 0xFF) return false;
        const RowLayout l = LayoutFor(m.count);
        std::size_t traits = 0;
        for (std::size_t i = 0; i < kMaxChoices; ++i) {
            const auto& o = m.offers[i];
            if (i >= m.count) { if (!Empty(o)) return false; continue; }
            if (!Text(o.kind, 16, true) || !Text(o.id, 32, true) || !Text(o.title, l.title, true) ||
                !Text(o.detail, l.detail, false) || !Text(o.rarity, 16, false)) return false;
            // A refine's traits (its gun and its refined gun, or the refined one alone), a gun's own; nothing on the rest.
            if (!online_traits::Valid(o.gun) || !online_traits::Valid(o.refined)) return false;
            const bool gun = o.kind == "weapon" || o.kind == "named";
            if ((o.refined.known && o.kind != "refine") || (o.gun.known && !gun && !(o.kind == "refine" && o.refined.known))) return false;
            if (HasTraits(o) && (++traits > 1 || 1 + TraitsBytes(o) > kTraitsSize)) return false;
        }
    } else {
        const bool results = m.type == Type::ResultsReady || m.type == Type::ResultsReadyAck;
        if (m.count || m.rerollTokens || !m.intentId || (results ? m.choice != 0xFF : m.choice > kReroll) ||
            (m.type == Type::Accepted && m.choice == kReroll)) return false;
        for (const auto& o : m.offers) if (!Empty(o)) return false;
    }
    return true;
}
inline void WriteText(std::uint8_t* p, const std::string& s) { std::memcpy(p, s.data(), s.size()); }
inline bool ReadText(const std::uint8_t* p, std::size_t n, std::string& out) {
    const auto* end = std::find(p, p + n, std::uint8_t{0});
    if (end == p + n || std::any_of(end, p + n, [](std::uint8_t v) { return v != 0; })) return false;
    out.assign(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(end));
    return true;
}
inline bool Encode(const Message& m, Packet& p) {
    if (!Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = m.senderSlot; p[2] = 6;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'R'; p[7] = '1';
    online_inventory::Write64(p.data() + 8, m.senderChallenge);
    online_inventory::Write64(p.data() + 16, m.recipientChallenge);
    online_inventory::Write64(p.data() + 24, m.epoch);
    online_inventory::Write64(p.data() + 32, m.offerId);
    online_inventory::Write64(p.data() + 40, m.intentId);
    p[48] = m.ownerSlot; p[49] = static_cast<std::uint8_t>(m.type); p[50] = m.count; p[51] = m.choice;
    online_inventory::Write32(p.data() + 52, m.rerollTokens);
    const RowLayout l = LayoutFor(m.count);
    for (std::size_t i = 0; i < l.rows; ++i) {
        auto* q = p.data() + kHeaderSize + i * l.size;
        WriteText(q, m.offers[i].kind); WriteText(q + 16, m.offers[i].id);
        WriteText(q + l.TitleAt(), m.offers[i].title); WriteText(q + l.DetailAt(), m.offers[i].detail);
        WriteText(q + l.RarityAt(), m.offers[i].rarity);
    }
    for (std::size_t i = 0; i < m.count && i < kMaxChoices; ++i) {
        const Offer& o = m.offers[i];
        if (!HasTraits(o)) continue;
        std::uint8_t* t = p.data() + kHeaderSize + kRowsSize;
        const std::uint8_t* end = p.data() + kPacketSize;
        *t++ = static_cast<std::uint8_t>(i + 1);
        *t++ = static_cast<std::uint8_t>((o.gun.known ? kTraitGun : 0) | (o.refined.known ? kTraitRefined : 0));
        if (o.gun.known && !online_traits::Put(t, end, o.gun)) return false;
        if (o.refined.known && !online_traits::Put(t, end, o.refined)) return false;
    }
    return true;
}
inline bool Decode(const std::uint8_t* p, std::size_t size, Message& out) {
    if (!p || size != kPacketSize || p[0] != 15 || p[2] != 6 || p[3] ||
        p[4] != 'R' || p[5] != 'M' || p[6] != 'R' || p[7] != '1') return false;
    for (std::size_t i = 56; i < kHeaderSize; ++i) if (p[i]) return false;
    Message m;
    m.senderSlot = p[1]; m.senderChallenge = online_inventory::Read64(p + 8);
    m.recipientChallenge = online_inventory::Read64(p + 16); m.epoch = online_inventory::Read64(p + 24);
    m.offerId = online_inventory::Read64(p + 32); m.intentId = online_inventory::Read64(p + 40);
    m.ownerSlot = p[48]; m.type = static_cast<Type>(p[49]); m.count = p[50]; m.choice = p[51];
    m.rerollTokens = online_inventory::Read32(p + 52);
    if (m.count > kMaxChoices) return false;
    const RowLayout l = LayoutFor(m.count);
    for (std::size_t i = 0; i < l.rows; ++i) {
        const auto* q = p + kHeaderSize + i * l.size;
        auto& o = m.offers[i];
        if (!ReadText(q, 16, o.kind) || !ReadText(q + 16, 32, o.id) || !ReadText(q + l.TitleAt(), l.title, o.title) ||
            !ReadText(q + l.DetailAt(), l.detail, o.detail) || !ReadText(q + l.RarityAt(), 16, o.rarity)) return false;
    }
    {
        const std::uint8_t* t = p + kHeaderSize + kRowsSize;
        const std::uint8_t* end = p + kPacketSize;
        const std::uint8_t which = *t++;
        if (which) {
            if (which > m.count || which > kMaxChoices) return false;
            Offer& o = m.offers[which - 1u];
            const std::uint8_t mask = *t++;
            if (!mask || (mask & ~(kTraitGun | kTraitRefined))) return false;
            if ((mask & kTraitGun) && !online_traits::Get(t, end, o.gun)) return false;
            if ((mask & kTraitRefined) && !online_traits::Get(t, end, o.refined)) return false;
        }
        if (std::any_of(t, end, [](std::uint8_t v) { return v != 0; })) return false;
    }
    if (!Valid(m)) return false;
    out = std::move(m);
    return true;
}
// The packet on the wire (2026-12-21): 508 bytes a part, the zero end left out, so an answer goes in one and an offer in two.
// A part: the kind, the sender's slot, protocol 6, "RMR2", the whole packet's sum, the part's number and how many there are.
namespace parts {
constexpr std::size_t kHeader = 16, kBody = 508, kSize = kHeader + kBody, kMost = 2;
static_assert(kMost * kBody == kPacketSize && online_wire::Fits(kSize));
using Part = std::array<std::uint8_t, kSize>;
inline std::uint32_t Sum(const Packet& p) {
    std::uint32_t h = 2166136261u;
    for (const std::uint8_t b : p) h = (h ^ b) * 16777619u;
    return h;
}
struct Cuts {
    std::array<Part, kMost> parts{};
    std::size_t count = 0;
};
inline Cuts Cut(const Packet& p) {
    Cuts cuts;
    std::size_t used = p.size();
    while (used > 1 && !p[used - 1]) --used;
    cuts.count = (used + kBody - 1) / kBody;
    const std::uint32_t sum = Sum(p);
    for (std::size_t i = 0; i < cuts.count; ++i) {
        Part& part = cuts.parts[i];
        part[0] = 15; part[1] = p[1]; part[2] = 6;
        part[4] = 'R'; part[5] = 'M'; part[6] = 'R'; part[7] = '2';
        online_inventory::Write32(part.data() + 8, sum);
        part[12] = static_cast<std::uint8_t>(i); part[13] = static_cast<std::uint8_t>(cuts.count);
        std::copy_n(p.data() + i * kBody, kBody, part.data() + kHeader);
    }
    return cuts;
}
// The partner's parts put together again. A part of another packet starts it over; a packet sent again comes out again.
class Joiner {
public:
    bool Add(const std::uint8_t* p, std::size_t size, Packet& out) {
        if (!p || size != kSize || p[0] != 15 || p[2] != 6 || p[3] || p[4] != 'R' || p[5] != 'M' || p[6] != 'R' || p[7] != '2' ||
            p[14] || p[15]) return false;
        const std::uint32_t sum = online_inventory::Read32(p + 8);
        const std::uint8_t index = p[12], count = p[13];
        if (!count || count > kMost || index >= count) return false;
        if (count != count_ || sum != sum_) { packet_.fill(0); have_ = 0; count_ = count; sum_ = sum; }
        std::copy_n(p + kHeader, kBody, packet_.data() + index * kBody);
        have_ |= 1u << index;
        if (have_ != (1u << count) - 1u) return false;
        count_ = 0;
        if (Sum(packet_) != sum) return false;
        out = packet_;
        return true;
    }
private:
    Packet packet_{};
    std::uint32_t sum_ = 0, have_ = 0;
    std::uint8_t count_ = 0;
};
}  // namespace parts
inline bool FromPeer(const Binding& b, const Message& m) {
    return online_inventory::Valid(b) && Valid(m) && m.senderSlot == b.peerSlot && m.epoch == b.epoch &&
           m.senderChallenge == b.peerChallenge && m.recipientChallenge == b.localChallenge &&
           ((m.type == Type::Choice || m.type == Type::ResultsReady) ? m.ownerSlot == b.peerSlot : m.ownerSlot == b.localSlot);
}

// Guest readiness is explicitly acknowledged by the host after it updates its
// authoritative results barrier. resultsId identifies the stage/epoch barrier.
class ResultsHost {
public:
    ResultsHost(Binding b, std::uint8_t hostSlot, std::uint64_t resultsId) : b_(b), hostSlot_(hostSlot), resultsId_(resultsId) {}
    Decision Inspect(const Message& m) const {
        if (hostSlot_ != b_.localSlot || !resultsId_ || !FromPeer(b_, m) || m.type != Type::ResultsReady || m.offerId != resultsId_)
            return Decision::Reject;
        return intent_ ? (intent_ == m.intentId ? Decision::Duplicate : Decision::Reject) : Decision::New;
    }
    bool Commit(const Message& m) { if (Inspect(m) != Decision::New) return false; intent_ = m.intentId; return true; }
    bool Acknowledge(const Message& m, Message& ack) const {
        if (Inspect(m) != Decision::Duplicate) return false;
        ack = {b_.localSlot, b_.peerSlot, Type::ResultsReadyAck, b_.localChallenge, b_.peerChallenge,
               b_.epoch, resultsId_, m.intentId, 0, 0xFF, {}};
        return true;
    }
private:
    Binding b_;
    std::uint8_t hostSlot_;
    std::uint64_t resultsId_ = 0;
    std::uint64_t intent_ = 0;
};
class ResultsGuest {
public:
    ResultsGuest(Binding b, std::uint8_t hostSlot) : b_(b), hostSlot_(hostSlot) {}
    bool Begin(std::uint64_t resultsId, std::uint64_t intent) {
        if (!online_inventory::Valid(b_) || hostSlot_ != b_.peerSlot || pending_ || confirmed_) return false;
        Message m{b_.localSlot, b_.localSlot, Type::ResultsReady, b_.localChallenge, b_.peerChallenge,
                  b_.epoch, resultsId, intent, 0, 0xFF, {}};
        if (!Valid(m)) return false;
        message_ = m; pending_ = true; return true;
    }
    const Message* Pending() const { return pending_ ? &message_ : nullptr; }
    bool OnAck(const Message& m) {
        if (!pending_ || !FromPeer(b_, m) || m.type != Type::ResultsReadyAck ||
            m.offerId != message_.offerId || m.intentId != message_.intentId) return false;
        pending_ = false; confirmed_ = true; return true;
    }
    bool Confirmed() const { return confirmed_; }
private:
    Binding b_;
    std::uint8_t hostSlot_;
    Message message_{};
    bool pending_ = false;
    bool confirmed_ = false;
};

// Host creates an immutable offer for the connected guest. It calls Commit only
// after successfully applying the actual core reward; duplicate intents get an
// identical reply and must never execute the grant twice.
class Host {
public:
    Host(Binding binding, std::uint8_t hostSlot) : binding_(binding), hostSlot_(hostSlot) {}
    bool Begin(std::uint64_t offerId, const std::array<Offer, kMaxChoices>& offers, std::uint8_t count,
               std::uint32_t tokens = 0, const Message* rerolled = nullptr) {
        if (!online_inventory::Valid(binding_) || hostSlot_ != binding_.localSlot || terminal_) return false;
        if (begun_ != (rerolled != nullptr)) return false;
        if (rerolled && (Inspect(*rerolled) != Decision::New || rerolled->choice != kReroll ||
                         offerId != NextOffer(offer_.offerId) || tokens != offer_.rerollTokens - 1)) return false;
        Message m{binding_.localSlot, binding_.peerSlot, Type::Offers, binding_.localChallenge,
                  binding_.peerChallenge, binding_.epoch, offerId, 0, count, 0xFF, offers, tokens};
        if (!Valid(m)) return false;
        offer_ = std::move(m);
        begun_ = true;
        return true;
    }
    const Message* PendingOffer() const { return begun_ && !terminal_ ? &offer_ : nullptr; }
    Decision Inspect(const Message& m) const {
        if (!begun_ || !FromPeer(binding_, m) || m.type != Type::Choice || m.offerId != offer_.offerId ||
            (m.choice == kReroll ? !offer_.rerollTokens : m.choice >= offer_.count))
            return Decision::Reject;
        if (terminal_) return m.intentId == chosen_.intentId && m.choice == chosen_.choice ?
            (accepted_ ? Decision::Duplicate : Decision::Refused) : Decision::Reject;
        return Decision::New;
    }
    bool Commit(const Message& m, bool accepted) {
        if (Inspect(m) != Decision::New || (m.choice == kReroll && accepted)) return false;
        chosen_ = m;
        accepted_ = accepted;
        terminal_ = true;
        return true;
    }
    bool Acknowledge(const Message& m, Message& response) const {
        const auto state = Inspect(m);
        if (state != Decision::Duplicate && state != Decision::Refused) return false;
        response = {binding_.localSlot, binding_.peerSlot, accepted_ ? Type::Accepted : Type::Rejected,
                    binding_.localChallenge, binding_.peerChallenge, binding_.epoch, offer_.offerId, m.intentId, 0, m.choice, {}};
        return true;
    }
private:
    Binding binding_;
    std::uint8_t hostSlot_ = 0xFF;
    Message offer_{};
    Message chosen_{};
    bool begun_ = false;
    bool terminal_ = false;
    bool accepted_ = false;
};

class Guest {
public:
    Guest(Binding binding, std::uint8_t hostSlot) : binding_(binding), hostSlot_(hostSlot) {}
    Decision Observe(const Message& m) {
        if (!online_inventory::Valid(binding_) || hostSlot_ != binding_.peerSlot || !FromPeer(binding_, m) || m.type != Type::Offers)
            return Decision::Reject;
        if (offered_ && m.offerId == offer_.offerId)
            return m.count == offer_.count && m.offers == offer_.offers && m.rerollTokens == offer_.rerollTokens
                ? Decision::Duplicate : Decision::Reject;
        if (offered_) {
            if (!pending_ || terminal_ || choice_.choice != kReroll || m.offerId != NextOffer(offer_.offerId) ||
                !offer_.rerollTokens || m.rerollTokens != offer_.rerollTokens - 1) return Decision::Reject;
            pending_ = false;
        }
        offer_ = m;
        offered_ = true;
        return Decision::New;
    }
    bool Choose(std::uint8_t index, std::uint64_t intent) {
        if (!offered_ || pending_ || terminal_ || !intent ||
            (index == kReroll ? !offer_.rerollTokens : index >= offer_.count)) return false;
        Message m{binding_.localSlot, binding_.localSlot, Type::Choice, binding_.localChallenge,
                  binding_.peerChallenge, binding_.epoch, offer_.offerId, intent, 0, index, {}};
        if (!Valid(m)) return false;
        choice_ = m;
        pending_ = true;
        return true;
    }
    const Message* PendingChoice() const { return pending_ ? &choice_ : nullptr; }
    bool OnResponse(const Message& m) {
        if (!pending_ || !FromPeer(binding_, m) || (m.type != Type::Accepted && m.type != Type::Rejected) ||
            m.offerId != choice_.offerId || m.intentId != choice_.intentId || m.choice != choice_.choice) return false;
        pending_ = false;
        terminal_ = true;
        accepted_ = m.type == Type::Accepted;
        return true;
    }
    bool Accepted() const { return terminal_ && accepted_; }
    bool Rejected() const { return terminal_ && !accepted_; }
private:
    Binding binding_;
    std::uint8_t hostSlot_ = 0xFF;
    Message offer_{};
    Message choice_{};
    bool offered_ = false;
    bool pending_ = false;
    bool terminal_ = false;
    bool accepted_ = false;
};
}  // namespace rmre5::online_reward
