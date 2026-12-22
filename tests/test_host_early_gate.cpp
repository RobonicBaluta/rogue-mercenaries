#include "../adapters/re5/src/host_early_gate.h"

#include <catch_amalgamated.hpp>

using rmre5::host::earlygate::State;

TEST_CASE("Early online spawn gate is explicitly armed and stage scoped", "[host_early_gate]") {
    State gate;
    REQUIRE_FALSE(gate.Setup(10, 400, true));
    REQUIRE_FALSE(gate.Active(11));
    gate.Arm(100, 0);
    REQUIRE_FALSE(gate.Setup(200, 401, true));
    REQUIRE_FALSE(gate.Setup(201, 400, true)); // previous setup consumed intent
    gate.Arm(300, 0);
    REQUIRE_FALSE(gate.Setup(301, 400, false));
    REQUIRE_FALSE(gate.Active(302));
    gate.Arm(400, 0);
    REQUIRE(gate.Setup(401, 400, true));
    REQUIRE(gate.Active(402));
    gate.Cancel();
    REQUIRE_FALSE(gate.Active(403));
    REQUIRE_FALSE(gate.Setup(404, 400, true));
}

TEST_CASE("Early online spawn gate expires without extending", "[host_early_gate]") {
    State gate;
    gate.Arm(1000, 0);
    REQUIRE_FALSE(gate.Setup(1000 + State::kIntentLifetimeMs, 400, true));
    gate.Arm(2000, 0);
    REQUIRE(gate.Setup(2001, 400, true));
    REQUIRE(gate.Active(2001 + State::kGateLifetimeMs - 1));
    REQUIRE_FALSE(gate.Active(2001 + State::kGateLifetimeMs));
    REQUIRE_FALSE(gate.Active(2001 + State::kGateLifetimeMs + 1));
}

TEST_CASE("Early online spawn gate handles Win32 tick wrap", "[host_early_gate]") {
    State gate;
    gate.Arm(0xFFFFFF00u, 0);
    REQUIRE(gate.Setup(0x00000010u, 400, true));
    REQUIRE(gate.Active(0x00000100u));
    REQUIRE_FALSE(gate.Active(0x00000010u + State::kGateLifetimeMs));
}

TEST_CASE("Rogue host intent follows native setups rather than the short gate", "[host_early_gate]") {
    State gate;
    CHECK_FALSE(gate.MatchIntent());
    gate.Arm(100, 0);
    CHECK_FALSE(gate.MatchIntent()); // selecting Host alone is not a match
    REQUIRE(gate.Setup(101, 400, true));
    REQUIRE(gate.MatchIntent());
    gate.Cancel(); // normal handoff to the confirmed arena
    CHECK_FALSE(gate.Active(102));
    CHECK(gate.MatchIntent());

    // A later ordinary Mercenaries setup replaces the old marker.
    REQUIRE_FALSE(gate.Setup(103, 400, true));
    CHECK_FALSE(gate.MatchIntent());
    gate.Arm(200, 0);
    REQUIRE(gate.Setup(201, 400, true));
    CHECK_FALSE(gate.Active(201 + State::kGateLifetimeMs));
    CHECK(gate.MatchIntent()); // gate timeout is not a match teardown
    gate.ResetMatch();
    CHECK_FALSE(gate.MatchIntent());
    CHECK_FALSE(gate.Active(202 + State::kGateLifetimeMs));
}

TEST_CASE("Rogue host intent is never inherited by failed setup or reset", "[host_early_gate]") {
    State gate;
    gate.Arm(1, 0);
    REQUIRE(gate.Setup(2, 400, true));
    gate.Arm(3, 0);
    CHECK_FALSE(gate.Setup(4, 401, true));
    CHECK_FALSE(gate.MatchIntent()); // unsupported stage consumes request
    gate.Arm(5, 0);
    CHECK_FALSE(gate.Setup(6, 400, false));
    CHECK_FALSE(gate.MatchIntent()); // unavailable director or non-host
    gate.Arm(7, 0);
    CHECK_FALSE(gate.Setup(7 + State::kIntentLifetimeMs, 400, true));
    CHECK_FALSE(gate.MatchIntent()); // expired lobby request
    gate.Arm(8, 0);
    gate.ResetMatch();
    CHECK_FALSE(gate.Setup(9, 400, true)); // no old arm survives teardown
    CHECK_FALSE(gate.MatchIntent());
}

TEST_CASE("The host gates only its requested arena and reads back the native stage", "[host_early_gate]") {
    State gate;
    gate.Arm(1, 1);
    CHECK_FALSE(gate.Setup(2, 400, true));
    CHECK(gate.StageKey(400) == -1);
    gate.Arm(3, 1);
    REQUIRE(gate.Setup(4, 401, true));
    CHECK(gate.StageKey(401) == 1);
    CHECK(gate.StageKey(400) == -1);
    CHECK(gate.StageKey(-1) == -1);
    gate.Cancel(); // short spawn gate handed off
    CHECK(gate.StageKey(401) == 1);
    gate.Arm(5, 0);
    CHECK(gate.StageKey(401) == -1);
    REQUIRE(gate.Setup(6, 400, true));
    CHECK(gate.StageKey(400) == 0);
    gate.Arm(7, 8);  // row 8: no Duo stage
    CHECK_FALSE(gate.Setup(8, 408, true));
    CHECK(gate.StageKey(408) == -1);
}

TEST_CASE("Guest stage identity belongs to one managed native setup", "[host_early_gate]") {
    State gate;
    CHECK_FALSE(gate.Setup(1, 401, false, true));
    CHECK_FALSE(gate.MatchIntent());
    CHECK(gate.StageKey(401) == 1);
    CHECK(gate.StageKey(400) == -1);
    CHECK_FALSE(gate.Setup(2, 401, false)); // ordinary Mercenaries replaced this session
    CHECK(gate.StageKey(401) == -1);
    CHECK_FALSE(gate.Setup(3, 400, false, true));
    REQUIRE(gate.StageKey(400) == 0);
    gate.ResetMatch();
    CHECK(gate.StageKey(400) == -1);
    CHECK_FALSE(gate.Setup(4, 407, false, true));
    CHECK(gate.StageKey(407) == 7);
    CHECK_FALSE(gate.Setup(5, 408, false, true));
    CHECK(gate.StageKey(408) == -1);
}
