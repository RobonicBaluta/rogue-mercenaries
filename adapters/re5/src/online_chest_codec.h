#pragma once

#include <optional>
#include "online_inventory_codec.h"

namespace rmre5::online_chest {

enum class Outcome : std::uint8_t { None, Opened, Locked, AlreadyOpened, Refused, Finished };
enum class Kind : std::uint8_t { Open, Receipt, Finished };
struct Request {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint8_t site = 0;
    Kind kind = Kind::Open;
    std::uint32_t receipt = 0, delivered = 0;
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
    bool operator==(const State&) const = default;
};

constexpr auto kMaxSites = 64u;
using Packet = std::array<std::uint8_t, 88>;
using online_inventory::Binding;

inline bool Valid(const State& s) {
    return s.epoch && s.revision && !(s.opened & ~s.sites) &&
           s.outcome <= Outcome::Finished && (s.acknowledged == 0) == (s.outcome == Outcome::None) &&
           (s.outcome == Outcome::Opened || (!s.item && !s.receipt && !s.supplies && !s.stored)) && !(s.stored && s.receipt) &&
           s.supplies >= 0 && (s.item == 0) == (s.count == 0) && s.count <= online_inventory::kMaxCount &&
           (s.receipt != 0) == (s.count != 0) &&
           (!s.count || (s.receipt == s.acknowledged && online_inventory::ShopConsumable(s.item)));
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
    if (r.site >= kMaxSites || !Header(b, r.epoch, r.revision, false, p)) return false;
    if (r.kind != Kind::Receipt && (r.receipt || r.delivered)) return false;
    if (r.kind == Kind::Receipt && (!r.receipt || r.receipt >= r.revision || r.delivered > online_inventory::kMaxCount)) return false;
    if (r.kind > Kind::Finished || (r.kind == Kind::Finished && r.site)) return false;
    p[37] = r.site;
    p[38] = static_cast<std::uint8_t>(r.kind);
    online_inventory::Write32(p.data() + 40, r.receipt);
    online_inventory::Write32(p.data() + 44, r.delivered);
    return true;
}
inline bool Encode(const Binding& b, const State& s, Packet& p) {
    if (!Valid(s) || !Header(b, s.epoch, s.revision, true, p)) return false;
    p[37] = static_cast<std::uint8_t>(s.outcome);
    online_inventory::Write32(p.data() + 40, s.acknowledged);
    online_inventory::Write64(p.data() + 48, s.sites);
    online_inventory::Write64(p.data() + 56, s.opened);
    online_inventory::Write16(p.data() + 64, s.item);
    online_inventory::Write32(p.data() + 68, s.count);
    online_inventory::Write64(p.data() + 72, s.supplies);
    online_inventory::Write32(p.data() + 80, s.receipt);
    p[84] = s.stored ? 1 : 0;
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
                      online_inventory::Read32(p.data() + 40), online_inventory::Read32(p.data() + 44)};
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
                    online_inventory::Read32(p.data() + 68), static_cast<std::int64_t>(supplies), online_inventory::Read32(p.data() + 80), p[84] != 0};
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
            if (s.acknowledged == state->acknowledged &&
                (s.outcome != state->outcome || s.item != state->item || s.count != state->count ||
                 s.supplies != state->supplies || s.receipt != state->receipt || s.stored != state->stored)) return false;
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
        if (!state || r.epoch != state->epoch || !r.revision || r.site >= kMaxSites ||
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
