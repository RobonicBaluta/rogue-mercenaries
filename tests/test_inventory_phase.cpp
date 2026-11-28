#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/net_probe.h"

TEST_CASE("Inventory exchange covers combat and cleared rewards only", "[online_inventory]") {
    using namespace rmre5::netprobe;
    REQUIRE_FALSE(InventoryAllowedInPhase(ArenaPhase::Ready));
    REQUIRE(InventoryAllowedInPhase(ArenaPhase::Preparing));
    REQUIRE(InventoryAllowedInPhase(ArenaPhase::Active));
    REQUIRE(InventoryAllowedInPhase(ArenaPhase::Cleared));
    REQUIRE_FALSE(InventoryAllowedInPhase(ArenaPhase::Aborted));
    REQUIRE_FALSE(InventoryAllowedInPhase(static_cast<ArenaPhase>(255)));
}

TEST_CASE("Selection exchange covers preparation and active match only", "[online_selection]") {
    using namespace rmre5::netprobe;
    REQUIRE_FALSE(SelectionAllowedInPhase(ArenaPhase::Ready));
    REQUIRE(SelectionAllowedInPhase(ArenaPhase::Preparing));
    REQUIRE(SelectionAllowedInPhase(ArenaPhase::Active));
    REQUIRE_FALSE(SelectionAllowedInPhase(ArenaPhase::Cleared));
    REQUIRE_FALSE(SelectionAllowedInPhase(ArenaPhase::Aborted));
}

TEST_CASE("Reward exchange starts only after arena clear", "[online_reward]") {
    using namespace rmre5::netprobe;
    REQUIRE_FALSE(RewardAllowedInPhase(ArenaPhase::Ready));
    REQUIRE_FALSE(RewardAllowedInPhase(ArenaPhase::Preparing));
    REQUIRE_FALSE(RewardAllowedInPhase(ArenaPhase::Active));
    REQUIRE(RewardAllowedInPhase(ArenaPhase::Cleared));
    REQUIRE_FALSE(RewardAllowedInPhase(ArenaPhase::Aborted));
    REQUIRE_FALSE(RewardAllowedInPhase(static_cast<ArenaPhase>(255)));
}
