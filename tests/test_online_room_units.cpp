// A campaign room's own units (adapters/re5/src/online_room_units.h; desk online-3, the Furnace Facility of 2026-12-20 that
// stayed at "preparing" because two units of the room's own stood in the enemy list).
#include <catch_amalgamated.hpp>

#include <vector>

#include "../adapters/re5/src/online_room_units.h"

using Units = rmre5::online_room::Units;
using List = std::vector<std::uintptr_t>;

namespace {
// What the host's start waits for: every listed unit but the room's own.
int Waits(const Units& room, const List& listed) {
    int count = 0;
    for (const auto unit : listed) count += unit && !room.Own(unit);
    return count;
}
}  // namespace

TEST_CASE("the Furnace's own two units do not hold the start", "[online][room]") {
    Units room;
    CHECK(room.Look(3, true, false, {}).empty());
    CHECK(room.Look(3, true, false, {0xA0, 0xB0}) == List{0xA0, 0xB0});
    CHECK(room.Look(3, true, false, {0xA0, 0xB0}).empty());  // each said once
    CHECK(Waits(room, {0xA0, 0xB0}) == 0);
}

TEST_CASE("a Duo stage's Mercenaries enemies still hold the start", "[online][room]") {
    Units room;
    CHECK(room.Look(3, false, false, {0xA0, 0xB0}).empty());
    CHECK(Waits(room, {0xA0, 0xB0}) == 2);
}

TEST_CASE("an arena's enemies are never the room's own", "[online][room]") {
    Units room;
    room.Look(3, true, false, {0xA0});
    room.Look(3, true, true, {0xA0, 0xC0});  // the arena began: the boss came
    CHECK(room.Own(0xA0));
    CHECK_FALSE(room.Own(0xC0));
    // Between this arena and the next on the same map, its leftovers still hold the next start.
    CHECK(room.Look(3, true, false, {0xA0, 0xC0}).empty());
    CHECK(Waits(room, {0xA0, 0xC0}) == 1);
}

TEST_CASE("a unit that left the list gives its address up, and a new match starts again", "[online][room]") {
    Units room;
    room.Look(3, true, false, {0xA0, 0xB0});
    room.Look(3, true, true, {0xB0});
    CHECK_FALSE(room.Own(0xA0));
    room.Look(3, true, true, {0xA0, 0xB0});  // the arena's new enemy at the same address
    CHECK(Waits(room, {0xA0, 0xB0}) == 1);
    CHECK(room.Look(4, true, false, {0xA0}) == List{0xA0});
    CHECK_FALSE(room.Own(0xB0));
}
