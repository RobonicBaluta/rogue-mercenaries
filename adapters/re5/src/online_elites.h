#pragma once

// Elites online (M11b B6, 2026-11-30, "continue with the online work"): the host's director makes them (economy.json
// "elites": a mini-boss's affix, or an element), its arena changes their health and armor, and its heartbeat lists the
// live ones for the guest's copies (netprobe::ArenaElites): each one's kind as below, its health and an armored one's
// armor as shares of 255. No game memory here.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace rmre5::online_elites {

// An elite's kind on the wire: the elements, then the mini-bosses' affixes; 0 is none.
inline constexpr std::string_view kKinds[] = {"",       "incendiary", "shock", "cryo",         "explosive", "toxic",
                                              "armored", "swift",      "regenerating", "vampiric", "volatile"};
inline constexpr std::uint8_t kLastKind = 10;

inline std::uint8_t KindOf(std::string_view name) {
    for (std::uint8_t k = 1; k <= kLastKind; ++k)
        if (kKinds[k] == name) return k;
    return 0;
}
inline std::string_view NameOf(std::uint8_t kind) { return kind >= 1 && kind <= kLastKind ? kKinds[kind] : std::string_view{}; }

// `left` of `most` in 255ths: 0 only when nothing is left (a sliver still shows as 1).
inline std::uint8_t Share255(double left, double most) {
    if (!(most > 0.0) || !(left > 0.0)) return 0;
    const double share = std::clamp(left / most, 0.0, 1.0);
    return static_cast<std::uint8_t>(std::clamp<long>(std::lround(share * 255.0), 1, 255));
}

// The health a mini-boss's tag shows and its log lines say, 0..1 (2026-12-10, the 9 Dec tester logs: lobby 243754637611098's
// guest logged "health 0" for both of its copies, the one that lived two and a half minutes too). The host alone sets a
// mini-boss's health (3000 for a Majini), so a guest's copy keeps the game's 1000 of a plain one: a copy shows the share
// the host's heartbeat last carried, never its own; this machine's own elite shows its own health.
inline float ShownHealth(bool copy, int hp, int max, std::uint8_t hostShare255) {
    if (copy) return static_cast<float>(hostShare255) / 255.0f;
    if (max <= 0 || hp <= 0) return 0.0f;
    return std::clamp(static_cast<float>(hp) / static_cast<float>(max), 0.0f, 1.0f);
}

}  // namespace rmre5::online_elites
