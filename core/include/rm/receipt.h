// A finished run's record for the online leaderboards (the plan's step 1, https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN,
// and the user's answers of 2026-12-02): the board it is for, who played it and how, each arena, the total it ranks by,
// and what keeps a run off the boards. A run that may post goes in the profile's outbox (Profile::leaderboard_outbox),
// which the adapter sends once the service is up; nothing leaves the PC before.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rm {

struct RunSummary;

/// What the adapter tells the controller once: the mod's version, and whether this is the unlocked package (the user's
/// pick: its runs never post).
struct ReceiptContext {
    std::string mod_version;
    bool unlocked = false;
};

struct ReceiptArena {
    int number = 0;     // 1-based, in the order played
    std::string map;    // its maps.json name ("" unknown)
    bool boss = false;
    double seconds = 0.0;
    int kills = 0;
    int hits = 0;
    std::int64_t score = 0;
    bool cleared = true;  // false: the arena the run ended in
    bool redo = false;    // played again after its fight was left (the boards show it; the Cheaters workshop, 2026-12-17)
    // A Nightmare boss's arena (rm/nightmare.h: a second boss or a crew beside it): the server's boss ceiling is higher for
    // it (the Interactive Leaderboard workshop, 2026-12-19). Only on those arenas.
    bool nightmare = false;
    bool operator==(const ReceiptArena&) const = default;
};

struct RunReceipt {
    int schema = 1;
    std::string board;  // "daily", "style" or "runs"
    std::string day;    // a daily's date ("2026-12-02"); empty for the others
    std::string run_id;
    std::uint64_t seed = 0;
    std::string character_id;
    std::string skin_id;
    std::string length_id;
    int players = 1;     // 2: split screen or online (the user's pick: their own boards)
    bool online = false;
    bool endless = false;
    int ascension = 0;  // its Ascension level (rm/ascension.h; a record without one, from before 0.3.7, is level 0)
    std::vector<std::string> perks;  // the perks it ended with, sorted
    std::vector<ReceiptArena> arenas;
    std::int64_t total = 0;  // what it ranks by: its arenas' scores and the points of the arena it ended in
    int arenas_cleared = 0;
    int arena_count = 0;
    double seconds = 0.0;
    std::int64_t kills = 0;
    bool completed = false;
    std::string end_reason;
    std::string mod_version;
    bool unlocked = false;   // the unlocked package
    bool developer = false;  // developer settings were on during it (invulnerable, damage multipliers, the Tester, ...)
    // The Cheaters workshop (2026-12-17): fights left and played again; an older save put back (the seal); rule files that are
    // not the shipped ones (those two never post); a trainer's marks seen, each kind's count (the server holds such a run for
    // a look). A record from before them has none.
    int redos = 0;
    bool save_mismatch = false;
    bool rules_changed = false;
    std::map<std::string, int> marks;
    // Played with Enhanced Movement in the game (the Enhanced Movement in runs workshop, 2026-12-23: limited in runs, its runs
    // on a board of their own). It posts as any run; the boards split by it. A record from before it has none.
    bool enhanced_movement = false;
    // An UNRANKED run (2026-12-24): never posts (ReceiptRefusal "unranked"); not in the record's JSON (it is never sent).
    bool unranked = false;
    // An online run's pair (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair": one CO-OP row for the
    // two, the host's name first, both busts). Each PC posts its own record under the run's id (its first arena's epoch,
    // which only the two PCs know), saying whether it hosted and naming its partner's leaderboards id when it knows it; the
    // board shows the pair once both records are there and neither is held. Only in an online record ("pair" in its JSON).
    int group_seat = -1;  // 3P/4P only. Each posted record represents its own seat.
    bool pair_host = false;
    std::string partner;  // the partner's leaderboards id (a lowercase UUID), "" unknown; this player's own: both seats
    // DAILY FOR TWO's day (the Online leaderboards workshop, 2026-12-24: "its own day board, pairs only, one try a pair"): an
    // online record of that day's co-op daily ("2026-12-24"), "" any other run. It ranks on the runs board as any online run
    // (BOUNTY and the rest count it so), and on DAILY FOR TWO's tab. Only in an online record ("coop_day" in its JSON).
    std::string coop_day;
    bool operator==(const RunReceipt&) const = default;
};

/// The board a run belongs on: "daily" (a daily run), "style" (a style run) or "runs".
std::string ReceiptBoard(const RunSummary& s);
/// The record of an ended run; `players` 1 or 2.
RunReceipt MakeReceipt(const RunSummary& s, const ReceiptContext& context, int players, bool online, bool developer);
/// Its arenas' scores added up.
std::int64_t ArenasTotal(const RunReceipt& r);
/// Why it may not go on a board, empty when it may: "unlocked", "developer", "version" (none), "board" (none known),
/// "total" (not its arenas' scores added up, or below zero), "save" (an older save was put back), "rules" (changed rule files).
std::string ReceiptRefusal(const RunReceipt& r);
/// An online run's record (each PC its own; L1 "pair"): `s` this PC's (the host's run with this PC's banking), two players,
/// online, with the pair's side and the partner's leaderboards id ("" unknown; anything that is no id is left out). A co-op
/// daily's (DAILY FOR TWO) goes on the runs board with its day in `coop_day`.
RunReceipt MakeOnlineReceipt(const RunSummary& s, const ReceiptContext& context, bool developer, bool host, std::string_view partner, int players = 2, int seat = -1);
/// One line of JSON, and back (nullopt for anything that is not a receipt of a known schema).
std::string SerializeReceipt(const RunReceipt& r);
std::optional<RunReceipt> ParseReceipt(std::string_view text);

/// The outbox keeps this many receipts at most, the oldest dropped first.
inline constexpr std::size_t kOutboxMax = 50;

}  // namespace rm
