// The Season Shop's client side (desk card online-shop; the user's answers on the Season Shop and VIP workshop,
// 2026-12-10, https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY). BOUNTY lives only on the leaderboards server
// (server/supabase/SEASON.md): this is pure code for what the game draws and asks. configs/season.json (the catalogue,
// the rules' numbers, the supporters' tiers: the one source the server's data is written from), the request bodies for
// functions/season and the public reads, how their answers are read, the look that travels to the partner's PC in the
// lobby's member data, and the QR code of the Steam link.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rm::leaderboard {
struct Identity;
}

namespace rm::season {

inline constexpr const char* kSeasonPath = "/functions/v1/season";
inline constexpr const char* kLooksPath = "/rest/v1/rpc/season_looks";
inline constexpr const char* kBoardPath = "/rest/v1/rpc/season_board";
inline constexpr const char* kProfilePath = "/rest/v1/rpc/season_profile";
inline constexpr const char* kSupportersPath = "/rest/v1/rpc/season_supporters";

// ---- configs/season.json -----------------------------------------------------------------------------------------

enum class Kind { Plate, Title, Badge, Colour, Album, Set };
const char* KindName(Kind kind);              // "plate", ... (season.json's words)
const char* KindLabel(Kind kind);             // "PLATE", "TITLE", "BADGE", "NAME COLOUR", "ALBUM", "SET"
std::optional<Kind> KindOf(std::string_view name);

/// An item and how it looks. Colours are 0xRRGGBB.
struct Item {
    std::string id;
    int season = 0;
    Kind kind = Kind::Badge;
    std::string name;
    std::int64_t price = 0;          // 0 for a hidden item (given by a set)
    bool hidden = false;
    std::string about;
    // plate
    std::string style;               // "gradient" or "stripes"
    std::vector<std::uint32_t> colors;
    std::uint32_t line = 0;          // the plate's lower edge (0 none)
    std::uint32_t ink = 0;           // the name's colour on the plate (0: the name's own)
    bool shine = false;              // an animated highlight (plate, badge)
    // title
    std::string text;
    // badge
    std::string icon;                // configs/icons/<icon>.png
    std::uint32_t tint = 0;
    // colour
    std::uint32_t color = 0;
    std::uint32_t glow = 0;
    // album
    std::string album;               // configs/music.json album id
    // set
    std::vector<std::string> grants;
};

struct Tier {
    std::string id;                  // "bronze" .. "diamond"
    std::string name;                // "Bronze"
    int eur = 0;                     // the total from which a supporter has it
    std::vector<std::uint32_t> colors;  // dark, middle, light
};

struct Rules {
    std::int64_t day_full = 2000000;
    double past_day_full = 0.25;
    std::int64_t review_run = 1000000;
    std::int64_t review_day = 3000000;
    double daily_first_mult = 2.0;
    double online_mult = 1.10;
    int gifts_per_day = 3;
};

struct SeasonDef {
    int id = 0;
    std::string name;                // "Winter"
    int year = 0;
    std::string ends;                // ISO 8601 UTC
};

struct Catalogue {
    std::string currency = "BOUNTY";
    Rules rules;
    std::vector<Tier> tiers;         // ascending by eur
    std::vector<SeasonDef> seasons;
    std::vector<Item> items;
    [[nodiscard]] const Item* Find(std::string_view id) const;
    [[nodiscard]] const Tier* FindTier(std::string_view id) const;
    [[nodiscard]] const SeasonDef* FindSeason(int id) const;
};

/// Reads season.json's text; the same checks as scripts/season_sync.py (unique ids, known kinds, a price on every item
/// that is not hidden, a set's grants exist and are hidden, a plate's colours, a badge's icon, tiers ascending).
std::optional<Catalogue> LoadCatalogue(std::string_view json_text, std::string* error);

// ---- the player's season (functions/season, action "state") ------------------------------------------------------

struct Look {
    std::string plate, title, badge, colour;  // item ids ("" none)
    std::string tier;                         // the supporter tier's id ("" none)
    std::vector<int> seasons;                 // seasons the wallet earned in
    std::vector<int> summits;                 // seasons whose summit set it owns
    [[nodiscard]] bool Plain() const { return plate.empty() && title.empty() && badge.empty() && colour.empty() && tier.empty(); }
    bool operator==(const Look&) const = default;
};

struct Goal {
    int slot = 0;
    std::string text;
    std::int64_t target = 0;
    std::int64_t progress = 0;
    bool done = false;
    std::int64_t reward = 0;
};

struct ShopRow {
    std::string item;
    Kind kind = Kind::Badge;
    std::string name;
    std::int64_t price = 0;
    int season = 0;
    int sort = 0;
};

struct Owned {
    std::string item;
    int season = 0;
    std::string via;                 // "buy", "gift", "set", "achievement", "event"
};

struct State {
    // the season (none: between seasons)
    bool in_season = false;
    int season_id = 0;
    std::string season_name;
    int season_year = 0;
    std::string ends_at;
    bool test = false;               // the closed beta's season: wiped when it starts for real
    std::string tag;                 // "RM-7K2QD"
    bool linked = false;             // the Steam link: buying and gifting need it
    std::int64_t balance = 0, earned = 0, lifetime = 0, held = 0, today = 0, day_full = 0;
    std::string tier, tier_name;     // the supporter tier ("" none)
    int tier_eur = 0;
    std::string next_tier;
    int next_eur = 0;
    Look look;
    std::vector<Owned> owned;
    std::vector<ShopRow> shop;
    std::string week;
    std::string week_ends;
    std::vector<Goal> goals;
    int gifts_left = 0;
    [[nodiscard]] bool Owns(std::string_view item) const;
};

/// A state answer's body; false (and why) when it isn't one.
bool ParseState(std::string_view body, State* out, std::string* error);

// ---- requests ------------------------------------------------------------------------------------------------------

/// {id, secret, action} and the action's own fields.
/// `claims_json`: the achievements the PC counted (rm::achievements::ClaimsJson; "" or "{}" sends none).
std::string StateBody(const leaderboard::Identity& who, std::string_view claims_json = {});
std::string BuyBody(const leaderboard::Identity& who, std::string_view item);
/// `item` "" takes the slot's item off.
std::string EquipBody(const leaderboard::Identity& who, Kind slot, std::string_view item);
std::string GiftBody(const leaderboard::Identity& who, std::string_view item, std::string_view to_player);
std::string LinkBody(const leaderboard::Identity& who);
std::string LooksBody(const std::vector<std::string>& players);   // at most 100
std::string SeasonBoardBody(bool lifetime, std::string_view player, int limit);
/// `kind`: "season", "lifetime" or "achievements" (the ACHIEVEMENTS board: points, migration 20261210160000).
std::string SeasonBoardKindBody(std::string_view kind, std::string_view player, int limit);
std::string ProfileBody(std::string_view player);

// ---- answers -------------------------------------------------------------------------------------------------------

enum class Outcome { Done, NeedLink, NotEnough, OwnedAlready, NotOnSale, NoSuchTag, NotGiftable, TooManyGifts, NotOwned, NotRegistered, Denied, NoSeason, Retry, Failed };
/// A buy, equip or gift answer by its status (and the "why" of a 403).
Outcome ActionOutcome(int status, std::string_view body);
/// The words the SHOP shows for an outcome that isn't Done.
std::string OutcomeText(Outcome outcome);

/// functions/season's link answer.
struct LinkStart {
    std::string code;
    std::string url;
    std::string expires_at;
};
std::optional<LinkStart> ParseLink(std::string_view body);

/// season_looks' rows, by player id.
std::map<std::string, Look> ParseLooks(std::string_view body);

struct BoardRow {
    std::int64_t place = 0;
    std::string player;
    std::string name;
    std::int64_t amount = 0;
    bool mine = false;
};
std::vector<BoardRow> ParseSeasonBoard(std::string_view body);

struct SeasonEntry {
    int id = 0;
    std::string name;
    int year = 0;
    std::int64_t earned = 0;
    bool summit = false;
};
struct ProfileCard {
    std::string name;
    std::int64_t lifetime = 0;
    std::int64_t earned = 0;
    std::vector<SeasonEntry> seasons;
    std::string tier;
    std::int64_t runs = 0;
    std::string since;
    std::int64_t points = 0;  // achievements' points (the server's count; 0 none or an older server)
};
std::optional<ProfileCard> ParseProfileCard(std::string_view body);

struct Supporter {
    std::string name;
    std::string tier;
};
std::vector<Supporter> ParseSupporters(std::string_view body);

/// The Bounty a run's post paid (submit's 201 answer gains "bounty"); none when the answer has none.
struct RunPay {
    std::int64_t amount = 0;
    std::string status;              // "paid", "held", "none"
    std::string why;
    std::vector<std::string> contracts;  // the goals this run met
};
std::optional<RunPay> ParseRunPay(std::string_view submit_body);

// ---- words ---------------------------------------------------------------------------------------------------------

/// "12,480,330" (grouped); "1.5M" / "150K" when `short_form`.
std::string Amount(std::int64_t amount, bool short_form = false);
/// Whole days from `now_iso` to `ends_iso` (both ISO 8601 UTC), at least 0; -1 when either can't be read.
int DaysLeft(std::string_view ends_iso, std::string_view now_iso);
/// "WINTER SEASON · 61 DAYS LEFT", "WINTER SEASON (TEST)" ...
std::string SeasonLine(const State& state, std::string_view now_iso);

// ---- the look online: the lobby's member data "RogueMercenariesLook" -----------------------------------------------

/// "p=<plate>;t=<title>;b=<badge>;c=<colour>;v=<tier>;i=<player>": item ids are [a-z0-9-], at most 32 each; the player
/// is the leaderboards' id (public on every board; X's gift goes to it). Never the season tag: Steam's lobby data is
/// readable by anyone browsing, and the tag is what claims a supporter's Discord role.
std::string LookWire(const Look& look, std::string_view player);
/// false when it isn't one; an unknown field is skipped, a bad value drops that field only.
bool ParseLookWire(std::string_view text, Look* look, std::string* player);
/// A leaderboards player id: a lowercase UUID (8-4-4-4-12 hex digits).
bool PlayerIdText(std::string_view s);

/// Only the items the catalogue has and whose kind fits its slot (an older or newer partner's ids drop out).
Look Known(const Catalogue& catalogue, const Look& look);

// ---- the Steam link's QR code ----------------------------------------------------------------------------------------

/// The modules of `text`'s QR code (error correction M), row by row, `size` x `size`; empty when it can't be made.
std::vector<bool> QrModules(std::string_view text, int* size);

}  // namespace rm::season
