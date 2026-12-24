#pragma once

// The run's settings in the Rogue lobby (the Online view workshop, answered 2026-12-24,
// https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds): "A · Run strip" (the chips become four tiles under the title: ARENA,
// LENGTH, ASCENSION, RANKING; the host goes up into the strip with the D-pad and changes a tile with left and right; a line
// under it explains the tile), "the host's" Ascension with ABOVE YOUR HIGHEST on the guest's tile, "unready" (a change takes
// the guest's READY back and the tile flashes CHANGED a » b), and the quick picks: STARTING IN 5, remove the partner, the
// partner's record on their card. The decisions only, with no game call, so the tests run them; the adapter's side is
// mod.cpp's lobby and online_sessions' lobby values.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmre5::online_lobby_run {

// The strip's tiles, in the order shown. START AT is test builds' (its tile only there).
enum class Tile : std::uint8_t { Arena, Length, Ascension, Ranking, StartAt };
inline constexpr int kTiles = 5;

// The run's settings as the host's lobby publishes them (online_sessions' lobby values): -1 where not known.
struct Settings {
    int stage = -1;     // the first arena (online_maps key)
    int arenas = -1;    // the run's length in arenas (0 endless)
    int ascension = 0;  // 0 none
    bool unranked = false;
    int startAt = 1;    // test builds' START AT (1: a normal run)
    bool operator==(const Settings&) const = default;
};

// The first tile whose value differs, in the strip's order; a value not known on either side (-1) is no change.
inline std::optional<Tile> Changed(const Settings& was, const Settings& now) {
    if (was.stage >= 0 && now.stage >= 0 && was.stage != now.stage) return Tile::Arena;
    if (was.arenas >= 0 && now.arenas >= 0 && was.arenas != now.arenas) return Tile::Length;
    if (was.ascension != now.ascension) return Tile::Ascension;
    if (was.unranked != now.unranked) return Tile::Ranking;
    if (was.startAt != now.startAt) return Tile::StartAt;
    return std::nullopt;
}

// A change the guest's lobby saw: which tile, from what, to what, and when (its flash).
struct Change {
    Tile tile = Tile::Arena;
    Settings from, to;
    double at = 0.0;
};

// The guest's watch on its host's settings. A value read must stay the same this long before it counts (a lobby value read
// once as missing would otherwise take READY back); the first read is taken as it is.
inline constexpr double kSettleSeconds = 0.4;
// A changed tile says so this long.
inline constexpr double kFlashSeconds = 5.0;

struct Watch {
    Settings shown;          // what the strip shows
    bool known = false;      // read at least once
    Settings pending;        // a different read, waiting to settle
    double pendingSince = -1.0;

    // Each read: the change it settles, if any.
    std::optional<Change> See(const Settings& read, double now) {
        if (!known) {
            shown = read;
            known = true;
            pendingSince = -1.0;
            return std::nullopt;
        }
        if (read == shown) {
            pendingSince = -1.0;
            return std::nullopt;
        }
        if (pendingSince < 0.0 || !(read == pending)) {
            pending = read;
            pendingSince = now;
            return std::nullopt;
        }
        if (now - pendingSince < kSettleSeconds) return std::nullopt;
        const Settings was = std::exchange(shown, read);
        pendingSince = -1.0;
        const auto tile = Changed(was, read);
        if (!tile) return std::nullopt;  // only a value that was not known came in
        return Change{*tile, was, read, now};
    }
    void Reset() { *this = Watch{}; }
};

// The guest's READY goes back when the host changes the run (the user's pick "unready"): only while READY can still be taken
// back (RE5 not starting the arena).
constexpr bool GuestUnreadies(bool ready, bool starting) { return ready && !starting; }

// The flash's words on the tile: "CHANGED 5 » 7".
inline std::string FlashText(std::string_view from, std::string_view to) {
    return "CHANGED " + std::string(from) + " \xC2\xBB " + std::string(to);
}

// The guest's ASCENSION tile when the host's level is above the guest's own highest (the user's pick "host": the run plays at
// the host's level; a guest's win opens their next level only at their own highest).
inline std::string AboveHighest(int level, int guestOpen) {
    if (level <= 0 || level <= guestOpen) return {};
    return "ABOVE YOUR HIGHEST (" + std::to_string(std::max(0, guestOpen)) + ")";
}

// The strip's cursor: LB and RB (Q and E) along the tiles, round at the ends.
inline int StepTile(int at, int count, int dir) {
    if (count <= 0) return 0;
    return ((std::clamp(at, 0, count - 1) + dir) % count + count) % count;
}

// ---- STARTING IN 5 (q-countdown) ------------------------------------------------------------------------------------------

// Once both players are READY the host's start waits this long; either UNREADY ends it.
inline constexpr double kCountdownSeconds = 5.0;

// The seconds the lobby shows (5..1), 0 once it is over; `since` < 0: not counting.
inline int CountdownLeft(double since, double now) {
    if (since < 0.0) return 0;
    const double left = kCountdownSeconds - (now - since);
    return left <= 0.0 ? 0 : std::clamp(static_cast<int>(std::ceil(left - 1e-9)), 1, static_cast<int>(kCountdownSeconds));
}

// The host's start is held while it counts.
inline bool CountdownHolds(double since, double now) { return since >= 0.0 && now - since < kCountdownSeconds; }

// The lobby value the guest reads it from: "5".."1" while counting, "0" otherwise.
inline std::string CountdownValue(int left) { return std::to_string(std::clamp(left, 0, 9)); }

// ---- Remove the partner (q-remove) ----------------------------------------------------------------------------------------

// The host's lobby names the removed player by their Steam id (digits); the guest whose id it is leaves.
inline std::string RemovedValue(std::uint64_t id) { return id ? std::to_string(id) : std::string("0"); }

inline bool RemovedMe(std::string_view value, std::uint64_t me) {
    if (!me || value.empty() || value.size() > 20) return false;
    std::uint64_t id = 0;
    for (const char c : value) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (id > (UINT64_MAX - digit) / 10) return false;
        id = id * 10 + digit;
    }
    return id == me;
}

// ---- The partner's record on their card (q-record) ------------------------------------------------------------------------

// What a player's member data says of them: their highest Ascension open, the runs they started and the most arenas they
// cleared in one run (the profile's STATISTICS; -1: not said).
struct Record {
    int highest = -1;
    int runs = -1;
    int best = -1;
    bool operator==(const Record&) const = default;
    bool Known() const { return highest >= 0 || runs >= 0 || best >= 0; }
};

// "7,31,12": three numbers, commas between.
inline std::string RecordValue(const Record& r) {
    return std::to_string(std::clamp(r.highest, 0, 99)) + "," + std::to_string(std::clamp(r.runs, 0, 9999999)) + "," +
           std::to_string(std::clamp(r.best, 0, 9999));
}

inline Record ParseRecord(std::string_view text) {
    std::array<std::int64_t, 3> n{-1, -1, -1};
    std::size_t at = 0;
    for (int i = 0; i < 3; ++i) {
        std::int64_t v = 0;
        std::size_t digits = 0;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9' && digits < 13) {
            v = v * 10 + (text[at] - '0');
            ++at;
            ++digits;
        }
        if (digits == 0) return {};
        n[static_cast<std::size_t>(i)] = v;
        if (i < 2) {
            if (at >= text.size() || text[at] != ',') return {};
            ++at;
        }
    }
    if (at != text.size() || n[0] > 99 || n[1] > 9999999 || n[2] > 9999) return {};
    return Record{static_cast<int>(n[0]), static_cast<int>(n[1]), static_cast<int>(n[2])};
}

// The card's line: "HIGHEST ASC 7   RUNS 31   BEST ARENA 12" (empty when nothing is known).
inline std::string RecordLine(const Record& r) {
    if (!r.Known()) return {};
    std::string line;
    const auto add = [&line](const std::string& part) { line += (line.empty() ? "" : "   ") + part; };
    if (r.highest >= 0) add("HIGHEST ASC " + std::to_string(r.highest));
    if (r.runs >= 0) add("RUNS " + std::to_string(r.runs));
    if (r.best > 0) add("BEST ARENA " + std::to_string(r.best));
    return line;
}

}  // namespace rmre5::online_lobby_run
