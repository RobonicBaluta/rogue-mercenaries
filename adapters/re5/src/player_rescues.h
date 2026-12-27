// What keeps a player from being stuck (moved from mod.cpp and hooks_combat.cpp 2026-12-09 so the tests run them): a co-op
// fall, a jump with no way down, a player the game counts as dying at a stage change, and the health a stage's end carries.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace rmre5 {

// ---- A co-op fall (0.2.5, 2026-11-21: "a co-op fall no longer stops the other player"; 2026-12-02: a computer partner's) ---
// In a split-screen match the game freezes everyone as soon as one player is dead (its game-over check, the UI's input
// lock). While someone is down and a player at this machine stands, and the mod is not ending the match, the freeze and the
// lock are taken back: the other fights on and keeps the HUD. A computer partner's fall (Josh's backup, a stage's own
// partner) the same, one player too (the user's run 2026-12-02 08:07: "my hp bar and normal HUD was gone and I couldn't pick
// up anything from the floor"; a tester's 0.3.3a: "sheva from Josh died and it was game over").
struct PlayerSeen {
    int control = -1;   // uPlayer +0x2DA8: 0 a player at this machine, 1 the computer, 2 an online player
    bool dead = false;  // no health, or the death mark
};
inline constexpr int kControlHuman = 0;
inline constexpr int kControlComputer = 1;

inline int StandingHumans(const std::vector<PlayerSeen>& players) {
    return static_cast<int>(std::count_if(players.begin(), players.end(), [](const PlayerSeen& p) { return p.control == kControlHuman && !p.dead; }));
}

// Someone is down and a player at this machine stands.
inline bool FallWithSurvivor(const std::vector<PlayerSeen>& players) {
    const bool down = std::any_of(players.begin(), players.end(), [](const PlayerSeen& p) { return p.dead; });
    return down && StandingHumans(players) > 0;
}

// A computer partner is down and a player at this machine stands.
inline bool ComputerPartnerDown(const std::vector<PlayerSeen>& players) {
    const bool down = std::any_of(players.begin(), players.end(), [](const PlayerSeen& p) { return p.control == kControlComputer && p.dead; });
    return down && StandingHumans(players) > 0;
}

enum class GameOverAnswer {
    Game,          // the game's own check
    CoopFall,      // a co-op fall with a player standing: no game over, the freeze taken back
    PartnerFall,   // a computer partner down in a run: no game over, the freeze taken back
};

// The game-over check's answer. `coopHold`: a co-op run's match holds a fallen player (SetCoopDeathHold); `endWanted`: the
// mod ends the match itself; `runMatch`: a run's match is on.
inline GameOverAnswer AnswerGameOverCheck(bool coopHold, bool endWanted, bool runMatch, bool fallWithSurvivor, bool computerDown) {
    if (coopHold && !endWanted && fallWithSurvivor) return GameOverAnswer::CoopFall;
    if (!coopHold && runMatch && !endWanted && computerDown) return GameOverAnswer::PartnerFall;
    return GameOverAnswer::Game;
}

// ---- When a co-op player is down (M10) ----------------------------------------------------------------------------------
// Dying is not down: the other player can still help them up (the game's revive). Down is kSeatDownAfter at zero health in
// a death action (die_common, an execution's die_*), or kSeatDownLongest at zero whatever it plays.
inline constexpr double kSeatDownAfter = 2.0;
inline constexpr double kSeatDownLongest = 60.0;

inline bool InDeathAction(std::string_view action) { return action.rfind("cPlAction_pl_act_die", 0) == 0; }

inline bool SeatCountsDown(double atZeroFor, std::string_view action) {
    if (atZeroFor < kSeatDownAfter) return false;
    return InDeathAction(action) || atZeroFor >= kSeatDownLongest;
}

// ---- A dying player's camera left in the other half of a split screen ----------------------------------------------------
// (Discord "Adjule (mutated dog) grab that kills breaks co-op" 1582433213698154596, 2026-12-15: "the camera locks onto
// whoever died and takes over the screen. It stays like this until the other person dies.")
// As a player starts dying (health 1) the game shows their camera in the partner's half too, and gives the half its own back
// once the dying player's countdown runs out. That countdown is part of the player's normal update, which the game stops for
// good when its death function runs: a death inside the countdown (a dog's bite kills about a second after it) left both
// halves on the fallen player. A run goes on while the other stands, so nothing of the game's put it back.
struct ViewSwap {            // one of the game's viewports
    std::uintptr_t saved = 0;  // its own camera, kept while another is shown (0: no swap)
    std::uintptr_t shown = 0;  // the camera shown in its place
    std::uintptr_t now = 0;    // the camera the viewport has (not `shown`: a stale record, from a match that ended mid-swap)
};
struct DyingView {           // one of the match's players
    std::uintptr_t camera = 0;
    bool gone = false;  // the game's death function has run on them: their countdown is over
};
// The player (its index) whose camera still stands in another view with nothing left to take it back, or -1.
inline int DyingViewLeft(const std::vector<ViewSwap>& views, const std::vector<DyingView>& players) {
    for (const ViewSwap& view : views) {
        if (view.saved == 0 || view.shown == 0 || view.saved == view.shown || view.now != view.shown) continue;
        for (std::size_t i = 0; i < players.size(); ++i) {
            if (players[i].gone && players[i].camera == view.shown) return static_cast<int>(i);
        }
    }
    return -1;
}

// ---- A split screen's halves on another camera after a fall (Discord "Adjule (mutated dog) grab kills (still) breaks co-op"
// 1585851395037331639, Mr.Worlds, 0.4.0 on SteamOS: "the camera locks onto whoever died and takes over the screen. It stays
// like this until the other person dies.") -------------------------------------------------------------------------------------
// His log (2026-12-24 20:35:12.320 and 20:10:44.329): from the dog's killing bite on, both halves showed one camera that was
// neither player's own ("view 0 another, view 1 another", every second for the 20 s logged), where every other fall kept
// "view 0 P1's, view 1 P2's". DyingViewLeft above only knew a half left on the fallen player's own camera, so it never ran.
// Whatever camera it is, a half of a split screen has one right camera while a player is down and the other fights on: its
// own player's (the fallen player's half watches the body, as after any other fall). So while a player is down, a half that
// has shown the same other camera kHalvesBackAfter seconds (a kill's own shot plays out first; each half and each camera its
// own clock, so a camera the game shows later in the arena gets its time too), with a player standing who is not held in an
// enemy's grab (a grab's camera is the game's to give back), gets its own player's again. A half on a standing player's own
// camera is the game's (the dying view of a partner who can still be saved, a player's camera event) and is left alone.
struct SplitHalf {
    int viewport = -1;              // sCamera's viewport
    std::uintptr_t now = 0;         // the camera the viewport shows
    std::uintptr_t own = 0;         // its player's own camera (uPlayer +0x1040), 0 when the half has no player
    bool standingPlayers = false;   // `now` is a standing player's own camera (a computer partner's too)
};
inline constexpr double kHalvesBackAfter = 2.0;
inline constexpr int kSplitClocks = 4;  // sCamera's viewports that show a player (+0x2F68)
// A player's action an enemy put them in (a grab, a bite, a cut: cEm30PlEvent_NeckBiteHit, cEm10ActNeckHang_PL ...).
inline bool HeldByEnemy(std::string_view action) { return action.size() > 3 && action.substr(0, 3) == "cEm"; }
// The halves (their indexes) that show another camera than their own player's, and not a standing player's.
inline std::vector<int> HalvesOffTheirCamera(const std::vector<SplitHalf>& halves) {
    std::vector<int> off;
    for (std::size_t i = 0; i < halves.size(); ++i) {
        const auto& h = halves[i];
        if (h.own != 0 && h.now != 0 && h.now != h.own && !h.standingPlayers) off.push_back(static_cast<int>(i));
    }
    return off;
}
// A viewport's clock: the other camera it shows and since when; `handed` once that camera was taken away, so the same camera
// put back by the game (an event that never ends) is taken away again at once.
struct HalfClock {
    std::uintptr_t camera = 0;
    double since = -1.0;
    bool handed = false;
};
// The halves (their indexes) that get their own player's camera back now, the clocks moved on. Nobody down: every clock
// stops (a half off its camera then is the game's: a grab, an event).
inline std::vector<int> HalvesDue(const std::vector<SplitHalf>& halves, std::array<HalfClock, kSplitClocks>& clocks, double now,
                                  bool someoneDown, bool someoneStands, bool standingHeld) {
    std::vector<int> due;
    if (!someoneDown) {
        clocks = {};
        return due;
    }
    std::array<bool, kSplitClocks> off{};
    for (const int i : HalvesOffTheirCamera(halves)) {
        const auto& h = halves[static_cast<std::size_t>(i)];
        if (h.viewport < 0 || h.viewport >= kSplitClocks) continue;
        auto& clock = clocks[static_cast<std::size_t>(h.viewport)];
        off[static_cast<std::size_t>(h.viewport)] = true;
        if (clock.camera != h.now) clock = {h.now, now, false};
        else if (clock.since < 0.0) clock.since = now;
        // Taken away before: the same camera again (or still) goes at once.
        if (someoneStands && !standingHeld && (clock.handed || now - clock.since >= kHalvesBackAfter)) {
            clock.handed = true;
            due.push_back(i);
        }
    }
    // A half back on its own camera: its clock waits (the camera it had is remembered, in case the game puts it back).
    for (std::size_t v = 0; v < clocks.size(); ++v) {
        if (!off[v]) clocks[v].since = -1.0;
    }
    return due;
}

// ---- A jump with no way down (2026-11-24, the Drilling Facilities' boat) --------------------------------------------------
// The game's jump down started within one of the map's no_jump_down places is refused (NO WAY DOWN HERE: the player waits
// again where they stood before it); one that holds a player kJumpStuckSeconds puts them at the arena's start (BACK ON YOUR
// FEET).
inline constexpr double kJumpStuckSeconds = 6.0;

inline bool JumpDownAction(std::string_view action) { return action.rfind("cPlAction_pl_act_jump_down", 0) == 0; }

// A jump begun at (x, z) inside a no_jump_down place around (bx, bz) of `radius`.
inline bool JumpRefused(double x, double z, double bx, double bz, double radius) {
    const double dx = x - bx, dz = z - bz;
    return std::sqrt(dx * dx + dz * dz) <= radius;
}

inline bool JumpHeldTooLong(double jumpingFor) { return jumpingFor >= kJumpStuckSeconds; }

// ---- A player the game counts as dying at a stage change (2026-11-28, 2026-12-02) --------------------------------------
// A player at their last point of health is "in death" to the game's end handler (0x00792830 asks 0x00B6B330), which then
// drops the time-up for good: the stage change stood black (the user, 2026-11-28: "Wesker 13 stage still black screen").
// Each human player at 1 goes to 2 first; a living one still marked dying has the marks cleared.
inline constexpr int kLiftedHealth = 2;
inline bool LiftFromLastPointDue(int hp) { return hp > 0 && hp <= 1; }

// ---- The health the mod's own hurt leaves (Discord "Anchor Enemy No Escape", 2026-12-17) ----------------------------------
// The mod's own hurts are written straight into the health, not dealt as hits: a stop's, the Frailty curse's, an online
// stop's, the elites' bursts, clouds, burns and blasts. Exactly 1 written that way, with no bleed-out under way, is the game's "in death" (0x00B6B380: health 1 and the
// timer +0x1BAC at or under 0): the end of the next action that asks starts die_common. The anchor grab's mash left a
// player at 1 and its escape's end (0x00874510) killed them 0.8 s later. So `take` comes off but never past `least`, the
// game's dying line (re5::off::kPlayerDownAtHp); a player already at or under it keeps their own.
inline int HealthAfterOwnHurt(int hp, int take, int least) { return std::max(std::min(hp, least), hp - std::max(0, take)); }

// The flag word without the death mark (unchanged when it has none).
constexpr std::uint32_t WithoutDeathMark(std::uint32_t flags, std::uint32_t mark) { return flags & ~mark; }
// A living player (health above 0) still marked dying in either word.
constexpr bool StillMarkedDying(int hp, std::uint32_t actionFlags, std::uint32_t moreFlags, std::uint32_t mark) {
    return hp > 0 && ((actionFlags & mark) != 0 || (moreFlags & mark) != 0);
}

// ---- The health a stage's end carries (2026-12-01, the user: "I got killed on arrival to the next stage") ----------------
// Dying as the stage ended (the game holds a bleeding-out player at 1; the stage change lifts them to 2): the next arena
// starts with the revive share a fallen co-op player gets (at least 3), not dying again at once. Returns the health to
// write, or -1 to leave the new match's own (more than carried, or nothing carried).
inline int ArrivalHealth(int carried, int hpNow, int hpMax, double reviveShare) {
    int wanted = carried;
    if (hpMax > 0 && wanted > 0 && wanted <= 2) wanted = std::max(3, static_cast<int>(std::lround(hpMax * reviveShare)));
    if (wanted <= 0 || wanted >= hpNow) return -1;
    return wanted;
}

// Whether the carried health was a dying player's (the log's line).
inline bool ArrivedDying(int carried, int hpMax) { return hpMax > 0 && carried > 0 && carried <= 2; }

// ---- A cheat death (Sherry's G-Virus, Second Wind; Discord "Sherry's G-Virus" 1580967471244902601, 2026-12-12) ---------
// The core spent a charge on a hit (`scaled`: its damage after the run's multiplier) that would leave the player at
// `downAt` health or less (the game's dying line, re5::off::kPlayerDownAtHp): the player gets up with `leave` (capped at the
// maximum). Above it the hit is cut to leave them there; at or under it the hit takes nothing and the health is lifted to
// it (the game's own AddHp, which also ends dying). Before this the hit was only cut, so at the low health a killing blow
// finds the player stayed there. A hit that does not reach the line here (the core judged it before a build's explosion
// cut) is taken as it is.
struct CheatDeathStep {
    int damage = 0;  // to take (SubHp)
    int liftTo = 0;  // then the health to lift to (0: none)
    bool operator==(const CheatDeathStep&) const = default;
};
inline CheatDeathStep CheatDeathOutcome(int hp, int hpMax, int scaled, int leave, int downAt) {
    if (hp - scaled > downAt) return {scaled, 0};
    const int share = std::min(leave, hpMax);
    if (hp > share) return {hp - share, 0};
    return {0, share > hp ? share : 0};
}

// ---- An online campaign area's start (Discord "The Sewers Coop Glitch" 1584566990960464023, MrPatriot, 0.3.9j) -----------
// "You go through the floor constantly even when it respawns you, you just fall through the floor again. We had to use the
// 'move me' option to fix it." A campaign area puts both players at the game's own spot as it loads; on The Sewers that spot
// is 2.5 m from the map's start at its level, over no floor: the player drops 12 to 22 m under the level within two seconds
// (every solo log: "arena start: player 12.0 m from the start (11.7 m below)"). Solo looks twice, as the match starts and as
// the arena starts, and the second look moved the player. Online looked only as the match started, while both still stood at
// that spot: "near the start" and done, then both fell (the host's MOVE ME "from 0 -1490 0", the guest's "from 28 -1260 10").
// Online now looks twice as well: as the match starts, and again as the arena's fight begins (its phase turns to the fight's
// after being anything else in this match: a phase left over from the last arena is not a beginning). Each PC moves its own
// player (mod.cpp MoveOnlineToCampaignStart); the partner's copy follows over the network as for MOVE ME.
inline constexpr int kOnlineFightPhase = 1;  // the online arena's display phase while its fight is on (mod.cpp onlineWave)

// Where a player counts as at a map's start (mod.cpp MoveUnitToStart; `dx dy dz` their position less the start's).
inline constexpr float kStartTolerance = 1000.0f;       // engine units (10 m) from the map's start
inline constexpr float kStartLevel = 40.0f;             // or another level there (s204: the boat under the ledge)
inline constexpr float kEditedStartTolerance = 150.0f;  // a start set in the map editor: where it was set
inline bool StandsAtStart(float dx, float dy, float dz, float tolerance) {
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance && std::fabs(dy) <= kStartLevel;
}

// ---- A player falling from the world's origin as the match starts (Discord "wesker midnight boss" 1586829670693871717,
// God-Wesker, 0.4.0c: "Upon arriving in Arena 13 to face Wesker, the screen remained black; using save and load fixed the
// issue") ---------------------------------------------------------------------------------------------------------------------
// The Hangar (s506) either has the player at the map's start as the match begins (31 of the 51 starts in the logs) or leaves
// them at the world's origin, where they fall: "the player is not placed yet (0 0 0)", then, once they were half a metre
// down, "player 10.6 m from the start (6.5 m above); moved there (4 copies)" (the start less (0, -50, 0); 4 of the 7 copies a
// standing player has, the rest still the fall's). All 20 such starts were moved that way, while the game's own start was
// still under way; the black arenas (the user's 0.4.0c log 21:24:40, the November test's pictures
// build/runs/20261108-012025-bossarena-uEm81-s506: the HUD drawn and nothing else, the player alive) all began so, and each
// one's reload started at the map's start and played. No other map is moved from there: The Sewers' players stand at the
// origin within 10 m of its start and are moved by the look as the arena begins once they have fallen; Last Platform's slide
// off the origin onto a floor; 702 and 703 are put at an entrance before they fall. So the look as the match starts leaves a
// player fallen from the origin to the look as the arena begins (two seconds on, the start over: they have landed, and are
// moved only if not near the start). One still inside engine.cpp's "not placed" box is waited for as before.
inline constexpr float kOriginColumn = 50.0f;  // engine units (half a metre) from the origin: engine.cpp PositionCopies' box
inline bool FallenFromOrigin(float x, float y, float z) {
    return std::fabs(x) < kOriginColumn && std::fabs(z) < kOriginColumn && y <= -kOriginColumn;
}

enum class StartLook {
    AtStart,      // near the start already: nothing to do
    LeftToArena,  // fallen from the origin as the match starts: the look as the arena begins decides
    Move,         // to the start (engine::WarpUnit; it still refuses a unit inside the origin's box: tried again)
};
// A look at a player standing at `pos` for a start at `start` (mod.cpp MoveUnitToStart); `matchStarting`: the look as the
// match starts (else the one as the arena begins); `leftAlready`: that look left this player in this match already (split
// screen repeats it while player 2 is not placed: one who drifted out of the origin's column as they fell stays left).
inline StartLook LookAtStart(const float (&pos)[3], const float (&start)[3], float tolerance, bool matchStarting,
                             bool leftAlready = false) {
    if (StandsAtStart(pos[0] - start[0], pos[1] - start[1], pos[2] - start[2], tolerance)) return StartLook::AtStart;
    if (matchStarting && (leftAlready || FallenFromOrigin(pos[0], pos[1], pos[2]))) return StartLook::LeftToArena;
    return StartLook::Move;
}

enum class OnlineStartCheck { None, MatchStart, ArenaStart };

struct OnlineStartChecks {
    int generation = -1;     // the match these are for
    bool matchDone = false;  // the look as the match started is made (or found nothing to do)
    bool waited = false;     // this match had a phase other than the fight's: the arena had not begun yet
    bool arenaDone = false;  // the look as the fight began is made
};

// The look due at this tick of match `generation` with the arena's display phase `phase` (None: none). It stays due until
// OnlineStartCheckDone (a player the game has not placed yet is looked at again on the next tick).
inline OnlineStartCheck OnlineStartCheckDue(OnlineStartChecks& c, int generation, int phase) {
    if (c.generation != generation) c = {generation};
    if (phase != kOnlineFightPhase) c.waited = true;
    if (!c.matchDone) return OnlineStartCheck::MatchStart;
    if (!c.arenaDone && c.waited && phase == kOnlineFightPhase) return OnlineStartCheck::ArenaStart;
    return OnlineStartCheck::None;
}

inline void OnlineStartCheckDone(OnlineStartChecks& c, OnlineStartCheck which) {
    if (which == OnlineStartCheck::MatchStart) c.matchDone = true;
    if (which == OnlineStartCheck::ArenaStart) c.arenaDone = true;
}

}  // namespace rmre5
