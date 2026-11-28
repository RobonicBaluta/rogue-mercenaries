#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_stage_ui_host.h"

using namespace rmre5::online_stage_ui;

namespace {
struct FakeGateway final : HostGateway {
    Model* owned = nullptr;
    bool otherUiOpen = false;
    bool refuseClose = false;
    int opens = 0, closes = 0, refreshes = 0;
    bool TryOpen(Model* model) override {
        if (otherUiOpen || owned) return false;
        owned = model; ++opens; return true;
    }
    bool IsOwned(const Model* model) const override { return owned == model; }
    bool Close(Model* model) override {
        if (refuseClose || owned != model) return false;
        owned = nullptr; ++closes; return true;
    }
    void Refresh() override { ++refreshes; }
};
}

TEST_CASE("Online UI host defers opening and never replaces another screen", "[online][online_stage_ui]") {
    HostCoordinator host;
    FakeGateway gateway;
    CHECK_FALSE(host.RequestOpen());
    REQUIRE(host.ViewModel().BeginResults(1, 0, 2, "CLEARED"));
    REQUIRE(host.RequestOpen());
    CHECK(host.SuppressNormalUi());
    CHECK(gateway.opens == 0);
    gateway.otherUiOpen = true;
    CHECK(host.Service(gateway) == HostStatus::WaitingForScreen);
    CHECK(gateway.opens == 0);
    CHECK(host.SuppressNormalUi());
    gateway.otherUiOpen = false;
    CHECK(host.Service(gateway) == HostStatus::Open);
    CHECK(gateway.opens == 1);
    host.RequestRefresh();
    CHECK(gateway.refreshes == 0);
    CHECK(host.Service(gateway) == HostStatus::Open);
    CHECK(gateway.refreshes == 1);
    CHECK(host.Service(gateway) == HostStatus::Open);
    CHECK(gateway.refreshes == 1);
    host.RequestClose();
    CHECK(host.SuppressNormalUi());
    CHECK(gateway.closes == 0);
    CHECK(host.Service(gateway) == HostStatus::Closed);
    CHECK(gateway.closes == 1);
    CHECK_FALSE(host.SuppressNormalUi());
    CHECK(host.ViewModel().CurrentPhase() == Phase::Hidden);
}

TEST_CASE("Online UI host stops after unexpected external close", "[online][online_stage_ui]") {
    HostCoordinator host;
    FakeGateway gateway;
    REQUIRE(host.ViewModel().BeginResults(1, 0, 2, "CLEARED"));
    REQUIRE(host.RequestOpen());
    REQUIRE(host.Service(gateway) == HostStatus::Open);
    gateway.owned = nullptr;
    CHECK(host.Service(gateway) == HostStatus::LostOwnership);
    CHECK(host.ViewModel().CurrentPhase() == Phase::Failed);
    CHECK_FALSE(host.SuppressNormalUi());
    CHECK(host.Service(gateway) == HostStatus::Idle);
    CHECK(gateway.opens == 1);
    host.RequestClose();
    CHECK(host.Service(gateway) == HostStatus::Closed);
}

TEST_CASE("Online UI host retains ownership while a close is pending", "[online][online_stage_ui]") {
    HostCoordinator host;
    FakeGateway gateway;
    REQUIRE(host.ViewModel().BeginResults(1, 0, 2, "CLEARED"));
    REQUIRE(host.RequestOpen());
    REQUIRE(host.Service(gateway) == HostStatus::Open);
    gateway.refuseClose = true;
    host.RequestClose();
    CHECK(host.Service(gateway) == HostStatus::WaitingForScreen);
    CHECK(host.SuppressNormalUi());
    CHECK(host.ViewModel().CurrentPhase() == Phase::Results);
    gateway.refuseClose = false;
    CHECK(host.Service(gateway) == HostStatus::Closed);
    CHECK_FALSE(host.SuppressNormalUi());
}
