#pragma once

// The pose at the stage clear (roadmap a-pose-at-the-stage-clear; the user's Next Improvements answer m-victory, 2026-12-10,
// "do": "Your character plays their taunt (the game's own R3 + L3 motion) as the stage clear tally starts").
//
// The stage's end panel covers the arena (and offline pauses it), so a taunt under it would be neither seen nor played: the
// taunt plays in the live world as the arena ends, and the panel waits for the last local taunt to finish. For that beat each
// local player's buttons and moves are held (an aiming player lowers the gun, a running one stops, the game's own way; the
// camera stays theirs) and their hits taken away (a style stage's TIME UP leaves enemies standing; one coming within kEnemyNear
// ends the beat at once). Once a player stands (wait, relax) the taunt starts by id, the way the game's co-op sync replays the
// partner's: online, the other PC sees it as their own taunt. A player not standing within kSettleSeconds (dying, grabbed, in a
// move of the mod's) poses not; the beat is kMaxSeconds at most.
#include <array>
#include <string_view>

namespace rmre5::clearpose {

constexpr const char* kTauntClass = "cPlAction_pl_act_provoke";
constexpr double kSettleSeconds = 2.0;  // to lower a gun, end a reload, stop running
constexpr double kTakeSeconds = 0.5;    // a start is a request the next action step takes: the taunt shows by then
constexpr double kMaxSeconds = 5.0;     // the whole beat, whatever the players do
constexpr int kMaxPlayers = 4;
constexpr float kEnemyNear = 300.0f;    // game units (cm): a live enemy this near a player ends the beat (the world stops)

// Standing: the actions the taunt starts from (the moves held, a walking or running player stops into wait first).
inline bool Calm(std::string_view action) { return action == "cPlAction_pl_act_wait" || action == "cPlAction_pl_act_relax"; }

enum class Stage { Settling, Posing, Done };
// How a player's pose ended (the log's words: EndName).
enum class End { None, Posed, NotCalm, Skipped, Refused, NotTaken, Gone, TimedOut, EnemyNear };

inline const char* EndName(End e) {
    switch (e) {
        case End::None: return "still on";
        case End::Posed: return "taunted";
        case End::NotCalm: return "never standing still (no taunt)";
        case End::Skipped: return "could not pose (down, or in a form)";
        case End::Refused: return "the taunt was refused";
        case End::NotTaken: return "the taunt never showed";
        case End::Gone: return "the player is gone";
        case End::TimedOut: return "the beat's time ran out";
        case End::EnemyNear: return "an enemy came near";
    }
    return "?";
}

struct Player {
    Stage stage = Stage::Done;
    End end = End::None;
    double startedAt = 0.0;  // seconds after the clear its taunt was asked for
    bool seen = false;       // the taunt seen as its action
    // The action its pose shows as: the taunt, or the hold a pose bought for Credits plays its borrowed motion in (rm/crates.h;
    // the caller ends that hold when the motion is over).
    std::string_view as = kTauntClass;
};

// One player's tick, `since` seconds after the clear: its action now and whether it may pose (alive, its own body). True: start
// its taunt now, then tell Started.
inline bool Step(Player& p, double since, std::string_view action, bool mayPose) {
    switch (p.stage) {
        case Stage::Settling:
            if (!mayPose) {
                p.stage = Stage::Done;
                p.end = End::Skipped;
                return false;
            }
            if (Calm(action)) return true;
            if (since >= kSettleSeconds) {
                p.stage = Stage::Done;
                p.end = End::NotCalm;
            }
            return false;
        case Stage::Posing:
            if (action == p.as) {
                p.seen = true;
                return false;
            }
            // The taunt over (the game back to wait, or a stick push ended it), or never shown.
            if (p.seen || since - p.startedAt >= kTakeSeconds) {
                p.stage = Stage::Done;
                p.end = p.seen ? End::Posed : End::NotTaken;
            }
            return false;
        case Stage::Done: return false;
    }
    return false;
}

inline void Started(Player& p, bool ok, double since) {
    if (ok) {
        p.stage = Stage::Posing;
        p.startedAt = since;
    } else {
        p.stage = Stage::Done;
        p.end = End::Refused;
    }
}

inline void Gone(Player& p) {
    if (p.stage == Stage::Done) return;
    p.stage = Stage::Done;
    p.end = End::Gone;
}

// The beat: from the clear until every player has posed (or could not), kMaxSeconds at most.
struct Beat {
    bool on = false;
    double at = 0.0;  // the clear
    int count = 0;
    std::array<Player, kMaxPlayers> players{};

    void Begin(double now, int players_) {
        on = true;
        at = now;
        count = players_ < 0 ? 0 : players_ > kMaxPlayers ? kMaxPlayers : players_;
        players = {};
        for (int i = 0; i < count; ++i) players[static_cast<std::size_t>(i)].stage = Stage::Settling;
    }
    [[nodiscard]] double Since(double now) const { return now - at; }
    // Let split-screen players settle together before starting their taunts.
    [[nodiscard]] bool WaitForFeet(double now) const {
        return count > 1 && Since(now) < kSettleSeconds && players[0].stage == Stage::Settling;
    }
    [[nodiscard]] bool Holds(double now) const {
        if (!on) return false;
        if (Since(now) >= kMaxSeconds) return false;
        for (int i = 0; i < count; ++i) {
            if (players[static_cast<std::size_t>(i)].stage != Stage::Done) return true;
        }
        return false;
    }
    // Ends it: a player still on is marked `why` (TimedOut when the time ran out; one whose taunt showed: Posed).
    void Finish(End why = End::TimedOut) {
        for (int i = 0; i < count; ++i) {
            Player& p = players[static_cast<std::size_t>(i)];
            if (p.stage != Stage::Done) {
                p.stage = Stage::Done;
                p.end = p.seen ? End::Posed : why;
            }
        }
        on = false;
    }
};

}  // namespace rmre5::clearpose
