// The enemies left once an online arena is over (2026-12-21, the user's run, desktop-rjc1qut hosting and the Deck: "after the
// elite "?" fights I got killed by the chainsaw guy and then it played the partner died thing, enemies should freeze or
// something"). A timed fight (an Elite Ambush, Chela's swarm) ends on its time with enemies standing, and END THIS ARENA too;
// the host puts them at zero health (director::Kill, the game's SubHp), but only a hit that kills starts a death: a Majini at
// zero drops when its current action ends (a walk never does), any other class fights on (zero_health.h). Solo's screens stop
// the world (match_ui PauseWorld); online the world runs under the stage clear, the shop and the map. That day two chainsaw
// Majini (uEm22) at 0 of 6500 health cut both players down under those screens (22:48:18 the Deck's player, 22:48:40 the
// host's), and the host's own fall ended the shop's inventory session: "The destination could not be confirmed by both players."
//
// So from the moment this PC's arena is over (its display phase 2) until the next arena starts, each tick, every enemy in the
// game's list:
//  - left alone: one dying already, a falling boss (its fall is the boss code's; held as a standing boss while it grabs or
//    attacks, FightsOn), one a player holds (the neck snap, a finisher: they end in its death by themselves);
//  - on the host, one at zero health this PC runs: while it cannot react (getting up, a climb) it is left to end that action,
//    held it never would, but one holding a player is held (its grab would play out under the screens); then given its death
//    (DriveZeroHealth's: a Majini its blow-away reaction, any other class its own death; the game sends that action to the
//    other PC), asked again each kAskAgain while it does not die, at most kAsks times; a dog's death is DriveOnlineDogDeaths'
//    (with the game's mark);
//  - every other one is held still (its body's motion layers at speed 0, as the game's own ice and HoldStill do), on both PCs,
//    a boss still standing (END THIS ARENA) too, never given a death here.
// When the next arena starts (a next arena on the same map keeps the match), the held ones are let go; so is one held that is
// to be left alone now (its fall begun, the host's PC running it again).
#pragma once

#include <string_view>

namespace rmre5::online_arena_over {

inline constexpr double kAskAgain = 1.0;
inline constexpr int kAsks = 3;

enum class Step { Leave, Hold, Death };

struct Unit {
    int hp = 0;
    bool dying = false;          // its action is a death (zero_health.h DyingAction)
    bool boss = false;           // the arena's boss
    bool bossFalling = false;    // the arena's boss, beaten: its fall plays (online_bosses::DeadBoss)
    bool playerHold = false;     // a player's hold of it (kill_credit.h HoldOf): it ends in its death by itself
    bool canReact = false;       // not holding a player, climbing, jumping or getting up (CanReact)
    bool ownedHere = false;      // this PC runs it now (engine::EnemyOwnedHere)
    bool ownDeathWatch = false;  // a dog: DriveOnlineDogDeaths gives its death
    bool grabbing = false;       // its action holds a player (GrabbingAction)
    bool fightsOn = false;       // its action holds a player or attacks (FightsOn): a falling boss's fall given up
};

// An enemy's action that holds a player: CanReact's grabs (a catch, a hold, a hang, a bite).
inline bool GrabbingAction(std::string_view action) {
    for (const char* w : {"Catch", "Hold", "Hang", "Eat"})
        if (action.find(w) != std::string_view::npos) return true;
    return false;
}

// A beaten boss's action that is no fall: a grab or an attack (the game took it back into the fight; Discord "Cheating
// Uroboros" 2026-12-25: the Uroboros at zero held the guest's player in its near grab under the stage clear, killed her). Such
// a boss is held still as a standing boss is, on both PCs (the guest's copy plays the host's actions), and let go once its
// action is none of these (its escape, its fall started by the host's DriveOnlineBossFall).
inline bool FightsOn(std::string_view action) { return GrabbingAction(action) || action.find("Atk") != std::string_view::npos; }

// Its death asked: when last and how many times (`asks` 0: never).
struct Asked {
    double at = 0.0;
    int asks = 0;
};

// One enemy this tick, the arena over: `host` this PC runs the run.
inline Step Next(const Unit& u, bool host, const Asked& asked, double now) {
    if (u.dying || u.playerHold || (u.bossFalling && !u.fightsOn)) return Step::Leave;
    if (u.boss) return Step::Hold;
    if (host && u.hp <= 0 && u.ownedHere) {
        if (!u.canReact) return u.grabbing ? Step::Hold : Step::Leave;
        if (!u.ownDeathWatch && asked.asks < kAsks && (asked.asks == 0 || now - asked.at >= kAskAgain)) return Step::Death;
    }
    return Step::Hold;
}

// A unit held so far whose step now is to be left alone gets its motion back (held, its fall or its action would never end).
inline bool LetGo(Step step, bool held) { return held && step == Step::Leave; }

}  // namespace rmre5::online_arena_over
