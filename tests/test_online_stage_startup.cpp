#include <algorithm>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_daily_two.h"
#include "../adapters/re5/src/online_match_roster.h"
#include "../adapters/re5/src/online_check.h"
#include "rm/rewards.h"
#include "../adapters/re5/src/online_enemy_list.h"
#include "../adapters/re5/src/online_stage_startup.h"
#include "../adapters/re5/src/online_stage_netprobe.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_map_rematch.h"
#include "../adapters/re5/src/online_shop_heals.h"
#include "online_startup_port.h"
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

// 2026-12-11 10:29:08 (the Deck, as guest, Shanty Town to Furnace Facility): a match came back for 64 ms with no match setup
// since the travel began, and its stage key was not the one left; the run stopped 36 s before both PCs' setups ran for the
// voted map. Every map RE5 loads runs its match setup first: a match without one is not the next map.
TEST_CASE("A map change waits on when a match comes back with no match setup since the travel began", "[online][online_continuation]") {
    using online_maps::Transfer;
    online_maps::Replay replay{1234, 7, 3, 95, 5, 10};  // from 5 to 3, ten setups so far
    CHECK(replay.Observe(1234, true, 8, -1, 40) == Transfer::WrongStage);
    CHECK_FALSE(replay.StaleOrigin(8, -1));  // not the stage left as far as its key says
    REQUIRE(replay.NoSetupSince(8, 10));
    CHECK(replay.previousGeneration == 8);
    CHECK(replay.Observe(1234, true, 8, -1, 40) == Transfer::OldMatch);  // still that match
    CHECK(replay.Observe(0, false, 8, -1, 41) == Transfer::Loading);     // it goes
    CHECK(replay.Observe(1234, true, 9, 3, 77) == Transfer::NewMatch);   // the voted map, after its setup
    // A match after a setup on another stage is wrong as before; so is one with the setups not counted.
    online_maps::Replay setUp{1234, 7, 3, 95, 5, 10};
    CHECK_FALSE(setUp.NoSetupSince(8, 11));
    CHECK(setUp.previousGeneration == 7);
    online_maps::Replay uncounted{1234, 7, 3, 95, 5};
    CHECK_FALSE(uncounted.NoSetupSince(8, -1));
    online_maps::Replay sameMatch{1234, 7, 3, 95, 5, 10};
    CHECK_FALSE(sameMatch.NoSetupSince(7, 10));
}

// 2026-12-11 10:28:33: the PC (host) ended arena 3 with its own player down; the Deck (guest) held the host's end message
// (sender 0) back, both games waited 35 s and fell out of the match. With a travel armed, the guest lets the host's end
// through at once and its own game's (sender -1) once it asks; the host only its own asked end; no travel, nothing.
TEST_CASE("The travel's end passes a player down on the guest at the host's end and on the host when it asks", "[online][online_continuation]") {
    using online_maps::TravelEndPasses;
    constexpr int kOwnGame = -1, kHostSeat = 0;
    // The guest, travel armed: the host's end passes before the guest asks; its own game's only once it asks.
    CHECK(TravelEndPasses(false, true, false, kHostSeat));
    CHECK_FALSE(TravelEndPasses(false, true, false, kOwnGame));
    CHECK(TravelEndPasses(false, true, true, kOwnGame));
    // The host: only once it asks, whoever sends it.
    CHECK_FALSE(TravelEndPasses(true, true, false, kOwnGame));
    CHECK_FALSE(TravelEndPasses(true, true, false, kHostSeat));
    CHECK(TravelEndPasses(true, true, true, kOwnGame));
    // No travel armed: a fall's end stays held on both.
    CHECK_FALSE(TravelEndPasses(false, false, false, kHostSeat));
    CHECK_FALSE(TravelEndPasses(true, false, true, kOwnGame));
}

// 2026-12-25 14:23:43, the Deck as guest on the trip to arena 4: the host's end passed at 43.651, the match stayed up 0.6 s,
// and the guest's shop, still ticked, read "inventory session changed" and stopped the run ("The destination could not be
// confirmed by both players."). The guest's old match is over at the host's end; the host's only at its own.
TEST_CASE("The guest's old match is over for the trip once the host's end comes in", "[online][online_continuation]") {
    using online_maps::OldMatchOver;
    constexpr bool kHost = true, kGuest = false;
    // OldMatchOver(host, ending, left, partner ends at the arm, partner ends now)
    // The guest: ticked until the host's end comes in (the count moves since the arm), or until it ends or left itself.
    CHECK_FALSE(OldMatchOver(kGuest, false, false, 4, 4));
    CHECK(OldMatchOver(kGuest, false, false, 4, 5));
    CHECK(OldMatchOver(kGuest, false, false, 0xFFFFFFFFu, 0));  // the count wrapping still moved
    CHECK(OldMatchOver(kGuest, true, false, 4, 4));
    CHECK(OldMatchOver(kGuest, false, true, 4, 4));
    // The host: the partner's end does not end its old match (its own end comes first; leaving before it is a stop).
    CHECK_FALSE(OldMatchOver(kHost, false, false, 4, 6));
    CHECK(OldMatchOver(kHost, true, false, 4, 4));
    CHECK(OldMatchOver(kHost, false, true, 4, 4));
}

// Discord 1585811167731912746 (MrPatriot, 0.4.0a, 2026-12-25 00:00:18): the host's player lay down as the vote's trip ended the
// match; the pair let go at once, the old stage still up, and the game's "continue?" screen came in place of the results. The
// fall stays hidden from the match's end until the old stage's players are gone, only for a trip.
TEST_CASE("A fall hidden as a trip ends the match stays hidden until the old stage's players are gone", "[online][online_continuation]") {
    // Keep(generation, onTrip, hidden, listed)
    online_maps::EndFallHold hold;
    // Bound through the match, the trip armed at the vote with the host's player down; the match ends.
    hold.Bound(7, false, false);
    hold.Bound(7, true, true);
    CHECK(hold.Keep(7, true, true, true));
    CHECK(hold.holding);
    // The stage stays up a few seconds: still held, whatever the fall reads as meanwhile.
    CHECK(hold.Keep(7, true, true, true));
    CHECK(hold.Keep(7, true, false, true));
    // The old match coming back as it ends (a new generation, the same players: Replay::StaleOrigin) does not let go.
    CHECK(hold.Keep(8, true, true, true));
    // Its players gone: let go, and not again until bound.
    CHECK_FALSE(hold.Keep(8, true, true, false));
    CHECK_FALSE(hold.holding);
    CHECK_FALSE(hold.Keep(8, true, true, true));
    CHECK_FALSE(hold.Keep(7, true, true, true));

    // The fall seen at the last bound tick starts it even when the first tick after reads it otherwise.
    online_maps::EndFallHold seenBound;
    seenBound.Bound(2, true, true);
    CHECK(seenBound.Keep(2, true, false, true));

    // Nobody down as the trip ends the match: nothing held (as before), and a fall after that comes too late.
    online_maps::EndFallHold nobody;
    nobody.Bound(3, true, false);
    CHECK_FALSE(nobody.Keep(3, true, false, true));
    CHECK_FALSE(nobody.Keep(3, true, true, true));

    // No trip: a match that ends by itself (both fell) is the game's own, as before; a fall hidden without a trip is not kept.
    online_maps::EndFallHold noTrip;
    noTrip.Bound(4, false, true);
    CHECK_FALSE(noTrip.Keep(4, true, true, true));

    // A STOP while the match is still on (the trip gone, onTrip false): let go at once, so the stop's own end goes through.
    online_maps::EndFallHold stopped;
    stopped.Bound(5, true, true);
    CHECK_FALSE(stopped.Keep(5, false, true, true));
    online_maps::EndFallHold stoppedLater;
    stoppedLater.Bound(5, true, true);
    CHECK(stoppedLater.Keep(5, true, true, true));
    CHECK_FALSE(stoppedLater.Keep(5, false, true, true));

    // Bound again in a match (a pair not bound for a moment): the hold starts over from that tick.
    online_maps::EndFallHold again;
    again.Bound(9, true, true);
    CHECK(again.Keep(9, true, true, true));
    again.Bound(9, true, false);
    CHECK_FALSE(again.holding);
    CHECK_FALSE(again.Keep(9, true, false, true));
}

TEST_CASE("A trip sees the partner gone once RE5 removed it or the Steam lobby holds this player alone for a second", "[online][online_continuation]") {
    // 2026-12-23, lobby 109775244189015183: the host's Steam lobby went to 1 member 13.2 s into the trip and stayed so.
    online_maps::PartnerGone gone;
    CHECK_FALSE(gone.Seen(2, false, true, 10.0));
    CHECK_FALSE(gone.Seen(1, false, false, 13.25));
    CHECK_FALSE(gone.Seen(1, false, false, 14.125));
    CHECK(gone.Seen(1, false, false, 14.25));
    // A count back to 2 (or not known) starts the second again; so does the partner's game speaking.
    online_maps::PartnerGone flicker;
    CHECK_FALSE(flicker.Seen(2, false, true, 0.5));
    CHECK_FALSE(flicker.Seen(1, false, false, 1.0));
    CHECK_FALSE(flicker.Seen(2, false, false, 1.5));
    CHECK_FALSE(flicker.Seen(1, false, false, 1.9));
    CHECK_FALSE(flicker.Seen(-1, false, false, 2.5));
    CHECK_FALSE(flicker.Seen(1, false, false, 2.75));
    CHECK_FALSE(flicker.Seen(1, false, true, 3.0));
    CHECK_FALSE(flicker.Seen(1, false, false, 3.5));
    CHECK_FALSE(flicker.Seen(1, false, false, 4.25));
    CHECK(flicker.Seen(1, false, false, 4.5));
    // A lobby at one since before the trip (an earlier Steam flap, the partner kept and talking): never "gone" by the count.
    online_maps::PartnerGone flapped;
    CHECK_FALSE(flapped.Seen(1, false, true, 1.0));
    CHECK_FALSE(flapped.Seen(1, false, false, 5.0));
    CHECK_FALSE(flapped.Seen(1, false, false, 9.0));
    // No lobby (0, -1) is not "alone": the guest whose own game left has none. RE5's removal is seen at once.
    online_maps::PartnerGone none;
    CHECK_FALSE(none.Seen(0, false, false, 1.0));
    CHECK_FALSE(none.Seen(0, false, false, 9.0));
    CHECK(none.Seen(2, true, true, 9.1));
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
// The shipped first arena's co-op budget: its route's 20 enemies times economy.json coop.enemy_mult (2.0 since 2026-12-20,
// the Fewer Enemies Online workshop; 2.5 from 2026-12-10, 2.0 from 2026-12-01, 1.5 before), as FirstCoopBudget reads it
// (checked below).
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
    std::vector<online_inventory::CellNotes> notesBegun;  // each snapshot's repair notes (N4 "repair")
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
    bool BeginSnapshot(const online_inventory::Inventory& grid, const online_inventory::CellNotes& notes = {}) {
        snapshotsBegun.push_back(grid);
        notesBegun.push_back(notes);
        inventory.snapshotPending = true;
        return true;
    }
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
    // Up to 9 at once (arena 1's threat cap of 6, times co-op's 1.5 since 2026-12-20), as "online combat: started" logs it.
    CHECK(bridge.Session()->alive_cap() == 9);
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
    // N4 "repair" (2026-12-10): a guest stops only when its game took no write at all, and says so.
    SECTION("guest whose game takes no write refuses the command and never acknowledges success") {
        FakeWire wire(false);
        wire.peer = Peer(Sel("chris", "chris_bsaa"));
        Bridge<FakeWire> bridge(wire, TestCallbacks(applies, grantSeen, Apply::Partial));
        REQUIRE(bridge.Begin(content.content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, kCoopBudget, 0.0));
        bridge.Tick(0.0);
        wire.selection.ownAccepted = true;
        bridge.Tick(1.0);
        online_inventory::Message command;
        command.revision = 1;
        command.inventory[0] = {0x0201, 30};  // the grid read stays empty: nothing was written
        wire.command = command;
        bridge.Tick(2.0);
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "The guest's game refused every write of its starting inventory (the guest's log says why).");
        CHECK_FALSE(wire.commandAccepted);
        CHECK(wire.commandAcks == 1);
        CHECK(applies == 1);
    }
    SECTION("guest whose partial apply left its bag as the host's copy acknowledges it") {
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
        CHECK(bridge.phase() == Phase::GuestWaiting);
        CHECK(wire.commandAccepted);
        CHECK(bridge.TakeRepairs().empty());  // nothing differs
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
    bool setBackRefused = false;
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.readOwnGrid = [&grid]() -> std::optional<online_inventory::Inventory> { return grid; };
    callbacks.applyOwn = [&](const online_inventory::Inventory& target, auto, std::uint32_t revision) {
        ++applies;
        if (revision != 1 && setBackRefused) return Apply::Refused;
        grid = target;  // the owner's write, as the game holds it after
        return Apply::Applied;
    };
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
    // What a write while held does (the bow's arrows went on): N4 "repair" (2026-12-10) sets it back to the host's copy,
    // the start goes on, the player is told, and the guest's readback tells the host what it found.
    const auto name = [](std::uint16_t id) { return id == 0x010F ? std::string("Longbow") : std::string("?"); };
    SECTION("a write while held is set back to the host's copy") {
        grid[1].count = 35;
        bridge.Tick(4.0);
        CHECK(bridge.phase() == Phase::GuestWaiting);
        CHECK(grid == command.inventory);
        CHECK(applies == 2);
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 1);
        CHECK(repairs[0].kind == online_start_repair::Kind::SetBack);
        CHECK(online_start_repair::PlayerLine(repairs[0], false, name) == "Your Longbow: 35 -> 1, as the host has it.");
        CHECK(online_start_repair::LogText(repairs[0]) ==
              "this machine's bag differed from the agreed copy and was set back to it: cell 2 010F: agreed x1, bag x35");
        wire.inventory.snapshotAcknowledged = 1;
        bridge.Tick(5.0);
        REQUIRE(wire.notesBegun.size() == 2);
        CHECK(wire.notesBegun[1][1] == online_inventory::CellNote{online_inventory::CellNote::kCount, 35});
        CHECK(bridge.MatchesGuestInventoryAtActivation(command.inventory));
    }
    SECTION("a write the game will not set back becomes the agreed copy") {
        setBackRefused = true;
        grid[1].count = 35;
        bridge.Tick(4.0);
        CHECK(bridge.phase() == Phase::GuestWaiting);
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 1);
        CHECK(repairs[0].kind == online_start_repair::Kind::Kept);
        CHECK(online_start_repair::PlayerLine(repairs[0], false, name) == "Your Longbow: 1 -> 35, as your game took it.");
        wire.inventory.snapshotAcknowledged = 1;
        bridge.Tick(5.0);
        REQUIRE(wire.snapshotsBegun.size() == 2);
        CHECK(wire.snapshotsBegun[1] == grid);  // the host learns the guest's bag from its readback
        CHECK(bridge.MatchesGuestInventoryAtActivation(grid));
    }
    SECTION("a change seen only as the arena starts becomes the agreed copy") {
        wire.inventory.snapshotAcknowledged = 1;
        bridge.Tick(4.0);
        grid[1].count = 35;
        wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
        CHECK_FALSE(bridge.MatchesGuestInventoryAtActivation(grid));
        REQUIRE(bridge.KeepGuestBagAtActivation(grid));
        CHECK(bridge.MatchesGuestInventoryAtActivation(grid));
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 1);
        CHECK(online_start_repair::PlayerLine(repairs[0], false, name) == "Your Longbow: 1 -> 35, as your game took it.");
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

// N4 "repair" (2026-12-10): a change after the acknowledged write is set back once, then kept as the agreed copy; only an
// unreadable grid (the session gone) stops the start.
TEST_CASE("startup repairs an inventory changed after its acknowledged local write", "[online][online_startup]") {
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
        CHECK(bridge.phase() == Phase::Inventory);
        CHECK(applies == 2);  // the set-back
        CHECK(localGrid == online_inventory::Inventory{});
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 1);
        CHECK(repairs[0].kind == online_start_repair::Kind::SetBack);
        REQUIRE(repairs[0].changes.size() == 1);
        CHECK(repairs[0].changes[0].found.item == 5);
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
        localGrid[0] = {0x0201, 7};
        CHECK(bridge.VerifyPreparedInventory());  // set back
        CHECK(localGrid == online_inventory::Inventory{});
        localGrid[0] = {0x0201, 9};
        CHECK(bridge.VerifyPreparedInventory());  // one set-back a start: this one is kept
        CHECK(localGrid[0].count == 9);
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 2);
        CHECK(repairs[0].kind == online_start_repair::Kind::SetBack);
        CHECK(repairs[1].kind == online_start_repair::Kind::Kept);
        CHECK(bridge.phase() == Phase::HostPrepared);
        guardValid = false;
        CHECK_FALSE(bridge.VerifyPreparedInventory());
        CHECK(bridge.phase() == Phase::Aborted);
        CHECK(bridge.error() == "The host's inventory could not be read; the session changed.");
        CHECK_FALSE(bridge.CanSpawn());
    }
    SECTION("host's copy follows a guest readback that differs from it") {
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
        snapshot.inventory[0] = {0x0201, 5};
        snapshot.notes[3] = {online_inventory::CellNote::kItem, 0x0106};  // what the guest set back in cell 4
        wire.snapshot = snapshot;
        bridge.Tick(3.0);
        CHECK(bridge.phase() == Phase::HostPrepared);
        CHECK(wire.snapshotAccepted);
        const auto repairs = bridge.TakeRepairs();
        REQUIRE(repairs.size() == 2);
        CHECK(repairs[0].kind == online_start_repair::Kind::PartnerSetBack);
        CHECK(online_start_repair::LogText(repairs[0]) ==
              "the guest's bag differed from the host's copy and the guest set it back: cell 4: agreed 0000 x0, bag 0106 (its count not sent)");
        CHECK(repairs[1].kind == online_start_repair::Kind::PartnerKept);
        CHECK(online_start_repair::LogText(repairs[1]) ==
              "the guest's bag stays as its game took it; the host's copy follows it: cell 1: agreed 0000 x0, bag 0201 x5");
        CHECK(online_start_repair::PlayerLine(repairs[1], true, {}).empty());  // the partner's bag: the log only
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
    SECTION("guest sets a changed inventory back and goes on acknowledging") {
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
        CHECK(bridge.phase() == Phase::GuestWaiting);
        CHECK(localGrid == command.inventory);
        CHECK(wire.commandAcks > acks);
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

using rmre5::test::PairedStartupPort;

TEST_CASE("group startup waits for each owner's selection and verified inventory", "[online][online_startup][coop]") {
    struct HostPort : PairedStartupPort {
        using PairedStartupPort::PairedStartupPort;
        std::array<HostPort*, 3> links{};
        HostPort& PeerPort(int p) { return p ? *links.at(p) : *this; }
    };
    const int players = GENERATE(3, 4);
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    const auto budget = FirstCoopBudget(*content.content, 0, players);
    REQUIRE(budget);
    REQUIRE(FirstCoopAscension(*content.content, *budget, 0, players) == 0);
    std::array<std::unique_ptr<HostPort>, 3> hosts;
    std::array<std::unique_ptr<PairedStartupPort>, 3> clients;
    std::array<std::unique_ptr<Bridge<PairedStartupPort>>, 3> guests;
    std::array<online_inventory::Inventory, 4> grids{};
    std::array<int, 4> applies{};
    const std::vector<std::string> packs{"matilda", "rev_handgun"};
    const std::array<rm::StringSet, 4> owned{{{}, {}, {"matilda"}, {"rev_handgun"}}};
    auto callbacks = [&](int seat) {
        grids[seat][0] = {0x0102, 50, 0x0A000005, 0x200, true};
        grids[seat][1] = {0x0201, 10, 0, 0, false};
        Callbacks c;
        c.players = players;
        c.packCatalog = packs;
        c.validateSelection = [](const auto&, bool, const auto&) { return true; };
        c.makeSandboxProfile = [](const auto&, const auto&, const auto&) -> std::optional<SandboxSetup> { return SandboxSetup{}; };
        c.readOwnGrid = [&, seat] { return std::optional{grids[seat]}; };
        c.makeTargets = [](auto&, const auto& host, const auto& guest, const auto&, const auto&) {
            Targets t{host, guest};
            t.host[1].count = 1;
            t.guest[1].count = 2;
            return std::optional{t};
        };
        c.makeGuestTarget = [](auto&, int owner, auto grid, const auto&) {
            grid[1].count = static_cast<std::uint16_t>(owner + 1);
            return std::optional{grid};
        };
        c.applyOwn = [&, seat](const auto& target, auto epoch, auto revision) {
            if (epoch != 55 || revision != 1) return Apply::Refused;
            ++applies[seat];
            grids[seat] = target;
            return Apply::Applied;
        };
        return c;
    };
    const auto pick = [&](int seat) {
        auto s = Sel("chris", "chris_bsaa");
        s.weaponCount = 7;  // pack bits cross a byte boundary without changing ordinary unlocks
        s.unlockedWeapons[0] = 1;
        REQUIRE(online_selection::PutPacks(s, packs, owned[seat]));
        return s;
    };
    const int last = players - 2;
    for (int p = 0; p <= last; ++p) {
        hosts[p] = std::make_unique<HostPort>(true, *budget);
        clients[p] = std::make_unique<PairedStartupPort>(false, *budget);
        auto& h = *hosts[p];
        auto& g = *clients[p];
        h.peer = &g;
        g.peer = &h;
        h.binding.peerSlot = h.arena.peerSlot = g.binding.localSlot = g.arena.localSlot = static_cast<std::uint8_t>(p + 1);
        h.binding.peerChallenge = g.binding.localChallenge = 202u + p;
        hosts[0]->links[p] = &h;
        guests[p] = std::make_unique<Bridge<PairedStartupPort>>(g, callbacks(p + 1));
        REQUIRE(guests[p]->Begin(content.content, rm::Capabilities::All(), pick(p + 1), 55, *budget, 0));
    }
    hosts[last]->dropFirstSnapshotAck = true;
    Bridge<HostPort> host(*hosts[0], callbacks(0));
    REQUIRE(host.Begin(content.content, rm::Capabilities::All(), pick(0), 55, *budget, 0));
    double now = 0;
    bool waited = false;
    for (int tick = 0; tick < 300 && host.phase() != Phase::HostPrepared; ++tick) {
        now = tick * 0.1;
        host.Tick(now);
        INFO(host.error());
        REQUIRE(host.phase() != Phase::Aborted);
        CHECK_FALSE(host.CanSpawn());
        for (int p = 0; p <= last; ++p) {
            if (p == last && tick < 25) continue;
            guests[p]->Tick(now);
            INFO(guests[p]->error());
            REQUIRE(guests[p]->phase() != Phase::Aborted);
        }
        if (tick < 25) CHECK(host.phase() == Phase::Selection);
        if (hosts[last]->droppedSnapshotAcks && !clients[last]->Inventory().snapshotAcknowledged) {
            waited = true;
            CHECK(host.phase() == Phase::Inventory);
        }
    }
    REQUIRE(waited);
    REQUIRE(host.phase() == Phase::HostPrepared);
    REQUIRE(host.VerifyPreparedInventory());
    for (int p = 0; p <= last; ++p) {
        REQUIRE(guests[p]->MatchesGuestInventoryAtActivation(grids[p + 1]));
        hosts[p]->arena.snapshot.phase = clients[p]->arena.snapshot.phase = netprobe::ArenaPhase::Active;
    }
    host.Tick(now + 0.1);
    REQUIRE(host.CanSpawn());
    REQUIRE(host.Session());
    REQUIRE(host.Coordinator());
    CHECK(host.Session()->Seats() == players);
    CHECK(host.Coordinator()->Seats() == players);
    for (int seat = 0; seat < players; ++seat) {
        CHECK(host.Coordinator()->Member(seat) == seat);
        CHECK(applies[seat] == 1);
        CHECK(grids[seat][1].count == seat + 1);
        rm::OfferContext offer;
        offer.content = content.content.get();
        offer.online = true;
        offer.online_seat = seat;
        offer.installed_named = host.Session()->SeatPacks(seat);
        REQUIRE(offer.installed_named);
        CHECK(*offer.installed_named == owned[seat]);
        for (const auto& id : packs) {
            const auto* gun = offer.content->FindNamedWeapon(id);
            REQUIRE(gun);
            CHECK(rm::NamedAvailable(offer, *gun) == (owned[seat].count(id) != 0));
        }
    }
    // A P3/P4 mismatch is visible on the host's card and on that owner's card.
    for (int own = 0; own < players; ++own) {
        std::vector<int> seen;
        const auto inspect = [&](int seat, const auto* selection) {
            REQUIRE(selection);
            CHECK(*selection == pick(seat));
            seen.push_back(seat);
            CHECK(online_roster::PlayerLabel(seat) == std::array<std::string, 4>{"P1", "P2", "P3", "P4"}[seat]);
            online_check::Want want;
            online_check::Have have;
            have.perks.emplace();
            if (seat >= 2) want.perks.insert("barry_magnum_specialist");
            const auto rows = online_check::Differences(*content.content, want, have, online_roster::PlayerLabel(seat) + ": ");
            REQUIRE(rows.size() == (seat >= 2 ? 1u : 0u));
            if (!rows.empty()) CHECK(rows[0].bad.starts_with(online_roster::PlayerLabel(seat)));
        };
        if (own) online_check::StartupSeats(*guests[own - 1], players, own, inspect);
        else online_check::StartupSeats(host, players, own, inspect);
        if (own) CHECK(seen == std::vector<int>{own});
        else CHECK(seen.size() == static_cast<std::size_t>(players));
    }
}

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
            // The last arena's kills' HP, not applied before the map change (the owner hurt at its end), land here; an owner
            // at full then would have let them go (OwnerHeals::LetGoCombatAtFull, tests/test_online_stage_ui.cpp).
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
// the host's checkpoint holds for CONTINUE ONLINE RUN. `won`: saved as the arena was won instead (SaveCleared), and `nextStage`
// is that arena's own map.
std::string SavedOnlineRun(const std::shared_ptr<const rm::Content>& content, int& nextStage, std::string& runId, bool won = false) {
    online_run::HostSession host(content, rm::Profile{}, rm::Capabilities::All());
    REQUIRE(host.SetArenaPool(online_maps::ArenaPool(*content)).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    const std::vector<rm::PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    const std::uint32_t opened = host.OpeningBudget();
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
    if (won) {
        nextStage = host.controller()->PlannedMapKey();
        runId = host.controller()->state().run_id;
        const auto cleared = host.SaveCleared(opened);
        REQUIRE(cleared);
        return *cleared;
    }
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
    // Saved at the map travel, or the moment arena 1 was won (desk online-3: both PCs come back to its reward).
    const bool won = GENERATE(false, true);
    CAPTURE(won);
    int nextStage = -1;
    std::string runId;
    const auto saved = SavedOnlineRun(content.content, nextStage, runId, won);
    REQUIRE(online_maps::Supported(nextStage));
    // The host publishes the saved run's next arena's budget, from a session made the bridge's way.
    const auto budget = online_run::ResumedArenaBudget(content.content, rm::Profile{}, rm::Capabilities::All(),
                                                       online_maps::ArenaPool(*content.content), {"uEm10"}, false, saved,
                                                       nextStage, 0.0);
    REQUIRE(budget);
    const auto first = FirstCoopBudget(*content.content);
    REQUIRE(first);
    CHECK(*first == kCoopBudget);  // the shipped first arena's co-op budget the tests above start from
    CHECK((*budget == *first) == won);  // the second arena's, not a new run's first; a won one's own again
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
    CHECK(session->OpeningBudget() == *budget);
    CHECK(session->ResumedCleared() == won);
    CHECK(session->active() == !won);  // a won arena has nothing left to fight
    const auto& state = session->controller()->state();
    CHECK(state.run_id == runId);
    CHECK(state.arena_index == (won ? 1 : 2));
    if (won) {
        CHECK(session->Tick(now + 1.0, {{0, {0, 0, 0}}, {1, {100, 0, 0}}}).empty());
        const auto result = session->FinishArena(now + 2.0);  // its result as it was, then each player's reward
        REQUIRE(result.ok());
        CHECK(result->arena == 1);
        CHECK_FALSE(session->ResumedCleared());
    }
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
    CHECK(bridge.error() == "The saved run's characters do not match these players.");
    CHECK(applies == 0);
}

// The 11 Dec evening's stop (2026-12-19, Online: The Next Things, o-fix "first"): a host at Ascension 8 (Crowded among its
// debuffs) had its first arena of 63 refused, "Advertised enemy budget differs: the run's 63, advertised 50", as both sides
// reckoned the first budget without Ascension. Every online try that host made stopped there.
namespace {
// The host's start up to its session (as the first test above), the host's run at Ascension `profileLevel`, the start's own
// reckoning at `bridgeLevel`. Returns the bridge's phase once arena 1 should run, and its session's enemies.
std::pair<Phase, int> HostStartAtAscension(const std::shared_ptr<const rm::Content>& content, int profileLevel, int bridgeLevel,
                                           std::string* error = nullptr) {
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(true);
    wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.ascension = bridgeLevel;
    callbacks.makeSandboxProfile = [profileLevel](const auto& host, const auto& guest, const auto&) -> std::optional<SandboxSetup> {
        SandboxSetup setup;
        setup.profile.ascension.open = profileLevel;  // the host's Ascension, as OnlineRunProfile copies it (pick -1: the highest)
        setup.host.unlocked_perks.insert("supply_grenades");
        setup.host.equipped = host.equipped;
        setup.guest.equipped = guest.equipped;
        return setup;
    };
    const auto budget = FirstCoopBudget(*content, bridgeLevel);
    if (!budget) return {Phase::Idle, -1};
    wire.arena.snapshot.target = wire.arena.snapshot.remaining = *budget;
    Bridge<FakeWire> bridge(wire, std::move(callbacks));
    if (!bridge.Begin(content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, *budget, 0.0)) return {Phase::Idle, -1};
    bridge.Tick(0.0);
    wire.selection.ownAccepted = true;
    wire.selection.ownPending = false;
    online_inventory::Message snapshot;
    snapshot.revision = 1;
    wire.snapshot = snapshot;
    bridge.Tick(1.0);
    bridge.Tick(2.0);
    wire.inventory.acknowledged = 1;
    bridge.Tick(3.0);
    snapshot.revision = 2;
    wire.snapshot = snapshot;
    bridge.Tick(3.1);
    wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    bridge.Tick(4.0);
    if (error) *error = bridge.error();
    return {bridge.phase(), bridge.Session() ? bridge.Session()->remaining() : -1};
}
}  // namespace

TEST_CASE("a host at an Ascension level with Crowded starts its online run (the first budget counts Ascension)",
          "[online][online_startup][ascension]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    const auto& asc = content.content->economy().ascension;
    int crowded = -1;  // the first level whose debuffs crowd the arenas
    for (int level = 1; level <= asc.Levels() && crowded < 0; ++level) {
        if (rm::ResolveAscension(asc, level).budget_mult > 1.0) crowded = level;
    }
    REQUIRE(crowded > 0);
    REQUIRE(crowded <= 8);  // the 11 Dec host's level had it
    const auto plain = FirstCoopBudget(*content.content, 0);
    const auto crowd = FirstCoopBudget(*content.content, crowded);
    REQUIRE(plain);
    REQUIRE(crowd);
    CHECK(*plain == kCoopBudget);
    CHECK(FirstCoopBudget(*content.content, crowded - 1) == plain);  // the levels below it leave the arena as it was
    CHECK(*crowd == static_cast<std::uint32_t>(std::lround(kCoopBudget * rm::ResolveAscension(asc, crowded).budget_mult)));
    CHECK(*crowd != *plain);
    CHECK(FirstCoopBudget(*content.content, 8) == crowd);  // the 11 Dec host's level (63 then, at 2.5; 50 at 2.0, Crowded 1.25)
    CHECK_FALSE(FirstCoopBudget(*content.content, -1));

    SECTION("the host's start reckons at its own level: arena 1 runs with the Crowded budget") {
        std::string error;
        const auto [phase, remaining] = HostStartAtAscension(content.content, 8, 8, &error);
        INFO(error);
        CHECK(phase != Phase::Aborted);
        CHECK(remaining == static_cast<int>(*crowd));
    }
    SECTION("reckoned without Ascension, as before: the 11 Dec stop") {
        std::string error;
        const auto [phase, remaining] = HostStartAtAscension(content.content, 8, 0, &error);
        CHECK(phase == Phase::Aborted);
        CHECK(error.find("Advertised enemy budget differs") != std::string::npos);
        CHECK(error.find("the run's " + std::to_string(*crowd) + ", advertised " + std::to_string(*plain)) != std::string::npos);
    }
    SECTION("a host at level 0 starts as it always did") {
        const auto [phase, remaining] = HostStartAtAscension(content.content, 0, 0);
        CHECK(phase != Phase::Aborted);
        CHECK(remaining == static_cast<int>(kCoopBudget));
    }
    SECTION("the guest finds the level from the host's advertised budget, its lobby's first") {
        CHECK(FirstCoopAscension(*content.content, *crowd, 8) == 8);
        CHECK(FirstCoopAscension(*content.content, *crowd, 0) == crowded);  // a lobby that says nothing: the lowest level that makes it
        CHECK(FirstCoopAscension(*content.content, *plain, 8) == 0);        // a host whose level is not the lobby's
        CHECK(FirstCoopAscension(*content.content, *plain, 0) == 0);
        CHECK_FALSE(FirstCoopAscension(*content.content, 999, 0));          // no level's: the guest waits, and says so
        CHECK_FALSE(FirstCoopAscension(*content.content, 0, 0));
    }
}

// START AT (desk online-2, the Online: Next Moves workshop's B1, 2026-12-20): both bridges expect the boss alone
// (online_start_at::kBudget) on the boss's stage both loaded; the host's session opens at that arena with its boss.
namespace {
struct StartAtOutcome {
    bool begun = false;
    Phase phase = Phase::Idle;
    int remaining = -1, startedAt = -1, arena = -1;
    std::string boss, error;
};
StartAtOutcome HostStartsAt(const std::shared_ptr<const rm::Content>& content, int startAt, int stage, std::uint32_t budget) {
    StartAtOutcome out;
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(true);
    wire.peer = Peer(Sel("sheva", "sheva_bsaa"));
    wire.arena.snapshot.stage = stage;
    wire.arena.snapshot.target = wire.arena.snapshot.remaining = budget;
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.startAt = startAt;
    callbacks.bossStages = rmre5::online_bosses::SupportedStages();
    callbacks.runLength = "short";
    Bridge<FakeWire> bridge(wire, std::move(callbacks));
    out.begun = bridge.Begin(content, rm::Capabilities::All(), Sel("chris", "chris_bsaa"), 55, budget, 0.0, stage);
    if (!out.begun) return out;
    bridge.Tick(0.0);
    wire.selection.ownAccepted = true;
    wire.selection.ownPending = false;
    online_inventory::Message snapshot;
    snapshot.revision = 1;
    wire.snapshot = snapshot;
    bridge.Tick(1.0);
    bridge.Tick(2.0);
    wire.inventory.acknowledged = 1;
    bridge.Tick(3.0);
    snapshot.revision = 2;
    wire.snapshot = snapshot;
    bridge.Tick(3.1);
    wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    bridge.Tick(4.0);
    out.phase = bridge.phase();
    out.error = bridge.error();
    if (const auto* session = bridge.Session()) {
        out.remaining = session->remaining();
        out.startedAt = session->controller() ? session->controller()->StartedAt() : -1;
        out.arena = session->controller() ? session->controller()->state().arena_index : -1;
        out.boss = session->Boss() ? session->Boss()->unit_class : std::string();
    }
    return out;
}
bool GuestBegins(const std::shared_ptr<const rm::Content>& content, int startAt, int stage, std::uint32_t budget) {
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(false);
    wire.arena.snapshot.stage = stage;
    wire.arena.snapshot.target = wire.arena.snapshot.remaining = budget;
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.startAt = startAt;
    Bridge<FakeWire> bridge(wire, std::move(callbacks));
    return bridge.Begin(content, rm::Capabilities::All(), Sel("sheva", "sheva_bsaa"), 55, budget, 0.0, stage);
}
}  // namespace

TEST_CASE("START AT: the host opens at Aheri's arena 8 with her alone, and the guest expects the same one enemy",
          "[online][online_startup][online_start_at]") {
    const auto content = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(content.ok());
    const auto kBudget = rmre5::online_start_at::kBudget;
    SECTION("the host's start: arena 8, her alone, a developer run") {
        const auto out = HostStartsAt(content.content, 8, 511, kBudget);
        INFO(out.error);
        REQUIRE(out.begun);
        CHECK(out.phase != Phase::Aborted);
        CHECK(out.startedAt == 8);
        CHECK(out.arena == 8);
        CHECK(out.boss == "uEm42");
        CHECK(out.remaining == static_cast<int>(kBudget));
    }
    SECTION("a host without START AT on the same lobby budget is refused at once (no run with one enemy by mistake)") {
        CHECK_FALSE(HostStartsAt(content.content, 0, 511, kBudget).begun);
    }
    SECTION("the guest: START AT from the host's lobby expects the boss alone; without it, the normal budget") {
        CHECK(GuestBegins(content.content, 8, 511, kBudget));
        CHECK_FALSE(GuestBegins(content.content, 0, 511, kBudget));  // a guest that missed the lobby's value waits, and says so
        CHECK_FALSE(GuestBegins(content.content, 8, 511, kCoopBudget));
        CHECK(GuestBegins(content.content, 0, 511, kCoopBudget));
    }
}

// DAILY FOR TWO (desk online-2, the Online: Next Moves workshop's D1 "pair", 2026-12-20): the host's bridge hands the day to
// its session (Callbacks::daily -> HostSession::SetDaily), which starts the day's co-op daily when the two selections are the
// day's seats (each PC's online_daily::SeatOf: the host the day's own, the guest the partner's) at no Ascension's budget;
// another pair stops the start on both sides, and a saved run going on never takes the day.
namespace {
struct DailyStart {
    bool begun = false;
    Phase phase = Phase::Idle;
    std::string error, daily, seed;
    int remaining = -1;
    std::vector<std::string> seat0, seat1;
};
DailyStart HostStartsDaily(const std::shared_ptr<const rm::Content>& content, const std::string& date,
                           const online_selection::Selection& local, const online_selection::Selection& peer) {
    DailyStart out;
    int applies = 0;
    bool grantSeen = false;
    FakeWire wire(true);
    wire.peer = Peer(peer);
    // The adapter's real start: native rematch, the session's pool the route pool (campaign areas too), the stage loaded the
    // day's first map of the daily's start maps (the host's ONLINE CO-OP row's draw; online_maps::DailyPool since 2026-12-28).
    const rm::DailyPlan plan = rm::PlanDaily(*content, date);
    const int stage = plan.has_partner() ? rm::DailyFirstStage(plan, online_maps::DailyPool(*content)) : 0;
    wire.arena.snapshot.stage = stage;
    auto callbacks = TestCallbacks(applies, grantSeen);
    callbacks.arenaPool = online_maps::RoutePool(*content, true, true);
    // The classes the adapter allows with more enemies on (OnlineEnemyClasses): each route map's own, so the day's first map
    // (any of online_maps::DailyPool since 2026-12-28, a campaign area too) has its enemies.
    for (const int key : online_maps::RoutePool(*content, true, true)) {
        const rm::MapDef* map = content->FindMapByStage(key);
        if (map == nullptr || map->boss) continue;
        for (const auto& enemy : map->roster)
            if (!enemy.offline && enemy.weight > 0 &&
                std::find(callbacks.enemyClasses.begin(), callbacks.enemyClasses.end(), enemy.unit_class) == callbacks.enemyClasses.end())
                callbacks.enemyClasses.push_back(enemy.unit_class);
    }
    callbacks.daily = date;
    callbacks.runLength = date.empty() ? "" : "long";  // a length this profile has not opened: the day's rules in a daily
    Bridge<FakeWire> bridge(wire, std::move(callbacks));
    out.begun = bridge.Begin(content, rm::Capabilities::All(), local, 55, kCoopBudget, 0.0, stage, true);
    if (!out.begun) return out;
    bridge.Tick(0.0);
    wire.selection.ownAccepted = true;
    wire.selection.ownPending = false;
    online_inventory::Message snapshot;
    snapshot.revision = 1;
    wire.snapshot = snapshot;
    bridge.Tick(1.0);
    bridge.Tick(2.0);
    wire.inventory.acknowledged = 1;
    bridge.Tick(3.0);
    snapshot.revision = 2;
    wire.snapshot = snapshot;
    bridge.Tick(3.1);
    wire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
    bridge.Tick(4.0);
    out.phase = bridge.phase();
    out.error = bridge.error();
    if (auto* session = bridge.Session()) {
        out.remaining = session->remaining();
        if (const auto* run = session->controller()) {
            out.daily = run->state().daily_date;
            out.seed = std::to_string(run->state().seed);
        }
        for (int seat = 0; seat < 2; ++seat) {
            (void)session->WithSeatRun(seat, [&](rm::RunController& run) {
                auto& perks = seat == 0 ? out.seat0 : out.seat1;
                for (const auto& [id, stacks] : run.state().perks) perks.push_back(id);
            });
        }
    }
    return out;
}
online_selection::Selection SeatSel(const OnlinePick& pick) { return Sel(pick.character.c_str(), pick.skin.c_str()); }
}  // namespace

TEST_CASE("DAILY FOR TWO: the host's bridge starts the day's co-op daily with the day's two seats, and nothing else",
          "[online][online_startup][daily-two]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string date = GENERATE(std::string("2026-12-20"), std::string("2026-12-24"), std::string("2027-01-03"));
    INFO(date);
    const rm::DailyPlan plan = rm::PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    const auto hostSeat = online_daily::SeatOf(plan, true), guestSeat = online_daily::SeatOf(plan, false);
    REQUIRE(hostSeat);
    REQUIRE(guestSeat);
    REQUIRE(FirstCoopBudget(*loaded.content, 0) == kCoopBudget);  // a daily plays at no Ascension: the plain first budget
    SECTION("the day's two seats: the day's run, seed and perks for each seat") {
        const auto out = HostStartsDaily(loaded.content, date, SeatSel(*hostSeat), SeatSel(*guestSeat));
        INFO(out.error);
        REQUIRE(out.begun);
        CHECK(out.phase != Phase::Aborted);
        CHECK(out.daily == date);
        CHECK(out.seed == std::to_string(plan.seed));
        CHECK(out.remaining == static_cast<int>(kCoopBudget));
        for (const std::string& id : plan.perks) CHECK(std::count(out.seat0.begin(), out.seat0.end(), id) == 1);
        for (const std::string& id : plan.partner_perks) CHECK(std::count(out.seat1.begin(), out.seat1.end(), id) == 1);
    }
    SECTION("the seats swapped, or a guest in its own pick: the start stops") {
        const auto swapped = HostStartsDaily(loaded.content, date, SeatSel(*guestSeat), SeatSel(*hostSeat));
        CHECK(swapped.phase == Phase::Aborted);
        CHECK(swapped.error.find("the daily run for two of " + date) != std::string::npos);  // SetDaily took the day; Start refused the pair
        const auto own = HostStartsDaily(loaded.content, date, SeatSel(*hostSeat), Sel("chris", "chris_bsaa"));
        if (guestSeat->character != "chris") CHECK(own.phase == Phase::Aborted);
    }
    SECTION("a day with no daily: SetDaily refuses and the start stops") {
        const auto out = HostStartsDaily(loaded.content, "2026-02-30", SeatSel(*hostSeat), SeatSel(*guestSeat));
        CHECK(out.phase == Phase::Aborted);
        CHECK(out.error.find("DAILY FOR TWO") != std::string::npos);
    }
    SECTION("no day: the same two make a normal run") {
        const auto out = HostStartsDaily(loaded.content, "", Sel("chris", "chris_bsaa"), Sel("sheva", "sheva_bsaa"));
        INFO(out.error);
        CHECK(out.phase != Phase::Aborted);
        CHECK(out.daily.empty());
    }
}

TEST_CASE("DAILY FOR TWO: the lobby's day, each PC's seat and its pick at the startup", "[online][daily-two]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    // The lobby carries the day as digits (online_sessions' values are digits only), and back.
    CHECK(online_daily::LobbyValue("2026-12-20") == 20261220u);
    CHECK(online_daily::DateOf(20261220u) == "2026-12-20");
    CHECK(online_daily::DateOf(online_daily::LobbyValue("2028-02-29")) == "2028-02-29");
    CHECK(online_daily::LobbyValue("") == 0u);
    CHECK(online_daily::LobbyValue("2026-02-30") == 0u);
    CHECK(online_daily::LobbyValue("20261220") == 0u);
    CHECK(online_daily::DateOf(0).empty());
    CHECK(online_daily::DateOf(20260230u).empty());
    CHECK(online_daily::DateOf(2026122u).empty());
    CHECK(online_daily::DateOf(202612201u).empty());
    CHECK(online_daily::Chip("2026-12-20") == "DAILY FOR TWO   20 DEC 2026");
    // The seats: the host the day's own, the guest the partner's, each with the day's perks for it; none without a partner.
    const rm::DailyPlan plan = rm::PlanDaily(content, "2026-12-20");
    REQUIRE(plan.has_partner());
    const auto host = online_daily::SeatOf(plan, true), guest = online_daily::SeatOf(plan, false);
    REQUIRE(host);
    REQUIRE(guest);
    CHECK(host->character == plan.character_id);
    CHECK(host->skin == plan.skin_id);
    CHECK(guest->character == plan.partner_character_id);
    CHECK(guest->skin == plan.partner_skin_id);
    CHECK(&online_daily::SeatPerks(plan, true) == &plan.perks);
    CHECK(&online_daily::SeatPerks(plan, false) == &plan.partner_perks);
    CHECK_FALSE(online_daily::SeatOf(rm::DailyPlan{}, true));
    // The local guest stays in native slot 3 as lower slots fill and empty before READY.
    // Its mod archive must follow the same pick as its costume and perks, even if the cache warmed before assignment.
    match_check::View native;
    native.seatState = {2, 2, 0, 2};
    const auto keyFor = [&](int local) {
        const int runSeat = online_roster::LobbySeat(native, 0, local);
        return online_daily::LobbySkinKey{plan.date, false, 0, online_daily::FirstPick(false, runSeat)};
    };
    online_daily::LobbySkinCache cache;
    int loads = 0;
    const auto load = [&](bool first) {
        ++loads;
        return online_daily::SeatOf(plan, first)->skin;
    };
    const auto preview = keyFor(-1);
    CHECK(cache.Get(preview, load) == guest->skin);
    const auto p3 = keyFor(3);
    REQUIRE(p3 != preview);
    REQUIRE(p3.first);
    CHECK(cache.Get(p3, load) == host->skin);
    CHECK(cache.Get(keyFor(3), load) == host->skin);
    CHECK(loads == 2);
    native.seatState[2] = 2;
    const auto p4 = keyFor(3);
    REQUIRE(p4 != p3);
    CHECK_FALSE(p4.first);
    CHECK(cache.Get(p4, load) == guest->skin);
    CHECK(loads == 3);
    CHECK(&online_daily::SeatPerks(plan, p4.first) == &plan.partner_perks);
    native.seatState[2] = 0;
    CHECK(cache.Get(keyFor(3), load) == host->skin);
    native.seatState[1] = 0;
    CHECK(cache.Get(keyFor(3), load) == guest->skin);  // P2 wears the same outfit as P4
    // Each seat's costume slot: what RE5's lobby wears for it; the two never share one.
    const int a = online_daily::CostumeOf(content, *host), b = online_daily::CostumeOf(content, *guest);
    CHECK(a >= 0);
    CHECK(b >= 0);
    CHECK(a != b);
    CHECK(online_daily::CostumeOf(content, OnlinePick{"chris", "no-such-outfit"}) == -1);
    // The pick at the startup: the seat, when the player's class shows it (a locked character is the day's to lend).
    std::string why;
    const auto picked = online_daily::PickDaily(content, guest->character, *guest, why);
    REQUIRE(picked);
    CHECK(picked->character == guest->character);
    CHECK(picked->skin == guest->skin);
    const std::string other = guest->character == "chris" ? "sheva" : "chris";
    if (!ClassShows(content, other, guest->character, guest->skin)) {
        CHECK_FALSE(online_daily::PickDaily(content, other, *guest, why));
        CHECK(why.find("not the day's") != std::string::npos);
    }
    CHECK_FALSE(online_daily::PickDaily(content, "", *guest, why));
    CHECK_FALSE(online_daily::PickDaily(content, "chris", OnlinePick{"chris", "no-such-outfit"}, why));
}
