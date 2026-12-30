#pragma once

#include <array>
#include <optional>
#include "online_inventory_codec.h"

namespace rmre5::online_chest {

enum class Outcome : std::uint8_t { None, Opened, Locked, AlreadyOpened, Refused, Finished };
enum class Kind : std::uint8_t { Open, Receipt, Finished };
// Solo's chests online (2026-12-28, the "Online: the next batch" workshop, desk next-things-for-online): a chest's gun goes to its
// opener as its own (item: the gun, count one, gunTier its rarity), a chest's refine goes to the gun in the opener's hands (the
// guest's Open says which: held), and the Fidelity Card's every third chest of its carrier holds a gun (charm), as solo's do.
struct Request {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint8_t site = 0;
    Kind kind = Kind::Open;
    std::uint32_t receipt = 0, delivered = 0;
    std::uint16_t held = 0;  // an Open's: the gun in the opener's hands (0: none), the one its refine goes to
    bool operator==(const Request&) const = default;
};
struct State {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint64_t sites = 0, opened = 0;
    std::uint32_t acknowledged = 0;
    Outcome outcome = Outcome::None;
    std::uint16_t item = 0;
    std::uint32_t count = 0;
    std::int64_t supplies = 0;
    std::uint32_t receipt = 0;
    bool stored = false;  // what the opener had no room for is in its own storage, not sold (2026-12-21, K1 "own")
    std::uint8_t gunTier = 0;       // `item` is a gun: its rarity (rm::RarityIndex) plus one
    std::uint16_t refinedItem = 0;  // the gun the chest refined a tier (its game item), 0 none
    std::uint8_t refinedTier = 0;   // ... the tier it reached plus one
    bool charm = false;             // a charm made it hold a gun (the Fidelity Card)
    // Last opened site + 1 for each human. Public, unlike the delivery fields above.
    std::array<std::uint8_t, 4> claims{};
    bool operator==(const State&) const = default;
};

constexpr auto kMaxSites = 64u;
constexpr std::uint8_t kTiers = 6;  // rm::kRarityCount
using Packet = std::array<std::uint8_t, 88>;
using online_inventory::Binding;

// Whose a time statue's break is on this PC (2026-12-29, Discord 1587527121151201320, "Clock (Chests) always give the contents
// to the host"): the game breaks every statue on the host's PC, the guest's too (the guest's open is sent to the host and opened
// there for the guest's slot; re5_layout.h kTimeBonusActionPlayer), and its pickup knows its opener. Each PC claims only its own
// player's break, and the partner's PC asks for the partner's (an Open). An unread opener counts as this PC's player's, as
// every break did before.
enum class Breaker : std::uint8_t { Mine, Partner };
constexpr Breaker BrokeBy(std::uintptr_t opener, std::uintptr_t owner, std::uintptr_t local) {
    return !opener || opener == owner || opener == local ? Breaker::Mine : Breaker::Partner;
}

// A firearm of RE5's weapon group (its grenades and the proximity bomb are consumables).
constexpr bool Gun(std::uint16_t item) { return (item >> 8) == 1 && !online_inventory::ShopConsumable(item); }

inline bool Valid(const State& s) {
    std::uint64_t seen = 0;
    for (auto site : s.claims) {
        if (!site) continue;
        if (site > kMaxSites) return false;
        const auto bit = std::uint64_t{1} << (site - 1);
        if (!(s.opened & bit) || (seen & bit)) return false;
        seen |= bit;
    }
    return s.epoch && s.revision && !(s.opened & ~s.sites) &&
           s.outcome <= Outcome::Finished && (s.acknowledged == 0) == (s.outcome == Outcome::None) &&
           (s.outcome == Outcome::Opened || (!s.item && !s.receipt && !s.supplies && !s.stored && !s.refinedItem && !s.charm)) &&
           !(s.stored && s.receipt) &&
           s.supplies >= 0 && (s.item == 0) == (s.count == 0) && s.count <= online_inventory::kMaxCount &&
           (s.receipt != 0) == (s.count != 0) &&
           // An item is a consumable's bundle, or one gun with its tier.
           (s.gunTier != 0) == (s.count != 0 && Gun(s.item)) && s.gunTier <= kTiers && (!s.gunTier || s.count == 1) &&
           (!s.count || (s.receipt == s.acknowledged && (online_inventory::ShopConsumable(s.item) || s.gunTier))) &&
           (s.refinedItem != 0) == (s.refinedTier != 0) && s.refinedTier <= kTiers && (!s.refinedItem || Gun(s.refinedItem));
}
inline bool Valid(const Request& r) {
    return r.kind <= Kind::Finished && (!r.held || (r.kind == Kind::Open && Gun(r.held)));
}

inline bool Header(const Binding& b, std::uint64_t epoch, std::uint32_t revision, bool state, Packet& p) {
    if (!online_inventory::Valid(b) || epoch != b.epoch || !revision) return false;
    p = {15, b.localSlot, 9, 0, 'R', 'M', 'C', '1'};
    online_inventory::Write64(p.data() + 8, b.localChallenge);
    online_inventory::Write64(p.data() + 16, b.peerChallenge);
    online_inventory::Write64(p.data() + 24, epoch);
    online_inventory::Write32(p.data() + 32, revision);
    p[36] = state ? 1 : 0;
    return true;
}

inline bool Encode(const Binding& b, const Request& r, Packet& p) {
    if (r.site >= kMaxSites || !Valid(r) || !Header(b, r.epoch, r.revision, false, p)) return false;
    if (r.kind != Kind::Receipt && (r.receipt || r.delivered)) return false;
    if (r.kind == Kind::Receipt && (!r.receipt || r.receipt >= r.revision || r.delivered > online_inventory::kMaxCount)) return false;
    if (r.kind > Kind::Finished || (r.kind == Kind::Finished && r.site)) return false;
    p[37] = r.site;
    p[38] = static_cast<std::uint8_t>(r.kind);
    online_inventory::Write32(p.data() + 40, r.receipt);
    online_inventory::Write32(p.data() + 44, r.delivered);
    online_inventory::Write16(p.data() + 48, r.held);
    return true;
}
inline bool Encode(const Binding& b, const State& s, Packet& p) {
    if (!Valid(s) || !Header(b, s.epoch, s.revision, true, p)) return false;
    p[37] = static_cast<std::uint8_t>(s.outcome);
    online_inventory::Write32(p.data() + 40, s.acknowledged);
    online_inventory::Write64(p.data() + 48, s.sites);
    online_inventory::Write64(p.data() + 56, s.opened);
    online_inventory::Write16(p.data() + 64, s.item);
    online_inventory::Write16(p.data() + 66, s.refinedItem);
    online_inventory::Write32(p.data() + 68, s.count);
    online_inventory::Write64(p.data() + 72, s.supplies);
    online_inventory::Write32(p.data() + 80, s.receipt);
    p[84] = s.stored ? 1 : 0;
    p[85] = s.gunTier;
    p[86] = s.refinedTier;
    p[87] = s.charm ? 1 : 0;
    for (std::size_t i = 0; i < s.claims.size(); ++i) p[44 + i] = s.claims[i];
    return true;
}

// Re-encoding with the peer's binding checks the envelope, direction and every reserved byte.
template<class T> bool FromPeer(const Binding& b, const Packet& p, const T& message) {
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    return Encode(peer, message, expected) && p == expected;
}
inline bool Decode(const Binding& b, const Packet& p, Request& out) {
    Request candidate{b.epoch, online_inventory::Read32(p.data() + 32), p[37], static_cast<Kind>(p[38]),
                      online_inventory::Read32(p.data() + 40), online_inventory::Read32(p.data() + 44), online_inventory::Read16(p.data() + 48)};
    if (!FromPeer(b, p, candidate)) return false;
    out = candidate;
    return true;
}
inline bool Decode(const Binding& b, const Packet& p, State& out) {
    const auto supplies = online_inventory::Read64(p.data() + 72);
    if (supplies > INT64_MAX) return false;
    State candidate{b.epoch, online_inventory::Read32(p.data() + 32),
                    online_inventory::Read64(p.data() + 48), online_inventory::Read64(p.data() + 56),
                    online_inventory::Read32(p.data() + 40), static_cast<Outcome>(p[37]), online_inventory::Read16(p.data() + 64),
                    online_inventory::Read32(p.data() + 68), static_cast<std::int64_t>(supplies), online_inventory::Read32(p.data() + 80), p[84] != 0,
                    p[85], online_inventory::Read16(p.data() + 66), p[86], p[87] != 0};
    for (std::size_t i = 0; i < candidate.claims.size(); ++i) candidate.claims[i] = p[44 + i];
    if (!FromPeer(b, p, candidate)) return false;
    out = candidate;
    return true;
}

struct Exchange {
    std::optional<State> state;
    std::optional<Request> request;

    bool Accept(const State& s) {
        if (!Valid(s)) return false;
        if (state) {
            if (s.epoch != state->epoch || s.revision < state->revision || s.sites != state->sites ||
                (s.opened & state->opened) != state->opened || s.acknowledged < state->acknowledged) return false;
            if (s.revision == state->revision) return s == *state;
            for (std::size_t i = 0; i < s.claims.size(); ++i) {
                if (s.claims[i] == state->claims[i]) continue;
                if (!s.claims[i] || (state->opened & (std::uint64_t{1} << (s.claims[i] - 1)))) return false;
            }
            if (s.acknowledged == state->acknowledged &&
                (s.outcome != state->outcome || s.item != state->item || s.count != state->count ||
                 s.supplies != state->supplies || s.receipt != state->receipt || s.stored != state->stored ||
                 s.gunTier != state->gunTier || s.refinedItem != state->refinedItem || s.refinedTier != state->refinedTier ||
                 s.charm != state->charm)) return false;
        }
        if (s.acknowledged && (!request || s.acknowledged > request->revision)) return false;
        if (s.acknowledged && s.acknowledged == request->revision &&
            (s.outcome == Outcome::Finished) != (request->kind == Kind::Finished)) return false;
        if (s.acknowledged && s.acknowledged == request->revision &&
            (s.outcome == Outcome::Opened || s.outcome == Outcome::AlreadyOpened) &&
            !(s.opened & (std::uint64_t{1} << request->site))) return false;
        if (request && request->kind == Kind::Receipt && s.acknowledged == request->revision &&
            (s.outcome != Outcome::Opened || s.receipt)) return false;
        state = s;
        return true;
    }
    bool Accept(const Request& r) {
        if (!state || r.epoch != state->epoch || !r.revision || r.site >= kMaxSites || !Valid(r) ||
            (r.kind == Kind::Finished ? (r.site || r.receipt || r.delivered) : !(state->sites & (std::uint64_t{1} << r.site)))) return false;
        if (request && r.revision == request->revision) return r == *request;
        if (state->outcome == Outcome::Finished) return false;
        if (r.kind == Kind::Receipt && (!request || request->kind != Kind::Open || request->site != r.site ||
            !r.receipt || r.receipt != state->receipt || r.delivered > state->count)) return false;
        if (r.kind != Kind::Receipt && state->receipt && state->count) return false;
        if (state->acknowledged == UINT32_MAX || r.revision != state->acknowledged + 1 ||
            (request && request->revision != state->acknowledged)) return false;
        request = r;
        return true;
    }
};
}  // namespace rmre5::online_chest
