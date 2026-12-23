#pragma once

// The game's ground items as sItem's lookup kFnItemFromHandle (0x007BEA20) answers them: not the item's unit but its ground
// part, `lea eax, [esi + 0x1A80]` at 0x007BEA8E, whose id is at +0x76 and count at +0x78. Where the item stands is its unit's
// place (re5::off::kUnitPosition, +0x30); the part's own +0x30 is something else, mostly 0. Read there, every hourglass taken
// online was "at 0 0 0", so the host took each later one for the first one taken and the partner's copy never went (2026-12-23,
// desk mission-hourglass-online). No engine: the memory is read through the caller's `read(address, float&) -> bool`.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rmre5::ground_item {

constexpr std::size_t kPart = 0x1A80;  // the unit's ground part: what kFnItemFromHandle answers
constexpr std::size_t kId = 0x76;      // uint16, of the part
constexpr std::size_t kCount = 0x78;   // int32, of the part (-1: the item record's pickup amount)
constexpr std::size_t kPlace = 0x30;   // float x, y, z, of a unit (re5::off::kUnitPosition): the item's and a player's
constexpr float kFarthest = 1.0e7f;    // no map reaches so far (online_bonus's messages refuse a place beyond it)

/// The unit whose ground part `part` is (0 for none).
constexpr std::uintptr_t Unit(std::uintptr_t part) { return part >= kPart ? part - kPart : 0; }

/// Where `unit` stands; nullopt when it cannot be read or is no place on a map.
template <class Read>
std::optional<std::array<float, 3>> PlaceOf(std::uintptr_t unit, Read&& read) {
    if (!unit) return std::nullopt;
    std::array<float, 3> at{};
    for (std::size_t k = 0; k < 3; ++k) {
        if (!read(unit + kPlace + k * 4, at[k]) || !std::isfinite(at[k]) || std::fabs(at[k]) > kFarthest) return std::nullopt;
    }
    return at;
}

/// Where the item whose ground part is `part` stands.
template <class Read>
std::optional<std::array<float, 3>> Place(std::uintptr_t part, Read&& read) {
    return PlaceOf(Unit(part), read);
}

/// Where an item `player` picked up stood: its own place, else where the player stands (the game offers the pickup within a
/// couple of metres), else 0 0 0. Always a place the online messages carry. `own`: it was the item's own.
template <class Read>
std::array<float, 3> PickedFrom(std::uintptr_t part, std::uintptr_t player, Read&& read, bool* own = nullptr) {
    const auto item = Place(part, read);
    if (own) *own = item.has_value();
    if (item) return *item;
    return PlaceOf(player, read).value_or(std::array<float, 3>{});
}

}  // namespace rmre5::ground_item
