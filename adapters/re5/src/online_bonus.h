#pragma once

// Bonus Time's hourglasses in online co-op (the Hourglasses online workshop, 2026-12-17,
// https://claude.ai/artifact/LbwADbgAU3X1Aa29F7WN6p): both PCs place the same hourglasses, the first to take one has it and it
// is gone for both, and both screens show the same card. The host's run decides and keeps all of it; the guest says what its
// own player picked up and that they taunted. This file is the two messages (protocol 22, "RMG1"), bound to the session and
// the arena as the chests' are (online_chest_codec.h), what each side keeps of the other's, and the rules of who has an
// hourglass. No engine, no transport.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "online_inventory_codec.h"
#include "rm/missions.h"
#include "rm/run_controller.h"
#include "rm/weapons.h"

namespace rmre5::online_bonus {

constexpr std::uint16_t kProtocol = 22;
constexpr std::size_t kPacketSize = 192;
constexpr std::size_t kMaxSites = 8;  // a Mercenaries map has up to five of its own, a campaign map gets three
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;
using Position = std::array<float, 3>;

/// What an hourglass brought the one who took it.
enum class Outcome : std::uint8_t {
    None,
    Started,       // its card runs
    Waits,         // after the card under way
    WaitsForBoss,  // until the boss is out
    Taken,         // the partner had it first
    NoCard,        // no mission can be finished now
    Over,          // the arena's fight is over
};
enum class CardPhase : std::uint8_t { None, Open, Done, Missed };

struct Site {
    Position at{};
    bool placed = false;  // the mod's: each PC makes its own copy; else the map's own, which each PC has already
    bool taken = false;
    bool operator==(const Site&) const = default;
};

/// The card both screens show.
struct Card {
    std::uint16_t serial = 0;  // the arena's cards so far, this one counted
    CardPhase phase = CardPhase::None;
    std::uint8_t owner = 0;     // the seat that took the hourglass
    std::uint8_t mission = 0;   // its place in missions.json's list, from 1 (the content is the same on both)
    std::uint8_t category = 0;  // its gun type (rm::WeaponCategory), from 1; 0 none
    std::uint16_t target = 0, progress = 0;
    std::uint16_t length = 0;  // its time, tenths of a second
    std::uint16_t clock = 0;   // open: the tenths left; after: those since it ended
    std::uint32_t naira = 0;   // what it paid
    std::uint8_t remainderSeat = 0;  // the credit can come from a different player than the owner
    // One-based seats. Zero means no recent credit. These use the first site's padding.
    std::uint8_t contributor = 0, helper = 0;
    bool protectionLost = false;
    std::uint32_t Payment(int viewer, std::uint32_t shares) const {
        return naira / shares + (viewer == remainderSeat ? naira % shares : 0);
    }
    bool operator==(const Card&) const = default;
};

/// Host to guest.
struct State {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint32_t acknowledged = 0;  // the guest's last pickup the host has answered (Report::pickup)
    Outcome outcome = Outcome::None;  // its answer
    std::uint8_t next = 0;            // the mission waiting after the card, from 1; 0 none
    std::uint8_t nextOwner = 0;
    std::uint8_t siteCount = 0;
    std::array<Site, kMaxSites> sites{};
    Card card{};
    bool operator==(const State&) const = default;
};

/// Guest to host.
struct Report {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint32_t pickup = 0;  // how many hourglasses its player has taken; the newest of them is at `at`
    Position at{};
    std::uint8_t taunts = 0;  // how often its player taunted under a card (the host sees the taunts too: GuestTaunts)
    bool grenades = false;    // its player carries one (Mixed Arsenal)
    std::uint16_t held = 0;   // the game item in its player's hands, 0 none: the host's copy of them often holds their costume's gun
    bool operator==(const Report&) const = default;
};

namespace wire {
inline bool Finite(const Position& p) {
    for (const float v : p) {
        if (!std::isfinite(v) || std::fabs(v) > 1.0e7f) return false;
    }
    return true;
}
inline void WriteFloat(std::uint8_t* p, float v) { online_inventory::Write32(p, std::bit_cast<std::uint32_t>(v)); }
inline float ReadFloat(const std::uint8_t* p) { return std::bit_cast<float>(online_inventory::Read32(p)); }
}  // namespace wire

inline bool Valid(const State& s) {
    if (!s.epoch || !s.revision || s.siteCount > kMaxSites || s.outcome > Outcome::Over || s.nextOwner > 3 ||
        (s.next == 0 && s.nextOwner != 0) || (s.acknowledged == 0) != (s.outcome == Outcome::None)) return false;
    for (std::size_t i = 0; i < kMaxSites; ++i) {
        if (i < s.siteCount ? !wire::Finite(s.sites[i].at) : s.sites[i] != Site{}) return false;
    }
    const Card& c = s.card;
    if (c.phase == CardPhase::None) return c == Card{};
    if (c.contributor > 4 || c.helper > 4 || (c.helper && (!c.contributor || c.helper == c.contributor)) ||
        (c.protectionLost && c.phase != CardPhase::Missed)) return false;
    if (c.remainderSeat > 3 || (!c.naira && c.remainderSeat)) return false;
    return c.phase <= CardPhase::Missed && c.serial && c.owner <= 3 && c.mission && c.target && c.progress <= c.target && c.length &&
           (c.phase != CardPhase::Open || c.clock <= c.length) && (c.phase == CardPhase::Done || c.naira == 0);
}
inline bool Valid(const Report& r) {
    return r.epoch && r.revision && wire::Finite(r.at) && (r.pickup != 0 || r.at == Position{});
}

namespace wire {
inline bool Header(const Binding& b, std::uint64_t epoch, std::uint32_t revision, bool fromHost, Packet& p) {
    if (!online_inventory::Valid(b) || epoch != b.epoch || !revision) return false;
    p = {};
    p[0] = 15;
    p[1] = b.localSlot;
    p[2] = static_cast<std::uint8_t>(kProtocol);
    p[4] = 'R', p[5] = 'M', p[6] = 'G', p[7] = '1';
    online_inventory::Write64(p.data() + 8, b.localChallenge);
    online_inventory::Write64(p.data() + 16, b.peerChallenge);
    online_inventory::Write64(p.data() + 24, epoch);
    online_inventory::Write32(p.data() + 32, revision);
    p[36] = fromHost ? 1 : 0;
    return true;
}
constexpr std::size_t kSitesAt = 64;  // each 16: its place 12, 1 placed + 2 taken, 0, 0, 0
}  // namespace wire

inline bool Encode(const Binding& b, const State& s, Packet& p) {
    using namespace online_inventory;
    if (!Valid(s) || !wire::Header(b, s.epoch, s.revision, true, p)) return false;
    p[37] = static_cast<std::uint8_t>(s.outcome);
    p[38] = s.siteCount;
    p[39] = s.card.remainderSeat;
    Write32(p.data() + 40, s.acknowledged);
    const Card& c = s.card;
    Write16(p.data() + 44, c.serial);
    p[46] = static_cast<std::uint8_t>(c.phase);
    p[47] = c.owner;
    p[48] = c.mission;
    p[49] = c.category;
    p[50] = s.next;
    p[51] = s.nextOwner;
    Write16(p.data() + 52, c.target);
    Write16(p.data() + 54, c.progress);
    Write16(p.data() + 56, c.length);
    Write16(p.data() + 58, c.clock);
    Write32(p.data() + 60, c.naira);
    p[wire::kSitesAt + 13] = c.contributor;
    p[wire::kSitesAt + 14] = c.helper;
    p[wire::kSitesAt + 15] = c.protectionLost ? 1 : 0;
    for (std::size_t i = 0; i < s.siteCount; ++i) {
        std::uint8_t* q = p.data() + wire::kSitesAt + i * 16;
        for (std::size_t k = 0; k < 3; ++k) wire::WriteFloat(q + k * 4, s.sites[i].at[k]);
        q[12] = static_cast<std::uint8_t>((s.sites[i].placed ? 1 : 0) | (s.sites[i].taken ? 2 : 0));
    }
    return true;
}
inline bool Encode(const Binding& b, const Report& r, Packet& p) {
    if (!Valid(r) || !wire::Header(b, r.epoch, r.revision, false, p)) return false;
    p[37] = r.taunts;
    p[38] = r.grenades ? 1 : 0;
    online_inventory::Write32(p.data() + 40, r.pickup);
    online_inventory::Write16(p.data() + 44, r.held);
    for (std::size_t k = 0; k < 3; ++k) wire::WriteFloat(p.data() + wire::kSitesAt + k * 4, r.at[k]);
    return true;
}

/// Re-encoding with the sender's binding checks the envelope, the direction and every unused byte.
template <class T>
bool FromPeer(const Binding& b, const Packet& p, const T& message) {
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    return Encode(peer, message, expected) && p == expected;
}
inline bool Decode(const Binding& b, const Packet& p, State& out) {
    using namespace online_inventory;
    State s;
    s.epoch = b.epoch;
    s.revision = Read32(p.data() + 32);
    s.outcome = static_cast<Outcome>(p[37]);
    s.siteCount = p[38];
    if (s.siteCount > kMaxSites) return false;
    s.acknowledged = Read32(p.data() + 40);
    s.card = {Read16(p.data() + 44), static_cast<CardPhase>(p[46]), p[47], p[48], p[49], Read16(p.data() + 52), Read16(p.data() + 54),
              Read16(p.data() + 56), Read16(p.data() + 58), Read32(p.data() + 60)};
    s.card.remainderSeat = p[39];
    s.card.contributor = p[wire::kSitesAt + 13];
    s.card.helper = p[wire::kSitesAt + 14];
    s.card.protectionLost = p[wire::kSitesAt + 15] != 0;
    s.next = p[50];
    s.nextOwner = p[51];
    for (std::size_t i = 0; i < s.siteCount; ++i) {
        const std::uint8_t* q = p.data() + wire::kSitesAt + i * 16;
        for (std::size_t k = 0; k < 3; ++k) s.sites[i].at[k] = wire::ReadFloat(q + k * 4);
        s.sites[i].placed = (q[12] & 1) != 0;
        s.sites[i].taken = (q[12] & 2) != 0;
    }
    if (!FromPeer(b, p, s)) return false;
    out = s;
    return true;
}
inline bool Decode(const Binding& b, const Packet& p, Report& out) {
    Report r;
    r.epoch = b.epoch;
    r.revision = online_inventory::Read32(p.data() + 32);
    r.taunts = p[37];
    r.grenades = p[38] != 0;
    r.pickup = online_inventory::Read32(p.data() + 40);
    r.held = online_inventory::Read16(p.data() + 44);
    for (std::size_t k = 0; k < 3; ++k) r.at[k] = wire::ReadFloat(p.data() + wire::kSitesAt + k * 4);
    if (!FromPeer(b, p, r)) return false;
    out = r;
    return true;
}

/// The other side's newest message, an older one or one that takes something back left out. Another epoch is another arena:
/// the binding let only the current one's through (Decode).
struct Inbox {
    std::optional<State> state;
    std::optional<Report> report;

    bool Accept(const State& s) {
        if (!Valid(s)) return false;
        if (state && state->epoch == s.epoch) {
            if (s.revision <= state->revision || s.acknowledged < state->acknowledged || s.siteCount < state->siteCount) return false;
            for (std::size_t i = 0; i < state->siteCount; ++i) {
                if (s.sites[i].at != state->sites[i].at || (state->sites[i].taken && !s.sites[i].taken)) return false;
            }
        }
        state = s;
        return true;
    }
    bool Accept(const Report& r) {
        if (!Valid(r)) return false;
        if (report && r.epoch == report->epoch && (r.revision <= report->revision || r.pickup < report->pickup)) return false;
        report = r;
        return true;
    }
};

/// Whether `a` and `b` are the same hourglass: within a metre on the floor and a metre and a half in height (each PC stands
/// its copy on its own floor).
inline bool SamePlace(const Position& a, const Position& b) {
    return std::hypot(a[0] - b[0], a[2] - b[2]) <= 100.0f && std::fabs(a[1] - b[1]) <= 150.0f;
}

/// The host's side: which hourglasses there are, who was first, what each brought, and the state the guest gets.
class HostSide {
public:
    void Begin(std::uint64_t epoch) {
        *this = {};
        state_.epoch = epoch;
    }
    /// The mod's own (a map without any), once an arena, where they stand.
    void Place(const std::vector<Position>& spots) {
        for (const Position& p : spots) {
            if (state_.siteCount < kMaxSites) state_.sites[state_.siteCount++] = {p, true, false};
        }
    }
    /// `seat`'s player took the one at `at`: true for the first to. The map's own is written down here, as it is taken.
    bool Claim(const Position& at) {
        for (std::size_t i = 0; i < state_.siteCount; ++i) {
            if (!SamePlace(state_.sites[i].at, at)) continue;
            return !std::exchange(state_.sites[i].taken, true);
        }
        if (state_.siteCount >= kMaxSites) return false;
        state_.sites[state_.siteCount++] = {at, false, true};
        return true;
    }
    /// The run's answer to a pickup (RunController::OnBonusTime) as the players read it.
    static Outcome Answer(double what, bool over) {
        return what >= 2.0 ? Outcome::Waits : what > 0.0 ? Outcome::Started : what < 0.0 ? Outcome::WaitsForBoss : over ? Outcome::Over : Outcome::NoCard;
    }
    /// `seat`'s pickup played on the run (`ctx`: its player's facts).
    Outcome PickUp(rm::RunController& run, const Position& at, const rm::MissionContext& ctx, double now) {
        if (!Claim(at)) return Outcome::Taken;
        const double what = run.OnBonusTime(now, ctx);
        return Answer(what, run.IsArenaComplete());
    }
    /// Whether the guest's report brings a pickup not yet answered; Answered says how it went.
    [[nodiscard]] bool Waiting(const Report& r) const { return r.epoch == state_.epoch && r.pickup > state_.acknowledged; }
    void Answered(const Report& r, Outcome outcome) {
        state_.acknowledged = r.pickup;
        state_.outcome = outcome;
    }
    /// The card and the one after it as the run has them now. True when something besides a clock changed (worth sending at once).
    bool Read(const rm::RunController& run, const rm::MissionsConfig& missions, double now) {
        State before = state_;
        state_.card = {};
        state_.next = state_.nextOwner = 0;
        const auto place = [&](const std::string& id) -> std::uint8_t {
            for (std::size_t i = 0; i < missions.missions.size() && i < 254; ++i) {
                if (missions.missions[i].id == id) return static_cast<std::uint8_t>(i + 1);
            }
            return 0;
        };
        const auto tenths = [](double s) { return static_cast<std::uint16_t>(std::clamp(std::lround(s * 10.0), 0l, 65535l)); };
        const auto count = [](int n) { return static_cast<std::uint16_t>(std::clamp(n, 0, 65535)); };
        if (const auto view = run.BonusMission(now); view && !view->state.id.empty()) {
            const rm::MissionState& m = view->state;
            Card c;
            c.mission = place(m.id);
            c.serial = count(std::max(1, m.given));
            if (run.SeatCount() > 2 && c.mission) {
                const auto kind = missions.missions[c.mission - 1].kind;
                if (kind == rm::MissionKind::DuoBurst || (kind == rm::MissionKind::Relay && now - m.last_kill <= missions.bonus_time.step_seconds) ||
                    (kind == rm::MissionKind::PairTag && now - m.credit_at < 2.5)) {
                    c.contributor = static_cast<std::uint8_t>(m.contributor + 1);
                    c.helper = static_cast<std::uint8_t>(m.helper + 1);
                }
                c.protectionLost = m.failed && m.failed_at < m.ends &&
                    (kind == rm::MissionKind::Untouched || kind == rm::MissionKind::BossUntouched);
            }
            c.phase = m.done ? CardPhase::Done : m.failed ? CardPhase::Missed : CardPhase::Open;
            c.owner = static_cast<std::uint8_t>(std::clamp(view->owner, 0, 3));
            if (const auto gun = rm::ParseWeaponCategory(m.category)) c.category = static_cast<std::uint8_t>(static_cast<int>(*gun) + 1);
            c.target = count(std::max(1, m.target));
            c.progress = count(std::clamp(m.progress, 0, std::max(1, m.target)));
            c.length = std::max<std::uint16_t>(1, tenths(view->length));
            c.clock = m.done ? tenths(now - m.done_at) : m.failed ? tenths(now - m.failed_at) : std::min(c.length, tenths(m.ends - now));
            if (m.done && !run.state().arenas.empty()) {
                const auto& arena = run.state().arenas.back();
                c.naira = static_cast<std::uint32_t>(std::clamp<std::int64_t>(arena.bonus_last_naira, 0, UINT32_MAX));
                if (run.state().own_wallets && run.SeatCount() > 1 && c.naira % run.SeatCount())
                    c.remainderSeat = static_cast<std::uint8_t>(arena.bonus_last_seat);
            }
            if (c.mission) state_.card = c;
        }
        if (!run.state().arenas.empty() && !run.state().arenas.back().bonus_next.empty()) {
            const auto& next = run.state().arenas.back().bonus_next.front();
            state_.next = place(next.mission);
            if (state_.next) state_.nextOwner = static_cast<std::uint8_t>(std::clamp(next.seat, 0, 3));
        }
        before.card.clock = state_.card.clock;
        return !(before == state_);
    }
    /// The state to send, its own revision.
    const State& Next() {
        ++state_.revision;
        return state_;
    }
    [[nodiscard]] const State& state() const { return state_; }

private:
    State state_{};
};

/// A player's taunts seen two ways, the partner's copy playing it here and their own PC's word for it: each taunt counts once.
/// One lasts longer than `kApart`, so two that near are the same.
class GuestTaunts {
public:
    static constexpr double kApart = 2.5;
    bool Seen(double now) { return Count(now); }
    /// The report's count so far.
    bool Told(std::uint8_t taunts, double now) {
        const bool more = taunts != told_;
        told_ = taunts;
        return more && Count(now);
    }

private:
    bool Count(double now) {
        if (now - last_ < kApart) return false;
        last_ = now;
        return true;
    }
    double last_ = -100.0;
    std::uint8_t told_ = 0;
};

/// The guest's side: its pickups told one at a time until the host has answered each, its taunts, its grenades.
class GuestSide {
public:
    void Begin(std::uint64_t epoch) {
        *this = {};
        report_.epoch = epoch;
    }
    void PickedUp(const Position& at) { waiting_.push_back(at); }
    void Taunted() {
        ++report_.taunts;
        due_ = 0.0;
    }
    void Holds(std::uint16_t item, bool grenades) {
        if (report_.grenades != grenades || report_.held != item) due_ = 0.0;
        report_.grenades = grenades;
        report_.held = item;
    }
    /// The host's newest state: its answer to the pickup told last, once.
    std::optional<Outcome> Heard(const State& s) {
        if (s.epoch != report_.epoch || report_.pickup == 0 || answered_ == report_.pickup || s.acknowledged != report_.pickup) return std::nullopt;
        answered_ = report_.pickup;
        return s.outcome;
    }
    /// What to send now, if anything: at once when something is new, again each 0.4 s until a pickup is answered, and now and
    /// then for what it carries.
    std::optional<Report> Next(double now) {
        if (answered_ == report_.pickup && !waiting_.empty()) {
            report_.at = waiting_.front();
            waiting_.erase(waiting_.begin());
            ++report_.pickup;
            due_ = 0.0;
        }
        if (report_.epoch == 0 || now < due_) return std::nullopt;
        due_ = now + (answered_ != report_.pickup ? 0.4 : 1.0);
        ++report_.revision;
        return report_;
    }
    [[nodiscard]] bool Waiting() const { return answered_ != report_.pickup || !waiting_.empty(); }

private:
    Report report_{};
    std::vector<Position> waiting_;
    std::uint32_t answered_ = 0;
    double due_ = 0.0;
};

/// When `next`'s clock was right, heard at `now` after `prev` (right at `prevAt`): the same card keeps the moment it ends while
/// the two agree within a third of a second, so the network's unevenness doesn't move its bar.
inline double HeardAt(const State& prev, double prevAt, const State& next, double now) {
    const Card &a = prev.card, &b = next.card;
    if (b.phase == CardPhase::None || a.serial != b.serial || a.phase != b.phase) return now;
    const double sign = b.phase == CardPhase::Open ? 0.1 : -0.1;  // open: the tenths left; after: those since
    const double was = prevAt + sign * a.clock, is = now + sign * b.clock;
    return std::fabs(was - is) < 0.35 ? was - sign * b.clock : now;
}

// The viewer is the run seat. HUD slot 1 represents every guest on their own display.
inline const char* CardTitle(int owner, int viewer) {
    return owner == viewer ? "BONUS TIME   YOURS" : "BONUS TIME   YOUR PARTNER'S";
}

/// The card as the HUD draws it (RunController::BonusMission's), from the state heard at `heardAt`; nullopt: none.
inline std::optional<rm::RunController::MissionView> ViewOf(const State& s, const rm::MissionsConfig& missions, double heardAt, double now) {
    const Card& c = s.card;
    if (c.phase == CardPhase::None || c.mission == 0 || c.mission > missions.missions.size()) return std::nullopt;
    const rm::MissionDef& m = missions.missions[c.mission - 1u];
    rm::RunController::MissionView v;
    rm::MissionState& st = v.state;
    st.id = m.id;
    st.name = m.name;
    if (c.category) st.category = std::string(rm::WeaponCategoryName(static_cast<rm::WeaponCategory>(c.category - 1)));
    st.target = c.target;
    st.progress = c.progress;
    // The count its ask names: each player's for the cards that ask both (missions::Marks).
    const bool each = m.kind == rm::MissionKind::SharedTakedowns || m.kind == rm::MissionKind::PairShare || m.kind == rm::MissionKind::PairBoss;
    st.text = rm::missions::Text(m, each ? c.target / 2 : c.target, st.category);
    if (c.contributor) {
        st.contributor = c.contributor - 1;
        st.helper = c.helper - 1;
        if (c.helper) st.text = "P" + std::to_string(c.helper) + " helped  /  P" + std::to_string(c.contributor) + " finished";
        else if (m.kind == rm::MissionKind::DuoBurst) st.text = "Last P" + std::to_string(c.contributor) + "  /  Switch shooter";
        else if (m.kind == rm::MissionKind::Relay) st.text = "P" + std::to_string(c.contributor) + " killed  /  Switch in 3s";
    }
    st.slot = c.serial;
    st.given = c.serial;
    v.length = c.length / 10.0;
    const double clock = c.clock / 10.0;
    if (c.phase == CardPhase::Open) {
        st.ends = heardAt + clock;
        st.started = st.ends - v.length;
    } else {
        const double ended = heardAt - clock;
        st.ends = ended;
        st.started = ended - v.length;
        st.done = c.phase == CardPhase::Done;
        st.failed = !st.done;
        (st.done ? st.done_at : st.failed_at) = ended;
    }
    v.now = now;
    v.owner = c.owner;
    if (s.next && s.next <= missions.missions.size()) v.next = missions.missions[s.next - 1u].name;
    return v;
}

}  // namespace rmre5::online_bonus
