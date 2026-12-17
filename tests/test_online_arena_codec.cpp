#include <limits>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_survivors.h"
#include "../adapters/re5/src/online_combat_stats.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/net_probe.h"

using namespace rmre5::netprobe;
using namespace rmre5::netprobe::arena_wire;

namespace {
Message Ready(bool host = false) {
    Message m;
    m.slot = host ? 0 : 1;
    m.senderIsHost = host;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = ArenaPhase::Ready;
    m.snapshot.sequence = 1;
    return m;
}
Message Active() {
    auto m = Ready(true);
    m.snapshot.phase = ArenaPhase::Active;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    return m;
}
Message Preparing() {
    auto m = Active();
    m.snapshot.phase = ArenaPhase::Preparing;
    return m;
}
}

TEST_CASE("arena readiness and snapshots round-trip with session challenges", "[online]") {
    for (const auto& original : {Ready(), Preparing(), Active()}) {
        Packet packet{};
        REQUIRE(Encode(original, packet));
        Message decoded;
        REQUIRE(Decode(packet.data(), packet.size(), decoded));
        CHECK(decoded.slot == original.slot);
        CHECK(decoded.senderIsHost == original.senderIsHost);
        CHECK(decoded.resourcesReady == original.resourcesReady);
        CHECK(decoded.senderChallenge == original.senderChallenge);
        CHECK(decoded.recipientChallenge == original.recipientChallenge);
        CHECK(decoded.snapshot.epoch == original.snapshot.epoch);
        CHECK(decoded.snapshot.sequence == original.snapshot.sequence);
        CHECK(decoded.snapshot.target == original.snapshot.target);
        CHECK(decoded.snapshot.remaining == original.snapshot.remaining);
        CHECK(decoded.snapshot.phase == original.snapshot.phase);
    }
}

TEST_CASE("only cumulative kill healing from a bound arena reaches its final receipt", "[online][online_heal]") {
    ReplayWindow window;
    auto frame = Active();
    const auto send = [&](const Message& m) {
        Packet packet; Message decoded;
        return Encode(m, packet) && Decode(packet.data(), packet.size(), decoded) && window.Accept(decoded);
    };
    REQUIRE(send(frame));
    ++frame.snapshot.sequence;
    --frame.snapshot.remaining;
    frame.snapshot.earnedHealHp = {0, 25};
    REQUIRE(send(frame));
    const auto earlier = frame;
    frame.snapshot.earnedHealHp = {0, 0};
    ++frame.snapshot.sequence;
    CHECK_FALSE(send(frame));
    frame.snapshot.earnedHealHp = {32767, 25};
    CHECK_FALSE(send(frame)); // more than one native health bar from one kill
    frame.snapshot.remaining = 0;
    frame.snapshot.phase = ArenaPhase::Cleared;
    frame.snapshot.earnedHealHp = {20, 50};
    REQUIRE(send(frame)); // final two earned heals survived dropped Active frames
    CHECK_FALSE(send(earlier));
    ++frame.snapshot.sequence;
    REQUIRE(send(frame));
    ++frame.snapshot.sequence;
    ++frame.snapshot.earnedHealHp[1];
    CHECK_FALSE(send(frame)); // a sealed result cannot issue extra heal credit
    auto next = Preparing();
    ++next.snapshot.epoch;
    next.snapshot.earnedHealHp[1] = 50;
    CHECK_FALSE(window.BeginContinuation(next));
    next.snapshot.earnedHealHp = {};
    REQUIRE(window.BeginContinuation(next));
}

TEST_CASE("Either seat can announce its return only for the cleared arena", "[online][online_return]") {
    const bool host = GENERATE(false, true);
    auto notice = Ready(host);
    notice.returning = true;
    Packet packet{};
    CHECK_FALSE(Encode(notice, packet));
    ReplayWindow snapshots;
    auto frame = Active();
    notice.snapshot.epoch = frame.snapshot.epoch;
    CHECK_FALSE(snapshots.CanReturn(notice.snapshot.epoch));
    REQUIRE(snapshots.Accept(frame));
    CHECK_FALSE(snapshots.CanReturn(notice.snapshot.epoch));
    frame.snapshot.phase = ArenaPhase::Cleared;
    frame.snapshot.remaining = 0;
    ++frame.snapshot.sequence;
    REQUIRE(snapshots.Accept(frame));
    REQUIRE(Encode(notice, packet));
    Message decoded;
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.returning);
    CHECK(decoded.senderIsHost == host);
    CHECK(snapshots.CanReturn(decoded.snapshot.epoch));
    CHECK_FALSE(snapshots.CanReturn(decoded.snapshot.epoch + 1));
    CHECK_FALSE(snapshots.CanReturn(0));
    ReplayWindow peer;
    REQUIRE(peer.Accept(decoded));
    CHECK_FALSE(peer.Accept(decoded));
    auto next = Preparing();
    next.snapshot.epoch = frame.snapshot.epoch + 1;
    REQUIRE(snapshots.BeginContinuation(next));
    CHECK_FALSE(snapshots.CanReturn(decoded.snapshot.epoch));
    frame.returning = true;
    CHECK_FALSE(Encode(frame, packet));
}

TEST_CASE("Confirmed online falls survive heartbeats and a same-map replay clears them", "[online][online_falls]") {
    using namespace rmre5::online_survivors;
    const int seat = GENERATE(0, 1);
    Falls falls;
    CHECK_FALSE(falls.Observe(seat, 0, false, 10));    // rescue window
    CHECK_FALSE(falls.Observe(seat, 80, false, 41));   // partner helped
    CHECK_FALSE(falls.Observe(seat, 0, false, 61));
    REQUIRE(falls.Observe(seat, 0, true, 62));
    CHECK_FALSE(falls.Observe(seat, 0, true, 63));
    auto m = Active();
    m.snapshot.fallenSeats = falls.mask;
    Packet packet{};
    Message wire;
    REQUIRE(Encode(m, packet));
    REQUIRE(Decode(packet.data(), packet.size(), wire));
    CHECK(wire.snapshot.fallenSeats == (1u << seat));
    ReplayWindow window;
    REQUIRE(window.Accept(wire));
    auto stale = wire;
    ++stale.snapshot.sequence;
    stale.snapshot.fallenSeats = 0;
    CHECK_FALSE(window.Accept(stale));
    ++m.snapshot.sequence;
    m.snapshot.remaining = 0;
    m.snapshot.phase = ArenaPhase::Cleared;
    REQUIRE(Encode(m, packet));
    REQUIRE(Decode(packet.data(), packet.size(), wire));
    REQUIRE(window.Accept(wire));
    REQUIRE(wire.snapshot.fallenSeats == (1u << seat));
    auto next = Preparing();
    next.snapshot.epoch = m.snapshot.epoch + 1;
    CHECK(window.BeginContinuation(next));
    CHECK(window.lastSnapshot.fallenSeats == 0);
    CHECK(RestoredHp(true, 0, 701, .5) == 351);
    CHECK(RestoredHp(false, 321, 701, .5) == 321);
    CHECK_FALSE(falls.Observe(1-seat, 0, false, 100));
    REQUIRE(falls.Observe(1-seat, 0, false, 160)); // no rescue for a minute
    CHECK(falls.mask == 3);
    next = Active();
    next.snapshot.fallenSeats = falls.mask;
    CHECK_FALSE(Encode(next, packet));
    next.snapshot.phase = ArenaPhase::Aborted;
    next.snapshot.playerDied = true;
    REQUIRE(Encode(next, packet));
}

TEST_CASE("An online execution is held back while the other player stands", "[online][online_falls]") {
    using namespace rmre5::online_survivors;
    // 2026-12-09 tester logs: the host's Wesker (number 0) in a Chainsaw Majini's head cut, 0 health, no die action yet;
    // the guest's HUNK (number 1) standing. Both PCs must hold the event: the host's is its own player, the guest's the peer.
    ExecutionSide wesker{true, 0, 0, false}, hunk{true, 1, 1000, false};
    CHECK(HeldExecution(0, wesker, hunk) == 0);   // the host's PC: its own player executed
    CHECK(HeldExecution(0, hunk, wesker) == 1);   // the guest's PC: the peer executed
    CHECK(HeldExecution(-1, hunk, wesker) == 1);  // the game's "first one down"
    // The event can come before the health drops: the side it names still falls while the other stands.
    ExecutionSide grabbed{true, 0, 340, false};
    CHECK(HeldExecution(0, grabbed, hunk) == 0);
    // Both down: the run's wipe, the event goes to the game.
    ExecutionSide dying{true, 1, 0, false};
    CHECK(HeldExecution(0, wesker, dying) == -1);
    CHECK(HeldExecution(-1, wesker, dying) == -1);
    ExecutionSide marked{true, 1, 200, true};
    CHECK(HeldExecution(0, wesker, marked) == -1);
    // A player number outside the pair, or a side not read: the game's.
    CHECK(HeldExecution(3, wesker, hunk) == -1);
    CHECK(HeldExecution(0, wesker, ExecutionSide{}) == -1);
    // Nobody down and no number: nothing to hold.
    ExecutionSide sheva{true, 0, 1000, false};
    CHECK(HeldExecution(-1, sheva, hunk) == -1);
}

TEST_CASE("both seats agree on the native map and the cause of a death", "[online]") {
    auto frame = Preparing();
    frame.snapshot.stage = 1;
    Packet packet{};
    Message copy;
    REQUIRE(Encode(frame, packet));
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    ReplayWindow stream;
    REQUIRE(stream.Accept(copy));
    CHECK(copy.snapshot.stage == 1);
    ++frame.snapshot.sequence;
    frame.snapshot.stage = 0;
    CHECK_FALSE(stream.Accept(frame));
    frame.snapshot.stage = 1;
    frame.snapshot.phase = ArenaPhase::Aborted;
    frame.snapshot.playerDied = true;
    REQUIRE(Encode(frame, packet));
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(stream.Accept(copy));
    CHECK(copy.snapshot.playerDied);
}

TEST_CASE("The clear report is transmitted once earned and cannot change in a later heartbeat", "[online][arena]") {
    auto frame = Preparing();
    ReplayWindow window;
    REQUIRE(window.Accept(frame));
    frame.snapshot.phase = ArenaPhase::Active;
    ++frame.snapshot.sequence;
    REQUIRE(window.Accept(frame));
    frame.snapshot.phase = ArenaPhase::Cleared;
    frame.snapshot.remaining = 0;
    ++frame.snapshot.sequence;
    REQUIRE(window.Accept(frame));
    ++frame.snapshot.sequence;
    frame.snapshot.result = ArenaClear{rm::Rating::B, 93, frame.snapshot.target, 35, 12, 8};
    Packet packet{};
    Message decoded;
    REQUIRE(Encode(frame, packet));
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    REQUIRE(decoded.snapshot.result == frame.snapshot.result);
    REQUIRE(window.Accept(decoded));
    ++frame.snapshot.sequence;
    ++frame.snapshot.result->credits;
    CHECK_FALSE(window.Accept(frame));
    frame.snapshot.phase = ArenaPhase::Aborted;
    CHECK_FALSE(Encode(frame, packet));
}

TEST_CASE("The clear carries the arena's Bonus Time cards (the Hourglasses online workshop)", "[online][arena][online_bonus]") {
    auto frame = Preparing();
    frame.snapshot.phase = ArenaPhase::Cleared;
    frame.snapshot.remaining = 0;
    frame.snapshot.result = ArenaClear{rm::Rating::B, 93, frame.snapshot.target, 35, 12, 8};
    Packet plain{}, packet{};
    Message decoded;
    REQUIRE(Encode(frame, plain));
    frame.snapshot.result->bonus = ArenaClearBonus{3, 2, 1, 1250, 3200};
    REQUIRE(Encode(frame, packet));
    CHECK(packet != plain);
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.snapshot.result == frame.snapshot.result);
    REQUIRE(Decode(plain.data(), plain.size(), decoded));
    CHECK_FALSE(decoded.snapshot.result->bonus);  // an arena without any says nothing
    const auto refused = [&](const ArenaClearBonus& b) {
        auto wrong = frame;
        wrong.snapshot.result->bonus = b;
        return !Encode(wrong, packet);
    };
    CHECK(refused({0, 0, 0, 0, 0}));
    CHECK(refused({2, 2, 1, 1250, 3200}));  // more ended than given
    CHECK(refused({2, 0, 1, 0, 3200}));     // paid with none done
    CHECK_FALSE(refused({2, 0, 1, 0, 0}));
}

TEST_CASE("Partial arena earnings are bound to a verified team wipe", "[online][arena]") {
    auto frame = Preparing();
    frame.snapshot.phase = ArenaPhase::Aborted;
    frame.snapshot.wipe = ArenaWipe{2, 4};
    Packet packet{};
    Message decoded;
    CHECK_FALSE(Encode(frame, packet));
    frame.snapshot.playerDied = true;
    frame.snapshot.fallenSeats = 1;
    CHECK_FALSE(Encode(frame, packet));
    frame.snapshot.fallenSeats = 3;
    REQUIRE(Encode(frame, packet));
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.snapshot.wipe == frame.snapshot.wipe);
    packet[62] = 1;
    CHECK_FALSE(Decode(packet.data(), packet.size(), decoded));
    frame.snapshot.wipe->kills = frame.snapshot.target + 1;
    CHECK_FALSE(Encode(frame, packet));
}

TEST_CASE("Native defeat returns only after the bound guest receives both confirmed falls", "[online][online_return]") {
    auto frame = Active();
    ReplayWindow guest;
    CHECK_FALSE(guest.HasFreshWipe(95, 100, 10));
    REQUIRE(guest.Accept(frame));
    CHECK_FALSE(guest.HasFreshWipe(95, 100, 10));
    frame.snapshot.fallenSeats = 1;
    ++frame.snapshot.sequence;
    REQUIRE(guest.Accept(frame));
    CHECK_FALSE(guest.HasFreshWipe(95, 100, 10));
    frame.snapshot.phase = ArenaPhase::Aborted;
    frame.snapshot.playerDied = true;
    frame.snapshot.fallenSeats = 3;
    frame.snapshot.wipe = ArenaWipe{0, 0};
    ++frame.snapshot.sequence;
    REQUIRE(guest.Accept(frame));
    REQUIRE(guest.HasFreshWipe(95, 100, 10));
    CHECK_FALSE(guest.HasFreshWipe(95, 106, 10));
    ++frame.snapshot.sequence;
    frame.snapshot.wipe.reset();
    CHECK_FALSE(guest.Accept(frame)); // a late incomplete abort cannot erase the receipt
}

TEST_CASE("an active arena carries shared balances and both seats through loss and reordering", "[online][combat_hud]") {
    auto m = Active();
    m.snapshot.remaining = m.snapshot.target - 3;
    ArenaHud before;
    before.supplies = INT64_C(5000000000);
    before.creditsPending = 80;
    before.keys = 1;
    before.elapsedSeconds = 32;
    before.parSeconds = 92;
    before.rating = rm::Rating::B;
    before.seats = {ArenaSeatHud{true, 2, 70}, ArenaSeatHud{false, 1, 112}};
    before.seats[0].offense = {1320, 320, 2, 2, 3100};
    before.seats[1].offense = {580, 0, 0, 1, 0};
    m.snapshot.hud = before;
    ReplayWindow window;
    Packet packet{};
    Message copy;
    REQUIRE(Encode(m, packet));
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(window.Accept(copy));
    REQUIRE(copy.snapshot.hud == before);
    const auto older = copy;
    m.snapshot.sequence += 2;
    m.snapshot.hud->supplies = 0;
    m.snapshot.hud->keys = 0;
    REQUIRE(Encode(m, packet));
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(window.Accept(copy));
    CHECK_FALSE(window.Accept(older));
    ArenaExchangeStatus status;
    status.armed = status.localReady = status.peerReady = status.hasSnapshot = true;
    status.snapshot = window.lastSnapshot;
    REQUIRE(ActiveHud(status, 99, 0) == m.snapshot.hud);
    CHECK_FALSE(ActiveHud(status, 99, 1));
    CHECK_FALSE(ActiveHud(status, 100, 0));
    SECTION("closed") { status.armed = false; }
    SECTION("stale") { status.snapshotStale = true; }
    SECTION("peer left") { status.peerReady = false; }
    SECTION("not playing") { status.snapshot.phase = ArenaPhase::Cleared; }
    SECTION("preparing next arena") { status.snapshot.hud.reset(); }
    CHECK_FALSE(ActiveHud(status, 99, 0));
}

TEST_CASE("Personal arena telemetry uses host damage and each retired ticket's kill exactly once", "[online][combat_hud]") {
    using namespace rmre5::online_combat;
    DamageCoverage enemy;
    PersonalCombatStats host, guest;
    // Host observes guest damage after the first 120 on native id 11. Out of order
    // completions and nested intervals still cannot double-count this target.
    guest.Damage(enemy.Observe(880, 0, 1000), 1);
    guest.Damage(enemy.Observe(1000, 880, 120), 1.2);
    CHECK(enemy.Observe(880, 0, 1000) == 0);
    CHECK(enemy.Observe(1000, 0, 4000) == 0);
    CHECK(guest.Snapshot(2).damageDealt == 1000);
    CHECK(guest.Snapshot(2).recentDamage == 1000);
    DamageCoverage nextTicket;
    host.Damage(nextTicket.Observe(1000, 550, 450), 2);
    CHECK(nextTicket.Observe(1000, 250, 100) == 0); // unclear source, reserve this range
    CHECK(nextTicket.Observe(550, 300, 250) == 0);
    guest.Damage(nextTicket.Observe(500, 0, 4500), 3);
    CHECK(host.Snapshot(3).damageDealt == 450);
    CHECK(guest.Snapshot(7).recentDamage == 250);
    CHECK(guest.Snapshot(9).recentDamage == 0);
    guest.Kill(1);
    guest.Kill(3);
    CHECK(guest.Snapshot(4).chain == 2);
    CHECK(guest.Snapshot(4).chainLeftMs == 2500);
    CHECK(guest.Snapshot(7).chain == 0);
    guest.Kill(8);
    CHECK(guest.Snapshot(8).chain == 1);
    CHECK(guest.Snapshot(9).bestChain == 2);
    CHECK(host.Snapshot(9).bestChain == 0);
    CHECK(PersonalCombatStats{}.Snapshot(10) == ArenaOffense{});
}

TEST_CASE("Invalid or regressing personal telemetry cannot replace the active HUD", "[online][combat_hud]") {
    auto m = Active();
    m.snapshot.remaining -= 3;
    auto& seat = m.snapshot.hud.emplace().seats[1];
    seat.creditedKills = 3;
    seat.offense = {1600, 550, 2, 3, 3200};
    Packet p;
    Message decoded;
    REQUIRE(Encode(m, p));
    REQUIRE(Decode(p.data(), p.size(), decoded));
    ReplayWindow stream;
    REQUIRE(stream.Accept(decoded));
    ++m.snapshot.sequence;
    SECTION("older damage total") { --seat.offense.damageDealt; }
    SECTION("best chain decreased") { --seat.offense.bestChain; }
    SECTION("recent damage larger than arena total") { seat.offense.recentDamage = 2000; }
    SECTION("chain larger than verified kills") { seat.offense.bestChain = 4; }
    SECTION("expired chain") { seat.offense.chainLeftMs = 0; }
    SECTION("invalid duration") { seat.offense.chainLeftMs = 65535; }
    SECTION("no telemetry") { m.snapshot.hud.reset(); }
    CHECK_FALSE(stream.Accept(m));
    REQUIRE(Encode(Ready(), p));
    p.back() = 1;
    CHECK_FALSE(Decode(p.data(), p.size(), decoded));
    CHECK_FALSE(Decode(p.data(), 96, decoded));
}

TEST_CASE("preparing snapshots precede active and cannot be skipped or rolled back", "[online]") {
    ReplayWindow window;
    auto prep = Preparing();
    REQUIRE(window.Accept(prep));
    auto bad = prep;
    bad.snapshot.sequence = 2;
    bad.snapshot.phase = ArenaPhase::Cleared;
    bad.snapshot.remaining = 0;
    CHECK_FALSE(window.Accept(bad));
    bad = prep; bad.snapshot.sequence = 2; bad.snapshot.remaining = 29;
    CHECK_FALSE(window.Accept(bad));
    bad = prep; bad.snapshot.sequence = 2; bad.resourcesReady = false;
    CHECK_FALSE(window.Accept(bad));
    prep.snapshot.sequence = 2;
    REQUIRE(window.Accept(prep));
    auto active = prep;
    active.snapshot.phase = ArenaPhase::Active;
    active.snapshot.sequence = 3;
    REQUIRE(window.Accept(active));
    bad = prep; bad.snapshot.sequence = 4;
    CHECK_FALSE(window.Accept(bad));
    active.snapshot.sequence = 4; active.snapshot.remaining = 29;
    REQUIRE(window.Accept(active));
    active.snapshot.sequence = 5; active.snapshot.phase = ArenaPhase::Cleared; active.snapshot.remaining = 0;
    REQUIRE(window.Accept(active));
    active.snapshot.sequence = 6;
    REQUIRE(window.Accept(active)); // repeated terminal state is safe
    active.snapshot.sequence = 7; active.snapshot.phase = ArenaPhase::Active; active.snapshot.remaining = 1;
    CHECK_FALSE(window.Accept(active));
}

TEST_CASE("arena aborts safely during preparation and legacy Active first remains valid", "[online]") {
    ReplayWindow prepWindow;
    auto prep = Preparing();
    REQUIRE(prepWindow.Accept(prep));
    auto aborted = prep;
    aborted.snapshot.sequence = 2; aborted.snapshot.phase = ArenaPhase::Aborted;
    REQUIRE(prepWindow.Accept(aborted));
    aborted.snapshot.sequence = 3;
    REQUIRE(prepWindow.Accept(aborted));
    prep.snapshot.sequence = 4;
    CHECK_FALSE(prepWindow.Accept(prep));
    ReplayWindow legacy;
    auto active = Active();
    REQUIRE(legacy.Accept(active));
    prep.snapshot.sequence = 2;
    CHECK_FALSE(legacy.Accept(prep));
    ReplayWindow cannotStartCleared;
    auto cleared = Active();
    cleared.snapshot.phase = ArenaPhase::Cleared; cleared.snapshot.remaining = 0;
    CHECK_FALSE(cannotStartCleared.Accept(cleared));
}

TEST_CASE("only a cleared arena can explicitly advance to the next epoch and delayed old packets stay retired",
          "[online][online_continuation]") {
    ReplayWindow w;
    REQUIRE(w.Accept(Ready()));
    REQUIRE(w.Accept(Active()));
    auto next = Preparing();
    next.snapshot = {100, 4, 52, 52, ArenaPhase::Preparing}; // three first heartbeats dropped
    CHECK_FALSE(w.BeginContinuation(next));
    auto old = Active();
    old.snapshot = {99, 65, 30, 0, ArenaPhase::Cleared};
    REQUIRE(w.Accept(old));
    CHECK_FALSE(w.Accept(next));
    auto bad = next;
    ++bad.snapshot.epoch;
    CHECK_FALSE(w.BeginContinuation(bad));
    bad = next;
    bad.snapshot.phase = ArenaPhase::Active;
    CHECK_FALSE(w.BeginContinuation(bad));
    REQUIRE(w.BeginContinuation(next));
    CHECK_FALSE(w.BeginContinuation(next));
    CHECK_FALSE(w.Accept(Ready()));
    ++old.snapshot.sequence;
    CHECK_FALSE(w.Accept(old));
    ++next.snapshot.sequence;
    REQUIRE(w.Accept(next));
    next.snapshot.phase = ArenaPhase::Active;
    ++next.snapshot.sequence;
    REQUIRE(w.Accept(next));
}

TEST_CASE("a fresh matching host abort survives readiness withdrawal", "[online][online_terminal]") {
    ArenaExchangeStatus status;
    status.armed = true;
    status.localIsHost = false;
    status.hasSnapshot = true;
    status.peerReady = false; // the host sends this immediately after aborting
    status.snapshot = {99, 4, 30, 19, ArenaPhase::Aborted};
    REQUIRE(FreshGuestHostAbort(status, 99));
    CHECK(status.snapshot.remaining == 19);
    SECTION("stale terminal snapshot") { status.snapshotStale = true; }
    SECTION("wrong epoch") { status.snapshot.epoch = 100; }
    SECTION("missing snapshot") { status.hasSnapshot = false; }
    SECTION("exchange unbound") { status.armed = false; }
    SECTION("local host") { status.localIsHost = true; }
    SECTION("active snapshot") { status.snapshot.phase = ArenaPhase::Active; }
    CHECK_FALSE(FreshGuestHostAbort(status, 99));
    CHECK_FALSE(FreshGuestHostAbort(status, 0));
}

TEST_CASE("arena frames reject malformed or unsafe values", "[online]") {
    Packet packet{};
    REQUIRE(Encode(Active(), packet));
    Message decoded;
    CHECK_FALSE(Decode(nullptr, packet.size(), decoded));
    CHECK_FALSE(Decode(packet.data(), packet.size() - 1, decoded));
    SECTION("unknown version") { packet[2] = 5; }
    SECTION("bad magic") { packet[4] = 'X'; }
    SECTION("unrecognized flags") { packet[45] |= 0x80; }
    SECTION("unknown stage") { packet[46] = 2; }
    SECTION("unexpected death in active combat") { packet[47] = 1; }
    SECTION("unknown death flag") { packet[47] = 2; }
    SECTION("invalid role") { packet[45] &= ~1; }
    SECTION("unknown phase") { packet[44] = 8; }
    SECTION("zero epoch") { for (int i = 24; i < 32; ++i) packet[i] = 0; }
    SECTION("zero sequence") { for (int i = 32; i < 36; ++i) packet[i] = 0; }
    SECTION("unready active host") { packet[45] &= ~2; }
    SECTION("remaining exceeds target") { packet[40] = 31; }
    SECTION("unmarked HUD payload") { packet[76] = 1; }
    SECTION("negative balance") { packet[92] = 1; packet[55] = 0xff; }
    SECTION("unknown rating") { packet[92] = 1; packet[93] = 7; }
    SECTION("bad HUD flags") { packet[92] = 8; }
    SECTION("guest fabricates a combat HUD in a readiness packet") {
        REQUIRE(Encode(Ready(false), packet));
        packet[92] = 1;
    }
    SECTION("cleared with enemies remaining") { packet[44] = 2; }
    CHECK_FALSE(Decode(packet.data(), packet.size(), decoded));
}

TEST_CASE("arena replay window rejects duplicates rollback and epoch changes", "[online]") {
    ReplayWindow window;
    auto ready = Ready();
    REQUIRE(window.Accept(ready));
    CHECK_FALSE(window.Accept(ready));
    ready.snapshot.sequence = 2;
    REQUIRE(window.Accept(ready));
    auto active = Active();
    REQUIRE(window.Accept(active));
    CHECK_FALSE(window.Accept(active));
    active.snapshot.sequence = 2;
    active.snapshot.remaining = 29;
    REQUIRE(window.Accept(active));
    auto bad = active;
    bad.snapshot.sequence = 3; bad.snapshot.epoch = 100;
    CHECK_FALSE(window.Accept(bad));
    bad = active; bad.snapshot.sequence = 3; bad.snapshot.remaining = 30;
    CHECK_FALSE(window.Accept(bad));
    bad = active; bad.snapshot.sequence = 3; bad.snapshot.target = 31;
    CHECK_FALSE(window.Accept(bad));
    active.snapshot.sequence = 3; active.snapshot.phase = ArenaPhase::Cleared; active.snapshot.remaining = 0;
    REQUIRE(window.Accept(active));
    active.snapshot.sequence = 4; active.snapshot.phase = ArenaPhase::Aborted;
    CHECK_FALSE(window.Accept(active));
}

TEST_CASE("arena messages are bound to the current peer, role and challenges", "[online]") {
    const auto m = Ready(false);
    CHECK(MatchesPeer(m, true, 0, 1, 42, 21));
    CHECK_FALSE(MatchesPeer(m, false, 0, 1, 42, 21));
    CHECK_FALSE(MatchesPeer(m, true, 0, 2, 42, 21));
    CHECK_FALSE(MatchesPeer(m, true, 1, 1, 42, 21));
    CHECK_FALSE(MatchesPeer(m, true, 0, 1, 43, 21));
    CHECK_FALSE(MatchesPeer(m, true, 0, 1, 42, 22));
}

TEST_CASE("arena readiness and snapshots expire, including across tick rollover", "[online]") {
    CHECK(Fresh(true, 1000, 6000, 5000));
    CHECK_FALSE(Fresh(true, 1000, 6001, 5000));
    CHECK_FALSE(Fresh(false, 1000, 1000, 5000));
    CHECK(Fresh(true, 0xFFFFFFF0u, 0x00000005u, 5000));
    CHECK_FALSE(Fresh(true, 0xFFFFFFF0u, 0x00002000u, 5000));
}

namespace {
rmre5::online_inventory::Binding IntermissionHostBinding() { return {0, 1, 10, 20, 30}; }
rmre5::online_inventory::Binding IntermissionGuestBinding() { return {1, 0, 20, 10, 30}; }
}

TEST_CASE("Intermission view assembles bounded chunks and rejects altered retries", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = rmre5::online_intermission::wire;
    im::View view;
    view.epoch = 30; view.revision = 1; view.phase = im::Phase::Shop; view.supplies = UINT64_C(0x100000001);
    view.owner = std::string(im::kOwnerLimit, 'P');
    view.status = std::string(im::kStatusLimit, 'S'); view.count = im::kMaxRows;
    for (std::size_t i = 0; i < im::kMaxRows; ++i)
        view.rows[i] = {im::Kind::Purchase, static_cast<std::uint8_t>(i), i != 1,
                        std::string(im::kTitleLimit, 'T'), std::string(im::kDetailLimit, 'D'),
                        std::string(im::kCatalogLimit, 'A'), UINT64_C(0x100000010) + i,
                        0x0201, rmre5::online_inventory::kMaxCount, i == 1};
    w::ViewPackets packets{};
    REQUIRE(w::EncodeView(IntermissionHostBinding(), view, packets));
    CHECK(packets[0].size() < 832);
    w::ViewInbox inbox;
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[1]));
    CHECK_FALSE(inbox.Latest());
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[1]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[0]));
    CHECK_FALSE(inbox.Latest());
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[2]));
    CHECK_FALSE(inbox.Latest());  // four packets since 2026-11-29 (thirteen rows)
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[3]));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == view);
    CHECK(inbox.Accept(IntermissionGuestBinding(), packets[0]));
    auto changed = packets[0]; changed[48] ^= 1;
    CHECK_FALSE(inbox.Accept(IntermissionGuestBinding(), changed));
    changed = packets[1]; changed[8] ^= 1;
    CHECK_FALSE(inbox.Accept(IntermissionGuestBinding(), changed));
    auto next = view; ++next.revision; next.status = "Next";
    w::ViewPackets newer{};
    REQUIRE(w::EncodeView(IntermissionHostBinding(), next, newer));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), newer[0]));
    CHECK(inbox.Latest()->revision == 1);
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), newer[1]));
    CHECK(inbox.Latest()->revision == 1);
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), newer[2]));
    CHECK(inbox.Latest()->revision == 1);
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), newer[3]));
    CHECK(*inbox.Latest() == next);
    CHECK_FALSE(inbox.Accept(IntermissionGuestBinding(), packets[0]));
    next.rows[0].title.push_back('X');
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), next, newer));
    auto invalid = view; invalid.rows[1].enabled = true;
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), invalid, newer));
    invalid = view; invalid.rows[0].quantity = 0;
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), invalid, newer));
    invalid = view; invalid.rows[0].catalogId.push_back('X');
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), invalid, newer));
    auto legacy = packets[0]; legacy[38] = 3;  // a three-packet view (format 5 and before)
    CHECK_FALSE(inbox.Accept(IntermissionGuestBinding(), legacy));
}

TEST_CASE("Intermission views cannot regress acknowledgements or mix revisions", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = rmre5::online_intermission::wire;
    im::View view;
    view.epoch = 30; view.revision = 5; view.acknowledged = 1; view.receipt = im::Receipt::Accepted;
    w::ViewPackets oldPackets{};
    REQUIRE(w::EncodeView(IntermissionHostBinding(), view, oldPackets));
    w::ViewInbox inbox;
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), oldPackets[0]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), oldPackets[1]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), oldPackets[2]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), oldPackets[3]));
    auto next = view; next.revision = 6;
    next.acknowledged = 0; next.receipt = im::Receipt::None;
    w::ViewPackets packets{};
    REQUIRE(w::EncodeView(IntermissionHostBinding(), next, packets));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[0]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[1]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[2]));
    CHECK_FALSE(inbox.Accept(IntermissionGuestBinding(), packets[3]));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == view);
    next.revision = 7; next.acknowledged = 2; next.receipt = im::Receipt::Refused;
    REQUIRE(w::EncodeView(IntermissionHostBinding(), next, packets));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[0]));
    CHECK(inbox.Accept(IntermissionGuestBinding(), oldPackets[1])); // harmless retry of last complete view
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[1]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[2]));
    REQUIRE(inbox.Accept(IntermissionGuestBinding(), packets[3]));
    CHECK(*inbox.Latest() == next);
    next.receipt = im::Receipt::None;
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), next, packets));
}

TEST_CASE("Intermission guest requests require live binding and immutable revisions", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = rmre5::online_intermission::wire;
    im::Action action{30, 2, 1, im::Kind::Purchase, 3, 7};
    action.buyerGrid[2] = {0x0102, 3, 0, 0, true};
    action.buyerGrid[8] = {0x0201, 22, 0, 0, false};
    w::Packet packet{};
    REQUIRE(w::EncodeAction(IntermissionGuestBinding(), action, packet));
    w::ActionInbox inbox;
    REQUIRE(inbox.Accept(IntermissionHostBinding(), packet));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == action);
    CHECK(inbox.Accept(IntermissionHostBinding(), packet));
    auto changed = packet; changed[48 + 9]++;
    CHECK_FALSE(inbox.Accept(IntermissionHostBinding(), changed));
    changed = packet; changed[1] = 0;
    CHECK_FALSE(inbox.Accept(IntermissionHostBinding(), changed));
    changed = packet; changed[24]++;
    CHECK_FALSE(inbox.Accept(IntermissionHostBinding(), changed));
    changed = packet; changed.back() = 1;
    CHECK_FALSE(inbox.Accept(IntermissionHostBinding(), changed));
    auto alteredGrid = action;
    ++alteredGrid.buyerGrid[8].count;
    REQUIRE(w::EncodeAction(IntermissionGuestBinding(), alteredGrid, changed));
    CHECK_FALSE(inbox.Accept(IntermissionHostBinding(), changed));
    action.request++; action.kind = im::Kind::LeaveShop; action.inventoryRevision = 0;
    action.buyerGrid = {};
    REQUIRE(w::EncodeAction(IntermissionGuestBinding(), action, packet));
    REQUIRE(inbox.Accept(IntermissionHostBinding(), packet));
    CHECK(*inbox.Latest() == action);
    action.inventoryRevision = 1;
    CHECK_FALSE(w::EncodeAction(IntermissionGuestBinding(), action, packet));
}

TEST_CASE("a map travel acknowledgement is bound to the selected destination and arena", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = im::wire;
    im::View v;
    v.epoch = 30; v.revision = 7; v.phase = im::Phase::Chosen; v.destination = 1;
    w::ViewPackets packets{};
    REQUIRE(w::EncodeView(IntermissionHostBinding(), v, packets));
    w::ViewInbox guest;
    for (const auto& part : packets) REQUIRE(guest.Accept(IntermissionGuestBinding(), part));
    REQUIRE(guest.Latest());
    CHECK(*guest.Latest() == v);
    v.phase = im::Phase::Route;
    CHECK_FALSE(w::EncodeView(IntermissionHostBinding(), v, packets));
    im::Action ready{30, 7, 8, im::Kind::ReadyForMap, 1};
    w::Packet packet{};
    REQUIRE(w::EncodeAction(IntermissionGuestBinding(), ready, packet));
    w::ActionInbox host;
    REQUIRE(host.Accept(IntermissionHostBinding(), packet));
    REQUIRE(host.Latest());
    CHECK(*host.Latest() == ready);
    ready.choice = 2;
    CHECK_FALSE(w::EncodeAction(IntermissionGuestBinding(), ready, packet));
}

// M11b B3: the guest seat's incoming damage and heals ride in the active heartbeat (bytes 132..195).
TEST_CASE("The guest's incoming damage crosses the heartbeat intact and only within range", "[online][combat_hud]") {
    auto m = Active();
    ArenaHud hud;
    ArenaIncoming in;
    in.base = 1.25f;
    in.bonus = -0.3f;
    in.leaveFraction = 0.25f;
    in.explosion = 0.5f;
    in.cheatDeathsLeft = 1;
    in.lowHpCount = 1;
    in.lowHpBelow[0] = 0.35f;
    in.lowHpValue[0] = -0.3f;
    in.healMult = 1.3f;
    in.healBuffFraction = 0.6f;
    in.healUntouchable = 4.0f;
    hud.guestIncoming = in;
    m.snapshot.hud = hud;
    Packet packet{};
    Message copy;
    REQUIRE(Encode(m, packet));
    CHECK(packet[kIncomingAt] == 1);
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->guestIncoming == in);

    // Without it the bytes stay zero, and a heartbeat of the old size is not one of ours.
    m.snapshot.hud->guestIncoming.reset();
    REQUIRE(Encode(m, packet));
    for (std::size_t i = kIncomingAt; i < kPacketSize; ++i) CHECK(packet[i] == 0);
    CHECK_FALSE(Decode(packet.data(), 132, copy));

    // Out of range or not a number: neither sent nor taken.
    for (const auto bad : std::initializer_list<void (*)(ArenaIncoming&)>{[](ArenaIncoming& v) { v.base = -1.0f; }, [](ArenaIncoming& v) { v.bonus = 50.0f; },
                           [](ArenaIncoming& v) { v.leaveFraction = std::numeric_limits<float>::quiet_NaN(); },
                           [](ArenaIncoming& v) { v.lowHpCount = 5; }, [](ArenaIncoming& v) { v.lowHpValue[2] = 0.1f; },
                           [](ArenaIncoming& v) { v.cheatDeathsLeft = 200; }, [](ArenaIncoming& v) { v.healUntouchable = 90.0f; },
                           [](ArenaIncoming& v) { v.healBuffFraction = 1.5f; }}) {
        ArenaIncoming wrong = in;
        bad(wrong);
        m.snapshot.hud->guestIncoming = wrong;
        CHECK_FALSE(Encode(m, packet));
    }
    m.snapshot.hud->guestIncoming = in;
    REQUIRE(Encode(m, packet));
    packet[kIncomingAt + 2] = 5;  // more low-health entries than the packet holds
    CHECK_FALSE(Decode(packet.data(), packet.size(), copy));
}

// Score climb online (2026-11-29, the user: "add it also to online"): the host's score rides in the active heartbeat and
// the clear's score with the result (bytes 196..223).
TEST_CASE("The team's score and the clear's tally cross the wire intact and only within range", "[online][combat_hud]") {
    auto m = Active();
    ArenaHud hud;
    ArenaScore score;
    score.score = 24350;
    score.par = 40000;
    score.next = 32000;
    score.marks = 3;
    score.chain = 7;
    score.cleanTenths = {315, 42};
    score.lastGain = 450;
    score.gainSerial = 18;
    hud.score = score;
    m.snapshot.hud = hud;
    Packet packet{};
    Message copy;
    REQUIRE(Encode(m, packet));
    CHECK(packet[kScoreAt] == 1);
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->score == score);
    // S+: past the last mark, no next one.
    auto top = m;
    top.snapshot.hud->score->marks = 5;
    top.snapshot.hud->score->next = 0;
    REQUIRE(Encode(top, packet));
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    CHECK(copy.snapshot.hud->score->marks == 5);
    // Not sent: a sixth mark, or S+ with a next mark.
    auto wrong = m;
    wrong.snapshot.hud->score->marks = 6;
    CHECK_FALSE(Encode(wrong, packet));
    wrong.snapshot.hud->score->marks = 5;
    CHECK_FALSE(Encode(wrong, packet));
    // Not taken: stray bytes in the block.
    REQUIRE(Encode(m, packet));
    packet[kScoreAt + 25] = 1;
    CHECK_FALSE(Decode(packet.data(), packet.size(), copy));
    // Without a score the block is zero.
    m.snapshot.hud->score.reset();
    REQUIRE(Encode(m, packet));
    for (std::size_t i = kScoreAt; i < kPacketSize; ++i) CHECK(packet[i] == 0);

    // The clear's tally with its result.
    auto clear = Active();
    clear.snapshot.phase = ArenaPhase::Cleared;
    clear.snapshot.remaining = 0;
    clear.snapshot.result = ArenaClear{rm::Rating::S, 80, clear.snapshot.target, 0, 2000, 40};
    clear.snapshot.result->score = ArenaClearScore{52000, 40000, 9000, 6000, 500, true};
    REQUIRE(Encode(clear, packet));
    CHECK(packet[kScoreAt] == 2);
    REQUIRE(Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.result);
    CHECK(copy.snapshot.result == clear.snapshot.result);
    packet[kScoreAt + 1] = 3;  // a clear's block has no marks byte
    CHECK_FALSE(Decode(packet.data(), packet.size(), copy));
}
