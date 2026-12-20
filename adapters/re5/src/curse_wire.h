#pragma once

// One player's curses on the wire online (curse_card.h has the card; online_supply.h carries both seats' in the host's
// message). Standard library only.

#include <cstddef>
#include <cstdint>

namespace rmre5::cursecard {

// ---- online: one player's curses on the wire (online_supply.h, the host's message) ----------------------------------------
/// Bit i of `held` is the i-th of the stops' curses (stops.json "curses": the same file on both PCs, the lobby checks it),
/// `fresh` those this arena is the first fight of, `ascension` 1 + the index of Ascension's (0: none), `stop` the ones a "?"
/// stop gave (any other held one has no known source: a save from before the card, a tester's). The first nine travel.
inline constexpr std::size_t kWireCurses = 9;
struct Wire {
    std::uint16_t held = 0, fresh = 0;
    std::uint8_t ascension = 0;
    std::uint16_t stop = 0;
    bool operator==(const Wire&) const = default;
};
inline bool Valid(const Wire& w) {
    constexpr std::uint16_t all = (1u << kWireCurses) - 1u;
    return (w.held & ~all) == 0 && (w.fresh & ~w.held) == 0 && (w.stop & ~w.held) == 0 && w.ascension <= kWireCurses &&
           (w.ascension == 0 || (((w.held >> (w.ascension - 1)) & 1u) != 0 && ((w.stop >> (w.ascension - 1)) & 1u) == 0));
}
/// Four bytes: held in bits 0-8, fresh in 9-17, ascension in 18-21, stop in 22-30.
inline std::uint32_t Pack(const Wire& w) {
    return static_cast<std::uint32_t>(w.held) | (static_cast<std::uint32_t>(w.fresh) << 9) | (static_cast<std::uint32_t>(w.ascension) << 18) |
           (static_cast<std::uint32_t>(w.stop) << 22);
}
inline Wire Unpack(std::uint32_t v) {
    Wire w;
    w.held = static_cast<std::uint16_t>(v & 0x1FFu);
    w.fresh = static_cast<std::uint16_t>((v >> 9) & 0x1FFu);
    w.ascension = static_cast<std::uint8_t>((v >> 18) & 0xFu);
    w.stop = static_cast<std::uint16_t>((v >> 22) & 0x1FFu);
    return w;
}

}  // namespace rmre5::cursecard
