#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rmre5::online_survivors {

// RE5 allows a partner to rescue a player on zero HP before the actual die
// action. Only commit a fall on a confirmed death or the couch timeout.
struct Falls {
    std::array<double, 2> at{-1., -1.};
    std::uint8_t mask = 0;

    bool Observe(int seat, int hp, bool died, double now) {
        if (seat < 0 || seat > 1 || hp < 0 || !std::isfinite(now) || (mask & (1u << seat))) return false;
        if (hp > 0 && !died) { at[seat] = -1.; return false; }
        if (at[seat] < 0) at[seat] = now;
        if (!died && now - at[seat] < 60.) return false;
        mask |= static_cast<std::uint8_t>(1u << seat);
        return true;
    }
};

inline int RestoredHp(bool fallen, int saved, int maximum, double fraction) {
    if (maximum <= 0 || !std::isfinite(fraction)) return 0;
    if (fallen) return std::max(1, static_cast<int>(std::lround(maximum * std::clamp(fraction, 0., 1.))));
    return saved > 0 ? std::min(saved, maximum) : 0;
}
} // namespace rmre5::online_survivors
