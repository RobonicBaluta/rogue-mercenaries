#pragma once

// The Rogue lobby's countdown on the whole screen (the Countdown workshop, answered 2026-12-25,
// https://claude.ai/artifact/AXHePD2PUVzvmPKxF3y6sK; desk countdown, the user: "lobby countdown to start the game is too
// small and far away to be undestood"). The user's picks: "C · The whole screen" (the lobby darkens and a huge number fills
// the middle, STARTING IN over it, both players' names under it), "A · Each number pops, the bar runs down", "A · The menus'
// own tick" (RE5's cursor tick on 5, 4, 3, 2, 1 and its confirm sound at GO, on both PCs), "5 seconds, as now", and the quick
// picks "the count says how to stop it" (Y UNREADY TO STOP) and "say who stopped it" (COUNT STOPPED, GRINDIN UNREADIED, two
// seconds on both PCs). Decided on the page: GO, then STARTING THE ARENA in the same place (or the start's wait in its words);
// the guest's count follows the host's lobby value and keeps its own clock between its changes, so it never skips a number;
// nothing new goes between the PCs.
//
// The decisions only, with no game call, so the tests run them: mod.cpp's lobby driver feeds a Watch each frame, plays the
// sound a Step asks for and draws what View says (nativemenu::LobbyCount, intermission_panel.cpp DrawLobbyCount).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

namespace rmre5::lobbycount {

inline constexpr double kGoSeconds = 1.1;        // GO shows this long, then STARTING THE ARENA
inline constexpr double kStartingGiveUp = 10.0;  // the host's screen steps aside this long after GO when no start came
inline constexpr double kGuestGiveUp = 4.0;      // the guest's (it can't tell a slow start from a READY the host took back late)
inline constexpr double kStoppedSeconds = 2.0;   // COUNT STOPPED shows this long
inline constexpr double kGapSeconds = 0.5;       // a longer gap between steps: the lobby was not driven (no "stopped" then)
// The guest. The host's value changes on the second and goes out with its lobby data every half second (mod.cpp
// DriveOnlineWear), reaching the guest some time later: the guest sets its clock as if the value were kGuestLead old, so its
// numbers run about level with the host's rather than behind them. The host's 0 that comes within kLastSecondSlack of the
// guest's own end is that end (a READY taken back that late looks the same: the guest shows GO, then steps aside).
inline constexpr double kGuestLead = 0.3;
inline constexpr double kLastSecondSlack = 0.5;

enum class Phase : std::uint8_t { None, Counting, Go, Starting, Stopped };
enum class Who : std::uint8_t { None, You, Partner };
enum class Sound : std::uint8_t { None, Tick, Go };

// One frame of the lobby, as the driver reads it.
struct Facts {
    double now = 0.0;
    bool host = false;
    double hostSince = -1.0;  // the host's own count: both READY since (mod.cpp g_lobbyCountdownSince; < 0 none)
    int published = 0;        // the guest's: the host's lobby value (online_sessions::HostLobbyCountdown: 5..1, 0 not counting)
    bool ready = false;       // this player's READY
    int partner = -2;         // the host's partner: 2 READY, 0..1 choosing, -1 gone (-2: not known, the guest)
    double seconds = 5.0;     // the count's length (lobbyrun::kCountdownSeconds)
};

struct Watch {
    Phase phase = Phase::None;
    double phaseAt = 0.0;
    bool timing = false;      // `since` holds a count's start
    double since = -1.0;      // this PC's count began (the host's own; the guest's from the host's value: any number)
    int shown = 0;            // the number shown now (Counting)
    double shownAt = 0.0;     // when it appeared (its pop)
    int published = 0;        // the guest: the host's value last seen
    Who who = Who::None;      // Stopped: who took READY back
    bool partnerLeft = false; // Stopped: the partner left the lobby (not READY taken back)
    double lastStep = -1.0;
};

// What one step changed, for the driver: the sound to play and whether the phase is new (to log it).
struct Step {
    Sound sound = Sound::None;
    bool phaseChanged = false;
};

// The number a count shows `elapsed` seconds in (seconds..1), 0 once over.
inline int Left(double seconds, double elapsed) {
    const double left = seconds - elapsed;
    if (left <= 0.0) return 0;
    return std::clamp(static_cast<int>(std::ceil(left - 1e-9)), 1, static_cast<int>(std::ceil(seconds)));
}

namespace detail {
inline void Enter(Watch& w, Phase p, double now, Step& out) {
    if (w.phase == p) return;
    w.phase = p;
    w.phaseAt = now;
    out.phaseChanged = true;
    if (p == Phase::Go) out.sound = Sound::Go;
    if (p != Phase::Counting) w.shown = 0;
    if (p != Phase::Stopped) {
        w.who = Who::None;
        w.partnerLeft = false;
    }
}
inline void Stop(Watch& w, Who who, bool left, double now, Step& out) {
    w.timing = false;
    w.since = -1.0;
    if (who == Who::None) {
        Enter(w, Phase::None, now, out);
        return;
    }
    Enter(w, Phase::Stopped, now, out);
    w.who = who;
    w.partnerLeft = left;
}
// Counting, Go, Starting or None from this PC's count clock; the number's tick when it changes.
inline void Run(Watch& w, double now, double seconds, double giveUp, Step& out) {
    const double elapsed = now - w.since;
    if (elapsed < seconds) {
        const int n = Left(seconds, elapsed);
        Enter(w, Phase::Counting, now, out);
        if (n != w.shown) {
            w.shown = n;
            w.shownAt = now;
            out.sound = Sound::Tick;
        }
    } else if (elapsed < seconds + kGoSeconds) {
        Enter(w, Phase::Go, w.since + seconds, out);
    } else if (elapsed < seconds + kGoSeconds + giveUp) {
        Enter(w, Phase::Starting, now, out);
    } else {
        Enter(w, Phase::None, now, out);
    }
}
}  // namespace detail

// Forget everything (a new lobby).
inline void Reset(Watch& w) { w = Watch{}; }

// One frame. The host follows its own count; the guest the host's lobby value, keeping its own clock between the value's
// changes (a change that finds this clock behind re-sets it), so the numbers run smoothly whatever the value's delay.
inline Step Advance(Watch& w, const Facts& f) {
    Step out;
    const double now = f.now;
    const bool driven = w.lastStep >= 0.0 && now - w.lastStep <= kGapSeconds;
    w.lastStep = now;
    if (w.phase == Phase::Stopped && now - w.phaseAt >= kStoppedSeconds) detail::Enter(w, Phase::None, now, out);
    if (f.host) {
        if (f.hostSince >= 0.0) {
            if (!w.timing || w.since != f.hostSince) {
                w.timing = true;
                w.since = f.hostSince;
                w.shown = 0;
                if (w.phase != Phase::Counting) detail::Enter(w, Phase::None, now, out);
            }
            if (w.phase != Phase::None || now - w.since < f.seconds + kGoSeconds + kStartingGiveUp)
                detail::Run(w, now, f.seconds, kStartingGiveUp, out);
        } else if (w.timing) {
            // The count (or the start after it) went away: who took READY back. Quietly when the lobby was not driven
            // meanwhile, or when it was neither player (the host removing its partner).
            const bool live = driven && (w.phase == Phase::Counting || w.phase == Phase::Go || w.phase == Phase::Starting);
            const Who who = !live ? Who::None : !f.ready ? Who::You : f.partner != 2 ? Who::Partner : Who::None;
            detail::Stop(w, who, who == Who::Partner && f.partner < 0, now, out);
        }
        return out;
    }
    // The guest.
    const bool running = w.phase == Phase::Counting || w.phase == Phase::Go || w.phase == Phase::Starting;
    if (running && !f.ready) {
        detail::Stop(w, driven ? Who::You : Who::None, false, now, out);
        w.published = f.published;
        return out;
    }
    if (f.published != w.published) {
        const int was = w.published;
        w.published = f.published;
        if (f.published > 0 && f.ready) {
            const double synced = now - (f.seconds - f.published) - kGuestLead;
            // A first number (5) is always a new count: one READY taken back and given again between two of the host's
            // updates never shows its 0 here. A count seen for the first time, or again after COUNT STOPPED, starts here too.
            const bool fresh = f.published >= static_cast<int>(std::ceil(f.seconds));
            if (fresh || !w.timing || w.phase == Phase::None || w.phase == Phase::Stopped) {
                if (w.phase == Phase::Stopped) detail::Enter(w, Phase::None, now, out);
                w.timing = true;
                w.since = synced;
                w.shown = 0;
            } else if (w.phase == Phase::Counting) {
                // Only ever forward (behind the host: catch up); a number back would show one twice.
                if (f.published < Left(f.seconds, now - w.since)) w.since = synced;
            }
            // GO or the start: this PC's own count has run out; a late number changes nothing.
        } else if (f.published <= 0 && was > 0 && w.phase == Phase::Counting) {
            // The host's count ended: at its end (this PC's clock that near its own), or taken back by the host.
            if (now - w.since >= f.seconds - kLastSecondSlack) w.since = now - f.seconds;
            else detail::Stop(w, driven ? Who::Partner : Who::None, false, now, out);
        }
    }
    if (w.phase != Phase::Stopped && w.timing && f.ready) {
        if (w.phase != Phase::None || now - w.since < f.seconds + kGoSeconds) detail::Run(w, now, f.seconds, kGuestGiveUp, out);
        if (w.phase == Phase::None) {
            w.timing = false;
            w.since = -1.0;
        }
    }
    return out;
}

// The words and numbers the lobby draws over itself (nativemenu::LobbyCount); kind None: nothing.
struct Look {
    Phase kind = Phase::None;
    std::string top;      // over the number: "STARTING IN", "BOTH READY", "STARTING THE ARENA"
    std::string big;      // the number, "GO", "LOADING", "WAITING", "COUNT STOPPED"
    std::string line;     // under the number: the start's wait, "GRINDIN UNREADIED"
    float age = 10.0f;    // seconds since `big` appeared (its pop)
    float left = -1.0f;   // the bar: the share of the count still to run (0..1; < 0 no bar)
    bool hint = false;    // Y UNREADY TO STOP under it
};

inline std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// `partner`: the partner's name as shown ("Grindin"); `wait`: what the host's start still waits on once the count is over
// (its lobby note's words; empty: nothing, the arena loads).
inline Look View(const Watch& w, double now, double seconds, const std::string& partner, const std::string& wait) {
    Look l;
    l.kind = w.phase;
    switch (w.phase) {
        case Phase::None: break;
        case Phase::Counting:
            l.top = "STARTING IN";
            l.big = std::to_string(std::max(1, w.shown));
            l.age = static_cast<float>(std::max(0.0, now - w.shownAt));
            l.left = static_cast<float>(std::clamp((seconds - (now - w.since)) / seconds, 0.0, 1.0));
            l.hint = true;
            break;
        case Phase::Go:
            l.top = "BOTH READY";
            l.big = "GO";
            l.age = static_cast<float>(std::max(0.0, now - w.phaseAt));
            break;
        case Phase::Starting:
            l.top = "STARTING THE ARENA";
            l.big = wait.empty() ? "LOADING" : "WAITING";
            l.line = Upper(wait);
            break;
        case Phase::Stopped: {
            const std::string name = partner.empty() ? std::string("YOUR PARTNER") : Upper(partner);
            l.big = "COUNT STOPPED";
            l.line = w.who == Who::You ? std::string("YOU UNREADIED") : name + (w.partnerLeft ? " LEFT" : " UNREADIED");
            break;
        }
    }
    return l;
}

// The log's word for a phase.
inline const char* Name(Phase p) {
    switch (p) {
        case Phase::Counting: return "counting";
        case Phase::Go: return "GO";
        case Phase::Starting: return "starting the arena";
        case Phase::Stopped: return "COUNT STOPPED";
        default: return "off";
    }
}

}  // namespace rmre5::lobbycount
