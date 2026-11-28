#pragma once

// Host-side accounting for one bounded online arena. The caller owns all game
// objects, checks the current match/session generation before using their
// addresses, and handles network announcements and resource availability.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace rmre5::online_arena {

enum class Phase { Inactive, Active, Cleared, Aborted };

struct Enemy {
    std::uintptr_t object = 0;
    std::uint16_t networkId = 0;
    std::uint64_t ticket = 0;  // Director spawn ticket, unique within this arena.
};

class Tracker {
public:
    bool Begin(int budget, int maxAlive) {
        if (phase_ != Phase::Inactive || budget <= 0 || maxAlive <= 0) return false;
        budget_ = budget;
        maxAlive_ = maxAlive;
        phase_ = Phase::Active;
        return true;
    }

    // Called only after the real spawn and announcement have succeeded. Reject
    // duplicate live pointers, IDs and tickets: each identifies one live unit.
    bool Spawned(Enemy enemy) {
        if (phase_ != Phase::Active || !enemy.object || !enemy.networkId || !enemy.ticket ||
            spawned_ >= budget_ || live_.size() >= static_cast<std::size_t>(maxAlive_) ||
            live_.find(enemy.object) != live_.end() || usedTickets_.find(enemy.ticket) != usedTickets_.end()) return false;
        for (const auto& entry : live_) {
            if (entry.second.networkId == enemy.networkId) return false;
        }
        live_.emplace(enemy.object, enemy);
        usedTickets_.insert(enemy.ticket);
        ++spawned_;
        return true;
    }

    // The adapter can retrieve the ticket from a damage event's object, but must
    // also validate the currently observed network ID before calling Died.
    std::optional<Enemy> Find(std::uintptr_t object) const {
        const auto it = live_.find(object);
        return it == live_.end() ? std::nullopt : std::optional<Enemy>(it->second);
    }

    bool Died(Enemy enemy) {
        if (phase_ != Phase::Active) return false;
        const auto it = live_.find(enemy.object);
        if (it == live_.end() || !enemy.networkId || !enemy.ticket ||
            it->second.networkId != enemy.networkId || it->second.ticket != enemy.ticket) return false;
        live_.erase(it);
        ++kills_;
        if (kills_ == budget_) phase_ = Phase::Cleared;
        return true;
    }

    bool Abort() {
        if (phase_ != Phase::Active) return false;
        phase_ = Phase::Aborted;
        return true;
    }

    // Reset forgets non-owning addresses; it never deletes game objects. The
    // caller must stop native gate/timer overrides and handle surviving units.
    void Reset() {
        phase_ = Phase::Inactive;
        budget_ = maxAlive_ = spawned_ = kills_ = 0;
        live_.clear();
        usedTickets_.clear();
    }

    Phase phase() const { return phase_; }
    bool Running() const { return phase_ == Phase::Active; }
    int budget() const { return budget_; }
    int spawned() const { return spawned_; }
    int kills() const { return kills_; }
    int remaining() const { return budget_ - kills_; }
    std::size_t alive() const { return live_.size(); }
    const std::unordered_map<std::uintptr_t, Enemy>& live() const { return live_; }

private:
    Phase phase_ = Phase::Inactive;
    int budget_ = 0;
    int maxAlive_ = 0;
    int spawned_ = 0;
    int kills_ = 0;
    std::unordered_map<std::uintptr_t, Enemy> live_;
    std::unordered_set<std::uint64_t> usedTickets_;
};

}  // namespace rmre5::online_arena
