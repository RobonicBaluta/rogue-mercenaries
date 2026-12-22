// Which of the run's guns each gun record is after the game's item box screen (box_guns.h): a tester's Striker went into the
// storage beside a plain Jail Breaker of the same item and would have come back plain (Discord 1584656777176289382).
#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../adapters/re5/src/box_guns.h"

using rmre5::boxguns::HigherLevels;
using rmre5::boxguns::Match;
using rmre5::boxguns::Record;
using rmre5::boxguns::StorageLevels;

namespace {

constexpr std::uint32_t kJailBreaker = 0x0117, kHandgun = 0x0110;

Record Grid(int place, std::uint32_t item, int count, std::uint32_t levels, std::string gun = {}) {
    return Record{true, place, item, count, {levels, 0}, std::move(gun)};
}
Record Storage(int place, std::uint32_t item, int count, std::uint32_t levels, std::string gun = {}) {
    return Record{false, place, item, count, {levels, 0}, std::move(gun)};
}

}  // namespace

TEST_CASE("a gun put in the storage keeps which gun it is", "[boxguns]") {
    // Their 21:15:38 screen: the plain Jail Breaker (w39) in cell 6, the Striker (w23) in cell 8, the handgun already stored.
    const std::vector<Record> before = {
        Grid(6, kJailBreaker, 5, 0x00000100, "w39"),
        Grid(8, kJailBreaker, 14, 0x01010100, "w23"),
        Storage(2, kHandgun, 10, 0x00070107, "w1"),
    };
    // 21:15:52: cell 6 as it was, a First Aid Spray in cell 8, the Striker in the storage with its levels in the storage's layout.
    const std::vector<Record> after = {
        Grid(6, kJailBreaker, 5, 0x00000100),
        Storage(2, kHandgun, 10, 0x00070107),
        Storage(5, kJailBreaker, 14, 0x00010100),
    };
    CHECK(Match(before, after) == std::vector<std::string>{"w39", "w1", "w23"});
}

TEST_CASE("a stored gun taken out is the gun that went in, not the plain one first", "[boxguns]") {
    const std::vector<Record> before = {
        Grid(6, kJailBreaker, 5, 0x00000100, "w39"),
        Storage(4, kJailBreaker, 14, 0x00010100, "w23"),
    };
    // The Striker into the empty cell 2 (a grid record of its own), the plain one where it was.
    const std::vector<Record> after = {
        Grid(2, kJailBreaker, 14, 0x00010100),
        Grid(6, kJailBreaker, 5, 0x00000100),
    };
    CHECK(Match(before, after) == std::vector<std::string>{"w23", "w39"});
}

TEST_CASE("a gun swapped with a stored one of its item takes the stored one's identity", "[boxguns]") {
    // The same rounds on both: only the levels tell the record in cell 6 changed.
    const std::vector<Record> before = {
        Grid(6, kJailBreaker, 5, 0x00000100, "w39"),
        Storage(0, kJailBreaker, 5, 0x00010100, "w23"),
    };
    const std::vector<Record> after = {
        Grid(6, kJailBreaker, 5, 0x00010100),
        Storage(0, kJailBreaker, 5, 0x00000000),
    };
    CHECK(Match(before, after) == std::vector<std::string>{"w23", "w39"});
}

TEST_CASE("a gun given to the partner is never the stored one that left", "[boxguns]") {
    // The plain one stored from ORGANIZE (no levels kept), the Striker in cell 8 with the same rounds. In the screen the plain
    // one comes out into cell 2 and the Striker goes to the partner: its record (no levels either) is the storage's first.
    const std::vector<Record> before = {
        Storage(0, kJailBreaker, 5, 0x00000000, "w39"),
        Grid(8, kJailBreaker, 5, 0x01010100, "w23"),
    };
    Record given = Storage(0, kJailBreaker, 5, 0x00000000);
    given.partner = true;
    const std::vector<Record> after = {Grid(2, kJailBreaker, 5, 0x00000000), given};
    CHECK(Match(before, after) == std::vector<std::string>{"w39", "w23"});
}

TEST_CASE("records the screen did not touch stay what they were", "[boxguns]") {
    const std::vector<Record> before = {
        Grid(0, kJailBreaker, 14, 0x01010100, "w23"),
        Grid(6, kJailBreaker, 5, 0x00000100, "w39"),
        Storage(0, kJailBreaker, 9, 0x00000000, ""),  // stored before the storage kept its guns
    };
    // The two moved between cells keep their grid records (the place is the record's, not the cell's).
    const std::vector<Record> after = {
        Storage(0, kJailBreaker, 9, 0x00000000),
        Grid(6, kJailBreaker, 5, 0x00000100),
        Grid(0, kJailBreaker, 14, 0x01010100),
    };
    CHECK(Match(before, after) == std::vector<std::string>{"", "w39", "w23"});
}

TEST_CASE("a record sold in the screen leaves the others as they were", "[boxguns]") {
    const std::vector<Record> before = {
        Grid(6, kJailBreaker, 5, 0x00000100, "w39"),
        Grid(8, kJailBreaker, 14, 0x01010100, "w23"),
    };
    const std::vector<Record> after = {Grid(8, kJailBreaker, 14, 0x01010100)};
    CHECK(Match(before, after) == std::vector<std::string>{"w23"});
}

TEST_CASE("a record of another item is never matched", "[boxguns]") {
    const std::vector<Record> before = {Grid(0, kHandgun, 10, 0, "w1")};
    const std::vector<Record> after = {Grid(0, kJailBreaker, 10, 0)};
    CHECK(Match(before, after) == std::vector<std::string>{""});
}

TEST_CASE("a storage record's levels are its bytes 4 to 11", "[boxguns]") {
    // Their stored Striker: 0117 x14 [00010100 00000000].
    const std::array<std::uint8_t, 12> striker = {0x17, 0x01, 14, 0, 0x00, 0x01, 0x01, 0x00, 0, 0, 0, 0};
    CHECK(StorageLevels(striker) == std::array<std::uint32_t, 2>{0x00010100u, 0u});
    const std::array<std::uint8_t, 12> handgun = {0x10, 0x01, 10, 0, 0x07, 0x01, 0x07, 0x00, 0x02, 0, 0, 0};
    CHECK(StorageLevels(handgun) == std::array<std::uint32_t, 2>{0x00070107u, 0x00000002u});
}

TEST_CASE("a gun back from the storage keeps the run's levels", "[boxguns]") {
    // The Striker's fire speed level (01010100 -> 00010100) is the run's again.
    CHECK(HigherLevels({0x00010100u, 0u}, {0x01010100u, 0u}) == std::array<std::uint32_t, 2>{0x01010100u, 0u});
    // Nothing is lowered, and a level the record has above the run's stays.
    CHECK(HigherLevels({0x07010107u, 0x00020000u}, {0x07000107u, 0u}) == std::array<std::uint32_t, 2>{0x07010107u, 0x00020000u});
    CHECK(HigherLevels({0u, 0u}, {0u, 0u}) == std::array<std::uint32_t, 2>{0u, 0u});
}
