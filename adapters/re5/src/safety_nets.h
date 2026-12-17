#pragma once

#include <string>
#include <string_view>

// The safety nets that catch a stuck run, as decisions the tests run (the user's Smaller Improvements workshop, 2026-12-09,
// "Decided without asking": "The four safety nets (stage change, run end, a match left mid-arena, ORGANIZE's close) move into
// code the tests can run"). mod.cpp reads the game and acts; these say when, from the time and what it saw. Game-free: no
// engine reads, no globals (tests/test_safety_nets.cpp).
//
// Every rescue says why it fired: one log line `rescue: <net>: <why>` (RescueLine) and a `rescue` event in the run's JSONL
// history (rm::RunController::RecordRescue), so a tester's log tells a rescue from a pause quit.
namespace rmre5::safetynets {

// ---- The rescues' names ------------------------------------------------------------------------------------------------

enum class Net {
    StageChange,    // the next stage never comes (WatchStageChange)
    RunOver,        // the run's end never comes (WatchRunOverMatch)
    Organize,       // the game's Organize/Buy screen stops answering (PollItemBoxNow)
    LastEnemy,      // the last enemies nobody can find: pulled, then finished (RescueStuckEnemies)
    StuckEnemy,     // an enemy standing stuck far away: moved out of sight (RescueStuckEnemies)
    ZeroHealth,     // an enemy or a boss at 0 health still standing: its death or fall played (DriveZeroHealth, DriveBossFall)
    BossHold,       // a boss's hold or scripted kill: the player let go, the kill an ordinary hit (ReleaseBossHolds, TameBossKills)
    JumpDown,       // a jump with no way down (DriveJumpDown)
    SpawnGiveUp,    // spawns that keep failing: the director gives up, the missing enemies counted as killed (DriveDirector)
    MissingSpawn,   // a spawn that never showed in the enemy list: counted dead (DetectEnemyDeaths)
    OnlineStopped,  // an online arena stopped (the partner gone, an exchange failed): the run saved or banked
    FellOut,        // an enemy fallen out of the map: moved back, finished if it falls again (RescueStuckEnemies)
};

constexpr std::string_view NetName(Net net) {
    switch (net) {
        case Net::StageChange: return "stage_change";
        case Net::RunOver: return "run_over";
        case Net::Organize: return "organize";
        case Net::LastEnemy: return "last_enemy";
        case Net::StuckEnemy: return "stuck_enemy";
        case Net::ZeroHealth: return "zero_health";
        case Net::BossHold: return "boss_hold";
        case Net::JumpDown: return "jump_down";
        case Net::SpawnGiveUp: return "spawn_give_up";
        case Net::MissingSpawn: return "missing_spawn";
        case Net::OnlineStopped: return "online_stopped";
        case Net::FellOut: return "fell_out";
    }
    return "unknown";
}

constexpr Net kNets[] = {Net::StageChange, Net::RunOver,  Net::Organize,    Net::LastEnemy,    Net::StuckEnemy,    Net::ZeroHealth,
                         Net::BossHold,    Net::JumpDown, Net::SpawnGiveUp, Net::MissingSpawn, Net::OnlineStopped,
                         Net::FellOut};

/// The log line of one rescue: `rescue: <net>: <why>`.
inline std::string RescueLine(Net net, std::string_view why) {
    std::string line = "rescue: ";
    line += NetName(net);
    line += ": ";
    line += why.empty() ? std::string_view("no reason given") : why;
    return line;
}

// ---- Asking the game again ---------------------------------------------------------------------------------------------

/// A match end the game has not taken is asked again from kAskFirstSeconds on, every kAskEverySeconds, kAsks times.
inline constexpr double kAskFirstSeconds = 6.0;
inline constexpr double kAskEverySeconds = 5.0;
inline constexpr int kAsks = 3;

/// The ask number `asked` (0-based) is due once `waited` reaches its time.
constexpr bool AskDue(int asked, double waited) {
    return asked < kAsks && waited >= kAskFirstSeconds + kAskEverySeconds * asked;
}

/// The time-up was sent (the countdown's state 1) and the game dropped it (its Mercenaries phase never became 2 or 3: the end
/// handler refused it for a player "in death"): it is sent again. Otherwise the match's end is asked again.
constexpr bool ResendTimeUp(bool timerRecent, int timerState, int mercPhase) {
    return timerRecent && timerState == 1 && mercPhase != 2 && mercPhase != 3;
}

// ---- 1. The stage change: the next stage never comes ---------------------------------------------------------------------

/// Still the old match this long after the stage change asked its end: the run is suspended at its resume point (the next
/// arena) and the match leaves for the menus (a tester, 2026-12-02: the Marathon's stage 12 after Uroboros Wesker).
inline constexpr double kStageChangeLeaveSeconds = 30.0;

/// One stage change's watch: started over for each transition (its generation).
struct StageChangeWatch {
    int generation = -1;  // the transition watched (the match its end was asked in)
    int asked = 0;        // the end asked again (the countdown still running, state 0)
    int resent = 0;       // the time-up sent again (state 1, dropped)
    bool left = false;    // the run suspended and the match left
};

struct StageChangeSeen {
    int generation = 0;      // the transition's
    double waited = 0.0;     // seconds since its end was asked
    bool sameMatch = false;  // still that match: no new one detected
    bool fromMatch = true;   // a stage change from a match; false: CONTINUE RUN's wait at the menus (a co-op lobby can take minutes)
    bool timerRecent = false;
    int timerState = -1;     // the Mercenaries countdown's: 0 running, 1 time-up sent
    int mercPhase = -1;      // game work's Mercenaries phase: 2 and 3 once the time-up was taken
};

struct StageChangeStep {
    bool askAgain = false;   // the dead boss's flags cleared, the players lifted, the match's end asked again
    bool sendAgain = false;  // the players lifted, the time-up sent again
    bool leave = false;      // the screen back from black, the run suspended at its resume point, the match left
};

/// Each tick while a stage change is pending. A new transition starts the watch over (a second stuck stage change in the
/// same session is caught as the first: before 2026-12-09 the leave stayed spent until a new match came during a change).
inline StageChangeStep StepStageChange(StageChangeWatch& w, const StageChangeSeen& s) {
    if (w.generation != s.generation) w = StageChangeWatch{s.generation};
    StageChangeStep out;
    if (!s.sameMatch) return out;
    if (s.timerRecent && s.timerState == 0 && AskDue(w.asked, s.waited)) {
        ++w.asked;
        out.askAgain = true;
    }
    if (ResendTimeUp(s.timerRecent, s.timerState, s.mercPhase) && AskDue(w.resent, s.waited)) {
        ++w.resent;
        out.sendAgain = true;
    }
    if (!w.left && s.fromMatch && s.waited >= kStageChangeLeaveSeconds) {
        w.left = true;
        out.leave = true;
    }
    return out;
}

// ---- 2. The run's end never comes ---------------------------------------------------------------------------------------

/// Still the same match this long after the run's end asked it to end: it leaves for the menus (the run is banked already;
/// the user, 2026-12-02: "I didn't get the run complete until I died").
inline constexpr double kRunOverLeaveSeconds = 25.0;

struct RunOverWatch {
    bool active = false;
    int generation = -1;  // the match the run ended in
    double at = 0.0;      // when its end was asked
    int asked = 0;
    bool left = false;
};

/// Starts the watch as the run's end asks its match to end.
inline RunOverWatch WatchRunOver(int matchGeneration, double now) { return RunOverWatch{true, matchGeneration, now, 0, false}; }

struct RunOverStep {
    bool ended = false;      // the match ended (or another came): the watch is over
    bool lateEnd = false;    // ... after it had to be asked again (worth a log line)
    bool askAgain = false;   // the boss's flags cleared, the players lifted, the end asked (or the time-up sent) again
    bool leave = false;      // the match leaves for the menus
    double waited = 0.0;
};

/// What the run's end sees of its match each tick. The mod's own "in a match" goes false the moment the countdown is 0 (the
/// run's end forces it there), so the match counts as running while the game's Mercenaries match object still updates (a
/// tester, 2026-12-09: Uroboros Wesker beaten, FINISH, then "it just shows the rock" until Alt+F4; the game had dropped the
/// time-up for a player its end handler counted "in death", and the watch had ended at once on the countdown's 0).
struct RunOverSeen {
    bool inMatch = false;     // the mod's own (a running countdown with a local player)
    int generation = 0;       // the match generation now
    bool timerRecent = false; // the game's Mercenaries match object updated within the last 500 ms
    int timerState = -1;      // its countdown's state: 0 running, 1 time-up sent
    int mercPhase = -1;       // game work's Mercenaries phase: 2 and 3 once the game took the time-up
};

/// The game took the time-up (its own end is on its way): nothing to ask.
constexpr bool TimeUpTaken(bool timerRecent, int timerState, int mercPhase) {
    return timerRecent && timerState == 1 && (mercPhase == 2 || mercPhase == 3);
}

inline RunOverStep StepRunOver(RunOverWatch& w, const RunOverSeen& s, double now) {
    RunOverStep out;
    if (!w.active) return out;
    out.waited = now - w.at;
    if (s.generation != w.generation || (!s.inMatch && !s.timerRecent)) {
        out.ended = true;
        out.lateEnd = w.asked > 0 || w.left;
        w = {};
        return out;
    }
    if (!TimeUpTaken(s.timerRecent, s.timerState, s.mercPhase) && AskDue(w.asked, out.waited)) {
        ++w.asked;
        out.askAgain = true;
    }
    if (!w.left && out.waited >= kRunOverLeaveSeconds) {
        w.left = true;
        out.leave = true;
    }
    return out;
}

// ---- 3. A match left mid-arena (or between arenas) ----------------------------------------------------------------------

/// An arena's match gone this long (the pause menu's quit), or started over (its retry): the run is suspended at its resume
/// point (the user's playtest 2026-11-05: an arena played on three stages).
inline constexpr double kArenaMatchGoneSeconds = 1.0;
/// Before the first arena and between arenas (S3): a little longer (only a quit ends it there, never the mod).
inline constexpr double kBetweenMatchGoneSeconds = 3.0;

/// The director places enemies only in a match that is still on and that the mod has not asked to leave
/// (`leaveRequestedGeneration`: the match the application's leave request went to; SAVE AND LEAVE, a stuck stage change, a run's
/// end the game did not take). The run stays in its arena for a moment after the match is gone (the suspend above comes
/// kArenaMatchGoneSeconds later); an enemy made while the stage is torn down died in its first move (Discord "inflate error
/// style run" 1583125406830305380, 0.3.9b: 0xC0000005 at 0x00729990 reading 0x2C, a uEm10 and a uEm14 placed 60 ms after
/// the match ended, twice). A leave the game has not taken in kLeaveTakesSeconds (`sinceLeaveRequest`) was ignored: the arena
/// goes on as before the request (SAVE AND LEAVE's match was gone in 0.6 s there).
inline constexpr double kLeaveTakesSeconds = 5.0;
constexpr bool DirectorPlaces(bool inMatch, int matchGeneration, int leaveRequestedGeneration, double sinceLeaveRequest) {
    return inMatch && (matchGeneration != leaveRequestedGeneration || sinceLeaveRequest > kLeaveTakesSeconds);
}

/// The reasons a suspended run carries (RunSuspended "reason"). The mod's own leave says what asked for it.
inline constexpr std::string_view kMatchLeft = "match_left";
inline constexpr std::string_view kMatchRestarted = "match_restarted";
inline constexpr std::string_view kStageChangeStuck = "stage_change_stuck";
inline constexpr std::string_view kSaveAndLeave = "run_card_save_and_leave";

struct ArenaMatchWatch {
    int generation = -1;       // the match watched (-1: none)
    double goneSince = -1.0;   // since when no match is in
    std::string asked;         // the mod asked this match to leave, and why (a SuspendRun reason)
    int askedGeneration = -1;  // the match it asked to leave

    /// Watches `matchGeneration` from now (an arena began, a resumed run's screens came back).
    void Watch(int matchGeneration) {
        generation = matchGeneration;
        goneSince = -1.0;
    }
    /// The mod itself asks this match to leave (SAVE AND LEAVE, a stuck stage change): its reason, not a quit's.
    void Ask(int matchGeneration, std::string_view reason) {
        asked = std::string(reason);
        askedGeneration = matchGeneration;
    }
};

struct ArenaMatchSeen {
    bool watched = false;            // a phase whose match is watched (an arena, before the first, between arenas)
    bool fighting = false;           // an arena under way
    bool modEnded = false;           // the mod ended the match itself after a clear (end_match_on_clear)
    bool inMatch = false;
    int matchGeneration = 0;
    bool transitionPending = false;  // a stage change or CONTINUE RUN on its way to the next match
    bool itemBoxOpen = false;        // the game's Organize/Buy screen holds the run in the save data: put back first
};

enum class ArenaMatchStep { Watching, Restarted, Left };

struct ArenaMatchOutcome {
    ArenaMatchStep step = ArenaMatchStep::Watching;
    std::string reason;    // for SuspendRun: the mod's own leave's, else match_left / match_restarted
    bool byMod = false;    // the mod asked for this leave (not the pause menu's quit)
};

inline ArenaMatchOutcome StepArenaMatch(ArenaMatchWatch& w, const ArenaMatchSeen& s, double now) {
    ArenaMatchOutcome out;
    if (!s.watched || s.modEnded) w.generation = -1;  // set again as an arena begins, or below
    // Before the first arena and between arenas: watched from the match the run is in (a resumed run's once it is in).
    if (w.generation < 0 && !s.fighting && !s.modEnded && s.watched && s.inMatch && !s.transitionPending) w.Watch(s.matchGeneration);
    if (w.generation < 0) {
        w.goneSince = -1.0;
        return out;
    }
    if (!s.inMatch) {
        if (w.goneSince < 0.0) w.goneSince = now;
    } else {
        w.goneSince = -1.0;
    }
    const bool restarted = s.inMatch && s.matchGeneration != w.generation;
    const bool left = w.goneSince >= 0.0 && now - w.goneSince > (s.fighting ? kArenaMatchGoneSeconds : kBetweenMatchGoneSeconds);
    if (!restarted && !left) return out;
    if (left && s.itemBoxOpen) return out;  // PollItemBoxNow puts the save data back this tick; then it is suspended
    out.step = restarted ? ArenaMatchStep::Restarted : ArenaMatchStep::Left;
    out.byMod = left && !w.asked.empty() && w.askedGeneration == w.generation;
    out.reason = out.byMod ? w.asked : std::string(restarted ? kMatchRestarted : kMatchLeft);
    w.generation = -1;
    w.asked.clear();
    w.askedGeneration = -1;
    return out;
}

// ---- 4. ORGANIZE stops answering ----------------------------------------------------------------------------------------

/// The game's Organize/Buy screen open this long with no answer (its done byte never set) goes, the save data put back
/// (the user, 2026-11-11: never stuck in it).
inline constexpr double kOrganizeAnswerSeconds = 90.0;

constexpr bool OrganizeGivesUp(bool openedByShop, double openFor, bool screenDone) {
    return openedByShop && !screenDone && openFor > kOrganizeAnswerSeconds;
}

// ---- Online partner gone: ONLINE ARENA STOPPED (M11b A6, 2026-11-29) -----------------------------------------------------

/// A stopped online arena (the partner gone, a failed exchange) banked already but left the player in RE5's own Mercenaries
/// with its enemies spawning (the PC, 2026-11-29 10:55). Now its card says the run is saved or banked, and this long after
/// the stop the native match ends and ONLINE CO-OP opens.
inline constexpr double kOnlineStopReturnSeconds = 6.0;

/// The return is queued: the mod owned the stopped match, it still runs, no team wipe (that keeps the native defeat) and no
/// return already queued or under way.
constexpr bool OnlineStopReturns(bool owned, bool inMatch, bool returnQueued, bool confirmedWipe, bool returning) {
    return owned && inMatch && !returnQueued && !confirmedWipe && !returning;
}

struct OnlineStopReturn {
    double at = 0.0;      // when the match end is asked
    int generation = -1;  // the stopped arena's match
    bool host = false;
    bool ending = false;  // asked already
};

enum class OnlineReturnStep { Wait, Cancel, End };

/// Each tick while a return is queued: Cancel when its match is gone (or another came), End once its time comes (once).
inline OnlineReturnStep StepOnlineStopReturn(OnlineStopReturn& r, int matchGeneration, bool inMatch, double now) {
    if (r.generation != matchGeneration || !inMatch) return OnlineReturnStep::Cancel;
    if (r.ending || now < r.at) return OnlineReturnStep::Wait;
    r.ending = true;
    return OnlineReturnStep::End;
}

// ---- Spawns that keep failing -------------------------------------------------------------------------------------------

/// A spawn that fails is dropped and the director tries again; only kLimit failures within kWindowSeconds are a real fault:
/// online the stage ends (M11b A1, 2026-11-28), offline the director gives up and the enemies it could not make count as
/// killed, so the arena ends once those standing fall (the user's pick, 2026-12-09). One per arena.
class SpawnSetbacks {
public:
    static constexpr int kLimit = 6;
    static constexpr double kWindowSeconds = 30.0, kRetrySeconds = 1.0;
    // Records one failure at `now`; true when the director must give up (the stage end, online).
    bool Fail(double now) {
        if (windowStart_ < 0.0 || now - windowStart_ > kWindowSeconds) {
            windowStart_ = now;
            count_ = 0;
        }
        return ++count_ >= kLimit;
    }
    [[nodiscard]] int count() const { return count_; }

private:
    double windowStart_ = -1.0;
    int count_ = 0;
};

}  // namespace rmre5::safetynets
