// Nightmare Jill's two Jills as a team (the Nightmare Jill workshop, desk nightamare-jill, answered 2026-12-18; the user,
// 2026-12-17: "The clone is not aggressive enough and she flinches also while not attacking, also has no synergy with the main
// Jill"). Her clone is the game's other Jill (uEm83), with none of the boss Jill's tuning. The user's picks: Jill's flinch rule
// for her too (bullets never make her reel, explosions and a big burst do, one attack in 3 can't be broken), the gunner (she
// keeps you under fire from range, kicks up close and rolls away, never idle), and every team move: cover fire, set-up and
// finisher, she covers Jill, crossfire, one Jill each in split screen, the pincer. The rules here, the game's side in mod.cpp
// (DriveJillClone, nightmare_drive.inc) and hooks_combat.cpp (her refused reels, the Jills' hits on each other).
#pragma once

#include <cmath>
#include <string_view>

namespace rmre5::jillpair {

// ---- Her actions (uEm83's, research/re5-engine-map.md) ----

/// A hurt reaction of hers (cEm83ActDmg...: the bullets' reel, the blows, the knock-down; never a death).
inline bool HurtReaction(std::string_view a) { return a.rfind("cEm83ActDmg", 0) == 0; }

/// Whether a reel she is asked into is refused (Jill's flinch rule, an armoured attack): any hurt reaction, but her getting
/// up, and a blow's own next step (knocked down) while a reel the rule let through still plays.
inline bool Refused(std::string_view current, std::string_view requested) {
    if (!HurtReaction(requested) || requested == "cEm83ActDmgGetup") return false;
    if (HurtReaction(current) && requested == "cEm83ActDmgKnockDown") return false;
    return true;
}

/// Her attacks: the flying kick and the burst. One in armor_every of them cannot be broken.
inline bool Attack(std::string_view a) { return a == "cEm83ActAtckKick" || a == "cEm83ActFire"; }

/// Free for the mod to start a move: standing, walking, running, turning, stepping back, aiming between bursts. Anything else
/// (a reel, an attack, a roll, a reload, her entrance, a jump down, a player's grab, her death) is left to finish.
inline bool Free(std::string_view a) {
    return a == "cEm83ActWait" || a == "cEm83ActWalk" || a == "cEm83ActRun" || a == "cEm83ActTurn" || a == "cEm83ActBack" ||
           a == "cEm83ActReady" || a == "cEm83ActReadyEnd";
}

/// A step of a player's way to grab her (as the boss Jill's rescue: no_rescue refuses it).
inline bool GrabStep(std::string_view a) {
    return a == "cEm83ActCaught" || a.rfind("cEm83ActPinioned", 0) == 0 || a.rfind("cEm83ActPlEvent_", 0) == 0;
}

// ---- The boss Jill's (uEm84) ----

/// Her close moves (the high kick, the sweep, the slide): the clone's cover fire begins with one.
inline bool JillCloseMove(std::string_view a) {
    return a == "cEm84ActAtckHiKick" || a == "cEm84ActAtckAshibarai" || a == "cEm84ActAtckSliding";
}

/// Her reel (a hurt reaction; never the device's stagger, DmgCore, which no_rescue refuses).
inline bool JillReel(std::string_view a) { return a.rfind("cEm84ActDmg", 0) == 0 && a != "cEm84ActDmgCore"; }

/// Free to raise her guns or come in: as mod.cpp DriveJill's, and not already firing.
inline bool JillFree(std::string_view a) {
    for (std::string_view busy : {"Atck", "Dmg", "Die", "Climb", "Jump", "Hang", "Handrail", "Catch", "Caught", "Pinion", "Strip", "Sleep",
                                  "Appear", "Provoke", "WideFire", "Roll", "Fire", "Dash"}) {
        if (a.find(busy) != std::string_view::npos) return false;
    }
    return !a.empty();
}

/// A player reeling, knocked down or getting up (cPlAction_pl_act_damage_...).
inline bool PlayerHurt(std::string_view a) { return a.find("pl_act_damage_") != std::string_view::npos; }

// ---- Where ----

struct Flat {
    double x = 0.0, z = 0.0;
};

inline double Distance(Flat a, Flat b) { return std::hypot(a.x - b.x, a.z - b.z); }

/// The yaw that faces `to` from `from` (the game's: atan2(dx, dz), radians).
inline double YawToward(Flat from, Flat to) { return std::atan2(to.x - from.x, to.z - from.z); }

/// The pincer's point: `distance` from the player on the far side from Jill, turned `turn` radians off the line through them
/// (a side as well as the back), the side nearer the clone so she runs the shorter way. Jill on the player: the clone's side.
inline Flat FlankPoint(Flat player, Flat jill, Flat clone, double distance, double turn) {
    double dx = player.x - jill.x, dz = player.z - jill.z;
    double len = std::hypot(dx, dz);
    if (len < 1.0) {
        dx = clone.x - player.x;
        dz = clone.z - player.z;
        len = std::hypot(dx, dz);
    }
    if (len < 1.0) {
        dx = 0.0;
        dz = 1.0;
        len = 1.0;
    }
    dx /= len;
    dz /= len;
    Flat best{};
    double bestDistance = 1.0e30;
    for (const double t : {turn, -turn}) {
        const double c = std::cos(t), s = std::sin(t);
        const Flat p{player.x + (dx * c - dz * s) * distance, player.z + (dx * s + dz * c) * distance};
        const double d = Distance(p, clone);
        if (d < bestDistance) {
            bestDistance = d;
            best = p;
        }
    }
    return best;
}

/// Her rolls (cEm83ActAvoid: the action's +0x10 picks one): 0 forward, 1 to her +x side, 2 back, 3 to her -x side.
enum class RollWay { Forward = 0, SideA = 1, Back = 2, SideB = 3 };

/// A roll aside, the two sides in turn.
inline RollWay Aside(unsigned n) { return n % 2 == 0 ? RollWay::SideA : RollWay::SideB; }

// ---- The gunner ----

struct Gunner {
    double range_near = 600.0;  // cm: nearer, she rolls back now and then
    double range_far = 1200.0;  // farther, she runs closer (and fires less often)
    double kick_range = 200.0;
    double kick_every = 3.0;
    double fire_every = 2.0;  // the pause after a burst before the next
    double idle_max = 1.5;
    double roll_every = 2.5;
};

enum class Move { None, Kick, RollBack, Fire, Run };

struct GunnerState {
    double lastFire = -1.0e9;  // her last moment in a burst (the pause runs from its end)
    double lastKick = -1.0e9;
    double lastBackRoll = -1.0e9;
    double freeSince = -1.0;
    bool rollAfterKick = false;  // her kick done: she rolls away
    bool fireAfterRoll = false;  // a roll instead of a reel: a burst after it
};

/// What she does now, with her player `distance` cm away (`sameFloor`: not on the balcony above or below), free or not
/// (Free). None: nothing new (busy, or a move under way).
inline Move PickGunner(const Gunner& t, GunnerState& s, double now, bool free, bool hasTarget, bool sameFloor, double distance) {
    if (!free || !hasTarget) {
        s.freeSince = -1.0;
        return Move::None;
    }
    if (s.freeSince < 0.0) s.freeSince = now;
    const auto fire = [&] {
        s.lastFire = now;
        s.freeSince = -1.0;
        return Move::Fire;
    };
    if (s.rollAfterKick) {
        s.rollAfterKick = false;
        s.lastBackRoll = now;
        s.freeSince = -1.0;
        return Move::RollBack;
    }
    if (sameFloor && distance <= t.kick_range && now - s.lastKick >= t.kick_every) {
        s.lastKick = now;
        s.rollAfterKick = true;
        s.freeSince = -1.0;
        return Move::Kick;
    }
    if (s.fireAfterRoll) {
        s.fireAfterRoll = false;
        return fire();
    }
    const bool farOff = distance > t.range_far;
    if (now - s.lastFire >= (farOff ? 1.5 : 1.0) * t.fire_every) return fire();
    if (farOff) return Move::Run;
    if (sameFloor && distance < t.range_near && now - s.lastBackRoll >= 2.0 * t.roll_every) {
        s.lastBackRoll = now;
        s.freeSince = -1.0;
        return Move::RollBack;
    }
    if (now - s.freeSince >= t.idle_max) return fire();  // never idle in sight of you
    return Move::None;
}

// ---- The team moves ----

/// Once every `every` s at most (0: never), as `now` passes `next`.
inline bool Due(double& next, double now, double every) {
    if (every <= 0.0 || now < next) return false;
    next = now + every;
    return true;
}

/// Crossfire: every `every` s both raise their guns (the notice is the warning), a beat, both fire. `ready`: both free, a
/// player standing. Raise: raise both now; Shoot: both fire now.
struct Crossfire {
    bool raising = false;
    double at = -1.0;    // the raise's start
    double next = -1.0;  // the next one (set from the fight's start)
};
enum class CrossStep { None, Raise, Shoot };

inline CrossStep StepCrossfire(Crossfire& c, double now, double every, double beat, bool ready) {
    if (every <= 0.0) return CrossStep::None;
    if (c.next < 0.0) c.next = now + every;
    if (c.raising) {
        if (now - c.at < beat) return CrossStep::None;
        c.raising = false;
        c.next = now + every;
        return CrossStep::Shoot;
    }
    if (now < c.next) return CrossStep::None;
    if (!ready) {
        c.next = now + 1.0;  // soon, once both can
        return CrossStep::None;
    }
    c.raising = true;
    c.at = now;
    return CrossStep::Raise;
}

/// Set-up and finisher: the clone's kick hit a player; once that player reeled or went down and is up again, Jill comes in.
/// Due: start Jill's move now. Dropped: the kick put them in no reaction (within 0.8 s), or they stayed down past 6 s.
struct Finisher {
    int seat = -1;
    double hitAt = -1.0;
    bool hurt = false;
};
enum class FinisherStep { None, Due, Dropped };

inline FinisherStep StepFinisher(Finisher& f, double now, bool playerHurt) {
    if (f.seat < 0) return FinisherStep::None;
    if (playerHurt) f.hurt = true;
    const double since = now - f.hitAt;
    if ((!f.hurt && since > 0.8) || since > 6.0) {
        f = {};
        return FinisherStep::Dropped;
    }
    if (f.hurt && !playerHurt) {
        f = {};
        return FinisherStep::Due;
    }
    return FinisherStep::None;
}

/// Split screen: each Jill takes one player (Jill the one nearer her as it begins), kept while both stand; one player down,
/// both go for the other. -1: none.
struct Split {
    int jill = -1, clone = -1;
};

inline void AssignSplit(Split& s, bool standing0, bool standing1, double jillTo0, double jillTo1) {
    if (standing0 && standing1) {
        if (s.jill >= 0 && s.clone >= 0 && s.jill != s.clone) return;
        s.jill = jillTo0 <= jillTo1 ? 0 : 1;
        s.clone = 1 - s.jill;
    } else if (standing0 || standing1) {
        s.jill = s.clone = standing0 ? 0 : 1;
    } else {
        s = {};
    }
}

}  // namespace rmre5::jillpair
