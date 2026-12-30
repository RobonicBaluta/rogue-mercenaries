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
// The refined LEADERBOARDS (the user's Leaderboards Refined canvas, 2026-12-02, https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J):
// board_view (server/supabase/migrations/20261203090000_board_view.sql) and the function report. Ascension (2026-12-08):
// board_view2 (20261208100000_ascension.sql) ranks by the score raised 10% a level, each row with its level.
// board_view3 (2026-12-21, the "Online: the same run as solo" workshop's L): board_view2 with an online pair's two records as one
// row, its partner's columns beside the host's. Every board ranks by the points it shows, a person's best run once
// (20261221150000_boards_by_points.sql, 2026-12-21).
// board_view4 (2026-12-24, the Enhanced Movement in runs workshop's "a board of their own"): board_view3 with p_em, WITH EM and
// WITHOUT EM each ranked on its own, and each row's em (20261224100000_em_boards.sql).
// board_view5 (2026-12-24, the Online leaderboards workshop, https://claude.ai/artifact/6nfPgj38P1dpLfbMhnbTUn): board_view4 with
// p_online (ONLINE, SPLIT SCREEN) and p_coop_day (DAILY FOR TWO's runs); an online record whose partner's has not come shows
// at once, its partner named; one player in both seats one row; each row's online and pair_state (20261224234500_online_boards.sql).
inline constexpr const char* kViewPath = "/rest/v1/rpc/board_view5";
inline constexpr const char* kReportPath = "/functions/v1/report";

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
    std::string title;      // "DAILY", "ONLINE", "DAILY FOR TWO", "SHORT", "ENDLESS", "SPLIT SCREEN", "STYLE"
    std::string board;      // "daily", "runs" or "style"
    bool today = false;     // the day's board (the daily, DAILY FOR TWO)
    std::string length;     // a length id ("" any)
    int players = 0;        // 1 or 2 (0 any)
    int endless = -1;       // 1 endless runs only, 0 none, -1 any
    std::string about;      // a line saying what it ranks
    // The Online leaderboards workshop (2026-12-24): online runs only (1, ONLINE and DAILY FOR TWO), none (0, SPLIT SCREEN) or
    // any (-1); RT's length chip on it (the two-player boards: "a length chip on RT"); DAILY FOR TWO's day board.
    int online = -1;
    bool lengths = false;
    bool coop_daily = false;
};
/// DAILY, ONLINE (online runs for two, any length: the workshop's "ONLINE second, right after DAILY"), DAILY FOR TWO (its day
/// board), then one tab a ladder length (solo, not endless), ENDLESS, SPLIT SCREEN (split-screen runs for two, "its own tab
/// where CO-OP was") and STYLE.
std::vector<Tab> Tabs(const EconomyConfig& economy);
/// The two-player boards' length chip (RT; C on the keyboard): ALL LENGTHS, each ladder length, ENDLESS.
struct LengthChip {
    std::string title;   // "ALL LENGTHS", "SHORT", "ENDLESS"
    std::string length;  // its length id ("" any)
    int endless = -1;    // 1 endless runs only, 0 none, -1 any
};
std::vector<LengthChip> LengthChips(const EconomyConfig& economy);
/// The chip a run's record ranks under (its length's; ENDLESS for an endless run); 0 (ALL LENGTHS) when none fits.
int LengthChipFor(const std::vector<LengthChip>& chips, const RunReceipt& record);
/// board_page's arguments: the tab's filters, the day for the daily, the player's own row, the first `limit` places.
std::string BoardBody(const Tab& tab, std::string_view day, std::string_view player_id, int limit);
/// The tab a run's record ranks on (the run's end screen's place, 2026-12-02): the daily's, the style board's, ONLINE for an
/// online run (DAILY FOR TWO for a co-op daily's), SPLIT SCREEN for two players on one PC, ENDLESS for an endless run, else its
/// length's; -1 none.
int TabFor(const std::vector<Tab>& tabs, const RunReceipt& record);

/// An arena of a row's run, as its record has it (board_view's `arenas`).
struct RowArena {
    int n = 0;
    std::string map;  // its maps.json name
    bool boss = false;
    std::int64_t score = 0;
    double seconds = 0.0;
    std::int64_t kills = 0;
    std::int64_t hits = 0;
    bool cleared = false;
    bool redo = false;  // played again after its fight was left (the Cheaters workshop, 2026-12-17: the boards show it)
};

/// How many of a run's arenas were played again after their fight was left.
inline int RedoneArenas(const std::vector<RowArena>& arenas) {
    int n = 0;
    for (const RowArena& a : arenas) n += a.redo ? 1 : 0;
    return n;
}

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
    // board_view's (board_page leaves them out):
    std::int64_t run = 0;        // the run's entry on the service (0: unknown)
    std::string run_id;          // the run's own ID ("run_0083")
    std::int64_t hits = -1;      // hits taken over the run (-1: unknown)
    std::vector<std::string> perks;
    std::string version;
    std::string posted;          // when it was posted, "2 Dec, 10.41 UTC" ("" unknown)
    std::vector<RowArena> arenas;
    // board_view2's: the run's Ascension level (0 none) and the score the board ranks it by (its total raised 10% a
    // level; the total when the answer has none).
    int ascension = 0;
    std::int64_t ranked = 0;
    // board_view3's (2026-12-21, L1 "pair"): an online run's two players as one CO-OP row, `player` the host, these the guest
    // ("" none: one player's row).
    struct Teammate { std::string name, character, skin; };
    std::vector<Teammate> team;
    std::string partner;
    std::string partner_name;
    bool partner_verified = false;
    std::string partner_character;
    std::string partner_skin;
    // board_view4's (2026-12-24): Enhanced Movement was in the run's game (either PC's, for an online pair).
    bool em = false;
    // board_view5's (2026-12-24, the Online leaderboards workshop): an online run's; "pair" both records, "lone" one side's so
    // far (its partner named when the record knows them, no partner's character), "both" one player in both seats (no
    // partner); "" not online, or an online record from before the pair.
    bool online = false;
    std::string pair_state;
    [[nodiscard]] bool Lone() const { return pair_state == "lone"; }
    [[nodiscard]] bool BothSeats() const { return pair_state == "both"; }
    /// Whether `id` played the row's run (its player, or an online pair's partner).
    // A record whose partner's has not come is its own player's only: the partner it names is not credited with it (a record
    // could name anyone; the second read, 2026-12-25).
    [[nodiscard]] bool Played(std::string_view id) const { return !id.empty() && (player == id || (partner == id && !Lone())); }
};
struct Page {
    std::vector<Row> rows;      // by place
    std::int64_t entries = 0;   // players on the board
};
/// board_page's or board_view's answer (nullopt: not a list of rows).
std::optional<Page> ParsePage(std::string_view body);

/// LEADERBOARDS' period (Y): the runs posted today (a daily's own day), this week (from Monday, UTC), or all of them.
enum class Period { Today, Week, All };
const char* PeriodId(Period period);   // "today", "week", "all": board_view's p_period
std::string PeriodTitle(Period period);  // "TODAY", "THIS WEEK", "ALL TIME"
std::string PeriodWords(Period period);  // "today", "this week", "all time"
Period NextPeriod(Period period);
/// LEADERBOARDS' Enhanced Movement side (LT; the user, 2026-12-23, the Enhanced Movement in runs workshop: "A board of their own:
/// BOARDS gets a WITH EM / WITHOUT EM filter, and each side ranks on its own"): every run, or one side's.
enum class EmSide { All, Without, With };
std::string EmSideTitle(EmSide side);  // "ALL", "WITHOUT EM", "WITH EM"
EmSide NextEmSide(EmSide side);        // ALL, WITHOUT EM, WITH EM, round (the chips' order, the workshop's mock)
/// The side a game with (or without) Enhanced Movement plays on.
[[nodiscard]] inline EmSide OwnEmSide(bool em) { return em ? EmSide::With : EmSide::Without; }
/// board_view's arguments: board_page's, with the period, one character's runs ("" all), `day` today's date (UTC),
/// `around` places each side of the player's own, the Enhanced Movement side (p_em; left out for ALL) and, on a tab with
/// lengths, the length chip's (nullptr or ALL LENGTHS: every length). ONLINE and SPLIT SCREEN say p_online; DAILY FOR TWO
/// p_coop_day (`day`).
std::string ViewBody(const Tab& tab, Period period, std::string_view character, std::string_view day, std::string_view player_id,
                     int limit, int around, EmSide em = EmSide::All, const LengthChip* length = nullptr);

/// A run reported from the run card (Y): {id, secret, run, reason}, and what the answer means.
std::string ReportBody(const Identity& who, std::int64_t run, std::string_view reason);
enum class Report { Sent, Already, NotJoined, Refused, Retry };
Report ReportAnswer(int status);

/// The player's own row on a page (nullptr: none): theirs, or an online pair's they played in as the partner.
const Row* Mine(const Page& page, std::string_view me);
/// The share of the board at or above `place`, rounded up: "top 4 percent" (1..100; 0: no board).
int TopPercent(std::int64_t place, std::int64_t entries);
/// "1st", "2nd", "3rd", "4th", "11th", "12th", "13th", "21st", "112th".
std::string Ordinal(std::int64_t n);
/// The next place up from the player's: that row, and how far short of it (points). nullopt: first, or the row above is not on the page.
struct Chase {
    std::int64_t place = 0;
    std::int64_t points = 0;  // its ranked score minus the player's (0: a tie on points)
};
std::optional<Chase> NextUp(const Page& page, const Row& mine);
/// The rows from `each` places above `place` to `each` below, by place (those the page has).
std::vector<const Row*> Around(const Page& page, std::int64_t place, int each);
/// The service's time ("2026-12-02T10:41:07.12+00:00") as "2 Dec, 10.41 UTC" (the menus' font has no colon); "" if not one.
std::string PostedText(std::string_view created_at);

}  // namespace rm::leaderboard
