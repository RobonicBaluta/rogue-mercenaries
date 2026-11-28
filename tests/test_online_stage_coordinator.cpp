#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_stage_coordinator.h"

using namespace rmre5::online_stage;

namespace {
constexpr std::uint64_t kEpoch = 312;
constexpr std::uint8_t kHost = 2;
constexpr std::uint8_t kGuest = 5;

void Prepare(Coordinator& c) {
    REQUIRE(c.Peer({kEpoch, 1, PeerKind::Ready, 0}, kHost) == Result::Applied);
    REQUIRE(c.Peer({kEpoch, 1, PeerKind::Ready, 1}, kGuest) == Result::Applied);
    REQUIRE(c.CanCreateRun());
    REQUIRE(c.Control({kEpoch, 1, ControlKind::RunCreated, -1, 0}, kHost) == Result::Applied);
    REQUIRE(c.Control({kEpoch, 2, ControlKind::LoadoutIssued, 0, 10}, kHost) == Result::Applied);
    REQUIRE(c.Control({kEpoch, 3, ControlKind::LoadoutIssued, 1, 20}, kHost) == Result::Applied);
}
void Fight(Coordinator& c) {
    Prepare(c);
    REQUIRE(c.Peer({kEpoch, 2, PeerKind::LoadoutResult, 0, 10, true}, kHost) == Result::Applied);
    REQUIRE(c.Peer({kEpoch, 2, PeerKind::LoadoutResult, 1, 20, true}, kGuest) == Result::Applied);
    REQUIRE(c.CanSpawn());
}
void Rewards(Coordinator& c) {
    Fight(c);
    REQUIRE(c.Control({kEpoch, 4, ControlKind::ArenaCleared, -1, 0}, kHost) == Result::Applied);
    REQUIRE(c.Peer({kEpoch, 3, PeerKind::ResultsReady, 0}, kHost) == Result::Applied);
    REQUIRE(c.Peer({kEpoch, 3, PeerKind::ResultsReady, 1}, kGuest) == Result::Applied);
    REQUIRE(c.phase() == Phase::Rewards);
}
} // namespace

TEST_CASE("online stage waits for matching loadout acknowledgements before spawning", "[online][online_stage]") {
    Coordinator c(kEpoch, kHost, kGuest);
    CHECK_FALSE(c.CanCreateRun());
    CHECK_FALSE(c.CanSpawn());
    CHECK(c.Control({kEpoch, 1, ControlKind::RunCreated, -1, 0}, kHost) == Result::Rejected);
    const PeerEvent ready{kEpoch, 1, PeerKind::Ready, 0};
    CHECK(c.Peer(ready, kGuest) == Result::Rejected); // cannot impersonate host
    REQUIRE(c.Peer(ready, kHost) == Result::Applied);
    CHECK(c.Peer(ready, kHost) == Result::Duplicate);
    auto altered = ready; altered.accepted = false;
    CHECK(c.Peer(altered, kHost) == Result::Rejected);
    auto staleEpoch = ready; staleEpoch.epoch++;
    CHECK(c.Peer(staleEpoch, kHost) == Result::Rejected);
    CHECK(c.Peer({kEpoch, 2, PeerKind::Ready, 1}, kGuest) == Result::Rejected);
    REQUIRE(c.Peer({kEpoch, 1, PeerKind::Ready, 1}, kGuest) == Result::Applied);
    REQUIRE(c.CanCreateRun());
    CHECK(c.Control({kEpoch, 1, ControlKind::RunCreated, -1, 0}, kGuest) == Result::Rejected);
    REQUIRE(c.Control({kEpoch, 1, ControlKind::RunCreated, -1, 0}, kHost) == Result::Applied);
    CHECK(c.Control({kEpoch, 1, ControlKind::RunCreated, -1, 0}, kHost) == Result::Duplicate);
    CHECK(c.Control({kEpoch, 3, ControlKind::LoadoutIssued, 1, 20}, kHost) == Result::Rejected);
    CHECK(c.Control({kEpoch, 2, ControlKind::LoadoutIssued, 0, UINT64_C(0x100000000)}, kHost) == Result::Rejected);
    REQUIRE(c.Control({kEpoch, 2, ControlKind::LoadoutIssued, 0, 10}, kHost) == Result::Applied);
    REQUIRE(c.Control({kEpoch, 3, ControlKind::LoadoutIssued, 1, 20}, kHost) == Result::Applied);
    CHECK(c.Peer({kEpoch, 2, PeerKind::LoadoutResult, 1, 21, true}, kGuest) == Result::Rejected);
    REQUIRE(c.Peer({kEpoch, 2, PeerKind::LoadoutResult, 0, 10, true}, kHost) == Result::Applied);
    CHECK_FALSE(c.CanSpawn());
    const PeerEvent guestAck{kEpoch, 2, PeerKind::LoadoutResult, 1, 20, true};
    REQUIRE(c.Peer(guestAck, kGuest) == Result::Applied);
    CHECK(c.CanSpawn());
    CHECK(c.Peer(guestAck, kGuest) == Result::Duplicate);
    CHECK(c.Control({kEpoch, 4, ControlKind::ArenaCleared, -1, 0}, kGuest) == Result::Rejected);
}

TEST_CASE("online stage results and both reward deliveries are independently acknowledged", "[online][online_stage]") {
    Coordinator c(kEpoch, kHost, kGuest);
    Rewards(c);
    REQUIRE(c.Peer({kEpoch, 4, PeerKind::RewardChosen, 1, 2, true}, kGuest) == Result::Applied);
    CHECK(c.RewardChosen(1));
    CHECK_FALSE(c.RewardChosen(0));
    CHECK(c.phase() == Phase::Rewards);
    CHECK(c.Control({kEpoch, 5, ControlKind::RewardGrantIssued, 0, 7}, kHost) == Result::Rejected);
    REQUIRE(c.Control({kEpoch, 5, ControlKind::RewardGrantIssued, 1, 8}, kHost) == Result::Applied);
    REQUIRE(c.Peer({kEpoch, 4, PeerKind::RewardChosen, 0, 0, true}, kHost) == Result::Applied);
    CHECK(c.phase() == Phase::RewardDelivery);
    REQUIRE(c.Control({kEpoch, 6, ControlKind::RewardGrantIssued, 0, 7}, kHost) == Result::Applied);
    CHECK(c.GrantPending(0));
    CHECK(c.GrantPending(1));
    const PeerEvent hostAck{kEpoch, 5, PeerKind::RewardGrantResult, 0, 7, true};
    REQUIRE(c.Peer(hostAck, kHost) == Result::Applied);
    CHECK(c.Peer(hostAck, kHost) == Result::Duplicate); // retry while guest is pending
    CHECK_FALSE(c.GrantPending(0));
    CHECK(c.GrantPending(1));
    CHECK(c.phase() == Phase::RewardDelivery);
    CHECK(c.Peer({kEpoch, 5, PeerKind::RewardGrantResult, 1, 7, true}, kGuest) == Result::Rejected);
    const PeerEvent guestAck{kEpoch, 5, PeerKind::RewardGrantResult, 1, 8, true};
    REQUIRE(c.Peer(guestAck, kGuest) == Result::Applied);
    CHECK(c.phase() == Phase::Complete);
    CHECK(c.Peer(guestAck, kGuest) == Result::Duplicate);
    CHECK_FALSE(c.Disconnect(kEpoch, kGuest));
}

TEST_CASE("online stage refusal and disconnection stop all further progress", "[online][online_stage]") {
    SECTION("guest refuses loadout and the same refusal is retryable") {
        Coordinator c(kEpoch, kHost, kGuest);
        Prepare(c);
        const PeerEvent refused{kEpoch, 2, PeerKind::LoadoutResult, 1, 20, false};
        REQUIRE(c.Peer(refused, kGuest) == Result::Applied);
        CHECK(c.phase() == Phase::Aborted);
        CHECK_FALSE(c.CanSpawn());
        CHECK(c.Peer(refused, kGuest) == Result::Duplicate);
        CHECK(c.Peer({kEpoch, 2, PeerKind::LoadoutResult, 0, 10, true}, kHost) == Result::Rejected);
    }
    SECTION("rejected reward stops the stage without claiming rollback") {
        Coordinator c(kEpoch, kHost, kGuest);
        Rewards(c);
        REQUIRE(c.Peer({kEpoch, 4, PeerKind::RewardChosen, 0, 0, true}, kHost) == Result::Applied);
        REQUIRE(c.Peer({kEpoch, 4, PeerKind::RewardChosen, 1, 0, true}, kGuest) == Result::Applied);
        REQUIRE(c.Control({kEpoch, 5, ControlKind::RewardGrantIssued, 0, 7}, kHost) == Result::Applied);
        REQUIRE(c.Control({kEpoch, 6, ControlKind::RewardGrantIssued, 1, 8}, kHost) == Result::Applied);
        REQUIRE(c.Peer({kEpoch, 5, PeerKind::RewardGrantResult, 0, 7, true}, kHost) == Result::Applied);
        const PeerEvent refused{kEpoch, 5, PeerKind::RewardGrantResult, 1, 8, false};
        REQUIRE(c.Peer(refused, kGuest) == Result::Applied);
        CHECK(c.phase() == Phase::Aborted);
        CHECK(c.GrantPending(1)); // never presented as delivered
        CHECK(c.Peer(refused, kGuest) == Result::Duplicate);
    }
    SECTION("disconnect does not need an in-order packet") {
        Coordinator c(kEpoch, kHost, kGuest);
        Fight(c);
        CHECK_FALSE(c.Disconnect(kEpoch + 1, kGuest));
        CHECK_FALSE(c.Disconnect(kEpoch, 9));
        REQUIRE(c.Disconnect(kEpoch, kGuest));
        CHECK(c.phase() == Phase::Aborted);
        CHECK_FALSE(c.CanSpawn());
        CHECK_FALSE(c.Disconnect(kEpoch, kGuest));
        CHECK(c.Control({kEpoch, 4, ControlKind::ArenaCleared, -1, 0}, kHost) == Result::Rejected);
    }
    SECTION("invalid session cannot start") {
        Coordinator c(0, kHost, kHost);
        CHECK(c.phase() == Phase::Aborted);
        CHECK_FALSE(c.CanCreateRun());
    }
}
