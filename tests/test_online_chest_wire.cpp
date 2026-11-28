#include <catch_amalgamated.hpp>
#include "../adapters/re5/src/online_chest_codec.h"

namespace chest = rmre5::online_chest;

TEST_CASE("Chest requests and owner receipts survive delayed, repeated and reordered packets", "[online][chests]") {
    chest::Exchange owner, host;
    const chest::Binding h{4, 9, 345, 678, 12}, g{9, 4, 678, 345, 12};
    chest::Packet packet{};
    chest::State display, initial{12, 1, 18};
    chest::Request action;
    auto sendState = [&](const chest::State& value) {
        REQUIRE(host.Accept(value));
        REQUIRE(chest::Encode(h, value, packet));
        REQUIRE(chest::Decode(g, packet, display));
        REQUIRE(owner.Accept(display));
    };
    auto sendRequest = [&](const chest::Request& value) {
        REQUIRE(owner.Accept(value));
        REQUIRE(chest::Encode(g, value, packet));
        REQUIRE(chest::Decode(h, packet, action));
        REQUIRE(host.Accept(action));
    };
    sendState(initial);
    const chest::Request open{12, 1, 4};
    CHECK_FALSE(host.Accept(chest::Request{12, 1, 63}));
    sendRequest(open);
    sendRequest(open);
    CHECK_FALSE(host.Accept(chest::Request{12, 1, 1}));
    CHECK_FALSE(host.Accept(chest::Request{12, 2, 1}));
    chest::State grant{12, 2, 18, 16, 1, chest::Outcome::Opened, 0x106, 3, 8, 1};
    sendState(grant);
    sendState(grant);
    auto changed = grant;
    ++changed.revision;
    ++changed.count;
    CHECK_FALSE(owner.Accept(changed));
    changed = grant;
    changed.opened = 0;
    CHECK_FALSE(host.Accept(changed));
    CHECK_FALSE(owner.Accept(chest::Request{12, 2, 0, chest::Kind::Finished}));
    CHECK_FALSE(owner.Accept(initial));
    CHECK_FALSE(owner.Accept(chest::Request{12, 2, 1}));
    CHECK_FALSE(host.Accept(chest::Request{12, 2, 1, chest::Kind::Receipt, 1, 3}));
    CHECK_FALSE(host.Accept(chest::Request{12, 2, 4, chest::Kind::Receipt, 1, 4}));
    const chest::Request report{12, 2, 4, chest::Kind::Receipt, 1, 2};
    sendRequest(report);
    sendRequest(report);
    sendState({12, 3, 18, 16, 2, chest::Outcome::Opened, 0, 0, 11});
    CHECK(owner.state->supplies == 11);
    CHECK_FALSE(owner.Accept(open));
    auto rolledBack = grant;
    rolledBack.revision = 4;
    rolledBack.opened = 0;
    CHECK_FALSE(owner.Accept(rolledBack));
    sendRequest({12, 3, 1});
    sendState({12, 4, 18, 16, 3, chest::Outcome::Locked});
    sendRequest({12, 4, 1});
    sendState({12, 5, 18, 18, 4, chest::Outcome::Opened});
    const chest::Request drained{12, 5, 0, chest::Kind::Finished};
    sendRequest(drained);
    sendRequest(drained);
    CHECK_FALSE(owner.Accept(chest::State{12, 6, 18, 18, 5, chest::Outcome::Opened}));
    sendState({12, 6, 18, 18, 5, chest::Outcome::Finished});
    sendState({12, 6, 18, 18, 5, chest::Outcome::Finished});
    CHECK_FALSE(host.Accept(chest::Request{12, 6, 1}));
    CHECK(owner.state == host.state);
}

TEST_CASE("Chest frames are bound to an arena, role, site and inventory catalog", "[online][chests]") {
    const chest::Binding h{1, 0, 5, 8, 73}, g{0, 1, 8, 5, 73};
    chest::Packet packet{};
    chest::State state;
    chest::Request r;
    REQUIRE(chest::Encode(h, chest::State{73, 1, 1}, packet));
    REQUIRE(chest::Decode(g, packet, state));
    CHECK_FALSE(chest::Decode(h, packet, state));
    CHECK_FALSE(chest::Decode(g, packet, r));
    auto stale = g;
    ++stale.epoch;
    CHECK_FALSE(chest::Decode(stale, packet, state));
    packet[87] = 1;
    CHECK_FALSE(chest::Decode(g, packet, state));
    CHECK_FALSE(chest::Encode(h, chest::State{73, 2, 1, 2}, packet));
    CHECK_FALSE(chest::Encode(h, chest::State{73, 2, 1, 1, 1, chest::Outcome::Locked, 0x106, 1, 8, 1}, packet));
    CHECK_FALSE(chest::Encode(h, chest::State{73, 2, 1, 1, 1, chest::Outcome::Opened, 0x119, 1, 8, 1}, packet));
    CHECK_FALSE(chest::Encode(g, chest::Request{73, 1, 64}, packet));
    CHECK_FALSE(chest::Encode(g, chest::Request{73, 1, 0, chest::Kind::Receipt, 1, 1}, packet));
}
