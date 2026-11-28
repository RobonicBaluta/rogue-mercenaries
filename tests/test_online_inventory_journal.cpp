#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_inventory_journal.h"

using namespace rmre5::online_inventory;

TEST_CASE("Inventory journal never reapplies committed or partial commands", "[online][online_inventory_journal]") {
    Journal journal;
    Inventory desired{};
    desired[0] = {0x0201, 15, 0, 0, false};
    CHECK_FALSE(journal.Begin(0, 1, desired));
    CHECK_FALSE(journal.Begin(1, 0, desired));
    REQUIRE(journal.Begin(1, 1, desired));
    CHECK(journal.Find(1, 1) == JournalStatus::InFlight);
    CHECK(journal.Matches(1, 1, desired));
    auto changed = desired;
    changed[0].count++;
    CHECK_FALSE(journal.Matches(1, 1, changed));
    CHECK_FALSE(journal.Begin(1, 1, desired));
    REQUIRE(journal.Finish(1, 1, false));
    CHECK(journal.Find(1, 1) == JournalStatus::Failed);
    CHECK_FALSE(journal.Finish(1, 1, true));
    CHECK_FALSE(journal.Begin(1, 1, desired));
    REQUIRE(journal.Begin(1, 2, desired));
    REQUIRE(journal.Finish(1, 2, true));
    CHECK(journal.Find(1, 2) == JournalStatus::Applied);
    CHECK_FALSE(journal.Begin(1, 2, desired));
    CHECK(journal.Find(2, 1) == JournalStatus::Missing);
}

TEST_CASE("Inventory journal refuses overflow instead of forgetting identities", "[online][online_inventory_journal]") {
    Journal journal;
    Inventory target{};
    for (std::size_t i = 0; i < Journal::kCapacity; ++i) REQUIRE(journal.Begin(42, static_cast<std::uint32_t>(i + 1), target));
    CHECK(journal.Full());
    CHECK_FALSE(journal.Begin(42, 1000, target));
    CHECK(journal.Find(42, 1) == JournalStatus::InFlight);
}
