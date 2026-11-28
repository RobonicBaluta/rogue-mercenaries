#pragma once

// Pure state for the first experimental online wave. Spawn selection, network
// messages, match/session identity, and safe unit cleanup belong to the caller.
// All methods are called on one game thread; object addresses are non-owning.
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace rmre5::online_wave {

enum class Phase { Inactive, Spawning, Active, Clear, Aborted };

struct Enemy {
    std::uintptr_t object = 0;
    std::uint16_t networkId = 0;

    bool Valid() const { return object != 0 && networkId != 0; }
};

struct LiveEnemy {
    Enemy enemy;
    // A monotonically assigned local ticket distinguishes reused pointers and IDs.
    // Callers must associate the actual observed death with this spawn, and also
    // validate their match/session generation before dereferencing game objects.
    std::uint64_t ticket = 0;
};

class Controller {
public:
    static constexpr int kTotal = 3;
    static constexpr double kDefaultTimeoutSeconds = 120.0;

    // Begins a fresh wave after Reset(). Invalid clocks and timeouts are refused.
    bool Begin(double now, double timeoutSeconds = kDefaultTimeoutSeconds) {
        if (phase_ != Phase::Inactive || !ValidTime(now) || !std::isfinite(timeoutSeconds) ||
            timeoutSeconds <= 0.0 || now > std::numeric_limits<double>::max() - timeoutSeconds) return false;
        deadline_ = now + timeoutSeconds;
        lastNow_ = now;
        phase_ = Phase::Spawning;
        return true;
    }

    // Aborts on timeout or a bad/backwards clock. A caller should Tick even while
    // waiting for a spawn or death. Terminal and inactive states stay unchanged.
    void Tick(double now) {
        if (!Running()) return;
        if (!ValidTime(now) || now < lastNow_ || now >= deadline_) {
            phase_ = Phase::Aborted;
            return;
        }
        lastNow_ = now;
    }

    // Call only after the real director spawn succeeds and has a nonzero network
    // ID. Failure or a rejected announcement must be handled by the caller.
    std::optional<std::uint64_t> Spawned(Enemy enemy, double now) {
        Tick(now);
        if (phase_ != Phase::Spawning || !enemy.Valid() || spawned_ >= kTotal || nextTicket_ == 0) return std::nullopt;
        const auto ticket = nextTicket_++;
        live_ = LiveEnemy{enemy, ticket};
        ++spawned_;
        phase_ = Phase::Active;
        return ticket;
    }

    // Count a death once, only for the exact current spawn and ticket. Duplicate,
    // stale, unknown and invalid reports cannot advance the wave.
    bool Died(Enemy enemy, std::uint64_t ticket, double now) {
        Tick(now);
        if (phase_ != Phase::Active || !live_ || !enemy.Valid() || ticket == 0 ||
            live_->ticket != ticket || live_->enemy.object != enemy.object ||
            live_->enemy.networkId != enemy.networkId) return false;
        live_.reset();
        ++kills_;
        phase_ = kills_ == kTotal ? Phase::Clear : Phase::Spawning;
        return true;
    }

    bool Abort() {
        if (!Running()) return false;
        phase_ = Phase::Aborted;
        return true;
    }

    // The caller must stop or otherwise safely handle any live game unit before
    // resetting. Tickets are deliberately not recycled across resets.
    void Reset() {
        phase_ = Phase::Inactive;
        live_.reset();
        spawned_ = kills_ = 0;
        deadline_ = lastNow_ = 0.0;
    }

    Phase phase() const { return phase_; }
    bool Running() const { return phase_ == Phase::Spawning || phase_ == Phase::Active; }
    int spawned() const { return spawned_; }
    int kills() const { return kills_; }
    int remaining() const { return kTotal - kills_; }
    const std::optional<LiveEnemy>& live() const { return live_; }

private:
    static bool ValidTime(double value) { return std::isfinite(value) && value >= 0.0; }

    Phase phase_ = Phase::Inactive;
    int spawned_ = 0;
    int kills_ = 0;
    std::uint64_t nextTicket_ = 1;
    double deadline_ = 0.0;
    double lastNow_ = 0.0;
    std::optional<LiveEnemy> live_;
};

}  // namespace rmre5::online_wave
