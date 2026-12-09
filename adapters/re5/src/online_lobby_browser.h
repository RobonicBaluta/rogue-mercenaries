#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rmre5::online_lobby {

// RE5's result list displays up to ten sorted rows. The Steam callback index is
// an index into the unfiltered results, not the cursor sent on a native join.
constexpr int kMaxRows = 10;

// M11b C3 (2026-12-06): what a listed host's Steam lobby carries beside RE5's own row. RE5's rows hold no connection value
// for a Rogue search (the Deck's browse that day: every row "level 0 value 0.000", the session manager's records 0), so the
// host publishes its arena, its pick and its place on Steam's relay network with its lobby (online_sessions.cpp), and the
// guest estimates the ping from there without a packet sent.
struct Listing {
    std::string name;   // RE5's own lobby value "Name": the text of the host's row
    int stage = -1;     // the host's starting arena (online_maps key)
    std::string wear;   // the host's pick, "character/skin"
    int ping = -1;      // Steam's estimate from this machine in ms (-1 unknown)
    bool operator==(const Listing&) const = default;
};

struct Row {
    std::array<char, 32> name{};
    std::uint8_t members = 0;
    std::uint8_t capacity = 0;
    // From its lobby's Listing (ListingForRow).
    int stage = -1;
    std::string wear;
    int ping = -1;
    // Filled by the menus for display only (the character's name and skin, its bust).
    std::string who;
    int portrait = -1;
    bool operator==(const Row&) const = default;

    std::string Text() const { return std::string(name.begin(), std::find(name.begin(), name.end(), '\0')); }

    std::string DisplayName(int index) const {
        std::string result(name.begin(), std::find(name.begin(), name.end(), '\0'));
        for (char& ch : result) {
            if (static_cast<unsigned char>(ch) < 32 || ch == 127) ch = ' ';
        }
        if (result.find_first_not_of(' ') == std::string::npos)
            return "Rogue lobby " + std::to_string(index + 1);
        return result;
    }
};

enum class State { Hidden, Searching, Browsing, Joining };

// An empty list can be refreshed once per press. Quick Join also retries
// automatically. Share the cooldown across both sources and in-flight searches.
struct SearchRetry {
    std::uint64_t automaticAt = 0, nextAllowed = 0;
    bool buttonHeld = false;
    bool Due(bool empty, bool quick, bool button, bool clicked, std::uint64_t now) {
        const bool manual = (button && !buttonHeld) || clicked;
        buttonHeld = button;
        if (!empty) {
            automaticAt = 0;
            return false;
        }
        if (!automaticAt) automaticAt = now + 5000;
        if (now < nextAllowed || (!manual && (!quick || now < automaticAt))) return false;
        nextAllowed = automaticAt = now + 5000;
        return true;
    }
};

// The game's own search or join that never answers gives up (autopilot's browser watch): a search after kSearchGiveUpMs, a
// join after kJoinGiveUpMs, each with no change in what it shows.
inline constexpr std::uint64_t kSearchGiveUpMs = 20000, kJoinGiveUpMs = 120000;
inline bool BrowserGivesUp(State state, std::uint64_t msWithoutProgress) {
    return (state == State::Searching && msWithoutProgress > kSearchGiveUpMs) || (state == State::Joining && msWithoutProgress > kJoinGiveUpMs);
}

// The ready lobby's seat rank (autopilot's LobbySeatRankDetour): RE5's record lookup knows the Mercenaries characters only
// and the rank reads its answer unchecked, so a Reunion character's costume slot (10..17: Rebecca 17) crashed the lobby
// (re5dx9.exe+0x643403: the host on READY, three times, 2026-11-29). A slot has a record only within the table's rows,
// stages and costumes (record mode 2 has a third row and ten costumes); any other takes an empty record's rank, 6.
inline constexpr int kNoRecordRank = 6;
inline bool SeatHasRecord(bool wideMode, std::uint32_t row, std::uint32_t stage, std::uint32_t costume) {
    return wideMode ? row < 3 && stage < 8 && costume < 10 : row < 2 && stage < 8 && costume < 8;
}

struct Browser {
    State state = State::Hidden;
    std::uint64_t revision = 0;
    int count = 0;
    int cursor = 0;
    bool timedOut = false;
    std::array<Row, kMaxRows> rows{};
};

enum class PointerAction { Focus, Choose, Refresh, Back };

struct PointerRequest {
    std::uint64_t revision = 0;
    PointerAction action = PointerAction::Focus;
    int row = -1;
    bool Matches(const Browser& view) const {
        if (!revision || revision != view.revision || view.state != State::Browsing) return false;
        if (action == PointerAction::Back) return true;
        if (action == PointerAction::Refresh) return view.count == 0;
        return row >= 0 && row < view.count;
    }
};

inline bool CanSelect(int state, bool filtered, int count, int row) {
    return state == 3 && filtered && count > 0 && count <= kMaxRows && row >= 0 && row < count;
}

// The listing a row of `rowCount` rows stands for: the one listing named as the row, or the first of several so named when
// they all agree; the only listing when there is one row and one listing. -1: none (two hosts of one name that differ).
inline int ListingForRow(const std::string& rowName, int rowCount, const std::vector<Listing>& listings) {
    int found = -1;
    for (int i = 0; i < static_cast<int>(listings.size()); ++i) {
        const Listing& l = listings[static_cast<std::size_t>(i)];
        if (l.name != rowName) continue;
        if (found < 0) found = i;
        else if (!(l.stage == listings[static_cast<std::size_t>(found)].stage && l.wear == listings[static_cast<std::size_t>(found)].wear &&
                   l.ping == listings[static_cast<std::size_t>(found)].ping)) return -1;
    }
    if (found < 0 && rowCount == 1 && listings.size() == 1) found = 0;
    return found;
}

// Quick Join's row: the lowest ping of those known (the first of equals). While some row's ping is unknown and still being
// measured, -1 (wait); then the lowest known, or the first row when none is known.
inline int QuickJoinRow(const std::array<Row, kMaxRows>& rows, int count, bool stillMeasuring) {
    count = std::clamp(count, 0, kMaxRows);
    int best = -1;
    bool allKnown = true;
    for (int i = 0; i < count; ++i) {
        const int ping = rows[static_cast<std::size_t>(i)].ping;
        if (ping < 0) {
            allKnown = false;
            continue;
        }
        if (best < 0 || ping < rows[static_cast<std::size_t>(best)].ping) best = i;
    }
    if (count == 0) return -1;
    if (!allKnown && stillMeasuring) return -1;
    return best >= 0 ? best : 0;
}

// States 5 and 10's dialog substates require a decide before RE5 releases its
// session. The common lobby flow owns the return to the Rogue menu afterwards.
inline bool ErrorDialog(int state, int substate) {
    return state == 5 || (state == 10 && (substate == 10 || substate == 20));
}

}  // namespace rmre5::online_lobby
