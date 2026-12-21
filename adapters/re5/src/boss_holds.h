// A boss's kill that keeps holding its fallen victim (2026-11-29, a tester's split-screen run of 2026-11-28 on s304):
// U-8's grab (cEm43ActCatch) turns into cEm43ActCatchKill once its claw lands, and the held player's cEm43ActCatchKill_Pl
// plays the kill (0x008D1770: U-8's own motion list, then health 0). CatchKill itself has no end (its update 0x008CE950
// only plays its sound): the game ends the match there. In a co-op run the fall is held back while the other player
// stands, so U-8 stood in it holding the fallen player for 95 s and was shot from 15737 to 0 without a move. Once the
// victim is down and the kill has played, the boss starts `after` and fights on.
//
// Uroboros Wesker's tornado the same way (2026-12-21, online, arena 12; the user: "Wesked if he kills someone with the tornado
// the game is softlocked like with U-8"): his cEm82AtkTornado (step 0x0092B440), once a player is in the tornado
// (cEm8ePlEvent_Tornado, whose start 0x009553E0 kills them), sets application flag 0x200, asks for the death event and goes to
// a state that does nothing more: the match is meant to end there. 0x200 takes every pad's input (sBioPad, 0x0079AB35) and only
// the attack's end (0x0092B7A0) clears it, so the player still standing could not move until they left.
#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace rmre5 {

struct HeldKill {
    const char* cls;
    const char* action;  // the kill
    const char* after;   // started once it lets go
    double played;       // seconds the kill takes to play (the victim read 0 health at most 5.1 s in)
    // The event its victim is in, for a kill that keeps no pointer to them (nullptr: U-8's re5::off::kU8CaughtUnit). Such a
    // kill counts from when its victim is down with another player standing, and never lets go without one: the same action
    // is an ordinary attack until it catches somebody. It takes the players' input as it plays (HeldKillFreesInput).
    const char* victimIn = nullptr;
};

inline constexpr HeldKill kHeldKills[] = {
    {"uEm43", "cEm43ActCatchKill", "cEm43ActWait", 6.0},
    {"uEm82", "cEm82AtkTornado", "cEm82ActWait", 4.0, "cEm8ePlEvent_Tornado"},
};

// A kill still running this long lets go whatever its victim reads.
inline constexpr double kHeldKillLongest = 12.0;

inline const HeldKill* FindHeldKill(std::string_view cls, std::string_view action) {
    for (const HeldKill& k : kHeldKills) {
        if (cls == k.cls && action == k.action) return &k;
    }
    return nullptr;
}

// Whether a boss `heldFor` seconds into `kill` lets go: its victim is down (health 0 or less) and the kill has played,
// or it has held kHeldKillLongest. `victimHp` is empty when the victim cannot be read. `sameBody`: it holds the one it was
// already made to let go of (the fallen stay in the tornado's event until the arena ends, and his next tornado finds them there
// again): nothing to play a second time, it lets go at once.
inline bool HeldKillEnds(const HeldKill& kill, double heldFor, std::optional<int> victimHp, bool sameBody = false) {
    const bool down = victimHp.has_value() && *victimHp <= 0;
    if (kill.victimIn != nullptr) return down && (sameBody || heldFor >= kill.played);
    return heldFor >= kHeldKillLongest || (heldFor >= kill.played && down);
}

// Whether `action` is such an event of a player's (HeldKill::victimIn).
inline bool HeldKillEvent(std::string_view action) {
    return !action.empty() && std::any_of(std::begin(kHeldKills), std::end(kHeldKills),
                                          [&](const HeldKill& k) { return k.victimIn != nullptr && action == k.victimIn; });
}

// Whether the players' input a held kill took is given back now, while the kill still plays: one with a victim's event, once
// that victim is down and another player stands.
inline bool HeldKillFreesInput(const HeldKill& kill, std::optional<int> victimHp, bool otherStands) {
    return kill.victimIn != nullptr && otherStands && victimHp.has_value() && *victimHp <= 0;
}

// ---- A boss's hold that ends in a kill (moved from mod.cpp's ReleaseBossHolds, 2026-12-09) ---------------------------------
// The Uroboros' near grab and Uroboros Mkono's share one hold (cEm40ActNearCatchOk, cEm41ActNearCatchOk: update 0x008ABF90):
// it loops, then plays its kill and sets the player's health to 0, past the run's health and the developer invulnerability
// (2026-11-08, build/runs/20261108-174744-bossarena-uEm41-s308: caught at full health, dead 11 s later). The player mashes
// to break free, which starts the grabber's NearEscape. In a run that escape comes after kHoldRelease if he is still held
// (the far grabs drain a little and pull him in; they do not kill). research/re5-engine-map.md.
struct BossHold {
    const char* hold;
    const char* escape;
};
inline constexpr BossHold kLethalHolds[] = {
    {"cEm40ActNearCatchOk", "cEm40ActNearEscape"},
    {"cEm41ActNearCatchOk", "cEm40ActNearEscape"},
    {"cEm82AtkDrillWait", "cEm82AtkDrillRelease"},  // Uroboros Wesker's drill (before its DrillDie)
};
inline constexpr double kHoldRelease = 4.0;

inline const BossHold* LethalHold(std::string_view action) {
    for (const BossHold& h : kLethalHolds) {
        if (action == h.hold) return &h;
    }
    return nullptr;
}

// A lethal hold `heldFor` seconds in is let go (once: `done`).
inline bool HoldReleaseDue(double heldFor, bool done) { return !done && heldFor >= kHoldRelease; }

// ---- A boss's scripted kills, turned into a plain attack in a run as they begin (moved from mod.cpp's TameBossKills) -------
// Wesker's knife-hand (cEm80ActAtkSyutoStart, then AtkSyuto with the player in SyutoEsc_PL, then AtkSyutoDie) kills at full
// health past the run's health, its perks and the developer invulnerability, with the story's death fade (2026-11-08,
// scripts/test_black_screen.sh: two of four arenas, build/runs/20261108-150643-blackscreen r3, r4).
struct ScriptedKill {
    const char* cls;
    const char* start;    // the move's first action
    const char* instead;  // the attack started in its place
    double hurt = 0.0;    // the share of the nearest player's maximum health it takes instead (never the last 1)
};
inline constexpr ScriptedKill kScriptedKills[] = {
    {"uEm81", "cEm80ActAtkSyutoStart", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyutoStart", "cEm80ActAtkKick"},
    // Its later parts, should one begin on its own (2026-11-22: at zero health, after his fall, he went
    // straight into AtkSyutoDie and the player took the story's death in a won arena).
    {"uEm81", "cEm80ActAtkSyuto", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyuto", "cEm80ActAtkKick"},
    {"uEm81", "cEm80ActAtkSyutoDie", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyutoDie", "cEm80ActAtkKick"},
    // The user, 2026-11-22 (Midnight Wesker): "he uses the rocket launching but has no animation so he
    // just tps there so take that out". AtkMissile is the hangar story's (8 s, then he stood 24 m away
    // on another level); his gun instead. RokeUke, his stand after a rocket hits him, held him 6 s at 1
    // health ("he does his stand down animation and stays 1 hp for a long time"); a stagger instead.
    {"uEm81", "cEm80ActAtkMissile", "cEm80ActAtkGunReadyBgn"},
    {"uEm80", "cEm80ActAtkMissile", "cEm80ActAtkGunReadyBgn"},
    {"uEm81", "cEm80ActRokeUke", "cEm80ActDmgS"},
    {"uEm80", "cEm80ActRokeUke", "cEm80ActDmgS"},
    // Uroboros Wesker's drill grab (his second form, boss tuning): it ends in DrillDie, by its name the
    // story's kill (not seen: the grab never ran before 2026-11-22); his release and a heavy hit instead.
    {"uEm82", "cEm82AtkDrillDie", "cEm82AtkDrillRelease", 0.35},
};

inline const ScriptedKill* FindScriptedKill(std::string_view cls, std::string_view action) {
    for (const ScriptedKill& k : kScriptedKills) {
        if (cls == k.cls && action == k.start) return &k;
    }
    return nullptr;
}

// The held player's health after a scripted kill's heavy hit: `hurt` of their maximum, never under `least` (the game's dying
// line, re5::off::kPlayerDownAtHp: written straight in, health exactly 1 with no bleed-out under way is the game's "in
// death", as the anchor grab's mash found, Discord "Anchor Enemy No Escape" 2026-12-17); one already under it keeps theirs.
inline int HealthAfterScriptedKill(int hp, int max, double hurt, int least) {
    return std::max(std::min(hp, least), hp - static_cast<int>(std::lround(static_cast<double>(max) * hurt)));
}

// ---- A dead boss's fall (moved from mod.cpp's DriveBossFall, 2026-12-09) --------------------------------------------------
// The mod counts a boss dead when its health reaches zero, but some never die there: Wesker (uEm81) fights on at 0 of 8500
// (his death is scripted in the campaign), and the others only start their death from the hit that kills them, not from
// health taken some other way (Popokarimu walked on at zero after SubHp; build/runs/20261108-011728-bossarena-uEm44-s108).
// So a boss that has not begun a death of its own shortly after (an action named Die/Dead) is given its own: Wesker his
// Shrink, the weakened stagger the campaign's injection follows (6 s; build/runs/20261107-233900-boss-uEm81-s506), the
// others their death. The Uroboros dies by itself.
inline constexpr double kBossFallSeconds = 3.0;  // a dead boss's fall before the arena's screens (DriveArena)

struct ScriptedFall {
    const char* cls;
    const char* action;
    double after;  // seconds after its death: a killing hit's own death starts at once
};
inline constexpr ScriptedFall kScriptedFalls[] = {
    {"uEm81", "cEm80ActShrink", 0.0},    {"uEm80", "cEm80ActShrink", 0.0},    {"uEm44", "cEm44ActDie", 0.3},
    {"uEm84", "cEm84ActDieNormal", 0.3}, {"uEm83", "cEm83ActDieNormal", 0.3},
    // Uroboros Wesker fights on at zero health too (his end is the story's): his last pinned fall.
    {"uEm82", "cEm82DmgLastPinionDie", 0.0},
    // Uroboros Mkono (uEm41) has the Uroboros' deaths; its own health is 32767 (its end in the story
    // is the flamethrower room's), so one is given if it has not begun its own.
    {"uEm41", "cEm40ActDead", 0.3},
};

inline const ScriptedFall* FindScriptedFall(std::string_view cls) {
    for (const ScriptedFall& f : kScriptedFalls) {
        if (cls == f.cls) return &f;
    }
    return nullptr;
}

inline bool FallingByItself(std::string_view action) {
    return action.find("Die") != std::string_view::npos || action.find("Dead") != std::string_view::npos;
}

enum class FallStep {
    Late,    // past kBossFallSeconds: nothing more
    ItsOwn,  // no scripted fall: it falls by itself (the Uroboros' death sequence)
    Fell,    // it began its fall (or a death of its own, not an attack)
    Wait,    // its `after` not reached
    Start,   // its fall is started now
};

// A boss (or a boss's add that is a boss itself) `sinceDeath` seconds after its health reached zero, in `current`.
inline FallStep BossFallStep(const ScriptedFall* fall, double sinceDeath, std::string_view current) {
    if (sinceDeath > kBossFallSeconds) return FallStep::Late;
    if (fall == nullptr) return FallStep::ItsOwn;
    if (current == fall->action || (FallingByItself(current) && current.find("Atk") == std::string_view::npos)) return FallStep::Fell;
    if (sinceDeath < fall->after) return FallStep::Wait;
    return FallStep::Start;
}

// Fallen, one that fights on at zero health attacks no more (the user, 2026-11-22: "when you kill wesker, he played the
// taking chris heart animation and said I died yet I won"): an attack gives way to his fall again, kMaxRefalls times.
inline constexpr int kMaxRefalls = 20;
inline bool RefallDue(std::string_view current, int refalls) {
    return current.find("Atk") != std::string_view::npos && refalls < kMaxRefalls;
}

// ... and that while its match lasts, and after the run's end asked that match to end while the game still runs it (the mod
// counts the match ended once its countdown is 0; a tester, 2026-12-09: after FINISH the dead Uroboros Wesker was free again,
// his drill grab, cEm82AtkDrillDie, killed the player or left them marked "in death", and the game dropped its time-up).
// Only while the boss is still in the game's enemy list (the match's units go when the game ends it).
inline bool BossFallKept(bool inMatch, bool runEndWaits, bool bossListed) { return inMatch || (runEndWaits && bossListed); }

// ---- A boss's scenes hold the fight's other enemies (Discord #bug-reports "Nightmare U8 Cinematics", MrPatriot, 2026-12-17) -
// The campaign's U-8 fights alone, so its scenes stop nothing else: a Nightmare's Lickers kept attacking through them and
// killed players who could not move or see them. A scene is one of the boss's own scene actions, or a player in one of its
// events on them (the boss's class as "cEm43...", ending "_Pl": the grenade's throw cEm43GrenadDamageStart_Pl, the grab,
// its kill, its shake cEm43ActShakeAttack_Pl). While it plays and kBossSceneAfter after it, the mod's other enemies in
// the arena are held still and their hits on players are taken away (nightmare_drive.inc). The reporter's run (0.3.9d,
// adapter.log 21:18:46 - 21:20:17) shows the Lickers free through U-8's moves (a tongue grab at 21:20:13 under its hook,
// the player's death); U-8 was never downed there, so its scenes themselves are not in those logs.
struct BossScene {
    const char* cls;
    const char* action;
};
inline constexpr BossScene kBossScenes[] = {
    {"uEm43", "cEm43ActDownStart"},          // its legs shot from under it: the camera on its fall (2.7 s)
    {"uEm43", "cEm43ActGrenadDamageStart"},  // a grenade in its open mouth: the throw's scene (7.7 s, 2026-11-22 15:04:45)
};
inline constexpr double kBossSceneAfter = 0.75;     // still held this long after (the camera on its way back)
inline constexpr double kBossSceneLongest = 15.0;   // one scene holds them no longer than this
inline constexpr double kBossAwayLongest = 40.0;    // ... and one trip out of the player's reach (below) no longer than this

inline bool BossSceneAction(std::string_view cls, std::string_view action) {
    for (const BossScene& s : kBossScenes) {
        if (cls == s.cls && action == s.action) return true;
    }
    return false;
}

// Whether `playerAction` is one of the boss's own events on a player: "c" + its class without the "u" ("uEm43" ->
// "cEm43"), ending "_Pl". Only the classes with scenes (kBossScenes) count.
inline bool PlayerInBossEvent(std::string_view cls, std::string_view playerAction) {
    bool known = false;
    for (const BossScene& s : kBossScenes) known = known || cls == s.cls;
    if (!known || cls.size() < 2 || cls.front() != 'u' || playerAction.size() < cls.size() + 3) return false;
    if (playerAction.front() != 'c' || playerAction.substr(1, cls.size() - 1) != cls.substr(1)) return false;
    const char next = playerAction[cls.size()];  // a word starts there ("cEm43Act...", "cEm43Grenad..."), not more of a class
    if (next < 'A' || next > 'Z') return false;
    return playerAction.substr(playerAction.size() - 3) == "_Pl";
}

// One fight's hold through its scenes.
struct BossSceneHold {
    std::string scene;    // the scene playing ("": none): the boss's action, or "player N in <its event>"
    double played = 0.0;  // its game time so far
    double after = 0.0;   // the hold's time left once it is over
};

// Each tick, with the scene playing now ("": none) and the game time since the last tick (`dt`, 0 while the game is paused,
// so a pause uses up nothing): whether the others are held. A scene keeps the hold kBossSceneAfter past its end and lets go
// once it has played `longest` (a player left in one of its events, a co-op fall held in U-8's kill); another scene starts
// its own count.
inline bool BossSceneHolds(BossSceneHold& s, std::string_view scene, double dt, double longest = kBossSceneLongest) {
    if (scene.empty()) {
        s.scene.clear();
        s.played = 0.0;
    } else if (scene != s.scene) {
        s.scene = std::string(scene);
        s.played = 0.0;
    } else {
        s.played += dt;
    }
    if (!scene.empty() && s.played <= longest) {
        s.after = kBossSceneAfter;
        return true;
    }
    s.after -= dt;
    return s.after > 0.0;
}

// ---- U-8 out of the player's reach (the user, 2026-12-20: "Lickers keep spawning and they still don't stay still when
// something else happens, like when the U-8 goes to the ceiling and you can't do much") ------------------------------------
// U-8 is on one of three levels (re5::off::kU8Level; static 2026-12-20, and 114 trips in 42 saved logs): the ceiling it drops
// its young from, the platform's edge where it is fought, the shaft under the platform. Its cEm43ActShift moves it, and the
// action's id says to which level (the game's own table, 0x00F809A0); the level is written as the move ends. So it is out of
// reach from the start of a Shift that leaves the platform to the end of the one that comes back: 9 s mostly, up to 31 s when it
// goes by the shaft to the ceiling. The scenes above go by an action's name and miss it: its moves along the platform's edge
// are cEm43ActShift too.
inline constexpr int kU8Ceiling = 0;
inline constexpr int kU8Platform = 1;
inline constexpr int kU8Shaft = 2;

// The level a cEm43ActShift of action id `id` ends on; none for an id that is not one.
inline std::optional<int> U8ShiftTo(int id) {
    constexpr int kTo[] = {kU8Platform, kU8Platform, kU8Platform, kU8Platform,  // 3-6: along the platform's edge
                           kU8Ceiling,  kU8Ceiling,  kU8Ceiling,  kU8Ceiling,   // 7-10: along the ceiling
                           kU8Shaft,    kU8Shaft,    kU8Shaft,    kU8Shaft,     // 11-14: along the shaft
                           kU8Ceiling,  kU8Platform, kU8Shaft,    kU8Platform, kU8Ceiling};  // 15-19: from one to another
    constexpr int kFirst = 3;
    constexpr int kCount = static_cast<int>(sizeof(kTo) / sizeof(kTo[0]));
    if (id < kFirst || id >= kFirst + kCount) return std::nullopt;
    return kTo[id - kFirst];
}

// Where U-8 is when it is out of the player's reach (for the log), nullptr while it is not. A level that is none of the three
// (a read gone wrong) is no trip.
inline const char* U8Away(int level, std::string_view action, int id) {
    if (level == kU8Platform && action == "cEm43ActShift") level = U8ShiftTo(id).value_or(kU8Platform);
    if (level == kU8Ceiling) return "up on the ceiling";
    if (level == kU8Shaft) return "down the shaft";
    return nullptr;
}

// ---- A player the boss itself knocked down (the same report: U-8's hook, 314 damage and 2.7 s on the floor under the event
// camera, 18:08:57.9) ------------------------------------------------------------------------------------------------------
inline constexpr double kKnockedDownAfter = 4.0;  // the fall and the getting up follow the boss's hit within this

// Whether `playerAction` is the fall or the getting up after a hit of the boss's `sinceHit` seconds ago (game time: a pause is
// no time on the floor). Only the classes with scenes (kBossScenes) count.
inline bool KnockedDownByBoss(std::string_view cls, std::string_view playerAction, double sinceHit) {
    const bool known = std::any_of(std::begin(kBossScenes), std::end(kBossScenes), [&](const BossScene& s) { return cls == s.cls; });
    if (!known || sinceHit < 0.0 || sinceHit > kKnockedDownAfter) return false;
    const auto is = [&](std::string_view name) { return playerAction.rfind(name, 0) == 0; };
    return is("cPlAction_pl_act_damage_blow") || is("cPlAction_pl_act_damage_get_up") || is("cPlAction_pl_act_damage_knock_down");
}

// ---- What a Nightmare's scene does with each enemy it holds ----------------------------------------------------------------
// Holding one still stops its motion, not its mind: a Licker's brain starts its next attack from where it stands. The attack
// itself goes no further than its first frame (each of its steps waits for its motion: static 2026-12-20), but its tongue is a
// unit of its own that strikes as the attack starts (re5::off::kLickerTongue: pulled back in, nightmare_drive.inc). And one held
// with a player in its grab would never let go: the player's event ends on the Licker's own flag, which its hurt action sets,
// and the grab's damage goes on.
enum class SceneHold {
    Still,     // held where it is
    LetGo,     // it has a player in its grab: it is made to let go, and runs till it has
    LetLand,   // off the ground as the scene began, or thrown off its player: it lands first
    StopMove,  // in an attack as the scene began: that ended, then held (else it would land as the scene is over)
};

inline constexpr double kSceneLandLongest = 1.5;  // off the ground at most this long before it is held anyway

// A Licker with someone in its grab, by its action's name (its tongue's catch, its pounce on one lying down).
inline bool LickerGrabs(std::string_view action) {
    const auto is = [&](std::string_view name) { return action.rfind(name, 0) == 0; };
    return is("cEm32ActTongueCatch") || is("cEm32ActTongueRelease") || is("cEm32ActMountHold") || is("cEm32ActMountFinish");
}

// A Licker's attack (its brain's choice), by its action's name.
inline bool LickerAttacks(std::string_view action) { return action.rfind("cEm32ActAtk", 0) == 0; }

// `holdsPlayer`: a player is in an event of its (a grab, whatever its class). For a Licker: `offGround` its flag
// (re5::off::kLickerOffGround: a leap, a fall, thrown back), `inAir` how long it has been set in this scene; `stood`, held still
// already at the last tick (an attack of it then has only just begun). `sinceLetGo`: since it was last made to let go of a player
// (another enemy has no such flag: it gets that long for its throw back). Both in game time.
inline SceneHold SceneHoldFor(std::string_view cls, std::string_view action, bool holdsPlayer, bool offGround, double inAir, bool stood,
                              double sinceLetGo = 1.0e9) {
    const bool licker = cls == "uEm32";
    if (holdsPlayer || (licker && LickerGrabs(action))) return SceneHold::LetGo;
    if (!licker) return sinceLetGo < kSceneLandLongest ? SceneHold::LetLand : SceneHold::Still;
    if (offGround && inAir < kSceneLandLongest) return SceneHold::LetLand;
    return !stood && LickerAttacks(action) ? SceneHold::StopMove : SceneHold::Still;
}

// ---- A dead boss's event flags (the user, 2026-11-23: after Uroboros Wesker "the next stage never comes") ----------------
// Cleared each tick from kDeadBossFlagsAfter after its death, while its match lasts and while the stage change waits.
inline constexpr double kDeadBossFlagsAfter = 0.3;
inline bool ClearDeadBossFlagsDue(bool runActive, bool bossDead, bool fallen, double sinceDeath, bool inMatch, bool stageChangePending) {
    return runActive && bossDead && fallen && sinceDeath >= kDeadBossFlagsAfter && (inMatch || stageChangePending);
}

}  // namespace rmre5
