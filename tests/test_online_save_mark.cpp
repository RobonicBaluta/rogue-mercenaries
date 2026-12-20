// Where an online run's save goes on from (the Online: what broke workshop, 2026-12-20): before an arena, or at the reward of
// one just won. Both PCs go on only from the same point, so it travels as one number.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_run_card.h"
#include "../adapters/re5/src/online_save_mark.h"

using namespace rmre5;

TEST_CASE("a save's mark: the arena it goes on before, or the won arena's reward", "[online][online_save_mark]") {
    CHECK(savemark::Of(3, false) == 3);  // an arena's number, as the lobby and the run card always sent it
    CHECK(savemark::Of(3, true) == 503);
    CHECK(savemark::Of(0, true) == 0);
    CHECK(savemark::Of(500, false) == 0);
    for (int arena = 1; arena < savemark::kWon; ++arena)
        for (const bool won : {false, true}) {
            const int mark = savemark::Of(arena, won);
            REQUIRE(mark <= 999);  // the lobby's three digits
            REQUIRE(savemark::Arena(mark) == arena);
            REQUIRE(savemark::Won(mark) == won);
        }
    CHECK(savemark::Arena(0) == 0);
    CHECK(savemark::Before(3, 503));
    CHECK(savemark::Before(503, 4));
    CHECK_FALSE(savemark::Before(4, 503));
    CHECK_FALSE(savemark::Before(503, 503));
}

TEST_CASE("what the menus say of a save", "[online][online_save_mark]") {
    CHECK(savemark::Label(3) == "ARENA 3");
    CHECK(savemark::Label(503) == "ARENA 3'S REWARD");
    CHECK(savemark::Either(4, 3) == "ARENA 3 OR 4");
    CHECK(savemark::Either(4, 503) == "ARENA 3'S REWARD OR ARENA 4");
    CHECK(savemark::Either(3, 503) == "ARENA 3 OR ARENA 3'S REWARD");
    CHECK(savemark::GoesOn(3) == "starts arena 3 again");
    CHECK(savemark::GoesOn(503) == "goes back to arena 3's reward");
    using namespace online_runcard;
    CHECK(WhatItDoes(Kind::SaveAndLeave, 503) == "Both leave; CONTINUE ONLINE RUN goes back to arena 3's reward.");
}

// Both PCs go on only from the same save: the host writes its own once the guest's card says it has made the same one.
TEST_CASE("the run card carries the won arena's mark to the partner", "[online][online_save_mark]") {
    using namespace online_runcard;
    const online_inventory::Binding guest{1, 0, 0x2222, 0x1111, 77}, host{0, 1, 0x1111, 0x2222, 77};
    Message m;
    m.epoch = 77;
    m.sequence = 4;
    m.kept = static_cast<std::uint16_t>(savemark::Of(7, true));
    Packet wire{};
    REQUIRE(Encode(guest, m, wire));
    Message heard;
    REQUIRE(Decode(host, wire, heard));
    CHECK(heard.kept == savemark::Of(7, true));
    CHECK(heard.kept != savemark::Of(7, false));  // the save before arena 7 is another point
    CHECK(heard.kept != savemark::Of(8, false));
}
