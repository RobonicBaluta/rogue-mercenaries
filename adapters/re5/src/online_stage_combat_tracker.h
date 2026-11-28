#pragma once

// Engine-independent association between live native units and director tickets.
// Native addresses and IDs can be recycled after death. Hit completion must
// carry the ticket captured at entry so it can identify the correct lifetime.
#include "online_combat_authority.h"
#include <unordered_map>

namespace rmre5::online_stage_combat {
enum class ClockState { Running, Waiting, Stopped };

class CountdownWatch {
public:
    ClockState Observe(bool recent, double now) {
        if (recent) {
            missingSince_ = -1.0;
            return ClockState::Running;
        }
        if (missingSince_ < 0.0) missingSince_ = now;
        return now - missingSince_ >= 3.0 ? ClockState::Stopped : ClockState::Waiting;
    }

private:
    double missingSince_ = -1.0;
};

// A spawn that fails (refused by the game, not announced to the other player) is dropped and the director tries again after
// kRetrySeconds, as offline drops a class it cannot make; only kLimit failures within kWindowSeconds end the stage (a real
// fault, not a passing one).
class SpawnSetbacks {
public:
    static constexpr int kLimit = 6;
    static constexpr double kWindowSeconds = 30.0, kRetrySeconds = 1.0;
    // Records one failure at `now`; true when the stage must end.
    bool Fail(double now) {
        if (windowStart_ < 0.0 || now - windowStart_ > kWindowSeconds) {
            windowStart_ = now;
            count_ = 0;
        }
        return ++count_ >= kLimit;
    }
    [[nodiscard]] int count() const { return count_; }

private:
    double windowStart_ = -1.0;
    int count_ = 0;
};

enum class Presence { Alive, Dead, Missing, Unknown };
enum class Recovery { Continue, Wait, CountDeath, Replace, Unresolved };

class EnemyWatch {
public:
    Recovery Observe(Presence observed, double now) {
        if (observed == Presence::Alive) {
            unsettled_ = dead_ = missing_ = -1.0;
            return Recovery::Continue;
        }
        if (unsettled_ < 0.0) unsettled_ = now;
        if (observed == Presence::Dead) {
            if (dead_ < 0.0) dead_ = now;
            // Give the native hit callback a chance to assign the kill first.
            if (now - dead_ >= 0.2) return Recovery::CountDeath;
        }
        if (observed == Presence::Missing) {
            if (dead_ >= 0.0) return Recovery::CountDeath;
            if (missing_ < 0.0) missing_ = now;
            if (now - missing_ >= 3.0) return Recovery::Replace;
        } else {
            missing_ = -1.0;
        }
        if (now - unsettled_ >= 12.0) return Recovery::Unresolved;
        return Recovery::Wait;
    }

private:
    double unsettled_ = -1.0;
    double dead_ = -1.0;
    double missing_ = -1.0;
};

class Tracker {
public:
    explicit Tracker(online_combat::Context context, bool allowConfirmedUnattributed = false)
        : policy_(context, allowConfirmedUnattributed) {}
    bool valid() const { return policy_.valid(); }
    bool Add(const online_combat::Enemy& enemy) {
        if (live_.count(enemy.object) || !policy_.Register(enemy)) return false;
        live_.emplace(enemy.object, enemy);
        return true;
    }
    const online_combat::Enemy* Find(std::uintptr_t object) const {
        auto it = live_.find(object);
        return it == live_.end() ? nullptr : &it->second;
    }
    const online_combat::Enemy* FindForHit(std::uintptr_t object, std::uint64_t ticket) const {
        const auto* enemy = Find(object);
        return enemy && enemy->ticket == ticket ? enemy : nullptr;
    }
    std::size_t size() const { return live_.size(); }
    const auto& live() const { return live_; }
    online_combat::KillResult Inspect(const online_combat::Observation& o) const { return policy_.InspectKill(o); }
    bool Reserve(const online_combat::Observation& o) { return policy_.ReserveKill(o); }
    bool Complete(const online_combat::Observation& o) {
        if (!policy_.FinishKill(o)) return false;
        return live_.erase(o.enemy.object) == 1;
    }
    bool RetireMissing(const online_combat::Enemy& enemy) {
        const auto* current = FindForHit(enemy.object, enemy.ticket);
        if (!current || *current != enemy || !policy_.RetireMissing(enemy)) return false;
        return live_.erase(enemy.object) == 1;
    }
private:
    online_combat::Policy policy_;
    std::unordered_map<std::uintptr_t, online_combat::Enemy> live_;
};
} // namespace rmre5::online_stage_combat
