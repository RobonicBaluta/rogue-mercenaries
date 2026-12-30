#pragma once

// Pure, opt-in online combat policy. No hook, damage, inventory, network or
// profile side effects. All methods must run on one owner thread. Callers must
// independently verify native authority, actor/slot mapping, live session,
// spawn/death provenance and unique hit IDs; booleans are assertions by that
// caller, not proof or authentication. Unknown ownership never grants player
// credit or damage modifiers. Callers may explicitly opt in to accounting for
// a confirmed tracked death with no owner, using a neutral core operation.
#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace rmre5::online_combat {

// Observe the replicated HP of each survivor. A hit on one must not hide a different, isolated enemy.
struct LastEnemies {
    struct Seen { int hp; double since; };
    int generation = -1;
    std::unordered_map<std::uintptr_t, Seen> seen;
    bool Mark(int match, std::uintptr_t unit, int hp, double now) {
        if (match != generation) { seen.clear(); generation = match; }
        if (!unit || hp <= 0) { seen.erase(unit); return false; }
        auto& last = seen.try_emplace(unit, Seen{hp, now}).first->second;
        if (hp < last.hp || now < last.since) last.since = now;
        last.hp = hp;
        return now - last.since >= 8.0;
    }
};

// Only the two actual boss units use a capped bar. Adds and champions retain their own rules.
enum class BossBar { None, Primary, Second };
inline BossBar WeaponBar(int players, bool melee, std::uintptr_t target, std::uintptr_t primary, std::uintptr_t second) {
    if (players < 3 || players > 4 || melee || !target) return BossBar::None;
    return target == primary ? BossBar::Primary : target == second ? BossBar::Second : BossBar::None;
}

enum class DamageAuthority { Unverified, Host, AttackerOwner };
enum class EventPath { Unknown, Authoritative, Replicated };
enum class Source { Unknown, DirectPlayer, Grenade, Trap, Environment };
struct Actor {
    bool operator==(const Actor&) const = default;
    std::uintptr_t object = 0;
    std::uint8_t networkSlot = 0xFF;
    int control = -1; // verified on this client: 0 local, 2 remote
};
struct Context {
    std::uint64_t epoch = 0;
    int generation = -1;
    std::uint8_t hostSlot = 0xFF;
    std::uint8_t guestSlot = 0xFF;
    std::uint8_t localSlot = 0xFF;
    std::array<Actor, 4> actors{}; // run order, host first
    bool sessionVerified = false;
    bool actorMappingVerified = false;
    bool damagePolicyAgreed = false;
    DamageAuthority damageAuthority = DamageAuthority::Unverified;
    int players = 2;
    bool HasSeat(int seat) const { return players >= 2 && players <= 4 && seat >= 0 && seat < players; }
    // A thrown blast invalidates its owner's knife-only feat. An unclaimed barrel invalidates everyone's.
    unsigned BossBlastSeats(int thrower) const {
        if (players < 2 || players > 4) return 0;
        return HasSeat(thrower) ? 1u << thrower : (1u << players) - 1;
    }
    int SeatFor(std::uintptr_t object) const {
        if (object && players >= 2 && players <= 4)
            for (int i = 0; i < players; ++i) if (actors[i].object == object) return i;
        return -1;
    }
};
// Both the Nemesis knee check and Frailty look back at the same run seat after a launcher disappears.
inline constexpr auto EmptyRocketTimes() {
    std::array<double, Context{}.actors.size()> times{};
    times.fill(-100.0);
    return times;
}

inline bool Valid(const Context& c) {
    if (!c.sessionVerified || !c.actorMappingVerified || !c.epoch || c.generation < 0 ||
        c.players < 2 || c.players > 4 || c.actors[0].networkSlot != c.hostSlot ||
        c.actors[1].networkSlot != c.guestSlot) return false;
    if (c.damageAuthority != DamageAuthority::Unverified && c.damageAuthority != DamageAuthority::Host &&
        c.damageAuthority != DamageAuthority::AttackerOwner) return false;
    bool local = false;
    for (int i = 0; i < c.players; ++i) {
        const auto& a = c.actors[i];
        if (!a.object || a.networkSlot >= 16 || a.control != (a.networkSlot == c.localSlot ? 0 : 2)) return false;
        for (int j = 0; j < i; ++j)
            if (a.object == c.actors[j].object || a.networkSlot == c.actors[j].networkSlot) return false;
        local |= a.networkSlot == c.localSlot;
    }
    return local;
}
struct Enemy {
    std::uintptr_t object = 0;
    std::uint16_t networkId = 0;
    std::uint64_t ticket = 0;
    bool operator==(const Enemy&) const = default;
};
struct Observation {
    std::uint64_t epoch = 0;
    int generation = -1;
    Enemy enemy{};
    Source source = Source::Unknown;
    std::uintptr_t attacker = 0;
    std::uint8_t attackerSlot = 0xFF;
    bool killed = false;
    // This means the ticket came from a verified event/spawn association, not
    // merely looking up the *current* owner of a reused pointer/network ID.
    bool spawnProvenanceVerified = false;
    // Revalidate both actors/roles against the current live session per event.
    bool liveMappingVerified = false;
};
enum class KillDecision { Eligible, Duplicate, InFlightOrFailed, GuestObserver, SessionMismatch, Untracked, Unattributed };
struct KillResult { KillDecision decision = KillDecision::SessionMismatch; int seat = -1; };
enum class HitDecision { Apply, Duplicate, ObserveOnly, Reject };
struct Hit {
    Observation observation{};
    // A unique native hit identity, not a recyclable pointer, and the path's
    // authority must be independently proven for this specific hook/call.
    std::uint64_t hitId = 0;
    bool hitIdentityVerified = false;
    EventPath path = EventPath::Unknown;
    bool alreadyModified = false;
};
struct HitResult { HitDecision decision = HitDecision::Reject; int seat = -1; };

class Policy {
public:
    explicit Policy(Context context, bool allowConfirmedUnattributed = false)
        : context_(context), valid_(Valid(context)), allowConfirmedUnattributed_(allowConfirmedUnattributed) {}
    bool valid() const { return valid_; }

    // Only the host registers its actual director-created units; no pointer is
    // dereferenced. Tickets may not be reused in this policy's epoch.
    bool Register(const Enemy& enemy) {
        if (!valid_ || context_.localSlot != context_.hostSlot || !enemy.object || !enemy.networkId || !enemy.ticket ||
            live_.size() >= kMaxEnemies || usedTickets_.size() >= kMaxEnemies || usedTickets_.count(enemy.ticket)) return false;
        for (const auto& [ticket, current] : live_) {
            (void)ticket;
            if (current.object == enemy.object || current.networkId == enemy.networkId) return false;
        }
        live_.emplace(enemy.ticket, enemy);
        usedTickets_.insert(enemy.ticket);
        return true;
    }

    bool RetireMissing(const Enemy& enemy) {
        const auto it = live_.find(enemy.ticket);
        if (it == live_.end() || it->second != enemy || kills_.count(enemy.ticket)) return false;
        live_.erase(it);
        return true;
    }

    KillResult InspectKill(const Observation& o) const {
        if (!Session(o)) return {KillDecision::SessionMismatch, -1};
        if (context_.localSlot != context_.hostSlot) return {KillDecision::GuestObserver, -1};
        const int seat = Seat(o);
        if (!o.killed || (seat < 0 && !(allowConfirmedUnattributed_ && o.source == Source::Unknown)))
            return {KillDecision::Unattributed, -1};
        const auto previous = kills_.find(o.enemy.ticket);
        if (previous != kills_.end()) {
            if (!(previous->second.enemy == o.enemy) || previous->second.seat != seat || !o.spawnProvenanceVerified)
                return {KillDecision::Untracked, -1};
            return {previous->second.awarded ? KillDecision::Duplicate : KillDecision::InFlightOrFailed, seat};
        }
        const auto current = live_.find(o.enemy.ticket);
        if (!o.spawnProvenanceVerified || current == live_.end() || !(current->second == o.enemy))
            return {KillDecision::Untracked, -1};
        return {KillDecision::Eligible, seat};
    }

    // Reserve before invoking host RunController so reentrant/repeated events
    // cannot award twice. If the core refuses or an exception occurs, leave it
    // reserved and abort/reconcile; never retry the potentially partial effect.
    bool ReserveKill(const Observation& o) {
        const auto result = InspectKill(o);
        if (result.decision != KillDecision::Eligible) return false;
        return kills_.emplace(o.enemy.ticket, KillReceipt{o.enemy, result.seat, false}).second;
    }
    // Only after the core confirms the tracked kill was counted exactly once.
    bool FinishKill(const Observation& o) {
        const auto result = InspectKill(o);
        if (result.decision != KillDecision::InFlightOrFailed) return false;
        auto it = kills_.find(o.enemy.ticket);
        if (it == kills_.end() || it->second.awarded) return false;
        it->second.awarded = true;
        live_.erase(o.enemy.ticket);
        return true;
    }

    HitResult InspectHit(const Hit& hit) const {
        const auto& o = hit.observation;
        if (!Session(o) || !context_.damagePolicyAgreed || context_.damageAuthority == DamageAuthority::Unverified ||
            !hit.hitId || !hit.hitIdentityVerified ||
            (hit.path != EventPath::Authoritative && hit.path != EventPath::Replicated)) return {};
        const int seat = Seat(o);
        if (seat < 0 || !o.spawnProvenanceVerified || !o.enemy.object || !o.enemy.networkId || !o.enemy.ticket) return {};
        const auto prior = modifiedHits_.find(hit.hitId);
        if (prior != modifiedHits_.end())
            return prior->second.enemy == o.enemy && prior->second.seat == seat ? HitResult{HitDecision::Duplicate, seat} : HitResult{};
        if (hit.alreadyModified) return {HitDecision::ObserveOnly, seat};
        if (context_.localSlot == context_.hostSlot) {
            const auto tracked = live_.find(o.enemy.ticket);
            if (tracked == live_.end() || !(tracked->second == o.enemy)) return {};
        }
        if (hit.path == EventPath::Replicated) return {HitDecision::ObserveOnly, seat};
        const bool ownsPath = context_.damageAuthority == DamageAuthority::Host
                                  ? context_.localSlot == context_.hostSlot
                                  : context_.actors[static_cast<std::size_t>(seat)].networkSlot == context_.localSlot;
        if (!ownsPath) return {HitDecision::ObserveOnly, seat};
        if (modifiedHits_.size() >= kMaxHits) return {};
        return {HitDecision::Apply, seat};
    }

    // Reserve before touching damage, so nested/reentrant hooks cannot apply
    // the modifier twice. A failed mutation must not remove the reservation.
    bool ReserveHit(const Hit& hit) {
        const auto result = InspectHit(hit);
        if (result.decision != HitDecision::Apply) return false;
        return modifiedHits_.emplace(hit.hitId, Completion{hit.observation.enemy, result.seat}).second;
    }

private:
    static constexpr std::size_t kMaxEnemies = 1000;
    static constexpr std::size_t kMaxHits = 65536;
    struct Completion { Enemy enemy{}; int seat = -1; };
    struct KillReceipt { Enemy enemy{}; int seat = -1; bool awarded = false; };
    bool Session(const Observation& o) const {
        return valid_ && o.liveMappingVerified && o.epoch == context_.epoch && o.generation == context_.generation;
    }
    int Seat(const Observation& o) const {
        if (o.source != Source::DirectPlayer || !o.attacker || o.attackerSlot >= 16) return -1;
        for (int i = 0; i < context_.players; ++i)
            if (context_.actors[i].object == o.attacker && context_.actors[i].networkSlot == o.attackerSlot)
                return static_cast<int>(i);
        return -1;
    }
    Context context_{};
    bool valid_ = false;
    bool allowConfirmedUnattributed_ = false;
    std::unordered_map<std::uint64_t, Enemy> live_;
    std::unordered_set<std::uint64_t> usedTickets_;
    std::unordered_map<std::uint64_t, KillReceipt> kills_;
    std::unordered_map<std::uint64_t, Completion> modifiedHits_;
};
}  // namespace rmre5::online_combat
