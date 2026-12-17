#pragma once

// Mashing out of a grab the game gives no way out of alone (the New Maps and Arenas workshop, 2026-12-15, "anchor": "mash out,
// about half your health, too slow kills"): the anchor monster's (uEm27) takes the player up for a few seconds, only a partner
// can free them, then it kills. Each press of the button counts once; enough of them before the grip closes and the player is
// free for a share of their health. How long there is, is the game's own clock. No engine here: the adapter gives the button.

#include <algorithm>
#include <cmath>

namespace rm {

class GrabMash {
public:
    GrabMash() = default;
    explicit GrabMash(int presses) : need_(std::max(1, presses)) {}

    /// One look at the button. A press counts as it goes down; held since before the grab it counts only once let go.
    void Look(bool down) {
        if (down && !down_ && looked_) had_ = std::min(need_, had_ + 1);
        down_ = down;
        looked_ = true;
    }
    /// Not looked at for a while (the game paused): what is down after it is no press, as at the start.
    void Rest() { looked_ = false; }
    [[nodiscard]] bool Free() const { return had_ >= need_; }
    [[nodiscard]] int Had() const { return had_; }
    [[nodiscard]] double Share() const { return static_cast<double>(had_) / need_; }

    /// The player's health once out: `hurt` of their most less, never under `least` (the engine's lowest health a standing
    /// player keeps; one already under it keeps theirs). RE5 counts a player at exactly 1 health with no bleed-out under way
    /// as dead (Discord "Anchor Enemy No Escape", 2026-12-17: left at 1, they died as the game's own escape ended).
    static int HealthAfter(int hp, int max, double hurt, int least) {
        return std::max(std::min(hp, least), hp - static_cast<int>(std::lround(std::max(0, max) * hurt)));
    }

private:
    int need_ = 1;
    int had_ = 0;
    bool down_ = false;
    bool looked_ = false;
};

}  // namespace rm
