#pragma once

// One-press rejoin after a stop or a drop (the Online: The Next Level workshop, N5 "press", 2026-12-10: "After a stop or a
// drop, both games go back to ONLINE CO-OP on their own. The host's game hosts the same run again, privately, and invites
// the partner, whose screen shows REJOIN <HOST>'S RUN (A). If the host's game is the one that closed, the partner waits on
// "waiting for <host>" for up to 5 minutes. The stopped arena starts again." B on the card is NOT NOW, and CONTINUE ONLINE
// RUN stays in the menu). This header holds the decisions only, with no game call, so the tests run them: when a landing in
// ONLINE CO-OP hosts or searches by itself, the partner's wait, the rejoin lobby's build value and the card's words. The
// adapter's side is online_rejoin.inc; the run goes on through CONTINUE ONLINE RUN's own startup (M11b B9).
//
// How the partner's game finds its host. RE5's own lobby search asks Steam for SlotPublicOpen >= 1 (the numerical filter at
// 0x0040EC72..0x0040EC83 in moveSearchSession, read from the dump on 2026-12-10), so an invite-only private party never comes
// back to a search, and nothing in the notes lets one game invite another without the Steam overlay's dialog. The rejoin
// lobby therefore keeps RE5's public seat and is kept to the two players another way: its RogueMercenariesBuild value is the
// run's own (RejoinTag), which only the partner's search asks for, so other players' Browse Hosts and Quick Join never list
// it. The partner joins it with RE5's own list join, as Browse Hosts does, so nothing new is asked of RE5's network code.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace rmre5::online_rejoin {

// Each member publishes only their own response for this arena. Count unique run seats,
// never a stale response or two Steam members claiming to be the same seat.
struct GroupReplies {
    unsigned yes = 0, no = 0;
    void Read(std::string_view value, std::uint64_t epoch, int players) {
        if (!epoch || players < 3 || players > 4 || value.size() < 3) return;
        const int seat = value[0] - '0';
        if (seat < 0 || seat >= players || value.substr(2) != std::to_string(epoch)) return;
        if (value[1] == '+') yes |= 1u << seat;
        if (value[1] == '-') no |= 1u << seat;
    }
    bool Unanimous(int players) const {
        return players >= 3 && players <= 4 && !no && yes == (1u << players) - 1;
    }
    int Count() const {
        int n = 0;
        for (int i = 0; i < 4; ++i) if (yes & (1u << i)) ++n;
        return n;
    }
};

// The partner waits this long for its host's lobby (N5: "for up to 5 minutes").
inline constexpr double kWaitSeconds = 300.0;
// A stop this long ago no longer starts anything by itself when ONLINE CO-OP shows (the player came back much later).
inline constexpr double kLandingWindowSeconds = 600.0;
// ONLINE CO-OP shows this long before the game goes on by itself, so the player sees where it went back to.
inline constexpr double kLandingDelaySeconds = 1.0;
// A failed join shows its card this long before the search starts again.
inline constexpr double kRetryPauseSeconds = 3.0;
// An empty list is searched again this often (online_lobby::SearchRetry keeps the same five seconds).
inline constexpr double kRefreshSeconds = 5.0;

// The rejoin lobby's build value: the compatibility tag with the run's id after it, in the tag's own alphabet (hex digits and
// '-'), so only a search for this run finds it. No tag (no identity): none; no run: the plain tag.
inline std::string RejoinTag(std::string_view tag, std::uint64_t run) {
    if (tag.empty() || run == 0) return std::string(tag);
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string out(tag);
    out.push_back('-');
    for (int shift = 60; shift >= 0; shift -= 4) out.push_back(kHex[(run >> shift) & 0xF]);
    return out;
}

// AGAIN TOGETHER (the Online view workshop's q-again, 2026-12-24: "At an online run's end, AGAIN TOGETHER takes both of you
// back into a lobby with the same host and your last picks"): the new lobby's id, the finished run's with its top bit turned,
// so it is never the same run's rejoin tag (a saved run's) and both PCs work it out alone.
constexpr std::uint64_t AgainId(std::uint64_t run) { return run ? run ^ (std::uint64_t{1} << 63) : 0; }
// A rejoin tag that is AGAIN TOGETHER's (a run's first epoch never has its top bit: a performance counter and a process id).
constexpr bool IsAgainId(std::uint64_t id) { return (id >> 63) != 0; }

// The last stop that kept the run (the adapter notes it as the run is settled).
struct Stop {
    bool noted = false;
    double at = 0.0;
    std::uint64_t run = 0;    // the run's id, its first epoch
    bool host = false;        // this machine hosted it
    bool leftByChoice = false;  // SAVE AND LEAVE: both chose to leave, so nothing goes on by itself
};

// What the adapter sees each tick after a stop.
struct LandingView {
    bool menuShown = false;      // ONLINE CO-OP is up and takes input
    double shownFor = 0.0;       // ... for this long
    bool entryIdle = false;      // no online entry is under way
    bool keptRun = false;        // the profile keeps a run to go on with, and its own part reads back
    std::uint64_t keptId = 0;    // that run's id
    bool keptHost = false;       // this machine hosted it
    bool flowAvailable = false;  // the online flow and Rogue's lobby values are there
};

enum class Landing {
    Wait,    // not at ONLINE CO-OP yet (or only just)
    Forget,  // nothing goes on by itself: the note is dropped
    Host,    // this game hosts the run again for its partner
    Search,  // this game looks for its host's lobby
};

// AGAIN TOGETHER asked at a run's end (by either player): back in ONLINE CO-OP the run's host hosts, its partner looks for it.
struct Again {
    bool asked = false;
    double at = 0.0;          // when this PC learnt it
    std::uint64_t run = 0;    // the finished run's id (its first epoch)
    bool host = false;        // this machine hosted it
};
// ONLINE CO-OP must come back within this long of the run's end, or nothing starts by itself.
inline constexpr double kAgainWindowSeconds = 120.0;

inline Landing OnLanding(const Stop& stop, const LandingView& v, double now) {
    if (!stop.noted || stop.leftByChoice || now - stop.at > kLandingWindowSeconds) return Landing::Forget;
    if (!v.menuShown || !v.entryIdle || v.shownFor < kLandingDelaySeconds) return Landing::Wait;
    // The kept run must be the one that stopped (a banked run, or another run's checkpoint, starts nothing).
    if (!v.keptRun || v.keptId != stop.run || v.keptHost != stop.host || !v.flowAvailable) return Landing::Forget;
    return stop.host ? Landing::Host : Landing::Search;
}

inline Landing OnAgainLanding(const Again& again, const LandingView& v, double now) {
    if (!again.asked || again.run == 0 || now - again.at > kAgainWindowSeconds) return Landing::Forget;
    if (!v.menuShown || !v.entryIdle || v.shownFor < kLandingDelaySeconds) return Landing::Wait;
    if (!v.flowAvailable) return Landing::Forget;
    return again.host ? Landing::Host : Landing::Search;
}

// The partner's wait, as the adapter sees its online entry each tick.
enum class Seen {
    AtMenu,     // ONLINE CO-OP is up again, no entry under way
    Away,       // leaving the search (or elsewhere in the menus)
    Searching,  // RE5's Duo screens or its search are under way
    Empty,      // the search came back with no lobby
    Found,      // the host's lobby is listed: REJOIN (A)
    Joining,    // RE5 joins it
    Lobby,      // in the host's lobby
    Failed,     // the search or the join failed
};

enum class Step {
    Wait,     // nothing to do this tick
    Refresh,  // search again
    Cancel,   // leave the failed entry; the search starts again from ONLINE CO-OP
    Restart,  // start the search again
    GiveUp,   // five minutes without the host
    Done,     // in the host's lobby
    NotNow,   // the player's B
};

struct Wait {
    double startedAt = 0.0;
    double lastRefresh = -1.0e9;
    double failedAt = -1.0;
    bool retrying = false;  // this machine left a failed entry to search again

    void Start(double now) { *this = Wait{now}; }
    bool Over(double now) const { return now - startedAt >= kWaitSeconds; }
    int SecondsLeft(double now) const {
        return std::max(0, static_cast<int>(std::ceil(kWaitSeconds - (now - startedAt) - 1e-9)));
    }

    Step Next(Seen seen, double now) {
        switch (seen) {
            case Seen::Lobby: return Step::Done;
            case Seen::Joining: return Step::Wait;  // a join under way is never cut short
            case Seen::Found: return Step::Wait;    // the host is there: the card waits for A or B
            case Seen::Searching: return Over(now) ? Step::GiveUp : Step::Wait;
            case Seen::Empty:
                if (Over(now)) return Step::GiveUp;
                if (now - lastRefresh < kRefreshSeconds) return Step::Wait;
                lastRefresh = now;
                return Step::Refresh;
            case Seen::Failed:
                if (Over(now)) return Step::GiveUp;
                if (failedAt < 0.0) failedAt = now;
                if (now - failedAt < kRetryPauseSeconds) return Step::Wait;
                failedAt = -1.0;
                retrying = true;
                return Step::Cancel;
            case Seen::Away:
                if (!retrying) return Step::NotNow;
                return Over(now) ? Step::GiveUp : Step::Wait;
            case Seen::AtMenu:
                if (!retrying) return Step::NotNow;
                if (Over(now)) return Step::GiveUp;
                retrying = false;
                return Step::Restart;
        }
        return Step::Wait;
    }
};

// A rejoin's lobby goes READY by itself once: the saved run's character and perks are locked anyway, so the partner's A is
// the only press. Not again after the player took READY back.
constexpr bool AutoReady(bool rejoinLobby, bool continuing, bool ready, bool alreadyDone) {
    return rejoinLobby && continuing && !ready && !alreadyDone;
}

// ---- The card's words ---------------------------------------------------------------------------------------------------

inline std::string UpperAscii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

// The other player as the card names them: their Steam name when known, else their character, else what they are.
inline std::string ShownName(std::string_view steamName, std::string_view character, bool otherIsHost) {
    if (!steamName.empty()) return UpperAscii(steamName);
    if (!character.empty()) return UpperAscii(character);
    return otherIsHost ? "YOUR HOST" : "YOUR PARTNER";
}

// "4:32".
inline std::string Clock(int seconds) {
    seconds = std::max(0, seconds);
    const int s = seconds % 60;
    return std::to_string(seconds / 60) + ":" + (s < 10 ? "0" : "") + std::to_string(s);
}

struct Card {
    bool again = false;    // AGAIN TOGETHER: a new run with the same partner, not a saved run
    bool host = false;     // this machine hosts the run again; else it looks for its host
    std::string name;      // the other player (ShownName)
    std::string arena;     // "ARENA 3", or "ARENA 2 OR 3" when the partner's parts differ
    std::string team;      // "HUNK + KRAUSER": the host's character, then the partner's
    int secondsLeft = 0;   // the partner's wait
};

// Found: the host's lobby is listed (`listed` its row's name when RE5 shows one).
inline std::string Title(const Card& card, bool found, std::string_view listed = {}) {
    if (card.host) return card.again ? "AGAIN TOGETHER" : "YOUR SAVED RUN";
    const std::string who = !listed.empty() ? UpperAscii(listed) : card.name;
    if (card.again) return found ? "AGAIN WITH " + who : "WAITING FOR " + who;
    return found ? "REJOIN " + who + "'S RUN" : "WAITING FOR " + who;
}

inline std::string Line(const Card& card, bool found) {
    std::string line = card.arena;
    if (!card.team.empty()) line += (line.empty() ? "" : "   ") + card.team;
    if (found) line += (line.empty() ? "" : "   ") + std::string("THEY'RE WAITING");
    return line;
}

inline std::string WaitingHelp(const Card& card) {
    if (card.again) return "Their game opens a lobby for the two of you.\nUp to 5 minutes: " + Clock(card.secondsLeft) + " left.";
    return "Their game hosts the run again on its own.\nUp to 5 minutes: " + Clock(card.secondsLeft) + " left.";
}

inline std::string HostingHelp(const Card& card) {
    if (card.again) return "Your game opens a lobby for " + card.name + " alone.\nTheir game finds it and joins with one press.";
    return "Your game hosts the run again for " + card.name + ".\nTheir game finds it and rejoins with one press.";
}

// The stopped card's line once the run is kept (the return to ONLINE CO-OP follows it).
inline std::string StopLine(bool host) {
    return host ? "The run is saved: your game hosts it again for your partner. "
                : "The run is saved: your game looks for your host to rejoin. ";
}

}  // namespace rmre5::online_rejoin
