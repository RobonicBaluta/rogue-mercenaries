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

/// Her guns up or her attack under way (her raise, her aim, her burst, her kick): a gun's reel she shrugs off is shrugged off
/// where she stands, with no roll that would end it (Discord "Jill's Clone is uh... special", MrPatriot, 0.4.0a, 2026-12-25:
/// the shrug's rolls ended her bursts, 48 in one fight).
inline bool KeepsOnShooting(std::string_view a) { return Attack(a) || a == "cEm83ActReadyBgn" || a == "cEm83ActReady"; }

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
    if (farOff && sameFloor) return Move::Run;  // another floor: no straight run at it (bursts and the jump down instead)
    if (sameFloor && distance < t.range_near && now - s.lastBackRoll >= 2.0 * t.roll_every) {
        s.lastBackRoll = now;
        s.freeSince = -1.0;
        return Move::RollBack;
    }
    if (now - s.freeSince >= t.idle_max) return fire();  // never idle in sight of you
    return Move::None;
}

// ---- Her moves held against her own brain ----
// (Discord "Jill's Clone is uh... special", MrPatriot, 0.4.0a, 2026-12-25: "she only attacked me once via shooting during the
// whole thing, she repositions and can't decide on what to do". In every saved log the mod raised her guns 155 times and
// fired 0: her raise, cEm83ActReadyBgn (update 0x00932410), sets the unit's done flag +0x1BA0 at its motion's end and a frame
// later asks for Ready, id 14, at the lowest priority; her brain's Walk or Turn took her first, 0.5 s in, every time. Her
// brain fires from the raise's end itself: ReadyBgn -> Fire -> Ready -> Fire (Fire's update 0x00932B60: five shots, then the
// done flag and Ready). uEnemy's ChangeAction 0x009D9DC0 clears the done flag on every request, before the hooked base. The
// mod's runs were taken the same way within 0.3 s.)

/// What the mod has her doing that her brain must not end: a burst (her raise, her aim, her five shots) or a run.
enum class Hold { None, Burst, Run };

/// Her brain's request of `requested` is refused while `hold` holds: in a burst walking, waiting, turning, stepping back,
/// running or lowering her guns; in a run walking, waiting, turning or stepping back. Her rolls, kicks, reels (their own
/// rule), grabs, death and her guns' own steps always pass: her raise's and her burst's own way on, Ready (her raise asks for
/// it at its end, Fire after its five shots), so a burst ends by itself and the mod lets go as she leaves Fire. The mod's
/// own requests are not asked (hooks: engine::InModActionRequest).
inline bool HoldRefuses(Hold hold, std::string_view requested) {
    if (hold == Hold::None) return false;
    const bool walk = requested == "cEm83ActWait" || requested == "cEm83ActWalk" || requested == "cEm83ActTurn" || requested == "cEm83ActBack";
    if (hold == Hold::Run) return walk;
    return walk || requested == "cEm83ActRun" || requested == "cEm83ActReadyEnd";
}

/// A burst the mod asked for (her guns raised first): Fire from Ready at once (her raise asks for it at its end, and the hold
/// keeps her brain's walk from taking its place), or from her raise after `late` s; Wait while it plays; Drop once something
/// else took her (after `settle` s, the time her request takes to start). Not on the done flag: her raise asks for Ready a
/// frame after setting it, which could take the place of a Fire asked for in between.
enum class QueueStep { Wait, Fire, Drop };
inline QueueStep StepQueuedBurst(std::string_view action, double since, double late = 0.8, double settle = 0.05) {
    if (action == "cEm83ActReady") return QueueStep::Fire;
    if (action == "cEm83ActReadyBgn") return since >= late ? QueueStep::Fire : QueueStep::Wait;
    return since > settle ? QueueStep::Drop : QueueStep::Wait;
}

/// A burst's hold, from her raise (or the burst asked for) to her last shot.
struct BurstHold {
    bool on = false;
    double since = 0.0;    // the raise or the burst asked for
    double fireAt = -1.0;  // Fire asked for (-1: not yet)
    bool firing = false;   // seen in Fire
};

inline void StartBurstHold(BurstHold& h, double now, bool fireNow) {
    if (!h.on) {
        h = {};
        h.on = true;
        h.since = now;
    }
    if (fireNow) h.fireAt = now;
}

/// One tick of a burst's hold: whether it still holds. `raising`: the mod still waits to fire (its queue, the crossfire's
/// beat); held only while she is in her raise or aim (once `settle` s let the raise start): a reel, a roll or a kick that took
/// her in the beat goes its own way out. It ends once her burst is over or was cut (she left Fire), once Fire asked for does
/// not start within 0.25 s, once nothing waits to fire, and after `cap` s whatever happens (her raise 0.5 s, her five shots
/// 1.5 s in the game's own runs).
inline bool StepBurstHold(BurstHold& h, double now, std::string_view action, bool raising, double cap = 4.0, double settle = 0.15) {
    if (!h.on) return false;
    bool on = true;
    if (now - h.since >= cap) {
        on = false;
    } else if (action == "cEm83ActFire") {
        h.firing = true;
    } else if (h.firing) {
        on = false;
    } else if (h.fireAt >= 0.0) {
        on = now - h.fireAt < 0.25;
    } else {
        on = raising && (action == "cEm83ActReadyBgn" || action == "cEm83ActReady" || now - h.since < settle);
    }
    if (!on) h = {};
    return on;
}

/// A run's progress: the nearest she came to its point and when. Stuck once she came no `step` cm nearer for `wait` s (a
/// wall, a pillar, steps: the mod steers her straight and holds her brain's way round off), so the run ends there.
struct RunProgress {
    double best = 1.0e30;
    double at = 0.0;
};
inline bool RunStuck(RunProgress& p, double now, double left, double step = 40.0, double wait = 0.7) {
    if (p.best >= 1.0e29 || left < p.best - step) {
        p.best = left;
        p.at = now;
        return false;
    }
    return now - p.at >= wait;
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
