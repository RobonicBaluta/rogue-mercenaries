#pragma once

// The taunt on the keyboard (Discord #bug-reports "Taunt botton not present for a timer" 1583497732671279125, 2026-12-18: "there
// is no way to complete the timer thing ... Maybe binding the taunt to another button just for those 'Timer' things may help.
// At least on keyboard."). RE5 gives the keyboard no taunt: the game's own is a pad's two stick clicks (R3 + L3). So the Bonus
// Time cards and style missions that ask for one (Showboat, Full Combo, Show Off, High Five: rm::AsksTaunt) could not
// be done on a keyboard: a keyboard player's log (Discord "Missing RPG and Striker", 2026-12-21) drew Show Off four times and
// missed it 0 of 5 each time, without one taunt, while the stage clear's pose played the same character's taunt every arena.
//
// The keyboard player's taunt key (adapter.json "taunt_key_scancode", default T; 0 turns it off) starts the game's own taunt
// by id during a run's arena, the way the stage clear's pose does (clear_pose.h): the missions see it as any taunt (by its
// action class), and online the game's co-op sync plays it on the partner's PC as it plays the pose's. The key is the mod's
// (hidden from the game) while the skills' keys are (skill_keys.h: back to the game while dying, down, held or hit).
// Only from standing, as the pose (this change's second read: a keyboard player walking or running still holds W, and a
// push of the stick cuts the taunt on its first step, before the missions see it): a press while moving or aiming waits
// kKeepSeconds for the player to stand.
#include <string>
#include <string_view>

namespace rmre5::tauntkey {

inline constexpr const char* kTauntClass = "cPlAction_pl_act_provoke";
inline constexpr int kDefaultKey = 0x14;      // T (a DirectInput scan code)
inline constexpr double kKeepSeconds = 1.0;   // a press while moving or aiming waits this long for the player to stand
inline constexpr double kTakeSeconds = 0.5;   // a start is a request the next action step takes: the taunt shows by then

// The actions the key taunts from: standing (clear_pose.h's Calm). Not walking or running, aiming, shooting, reloading, a
// knife, a melee, a dodge, hurt, held, down, in a move of the mod's, nor while the taunt already plays.
inline bool From(std::string_view action) { return action == "cPlAction_pl_act_wait" || action == "cPlAction_pl_act_relax"; }

// A key from adapter.json: a scan code the keyboard has (1..255), else none.
inline bool KeyOn(int scancode) { return (scancode > 0 && scancode < 256) || (scancode >= 0x102 && scancode < 0x108); }  // or the mouse's middle and side buttons

// One player's key, tick by tick.
struct Seat {
    bool was = false;            // the key down at the last tick
    double pressedAt = -100.0;   // a press still waiting for an action it taunts from
    double startedAt = -100.0;   // the last taunt the key started (to see whether it showed)
    bool watching = false;       // that taunt not seen as the player's action yet
};

// A tick: `down` the key now, `action` the player's, `may` whether the player may taunt at all (a run's arena, in control, no
// screen open, no move of the mod's, not transformed). True: start the taunt now (then tell Started).
inline bool Step(Seat& s, bool down, std::string_view action, bool may, double now) {
    if (down && !s.was) s.pressedAt = now;
    s.was = down;
    if (now - s.pressedAt > kKeepSeconds) return false;
    if (!may || !From(action)) return false;
    s.pressedAt = -100.0;
    return true;
}

// Not live (no arena, the key not this player's): nothing kept, and a key already held is no press when it comes back (T
// held through an arena's start, or an online guest's arena flag back after a stall).
inline void Idle(Seat& s, bool down) {
    s = {};
    s.was = down;
}

// The taunt asked for: its showing is watched (Seen) for the log.
inline void Started(Seat& s, double now) {
    s.startedAt = now;
    s.watching = true;
}

enum class Shown { Waiting, Yes, No };
// After Started: whether the taunt showed as the player's action (Yes once, No once kTakeSeconds passed without it).
inline Shown Seen(Seat& s, std::string_view action, double now) {
    if (!s.watching) return Shown::Waiting;
    if (action == kTauntClass) {
        s.watching = false;
        return Shown::Yes;
    }
    if (now - s.startedAt < kTakeSeconds) return Shown::Waiting;
    s.watching = false;
    return Shown::No;
}

// What a card that asks for a taunt shows: the key's name and the pad's (the skill rings' way, "Q / LB+RB").
inline std::string Hint(std::string_view keyName) {
    std::string out = "TAUNT  ";
    if (!keyName.empty()) out += std::string(keyName) + " / ";
    return out + "L3+R3";
}

}  // namespace rmre5::tauntkey
