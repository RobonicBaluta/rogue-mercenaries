#pragma once

#include "online_inventory_codec.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace rmre5::online_intermission {

constexpr std::size_t kMaxRows = 10;
constexpr std::size_t kTitleLimit = 36;
constexpr std::size_t kDetailLimit = 56;
constexpr std::size_t kStatusLimit = 72;
constexpr std::size_t kCatalogLimit = 32;
constexpr std::size_t kOwnerLimit = 40;

enum class Phase : std::uint8_t { Shop = 1, Route, Waiting, Chosen, Finished, Unavailable, BossLimit };
inline bool EndsSession(Phase phase) {
    return phase == Phase::Finished || phase == Phase::Unavailable || phase == Phase::BossLimit;
}
enum class Kind : std::uint8_t { Purchase = 1, Reroll, LeaveShop, VoteRoute, ReadyForMap, BuyRewardToken, BuyHeal };
enum class Receipt : std::uint8_t { None, Accepted, Refused };

struct Row {
    Kind kind = Kind::Purchase;
    std::uint8_t choice = 0;
    bool enabled = false;
    std::string title;
    std::string detail;
    std::string catalogId;
    std::uint64_t price = 0;
    std::uint16_t gameItem = 0;
    std::uint16_t quantity = 0;
    bool purchased = false;
    bool operator==(const Row&) const = default;
};

struct View {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint32_t acknowledged = 0;
    Receipt receipt = Receipt::None;
    Phase phase = Phase::Shop;
    std::uint64_t supplies = 0;
    std::string status;
    std::uint8_t count = 0;
    std::array<Row, kMaxRows> rows{};
    std::string owner;
    int destination = -1;  // confirmed physical map when both votes resolve
    double healFraction = 0; // owner's last accepted shop heal, tied to acknowledged
    bool operator==(const View&) const = default;
};

struct Action {
    std::uint64_t epoch = 0;
    std::uint32_t viewRevision = 0;
    std::uint32_t request = 0;
    Kind kind = Kind::Purchase;
    std::uint8_t choice = 0;
    std::uint32_t inventoryRevision = 0;
    online_inventory::Inventory buyerGrid{};
    bool operator==(const Action&) const = default;
};

}  // namespace rmre5::online_intermission
