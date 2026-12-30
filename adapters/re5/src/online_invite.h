#pragma once
// Better join, its Steam half (desk better-join; the user's answers on the Better join workshop, 2026-12-24,
// https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD):
//   invite "card": a friend's Steam invite is heard on any screen. In the menus a box above the Rogue menu with the host's bust
//     and lobby (arena, run, Ascension, seats, version), A JOIN, B NOT NOW; in a solo run a note at the top and the RUN card
//     answers it (JOIN leaves with SAVE AND LEAVE, then joins); never pulled out of an online run.
//   steamjoin "any": Steam's JOIN GAME on a friend's name, for any lobby with a free seat; with RE5 closed Steam starts it and
//     it goes straight to the friend's lobby.
// Pure: what the box says and does where the player is, how long an invite waits, the command line Steam starts RE5 with.
// The Steam side is online_sessions.h (HearInvites, ReadInvitedLobby, ReplayInvite), the box steam_invite.inc.
// Tests: tests/test_online_invite.cpp.

#include <cstdint>
#include <string>
#include <string_view>

namespace rmre5::onlineinvite {

inline constexpr double kKeepSeconds = 300.0;      // an invite waits 5 minutes, then it is gone
inline constexpr double kSameInviteSeconds = 3.0;  // the same lobby heard again within this is the same invite
inline constexpr int kGoSeconds = 5;               // an invite already said yes to in Steam joins by itself after this
inline constexpr int kSeats = 2;                   // a Rogue lobby's players

// How the invite came. Invited: a friend's invite reached this game (Steam's LobbyInvite_t). Accepted: the player said yes in
// Steam's own UI, or pressed JOIN GAME on a friend's name (GameLobbyJoinRequested_t). Started: Steam started RE5 for it
// (+connect_lobby on the command line).
enum class How : std::uint8_t { Invited, Accepted, Started };

inline const char* HowName(How h) {
    return h == How::Invited ? "a friend's invite" : h == How::Accepted ? "accepted in Steam (an invite or JOIN GAME)" : "Steam started RE5 for it";
}

// The invite kept (one at a time: the newest wins).
struct Kept {
    std::uint64_t lobby = 0;
    std::uint64_t from = 0;  // the friend (0: not known, a lobby id from the command line)
    How how = How::Invited;
    double heardAt = -1.0;
    bool Any() const { return lobby != 0; }
};

// A heard invite against the kept one. Same: the same lobby again within kSameInviteSeconds (RE5's own listener and this mod's
// callback both hear Steam's accept); its `how` goes up to the newer one's (an invite then its accept). Again: the same lobby
// later (the friend invited again, or the player accepted it in Steam after NOT NOW): the box asks again. New: another lobby.
enum class Merge : std::uint8_t { New, Same, Again };

inline Merge MergeHeard(Kept& kept, std::uint64_t lobby, std::uint64_t from, How how, double now) {
    if (lobby == 0) return Merge::Same;  // nothing heard
    if (kept.lobby == lobby && now - kept.heardAt < kSameInviteSeconds) {
        if (static_cast<int>(how) > static_cast<int>(kept.how)) kept.how = how;
        if (kept.from == 0) kept.from = from;
        return Merge::Same;
    }
    const bool again = kept.lobby == lobby;
    kept = Kept{lobby, from != 0 ? from : again ? kept.from : 0, how, now};
    return again ? Merge::Again : Merge::New;
}

inline bool Expired(const Kept& kept, double now) { return kept.Any() && now - kept.heardAt > kKeepSeconds; }

// Seconds left of the invite's 5 minutes (0 once gone).
inline int SecondsLeft(const Kept& kept, double now) {
    if (!kept.Any()) return 0;
    const double left = kKeepSeconds - (now - kept.heardAt);
    return left <= 0.0 ? 0 : static_cast<int>(left + 0.999);
}

// Where the player is when it comes, and what shows there.
enum class Where : std::uint8_t {
    Menus,        // the Rogue menu's main screen or ONLINE CO-OP (or RE5's own menus, the Rogue menu opening): the box
    OtherMenu,    // another Rogue menu screen (SHOP, STATISTICS...): it waits for the main screen
    SoloRun,      // a run alone or split screen: the note, the RUN card answers
    OnlineRun,    // an online run: never pulled out of it, it waits
    OnlineEntry,  // an online lobby or its search, join or start: it waits for ONLINE CO-OP
};
enum class Show : std::uint8_t { Card, RunNote, Wait };

inline Where WhereNow(bool inMatch, bool onlineMatch, bool entryIdle, bool atMainOrOnline) {
    if (inMatch) return onlineMatch ? Where::OnlineRun : Where::SoloRun;
    if (!entryIdle) return Where::OnlineEntry;
    return atMainOrOnline ? Where::Menus : Where::OtherMenu;
}

inline Show ShowFor(Where w) { return w == Where::Menus ? Show::Card : w == Where::SoloRun ? Show::RunNote : Show::Wait; }

inline const char* WhereName(Where w) {
    switch (w) {
        case Where::Menus: return "the menus";
        case Where::OtherMenu: return "another menu screen";
        case Where::SoloRun: return "a run";
        case Where::OnlineRun: return "an online run";
        case Where::OnlineEntry: return "an online lobby";
    }
    return "";
}

// The toast where the box can't open yet (empty: none; the box opens).
inline std::string NoteFor(Where w, const std::string& name) {
    const std::string who = name.empty() ? "a friend" : name;
    switch (w) {
        case Where::Menus: return {};
        case Where::OtherMenu: return "Steam invite from " + who + ": back to the main menu to answer it.";
        case Where::SoloRun: return "Steam invite from " + who + ": pause to answer it (the RUN card).";
        case Where::OnlineRun: return "Steam invite from " + who + ": it waits until this run is over (5 minutes at most).";
        case Where::OnlineEntry: return "Steam invite from " + who + ": leave this lobby to answer it.";
    }
    return {};
}

// Whether its note is said now: once per place where the box can't open, never after NOT NOW (B) or once the RUN card's
// JOIN is taken (the second read, 2026-12-24: a NOT NOW'd invite kept saying "back to the main menu to answer it" though
// the box would not open again).
inline bool NoteDue(Where now, Where noted, bool dismissed, bool joinAfterLeave) {
    return ShowFor(now) != Show::Card && now != noted && !dismissed && !joinAfterLeave;
}

// Steam's start with several friends in a lobby: their list keeps 5 minutes as an invite does (`listedAt` < 0: none).
inline bool ListExpired(double listedAt, double now) { return listedAt >= 0.0 && now - listedAt > kKeepSeconds; }

// What the invited lobby says, as Steam answered (online_sessions::ReadInvitedLobby).
struct Facts {
    bool known = false;  // Steam's answer came (the lobby's data)
    bool rogue = false;  // a Rogue Mercenaries lobby (its build value)
    bool otherVersion = false, otherFiles = false;
    std::string version;  // theirs, when another
    int members = -1;     // its players (-1 not known)
    int stage = -1;       // the arena it starts at (online_maps key; -1 not said)
    std::string arena;    // ... by name
    int arenas = -1;      // the run's length (0 endless, -1 not said)
    int ascension = 0;
    bool unranked = false;
    int savedArena = 0;   // a saved run going on at this arena (0 a new run)
    bool daily = false;   // DAILY FOR TWO
    bool trial = false;
    bool starting = false;
    int Capacity() const { return trial && !daily && !savedArena ? 4 : kSeats; }
    std::string character, skin;  // the host's pick, by name ("" not known)
};

enum class Can : std::uint8_t { Join, Full, OtherVersion, OtherFiles, NotRogue, Starting };

// Whether JOIN is open. A lobby not read yet joins: the invite's own check (online_sessions::PollInvite) still stands.
inline Can CanJoin(const Facts& f) {
    if (!f.known) return Can::Join;
    if (!f.rogue) return Can::NotRogue;
    if (f.otherVersion) return Can::OtherVersion;
    if (f.otherFiles) return Can::OtherFiles;
    if (f.members >= f.Capacity()) return Can::Full;
    if (f.trial && f.starting) return Can::Starting;
    return Can::Join;
}

inline const char* CanName(Can c) {
    switch (c) {
        case Can::Join: return "joinable";
        case Can::Full: return "full";
        case Can::Starting: return "starting";
        case Can::OtherVersion: return "another version";
        case Can::OtherFiles: return "other files";
        case Can::NotRogue: return "not a Rogue lobby";
    }
    return "";
}

inline std::string AsciiUpper(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

// The box's header.
inline std::string Header(How how, const std::string& name) {
    const std::string who = name.empty() ? "A FRIEND" : AsciiUpper(name);
    if (how == How::Started) return "JOINING " + who + "'S GAME";
    if (how == How::Accepted) return "JOIN " + who + "'S GAME?";
    return who + " INVITES YOU";
}

// "4-ARENA RUN   ASCENSION 3   UNRANKED", "SAVED RUN, ARENA 5", "ENDLESS RUN", "CO-OP DAILY".
inline std::string RunLine(const Facts& f) {
    std::string line;
    const auto add = [&](const std::string& part) {
        if (part.empty()) return;
        if (!line.empty()) line += "   ";
        line += part;
    };
    if (f.daily) add("CO-OP DAILY");
    else if (f.savedArena > 0) add("SAVED RUN, ARENA " + std::to_string(f.savedArena));
    else if (f.arenas == 0) add("ENDLESS RUN");
    else if (f.arenas > 0) add(std::to_string(f.arenas) + "-ARENA RUN");
    if (f.ascension > 0) add("ASCENSION " + std::to_string(f.ascension));
    if (f.unranked) add("UNRANKED");
    return line;
}

inline std::string SeatsLine(const Facts& f) {
    if (f.members < 0) return {};
    const int seats = f.Capacity();
    if (f.members >= seats) return "FULL: " + std::to_string(seats) + " OF " + std::to_string(seats) + " PLAYERS";
    return std::to_string(f.members) + " OF " + std::to_string(seats) + " PLAYERS";
}

inline std::string CanLine(Can c, const std::string& version) {
    switch (c) {
        case Can::Join: return {};
        case Can::Full: return "Their lobby is full.";
        case Can::Starting: return "Their run is starting. The open seats are closed.";
        case Can::OtherVersion:
            return version.empty() ? "They play another version: you both need the same one."
                                   : "They play version " + version + ": you both need the same version.";
        case Can::OtherFiles: return "Their game files differ from yours (another test build, or changed rule files).";
        case Can::NotRogue: return "Not a Rogue Mercenaries lobby.";
    }
    return {};
}

// Whether the box goes on by itself (the player already said yes in Steam, or Steam started RE5 for it), and the seconds left
// of its count from when it was shown (0: now).
inline bool GoesByItself(How how, Can can) { return how != How::Invited && can == Can::Join; }
inline int GoLeft(double shownAt, double now) {
    const double left = static_cast<double>(kGoSeconds) - (now - shownAt);
    return left <= 0.0 ? 0 : static_cast<int>(left + 0.999);
}

// The box's text under its header: the pick and arena, the run, the seats, why JOIN is shut, what JOIN does.
inline std::string CardText(const Facts& f, How how, int goLeft) {
    std::string text;
    const auto line = [&](const std::string& l) {
        if (l.empty()) return;
        if (!text.empty()) text += "\n";
        text += l;
    };
    if (!f.known) {
        line("Reading their lobby...");
    } else {
        std::string who = f.character.empty() ? std::string() : AsciiUpper(f.character);
        if (!who.empty() && !f.skin.empty()) who += " (" + AsciiUpper(f.skin) + ")";
        std::string first = who;
        if (!f.arena.empty()) first += (first.empty() ? "" : "   ") + AsciiUpper(f.arena);
        line(first);
        line(RunLine(f));
        line(SeatsLine(f));
    }
    const Can can = CanJoin(f);
    if (can != Can::Join) {
        line(CanLine(can, f.version));
        return text;
    }
    if (GoesByItself(how, can)) line(goLeft > 0 ? "Joining by itself in " + std::to_string(goLeft) + " s. B stays in the menus." : "Joining...");
    return text;
}

// What Steam's start asked for: nothing, "+connect_lobby" without its id (RE5's Launcher.exe passes only its first argument
// on to the game), or the lobby (+connect_lobby <64-bit id>).
struct StartArg {
    bool asked = false;
    std::uint64_t lobby = 0;
};

inline StartArg ConnectLobbyArg(std::string_view commandLine) {
    constexpr std::string_view kArg = "+connect_lobby";
    StartArg out;
    const auto at = commandLine.find(kArg);
    if (at == std::string_view::npos) return out;
    out.asked = true;
    std::size_t i = at + kArg.size();
    while (i < commandLine.size() && (commandLine[i] == ' ' || commandLine[i] == '\t' || commandLine[i] == '"')) ++i;
    std::uint64_t value = 0;
    std::size_t digits = 0;
    while (i < commandLine.size() && commandLine[i] >= '0' && commandLine[i] <= '9') {
        const std::uint64_t d = static_cast<std::uint64_t>(commandLine[i] - '0');
        if (value > (UINT64_MAX - d) / 10) return out;  // too long: not an id
        value = value * 10 + d;
        ++i;
        ++digits;
    }
    if (digits > 0 && (i == commandLine.size() || commandLine[i] == ' ' || commandLine[i] == '"' || commandLine[i] == '\t'))
        out.lobby = value;
    return out;
}

// A Steam lobby id: its account type (bits 52-55) is a chat (8), and its account number is not 0.
inline bool LobbyId(std::uint64_t id) { return id != 0 && ((id >> 52) & 0xF) == 8 && (id & 0xFFFFFFFFull) != 0; }

}  // namespace rmre5::onlineinvite
