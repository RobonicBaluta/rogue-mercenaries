#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/bag_reload.h"

using namespace rmre5;

TEST_CASE("Twin Fury's end reloads from the inventory's rounds, never for free", "[bag_reload]") {
    SECTION("no rounds in the inventory: nothing loaded (it was filled for free before)") {
        const auto p = bagreload::FromStacks(10, 50, {});
        CHECK(p.loaded == 0);
    }
    SECTION("enough in one stack: the magazine full, the rest stays") {
        const auto p = bagreload::FromStacks(10, 50, {100});
        CHECK(p.loaded == 40);
        CHECK(p.take == std::vector<int>{40});
    }
    SECTION("too few rounds: what there is goes in") {
        const auto p = bagreload::FromStacks(10, 50, {15});
        CHECK(p.loaded == 15);
        CHECK(p.take == std::vector<int>{15});
    }
    SECTION("several stacks: the smallest gives first and frees its cell") {
        const auto p = bagreload::FromStacks(0, 30, {50, 6, 20});
        CHECK(p.loaded == 30);
        CHECK(p.take == std::vector<int>{4, 6, 20});
    }
    SECTION("a full magazine takes nothing") {
        const auto p = bagreload::FromStacks(50, 50, {100});
        CHECK(p.loaded == 0);
        CHECK(p.take == std::vector<int>{0});
    }
    SECTION("odd counts read from memory are not trusted") {
        const auto p = bagreload::FromStacks(-3, 20, {-5, 8});
        CHECK(p.loaded == 8);
        CHECK(p.take == std::vector<int>{0, 8});
    }
}
