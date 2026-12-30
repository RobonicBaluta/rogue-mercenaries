// Whose a kill is when no hit of the player's own made it (adapters/re5/src/kill_credit.h; the user's style run on the
// Deck, 2026-12-03): a thrown grenade's, and an enemy held in the neck snap from behind.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/kill_credit.h"

using namespace rmre5::killcredit;

TEST_CASE("a hand, incendiary or flash grenade's or a proximity bomb's kill is a player's; dynamite and barrels are not", "[missions]") {
    for (const char* cls : {"uWp06", "uWp07", "uWp08", "uWp0a"}) {
        INFO(cls);
        CHECK(ThrownExplosive(cls));
    }
    for (const char* cls : {"uWp6d", "uOm0934", "uOm0886", "uEm14", "uWp02", "uWp0c", ""}) {
        INFO(cls);
        CHECK_FALSE(ThrownExplosive(cls));
    }
}

TEST_CASE("an enemy in a player's hold is that player's melee kill; the neck snap's from behind", "[missions]") {
    const Hold neck = HoldOf("cEmAction_pl_act_attack_neck");
    CHECK(neck.held);
    CHECK(neck.back);
    const Hold thrown = HoldOf("cEmAction_pl_act_attack_throw");
    CHECK(thrown.held);
    CHECK_FALSE(thrown.back);
    for (const char* action : {"cEm10ActDmgFire", "cEm10ActWait", "cPlAction_pl_act_attack_neck", ""}) {
        INFO(action);
        CHECK_FALSE(HoldOf(action).held);
    }
}

TEST_CASE("a grenade's kill goes to the seat that last had a grenade in hand, else the first", "[missions]") {
    const double none[4] = {-100.0, -100.0, -100.0, -100.0};
    CHECK(ThrowerSeat(none, 1) == 0);
    CHECK(ThrowerSeat(none, 2) == 0);
    const double second[4] = {10.0, 12.5, -100.0, -100.0};
    CHECK(ThrowerSeat(second, 2) == 1);
    CHECK(ThrowerSeat(second, 1) == 0);  // solo: only the first
    const double first[4] = {14.0, 12.5, -100.0, -100.0};
    CHECK(ThrowerSeat(first, 2) == 0);
}

// A tester, 2026-12-04: "if you kill uroboros Aheri with a rocket launcher the game crash after the cutscene". The rocket's
// one shot puts her into cEm42ActDead with her health untouched; the mod counts a boss dead in its own death action.
TEST_CASE("a boss's own death action is its death; a killing attack or a damage fall is not", "[missions]") {
    for (const char* death : {"cEm42ActDead", "cEm40ActDead", "cEm44ActDie", "cEm84ActDieNormal", "cEm83ActDieNormal"}) {
        INFO(death);
        CHECK(OwnDeath(death));
    }
    for (const char* other : {"cEm80ActAtkSyutoDie", "cEm82DmgLastPinionDie", "cEm42ActWait", "cEm42ActCoreEnter", "cEm42ActCoreDamage",
                              "cEm80ActShrink", "cEmAction_pl_act_attack_neck", ""}) {
        INFO(other);
        CHECK_FALSE(OwnDeath(other));
    }
}

TEST_CASE("split screen: a kill's perks are its killer's, a barrel's the last hurter's or nobody's", "[run]") {
    // Player 2's own hit: theirs.
    KillSeat k = KillerSeat(1, -1, -1, 0, true);
    CHECK(k.seat == 1);
    CHECK(k.perks);
    // Player 2's grenade (the user's run with a friend, 2026-12-05: four came in as player 1's).
    k = KillerSeat(-1, -1, 1, 0, true);
    CHECK(k.seat == 1);
    CHECK(k.perks);
    // A bomb's owner before a thrower.
    k = KillerSeat(-1, 0, 1, -1, true);
    CHECK(k.seat == 0);
    // A barrel's blast on an enemy player 2 hurt last: theirs.
    k = KillerSeat(-1, -1, -1, 1, true);
    CHECK(k.seat == 1);
    CHECK(k.perks);
    // A barrel's blast on an enemy nobody hurt: nobody's perks (it healed player 1 through Field Medic).
    k = KillerSeat(-1, -1, -1, -1, true);
    CHECK(k.seat == 0);
    CHECK_FALSE(k.perks);
    // Solo: the player's, perks and all, as always; who hurt it last does not matter.
    k = KillerSeat(-1, -1, -1, -1, false);
    CHECK(k.seat == 0);
    CHECK(k.perks);
    k = KillerSeat(-1, -1, -1, 1, false);
    CHECK(k.seat == 0);
    CHECK(k.perks);
}

TEST_CASE("online: a thrown grenade is its last holder's, a proximity bomb its own holder's or the Mine Layer's", "[run][online]") {
    const double never[2] = {-100.0, -100.0}, second[2] = {-100.0, 30.0}, both[2] = {50.0, 30.0};
    const double quartet[4] = {10, -1, 60, 70}, empty[4] = {-1, -1, -1, -1};
    CHECK(ExplosiveSeat("uWp06", quartet, empty, 0) == 3);
    CHECK(ExplosiveSeat("uWp0a", quartet, empty, 4) == 2);
    CHECK(ExplosiveSeat("uWp06", second, never, 0) == 1);
    CHECK(ExplosiveSeat("uWp07", both, never, 0) == 0);
    CHECK(ExplosiveSeat("uWp06", never, second, 3) == -1);  // a bomb in hand says nothing of a grenade
    // A bomb: who had one in hand, never who last had a grenade.
    CHECK(ExplosiveSeat("uWp0a", second, both, 0) == 0);
    CHECK(ExplosiveSeat("uWp0a", both, second, 1) == 1);
    CHECK(ExplosiveSeat("uWp0a", second, never, 1) == 0);  // none seen: the Mine Layer's
    CHECK(ExplosiveSeat("uWp0a", second, never, 2) == 1);
    CHECK(ExplosiveSeat("uWp0a", second, never, 0) == -1);
    // The enemies' dynamite and the stage's barrels are nobody's.
    CHECK(ExplosiveSeat("uWp6d", both, both, 3) == -1);
    CHECK(ExplosiveSeat("", both, both, 3) == -1);
}

// A tester's Plague flamethrower (Discord, 2026-12-26): with an element's look the game's flame is off, and every kill of its
// flame and poison came in with no gun named, so "kills with an elemental gun" never counted them. The mod's own blow that
// killed it says what it was; a player's kill counted soon after is that blow's, one held in a player's move the move's.
TEST_CASE("the mod's own killing blow names the kill's gun and element: a player's kill soon after, not a held one", "[missions]") {
    const ModBlow flame{10.0, ModDamage{"flamethrower", std::string("w_f"), true}};
    CHECK(BlowKilled(flame, 10.0, 6.0, true, false));
    CHECK(BlowKilled(flame, 15.9, 6.0, true, false));
    CHECK_FALSE(BlowKilled(flame, 16.0, 6.0, true, false));  // too long after: something else killed it
    CHECK_FALSE(BlowKilled(flame, 9.0, 6.0, true, false));   // before it: an older death of a unit at that address
    CHECK_FALSE(BlowKilled(flame, 11.0, 6.0, false, false)); // nobody's kill
    CHECK_FALSE(BlowKilled(flame, 11.0, 6.0, true, true));   // held in a player's move: the move's melee kill
}

// A burn or a poison is an elemental gun's only for the time its element set: a skill's burn, a gun level's poison or an
// incendiary grenade that tops it up (the same burn, the later end) makes the rest theirs (the second read, 2026-12-26).
TEST_CASE("a burn or poison is an elemental gun's until its element's own time ends, whoever tops it up", "[missions]") {
    double burn = 0.0;
    burn = ElementUntil(burn, 10.0, 5.0, true);   // Plague's poison or an Incendiary proc's burn: 5 s
    CHECK(burn == 15.0);
    burn = ElementUntil(burn, 14.5, 5.0, false);  // a gun level's burn on top: the end stays the element's
    CHECK(burn == 15.0);
    CHECK(TickElemental(true, false, 14.9, burn, 0.0));
    CHECK_FALSE(TickElemental(true, false, 15.0, burn, 0.0));  // the rest of the burn is the level's
    burn = ElementUntil(burn, 16.0, 3.0, true);               // the element again
    CHECK(burn == 19.0);
    CHECK(ElementUntil(19.0, 16.0, 1.0, true) == 19.0);       // a shorter one keeps the later end
    // Either the burn or the poison being the element's makes the tick's kill elemental; neither going, none.
    CHECK(TickElemental(true, true, 12.0, 0.0, 13.0));
    CHECK(TickElemental(true, true, 12.0, 13.0, 0.0));
    CHECK_FALSE(TickElemental(true, true, 12.0, 0.0, 0.0));
    CHECK_FALSE(TickElemental(false, false, 12.0, 13.0, 13.0));
    CHECK_FALSE(TickElemental(false, true, 12.0, 13.0, 0.0));  // the burn's time is no poison's
}

TEST_CASE("Rebecca's poison outlasts another guest's napalm and keeps its kill", "[skills][online][missions]") {
    TickOwners sources;
    sources.poison = GENERATE(2, 3);
    sources.burn = 1;
    sources.flame = 0;
    sources.stacks = 1;
    sources.cloud = sources.poison;
    double hp = 10.0;
    int lethal = -1, hits = 0;
    const auto apply = [&](int seat, double amount, bool fire, bool toxic) {
        CHECK(fire != toxic);
        CHECK(seat == (fire ? 1 : sources.poison));
        const double damage = sources.Whole(seat, amount);
        if (hp > 0 && damage >= hp) lethal = seat;
        hp -= damage;
        ++hits;
    };
    for (double t = 0.5; t <= 2.0; t += 0.5)
        sources.Timed(t < 1.5, t < 6.0, 1.0, 2.0, apply);
    CHECK(hits == 6);
    CHECK(hp == 0.0);
    CHECK(lethal == sources.poison);
    CHECK(sources.cloud == sources.poison);
    CHECK(sources.Whole(sources.flame, 0.75) == 0.0);
    CHECK(sources.Whole(sources.stacks, 0.5) == 0.0);
    CHECK(sources.Whole(sources.flame, 0.25) == 1.0);
    sources.burn = sources.poison;
    int combined = 0;
    sources.Timed(true, true, 1.0, 2.0, [&](int seat, double amount, bool fire, bool toxic) {
        CHECK(seat == sources.poison);
        CHECK(amount == 3.0);
        CHECK(fire);
        CHECK(toxic);
        ++combined;
    });
    CHECK(combined == 1);
}
