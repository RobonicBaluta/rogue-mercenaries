// An online guest's perks and outfit at work (2026-12-21, the "Online: the next steps" workshop: "the 29 perks and 7 outfits that
// do less online than solo"). The host counts both players' kills and hits, so what they earn is counted there; each player's
// bag, guns and body are their own PC's. The host's own player gets theirs at once; the guest's are counted on for the run and
// sent with every heartbeat (netprobe::ArenaTraits), and the guest's PC gives its player what is new: a heartbeat lost or said
// again changes nothing. No game calls here.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "online_arena_codec.h"

namespace rmre5::online_traits {

/// The host: what the guest has earned this run so far.
class HostTotals {
public:
    /// The run counted (OnlineExperimentalStartup::sittingEpoch): another one starts from nothing, a saved run going on too.
    void At(std::uint64_t run) {
        if (run_ != run) *this = {};
        run_ = run;
    }
    void Item(std::int64_t item, int count) {
        if (item <= 0 || item > 0xFFFF || count <= 0) return;
        const auto id = static_cast<std::uint16_t>(item);
        auto& total = items_[id];
        total = static_cast<std::uint16_t>(total + count);
        recent_.erase(std::remove(recent_.begin(), recent_.end(), id), recent_.end());
        recent_.insert(recent_.begin(), id);
    }
    void Refill() { ++said_.refills; }
    void Reload() { ++said_.reloads; }
    void Grab() { ++said_.grabs; }
    void Bolt(std::uint16_t enemy) {
        ++said_.bolts;
        said_.boltEnemy = enemy;
    }
    /// The heartbeat's block: the items changed last, the counts, the guest's speed (0.1 for +10 percent) and its charge.
    [[nodiscard]] netprobe::ArenaTraits Wire(double speedBonus, bool charged) const {
        netprobe::ArenaTraits out = said_;
        out.count = 0;
        for (const std::uint16_t item : recent_) {
            if (out.count >= netprobe::ArenaTraits::kMax) break;
            out.items[out.count++] = netprobe::ArenaRound{item, items_.at(item)};
        }
        out.moveSpeed = static_cast<std::uint16_t>(
            std::clamp(std::lround((1.0 + (std::isfinite(speedBonus) ? speedBonus : 0.0)) * netprobe::ArenaTraits::kGameSpeed), 100L, 4000L));
        out.charged = charged;
        return out;
    }

private:
    std::uint64_t run_ = 0;
    netprobe::ArenaTraits said_{};
    std::map<std::uint16_t, std::uint16_t> items_;
    std::vector<std::uint16_t> recent_;
};

/// What a heartbeat brought the guest that it had not heard yet.
struct News {
    std::vector<std::pair<std::uint16_t, int>> items;
    int refills = 0, reloads = 0, grabs = 0;
    std::optional<std::uint16_t> bolt;  // the enemy its last bolt went through
    [[nodiscard]] bool Any() const { return !items.empty() || refills || reloads || grabs || bolt; }
};

/// The guest: the totals as last heard. Both PCs count a run from the same start, from nothing, so all the first block says is
/// news too (a heartbeat lost at the start costs nothing).
class GuestHeard {
public:
    News Hear(std::uint64_t run, const netprobe::ArenaTraits& t) {
        if (run_ != run) *this = {};
        run_ = run;
        News news;
        for (std::size_t i = 0; i < t.count && i < netprobe::ArenaTraits::kMax; ++i) {
            if (const int fresh = Fresh(t.items[i].total, items_[t.items[i].item]); fresh > 0) news.items.emplace_back(t.items[i].item, fresh);
        }
        news.refills = Fresh(t.refills, refills_);
        news.reloads = Fresh(t.reloads, reloads_);
        news.grabs = Fresh(t.grabs, grabs_);
        if (Fresh(t.bolts, bolts_) > 0) news.bolt = t.boltEnemy;
        return news;
    }

private:
    // What a count grew by since the last heard, which it then is. It wraps; one behind the last heard (an older heartbeat come
    // late) says nothing, and the newer stays.
    template <class Count>
    static int Fresh(Count total, Count& last) {
        const int fresh = static_cast<Count>(total - last);
        if (fresh > (std::numeric_limits<Count>::max)() / 2) return 0;
        last = total;
        return fresh;
    }
    std::uint64_t run_ = 0;
    std::uint16_t refills_ = 0, reloads_ = 0;
    std::uint8_t grabs_ = 0, bolts_ = 0;
    std::map<std::uint16_t, std::uint16_t> items_;
};

/// The items earned that this PC's player has no room for yet: tried again while an arena runs, in the order they came.
class Owed {
public:
    void Add(std::uint16_t item, int count) {
        if (item == 0 || count <= 0) return;
        for (auto& [id, n] : items_) {
            if (id != item) continue;
            n = std::min(n + count, 999);
            return;
        }
        items_.emplace_back(item, std::min(count, 999));
    }
    /// `give(item, count)` puts what it can in the bag and says how many went; what is left stays owed.
    template <class Give>
    void Deliver(Give&& give) {
        for (auto& [id, n] : items_) n -= std::clamp(static_cast<int>(give(id, n)), 0, n);
        items_.erase(std::remove_if(items_.begin(), items_.end(), [](const auto& i) { return i.second <= 0; }), items_.end());
    }
    [[nodiscard]] bool Any() const { return !items_.empty(); }
    [[nodiscard]] bool Holds(std::uint16_t item) const {
        return std::any_of(items_.begin(), items_.end(), [item](const auto& i) { return i.first == item; });
    }
    [[nodiscard]] const std::vector<std::pair<std::uint16_t, int>>& items() const { return items_; }
    void Clear() { items_.clear(); }

private:
    std::vector<std::pair<std::uint16_t, int>> items_;
};

/// Whose an arena enemy's death is, and whether it is a kill of theirs (split screen's rule: killcredit::KillerSeat and mod.cpp's
/// ReportEnemyDeath). `hit`: the hit that killed it is known: its player's, else its thrower's (a grenade, a bomb), else (a
/// barrel, the stage) the player's who hurt it a moment ago, whose perks fire for it though it is no kill of theirs. No hit: the
/// player's who held it in a move, else the one's who hurt it (a burn, a fall), a kill of theirs. -1: nobody's, no perks.
struct Credit {
    int seat = -1;
    bool kill = false;
    bool operator==(const Credit&) const = default;
};
inline Credit CreditOf(bool hit, int hitter, int thrower, int heldBy, int hurtBy) {
    if (hitter >= 0) return {hitter, true};
    if (thrower >= 0) return {thrower, true};
    if (hit) return {hurtBy, false};
    const int seat = heldBy >= 0 ? heldBy : hurtBy;
    return {seat, seat >= 0};
}

}  // namespace rmre5::online_traits
