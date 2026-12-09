#pragma once

#include <string>
#include <vector>

// Rows with a value (the user's pick in the Smaller Improvements workshop, 2026-12-09, U4 "Arrows"): the value sits between
// two arrows at the row's right end ("◀ LARGE ▶"), left and right change it (the D-pad, the arrow keys, or a click on an
// arrow), A still steps on, and the help lists every value. MOD SETTINGS' SNIPER AIM, MENU TEXT, LEADERBOARDS and TOP
// RIGHT TEXT go round; RUN LENGTH's ASCENSION stops at OFF and at the highest open.
namespace rmre5::valuerows {

/// One step of a value that goes round: `step` -1 (left) or +1 (right, or A), `count` values.
inline int Step(int now, int step, int count) {
    if (count <= 0) return 0;
    const int next = (now + step) % count;
    return next < 0 ? next + count : next;
}

/// The help's line with every value: "Left and right: STANDARD, LARGE or EXTRA LARGE."
inline std::string Choices(const std::vector<std::string>& values) {
    std::string line = "Left and right: ";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) line += i + 1 == values.size() ? " or " : ", ";
        line += values[i];
    }
    return line + ".";
}

}  // namespace rmre5::valuerows
