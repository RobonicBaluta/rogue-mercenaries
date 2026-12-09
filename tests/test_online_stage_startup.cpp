#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_enemy_list.h"
#include "../adapters/re5/src/online_stage_startup.h"
#include "../adapters/re5/src/online_stage_netprobe.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_map_rematch.h"
#include "../adapters/re5/src/online_shop_heals.h"
#include "test_support.h"

using namespace rmre5;
using namespace rmre5::online_startup;

TEST_CASE("native replay binds one fresh match in the same party before its deadline", "[online][online_continuation]") {
    using online_maps::Transfer;
    const online_maps::Replay replay{1234, 7, 1, 95};
    CHECK(replay.Observe(1234, true, 7, 0, 10) == Transfer::OldMatch);
    CHECK(replay.Observe(0, false, 7, -1, 25) == Transfer::Loading);
    CHECK(replay.Observe(1234, true, 8, 1, 45) == Transfer::NewMatch);
    CHECK(replay.Observe(1234, true, 8, 0, 45) == Transfer::WrongStage);
    CHECK(replay.Observe(1234, true, 9, 1, 45) == Transfer::WrongStage);
    CHECK(replay.Observe(4321, false, 7, -1, 15) == Transfer::WrongSession);
    CHECK(replay.Observe(0, false, 7, -1, 95) == Transfer::TimedOut);
}

// 2026-11-30 11:56:44: the Prison match came back as it ended (its countdown read again, its players still there) and the
// change to Public Assembly stopped. A newer match on the stage being left is that match: the change waits on.
TEST_CASE("A map change waits on when the match it leaves comes back as it ends", "[online][online_continuation]") {
    using online_maps::Transfer;
    online_maps::Replay replay{1234, 7, 0, 95, 7};  // from Prison (7) to Public Assembly (0)
    CHECK(replay.Observe(1234, true, 8, 7, 10) == Transfer::WrongStage);
    REQUIRE(replay.StaleOrigin(8, 7));
    CHECK(replay.previousGeneration == 8);
    CHECK(replay.Observe(1234, true, 8, 7, 11) == Transfer::OldMatch);      // still that match
    CHECK(replay.Observe(0, false, 8, -1, 15) == Transfer::Loading);        // it ends
    CHECK(replay.Observe(1234, true, 9, 0, 20) == Transfer::NewMatch);      // the voted map
    // Another stage than the one left is still wrong; so is the one left when it is the destination too.
    online_maps::Replay other{1234, 7, 0, 95, 7};
    CHECK_FALSE(other.StaleOrigin(8, 3));
    online_maps::Replay same{1234, 7, 7, 95, 7};
    CHECK_FALSE(same.StaleOrigin(8, 7));
    online_maps::Replay unknown{1234, 7, 0, 95};
    CHECK_FALSE(unknown.StaleOrigin(8, 7));
}

TEST_CASE("The first online wave can use an enemy manager with no allocated list", "[online_startup]") {
    const auto canReadZeroCount = [](std::uintptr_t, std::uint32_t& count) { count = 0; return true; };
    const auto canReadTwoEnemies = [](std::uintptr_t, std::uint32_t& count) { count = 2; return true; };
    int arrayReads = 0;
    const auto readNullArray = [&](std::uintptr_t, std::uintptr_t& array) { ++arrayReads; array = 0; return true; };

    const auto empty = ReadOnlineEnemyList(0x1000, canReadZeroCount, readNullArray);
    REQUIRE(empty);
    CHECK(empty->count == 0);
    CHECK(arrayReads == 0);

    CHECK_FALSE(ReadOnlineEnemyList(0, canReadZeroCount, readNullArray));
    CHECK_FALSE(ReadOnlineEnemyList(0x1000, [](auto, auto&) { return false; }, readNullArray));
    CHECK_FALSE(ReadOnlineEnemyList(0x1000, canReadTwoEnemies, readNullArray));
    CHECK(arrayReads == 1);

    const auto populated = ReadOnlineEnemyList(0x1000, canReadTwoEnemies,
        [](std::uintptr_t, std::uintptr_t& array) { array = 0x2000; return true; });
    REQUIRE(populated);
    CHECK(populated->count == 2);
    CHECK(populated->array == 0x2000);
}

namespace {
// The shipped first arena's co-op budget: its route's 20 enemies times economy.json coop.enemy_mult (2.0 since 2026-12-01,
// the user's Halfway on the Next Plan page; 1.5 before), as FirstCoopBudget reads it (checked below).
constexpr std::uint32_t kCoopBudget = 40;

online_selection::Selection Sel(const char* character, const char* skin) {
    online_selection::Selection s;
    s.character = character;
    s.skin = skin;
    s.catalogDigest[0] = 1;
    s.capabilities = online_selection::kKnownCapabilityBits;
    s.perkCount = 1;
    s.unlockedPerks[0] = 1;
    return s;
}

struct FakeWire {
    netprobe::ArenaExchangeStatus arena;
    netprobe::SelectionExchangeStatus selection;
    netprobe::InventoryExchangeStatus inventory;
    std::optional<online_selection::Message> peer;
    std::optional<online_inventory::Message> snapshot, command;
    bool peerAccepted = false, snapshotAccepted = false, commandAccepted = false;
    int selectionSends = 0, commandSends = 0, commandAcks = 0, snapshotSends = 0;
    std::vector<online_inventory::Inventory> snapshotsBegun;
    explicit FakeWire(bool host) {
        arena.armed = arena.localReady = arena.peerReady = arena.hasSnapshot = true;
        arena.localIsHost = host;
        arena.localSlot = host ? 0 : 1;
        arena.peerSlot = host ? 1 : 0;
        arena.snapshot = {55, 1, kCoopBudget, kCoopBudget, netprobe::ArenaPhase::Preparing};
    }
    auto Arena() const { return arena; }
    auto Selection() const { return selection; }
    auto Inventory() const { return inventory; }
    bool ArmSelection(std::uint64_t e) { selection.armed = true; selection.epoch = e; return true; }
    bool BeginSelection(const online_selection::Selection&) { selection.ownPending = true; return true; }
    auto PendingSelection() const { return peer; }
    bool ResolveSelection(bool yes) { peerAccepted = yes; selection.peerAccepted = yes; selection.peerRejected = !yes; peer.reset(); return true; }
    bool SendSelection() { ++selectionSends; return true; }
    bool SendSelectionAck() { return true; }
    bool ArmInventory(std::uint64_t e) { inventory.armed = true; inventory.epoch = e; return true; }
    bool BeginSnapshot(const online_inventory::Inventory& grid) { snapshotsBegun.push_back(grid); inventory.snapshotPending = true; return true; }
    auto PendingSnapshot() const { return snapshot; }
    bool ResolveSnapshot(std::uint32_t r, bool yes) { snapshotAccepted = yes; inventory.snapshotAcknowledged = yes ? r : 0; snapshot.reset(); return true; }
    bool SendSnapshot() { ++snapshotSends; return true; }
    bool SendSnapshotAck() { return true; }
    bool BeginCommand(const online_inventory::Inventory&) { inventory.commandPending = true; return true; }
    bool SendCommand() { ++commandSends; return true; }
    auto PendingCommand() const { return command; }
    bool ResolveCommand(std::uint32_t r, bool yes) { commandAccepted = yes; inventory.acknowledged = yes ? r : 0; command.reset(); return true; }
    bool SendCommandAck() { ++commandAcks; return true; }
};

online_selection::Message Peer(const online_selection::Selection& s) {
    online_selection::Message m;
    m.selection = s;
    return m;
}

Callbacks TestCallbacks(int& applies, bool& startingGrantSeen, Apply outcome = Apply::Applied) {
    Callbacks c;
    c.validateSelection = [](const auto&, bool, const auto&) { return true; }; // simulation, not engine validation
    c.makeSandboxProfile = [](const auto& host, const auto& guest, const auto&) -> std::optional<SandboxSetup> {
        SandboxSetup setup;
        setup.host.unlocked_perks.insert("supply_grenades");
        setup.host.equipped = host.equipped;
        setup.guest.equipped = guest.equipped;
        return setup;
    };
    c.readOwnGrid = []() -> std::optional<online_inventory::Inventory> { return online_inventory::Inventory{}; };
    c.makeTargets = [&startingGrantSeen](auto&, const auto&, const auto&, const auto& hostGrants, const auto&) -> std::optional<Targets> {
        startingGrantSeen = hostGrants && !hostGrants->items.empty() && hostGrants->items.front().game_item == 262;
        return Targets{}; // fake targets; engine-specific validation belongs to the callback
    };
    c.applyOwn = [&applies, outcome](const auto&, auto, auto) { ++applies; return outcome; };
    return c;
}
} // namespace

TEST_CASE("startup bridge gates real host controller on local and remote loadout ACKs", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(true);
    wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
    auto local = Sel("chris", "chris_bsaa");
    local.equipped[1] = "supply_grenades";
    Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
    REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), local, 55, kCoopBudget, 0.0));
    bridge.Tick(0.0);
    CHECK_FALSE(bridge.CanSpawn());
    CHECK(wire.peerAccepted);
    CHECK(wire.selectionSends == 1);
    wire.selection.ownAccepted = true;
    wire.selection.ownPending = false;
    online_inventory::Message snapshot;
    snapshot.revision = 1;
    wire.snapshot = snapshot;
    bridge.Tick(1.0);
    CHECK(wire.snapshotAccepted);
    CHECK(grantSeen); // core's item_on_start queue, not Loadout.items
    CHECK(applies == 1);
    CHECK_FALSE(bridge.CanSpawn());
    CHECK(bridge.Session() == nullptr);
    CHECK(wire.inventory.commandPending);
    bridge.Tick(2.0);
    CHECK(wire.commandSends > 0);
    wire.inventory.acknowledged = 1;
    bridge.Tick(3.0);
    CHECK(bridge.phase() == Phase::Inventory); // command ACK alone is not enough
    CHECK_FALSE(bridge.CanSpawn());
    snapshot.revision = 2;
    wire.snapshot = snapshot;
    bridge.Tick(3.1);
    CHECK(bridge.phase() == Phase::HostPrepared);
    CHECK_FALSE(bridge.CanSpawn());
    wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    bridge.Tick(4.0);
    REQUIRE(bridge.CanSpawn());
    REQUIRE(bridge.Session());
    CHECK(bridge.Session()->remaining() == kCoopBudget);
    REQUIRE(bridge.Session()->SnapshotForSeat(0, 4.0));
    CHECK(bridge.Session()->SnapshotForSeat(0, 4.0)->arena_seconds == 0.0);
    CHECK_FALSE(bridge.Session()->CompensateStartup(5.0));
    wire.arena.peerReady = false;
    bridge.Tick(5.0);
    CHECK(bridge.phase() == Phase::Aborted);
    CHECK_FALSE(bridge.CanSpawn());
}

TEST_CASE("startup bridge refuses unsupported peers and partial guest inventory writes", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0;
    bool grantSeen = false;
    SECTION("catalog mismatch fails before starting a run") {
        FakeWire wire(true);
        auto peer = Sel("sheva", "sheva_bsaa");
        peer.catalogDigest[0] = 2;
        wire.peer = Peer(peer);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(wire.peerAccepted);
        CHECK(applies == 0);
    }
    SECTION("peer missing required shared inventory capability is rejected") {
        FakeWire wire(true);
        auto peer = Sel("sheva", "sheva_bsaa");
        peer.capabilities &= static_cast<std::uint16_t>(~(1u << 7)); // kInventory
        wire.peer = Peer(peer);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(wire.peerAccepted);
        CHECK(applies == 0);
    }
    SECTION("guest reports a partial local apply and never acknowledges success") {
        FakeWire wire(false);
        wire.peer = Peer(Sel("chris", "chris_bsaa"));
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen, Apply::Partial));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        online_inventory::Message command;
        command.revision = 1;
        wire.command = command;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(wire.commandAccepted);
        CHECK(wire.commandAcks == 1);
        CHECK(applies == 1);
    }
    SECTION("guest resends a lost acknowledgement without reapplying inventory") {
        FakeWire wire(false);
        wire.peer = Peer(Sel("chris", "chris_bsaa"));
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        online_inventory::Message command;
        command.revision = 1;
        wire.command = command;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::GuestWaiting);
        CHECK(wire.commandAccepted);
        CHECK(applies == 1);
        REQUIRE(wire.snapshotsBegun.size() == 1); // initial snapshot still awaits ACK
        bridge.Tick(3.0);
        CHECK(wire.commandAcks >= 2);
        CHECK(applies == 1);
        CHECK(wire.snapshotsBegun.size() == 1);
        wire.inventory.snapshotAcknowledged = 1;
        wire.inventory.snapshotPending = false;
        bridge.Tick(4.0);
        REQUIRE(wire.snapshotsBegun.size() == 2);
        CHECK(wire.snapshotsBegun[1] == command.inventory);
        CHECK(bridge.MatchesGuestInventoryAtActivation(command.inventory));
        auto changedGrid = command.inventory;
        changedGrid[0].item = 5;
        CHECK_FALSE(bridge.MatchesGuestInventoryAtActivation(changedGrid));
        const int sends = wire.snapshotSends;
        bridge.Tick(5.0);
        CHECK(wire.snapshotSends > sends); // retry second readback after packet loss
    }
    SECTION("a silent peer times out before any writes") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        bridge.Tick(91.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(applies == 0);
    }
}

// 2026-12-09, FDBW: both sides' stops read "Online startup timed out or the session changed." though the host had logged
// `guest rejected command revision 1` and the guest had received the host's Aborted; often only one side's logs come.
TEST_CASE("a stopped start says which side stopped it", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0;
    bool grantSeen = false;
    const auto hostAtCommand = [&](FakeWire& wire, Bridge<FakeWire>& bridge) {
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        wire.selection.ownPending = false;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        REQUIRE(wire.inventory.commandPending);
    };
    const auto guestAtInventory = [&](FakeWire& wire, Bridge<FakeWire>& bridge) {
        wire.peer = Peer(Sel("chris", "chris_bsaa"));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        REQUIRE(bridge.phase() == Phase::Inventory);
    };
    SECTION("the host, the guest's readiness gone with its stop") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        hostAtCommand(wire, bridge);
        wire.inventory.rejected = true;
        wire.arena.peerReady = false;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "The guest refused its starting inventory (the guest's log says why).");
    }
    SECTION("the host, the refusal alone") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        hostAtCommand(wire, bridge);
        wire.inventory.rejected = true;
        bridge.Tick(2.0);
        CHECK(bridge.error() == "The guest refused its starting inventory (the guest's log says why).");
    }
    SECTION("the guest, the host's Aborted") {
        FakeWire wire(false);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        guestAtInventory(wire, bridge);
        wire.arena.snapshot.phase = netprobe::ArenaPhase::Aborted;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "The host stopped the arena (the host's log says why).");
    }
    SECTION("the guest, its grid refused by the host") {
        FakeWire wire(false);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        guestAtInventory(wire, bridge);
        wire.inventory.snapshotRejected = true;
        wire.arena.snapshot.phase = netprobe::ArenaPhase::Aborted;
        bridge.Tick(2.0);
        CHECK(bridge.error() == "The host refused this machine's inventory (the host's log says why).");
    }
    SECTION("a silent partner still times out") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        bridge.Tick(91.0);
        CHECK(bridge.error() == "Online startup timed out or the session changed.");
    }
    // 2026-12-09, lobby 243748783644814: the guest took its kit, its own grid check stopped it 15 ms later and withdrew its
    // readiness; the host heard "not ready" 78 ms after and said "timed out".
    SECTION("the host, the guest's readiness withdrawn after it took its kit") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        hostAtCommand(wire, bridge);
        wire.inventory.acknowledged = 1;
        wire.arena.peerReady = false;
        wire.arena.peerWithdrew = true;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "The guest stopped the start (the guest's log says why).");
    }
    SECTION("the guest, the host's readiness withdrawn with no Aborted frame") {
        FakeWire wire(false);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        guestAtInventory(wire, bridge);
        wire.arena.peerReady = false;
        wire.arena.peerWithdrew = true;
        bridge.Tick(2.0);
        CHECK(bridge.error() == "The host stopped the start (the host's log says why).");
    }
    SECTION("a partner gone silent mid-start (no \"not ready\" heard) still reads timed out") {
        FakeWire wire(true);
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen));
        hostAtCommand(wire, bridge);
        wire.arena.peerReady = false;
        bridge.Tick(2.0);
        CHECK(bridge.error() == "Online startup timed out or the session changed.");
    }
}

// 2026-12-09, lobby 243748783644814: the guest's Krauser took his kit (the longbow 010F x1), then his shadow run's bow took
// its 35 arrows (DriveArrows) while the start still compared his grid with the acknowledged one, and the start stopped:
// "Acknowledged starting inventory changed or could not be verified." Nothing but the start may write the grid until this
// machine's arena runs (HoldsOwnGrid); the host's specials already waited for HostReady.
TEST_CASE("the start holds this machine's grid until its arena runs", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(false);
    wire.peer = Peer(Sel("chris", "chris_bsaa"));
    online_inventory::Inventory grid{};
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.readOwnGrid = [&grid]() -> std::optional<online_inventory::Inventory> { return grid; };
    Bridge<FakeWire> bridge(wire, std::move(callbacks));
    CHECK_FALSE(HoldsOwnGrid(bridge.phase(), 0));  // no start yet
    REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("krauser", "krauser_face_paint"), 55, kCoopBudget, 0.0));
    CHECK(HoldsOwnGrid(bridge.phase(), 0));
    bridge.Tick(0.0);
    wire.selection.ownAccepted = true;
    bridge.Tick(1.0);
    CHECK(HoldsOwnGrid(bridge.phase(), 0));
    online_inventory::Message command;
    command.revision = 1;
    command.inventory[1].item = 0x010F;  // the longbow, as the host's start gave it: one "round"
    command.inventory[1].count = 1;
    wire.command = command;
    grid = command.inventory;  // applyOwn's write, as the game holds it after
    bridge.Tick(2.0);
    REQUIRE(bridge.phase() == Phase::GuestWaiting);
    // The guest's shadow run is made here, before the host's Active: still held.
    CHECK(HoldsOwnGrid(bridge.phase(), 0));
    bridge.Tick(3.0);
    CHECK(bridge.phase() == Phase::GuestWaiting);  // the grid as acknowledged: the start goes on
    // What a write while held does (the bow's arrows went on): the start stops.
    SECTION("a write while held stops the start") {
        grid[1].count = 35;
        bridge.Tick(4.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "Acknowledged starting inventory changed or could not be verified.");
    }
    SECTION("once the arena runs the grid is the player's") {
        wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
        CHECK_FALSE(HoldsOwnGrid(bridge.phase(), 1));
        CHECK_FALSE(HoldsOwnGrid(bridge.phase(), 2));
        CHECK_FALSE(HoldsOwnGrid(Phase::HostReady, 0));
        CHECK_FALSE(HoldsOwnGrid(Phase::Aborted, 0));
        grid[1].count = 35;
        bridge.Tick(4.0);
        CHECK(bridge.phase() == Phase::GuestWaiting);
    }
}

TEST_CASE("startup waits for owner weapon preparation before reading or applying either grid", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    for (const bool host : {true, false}) {
        DYNAMIC_SECTION((host ? "host" : "guest")) {
            int applies = 0, reads = 0, prepares = 0;
            bool grantSeen = false;
            FakeWire wire(host);
            wire.peer = Peer(host ? Sel("sheva", "sheva_bsaa") : Sel("chris", "chris_bsaa"));
            auto callbacks = TestCallbacks(applies, grantSeen);
            callbacks.prepareOwnInventory = [&] {
                ++prepares;
                return prepares < 3 ? Prepare::Pending : Prepare::Ready;
            };
            callbacks.readOwnGrid = [&]() -> std::optional<online_inventory::Inventory> {
                ++reads;
                return online_inventory::Inventory{};
            };
            Bridge<FakeWire> bridge(wire, callbacks);
            const auto local = host ? Sel("chris", "chris_bsaa") : Sel("sheva", "sheva_bsaa");
            REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), local, 55, kCoopBudget, 0.0));
            bridge.Tick(0.0);
            wire.selection.ownAccepted = true;
            bridge.Tick(1.0);
            CHECK(bridge.phase() == Phase::PreparingInventory);
            CHECK(prepares == 1);
            CHECK(reads == 0);
            CHECK(applies == 0);
            CHECK(wire.snapshotsBegun.empty());
            bridge.Tick(2.0);
            CHECK(bridge.phase() == Phase::PreparingInventory);
            CHECK(reads == 0);
            CHECK(applies == 0);
            bridge.Tick(3.0);
            CHECK(bridge.phase() == Phase::Inventory);
            CHECK(prepares == 3);
            CHECK(reads == (host ? 0 : 1));
            if (host) {
                online_inventory::Message snapshot;
                snapshot.revision = 1;
                wire.snapshot = snapshot;
            } else {
                online_inventory::Message command;
                command.revision = 1;
                wire.command = command;
            }
            bridge.Tick(4.0);
            CHECK(prepares == 3); // never re-equip during planning or revalidation
            CHECK(applies == 1);
            bridge.Tick(5.0);
            CHECK(prepares == 3);
        }
    }
}

TEST_CASE("startup aborts weapon preparation failures, timeouts and lost inventory exchange", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0, reads = 0, prepares = 0;
    bool grantSeen = false;
    FakeWire wire(false);
    wire.peer = Peer(Sel("chris", "chris_bsaa"));
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.prepareOwnInventory = [&] { ++prepares; return Prepare::Pending; };
    callbacks.readOwnGrid = [&]() -> std::optional<online_inventory::Inventory> { ++reads; return online_inventory::Inventory{}; };
    SECTION("an explicit refusal aborts before capture") {
        callbacks.prepareOwnInventory = [&] { ++prepares; return Prepare::Failed; };
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(prepares == 1);
        CHECK(reads == 0);
        CHECK(applies == 0);
    }
    SECTION("preparation is bounded by the session timeout") {
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        REQUIRE(bridge.phase() == Phase::PreparingInventory);
        bridge.Tick(91.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(prepares == 1);
        CHECK(reads == 0);
        CHECK(applies == 0);
    }
    SECTION("a lost inventory exchange stops before invoking the callback again") {
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        REQUIRE(bridge.phase() == Phase::PreparingInventory);
        wire.inventory.armed = false;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(prepares == 1);
        CHECK(reads == 0);
        CHECK(applies == 0);
    }
}

TEST_CASE("startup refuses an inventory changed after its acknowledged local write", "[online][online_startup]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int applies = 0;
    bool grantSeen = false;
    bool guardValid = true;
    online_inventory::Inventory localGrid{};
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.readOwnGrid = [&]() -> std::optional<online_inventory::Inventory> {
        return guardValid ? std::optional(localGrid) : std::nullopt;
    };
    callbacks.applyOwn = [&](const auto& target, auto, auto) {
        ++applies;
        localGrid = target;
        return Apply::Applied;
    };

    SECTION("host detects a change while awaiting the guest acknowledgement") {
        FakeWire wire(true);
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        REQUIRE(applies == 1);
        localGrid[0].item = 5;
        wire.inventory.acknowledged = 1;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(bridge.CanSpawn());
    }
    SECTION("host rechecks immediately before publishing Active") {
        FakeWire wire(true);
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        wire.inventory.acknowledged = 1;
        bridge.Tick(2.0);
        snapshot.revision = 2;
        wire.snapshot = snapshot;
        bridge.Tick(2.1);
        REQUIRE(bridge.phase() == Phase::HostPrepared);
        REQUIRE(bridge.VerifyPreparedInventory());
        localGrid[0].count = 1;
        CHECK_FALSE(bridge.VerifyPreparedInventory());
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(bridge.CanSpawn());
    }
    SECTION("host rejects a guest readback changed after its command acknowledgement") {
        FakeWire wire(true);
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        REQUIRE(applies == 1);
        wire.inventory.acknowledged = 1;
        bridge.Tick(2.0);
        REQUIRE(bridge.phase() == Phase::Inventory);
        snapshot.revision = 2;
        snapshot.inventory[0].item = 5;
        wire.snapshot = snapshot;
        bridge.Tick(3.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(wire.snapshotAccepted);
        CHECK_FALSE(bridge.CanSpawn());
    }
    SECTION("host accepts out-of-order post-apply readback but waits for the command ACK") {
        FakeWire wire(true);
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        snapshot.revision = 2;
        wire.snapshot = snapshot;
        bridge.Tick(2.0);
        CHECK(wire.snapshotAccepted);
        CHECK(bridge.phase() == Phase::Inventory);
        CHECK_FALSE(bridge.CanSpawn());
        wire.inventory.acknowledged = 1;
        bridge.Tick(3.0);
        CHECK(bridge.phase() == Phase::HostPrepared);
        CHECK_FALSE(bridge.CanSpawn());
    }
    SECTION("guest stops resending its success when its inventory changes") {
        FakeWire wire(false);
        wire.peer = Peer(Sel("chris", "chris_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        online_inventory::Message command;
        command.revision = 1;
        wire.command = command;
        bridge.Tick(2.0);
        REQUIRE(bridge.phase() == Phase::GuestWaiting);
        const int acks = wire.commandAcks;
        localGrid[0].item = 5;
        bridge.Tick(3.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(wire.commandAcks == acks);
    }
    SECTION("an expired guard prevents preparation from advancing") {
        FakeWire wire(true);
        wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
        Bridge<FakeWire> bridge(wire, callbacks);
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        online_inventory::Message snapshot;
        snapshot.revision = 1;
        wire.snapshot = snapshot;
        bridge.Tick(1.0);
        REQUIRE(applies == 1);
        guardValid = false;
        wire.inventory.acknowledged = 1;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK_FALSE(bridge.CanSpawn());
    }
}

TEST_CASE("failed startup binding explicitly aborts a published preparation epoch", "[online][online_startup]") {
    std::vector<netprobe::ArenaSnapshot> sent;
    auto publish = [&](const auto& snapshot) { sent.push_back(snapshot); return true; };
    const auto failed = PublishPreparingAndBind(55, 30, publish, [] { return false; });
    REQUIRE_FALSE(failed.bound);
    REQUIRE(failed.preparingPublished);
    REQUIRE(failed.abortPublished);
    REQUIRE(sent.size() == 2);
    CHECK(sent[0].phase == netprobe::ArenaPhase::Preparing);
    CHECK(sent[0].sequence == 1);
    CHECK(sent[1].phase == netprobe::ArenaPhase::Aborted);
    CHECK(sent[1].sequence == 2);
    CHECK(sent[1].epoch == sent[0].epoch);
    sent.clear();
    const auto ready = PublishPreparingAndBind(55, 30, publish, [] { return true; });
    CHECK(ready.bound);
    CHECK_FALSE(ready.abortPublished);
    REQUIRE(sent.size() == 1);
}

namespace {
// A paired test transport that uses the real selection/inventory codecs and
// replay-aware sender/receiver state. Delivery happens immediately; packets
// sent before the peer arms its exchange are dropped, as on the live path.
struct PairedStartupPort {
    bool host;
    PairedStartupPort* peer = nullptr;
    online_inventory::Binding binding;
    netprobe::ArenaExchangeStatus arena;
    std::optional<online_selection::Sender> selectionSender;
    std::optional<online_selection::Receiver> selectionReceiver;
    std::optional<online_selection::Message> selectionPending, selectionAck;
    std::optional<online_inventory::Sender> commandSender, snapshotSender;
    std::optional<online_inventory::Receiver> commandReceiver, snapshotReceiver;
    std::optional<online_inventory::Message> commandPending, commandAck, snapshotPending, snapshotAck;
    bool inventoryArmed = false;
    bool dropFirstSnapshotAck = false;
    int droppedSnapshotAcks = 0;

    explicit PairedStartupPort(bool isHost) : host(isHost),
        binding{static_cast<std::uint8_t>(isHost ? 0 : 1), static_cast<std::uint8_t>(isHost ? 1 : 0),
                static_cast<std::uint64_t>(isHost ? 101 : 202), static_cast<std::uint64_t>(isHost ? 202 : 101), 55} {
        arena.armed = arena.localReady = arena.peerReady = arena.hasSnapshot = true;
        arena.localIsHost = host;
        arena.localSlot = binding.localSlot;
        arena.peerSlot = binding.peerSlot;
        arena.snapshot = {55, 1, kCoopBudget, kCoopBudget, netprobe::ArenaPhase::Preparing};
    }
    auto Arena() const { return arena; }
    netprobe::SelectionExchangeStatus Selection() const {
        netprobe::SelectionExchangeStatus s;
        s.armed = selectionSender.has_value(); s.epoch = s.armed ? binding.epoch : 0;
        if (selectionSender) {
            s.ownPending = selectionSender->Pending() != nullptr;
            s.ownAccepted = selectionSender->Accepted(); s.ownRejected = selectionSender->Rejected();
        }
        s.peerPending = selectionPending.has_value();
        if (selectionAck) {
            s.peerAccepted = selectionAck->type == online_selection::Type::Accepted;
            s.peerRejected = selectionAck->type == online_selection::Type::Rejected;
        }
        return s;
    }
    netprobe::InventoryExchangeStatus Inventory() const {
        netprobe::InventoryExchangeStatus s;
        s.armed = inventoryArmed; s.localIsHost = host; s.epoch = inventoryArmed ? binding.epoch : 0;
        if (commandSender) {
            s.commandPending = commandSender->Pending() != nullptr;
            s.acknowledged = commandSender->Acknowledged(); s.rejected = commandSender->Rejected();
            s.settled = commandSender->Settled();
        } else if (commandAck) {
            s.acknowledged = commandAck->type == online_inventory::Type::Accepted ? commandAck->revision : 0;
            s.rejected = commandAck->type == online_inventory::Type::Rejected;
            s.settled = commandAck->revision;
        } else s.commandPending = commandPending.has_value();
        if (snapshotSender) {
            s.snapshotPending = snapshotSender->Pending() != nullptr;
            s.snapshotAcknowledged = snapshotSender->Acknowledged(); s.snapshotRejected = snapshotSender->Rejected();
        } else if (snapshotAck) {
            s.snapshotAcknowledged = snapshotAck->type == online_inventory::Type::Accepted ? snapshotAck->revision : 0;
            s.snapshotRejected = snapshotAck->type == online_inventory::Type::Rejected;
        } else s.snapshotPending = snapshotPending.has_value();
        return s;
    }
    bool ArmSelection(std::uint64_t e) {
        if (e != binding.epoch || selectionSender) return false;
        selectionSender.emplace(binding); selectionReceiver.emplace(binding); return true;
    }
    bool BeginSelection(const online_selection::Selection& s) { return selectionSender && selectionSender->Begin(s); }
    auto PendingSelection() const { return selectionPending; }
    bool ResolveSelection(bool ok) {
        if (!selectionPending || !selectionReceiver) return false;
        online_selection::Message ack;
        if (!selectionReceiver->Commit(*selectionPending, ok) || !selectionReceiver->Acknowledge(*selectionPending, ack)) return false;
        selectionPending.reset(); selectionAck = ack; return true;
    }
    bool SendSelection() { return selectionSender && selectionSender->Pending() && Send(*selectionSender->Pending()); }
    bool SendSelectionAck() { return selectionAck && Send(*selectionAck); }
    bool Send(const online_selection::Message& message) {
        online_selection::Packet packet{}; online_selection::Message decoded;
        if (!peer || !online_selection::Encode(message, packet) || !online_selection::Decode(packet.data(), packet.size(), decoded)) return false;
        if (!peer->selectionReceiver) return true;
        if (decoded.type != online_selection::Type::Selection) {
            if (peer->selectionSender) peer->selectionSender->OnAck(decoded);
            return true;
        }
        const auto decision = peer->selectionReceiver->Inspect(decoded);
        if (decision == online_selection::Decision::New && !peer->selectionPending) peer->selectionPending = decoded;
        else if (decision == online_selection::Decision::Duplicate || decision == online_selection::Decision::Refused) {
            online_selection::Message ack;
            if (peer->selectionReceiver->Acknowledge(decoded, ack)) peer->selectionAck = ack;
        }
        return true;
    }
    bool ArmInventory(std::uint64_t e) {
        if (e != binding.epoch || inventoryArmed) return false;
        inventoryArmed = true;
        if (host) { commandSender.emplace(binding, online_inventory::Type::Command, 0); snapshotReceiver.emplace(binding); }
        else { snapshotSender.emplace(binding); commandReceiver.emplace(binding, online_inventory::Type::Command, 0); }
        return true;
    }
    bool BeginSnapshot(const online_inventory::Inventory& grid) { return snapshotSender && snapshotSender->Begin(grid); }
    bool BeginCommand(const online_inventory::Inventory& grid) { return commandSender && commandSender->Begin(grid); }
    auto PendingSnapshot() const { return snapshotPending; }
    auto PendingCommand() const { return commandPending; }
    bool ResolveSnapshot(std::uint32_t revision, bool ok) {
        if (!snapshotPending || snapshotPending->revision != revision || !snapshotReceiver) return false;
        online_inventory::Message ack;
        const bool done = ok ? snapshotReceiver->Commit(*snapshotPending) && snapshotReceiver->Acknowledge(*snapshotPending, ack)
                             : snapshotReceiver->Reject(*snapshotPending, ack);
        if (done) { snapshotPending.reset(); snapshotAck = ack; }
        return done;
    }
    bool ResolveCommand(std::uint32_t revision, bool ok) {
        if (!commandPending || commandPending->revision != revision || !commandReceiver) return false;
        online_inventory::Message ack;
        const bool done = ok ? commandReceiver->Commit(*commandPending) && commandReceiver->Acknowledge(*commandPending, ack)
                             : commandReceiver->Reject(*commandPending, ack);
        if (done) { commandPending.reset(); commandAck = ack; }
        return done;
    }
    bool SendSnapshot() { return snapshotSender && snapshotSender->Pending() && Send(*snapshotSender->Pending()); }
    bool SendCommand() { return commandSender && commandSender->Pending() && Send(*commandSender->Pending()); }
    bool SendSnapshotAck() {
        if (!snapshotAck) return false;
        if (dropFirstSnapshotAck && snapshotAck->revision == 1) {
            dropFirstSnapshotAck = false; ++droppedSnapshotAcks; return true;
        }
        return Send(*snapshotAck);
    }
    bool SendCommandAck() { return commandAck && Send(*commandAck); }
    bool Send(const online_inventory::Message& message) {
        online_inventory::Packet packet{}; online_inventory::Message decoded;
        if (!peer || !online_inventory::Encode(message, packet) || !online_inventory::Decode(packet.data(), packet.size(), decoded)) return false;
        if (!peer->inventoryArmed) return true;
        if (decoded.type == online_inventory::Type::Accepted || decoded.type == online_inventory::Type::Rejected) {
            auto& sender = decoded.commandAck ? peer->commandSender : peer->snapshotSender;
            if (sender) sender->OnAck(decoded);
            return true;
        }
        auto& receiver = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotReceiver : peer->commandReceiver;
        auto& pending = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotPending : peer->commandPending;
        auto& ack = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotAck : peer->commandAck;
        if (!receiver) return true;
        const auto decision = receiver->Inspect(decoded);
        if (decision == online_inventory::Decision::New && !pending) pending = decoded;
        else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
            online_inventory::Message response;
            if (receiver->Acknowledge(decoded, response)) ack = response;
        }
        return true;
    }
};
} // namespace

TEST_CASE("paired online owners carry one run and both inventories through selected arenas", "[online][online_startup][online_continuation]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    PairedStartupPort hostWire(true), guestWire(false);
    auto stage = static_cast<std::uint8_t>(GENERATE(0, 1, 5, 6, 7));
    const bool nativeRematch = GENERATE(false, true);
    hostWire.arena.snapshot.stage = guestWire.arena.snapshot.stage = stage;
    hostWire.peer = &guestWire; guestWire.peer = &hostWire;
    hostWire.dropFirstSnapshotAck = true;
    online_inventory::Inventory hostGrid{}, guestGrid{};
    hostGrid[0] = {0x0102, 50, 0x0A000005, 0x200, true};
    hostGrid[1] = {0x0104, 6, 0, 0, false};
    guestGrid[3] = {0x0103, 50, 0x0A000005, 0x200, true}; // native VZ61
    guestGrid[4] = {0x0102, 10, 0, 0, false};
    const auto hostGun = hostGrid[0], guestGun = guestGrid[3];
    int hostApplies = 0, guestApplies = 0;
    auto callbacks = [&](online_inventory::Inventory& own, int& applies) {
        Callbacks c;
        c.validateSelection = [](const auto&, bool, const auto&) { return true; };
        c.makeSandboxProfile = [](const auto&, const auto&, const auto&) -> std::optional<SandboxSetup> { return SandboxSetup{}; };
        c.readOwnGrid = [&own]() -> std::optional<online_inventory::Inventory> { return own; };
        c.makeTargets = [](online_run::HostSession& session, const auto& host, const auto& guest, const auto&, const auto&)
            -> std::optional<Targets> {
            if (!host[0].equipped || host[0].item != 0x0102 || !guest[3].equipped || guest[3].item != 0x0103 ||
                !session.SetObservedStartingWeapon(0, "m92f").ok() || !session.SetObservedStartingWeapon(1, "vz61").ok())
                return std::nullopt;
            const auto h = session.LoadoutForSeat(0), g = session.LoadoutForSeat(1);
            if (!h || !g || h->weapon_id != "m92f" || g->weapon_id != "vz61") return std::nullopt;
            Targets target{host, guest};
            target.host[1] = {}; target.guest[4] = {};
            return target;
        };
        c.applyOwn = [&own, &applies](const auto& target, auto epoch, auto revision) {
            if (epoch != 55 || revision != 1) return Apply::Refused;
            ++applies; own = target; return Apply::Applied;
        };
        return c;
    };
    Bridge<PairedStartupPort> host(hostWire, callbacks(hostGrid, hostApplies));
    Bridge<PairedStartupPort> guest(guestWire, callbacks(guestGrid, guestApplies));
    CHECK_FALSE(guest.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0, 1 - stage));
    REQUIRE(host.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, kCoopBudget, 0, stage, nativeRematch));
    REQUIRE(guest.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0, stage, nativeRematch));
    bool sawDroppedAckWait = false;
    double now = 0;
    for (int step = 0; step < 300 && host.phase() != Phase::HostPrepared; ++step) {
        now = step * 0.1;
        host.Tick(now); guest.Tick(now);
        INFO("host phase=" << static_cast<int>(host.phase()) << " error=" << host.error()
             << " guest phase=" << static_cast<int>(guest.phase()) << " error=" << guest.error());
        REQUIRE(host.phase() != Phase::Aborted);
        REQUIRE(guest.phase() != Phase::Aborted);
        if (hostWire.droppedSnapshotAcks && guestWire.Inventory().snapshotAcknowledged == 0) {
            sawDroppedAckWait = true;
            CHECK_FALSE(host.CanSpawn());
        }
    }
    REQUIRE(hostWire.droppedSnapshotAcks == 1);
    REQUIRE(sawDroppedAckWait);
    REQUIRE(host.phase() == Phase::HostPrepared);
    REQUIRE(guest.phase() == Phase::GuestWaiting);
    CHECK_FALSE(host.CanSpawn());
    REQUIRE(host.VerifyPreparedInventory());
    REQUIRE(guest.MatchesGuestInventoryAtActivation(guestGrid));
    CHECK(hostApplies == 1); CHECK(guestApplies == 1);
    CHECK(hostGrid[0] == hostGun); CHECK(guestGrid[3] == guestGun);
    CHECK(online_inventory::Empty(hostGrid[1])); CHECK(online_inventory::Empty(guestGrid[4]));
    hostWire.arena.snapshot.phase = guestWire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    host.Tick(now + 0.1);
    REQUIRE(host.CanSpawn());
    REQUIRE(host.Session());
    const auto hostSeat = host.Session()->SnapshotForSeat(0, now + 0.1);
    const auto guestSeat = host.Session()->SnapshotForSeat(1, now + 0.1);
    REQUIRE(hostSeat); REQUIRE(guestSeat);
    CHECK(hostSeat->character_id == "chris"); CHECK(guestSeat->character_id == "sheva");
    CHECK(hostSeat->seat_count == 2); CHECK(guestSeat->seat_count == 2);
    CHECK(host.Session()->remaining() == kCoopBudget);

    // Drive the actual session and gate through clear, both results, rewards,
    // shops and votes. Runtime must reacquire this very session after the gate
    // leaves Arena, which is where the native shop used to disappear.
    auto* session = host.Session();
    const auto* controller = session->controller();
    const std::vector<rm::PlayerSpot> players{{0, {0, 0, 0}}, {1, {200, 0, 0}}};
    rm::test::Harness guestProfile(content.content);
    std::int64_t guestCredits = 0;
    online_intermission::OwnerHeals healing;
    for (int arenaNumber = 1; arenaNumber <= 3; ++arenaNumber) {
        const auto epoch = hostWire.binding.epoch;
        session->ObserveHealth(1, 1234, 1234, now);
        session->ObserveHealth(0, 1000, 1000, now);
        REQUIRE(healing.ObserveCombat(epoch, 0));
        if (arenaNumber > 1) {
            CHECK(healing.Target(350, 1234) == 375);
            healing.Applied();
        }
        auto* gate = host.Coordinator();
        REQUIRE(gate);
        const double until = now + 200;
        for (; now < until && session->remaining(); now += 1) {
            for (const auto& spawn : session->Tick(now, players)) {
                REQUIRE(session->Spawned(spawn.ticket));
                rm::KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.enemy_class = spawn.unit_class;
                REQUIRE(session->Killed(spawn.ticket, session->remaining() == 1 ? 1 : 0, kill).counted);
            }
        }
        REQUIRE(session->FinishArena(now).ok());
        const auto& result = controller->state().results.back();
        auto receipt = guestWire.arena;
        receipt.snapshot.phase = netprobe::ArenaPhase::Cleared;
        receipt.snapshot.remaining = 0;
        CHECK(session->EarnedHealHp()[1] == 25u);
        receipt.snapshot.earnedHealHp = session->EarnedHealHp();
        CHECK_FALSE(guest.GuestEarnings(receipt));
        receipt.snapshot.result = netprobe::ArenaClear{result.rating, static_cast<std::uint32_t>(result.time_seconds),
            static_cast<std::uint32_t>(result.kills), static_cast<std::uint32_t>(std::ceil(result.damage_taken)),
            result.supplies_awarded, result.credits_accrued};
        netprobe::arena_wire::Message sent{hostWire.binding.localSlot, true, true, hostWire.binding.localChallenge,
                                            hostWire.binding.peerChallenge, receipt.snapshot};
        netprobe::arena_wire::Packet packet;
        REQUIRE(netprobe::arena_wire::Encode(sent, packet));
        netprobe::arena_wire::Message received;
        REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), received));
        receipt.snapshot = received.snapshot;
        REQUIRE(healing.ObserveCombat(epoch, received.snapshot.earnedHealHp[1]));
        REQUIRE(healing.ObserveCombat(epoch, received.snapshot.earnedHealHp[1]));
        CHECK_FALSE(healing.ObserveCombat(epoch, 0));
        CHECK_FALSE(healing.Target(1234, 1234));
        CHECK_FALSE(healing.Target(0, 1234));
        CHECK(healing.Target(1227, 1234) == 1234);
        const auto award = guest.GuestEarnings(receipt);
        REQUIRE(award);
        REQUIRE(guestProfile.rc.RecordOnlineEarnings(55, guest.LocalCharacter(), arenaNumber, *award).ok());
        guestCredits += result.credits_accrued;
        CHECK_FALSE(host.GuestEarnings(receipt));
        auto wrong = receipt;
        wrong.snapshotStale = true;
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong = receipt; ++wrong.peerSlot;
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong = receipt; ++wrong.snapshot.epoch;
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong = receipt; ++wrong.snapshot.stage;
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong = receipt; ++wrong.snapshot.target;
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong = receipt; wrong.snapshot.result.reset();
        wrong.snapshot.phase = netprobe::ArenaPhase::Aborted;
        wrong.snapshot.wipe = netprobe::ArenaWipe{0, 0};
        CHECK_FALSE(guest.GuestEarnings(wrong));
        wrong.snapshot.playerDied = true;
        wrong.snapshot.fallenSeats = 3;
        wrong.peerReady = false;
        REQUIRE(guest.GuestEarnings(wrong));
        CHECK_FALSE(guest.GuestEarnings(wrong)->rating);
        using namespace online_stage;
        REQUIRE(gate->Control({epoch, 4, ControlKind::ArenaCleared}, 0) == Result::Applied);
        CHECK_FALSE(host.CanSpawn());
        REQUIRE(host.Session() == session);
        for (int seat : {0, 1}) {
            REQUIRE(session->ApplyCommand({seat, *session->NextCommandRevision(seat), online_run::CommandKind::ResultsReady}).status.ok());
            REQUIRE(gate->Peer({epoch, 3, PeerKind::ResultsReady, seat}, static_cast<std::uint8_t>(seat)) == Result::Applied);
        }
        for (int seat : {0, 1}) {
            REQUIRE(session->ApplyCommand({seat, *session->NextCommandRevision(seat), online_run::CommandKind::ChooseReward, 0}).status.ok());
            REQUIRE(gate->Peer({epoch, 4, PeerKind::RewardChosen, seat}, static_cast<std::uint8_t>(seat)) == Result::Applied);
        }
        REQUIRE(session->phase() == rm::Phase::Shop);
        for (int seat : {0, 1}) {
            REQUIRE(gate->Control({epoch, static_cast<std::uint64_t>(5 + seat), ControlKind::RewardGrantIssued, seat, 2}, 0) == Result::Applied);
            if (const auto batch = session->PendingGrantsForSeat(seat)) REQUIRE(session->AcknowledgeGrants(seat, batch->revision));
            REQUIRE(gate->Peer({epoch, 5, PeerKind::RewardGrantResult, seat, 2}, static_cast<std::uint8_t>(seat)) == Result::Applied);
            REQUIRE(session->ApplyCommand({seat, *session->NextCommandRevision(seat), online_run::CommandKind::LeaveShop}).status.ok());
        }
        std::size_t choice = 0;
        if (arenaNumber == 3) {
            // M11b B1 (2026-11-29): online runs have no boss arena yet; the first length's fourth arena is a regular one of
            // the online pool, voted for as the others (it was the boss route that ended the online test).
            const auto route = online_intermission::RunView(*session, 1, now, stage);
            REQUIRE(route);
            CHECK(route->phase == online_intermission::Phase::Route);
            CHECK_FALSE(online_intermission::EndsSession(route->phase));
            CHECK(route->count > 0);
            CHECK_FALSE(guestProfile.rc.BankOnlineEarnings(55, true).ok());
            const auto settled = guestProfile.rc.BankOnlineEarnings(55, false);
            REQUIRE(settled.ok());
            CHECK(settled->end_reason == "interrupted");
            CHECK(settled->credits_pending == guestCredits);
            CHECK(settled->character_id == guest.LocalCharacter());
        }
        if (nativeRematch) {
            const auto& routes = session->controller()->RouteChoices();
            const auto other = std::find_if(routes.begin(), routes.end(), [&](const auto& r) {
                return r.map_key != stage && online_maps::Supported(r.map_key);
            });
            REQUIRE(other != routes.end());
            choice = static_cast<std::size_t>(other - routes.begin());
        }
        for (int seat : {1, 0}) REQUIRE(session->ApplyCommand({seat, *session->NextCommandRevision(seat), online_run::CommandKind::VoteRoute, choice}).status.ok());
        REQUIRE(host.Session() == session);
        const auto nextView = online_intermission::RunView(*session, 1, now, stage);
        REQUIRE(nextView);
        if (arenaNumber == 3) {
            REQUIRE(nextView->phase == online_intermission::Phase::Chosen);
            CHECK(online_maps::Supported(nextView->destination));
            CHECK_FALSE(session->controller()->content().FindMapByStage(nextView->destination)->boss.has_value());
            break;
        }
        REQUIRE(nextView->phase == online_intermission::Phase::Chosen);
        const auto previous = stage;
        stage = static_cast<std::uint8_t>(nextView->destination);
        REQUIRE(session->BeginNextArena(stage, now).ok());
        const auto budget = static_cast<std::uint32_t>(session->remaining());
        REQUIRE(budget > 0);
        for (auto* w : {&hostWire, &guestWire}) {
            auto* other = w->peer;
            *w = PairedStartupPort(w->host);
            w->peer = other;
            w->binding.epoch = epoch + 1;
            w->arena.snapshot = {epoch + 1, 1, budget, budget, netprobe::ArenaPhase::Preparing, stage};
        }
        hostWire.dropFirstSnapshotAck = true;
        hostGrid[0].count = static_cast<std::uint16_t>(4 - arenaNumber); // spent ammunition
        guestGrid[6] = {0x0204, static_cast<std::uint16_t>(arenaNumber), 0, 0, false}; // acquired during the intermission
        const auto expectedHost = hostGrid, expectedGuest = guestGrid;
        std::function<Prepare()> restoreHost, restoreGuest;
        if (nativeRematch) {
            REQUIRE(stage != previous);
            // The native loader replaces both kits. Restore each owner's copy
            // before the existing snapshot and acknowledgement exchange.
            hostGrid = {}; guestGrid = {};
            CHECK_FALSE(host.Continue(epoch + 1, budget, now, [&] { return std::optional{hostGrid}; }, stage));
            restoreHost = [&] { hostGrid = expectedHost; return Prepare::Ready; };
            restoreGuest = [&] { guestGrid = expectedGuest; return Prepare::Ready; };
            CHECK_FALSE(guest.Continue(epoch + 1, budget, now, [&] { return std::optional{guestGrid}; }, previous, restoreGuest));
        }
        REQUIRE(host.Continue(epoch + 1, budget, now, [&] { return std::optional{hostGrid}; }, stage, restoreHost));
        REQUIRE(guest.Continue(epoch + 1, budget, now, [&] { return std::optional{guestGrid}; }, stage, restoreGuest));
        for (int i = 0; i < 300 && host.phase() != online_startup::Phase::HostPrepared; ++i) {
            now += 0.1;
            host.Tick(now); guest.Tick(now);
            REQUIRE(host.phase() != online_startup::Phase::Aborted);
            REQUIRE(guest.phase() != online_startup::Phase::Aborted);
        }
        REQUIRE(host.phase() == online_startup::Phase::HostPrepared);
        REQUIRE(hostWire.droppedSnapshotAcks == 1);
        REQUIRE(host.VerifyPreparedInventory());
        REQUIRE(guest.MatchesGuestInventoryAtActivation(expectedGuest));
        hostWire.arena.snapshot.phase = guestWire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
        host.Tick(now + 0.1);
        REQUIRE(host.CanSpawn());
        REQUIRE(host.Session() == session);
        REQUIRE(session->controller() == controller);
        REQUIRE(session->SnapshotForSeat(1, now)->run_id == guestSeat->run_id);
        REQUIRE(session->SnapshotForSeat(0, now)->arena == arenaNumber + 1);
        CHECK(hostGrid == expectedHost);
        CHECK(guestGrid == expectedGuest);
        CHECK(hostApplies == 1);
        CHECK(guestApplies == 1);
    }
}

namespace {
// A two-player online run played through its first arena to the vote, and saved there (HostSession::SaveResume): what
// the host's checkpoint holds for CONTINUE ONLINE RUN.
std::string SavedOnlineRun(const std::shared_ptr<const rm::Content>& content, int& nextStage, std::string& runId) {
    online_run::HostSession host(content, rm::Profile{}, rm::Capabilities::All());
    REQUIRE(host.SetArenaPool(online_maps::ArenaPool(*content)).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    const std::vector<rm::PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    double now = 2.0;
    for (; now < 300.0 && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            rm::KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.FinishArena(now).ok());
    const auto order = [&](int seat, online_run::CommandKind kind) {
        const auto revision = host.NextCommandRevision(seat);
        REQUIRE(revision);
        REQUIRE(host.ApplyCommand({seat, *revision, kind, 0}).status.ok());
    };
    for (int seat = 0; seat < 2; ++seat) order(seat, online_run::CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) order(seat, online_run::CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat)
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    for (int seat = 0; seat < 2; ++seat) order(seat, online_run::CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) order(seat, online_run::CommandKind::VoteRoute);
    nextStage = host.controller()->PlannedMapKey();
    runId = host.controller()->state().run_id;
    const auto saved = host.SaveResume();
    REQUIRE(saved);
    return *saved;
}
} // namespace

TEST_CASE("CONTINUE ONLINE RUN starts the saved run again with both players' own saved grids", "[online][online_startup][online_resume]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int nextStage = -1;
    std::string runId;
    const auto saved = SavedOnlineRun(content.content, nextStage, runId);
    REQUIRE(online_maps::Supported(nextStage));
    // The host publishes the saved run's next arena's budget, from a session made the bridge's way.
    const auto budget = online_run::ResumedArenaBudget(content.content, rm::Profile{}, rm::Capabilities::All(),
                                                       online_maps::ArenaPool(*content.content), {"uEm10"}, false, saved,
                                                       nextStage, 0.0);
    REQUIRE(budget);
    const auto first = FirstCoopBudget(*content.content);
    REQUIRE(first);
    CHECK(*first == kCoopBudget);  // the shipped first arena's co-op budget the tests above start from
    CHECK(*budget != *first);  // the second arena's, not a new run's first
    CHECK_FALSE(online_run::ResumedArenaBudget(content.content, rm::Profile{}, rm::Capabilities::All(),
                                               online_maps::ArenaPool(*content.content), {"uEm10"}, false, saved,
                                               nextStage == 0 ? 1 : 0, 0.0));  // another map than the saved run's
    CHECK_FALSE(online_run::ResumedArenaBudget(content.content, rm::Profile{}, rm::Capabilities::All(), {}, {"uEm10"}, false,
                                               "{}", nextStage, 0.0));

    PairedStartupPort hostWire(true), guestWire(false);
    for (auto* wire : {&hostWire, &guestWire}) {
        wire->arena.snapshot.stage = static_cast<std::uint8_t>(nextStage);
        wire->arena.snapshot.target = wire->arena.snapshot.remaining = *budget;
    }
    hostWire.peer = &guestWire; guestWire.peer = &hostWire;
    // What each player carried at the map travel; the new match gave them RE5's own loadout.
    online_inventory::Inventory hostSaved{}, guestSaved{};
    hostSaved[0] = {0x0102, 37, 0x03000002, 0x100, true};
    hostSaved[2] = {0x0305, 2, 0, 0, false};
    guestSaved[3] = {0x0103, 22, 0x02000001, 0, true};
    guestSaved[5] = {0x0201, 45, 0, 0, false};
    online_inventory::Inventory hostGrid{}, guestGrid{};
    hostGrid[0] = {0x0102, 50, 0, 0, true};
    guestGrid[0] = {0x0102, 50, 0, 0, true};
    int hostApplies = 0, guestApplies = 0, hostRestores = 0, guestRestores = 0, targetsMade = 0;
    auto callbacks = [&](online_inventory::Inventory& own, const online_inventory::Inventory& kept, int& applies, int& restores,
                         bool host) {
        Callbacks c;
        c.validateSelection = [](const auto&, bool, const auto&) { return true; };
        c.makeSandboxProfile = [](const auto&, const auto&, const auto&) -> std::optional<SandboxSetup> { return SandboxSetup{}; };
        c.readOwnGrid = [&own]() -> std::optional<online_inventory::Inventory> { return own; };
        c.makeTargets = [&targetsMade](auto&, const auto& h, const auto& g, const auto&, const auto&) -> std::optional<Targets> {
            ++targetsMade;  // a new run's starting kit: never for a saved run
            return Targets{h, g};
        };
        c.applyOwn = [&applies](const auto&, auto, auto) { ++applies; return Apply::Applied; };
        // The owner's restore (OnlineMapGear::Restore in the game): a tick waiting on the weapon switch, then its grid.
        c.prepareOwnInventory = [&own, &kept, &restores]() {
            if (++restores == 1) return Prepare::Pending;
            own = kept;
            return Prepare::Ready;
        };
        c.continued = true;
        c.resume = host ? saved : std::string();
        return c;
    };
    Bridge<PairedStartupPort> host(hostWire, callbacks(hostGrid, hostSaved, hostApplies, hostRestores, true));
    Bridge<PairedStartupPort> guest(guestWire, callbacks(guestGrid, guestSaved, guestApplies, guestRestores, false));
    REQUIRE(host.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, *budget, 0, nextStage, true));
    REQUIRE(guest.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, *budget, 0, nextStage, true));
    double now = 0;
    for (int step = 0; step < 300 && host.phase() != Phase::HostPrepared; ++step) {
        now = step * 0.1;
        host.Tick(now); guest.Tick(now);
        INFO("host phase=" << static_cast<int>(host.phase()) << " error=" << host.error()
             << " guest phase=" << static_cast<int>(guest.phase()) << " error=" << guest.error());
        REQUIRE(host.phase() != Phase::Aborted);
        REQUIRE(guest.phase() != Phase::Aborted);
    }
    REQUIRE(host.phase() == Phase::HostPrepared);
    REQUIRE(guest.phase() == Phase::GuestWaiting);
    CHECK(targetsMade == 0);
    CHECK(hostApplies == 0);  // both grids were already their own: verified, not written
    CHECK(guestApplies == 0);
    CHECK(hostRestores >= 2);
    CHECK(guestRestores >= 2);
    CHECK(hostGrid == hostSaved);
    CHECK(guestGrid == guestSaved);
    REQUIRE(host.VerifyPreparedInventory());
    REQUIRE(guest.MatchesGuestInventoryAtActivation(guestSaved));
    hostWire.arena.snapshot.phase = guestWire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    host.Tick(now + 0.1);
    REQUIRE(host.CanSpawn());
    auto* session = host.Session();
    REQUIRE(session);
    CHECK(session->remaining() == static_cast<int>(*budget));
    const auto& state = session->controller()->state();
    CHECK(state.run_id == runId);
    CHECK(state.arena_index == 2);
    const auto one = session->SeatPlayer(0), two = session->SeatPlayer(1);
    REQUIRE(one); REQUIRE(two);
    CHECK(one->character == "chris");
    CHECK(two->character == "sheva");
    CHECK(two->skin == "sheva_bsaa");
}

TEST_CASE("CONTINUE ONLINE RUN refuses another partner, a host without its save and a new run's budget check", "[online][online_startup][online_resume]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    int nextStage = -1;
    std::string runId;
    const auto saved = SavedOnlineRun(content.content, nextStage, runId);
    const auto budget = online_run::ResumedArenaBudget(content.content, rm::Profile{}, rm::Capabilities::All(),
                                                       online_maps::ArenaPool(*content.content), {"uEm10"}, false, saved,
                                                       nextStage, 0.0);
    REQUIRE(budget);
    int applies = 0;
    bool grantSeen = false;
    // A host going on needs its save; without `continued` the saved arena's budget is not a first arena's.
    {
        FakeWire wire(true);
        wire.arena.snapshot = {55, 1, *budget, *budget, netprobe::ArenaPhase::Preparing, static_cast<std::uint8_t>(nextStage)};
        auto c = TestCallbacks(applies, grantSeen);
        c.continued = true;
        Bridge<FakeWire> bridge(wire, std::move(c));
        CHECK_FALSE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, *budget, 0.0, nextStage));
        Bridge<FakeWire> fresh(wire, TestCallbacks(applies, grantSeen));
        CHECK_FALSE(fresh.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, *budget, 0.0, nextStage));
    }
    // The saved run's partner was Sheva: Jill is not its player.
    FakeWire wire(true);
    wire.arena.snapshot = {55, 1, *budget, *budget, netprobe::ArenaPhase::Preparing, static_cast<std::uint8_t>(nextStage)};
    wire.peer = Peer(Sel("jill", "jill_bsaa"));
    auto c = TestCallbacks(applies, grantSeen);
    c.continued = true;
    c.resume = saved;
    Bridge<FakeWire> bridge(wire, std::move(c));
    REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, *budget, 0.0, nextStage, true));
    bridge.Tick(0.0);
    wire.selection.ownAccepted = true;
    wire.selection.ownPending = false;
    bridge.Tick(1.0);
    CHECK(bridge.phase() == Phase::Aborted);
    CHECK(bridge.error() == "The saved run's characters are not these two players'.");
    CHECK(applies == 0);
}
