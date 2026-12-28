#pragma once

#include "combat_hud.h"
#include "online_arena_codec.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

namespace rmre5::online_combat {

// Each registered regular Majini starts with a finite non-regenerating health
// pool. Remember disjoint HP ranges removed from this spawn, so nested, delayed
// or repeated callbacks can account for each point at most once.
class DamageCoverage {
public:
    int Observe(int before, int after, int applied) {
        const int lo = std::max(0, after);
        if (before <= lo || before > 32767) return 0;
        // A larger delta than our own subtraction may include damage from another
        // source. Reserve the observed interval without assigning it to this hit.
        const int removed = before - lo;
        int fresh = removed;
        int mergedLo = lo, mergedHi = before;
        auto it = ranges_.begin();
        while (it != ranges_.end() && it->second < mergedLo) ++it;
        const auto first = it;
        while (it != ranges_.end() && it->first <= mergedHi) {
            fresh -= std::max(0, std::min(before, it->second) - std::max(lo, it->first));
            mergedLo = std::min(mergedLo, it->first);
            mergedHi = std::max(mergedHi, it->second);
            ++it;
        }
        it = ranges_.erase(first, it);
        ranges_.insert(it, {mergedLo, mergedHi});
        return combathud::HealthRemoved(before, after, applied) == removed ? fresh : 0;
    }

private:
    std::vector<std::pair<int,int>> ranges_;
};

class PersonalCombatStats {
public:
    void Damage(int amount, double now) {
        if (amount <= 0) return;
        const auto credited = std::min(static_cast<std::uint32_t>(amount), UINT32_MAX - stats_.damageDealt);
        stats_.damageDealt += credited;
        stats_.recentDamage += credited;
        recent_.emplace_back(now, credited);
    }
    // `window`: how long the kill keeps its player's chain going, in seconds: solo's 3.5, or the player's own Lazy Killer's 6
    // (HostSession::SeatChainSeconds, online since 2026-12-28). The next kill goes on with the chain within this one's.
    void Kill(double now, double window = combathud::ChainSeconds) {
        stats_.chain = now - lastKill_ <= window_ ? stats_.chain + 1 : 1;
        stats_.bestChain = std::max(stats_.chain, stats_.bestChain);
        lastKill_ = now;
        window_ = std::clamp(window > 0.0 ? window : combathud::ChainSeconds, 0.5, netprobe::kMostChainMs / 1000.0);
    }
    netprobe::ArenaOffense Snapshot(double now) {
        while (!recent_.empty() && now - recent_.front().first > combathud::DpsWindow) {
            stats_.recentDamage -= recent_.front().second;
            recent_.pop_front();
        }
        auto result = stats_;
        const double remaining = std::clamp(lastKill_ + window_ - now, 0.0, window_);
        result.chainLeftMs = static_cast<std::uint16_t>(std::ceil(1000 * remaining));
        if (!result.chainLeftMs) result.chain = 0;
        return result;
    }

private:
    netprobe::ArenaOffense stats_;
    std::deque<std::pair<double,std::uint32_t>> recent_;
    double lastKill_ = -1.0e9;
    double window_ = combathud::ChainSeconds;
};

// The chain bar's share left on a PC that reads a player's chain from the heartbeat (1 full at a kill, 0 as it ends): the
// heartbeat carries what is left (chainLeftMs), not the player's window (solo's 3.5 s, Lazy Killer's 6 s online since
// 2026-12-28), so the most seen since the live chain's count changed is taken as the full bar, never less than what is left.
// The count is the last live one's (not 0 once this PC's own countdown ran out): a late heartbeat after that, its count back
// with a little left, is the same chain near its end, not a new one (the second read, 2026-12-28).
class ChainBar {
public:
    float Share(const netprobe::ArenaOffense& offense) {
        if (offense.chain == 0) return 0.0f;
        if (offense.chain != liveChain_ || offense.chainLeftMs > fullMs_) fullMs_ = offense.chainLeftMs;
        liveChain_ = offense.chain;
        if (fullMs_ == 0) return 0.0f;
        return std::clamp(static_cast<float>(offense.chainLeftMs) / static_cast<float>(fullMs_), 0.0f, 1.0f);
    }

private:
    std::uint16_t liveChain_ = 0, fullMs_ = 0;
};
} // namespace rmre5::online_combat
