// The online leaderboards' client side (the plan's step 3, https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN, and the
// user's answers of 2026-12-02: a chosen name with a random ID made on the PC; on by default, with a notice and a switch;
// daily first; two-player runs on boards of their own). Pure code: who the player is on the boards (kept in the
// per-user leaderboard.json), what the service is asked (server/supabase: the functions register and submit, the
// database's board_page), and how its answers are read. The adapter does the HTTPS calls on a thread of their own.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"

namespace rm {
struct RunReceipt;
}

namespace rm::leaderboard {

/// The service (the user's Supabase project, server/supabase/README.md) and its publishable key: the key every client
/// sends, which reads the boards and calls the two functions and nothing else (row-level security does the rest).
inline constexpr const char* kHost = "thnvcpqrmradrzxktisc.supabase.co";
inline constexpr const char* kPublishableKey = "sb_publishable_Tp2ztiU1plAOgEWhaDN7zw_gYAch2Rf";
inline constexpr const char* kRegisterPath = "/functions/v1/register";
inline constexpr const char* kSubmitPath = "/functions/v1/submit";
inline constexpr const char* kBoardPath = "/rest/v1/rpc/board_page";

/// Who the player is on the boards, and their choices.
struct Identity {
    std::string id;      // a random UUID (version 4), made on the PC once
    std::string secret;  // 64 hex digits, made with it: proves the posts are theirs (the service keeps its hash)
    std::string name;    // the name on the boards
    bool enabled = true;          // runs are sent (MOD SETTINGS; on by default, the user's pick)
    bool notice_seen = false;     // the Rogue menu's notice of what is sent was shown
    std::string registered_name;  // the name the service has for them ("" not joined yet)
    bool operator==(const Identity&) const = default;
};

/// A new player from 48 random bytes: the ID from the first 16 (made version 4), the secret the other 32 in hex, the name
/// "MERCENARY_" and the ID's first four digits.
Identity NewIdentity(const std::array<std::uint8_t, 48>& random);
/// The ID and secret have their shapes and the name passes CleanName.
bool Valid(const Identity& who);
std::string SerializeIdentity(const Identity& who);
std::optional<Identity> ParseIdentity(std::string_view text);

/// The service's rule for a name (functions/_shared/receipt.ts, cleanName): trimmed, spaces run together, 2 to 24 of
/// letters, digits, spaces, '.', '_' and '-' (ASCII here). Empty when it fails.
std::string CleanName(std::string_view name);
/// The name's last character off ("" stays "").
std::string NameWithoutLast(std::string_view name);
/// The name with `c` added, when it still fits 24 characters (and `c` is one the rule takes).
std::string NameWith(std::string_view name, char c);
inline constexpr std::size_t kNameMax = 24;

/// The request bodies (JSON): register {id, secret, name}; submit {id, secret, receipt}, the receipt as it waits in the
/// outbox (rm::SerializeReceipt).
std::string RegisterBody(const Identity& who);
std::string SubmitBody(const Identity& who, std::string_view receipt_json);

/// What an answer means for the record or the name sent.
enum class Answer {
    Done,           // posted (or the name saved)
    AlreadyThere,   // the service has it: done with it
    Refused,        // the service won't take it (a check failed, a bad request): done with it, never sent again
    NotRegistered,  // join first, then send it again
    Denied,         // not this player's secret, or blocked: stop sending
    Closed,         // this mod version does not post (yet): stop sending, the records kept
    Retry,          // no answer, or the service is down: later
};
Answer RegisterAnswer(int status);
/// `reason`: the answer's (Reason): a version the service does not list keeps its records for a version that posts.
Answer SubmitAnswer(int status, std::string_view reason = {});
inline constexpr const char* kVersionClosed = "this mod version does not post";
/// The "reason" in a function's answer ("" none).
std::string Reason(std::string_view body);
/// Seconds to wait before trying again after `failures` failed tries in a row (30 s, doubling, at most 10 minutes).
double RetryDelay(int failures);

/// A tab of the LEADERBOARDS screen and the board_page call it makes.
struct Tab {
    std::string title;      // "DAILY", "SHORT", "ENDLESS", "CO-OP", "STYLE"
    std::string board;      // "daily", "runs" or "style"
    bool today = false;     // the day's board (the daily)
    std::string length;     // a length id ("" any)
    int players = 0;        // 1 or 2 (0 any)
    int endless = -1;       // 1 endless runs only, 0 none, -1 any
    bool by_arenas = false; // ranked by arenas cleared first
    std::string about;      // a line saying what it ranks
};
/// DAILY, then one tab a ladder length (solo, not endless), ENDLESS, CO-OP (two-player runs of any length) and STYLE.
std::vector<Tab> Tabs(const EconomyConfig& economy);
/// board_page's arguments: the tab's filters, the day for the daily, the player's own row, the first `limit` places.
std::string BoardBody(const Tab& tab, std::string_view day, std::string_view player_id, int limit);
/// The tab a run's record ranks on (the run's end screen's place, 2026-12-02): the daily's, the style board's, CO-OP for two
/// players, ENDLESS for an endless run, else its length's; -1 none.
int TabFor(const std::vector<Tab>& tabs, const RunReceipt& record);

struct Row {
    std::int64_t place = 0;
    std::string player;  // their ID
    std::string name;
    bool verified = false;
    std::string character_id;
    std::string skin_id;
    std::string length_id;
    int players = 1;
    bool endless = false;
    std::int64_t total = 0;
    int arenas_cleared = 0;
    int arena_count = 0;
    double seconds = 0.0;
    std::int64_t kills = 0;
    bool completed = false;
};
struct Page {
    std::vector<Row> rows;      // by place
    std::int64_t entries = 0;   // players on the board
};
/// board_page's answer (nullopt: not a list of rows).
std::optional<Page> ParsePage(std::string_view body);

}  // namespace rm::leaderboard
