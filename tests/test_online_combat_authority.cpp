#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_combat_authority.h"
#include "../adapters/re5/src/online_stage_combat_tracker.h"

using namespace rmre5::online_combat;

namespace {
Context Host(DamageAuthority mode = DamageAuthority::Unverified) {
    return {99, 7, 0, 1, 0, {{{100, 0, 0}, {200, 1, 2}}}, true, true,
            mode != DamageAuthority::Unverified, mode};
}

TEST_CASE("Nemesis and Frailty track P3 and P4 launchers independently by run seat", "[online][online_combat][nemesis]") {
    auto host = Host();
    host.players = 4;
    host.actors[2] = {300, 9, 2};
    host.actors[3] = {400, 6, 2};
    REQUIRE(Valid(host));
    auto times = EmptyRocketTimes();
    static_assert(EmptyRocketTimes().size() == 4);
    REQUIRE(host.SeatFor(300) == 2);
    REQUIRE(host.SeatFor(400) == 3);
    times.at(host.SeatFor(300)) = 12.0;
    times.at(host.SeatFor(400)) = 15.0;
    CHECK(times[0] == -100.0);
    CHECK(times[1] == -100.0);
    CHECK(times[2] == 12.0);
    CHECK(times[3] == 15.0);
    times = EmptyRocketTimes();
    CHECK(times[2] == -100.0);
    CHECK(times[3] == -100.0);
}

TEST_CASE("Stage tracker binds a native enemy to exactly one director ticket", "[online][online_combat]") {
    rmre5::online_stage_combat::Tracker tracker(Host());
    REQUIRE(tracker.valid());
    REQUIRE(tracker.Add({300, 24, 11}));
    REQUIRE(tracker.Find(300));
    CHECK(tracker.Find(300)->ticket == 11);
    CHECK_FALSE(tracker.Add({300, 25, 12}));
    Observation event{99, 7, {300, 24, 11}, Source::DirectPlayer, 200, 1, true, true, true};
    REQUIRE(tracker.Inspect(event).seat == 1);
    REQUIRE(tracker.Reserve(event));
    CHECK_FALSE(tracker.Reserve(event));
    REQUIRE(tracker.Complete(event));
    CHECK(tracker.size() == 0);
    REQUIRE(tracker.Add({300, 24, 12})); // RE5 reused both the address and the network ID
    CHECK_FALSE(tracker.FindForHit(300, 0));
    CHECK_FALSE(tracker.FindForHit(300, event.enemy.ticket));
    CHECK(tracker.Inspect(event).decision == KillDecision::Duplicate);
    CHECK_FALSE(tracker.Complete(event));
    REQUIRE(tracker.FindForHit(300, 12));
    const auto next = Observation{99, 7, *tracker.FindForHit(300, 12), Source::DirectPlayer, 100, 0, true, true, true};
    CHECK_FALSE(tracker.Add({301, 24, 13})); // ID still belongs to a live unit
    REQUIRE(tracker.Reserve(next));
    REQUIRE(tracker.Complete(next));
    CHECK_FALSE(tracker.Reserve(next));
    CHECK(tracker.size() == 0);
    CHECK_FALSE(tracker.Add({300, 24, 11})); // tickets stay unique for the full arena
}
Context Guest(DamageAuthority mode = DamageAuthority::Unverified) {
    auto c = Host(mode);
    c.localSlot = 1;
    c.actors[0].control = 2;
    c.actors[1].control = 0;
    return c;
}
Observation Kill(std::uintptr_t attacker = 100, std::uint8_t slot = 0) {
    return {99, 7, {300, 24, 11}, Source::DirectPlayer, attacker, slot, true, true, true};
}
Hit DirectHit(std::uintptr_t attacker = 100, std::uint8_t slot = 0) {
    auto o = Kill(attacker, slot);
    o.killed = false;
    return {o, 1234, true, EventPath::Authoritative, false};
}
}

TEST_CASE("Online combat waits for a briefly interrupted native countdown", "[online][online_combat]") {
    using namespace rmre5::online_stage_combat;
    CountdownWatch watch;
    CHECK(watch.Observe(true, 1.0) == ClockState::Running);
    CHECK(watch.Observe(false, 2.0) == ClockState::Waiting);
    CHECK(watch.Observe(false, 4.9) == ClockState::Waiting);
    CHECK(watch.Observe(true, 5.0) == ClockState::Running);
    CHECK(watch.Observe(false, 5.5) == ClockState::Waiting);
    CHECK(watch.Observe(false, 8.5) == ClockState::Stopped);
}

TEST_CASE("Stage recovery separates verified deaths, native removals and unreadable scans", "[online][online_combat]") {
    using namespace rmre5::online_stage_combat;
    EnemyWatch watch;
    CHECK(watch.Observe(Presence::Alive, 10.0) == Recovery::Continue);
    SECTION("zero health lets an ordinary hit callback finish before neutral credit") {
        CHECK(watch.Observe(Presence::Dead, 11.0) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Dead, 11.25) == Recovery::CountDeath);
    }
    SECTION("retirement after a verified zero still counts a death") {
        CHECK(watch.Observe(Presence::Dead, 11.0) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Missing, 11.25) == Recovery::CountDeath);
    }
    SECTION("returning alive resets terminal observations") {
        CHECK(watch.Observe(Presence::Dead, 11.0) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Alive, 11.25) == Recovery::Continue);
        CHECK(watch.Observe(Presence::Missing, 11.5) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Missing, 14.5) == Recovery::Replace);
    }
    SECTION("an unreadable frame cannot confirm consecutive absence") {
        CHECK(watch.Observe(Presence::Missing, 11.0) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Unknown, 13.75) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Missing, 14.25) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Missing, 17.25) == Recovery::Replace);
    }
    SECTION("unverified state is bounded without inventing kills or missing units") {
        CHECK(watch.Observe(Presence::Unknown, 11.0) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Unknown, 14.25) == Recovery::Wait);
        CHECK(watch.Observe(Presence::Unknown, 23.0) == Recovery::Unresolved);
    }
}

TEST_CASE("A removed native enemy frees its registration without completing a kill", "[online][online_combat]") {
    rmre5::online_stage_combat::Tracker tracker(Host(), true);
    const auto old = Kill();
    REQUIRE(tracker.Add(old.enemy));
    CHECK_FALSE(tracker.RetireMissing({300, 25, 11}));
    REQUIRE(tracker.RetireMissing(old.enemy));
    CHECK_FALSE(tracker.RetireMissing(old.enemy));
    CHECK(tracker.Inspect(old).decision == KillDecision::Untracked);
    CHECK_FALSE(tracker.Add(old.enemy));
    REQUIRE(tracker.Add({300, 24, 12}));
    CHECK_FALSE(tracker.FindForHit(300, 11));
    CHECK(tracker.Inspect(old).decision == KillDecision::Untracked);
    REQUIRE(tracker.FindForHit(300, 12));
}

TEST_CASE("Online kill credit is host-only, attributed and reserved exactly once", "[online][online_combat]") {
    Policy host(Host());
    REQUIRE(host.valid());
    REQUIRE(host.Register({300, 24, 11}));
    CHECK_FALSE(host.Register({301, 24, 12}));
    CHECK_FALSE(host.Register({300, 25, 12}));
    CHECK_FALSE(host.Register({301, 25, 11}));
    const auto event = Kill(200, 1); // remote player from the host's perspective
    CHECK(host.InspectKill(event).decision == KillDecision::Eligible);
    CHECK(host.InspectKill(event).seat == 1);
    REQUIRE(host.ReserveKill(event));
    CHECK(host.InspectKill(event).decision == KillDecision::InFlightOrFailed);
    CHECK_FALSE(host.ReserveKill(event));
    REQUIRE(host.FinishKill(event));
    CHECK(host.InspectKill(event).decision == KillDecision::Duplicate);
    CHECK_FALSE(host.FinishKill(event));
    CHECK_FALSE(host.ReserveKill(event));
    // A new ticket can reuse old game IDs; an event carrying the old ticket can
    // never advance the new unit.
    REQUIRE(host.Register({300, 24, 12}));
    auto changed = event;
    changed.attacker = 100; changed.attackerSlot = 0;
    CHECK(host.InspectKill(changed).decision == KillDecision::Untracked);
    CHECK(host.InspectKill(event).decision == KillDecision::Duplicate);
    Policy guest(Guest());
    CHECK_FALSE(guest.Register({300, 24, 11}));
    CHECK(guest.InspectKill(event).decision == KillDecision::GuestObserver);
}

TEST_CASE("Online kill attribution refuses unknown source and stale identities", "[online][online_combat]") {
    Policy host(Host());
    REQUIRE(host.Register({300, 24, 11}));
    auto event = Kill();
    SECTION("grenade") { event.source = Source::Grenade; }
    SECTION("trap") { event.source = Source::Trap; }
    SECTION("unknown") { event.source = Source::Unknown; }
    SECTION("wrong actor pointer") { event.attacker = 999; }
    SECTION("actor and network slot mismatch") { event.attackerSlot = 1; }
    SECTION("no lethal event") { event.killed = false; }
    CHECK(host.InspectKill(event).decision == KillDecision::Unattributed);
    CHECK_FALSE(host.ReserveKill(event));
}

TEST_CASE("Online kill tracking requires current session and independent spawn provenance", "[online][online_combat]") {
    Policy host(Host());
    REQUIRE(host.Register({300, 24, 11}));
    auto event = Kill();
    event.epoch++;
    CHECK(host.InspectKill(event).decision == KillDecision::SessionMismatch);
    event = Kill(); event.generation++;
    CHECK(host.InspectKill(event).decision == KillDecision::SessionMismatch);
    event = Kill(); event.liveMappingVerified = false;
    CHECK(host.InspectKill(event).decision == KillDecision::SessionMismatch);
    event = Kill(); event.spawnProvenanceVerified = false;
    CHECK(host.InspectKill(event).decision == KillDecision::Untracked);
    event = Kill(); event.enemy.networkId++;
    CHECK(host.InspectKill(event).decision == KillDecision::Untracked);
    event = Kill(); event.enemy.ticket++;
    CHECK(host.InspectKill(event).decision == KillDecision::Untracked);
    event = Kill(); event.enemy.object++;
    CHECK(host.InspectKill(event).decision == KillDecision::Untracked);
    CHECK_FALSE(host.ReserveKill(event));
    auto invalid = Host(); invalid.actorMappingVerified = false;
    CHECK_FALSE(Policy(invalid).valid());
    invalid = Host(); invalid.actors[1].control = 0;
    CHECK_FALSE(Policy(invalid).valid());
    invalid = Host(); invalid.actors[1].object = invalid.actors[0].object;
    CHECK_FALSE(Policy(invalid).valid());
    invalid = Host(); invalid.damageAuthority = static_cast<DamageAuthority>(99);
    CHECK_FALSE(Policy(invalid).valid());
}

TEST_CASE("Confirmed unattributed director deaths are an explicit host-only opt-in", "[online][online_combat]") {
    auto death = Kill();
    death.source = Source::Unknown;
    death.attacker = 0;
    death.attackerSlot = 0xFF;
    Policy strict(Host());
    REQUIRE(strict.Register(death.enemy));
    CHECK(strict.InspectKill(death).decision == KillDecision::Unattributed);
    CHECK_FALSE(strict.ReserveKill(death));

    Policy guest(Guest(), true);
    CHECK(guest.InspectKill(death).decision == KillDecision::GuestObserver);
    rmre5::online_stage_combat::Tracker tracker(Host(), true);
    REQUIRE(tracker.Add(death.enemy));
    const auto decision = tracker.Inspect(death);
    REQUIRE(decision.decision == KillDecision::Eligible);
    CHECK(decision.seat == -1);
    REQUIRE(tracker.Reserve(death));
    CHECK(tracker.Inspect(death).decision == KillDecision::InFlightOrFailed);
    CHECK_FALSE(tracker.Reserve(death));
    auto claimed = Kill();
    CHECK(tracker.Inspect(claimed).decision == KillDecision::Untracked);
    REQUIRE(tracker.Complete(death));
    CHECK(tracker.size() == 0);
    CHECK(tracker.Inspect(death).decision == KillDecision::Duplicate);
    CHECK_FALSE(tracker.Complete(death));
    CHECK_FALSE(tracker.Add(death.enemy));
}

TEST_CASE("Unattributed death opt-in does not relax provenance or damage authority", "[online][online_combat]") {
    Policy host(Host(DamageAuthority::Host), true);
    REQUIRE(host.Register({300, 24, 11}));
    auto death = Kill();
    death.source = Source::Unknown;
    SECTION("not lethal") { death.killed = false; }
    SECTION("wrong epoch") { ++death.epoch; }
    SECTION("wrong generation") { ++death.generation; }
    SECTION("mapping unverified") { death.liveMappingVerified = false; }
    SECTION("spawn provenance unverified") { death.spawnProvenanceVerified = false; }
    SECTION("wrong object") { ++death.enemy.object; }
    SECTION("wrong network id") { ++death.enemy.networkId; }
    SECTION("wrong ticket") { ++death.enemy.ticket; }
    SECTION("ambiguous direct player") { death.source = Source::DirectPlayer; death.attacker = 999; }
    SECTION("grenade category") { death.source = Source::Grenade; }
    SECTION("trap category") { death.source = Source::Trap; }
    SECTION("environment category") { death.source = Source::Environment; }
    CHECK(host.InspectKill(death).decision != KillDecision::Eligible);
    CHECK_FALSE(host.ReserveKill(death));
    Hit hit{death, 1234, true, EventPath::Authoritative, false};
    hit.observation.source = Source::Unknown;
    CHECK(host.InspectHit(hit).decision == HitDecision::Reject);
    CHECK_FALSE(host.ReserveHit(hit));
}

TEST_CASE("Online modifier authority chooses exactly one verified path", "[online][online_combat]") {
    Policy host(Host(DamageAuthority::Host));
    Policy guest(Guest(DamageAuthority::Host));
    REQUIRE(host.Register({300, 24, 11}));
    auto hostShot = DirectHit();
    auto guestShot = DirectHit(200, 1);
    CHECK(host.InspectHit(hostShot).decision == HitDecision::Apply);
    CHECK(host.InspectHit(guestShot).decision == HitDecision::Apply);
    CHECK(guest.InspectHit(hostShot).decision == HitDecision::ObserveOnly);
    CHECK(guest.InspectHit(guestShot).decision == HitDecision::ObserveOnly);
    REQUIRE(host.ReserveHit(guestShot));
    CHECK(host.InspectHit(guestShot).decision == HitDecision::Duplicate);
    CHECK_FALSE(host.ReserveHit(guestShot));
    auto collision = guestShot;
    collision.observation.attacker = 100; collision.observation.attackerSlot = 0;
    CHECK(host.InspectHit(collision).decision == HitDecision::Reject);
    auto replica = hostShot;
    replica.hitId++;
    replica.path = EventPath::Replicated;
    CHECK(host.InspectHit(replica).decision == HitDecision::ObserveOnly);
    replica.path = EventPath::Authoritative;
    replica.alreadyModified = true;
    CHECK(host.InspectHit(replica).decision == HitDecision::ObserveOnly);
}

TEST_CASE("Attacker-owned modifiers run only on attacker's device", "[online][online_combat]") {
    Policy host(Host(DamageAuthority::AttackerOwner));
    Policy guest(Guest(DamageAuthority::AttackerOwner));
    REQUIRE(host.Register({300, 24, 11}));
    const auto hostShot = DirectHit();
    const auto guestShot = DirectHit(200, 1);
    CHECK(host.InspectHit(hostShot).decision == HitDecision::Apply);
    CHECK(host.InspectHit(guestShot).decision == HitDecision::ObserveOnly);
    CHECK(guest.InspectHit(hostShot).decision == HitDecision::ObserveOnly);
    CHECK(guest.InspectHit(guestShot).decision == HitDecision::Apply);
    REQUIRE(guest.ReserveHit(guestShot));
    CHECK(guest.InspectHit(guestShot).decision == HitDecision::Duplicate);
}

TEST_CASE("Online damage multiplier fails closed without confirmed ownership", "[online][online_combat]") {
    Policy unknown(Host());
    REQUIRE(unknown.Register({300, 24, 11}));
    CHECK(unknown.InspectHit(DirectHit()).decision == HitDecision::Reject);
    Policy host(Host(DamageAuthority::Host));
    REQUIRE(host.Register({300, 24, 11}));
    auto hit = DirectHit();
    SECTION("missing hit identity") { hit.hitId = 0; }
    SECTION("unverified hit identity") { hit.hitIdentityVerified = false; }
    SECTION("unknown hook path") { hit.path = EventPath::Unknown; }
    SECTION("invalid hook path") { hit.path = static_cast<EventPath>(99); }
    SECTION("unknown actor") { hit.observation.attacker = 0; }
    SECTION("grenade") { hit.observation.source = Source::Grenade; }
    SECTION("trap") { hit.observation.source = Source::Trap; }
    SECTION("unverified spawn") { hit.observation.spawnProvenanceVerified = false; }
    SECTION("unverified live mapping") { hit.observation.liveMappingVerified = false; }
    SECTION("not a tracked unit") { hit.observation.enemy.networkId++; }
    CHECK(host.InspectHit(hit).decision == HitDecision::Reject);
    CHECK_FALSE(host.ReserveHit(hit));
}

// M11b A1 (2026-11-28, the user: "a stable online version"): a spawn that fails is skipped and tried again; only six within
// 30 seconds end the stage.
TEST_CASE("online spawns: one failure is skipped, a run of them ends the stage", "[online_combat]") {
    rmre5::online_stage_combat::SpawnSetbacks s;
    for (int i = 0; i < 5; ++i) CHECK_FALSE(s.Fail(i * 1.0));
    CHECK(s.Fail(5.0));  // the sixth within 30 s
    rmre5::online_stage_combat::SpawnSetbacks spread;
    for (int i = 0; i < 5; ++i) CHECK_FALSE(spread.Fail(i * 1.0));
    CHECK_FALSE(spread.Fail(40.0));  // a new window: failures far apart never end it
    CHECK(spread.count() == 1);
}

TEST_CASE("a group kill needs the actor and member of the same seat", "[online][online_combat][coop]") {
    auto c = Host();
    c.players = GENERATE(3, 4);
    c.actors[2] = {600, 12, 2};
    if (c.players == 4) c.actors[3] = {700, 7, 2};
    Policy p(c);
    REQUIRE(p.valid());
    CHECK(c.BossBlastSeats(2) == 4u);
    CHECK(c.BossBlastSeats(-1) == (1u << c.players) - 1);
    CHECK(c.HasSeat(c.players - 1));
    CHECK_FALSE(c.HasSeat(c.players));
    const auto& last = c.actors[c.players - 1];
    const auto event = Kill(last.object, last.networkSlot);
    REQUIRE(p.Register(event.enemy));
    CHECK(p.InspectKill(Kill(last.object, 1)).decision == KillDecision::Unattributed);
    CHECK(p.InspectKill(event).seat == c.players - 1);
    REQUIRE(p.ReserveKill(event));
    REQUIRE(p.FinishKill(event));
    CHECK(p.InspectKill(event).decision == KillDecision::Duplicate);
    auto guest = c;
    guest.actors[0].control = 2;
    guest.localSlot = last.networkSlot;
    guest.actors[c.players - 1].control = 0;
    REQUIRE(Valid(guest));
    CHECK(Policy(guest).InspectKill(event).decision == KillDecision::GuestObserver);
    c.actors[2].networkSlot = c.guestSlot;
    CHECK_FALSE(Valid(c));
    c.actors[2] = {c.actors[0].object, 12, 2};
    CHECK_FALSE(Valid(c));
}

TEST_CASE("group markers wait for eight seconds without damage per survivor", "[online][online_combat]") {
    rmre5::online_combat::LastEnemies watch;
    CHECK_FALSE(watch.Mark(1, 100, 54, 2));
    CHECK_FALSE(watch.Mark(1, 101, 80, 2));
    CHECK_FALSE(watch.Mark(1, 100, 53, 9.9));
    CHECK_FALSE(watch.Mark(1, 100, 53, 10));
    CHECK(watch.Mark(1, 101, 80, 10));
    CHECK(watch.Mark(1, 100, 53, 18));
    CHECK_FALSE(watch.Mark(2, 100, 53, 19));
    CHECK_FALSE(watch.Mark(2, 100, 0, 28));
}
TEST_CASE("only a group weapon hit on the actual boss selects its bar", "[online][online_combat]") {
    using namespace rmre5::online_combat;
    for (int n : {3, 4}) {
        CHECK(WeaponBar(n, false, 1, 1, 2) == BossBar::Primary);
        CHECK(WeaponBar(n, false, 2, 1, 2) == BossBar::Second);
        CHECK(WeaponBar(n, false, 3, 1, 2) == BossBar::None);
        CHECK(WeaponBar(n, true, 1, 1, 2) == BossBar::None);
    }
    CHECK(WeaponBar(2, false, 1, 1, 2) == BossBar::None);
}
