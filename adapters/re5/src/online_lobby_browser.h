#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rmre5::online_lobby {

// RE5's result list displays up to ten sorted rows. The Steam callback index is
// an index into the unfiltered results, not the cursor sent on a native join.
constexpr int kMaxRows = 10;

// M11b C3 (2026-12-06): what a listed host's Steam lobby carries beside RE5's own row. RE5's rows hold no connection value
// for a Rogue search (the Deck's browse that day: every row "level 0 value 0.000", the session manager's records 0), so the
// host publishes its arena, its pick and its place on Steam's relay network with its lobby (online_sessions.cpp), and the
// guest estimates the ping from there without a packet sent.
// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10): whether this machine can join a listed host. The
// search lists every Rogue lobby (online_sessions' "RogueMercenariesListed"), so a host of another version or other files shows,
// greyed, with why (B5 "grey"): "VERSION 0.3.7d · CAN'T JOIN", "OTHER FILES · CAN'T JOIN".
enum class Fit : std::uint8_t { Joinable, OtherVersion, OtherFiles };

struct Listing {
    std::string name;   // RE5's own lobby value "Name": the text of the host's row
    int stage = -1;     // the host's starting arena (online_maps key)
    std::string wear;   // the host's pick, "character/skin"
    int ping = -1;      // Steam's estimate from this machine in ms (-1 unknown)
    Fit fit = Fit::Joinable;
    std::string version;  // the host's Rogue version when it is another (Fit::OtherVersion)
    std::string files;    // the host's gameplay files' hash, 8 hex digits, when it cannot be joined (TagFiles; the logs)
    int arenas = -1;      // the host's run length in arenas (0 endless, -1 not said)
    int ascension = 0;    // the host's Ascension level (0 none)
    bool unranked = false;  // the host's runs are UNRANKED (2026-12-24)
    int savedArena = 0;   // the arena the host's saved run goes on at (0: a new run)
    std::string perks;    // the host's perk ids, comma separated
    std::string look;     // the host's Season Shop look (rm::season::LookWire; "" none)
    std::string bingo;    // the host's Project Bingo tag, "BINGO V3" (online_bingo::BrowseTag; "" none)
    int members = 0;  // Steam membership, including the host
    int capacity = 0;
    std::string party;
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
    Fit fit = Fit::Joinable;
    std::string version;
    int arenas = -1;
    int ascension = 0;
    bool unranked = false;
    int savedArena = 0;
    std::string perks;
    std::string look;
    std::string bingo;
    std::string party;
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

    // The row's facts from its listing (none found: a row no listing answers for keeps its own).
    bool Full() const { return members >= 4 || (capacity > 0 && members >= capacity); }
    bool Available() const { return fit == Fit::Joinable && !Full(); }
    void Take(const Listing& l) {
        if (l.members > 0) {
            members = static_cast<std::uint8_t>(std::min(l.members, 4));
            if (l.capacity >= 2 && l.capacity <= 4) capacity = static_cast<std::uint8_t>(l.capacity);
        }
        stage = l.stage;
        wear = l.wear;
        ping = l.ping;
        fit = l.fit;
        version = l.version;
        arenas = l.arenas;
        ascension = l.ascension;
        unranked = l.unranked;
        savedArena = l.savedArena;
        perks = l.perks;
        look = l.look;
        bingo = l.bingo;
        party = l.party;
    }
};

// A host's name as the logs may tell it (Discord "Froze after rejoining in co-op", 2026-12-25: the two joins that froze were the
// only ones in every log to a host whose Steam name was not plain ASCII; `listed ""` said no more): its length, how many of
// its bytes are not printable ASCII, and whether those make whole UTF-8 characters. The name itself stays out of the logs.
struct NameShape {
    int bytes = 0;
    int outside = 0;    // bytes not printable ASCII (0x20..0x7E)
    bool utf8 = true;   // every byte outside ASCII belongs to a complete UTF-8 character
    bool operator==(const NameShape&) const = default;
};

inline NameShape ShapeOf(const std::string& text) {
    NameShape shape;
    shape.bytes = static_cast<int>(text.size());
    int continuation = 0;  // continuation bytes still owed by the character begun
    unsigned char low = 0x80, high = 0xBF;  // the next one's range: narrower after E0, ED, F0 and F4 (RFC 3629)
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c > 0x7E) ++shape.outside;
        if (continuation > 0) {
            const bool fits = c >= low && c <= high;
            low = 0x80;
            high = 0xBF;
            if (fits) {
                --continuation;
                continue;
            }
            shape.utf8 = false;
            continuation = 0;
        }
        if (c < 0x80) continue;
        if (c >= 0xC2 && c <= 0xDF) {
            continuation = 1;
        } else if (c >= 0xE0 && c <= 0xEF) {
            continuation = 2;
            if (c == 0xE0) low = 0xA0;   // shorter forms are overlong
            if (c == 0xED) high = 0x9F;  // D800..DFFF are UTF-16's surrogate halves (an emoji converted unit by unit)
        } else if (c >= 0xF0 && c <= 0xF4) {
            continuation = 3;
            if (c == 0xF0) low = 0x90;   // overlong
            if (c == 0xF4) high = 0x8F;  // past U+10FFFF
        } else {
            shape.utf8 = false;  // a stray continuation byte, or no UTF-8 lead (C0, C1, F5..FF)
        }
    }
    if (continuation > 0) shape.utf8 = false;  // cut short at the end (a fixed-size row)
    return shape;
}

// The Rogue version a build value names (online_handshake_codec.h LobbyCompatibilityTag: the version's bytes in hex, then
// '-'); empty when it is not one.
inline std::string TagVersion(const std::string& tag) {
    const auto dash = tag.find('-');
    if (dash == std::string::npos || dash == 0 || dash % 2 != 0 || dash > 64) return {};
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string version;
    for (std::size_t i = 0; i < dash; i += 2) {
        const int hi = hex(tag[i]), lo = hex(tag[i + 1]);
        if (hi < 0 || lo < 0) return {};
        const char c = static_cast<char>(hi * 16 + lo);
        if (c < 0x21 || c > 0x7E) return {};
        version.push_back(c);
    }
    return version;
}

// The first 8 hex digits of the gameplay files' SHA-256 a build value carries (after its two versions and their dashes), for
// the logs: two machines' "OTHER FILES" are told apart by it (and by each one's "online identity:" line). Empty when not one.
inline std::string TagFiles(const std::string& tag) {
    const auto first = tag.find('-');
    const auto second = first == std::string::npos ? std::string::npos : tag.find('-', first + 1);
    if (second == std::string::npos || tag.size() < second + 1 + 8) return {};
    return tag.substr(second + 1, 8);
}

// A listed host against this machine's build value: the same value joins; another version, or the same version with other
// gameplay files or another adapter (a test build), does not. A host that published no value (or one not read) is taken as
// joinable here: the lobby's own Rogue check still stands after the join.
inline Fit FitOf(const std::string& theirs, const std::string& ours) {
    if (theirs.empty() || ours.empty() || theirs == ours) return Fit::Joinable;
    const std::string a = TagVersion(theirs), b = TagVersion(ours);
    return !a.empty() && !b.empty() && a != b ? Fit::OtherVersion : Fit::OtherFiles;
}

// The greyed row's words (B5 "grey").
inline std::string FitLabel(Fit fit, const std::string& version) {
    switch (fit) {
        case Fit::Joinable: return {};
        case Fit::OtherVersion: return version.empty() ? "OTHER VERSION   CAN'T JOIN" : "VERSION " + version + "   CAN'T JOIN";
        case Fit::OtherFiles: return "OTHER FILES   CAN'T JOIN";
    }
    return {};
}

// The ping's bars (B3 "bars and the number"): 4 under 80 ms, 3 under 150, 2 under 250, else 1; 0 not known.
inline int PingBars(int ms) {
    if (ms < 0) return 0;
    return ms < 80 ? 4 : ms < 150 ? 3 : ms < 250 ? 2 : 1;
}

// A run's length as the rows say it: "ENDLESS", "SHORT   4 ARENAS", "8 ARENAS"; empty when the host did not say.
inline std::string RunLabel(int arenas) {
    if (arenas < 0) return {};
    if (arenas == 0) return "ENDLESS";
    return (arenas == 4 ? std::string("SHORT   ") : std::string()) + std::to_string(arenas) + " ARENAS";
}

// The rows in the order Browse Hosts shows them (B4 "best connection first"): those that can be joined by ping, lowest first
// and unknown last, then the greyed ones; equals keep RE5's own order. Each entry is a native row.
inline std::vector<int> DisplayOrder(const std::array<Row, kMaxRows>& rows, int count) {
    count = std::clamp(count, 0, kMaxRows);
    std::vector<int> order;
    for (int i = 0; i < count; ++i) order.push_back(i);
    const auto rank = [&rows](int i) {
        const Row& r = rows[static_cast<std::size_t>(i)];
        const int group = r.fit == Fit::Joinable ? (r.ping >= 0 ? 0 : 1) : 2;
        return std::make_pair(group, group == 0 ? r.ping : 0);
    };
    std::stable_sort(order.begin(), order.end(), [&rank](int a, int b) { return rank(a) < rank(b); });
    return order;
}

// Where native row `row` stands in `order` (0 when it is not in it).
inline int DisplayPosition(const std::vector<int>& order, int row) {
    const auto it = std::find(order.begin(), order.end(), row);
    return it == order.end() ? 0 : static_cast<int>(it - order.begin());
}

// The native row the cursor moves to when RE5's own list stepped it from `from` to `to` (its order, wrapping), stepped the
// same way through `order` instead; `from` when it did not move.
inline int StepInOrder(const std::vector<int>& order, int from, int to) {
    const int n = static_cast<int>(order.size());
    if (n < 2 || from == to || from < 0 || to < 0 || from >= n || to >= n) return to >= 0 && to < n ? to : from;
    const int dir = to == (from + 1) % n ? 1 : -1;
    const int at = DisplayPosition(order, from);
    return order[static_cast<std::size_t>((at + dir + n) % n)];
}

// A player's Steam name as the lobby shows it: trimmed, at most 24 characters, kept only when the menus' fonts draw every
// character (printable ASCII and Latin-1, as UTF-8); else `fallback` ("HOST", "PARTNER"), as the leaderboards do.
inline std::string ShowableName(const std::string& name, const std::string& fallback) {
    std::string out;
    for (std::size_t i = 0; i < name.size();) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (c >= 0x20 && c <= 0x7E) {
            out.push_back(static_cast<char>(c));
            ++i;
        } else if ((c == 0xC2 || c == 0xC3) && i + 1 < name.size() && (static_cast<unsigned char>(name[i + 1]) & 0xC0) == 0x80 &&
                   (c == 0xC3 || static_cast<unsigned char>(name[i + 1]) >= 0xA0)) {
            out.append(name, i, 2);  // U+00A0..U+00FF
            i += 2;
        } else {
            return fallback;
        }
    }
    const auto first = out.find_first_not_of(' ');
    if (first == std::string::npos) return fallback;
    out = out.substr(first, out.find_last_not_of(' ') - first + 1);
    // At most 24 characters (a two-byte one counts once).
    std::string cut;
    std::size_t n = 0;
    for (std::size_t i = 0; i < out.size() && n < 24; ++n) {
        const std::size_t len = (static_cast<unsigned char>(out[i]) & 0x80) ? 2 : 1;
        cut.append(out, i, len);
        i += len;
    }
    return cut;
}

// The joining card's step (q-joining): CONNECTING while RE5 joins the host's session (its list's states 4 and 10), CHECKING
// ROGUE while it enters the ready lobby (80..82) and the lobby's checks run; the lobby itself follows.
inline int JoinStep(int nativeState) { return nativeState >= 80 ? 1 : 0; }

// Quick Join shows the host it picked this long before joining (q-quick); B cancels meanwhile.
inline constexpr std::uint64_t kQuickShowMs = 2000;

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
    int cursor = 0;  // a native row
    bool timedOut = false;
    std::array<Row, kMaxRows> rows{};
    int nativeState = 0;     // RE5's list state (JoinStep)
    Row joining;             // the host being joined (its row as it was chosen; an empty name: not known)
    int quickRow = -1;       // Quick Join's pick, shown before it joins (-1 none)
    bool fourthSeat = false, offerWider = false;
    int quickLeftMs = 0;     // until it joins
    int searchInMs = -1;     // an empty list's next search (-1 none due)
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

// Quick Join by level (the Online view workshop's q-qjlevel, 2026-12-24): a host whose Ascension is above `highest`, the
// joining player's own highest open, is skipped (BROWSE HOSTS still lists it); -1: no limit.
inline bool AboveLevel(const Row& row, int highest) { return highest >= 0 && row.ascension > highest; }

// Quick Join's row: the lowest ping of those known (the first of equals), of the rows it can join. While some row's ping is unknown and still being
// measured, -1 (wait); then the lowest known, or the first row when none is known.
inline int QuickJoinRow(const std::array<Row, kMaxRows>& rows, int count, bool stillMeasuring, int highest = -1, bool fourthSeat = false) {
    count = std::clamp(count, 0, kMaxRows);
    int best = -1;
    bool allKnown = true;
    int first = -1;
    for (int i = 0; i < count; ++i) {
        const Row& row = rows[static_cast<std::size_t>(i)];
        if (!row.Available() || (fourthSeat && row.members != 3)) continue;
        if (AboveLevel(rows[static_cast<std::size_t>(i)], highest)) continue;    // above the player's own highest
        if (first < 0) first = i;
        const int ping = rows[static_cast<std::size_t>(i)].ping;
        if (ping < 0) {
            allKnown = false;
            continue;
        }
        if (best < 0 || ping < rows[static_cast<std::size_t>(best)].ping) best = i;
    }
    if (first < 0) return -1;
    if (!allKnown && stillMeasuring) return -1;
    return best >= 0 ? best : first;
}

// States 5 and 10's dialog substates require a decide before RE5 releases its
// session. The common lobby flow owns the return to the Rogue menu afterwards.
inline bool ErrorDialog(int state, int substate) {
    return state == 5 || (state == 10 && (substate == 10 || substate == 20));
}

}  // namespace rmre5::online_lobby
