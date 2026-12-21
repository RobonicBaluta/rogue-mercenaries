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

#include "rm/gun_finish.h"

namespace rm::leaderboard {
struct Identity;
}

namespace rm::season {

inline constexpr const char* kSeasonPath = "/functions/v1/season";
inline constexpr const char* kLooksPath = "/rest/v1/rpc/season_looks";
inline constexpr const char* kBoardPath = "/rest/v1/rpc/season_board";
inline constexpr const char* kProfilePath = "/rest/v1/rpc/season_profile";
inline constexpr const char* kSupportersPath = "/rest/v1/rpc/season_supporters";
/// A player's runs held for a look or taken off the boards (the Cheaters workshop, 2026-12-17: server/supabase/functions/notices).
inline constexpr const char* kNoticesPath = "/functions/v1/notices";

// ---- configs/season.json -----------------------------------------------------------------------------------------

enum class Kind { Plate, Title, Badge, Colour, Album, Set, Finish };
const char* KindName(Kind kind);              // "plate", ... (season.json's words)
const char* KindLabel(Kind kind);             // "PLATE", "TITLE", "BADGE", "NAME COLOUR", "ALBUM", "SET", "GUN FINISH"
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
    // finish (the Season Shop Rework, 2026-12-11): a gun's look, one gun one finish
    std::string gun;                 // GunDef::id ("m92f")
    std::string finish;              // FinishDef::id ("gold")
    // on sale from (a later drop: ISO 8601 UTC; "" from the season's start); NEW for kNewDays after it
    std::string from;
    // earned, never sold (a hidden item): the boss arena's map cleared at this Ascension or higher
    std::string earn_boss;
    int earn_ascension = 0;
    // an achievement's look (the Achievement Looks workshop, 2026-12-12): a plate's banner or a badge's emblem, a picture of
    // the player's own game (configs/achievements.json's `pictures` name, "slot:<costume slot>", "bust:<character>" or
    // "item:<game item>"; a PC that can't draw it draws the colours or the icon); the metal 1 bronze .. 4 platinum (0 none:
    // a title in the season's dust gold); the achievement that gives it (rm/achievement_looks.h's; "" a shop item)
    std::string picture;
    int metal = 0;
    std::string achievement;
};

/// A gun a finish is for: its game item and its model's folder ("wp02": its archive uWp02.arc).
struct GunDef {
    std::string id;                  // "m92f"
    std::string name;                // "M92F"
    std::uint32_t item = 0;          // 0x0102
    std::string model;               // "wp02"
};

/// A finish's look (rm/gun_finish.h's paint), the same on every gun.
struct FinishDef {
    std::string id;                  // "gold"
    std::string name;                // "Gold"
    gunfinish::Paint paint;
    std::uint32_t menu = 0;          // its colour in the menus (0xRRGGBB)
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
    std::vector<GunDef> guns;
    std::vector<FinishDef> finishes;
    [[nodiscard]] const Item* Find(std::string_view id) const;
    [[nodiscard]] const GunDef* FindGun(std::string_view id) const;
    [[nodiscard]] const GunDef* GunOfItem(std::uint32_t game_item) const;
    [[nodiscard]] const FinishDef* FindFinish(std::string_view id) const;
    [[nodiscard]] const Tier* FindTier(std::string_view id) const;
    [[nodiscard]] const SeasonDef* FindSeason(int id) const;
};

/// Reads season.json's text; the same checks as scripts/season_sync.py (unique ids, known kinds, a price on every item
/// that is not hidden, a set's grants exist and are hidden, a plate's colours, a badge's icon, tiers ascending; a finish's
/// gun and look are listed, a look's ramp goes up, a drop's date reads, an earned item is hidden).
std::optional<Catalogue> LoadCatalogue(std::string_view json_text, std::string* error);

// ---- the player's season (functions/season, action "state") ------------------------------------------------------

struct Look {
    std::string plate, title, badge, colour;  // item ids ("" none)
    std::string tier;                         // the supporter tier's id ("" none)
    std::vector<int> seasons;                 // seasons the wallet earned in
    std::vector<int> summits;                 // seasons whose summit set it owns
    std::vector<std::string> finishes;        // the gun finishes worn (item ids, one a gun)
    int count = 0;                            // how many times the worn title's achievement was earned (DAILY CHAMPION x3; 0 once)
    /// No name look (the finishes are the guns', not the name's).
    [[nodiscard]] bool Plain() const { return plate.empty() && title.empty() && badge.empty() && colour.empty() && tier.empty(); }
    bool operator==(const Look&) const = default;
};

/// The finish item `look` wears on `gun` ("" none).
std::string FinishOn(const Catalogue& catalogue, const Look& look, std::string_view gun);
/// `look` with `item` (a finish) worn on its gun in place of the one there; "" item with `gun`: none on it.
Look WearFinish(const Catalogue& catalogue, Look look, std::string_view gun, std::string_view item);

struct Goal {
    int slot = 0;
    std::string tier;                // "easy", "medium", "hard" (the Season Shop Rework's)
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
    std::string gun, finish;         // a finish's
    std::string from;                // a later drop's (ISO 8601 UTC; "" on sale from the start)
};

/// Days a drop's items are NEW (the Season Shop Rework's quick pick: "two drops a season with a NEW mark").
inline constexpr int kNewDays = 14;
/// A drop on sale at `now` (no date, or its date passed); false when either date can't be read and `from` is given.
bool OnSale(std::string_view from, std::string_view now_iso);
/// A drop's items in their first kNewDays days.
bool IsNew(std::string_view from, std::string_view now_iso);
/// "1 FEB" (a date's day and month; "" when it can't be read).
std::string DayMonth(std::string_view iso);

/// A price's rarity colour on its tile (0xRRGGBB; the quick pick "rarity colours": blue, purple, pink, red, gold for the
/// summit and the gold guns): blue under 2,000,000, purple under 5,000,000, pink under 7,000,000, red under 30,000,000, gold
/// from there.
std::uint32_t RarityColour(std::int64_t price);

struct Owned {
    std::string item;
    int season = 0;
    std::string via;                 // "buy", "gift", "set", "achievement", "event", "earned"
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
    /// The achievements' looks the boards show of this wallet (wear_pc stored them; plate, title, badge, colour only).
    /// None: a server from before it (the game then never sends them).
    std::optional<Look> pc;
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
/// A gun's finish on (`item`) or off (""): {slot: "finish", gun, item}.
std::string EquipFinishBody(const leaderboard::Identity& who, std::string_view gun, std::string_view item);
std::string GiftBody(const leaderboard::Identity& who, std::string_view item, std::string_view to_player);
std::string LinkBody(const leaderboard::Identity& who);
/// The achievements' looks the PC wears, for the boards (the desk card wardrobe, 2026-12-14: "the wardrobe should be
/// applied to the leaderboards too"): {look: {plate, title, badge, colour}} (only the slots worn; the rest of `look` is not
/// sent), with the claims as a state ask carries them (the server stores them first, then keeps each look they have).
std::string WearPcBody(const leaderboard::Identity& who, const Look& look, std::string_view claims_json = {});
std::string LooksBody(const std::vector<std::string>& players);   // at most 100
std::string SeasonBoardBody(bool lifetime, std::string_view player, int limit);
/// `kind`: "season", "lifetime" or "achievements" (the ACHIEVEMENTS board: points, migration 20261210160000).
std::string SeasonBoardKindBody(std::string_view kind, std::string_view player, int limit);
std::string ProfileBody(std::string_view player);

// ---- answers -------------------------------------------------------------------------------------------------------

enum class Outcome { Done, NeedLink, NotEnough, OwnedAlready, NotOnSale, NoSuchTag, NotGiftable, TooManyGifts, NotOwned, NotRegistered, Denied, NoSeason, Retry, Failed, Soon };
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

/// wear_pc's answer: the looks the boards show now (`pc`) and the ids they refused (not had, or not of that slot).
struct PcWorn {
    Look pc;
    std::vector<std::string> refused;
};
std::optional<PcWorn> ParseWearPc(std::string_view body);
/// The slots a look sends to wear_pc (plate, title, badge, colour; nothing else).
Look PcSlots(const Look& look);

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
    std::vector<std::string> earned;     // the items this run earned (their names: the Uroboros M92F)
    bool held = false;  // the run itself held for a look, off the boards (submit's "held"; a BOUNTY the season holds is not)
};
std::optional<RunPay> ParseRunPay(std::string_view submit_body);

/// What the moderation did with one of the player's runs (the Cheaters workshop, 2026-12-17, "tell": "a card in the game tells a
/// player when a run of theirs is held or hidden and why"): `state` "held" (waiting for a look), "hidden" (taken off the boards)
/// or "approved" (back on them after a look).
struct Notice {
    std::string run_id;  // the run's own id ("run_0084")
    std::string state;
    std::string why;
    bool operator==(const Notice&) const = default;
};
/// The notices function's body: the player's id and secret.
std::string NoticesBody(const leaderboard::Identity& who);
/// Its answer {"notices": [{run_id, state, why}, ...]} (at most 200); unknown states and entries without a run are left out.
std::vector<Notice> ParseNotices(std::string_view body);
/// The card's text: "Your run 84 is held for a look: a boss clear over the rules' most."
std::string NoticeText(const Notice& n);
/// The cards for notices not seen yet, held first, then hidden, then approved: one each, or one for a state with more than
/// two ("54 of your runs were taken off the boards (runs 84 to 139): <the first's why>.").
std::vector<std::string> NoticeTexts(const std::vector<Notice>& fresh);
/// The key a notice is shown once by: "<run_id>:<state>".
inline std::string NoticeKey(const Notice& n) { return n.run_id + ":" + n.state; }

// ---- words ---------------------------------------------------------------------------------------------------------

/// "12,480,330" (grouped); "1.5M" / "150K" when `short_form`.
std::string Amount(std::int64_t amount, bool short_form = false);
/// Whole days from `now_iso` to `ends_iso` (both ISO 8601 UTC), at least 0; -1 when either can't be read.
int DaysLeft(std::string_view ends_iso, std::string_view now_iso);
/// "WINTER SEASON · 61 DAYS LEFT", "WINTER SEASON (TEST)" ...
std::string SeasonLine(const State& state, std::string_view now_iso);

// ---- the look online: the lobby's member data "RogueMercenariesLook" -----------------------------------------------

/// "p=<plate>;t=<title>;b=<badge>;c=<colour>;v=<tier>;n=<count>;i=<player>;f=<finish>,<finish>": item ids are [a-z0-9-], at most 32
/// each; the player is the leaderboards' id (public on every board; X's gift goes to it). Never the season tag: Steam's
/// lobby data is readable by anyone browsing, and the tag is what claims a supporter's Discord role. The gun finishes last,
/// as many as keep the whole within kLookWireMax (an older reader refuses a longer one and skips a field it doesn't know).
std::string LookWire(const Look& look, std::string_view player);
/// false when it isn't one; an unknown field is skipped, a bad value drops that field only.
bool ParseLookWire(std::string_view text, Look* look, std::string* player);
inline constexpr std::size_t kLookWireMax = 240;
/// A leaderboards player id: a lowercase UUID (8-4-4-4-12 hex digits).
bool PlayerIdText(std::string_view s);

/// Only the items the catalogue has and whose kind fits its slot (an older or newer partner's ids drop out); a finish each
/// gun, the first.
Look Known(const Catalogue& catalogue, const Look& look);

/// A finish's paint for its gun's textures and pictures (none for an unknown look).
std::optional<gunfinish::Paint> FinishPaint(const Catalogue& catalogue, std::string_view finish_item);

// ---- the Steam link's QR code ----------------------------------------------------------------------------------------

/// The modules of `text`'s QR code (error correction M), row by row, `size` x `size`; empty when it can't be made.
std::vector<bool> QrModules(std::string_view text, int* size);

}  // namespace rm::season
