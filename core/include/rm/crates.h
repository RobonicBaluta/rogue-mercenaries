// The Credits crate (desk card shop; the user, 2026-12-27: "the meta shop people just can buy whatever and there's nothing
// left ot buy, lets think of new stuff and an exciting random buy for us to get out credits spent"; their answers on the
// Credits Shop and Crate workshop, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh):
//   - a crate gives looks only: gun finishes and name looks (plates, colours, badges, titles) in five rarities, the
//     Legendaries crate only; nothing that changes a run (gives "looks");
//   - every finish that drops is its own: a pattern number (1 to 1,000) and a wear (mint, field, battered), so no two are
//     alike; all are kept in the WARDROBE, one worn a gun, the rest scrapped for a quarter of the crate's price; a name look
//     comes once (twice "own");
//   - a crate is 5,000 Credits (prices "steep"), and crates are the only way to a look (shelf "crate");
//   - the field set of finishes for Credits (Olive Drab, Battle-worn, Desert, Urban, Bone, Kijuju Heat, and Molten from crates
//     only); the season keeps its own (finish "field");
//   - a plain set of name looks: flat and striped plates, four colours, four badges, four titles; no metal, shine or banners
//     (names "plain");
//   - stage clear poses bought for Credits (k-pose "do"): another character's taunt or a boss's move as the arena ends;
//   - OPEN 5 (qp-five), a free crate for a Marathon win, a CAREER tier and the first daily of the week (qp-free), and a new
//     crate each season with the old ones kept on sale (qp-season).
// configs/crates.json is the catalogue (Credits are this PC's: no server holds any of it). The pure parts are here: the
// catalogue, what a crate holds and its odds, one draw, the paint of a drop, and the profile's side (opening, scrapping,
// wearing, buying a pose, the free crates).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"
#include "rm/effects.h"
#include "rm/gun_finish.h"
#include "rm/rarity.h"
#include "rm/rng.h"
#include "rm/season.h"
#include "rm/status.h"

namespace rm {
struct Profile;
struct CrateDrop;
}

namespace rm::crates {

/// The crate's rarities, Common to Legendary (rm::Rarity's first five).
inline constexpr int kRarities = 5;
/// The wears, mint to battered.
inline constexpr int kWears = 3;
const char* WearName(int wear);   // "mint", "field", "battered"
const char* WearLabel(int wear);  // "MINT", "FIELD", "BATTERED"
/// How worn its paint is (rm::gunfinish::Paint::wear): mint 0, field 0.5, battered 1.
float WearAmount(int wear);

/// A gun a crate's finish goes on (the season's GunDef's fields): its game item and its model's folder.
struct Gun {
    std::string id;           // "m92f"
    std::string name;         // "M92F"
    std::uint32_t item = 0;   // 0x0102
    std::string model;        // "wp02"
};

/// A finish's look: its paint (rm/gun_finish.h), the same on every gun; its rarity; the guns it goes on (empty: each of the
/// crate's guns).
struct Finish {
    std::string id;           // "desert" (at most 10: rm::gunfinish::FinishId's folder)
    std::string name;         // "Desert"
    gunfinish::Paint paint;
    std::uint32_t menu = 0;   // its colour in the menus (0xRRGGBB)
    Rarity rarity = Rarity::Common;
    std::vector<std::string> guns;
};

/// A name look (a season item's kind and look: plate, title, badge or colour; hidden, season 0) and its rarity.
struct Look {
    season::Item item;        // id "cr-..."
    Rarity rarity = Rarity::Common;
};

/// A stage clear pose bought for Credits: a motion borrowed from another list (another character's taunt, a boss's move),
/// played on the player as the arena ends (the adapter's clear pose), on the partner's PC too.
struct Pose {
    std::string id;           // "pose-wesker"
    std::string name;         // "Wesker's Taunt"
    std::string about;        // one line for the SHOP
    std::int64_t price = 0;
    std::string from;         // whose it is ("Wesker", "the Executioner")
    std::string icon;         // configs/icons/<icon>.png
    std::string archive;      // the archive its list loads from ("uPl03WeskerCos1")
    std::string list;         // the motion list's path ("pawn\\pl\\pl00\\motion\\pl03action")
    int index = 0;            // the motion's slot in its list
    float speed = 1.0f;
    float seconds = 2.3f;     // how long it plays at that speed (the beat's)
};

/// A crate: its price, what it holds (finishes on guns, name looks) and when it is on sale.
struct Crate {
    std::string id;           // "field"
    std::string name;         // "Field Crate"
    std::string about;
    std::int64_t price = 0;
    int season = 0;           // the season it came with (0: before the seasons' crates)
    std::string from;         // on sale from (ISO 8601 UTC; "" always)
    std::vector<std::string> guns;      // Gun ids
    std::vector<std::string> finishes;  // Finish ids
    std::vector<std::string> looks;     // Look ids
};

struct Catalogue {
    int patterns = 1000;                         // a drop's pattern is 1..patterns
    double scrap = 0.25;                         // a drop scraps for this share of its crate's price
    std::array<int, kRarities> odds{55, 27, 12, 5, 1};  // each rarity's weight (percent)
    std::array<int, kWears> wear{20, 50, 30};    // each wear's weight
    std::vector<Gun> guns;
    std::vector<Finish> finishes;
    std::vector<Look> looks;
    std::vector<Crate> crates;
    std::vector<Pose> poses;
    [[nodiscard]] const Gun* FindGun(std::string_view id) const;
    [[nodiscard]] const Gun* GunOfItem(std::uint32_t game_item) const;
    [[nodiscard]] const Finish* FindFinish(std::string_view id) const;
    [[nodiscard]] const Look* FindLook(std::string_view id) const;
    [[nodiscard]] const Crate* FindCrate(std::string_view id) const;
    [[nodiscard]] const Pose* FindPose(std::string_view id) const;
};

/// A pose's motion list where the game loads it from the mod's own archive (a path no list of the game's uses, so a player
/// whose own list has the source's path keeps theirs): "pawn\pl\rm\pose\<id without "pose-">".
std::string PoseListPath(std::string_view pose);
/// The archive it loads from (Image\Archive\<name>.arc): "rmPose_<id without "pose-">".
std::string PoseArchiveName(std::string_view pose);
/// The pose's archive: its list (Pose::list, as `source` stores it) copied from `source` (the game's archive of it) to
/// PoseListPath. nullopt when `source` holds no such list.
std::optional<fx::Bytes> BuildPoseArchive(const fx::Bytes& source, const Pose& pose);

/// Reads configs/crates.json (ids unique and short, kinds and rarities known, ramps going up, a crate's guns, finishes and
/// looks listed, odds and wears with a positive weight, a pose's motion named).
std::optional<Catalogue> LoadCatalogue(std::string_view json_text, std::string* error);

/// The crate's name looks as season items (hidden, season 0), added to `season` (an id it has already stays its own): the
/// menus, the lobby, the partner's HUD and the run's end draw them as they draw the season's.
void AddTo(season::Catalogue& season, const Catalogue& cat);
/// A crate look's item id ("cr-...").
inline constexpr const char* kLookPrefix = "cr-";
bool IsLookId(std::string_view id);

/// One thing a crate holds.
struct Entry {
    bool look = false;        // a name look (`item`), else a finish (`finish` on `gun`)
    std::string finish, gun, item;
    Rarity rarity = Rarity::Common;
};
/// Everything `crate` holds, each once (its finishes on their guns, then its looks).
std::vector<Entry> Contents(const Catalogue& cat, const Crate& crate);
/// Each rarity's chance in percent (the weights' shares, 0 for one the crate has nothing of), as its panel shows them.
std::array<double, kRarities> Chances(const Catalogue& cat, const Crate& crate);

/// One draw: a rarity by the odds (those the crate has something of), then one of its things of that rarity (a name look the
/// player owns or drew already is left out; when every one is, a finish of that rarity); a finish gets a pattern
/// (1..patterns) and a wear by their weights.
struct Draw {
    Entry what;
    int pattern = 0;
    int wear = 0;
};
Draw DrawOne(const Catalogue& cat, const Crate& crate, const StringSet& owned_looks, Rng& rng);

/// A drop's pattern seed (the same drop paints the same on every PC): the finish's id and its pattern number.
std::uint32_t DropSeed(std::string_view finish, int pattern);
/// A finish's paint as a drop of it wears it.
gunfinish::Paint DropPaint(const Finish& finish, int pattern, int wear);
/// The finish part of a drop's model id (rm::gunfinish::FinishId(model, this)): "desert-412-1".
std::string DropFinishKey(std::string_view finish, int pattern, int wear);
/// "DESERT AK-74" (the finish's and the gun's names, upper case).
std::string DropName(const Catalogue& cat, const CrateDrop& drop);
/// "#0412" (four digits at least).
std::string PatternText(int pattern);

/// The crate drops worn and the pose, as the partner's PC reads them (the lobby's member data, RogueMercenariesCrate; an
/// older partner reads none): "d=<gun>.<finish>.<pattern>.<wear>,...;o=<pose>". At most kWireMax; unknown fields skipped.
struct Worn {
    struct Drop {
        std::string gun, finish;
        int pattern = 1;
        int wear = 0;
        bool operator==(const Drop&) const = default;
    };
    std::vector<Drop> drops;  // one a gun
    std::string pose;
    bool operator==(const Worn&) const = default;
};
inline constexpr std::size_t kWireMax = 400;
std::string WornWire(const Worn& worn);
bool ParseWornWire(std::string_view text, Worn* worn);
/// What a profile wears from its crates (its drops worn, one a gun; its pose), the unknown left out.
Worn WornOf(const Catalogue& cat, const Profile& profile);
/// `worn` with what `cat` doesn't know left out (a partner on another version).
Worn Known(const Catalogue& cat, const Worn& worn);

// ---- the profile's side ----------------------------------------------------------------------------------------------------

/// A crate opened: what it gave, and how.
struct Opened {
    std::vector<Draw> draws;          // in order
    std::vector<std::int64_t> drops;  // the finishes kept, by their serials (0 for a name look)
    int free_used = 0;                // free crates spent on it
    std::int64_t spent = 0;           // Credits spent on it
};
/// Opens `count` (1 or 5) of `crate`: a free crate first while there is one, then Credits (the whole price of the rest, or
/// nothing opens). Draws from `seed`; keeps every finish (a serial each), every new name look; NEW until looked at.
/// `for_show` (the unlocked package): draws only, the profile untouched. Fails without the crate, before its `from`, or
/// short of Credits.
Result<Opened> Open(const Catalogue& cat, Profile& profile, std::string_view crate, int count, std::uint64_t seed, std::string_view today,
                    std::string_view now_iso, bool for_show);
/// What a drop scraps for (a quarter of its crate's price; 0 for an unknown crate).
std::int64_t ScrapValue(const Catalogue& cat, const CrateDrop& drop);
/// Scraps a drop (not one worn): its Credits back. Fails for an unknown or worn one.
Result<std::int64_t> Scrap(const Catalogue& cat, Profile& profile, std::int64_t serial);
/// Wears a drop on its gun (in place of the one there), or takes it off when it is worn. The gun's own: true when worn now.
Result<bool> WearDrop(const Catalogue& cat, Profile& profile, std::int64_t serial);
/// Takes off whatever crate drop is worn on `gun` (a season finish put on it). True when one was.
bool TakeOffGun(Profile& profile, std::string_view gun);
/// The drop worn on `gun` (nullptr none).
const CrateDrop* WornOn(const Profile& profile, std::string_view gun);
const CrateDrop* FindDrop(const Profile& profile, std::int64_t serial);
/// Wears a name look in its slot, or takes it off when it is worn there (`everything`: the unlocked package, any look). The
/// slot's kind; nullopt for one not owned or unknown.
std::optional<season::Kind> WearLook(const Catalogue& cat, Profile& profile, std::string_view item, bool everything);
/// The slot's crate look worn ("" none).
std::string& LookSlot(Profile& profile, season::Kind slot);
/// The name looks worn from the crates, slot by slot (only those owned, or any with `everything`).
season::Look WornLooks(const Catalogue& cat, const Profile& profile, bool everything);
/// Buys a pose for its price (worn at once). Fails for one owned, unknown, or short of Credits.
Result<std::int64_t> BuyPose(const Catalogue& cat, Profile& profile, std::string_view pose);
/// Wears a pose owned (or any with `everything`), or takes it off when it is worn (the character's own taunt again). True
/// when worn now.
Result<bool> WearPose(const Catalogue& cat, Profile& profile, std::string_view pose, bool everything);
/// The pose worn ("" the character's own taunt; one not owned any more or unknown: "").
std::string PoseWorn(const Catalogue& cat, const Profile& profile, bool everything);

/// Why a free crate is given (qp-free).
enum class FreeReason { Marathon, Career, Week };
/// Gives one free crate for `key` once ("marathon:<run>", "career:<achievement>:<tier>", "week:<yyyy-Www>"). True when given.
bool GiveFree(Profile& profile, FreeReason why, std::string_view key);
/// The ISO week of a day ("2026-12-28" -> "2026-W53"; "" when it doesn't read).
std::string IsoWeek(std::string_view day);

/// Marks drops ("d<serial>") and looks seen (no longer NEW). True when one was NEW.
bool MarkSeen(Profile& profile, const std::vector<std::string>& keys);
inline std::string DropKey(std::int64_t serial) { return "d" + std::to_string(serial); }

}  // namespace rm::crates
