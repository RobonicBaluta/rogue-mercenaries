#pragma once

// A yard's edge (the New Maps and Arenas workshop, 2026-12-15, "edge": "Leave the yard and a three-second count starts. Turn
// round and it stops; otherwise you're put back in the yard."): one fight's yard of a long campaign area (MapDef::area) has no
// walls of its own, so each player is watched. No engine here: the adapter gives the place and moves the player.

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "rm/director.h"

namespace rm {

class YardWatch {
public:
    static constexpr double kSeconds = 3.0;   // to turn round
    static constexpr double kMargin = 100.0;  // a place to be put back to is this far inside (1 m)

    /// One look at a player at `at`. `stands`: on the ground and free (a place to be put back to; a fall or a climb is none).
    /// `dt`: the fight's seconds since the last look (0 while the game is paused).
    void Look(const MapDef::Area& area, const std::array<double, 3>& at, bool stands, double dt) {
        if (area.Holds(at[0], at[1], at[2])) {
            out_ = -1.0;
            if (stands && area.Holds(at[0], at[1], at[2], kMargin)) inside_ = at;
            return;
        }
        out_ = out_ < 0.0 ? 0.0 : std::min(kSeconds, out_ + std::max(0.0, dt));
    }
    /// Nothing to watch (no arena, the player down): the count goes; `Forget` drops the place too (another arena).
    void Rest() { out_ = -1.0; }
    void Forget() { *this = YardWatch{}; }

    [[nodiscard]] bool Outside() const { return out_ >= 0.0; }
    /// The count's seconds left, as it is shown: 3, 2, 1.
    [[nodiscard]] int Count() const { return std::clamp(static_cast<int>(std::ceil(kSeconds - std::max(0.0, out_))), 1, 3); }
    /// The bar's share left, 1 to 0.
    [[nodiscard]] double Left() const { return std::clamp(1.0 - std::max(0.0, out_) / kSeconds, 0.0, 1.0); }
    /// The count is over: the player goes back (asked until the next look finds them inside).
    [[nodiscard]] bool Due() const { return out_ >= kSeconds; }
    /// Where: the last place they stood inside, else the map's start.
    [[nodiscard]] std::array<double, 3> Back(const std::array<double, 3>& start) const { return inside_.value_or(start); }

private:
    double out_ = -1.0;  // seconds outside; below 0: inside
    std::optional<std::array<double, 3>> inside_;
};

}  // namespace rm
