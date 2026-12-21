// Two of the 2026-12-21 online run's breaks: the enemies left once an online arena is over (online_arena_over.h: held still
// on both PCs, those at zero given their death by the host) and a new gun's rounds (online_start_items.h NewGunMagazine: as
// far as its capacity at level 0, the new record's max).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_arena_over.h"
#include "../adapters/re5/src/online_start_items.h"

using rmre5::online_arena_over::Asked;
using rmre5::online_arena_over::kAskAgain;
using rmre5::online_arena_over::kAsks;
using rmre5::online_arena_over::Next;
using rmre5::online_arena_over::Step;
using rmre5::online_arena_over::Unit;

namespace {
// The chainsaw Majini of that run: put at zero by the timed fight's end, walking, this PC's, free to react.
Unit Chainsaw() {
    Unit u;
    u.hp = 0;
    u.canReact = true;
    u.ownedHere = true;
    return u;
}
constexpr double kNow = 100.0;
}  // namespace

TEST_CASE("arena over: one left at zero is given its death by the host, held on the guest", "[arena_over]") {
    const Unit u = Chainsaw();
    CHECK(Next(u, true, {}, kNow) == Step::Death);
    CHECK(Next(u, false, {}, kNow) == Step::Hold);  // the guest never kills the host's enemies: it holds its copy
}

TEST_CASE("arena over: a refused death is held, asked again a moment later, a few times at most", "[arena_over]") {
    const Unit u = Chainsaw();
    CHECK(Next(u, true, Asked{kNow, 1}, kNow + 0.1) == Step::Hold);
    CHECK(Next(u, true, Asked{kNow, 1}, kNow + kAskAgain) == Step::Death);
    CHECK(Next(u, true, Asked{kNow, kAsks}, kNow + 10.0) == Step::Hold);
}

TEST_CASE("arena over: one still standing with health is held, never killed", "[arena_over]") {
    Unit u = Chainsaw();
    u.hp = 6500;
    CHECK(Next(u, true, {}, kNow) == Step::Hold);
    CHECK(Next(u, false, {}, kNow) == Step::Hold);
}

TEST_CASE("arena over: one at zero the host cannot kill now", "[arena_over]") {
    Unit away = Chainsaw();
    away.ownedHere = false;  // the guest's PC runs it for a while (a grab of its player): held
    CHECK(Next(away, true, {}, kNow) == Step::Hold);
    Unit busy = Chainsaw();
    busy.canReact = false;  // getting up, a climb, a hold of a player: left to end it (held, it never would), then its death
    CHECK(Next(busy, true, {}, kNow) == Step::Leave);
    CHECK(Next(busy, false, {}, kNow) == Step::Hold);  // the guest holds its copy: the host's death reaches it
    Unit grab = busy;
    grab.grabbing = true;  // ... but one holding a player is held: its grab would play out under the screens
    CHECK(Next(grab, true, {}, kNow) == Step::Hold);
    Unit dog = Chainsaw();
    dog.ownDeathWatch = true;  // a dog's death is DriveOnlineDogDeaths's (with the game's mark): held, never killed here
    CHECK(Next(dog, true, {}, kNow) == Step::Hold);
    dog.canReact = false;  // ... but left to end what it does, so that it can be given it
    CHECK(Next(dog, true, {}, kNow) == Step::Leave);
}

TEST_CASE("arena over: the dying, a falling boss and a player's hold are left alone", "[arena_over]") {
    Unit dying = Chainsaw();
    dying.dying = true;
    CHECK(Next(dying, true, {}, kNow) == Step::Leave);
    CHECK(Next(dying, false, {}, kNow) == Step::Leave);
    Unit falling = Chainsaw();
    falling.boss = falling.bossFalling = true;
    CHECK(Next(falling, true, {}, kNow) == Step::Leave);
    CHECK(Next(falling, false, {}, kNow) == Step::Leave);
    Unit snapped = Chainsaw();
    snapped.playerHold = true;  // a neck snap, a finisher: its death comes by itself
    CHECK(Next(snapped, true, {}, kNow) == Step::Leave);
}

TEST_CASE("arena over: a boss still standing (END THIS ARENA) is held, never given a death here", "[arena_over]") {
    Unit boss = Chainsaw();
    boss.boss = true;
    CHECK(Next(boss, true, {}, kNow) == Step::Hold);
    CHECK(Next(boss, false, {}, kNow) == Step::Hold);
    boss.hp = 9000;
    CHECK(Next(boss, true, {}, kNow) == Step::Hold);
}

TEST_CASE("arena over: a grab is a catch, a hold, a hang or a bite", "[arena_over]") {
    using rmre5::online_arena_over::GrabbingAction;
    CHECK(GrabbingAction("cEm10ActBackHold"));
    CHECK(GrabbingAction("cEm20ActAtkHanging"));
    CHECK(GrabbingAction("cEm30ActAtkEat"));
    CHECK(GrabbingAction("cEm34ActAtkCatch"));
    CHECK_FALSE(GrabbingAction("cEm10ActRise"));
    CHECK_FALSE(GrabbingAction("cEm10ActLadderUp"));
}

TEST_CASE("arena over: one held that is to be left alone now gets its motion back", "[arena_over]") {
    using rmre5::online_arena_over::LetGo;
    CHECK(LetGo(Step::Leave, true));   // its fall begun, or the host's PC runs it again while it cannot react
    CHECK_FALSE(LetGo(Step::Leave, false));
    CHECK_FALSE(LetGo(Step::Hold, true));
    CHECK_FALSE(LetGo(Step::Death, true));  // a started death gives its motion back itself
}

TEST_CASE("new gun: its rounds as far as its capacity at level 0", "[new_gun_magazine]") {
    using rmre5::start_items::NewGunMagazine;
    CHECK(NewGunMagazine(30, 25) == 25);  // the Px4: item table 30, level 0 25 (the daily's refused reward)
    CHECK(NewGunMagazine(5, 5) == 5);     // the M3: both 5
    CHECK(NewGunMagazine(8, 10) == 8);    // a level 0 above the item table's: the item table's
    CHECK(NewGunMagazine(30, 0) == 30);   // no level table: the item table's
    CHECK(NewGunMagazine(1, 0) == 1);     // the rocket launcher
    CHECK(NewGunMagazine(0, 25) == 0);    // no magazine stays none
}
