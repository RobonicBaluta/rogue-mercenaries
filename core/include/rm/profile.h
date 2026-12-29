#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"
#include "rm/economy.h"
#include "rm/status.h"
#include "rm/version.h"

namespace rm {

class IEventSink;

struct ProfileStats {
    std::int64_t runs_started = 0;
    std::int64_t runs_completed = 0;
    std::int64_t runs_failed = 0;
    std::int64_t best_arena = 0;  // most arenas cleared in one run
    std::int64_t total_kills = 0;
    // Lifetime counters behind character challenges (schema 1, optional fields).
    std::int64_t credits_earned = 0;    // credits banked by runs (not spent)
    std::int64_t no_damage_arenas = 0;  // arenas cleared without taking damage
    std::int64_t s_rank_arenas = 0;     // arenas rated S
    StringMap<std::int64_t> runs_completed_as;  // completed runs per character id
    /// Bosses beaten (the ladder, 2026-11-07): "<length id>:easy", "<length id>:hard", "finale",
    /// and "boss:<class>" for the boss itself (challenges that unlock characters and skins).
    StringSet bosses_beaten;
    /// The kinds this profile has met (the New Enemies workshop, pq-new: "The first time you meet a kind, the box says NEW and
    /// how it fights in one line"): EconomyConfig::enemy_notes keys.
    StringSet met_enemies;
    /// The maps this profile has fought on and won on (MapDef ids; the New Maps and Arenas workshop, 2026-12-15): a pack's map
    /// is NEW until a win there, and first in a run map's line until it was fought on once.
    StringSet maps_fought;
    StringSet maps_won;
    /// The maps of the last run (the one going on, once its first arena began): last in the next run's line.
    std::vector<std::string> last_run_maps;
};

/// Snapshot of the run in progress, saved at StartRun and after each arena so earned credits
/// survive a crash. RunController settles it (banked at the death rate) before the next run.
struct ActiveRunCheckpoint {
    std::string run_id;
    std::string character_id;
    std::uint64_t seed = 0;
    int arenas_cleared = 0;
    std::int64_t kills = 0;
    std::int64_t credits_pending = 0;
    /// Where the run goes on from (RunController::SaveResumePoint): the run before its next arena
    /// (JSON, rm::SerializeRunResume) and the adapter's own part (JSON it writes and reads back:
    /// the inventory it carries over, its storage). Empty: the run cannot go on, only be settled.
    std::string resume;
    std::string resume_adapter;
    /// The fight under way (the Cheaters workshop, 2026-12-17, "leave": the save keeps up with you during the fight). BeginArena
    /// sets the arena (1-based; 0 none) and SaveResumePoint clears it; the adapter's state of the fight as it goes (its health and
    /// grid, RunController::NoteFight; JSON as resume_adapter's, empty: none yet). CONTINUE RUN after a fight left plays that
    /// arena again from fight_adapter, no Untouched bonus; after a real crash (fight_crashed, the adapter's NoteFightCrashed)
    /// from the resume point as before.
    int fight_arena = 0;
    std::string fight_adapter;
    bool fight_crashed = false;
    /// The fight was left (SuspendRun during it, or the next game's start found no crash in the last session's log): a crash of
    /// a later session never turns it into one (RunController::NoteFightLeft).
    bool fight_left = false;
    /// A trainer's marks seen during the fight (RunController::NoteMark), each kind's count: kept with the fight, so leaving it
    /// does not wash them away (ResumeRun adds them to the run's).
    std::map<std::string, int> fight_marks;
    /// The seal (Profile::seal_serial) was ahead of this profile at its load: an older save was put back. The run plays on, off
    /// the boards (RunState::save_mismatch at its resume).
    bool save_mismatch = false;
};

struct OnlineArenaEarnings {
    int target = 0;
    int kills = 0;
    std::int64_t credits = 0;
    std::optional<Rating> rating;  // absent for a verified team wipe during this arena
    bool no_damage = false;
    // Ended by END THIS ARENA online, both players agreeing (the Online: What's Next workshop, 2026-12-09, N2 "agree"):
    // the kills pay, no clear part, a C (RunController::CompleteArena's ArenaEnd::Cut). Never with a boss beaten.
    // Sixth, before `boss`: the guest's GuestEarnings and the tests write it by position.
    bool cut = false;
    /// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): the boss arena's stage
    /// when its own boss was beaten there (not its champion fight), banked as solo's RecordBossBeaten keeps it; -1: none.
    /// Always set by name (award.boss = ...), never by position.
    int boss = -1;
    /// Achievements (2026-12-10): the arena rated S+, and this player's own kills of the team's (-1 unknown). Set by name.
    bool plus = false;
    int own_kills = -1;
    /// A "?" stop's Credits banked with this arena (2026-12-20, The Champion online: its fight's 30, its lair's 15): one of
    /// the stops' own amounts (each PC knows the settled stop: no packet names it). Set by name.
    std::int64_t stop_credits = 0;
    /// DAILY FOR TWO (2026-12-20): the arena's score as the clear showed it (Score climb's, bonuses in), the co-op daily's
    /// sum. Set by name.
    std::int64_t score = 0;
    /// A "?" stop passed with no fight (2026-12-21): the core's run counts it as its layer's arena (ChooseStop), so the
    /// arenas after it keep their numbers here. Nothing else: no kills, Credits (the stop's go with the next arena) or
    /// rating. Saved as a zero C clear older builds still load. Made by Stop().
    bool stop = false;
    /// This player's kills by kind in the arena and whether they were hit (2026-12-21, the workshop's L: CAREER's headshot,
    /// melee and explosive counts and the run's end's feats online), as the host's clear says them; `kinds` false: not said
    /// (an older record). Set by name.
    bool kinds = false;
    int own_headshots = 0;
    int own_melee = 0;
    int own_explosive = 0;
    int own_handgun = 0;   // kills with a handgun (a melee kill is none)
    bool own_other = false;  // a kill with another gun or a blast
    bool own_hit = false;    // this player took damage
    /// The arena's row on the boards (2026-12-21, the workshop's L: each PC's record of the run): the map it was played on
    /// (its stage, -1 unknown), how long it went and the hits the team took, as the host's clear (or its wipe) says them.
    /// Set by name.
    int stage = -1;
    double seconds = 0.0;
    int hits = 0;
    /// NIGHTMARE online (2026-12-23, desk nightmare-online): the boss beaten here (`boss`) was a Nightmare, banked as solo's
    /// RecordBossBeaten keeps one (the length's hard win, nightmare::BeatenKey). Only with `boss`. Set by name.
    bool nightmare = false;
    /// GIANT SLAYERS (Project Bingo online, 2026-12-25, desk project-bingo-online): both players climbed El Gigante in this
    /// arena, whose boss (`boss`, his arena) they beat, as the host's clear says it. Only with `boss`. Set by name.
    bool both_climbed = false;
    /// MISSIONARIES (2026-12-25, the "Los Iluminados on every map" workshop): Los Iluminados' arena, its Zealots made as the
    /// mod's own on this PC (online_bingo.inc), on the map `stage`. Set by name.
    bool cult = false;
    [[nodiscard]] static OnlineArenaEarnings Stop() {
        OnlineArenaEarnings a;
        a.stop = true;
        return a;
    }
    bool operator==(const OnlineArenaEarnings&) const = default;
};

/// An online arena's feats on this PC beyond its record (2026-12-28, desk next-things-for-online's A, every achievement online):
/// what solo's AchievementArenaEnd reads from its own run, as the host's clear says them (the chain and the par time the
/// team's, the rest this player's) and this PC's own player's health. Given with the record (RecordOnlineEarnings) and
/// never kept: the arena's feats are awarded as it is recorded, once.
struct OnlineArenaFeats {
    int best_chain = 0;        // the team's best chain this arena (Chain Reaction)
    int best_blast = 0;        // this player's most kills by one grenade or rocket (Five for One)
    bool boss_knife = false;   // this player hit the boss with the knife ...
    bool boss_other = false;   // ... and with anything else (Sharp: the knife alone)
    bool half_par = false;     // the team cleared it in half its par time or less (Blitz)
    double health_left = 1.0;  // this player's share of health at the clear (Last Breath)
};

/// What this PC knows of an online run's end beyond its record of the arenas (BankOnlineEarnings; 2026-12-21, the workshop's
/// L): the run's length (its record's and the feats'), and at a won run's end this player's shopping and curses and the team's
/// purse, as the host's run end says them (a wipe, the first arena's time: the record's own).
struct OnlineRunFacts {
    std::string length;               // "short", "long", "marathon", "endless" ("" unknown)
    bool bought = true;               // this player bought something in a shop (unknown counts as bought)
    int curses = 0;                   // the curses this player carried at the end
    std::int64_t naira_left = -1;     // the team's purse at the end (-1 unknown)
    int arena_count = 0;              // the run's arenas as the host's run end says them (13 with the finale; 0 unknown)
    // Every achievement online (2026-12-28, desk next-things-for-online's A): this player's heals in the run (-1 unknown: counted
    // as one; a run that went on from a save says at least one, as solo's resumed run), and from the host's
    // last clear their build's stats all at their caps (All of It) and their uncapped gun's level (Old Reliable); RANDOM drew
    // their character in the lobby (Roll the Dice, Wheel of Fortune).
    int heals = -1;
    bool stats_full = false;
    int top_level = 0;
    bool random = false;
};

struct OnlineRunCheckpoint {
    std::uint64_t first_epoch = 0;
    std::string character_id;
    std::vector<OnlineArenaEarnings> arenas;
    /// DAILY FOR TWO (2026-12-20): the day when this run is that day's co-op daily ("2026-12-20"), else empty.
    std::string daily_date;
    /// M11b B9 (2026-11-30, the user: "a way to continue playing the same run together after someone dropped"): where the
    /// run goes on from when it stopped before its end, both players choosing CONTINUE in ONLINE CO-OP. `host`: this player
    /// hosted it; `partner`: the other player's name; `resume`: the host's session save (HostSession::SaveResume; the
    /// host's only); `own`: this player's own part (JSON the adapter writes and reads back: its grid, its skin, the next
    /// arena). Empty `own`: the run cannot go on, only be banked.
    /// Ascension: the run's level (the host's; 0 none): its Credits more when banked, a climbing win's next level.
    int ascension = 0;
    bool host = false;
    std::string partner;
    std::string resume;
    std::string own;
    /// The `own` before the last one (2026-11-30): a guest saves its part before the host saves its own, so when the host
    /// could not follow to the next map the guest's newest part is one arena ahead; it goes on with this one instead.
    std::string previous_own;
    /// The fight under way (card E, 2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): this player's own
    /// state of an arena, kept during its fight (the adapter's JSON: its arena, map, health and bag;
    /// RunController::RecordOnlineFight). CONTINUE plays that arena again with it when the part it goes on with is that
    /// arena's, from before it (`own`, or `previous_own` when the host's save is there), and the host goes on from its own (the
    /// host's lobby says so; the adapter's online_fight_keep.h checks it all). Kept until a newer one or forgotten. Empty: none.
    std::string fight;
    /// Achievements (rm/achievements.h): arenas 1..N of this run counted already (a replayed arena never counts again).
    int ach_counted = 0;
    /// Wanderer online (every achievement online, 2026-12-28): the last arena number whose "?" stop counted (CountOnlineStop); a
    /// stop met again after CONTINUE from the arena before it never counts twice.
    int stops_counted = 0;
    /// NIGHTMARE online (2026-12-23): made by a build whose online runs plan Nightmares with their bosses (the economy's on):
    /// a boss beaten as it is banks as its length's easy win, a Nightmare as the hard one (BankOnlineEarnings, as solo's).
    /// False: a run begun before (resumed on this build), its boss's own rule.
    bool nightmares = false;
    /// Enhanced Movement (the Enhanced Movement in runs workshop, 2026-12-23): it was in the game for one of this run's arenas on
    /// this PC: the record says so (the boards' WITH EM side) even when the run is banked in a later game without it.
    bool enhanced_movement = false;
    /// UNRANKED (the Unranked runs for mods workshop, 2026-12-24): the host picked UNRANKED for this run: its record never
    /// goes to the boards, and each PC's mods run as the player set them. Kept so a CONTINUE goes on as the same kind.
    bool unranked = false;
};

/// A day's daily run (rm/daily.h), as the profile keeps it: who it was, its best score (bonuses in), and how far that
/// attempt went. `attempts` counts the starts (one a day unless EconomyConfig::Daily::retries).
struct DailyRecord {
    std::string date;  // "2026-11-30"
    std::string character_id;
    std::string skin_id;
    std::string length_id;
    std::int64_t score = 0;
    int arenas_cleared = 0;
    int arena_count = 0;
    bool completed = false;
    bool finished = false;  // a run of that day has ended (score set); false while it goes on or was cut off
    int attempts = 0;
    // A co-op daily (DAILY FOR TWO) whose first arena is not over yet: a fault that ends it there (the connection, a start that
    // never came, a crash) gives the try back; the arena's end or a player leaving by choice closes it (desk online-3).
    bool open = false;
    // The day's kept run was UNRANKED (2026-12-24): DAILY RUN says so where today's place would be (it was never sent).
    bool unranked = false;
    bool operator==(const DailyRecord&) const = default;
};

/// A style run (rm/style.h) as the profile keeps its best: who, its points and its rank's marks (0..5: C, B, A, S, S+), and
/// how far it went.
struct StyleRecord {
    std::string character_id;
    std::string skin_id;
    std::int64_t points = 0;
    int marks = 0;
    int stages_cleared = 0;
    int stage_count = 0;
    bool completed = false;
    bool operator==(const StyleRecord&) const = default;
};

/// Ascension (rm/ascension.h), as the profile keeps it: the highest level open (0 until Uroboros Wesker is beaten), the
/// level START RUN plays at (-1: the highest open; it moves up as a new level opens), and each character's highest level
/// won in a climbing run (the select tiles' badge; characters without one are absent). `kept_curse`: the curse each player
/// (by seat) drew at a Cursed start and cleared no arena with yet: their next such run starts with the same one, so leaving
/// or dying at once never rerolls it (the Frailty Rework workshop, 2026-12-20, "It sticks until you clear an arena").
struct AscensionRecord {
    int open = 0;
    int pick = -1;
    StringMap<int> won;
    std::vector<std::string> kept_curse;
    bool operator==(const AscensionRecord&) const = default;
};

/// Achievements (rm/achievements.h), as the profile keeps the PC-counted ones: the lifetime counters the other stats do
/// not hold, each achievement's tier earned and when, the ones not looked at yet (NEW), the three pinned to the profile
/// card, the looks worn from them (LocalLook ids, "" none) and whether the card about past runs was shown.
struct AchievementMark {
    int tier = 0;
    std::string at;  // when the tier was earned ("2026-12-10" or a full time; "" unknown)
    int times = 0;   // a server achievement that repeats: how many times (0: once)
    bool operator==(const AchievementMark&) const = default;
};
struct AchievementsRecord {
    StringMap<std::int64_t> counters;
    StringMap<AchievementMark> earned;
    StringSet unseen;
    std::vector<std::string> pins;
    // The achievement looks worn, slot by slot (rm/achievement_looks.h item ids; the title's and badge's may still be the
    // LocalLook ids of before, "title:<id>", read as today's): "" none
    std::string title;
    std::string badge;
    std::string plate;
    std::string colour;
    StringSet looks_seen;   // the WARDROBE's looks looked at (the rest are NEW)
    bool welcomed = false;
    int welcome_count = 0;  // how many the first evaluation found from past runs (the card's number)
    bool operator==(const AchievementsRecord&) const = default;
};

/// A gun finish a Credits crate gave (rm/crates.h; desk card shop, 2026-12-27: "every drop its own"): its finish on its gun,
/// its own pattern and wear. Kept in the WARDROBE until scrapped.
struct CrateDrop {
    std::int64_t serial = 0;  // this profile's count of drops: its key ("d<serial>")
    std::string crate;        // the crate it came from ("field")
    std::string gun;          // rm::crates::Gun id ("m92f")
    std::string finish;       // rm::crates::Finish id ("desert")
    int pattern = 1;          // 1..1000
    int wear = 0;             // 0 mint, 1 field, 2 battered
    std::string at;           // the day it dropped ("2026-12-28")
    bool operator==(const CrateDrop&) const = default;
};

/// The Credits crates (rm/crates.h), as the profile keeps them: the finishes kept, the name looks and poses owned, what is
/// worn, the free crates waiting and what gave them, how many were opened, and what is NEW.
struct CratesRecord {
    std::vector<CrateDrop> drops;       // in the order they came
    std::int64_t next_serial = 1;
    std::int64_t opened = 0;            // crates opened (each one's Ledger id "crate:<n>")
    StringSet looks;                    // the name looks owned ("cr-...")
    StringMap<std::int64_t> worn;       // gun -> the drop worn on it (its serial)
    // The name looks worn, slot by slot ("" none): over the season's and the achievements' in their slot.
    std::string plate, title, badge, colour;
    StringSet poses;                    // the taunts owned (bought, or from the Taunt Crate)
    // The stage clear's pick ("" the character's own taunt, "random" RANDOM FROM MY SET, else a taunt owned).
    std::string pose;
    // The taunts worn (the Taunts workshop, 2026-12-29): four slots, up, right, down, left ("own" OWN TAUNT, "" empty), the
    // same for every character. A profile from before it: OWN TAUNT on top and the pose it wore at the clear beside it.
    std::array<std::string, 4> taunts{"own", "", "", ""};
    int free = 0;                       // free crates waiting
    StringSet free_given;               // what gave one ("marathon:<run>", "career:<achievement>:<tier>", "week:2026-W53")
    StringSet unseen;                   // NEW: drops ("d<serial>"), looks and poses not looked at yet
    bool operator==(const CratesRecord&) const = default;
};

/// Persistent meta-progression; the only state that survives a run. Mod-owned file, never
/// the game's save.
struct Profile {
    int schema_version = kProfileSchemaVersion;
    /// Credits balance plus the applied-transaction log. Banked runs are recorded as
    /// "bank:<run_id>" (this is the banked-run-id ledger), unlocks as "unlock:<kind>:<id>".
    Ledger credits;
    StringSet unlocked_characters;
    StringSet unlocked_perks;
    StringSet unlocked_weapons;
    /// The Rogue soundtracks bought in the SHOP's MUSIC tab (configs\music.json's album ids; rm/albums.h).
    StringSet unlocked_albums;
    /// The Merchant's and announcer's voice packs bought in the SHOP's VOICES tab (configs\voices.json's pack ids;
    /// rm/voices.h). The starters are everyone's without a purchase.
    StringSet unlocked_voices;
    /// Perks chosen in the menu, per character id: at most one per category (style, supply,
    /// support); a missing style slot means the character's own starting trait.
    StringMap<std::vector<std::string>> equipped_perks;
    /// RANDOM on CHARACTERS (rm/random_pick.h): the characters X left out of its draw, and the one it drew for the last run
    /// it started (the next draw lands on someone else when it can).
    StringSet random_left_out;
    std::string random_last;
    StringSet cosmetics;  // reserved
    StringSet emotes;     // reserved
    ProfileStats stats;
    std::int64_t next_run_number = 1;
    /// The seal (the Cheaters workshop, 2026-12-17, "copy": a second count kept outside the save). Each save of the profile
    /// counts one more (RunController::SaveProfile); the adapter keeps the highest count written to disk outside the profile
    /// (the registry, by seal_id, made once). A profile behind its seal is an older one put back.
    std::string seal_id;
    std::uint64_t seal_serial = 0;
    std::optional<ActiveRunCheckpoint> active_run;
    std::optional<OnlineRunCheckpoint> online_run;
    /// The daily runs (rm/daily.h): the days played, oldest first (EconomyConfig::Daily::keep_days of them), and the best
    /// score ever with its day.
    std::vector<DailyRecord> daily;
    std::optional<DailyRecord> daily_best;
    /// DAILY FOR TWO (2026-12-20, the Online: Next Moves workshop's D1: "its own try, apart from your solo one"): the co-op
    /// daily runs, as `daily` keeps the solo ones (this player's seat's character in each), and the best.
    std::vector<DailyRecord> coop_daily;
    std::optional<DailyRecord> coop_daily_best;
    /// The style runs (rm/style.h): how many ended, and the best by points.
    std::int64_t style_runs = 0;
    std::optional<StyleRecord> style_best;
    /// The online leaderboards (rm/receipt.h): the ended runs' records that may post and have not been sent yet, oldest
    /// first, at most kOutboxMax (as JSON, SerializeReceipt's).
    std::vector<std::string> leaderboard_outbox;
    /// Ascension (rm/ascension.h).
    AscensionRecord ascension;
    /// RANKING on RUN LENGTH, DAILY RUN and STYLE RUN (the Unranked runs for mods workshop, 2026-12-24): the last pick, true
    /// UNRANKED (the next run starts unranked: Enhanced Movement and the other mods free, its record never sent).
    bool unranked_pick = false;
    /// Achievements (rm/achievements.h).
    AchievementsRecord achievements;
    /// The Credits crates (rm/crates.h; desk card shop, 2026-12-27).
    CratesRecord crates;

    [[nodiscard]] bool IsRunBanked(std::string_view run_id) const;
    /// That day's daily record; nullptr when it was not played.
    [[nodiscard]] const DailyRecord* DailyFor(std::string_view date) const;
    /// That day's co-op daily record (DAILY FOR TWO); nullptr when it was not played together.
    [[nodiscard]] const DailyRecord* CoopDailyFor(std::string_view date) const;
    [[nodiscard]] std::vector<std::string> BankedRunIds() const;
};

std::string BankTxId(std::string_view run_id);

/// Credits a run's earnings exactly once per run id (AlreadyApplied on repeats).
TxResult BankRunCredits(Profile& profile, std::string_view run_id, std::int64_t amount);

/// JSON document with a "checksum" field (FNV-1a 64 of the canonical body).
std::string SerializeProfile(const Profile& profile);

struct ParsedProfile {
    Profile profile;
    int migrated_from = -1;  // original schema version when a migration ran
};

/// Parses and validates (JSON, checksum, schema, ranges); migrates schema 0 -> 1.
Result<ParsedProfile> ParseProfile(std::string_view json_text);

enum class ProfileSource { Main, Backup, Default };
std::string_view ProfileSourceName(ProfileSource s);

struct ProfileLoadResult {
    Profile profile;
    ProfileSource source = ProfileSource::Default;
    int migrated_from = -1;
    std::vector<std::string> errors;                   // one per rejected file
    std::vector<std::filesystem::path> preserved;      // where rejected files were moved
};

/// Atomic, recoverable profile file.
///  Save: write <main>.tmp, flush to disk, copy the current main to <main>.bak if it still
///        validates, then rename tmp over main (replace-existing).
///  Load: main -> .bak -> fresh default. A file failing parse/checksum/schema validation is
///        moved to <main>.corrupt-<n> (first free n) and reported via the sink as an error.
class ProfileStore {
public:
    explicit ProfileStore(std::filesystem::path main_path, IEventSink* sink = nullptr);
    ~ProfileStore();
    ProfileStore(const ProfileStore&) = delete;
    ProfileStore& operator=(const ProfileStore&) = delete;

    ProfileLoadResult Load();
    /// Writes now (after any background save still waiting), and says how it went.
    Status Save(const Profile& profile);

    // Background saves (the user's item 12, 2026-11-24: "Save the profile in the background"; the
    // synchronous save cost the game a 4.2 ms frame). With it on, SaveInBackground serializes the
    // profile at once (a copy of it as it is now) and a worker thread writes it the way Save does
    // (.tmp, the .bak kept while valid, the rename); a newer save replaces one still waiting. Save and
    // Load wait for the worker first, so the files are written in the order asked. The worker's events
    // (ProfileSaved, a backup error) and failures come out on the caller's thread in PumpBackground.
    void SetBackground(bool on);
    [[nodiscard]] bool background() const { return worker_ != nullptr; }
    /// With background saves off: Save.
    Status SaveInBackground(const Profile& profile);
    /// Waits until every background save asked for is written.
    void Flush();
    /// Emits the finished background saves' events through the sink; returns their failures.
    std::vector<Status> PumpBackground();

    [[nodiscard]] const std::filesystem::path& main_path() const { return main_; }
    [[nodiscard]] std::filesystem::path backup_path() const;
    [[nodiscard]] std::filesystem::path temp_path() const;
    void set_sink(IEventSink* sink) { sink_ = sink; }

private:
    struct Written;
    /// Save's file work for a serialized profile. `emit`: its events now (else into `out`).
    Status WriteText(const std::string& text, std::int64_t credits, std::uint64_t serial, bool emit, Written* out);
    struct Worker;
    std::filesystem::path main_;
    IEventSink* sink_ = nullptr;
    std::unique_ptr<Worker> worker_;
};

}  // namespace rm
