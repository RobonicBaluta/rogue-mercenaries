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

#include "online_inventory_codec.h"

namespace rmre5::online_reward {
using online_inventory::Binding;
using online_inventory::Decision;
constexpr std::size_t kMaxChoices = 3;
constexpr std::uint8_t kReroll = kMaxChoices;
inline std::uint64_t NextOffer(std::uint64_t id) { return id == UINT64_MAX ? 1 : id + 1; }
constexpr std::size_t kHeaderSize = 64;
constexpr std::size_t kChoiceSize = 256;
constexpr std::size_t kPacketSize = kHeaderSize + kMaxChoices * kChoiceSize;
using Packet = std::array<std::uint8_t, kPacketSize>;

struct Offer {
    std::string kind;    // strictly bounded printable presentation fields
    std::string id;
    std::string title;
    std::string detail;
    std::string rarity;
    bool operator==(const Offer&) const = default;
};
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
inline bool Empty(const Offer& o) { return o.kind.empty() && o.id.empty() && o.title.empty() && o.detail.empty() && o.rarity.empty(); }
inline bool Valid(const Message& m) {
    if (m.senderSlot >= 16 || m.ownerSlot >= 16 || !m.senderChallenge || !m.recipientChallenge || !m.epoch || !m.offerId) return false;
    if (m.type != Type::Offers && m.type != Type::Choice && m.type != Type::Accepted && m.type != Type::Rejected &&
        m.type != Type::ResultsReady && m.type != Type::ResultsReadyAck) return false;
    if ((m.type == Type::Choice || m.type == Type::ResultsReady) != (m.senderSlot == m.ownerSlot)) return false;
    if (m.type == Type::Offers) {
        if (!m.count || m.count > kMaxChoices || m.intentId || m.choice != 0xFF) return false;
        for (std::size_t i = 0; i < kMaxChoices; ++i) {
            const auto& o = m.offers[i];
            if (i >= m.count) { if (!Empty(o)) return false; continue; }
            if (!Text(o.kind, 16, true) || !Text(o.id, 32, true) || !Text(o.title, 64, true) ||
                !Text(o.detail, 128, false) || !Text(o.rarity, 16, false)) return false;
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
    for (std::size_t i = 0; i < kMaxChoices; ++i) {
        auto* q = p.data() + kHeaderSize + i * kChoiceSize;
        WriteText(q, m.offers[i].kind); WriteText(q + 16, m.offers[i].id);
        WriteText(q + 48, m.offers[i].title); WriteText(q + 112, m.offers[i].detail);
        WriteText(q + 240, m.offers[i].rarity);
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
    for (std::size_t i = 0; i < kMaxChoices; ++i) {
        const auto* q = p + kHeaderSize + i * kChoiceSize;
        auto& o = m.offers[i];
        if (!ReadText(q, 16, o.kind) || !ReadText(q + 16, 32, o.id) || !ReadText(q + 48, 64, o.title) ||
            !ReadText(q + 112, 128, o.detail) || !ReadText(q + 240, 16, o.rarity)) return false;
    }
    if (!Valid(m)) return false;
    out = std::move(m);
    return true;
}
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
