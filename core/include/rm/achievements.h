// Achievements (desk card achievements; the user's answers on the Achievements workshop, 2026-12-10,
// https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z). configs/achievements.json is the one source: this reads it, keeps
// the player's progress in the profile (Profile::achievements) and decides what a moment has earned. The PC counts
// CAREER (lifetime counts in five tiers), FEATS and SECRETS (facts of a run) and CHARACTERS (five for every character);
// LADDER and EVENTS are the boards' server's (their state comes from functions/season, rm::season), UNLOCKS lists the
// character and skin challenges. Nothing is earned with the unlocked package (the user's pick: the boards' rule).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"

namespace rm {
struct Profile;
class Ledger;
}

namespace rm::achievements {

enum class Metal { Bronze = 0, Silver = 1, Gold = 2, Platinum = 3 };
const char* MetalName(Metal m);    // "bronze" .. "platinum"
const char* MetalLabel(Metal m);   // "BRONZE" .. "PLATINUM"
std::optional<Metal> MetalOf(std::string_view name);
/// 0xRRGGBB of the metal's face (the menus' tint) and its light edge.
std::uint32_t MetalColour(Metal m);
std::uint32_t MetalLight(Metal m);

enum class Tab { Career, Feats, Ladder, Secrets, Events, Characters, Unlocks };
const char* TabId(Tab t);          // "career" ..
std::optional<Tab> TabOf(std::string_view id);

struct TabDef {
    Tab tab = Tab::Career;
    std::string name;              // "CAREER"
    bool server = false;           // LADDER and EVENTS: the server's
};

/// A look an achievement gives (the Achievement Looks workshop, 2026-12-12; rm/achievement_looks.h makes each a WARDROBE
/// item): a title, a plate or a banner (backgrounds), a badge or an emblem (icons), a name colour.
enum class GiveKind { Title, Plate, Banner, Badge, Emblem, Colour };
const char* GiveKindName(GiveKind k);  // "title" .. "colour" (the item id's end)
std::optional<GiveKind> GiveKindOf(std::string_view name);

struct Give {
    GiveKind kind = GiveKind::Title;
    int tier = 1;                  // CAREER: the tier it comes at (a badge: from it, in each tier's metal)
    std::string text;              // a title's words
    std::string name;              // a plate's, banner's, emblem's or colour's name
    std::string style;             // a plate's "gradient" or "stripes"
    std::vector<std::uint32_t> colors;  // a plate's
    std::uint32_t line = 0;        // a plate's lower edge
    std::string picture;           // a banner's or an emblem's: a `pictures` name, "slot:<n>", "bust:<character>", "item:<id>"
    std::string icon;              // a badge's glyph ("" the achievement's icon)
    std::uint32_t color = 0, glow = 0;  // a name colour's
};

/// A picture of the player's own game (nothing of Capcom's ships): a texture in one of its archives and the part of it.
struct Picture {
    std::string archive;           // "Merce2Resource.arc" (nativePC\image\Archive, else the game's own)
    std::string entry;             // "id\jpn\merce\merce_01_360_NOMIP_BM"
    int width = 0, height = 0;     // the texture's size
    int rect[4] = {0, 0, 0, 0};    // x0, y0, x1, y1 in it
    float focus = 0.5f;            // where a wide strip of it is cut, 0 top .. 1 bottom
};

/// A character's own looks from CHARACTERS' five.
struct MasteryLook {
    std::string title;             // a boss as them
    std::vector<std::uint32_t> colors;  // 500 kills: a plate in their colours
    std::uint32_t line = 0;
    std::uint32_t color = 0, glow = 0;  // an S+ arena: their name colour
    std::string banner;            // a Marathon: a `pictures` name
};

/// One achievement. CAREER has five tiers (`tiers` the goals); the others one, in `metal`.
struct Def {
    std::string id;
    Tab tab = Tab::Career;
    std::string name;
    std::string icon;              // configs/icons/<icon>.png
    std::string text;              // "{n}" the tier's goal (with thousands commas), "{name}" the character's name
    std::string text_one;          // the text when the goal is 1
    std::string hint;              // SECRETS: shown until earned
    std::string count;             // CAREER and CHARACTERS: the counter (CounterValue); a FEAT that counts to `target` too
    std::vector<std::int64_t> tiers;
    std::int64_t target = 0;       // CHARACTERS, a FEAT with a `count`: the one goal
    Metal metal = Metal::Bronze;
    std::string feat;              // FEATS and SECRETS: the fact that earns it
    std::string server;            // LADDER, the server's SECRETS: the server's check
    std::vector<Give> gives;       // the PC's: the looks it gives
    std::vector<std::string> items;  // the server's: configs/season.json's hidden items it gives (so the boards show them)
    bool repeats = false;          // the server's: earned again each time (counted)
    std::string character;         // CHARACTERS: whose
    std::string mastery;           // CHARACTERS: which of the five ("runs", ..)

    [[nodiscard]] int TierCount() const { return tiers.empty() ? 1 : static_cast<int>(tiers.size()); }
    /// Tier `tier` (1-based)'s metal, goal and words.
    [[nodiscard]] Metal MetalAt(int tier, const std::vector<Metal>& tier_metals) const;
    [[nodiscard]] std::int64_t GoalAt(int tier) const;
    [[nodiscard]] std::string TextAt(int tier, std::string_view character_name = {}) const;
    [[nodiscard]] bool PcCounted() const { return server.empty(); }
};

struct Mission {
    std::string id;
    std::string name;
    std::string icon;
    std::string kind;              // kills, clean_arenas, dailies, online_arenas, bosses, style_score
    std::int64_t target = 0;
    std::int64_t bounty = 0;
    std::string text;
};

struct EventDef {
    std::string id;                // "winter-2026"
    std::string name;              // "Winter holidays"
    int season = 0;
    std::string starts, ends;      // ISO 8601 UTC; ends is the first moment after it
    std::string icon;
    std::string title_item, badge_item;  // configs/season.json hidden items all its missions give
    std::vector<Mission> missions;
};

/// A playable character, as the CHARACTERS tab needs it.
struct CharacterName {
    std::string id;
    std::string name;              // "Chris Redfield"
    std::string short_name;        // "Chris"
};

struct Catalogue {
    int points[4] = {10, 25, 50, 100};             // by Metal
    std::vector<Metal> tier_metals;                // CAREER's five
    std::vector<std::int64_t> tier_credits;        // CAREER's five
    std::vector<TabDef> tabs;
    std::vector<Def> list;                         // every achievement, CHARACTERS' made for each character
    std::string mastery_title;                     // "{short} Master"
    std::vector<std::string> mastery_kinds;        // the five's ids, in order
    std::vector<EventDef> events;
    std::vector<CharacterName> characters;
    StringMap<Picture> pictures;                   // the looks' pictures by name
    StringMap<MasteryLook> mastery_looks;          // by character

    [[nodiscard]] const Def* Find(std::string_view id) const;
    [[nodiscard]] const TabDef* FindTab(Tab tab) const;
    [[nodiscard]] const EventDef* FindEvent(std::string_view id) const;
    [[nodiscard]] const CharacterName* FindCharacter(std::string_view id) const;
    [[nodiscard]] const Picture* FindPicture(std::string_view name) const;
    [[nodiscard]] int PointsOf(Metal m) const { return points[static_cast<int>(m)]; }
    /// A CHARACTERS achievement's id: "mas-<character>-<kind>".
    static std::string MasteryId(std::string_view character, std::string_view kind);
    /// The title all of a character's five give ("Chris Master").
    [[nodiscard]] std::string MasteryTitle(std::string_view character) const;
};

/// Reads achievements.json's text; `characters` are the playable ones (CHARACTERS gets five for each). Checks: unique
/// ids, a known tab, icon and metal; CAREER has five ascending tiers and a known counter, FEATS and SECRETS a feat or a
/// server check, LADDER a server check; events' times and missions.
std::optional<Catalogue> LoadCatalogue(std::string_view json_text, const std::vector<CharacterName>& characters, std::string* error);

/// The counters CAREER and CHARACTERS read (CounterValue) and the ones the profile keeps itself (Profile::achievements
/// .counters): "arenas", "headshot_kills", "melee_kills", "explosive_kills", "bosses", "dailies", "online_arenas",
/// "stops", "bonus_maps" (maps a Bonus Time card was done on; which: "bonus_map:<map id>"), "nightmare_bosses" (the Nightmare
/// bosses beaten, each once: ProfileStats::bosses_beaten's "nightmare:<class>"), "random_wins" (the characters a run was won
/// as after RANDOM drew them, each once; which: "random_win:<character>"), "cult_maps" (the maps Los Iluminados' arena was
/// cleared on, Project Bingo's; which: "cult_map:<map id>"), and per character "kills_as:<id>", "splus_as:<id>", "bosses_as:<id>", "marathons_as:<id>".
bool KnownCounter(std::string_view name);
bool KnownFeat(std::string_view feat);

/// What the profile does not hold yet: the run's counts that are banked only at its end (RunController::EndRun), and what
/// only the game knows (how many characters are open).
struct Live {
    StringMap<std::int64_t> pending;   // added to the counter of that name ("kills", "clean_arenas", "s_ratings", ...)
    int characters_open = 0;
};

/// A counter's value now.
std::int64_t CounterValue(const Profile& profile, std::string_view counter, const Live& live);

/// The progress the screen shows: the tier earned (0 none), the next tier's goal and the count toward it.
struct Progress {
    int tier = 0;
    int tiers = 1;
    std::int64_t count = 0;        // the counter (CAREER, CHARACTERS, a feat that counts); 0 for the other feats
    std::int64_t next_goal = 0;    // 0 when done
    bool done = false;
};
Progress ProgressOf(const Catalogue& cat, const Def& def, const Profile& profile, const Live& live);

/// One thing earned now.
struct Earned {
    std::string id;
    int tier = 1;                  // CAREER: the tier reached
    Metal metal = Metal::Bronze;
    std::int64_t credits = 0;      // CAREER: what the tier paid
    int crates = 0;                // CAREER: the free Credits crates it gave (rm/crates.h, one a tier)
    std::string name;              // "Majini Hunter III"
    int had = 0;                   // the tier held before (0 none; the server's earned again: its tier)
};

/// Everything `profile` has earned and not recorded, `feats` the facts that just happened ("chain_30", "boss_as:boss:
/// uEm82:wesker", ...). Records it (Profile::achievements.earned, unseen), pays CAREER's Credits into the ledger once
/// (transaction "ach:<id>:<tier>") and returns it in the list's order. `at`: the time it is recorded with ("" none).
std::vector<Earned> Award(const Catalogue& cat, Profile& profile, const Live& live, const StringSet& feats, std::string_view at);

/// The name with its tier ("Majini Hunter III"; one-tier achievements their name).
std::string TierName(const Def& def, int tier);
std::string Roman(int n);

/// The points the profile's PC-counted achievements add up to (each tier earned counts its metal's points).
std::int64_t Points(const Catalogue& cat, const Profile& profile);
/// How many achievements there are (the server's included) and how many the profile has (any tier).
int Total(const Catalogue& cat);
int EarnedCount(const Catalogue& cat, const Profile& profile);

/// The tier the next one of `def` comes at and how far along (CAREER's "12 KILLS TO GO"): the counter's goal and what is
/// left, when it is within `near` (a fraction of the step from the tier before) of it; nullopt otherwise.
struct Near {
    std::string id;
    std::string name;              // "Majini Hunter IV"
    std::string count;             // the counter ("kills", "kills_as:chris"), for its words
    std::int64_t left = 0;
};
std::vector<Near> NearOnes(const Catalogue& cat, const Profile& profile, const Live& live, double within, std::size_t most);
/// "12 KILLS TO GO" for a Near (upper case, the game font's letters).
std::string NearText(const Near& goal);

/// The facts of one arena's end that FEATS and SECRETS read (RunController fills them).
struct ArenaFacts {
    std::string character;         // the player's character id
    bool boss = false;             // its boss was beaten here
    std::string boss_key;          // "boss:uEm82"
    bool online = false;
    bool no_damage = false;        // this player untouched
    bool partner_no_damage = false;
    bool splus = false;
    int best_chain = 0;
    int kills = 0;                 // this player's
    int melee_kills = 0;
    int partner_kills = 0;
    int best_blast = 0;            // the most kills one grenade or explosion made
    double seconds = 0.0;
    double par_seconds = 0.0;      // its par time (0: none)
    double health_left = 1.0;      // the share of health at the clear
    bool knife_only = false;       // every hit on the boss was the knife's
    int local_hour = -1;           // the player's clock at the clear (0..23; -1 unknown)
    std::string nightmare_class;   // a Nightmare boss beaten here (rm/nightmare.h): its class ("uEm84"); empty: none
    bool both_climbed = false;     // online: both players climbed the El Gigante beaten here (GIANT SLAYERS, 2026-12-25)
};
StringSet ArenaFeats(const ArenaFacts& f);
/// Blitz: an arena cleared in `seconds`, half its par time `par` or less (0: no par).
inline bool HalfPar(double seconds, double par) { return par > 0.0 && seconds > 0.0 && seconds <= par * 0.5; }

/// The facts of a run's end.
struct RunFacts {
    std::string character;
    std::string length;            // "short", "long", "marathon", "endless" ("" none)
    bool completed = false;        // won
    bool died = false;
    bool style = false;
    int arenas_cleared = 0;
    bool hit = false;              // took damage at some point
    int kills = 0;
    bool handgun_only = false;     // every kill with a handgun (the knife's not counted)
    int heals = 0;
    bool bought = false;           // bought something in the shop
    bool all_splus = false;        // every arena cleared rated S+
    int curses = 0;                // the stops' curses carried at the end
    std::int64_t naira_left = -1;  // -1 unknown
    double first_arena_seconds = 0.0;  // how long the first arena had gone when the run died in it
    bool stats_full = false;       // a melee-stat build's every stat at its cap
    int top_level = 0;             // the highest level of the build's uncapped gun (Barry's M29)
    bool random = false;           // a seat's character was RANDOM's hidden draw (rm/random_pick.h)
};
StringSet RunFeats(const RunFacts& f);

/// The first look at a profile from before achievements (Profile::achievements.welcomed false): the counters its records
/// already tell (bosses beaten, dailies played) are set so they count.
void SeedFromPast(Profile& profile);

/// What the boards' server says the player has (LADDER, its SECRETS): written into the profile like the PC's (the screen
/// and the NEW marks); returns the ones that are new or earned again.
struct ServerEarned {
    std::string id;
    int times = 1;
    std::string at;
};
std::vector<Earned> MergeServer(const Catalogue& cat, Profile& profile, const std::vector<ServerEarned>& list);

/// The season state answer's "achievements" (functions/season, server/supabase/functions/_shared/achievements.ts): what
/// the server has given this player, how many players have each (rarity), the holiday events' missions and the points.
struct ServerState {
    bool reached = false;                // an answer with the part came
    std::vector<ServerEarned> earned;
    StringMap<double> rarity;            // id -> share of the players (0..1)
    int players = 0;                     // how many players the rarity counts
    struct MissionProgress {
        std::string id;
        std::int64_t progress = 0;
        bool done = false;
    };
    std::vector<MissionProgress> missions;
    std::int64_t points = -1;            // the server's total (-1: not told)
};
/// Reads the state answer's body (the whole JSON); `reached` false when it has no achievements part (an older server,
/// or the part failed there).
ServerState ParseServerState(std::string_view state_body);
/// The claims sent with the state ask: every PC-counted achievement earned, id -> tier ({} when none).
std::string ClaimsJson(const Catalogue& cat, const Profile& profile);

/// Pins one to the profile card (at most three; pinning a fourth drops the oldest) or takes it off; false when unknown
/// or not earned.
bool TogglePin(const Catalogue& cat, Profile& profile, std::string_view id);

}  // namespace rm::achievements
