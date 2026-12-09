#pragma once

#include <array>
#include <cmath>
#include <vector>

// The RUN card's rules and the stuck watch (the user's picks in the Smaller Improvements workshop, 2026-12-09):
// S1 "On the game's pause screen": a RUN card with MOVE ME (to a safe spot nearby), END THIS ARENA (it unlocks after 60 s
//    with no kill and pays for what you killed, without the clear bonus), SAVE AND LEAVE and ABANDON RUN (hold A).
// S2 "It offers the way out": 90 s with enemies left and no kill, no new enemy and no damage either way, or a boss that
//    takes no damage for 2 minutes: a STUCK? card at the bottom (hold Y: MOVE ME, hold X: END THIS ARENA) that goes away
//    after 10 s, or as soon as anything moves again. It never acts by itself.
namespace rmre5::runcard {

using Point = std::array<double, 3>;

inline double Distance(const Point& a, const Point& b) {
    const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

/// MOVE ME's spot: of the map's spawn points (on walkable ground), the nearest to the player with no enemy within `clear`
/// of it and at least `away` from the player (else it would not move them); none clear: the one whose nearest enemy is the
/// farthest. -1 when the map has no point far enough from the player.
inline int SafePoint(const Point& player, const std::vector<Point>& points, const std::vector<Point>& enemies, double away = 150.0,
                     double clear = 600.0) {
    int best = -1, fallback = -1;
    double bestDistance = 0.0, fallbackRoom = -1.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double d = Distance(player, points[i]);
        if (d < away) continue;
        double room = 1e18;  // the nearest enemy to the point
        for (const Point& e : enemies) room = std::min(room, Distance(points[i], e));
        if (room >= clear && (best < 0 || d < bestDistance)) {
            best = static_cast<int>(i);
            bestDistance = d;
        }
        if (room > fallbackRoom) {
            fallback = static_cast<int>(i);
            fallbackRoom = room;
        }
    }
    return best >= 0 ? best : fallback;
}

/// END THIS ARENA opens after this long with no kill (counted from the arena's start before the first kill).
inline constexpr double kEndArenaSeconds = 60.0;

/// Seconds until END THIS ARENA opens (0: open now). `lastKill` the last kill's time, or the arena's start before one.
inline int EndArenaWait(double now, double lastKill) {
    const double left = kEndArenaSeconds - (now - lastKill);
    return left <= 0.0 ? 0 : static_cast<int>(std::ceil(left));
}

/// S2: the stuck watch.
inline constexpr double kStuckSeconds = 90.0;      // with enemies left: no kill, no new enemy, no damage either way
inline constexpr double kBossStuckSeconds = 120.0; // a boss taking no damage
inline constexpr double kOfferSeconds = 10.0;      // the STUCK? card's time on screen

/// What the arena did, read each tick (counts only grow; a change is progress).
struct Progress {
    int kills = 0;
    int spawned = 0;
    double damageDealt = 0.0;  // every player's to the enemies
    double damageTaken = 0.0;  // every player's
    double bossDamage = 0.0;   // the boss's health lost (0 without one)
    int remaining = 0;         // enemies left
    bool boss = false;         // a boss arena with its boss up
};

class StuckWatch {
public:
    enum class Why { None, NoProgress, BossUntouched };

    /// A new arena (or the watch off): everything from now.
    void Reset(double now) {
        seen_ = false;
        moved_ = now;
        bossMoved_ = now;
        offeredAt_ = -1.0;
        why_ = Why::None;
    }

    /// One tick. True while the STUCK? card shows.
    bool Update(const Progress& p, double now) {
        if (!seen_) {
            last_ = p;
            seen_ = true;
            moved_ = bossMoved_ = now;
        }
        const bool progress = p.kills != last_.kills || p.spawned != last_.spawned || p.damageDealt != last_.damageDealt ||
                              p.damageTaken != last_.damageTaken || p.remaining <= 0;
        const bool bossHit = p.bossDamage != last_.bossDamage;
        if (progress) moved_ = now;
        if (bossHit || !p.boss) bossMoved_ = now;
        last_ = p;
        if (offeredAt_ >= 0.0) {
            // It goes as soon as anything moves (the boss hit, for the boss's), or after its time.
            if ((why_ == Why::NoProgress && progress) || (why_ == Why::BossUntouched && bossHit) || now - offeredAt_ >= kOfferSeconds) {
                offeredAt_ = -1.0;
                why_ = Why::None;
                moved_ = now;  // a fresh 90 s before it asks again
                bossMoved_ = now;
            }
            return offeredAt_ >= 0.0;
        }
        if (p.remaining > 0 && now - moved_ >= kStuckSeconds) why_ = Why::NoProgress;
        else if (p.boss && now - bossMoved_ >= kBossStuckSeconds) why_ = Why::BossUntouched;
        if (why_ != Why::None) offeredAt_ = now;
        return offeredAt_ >= 0.0;
    }

    Why why() const { return why_; }
    /// Seconds the card has shown (0 when it doesn't).
    double shownFor(double now) const { return offeredAt_ >= 0.0 ? now - offeredAt_ : 0.0; }
    /// Seconds since the last progress (for the log).
    double still(double now) const { return now - moved_; }

private:
    Progress last_;
    bool seen_ = false;
    double moved_ = 0.0, bossMoved_ = 0.0, offeredAt_ = -1.0;
    Why why_ = Why::None;
};

}  // namespace rmre5::runcard
