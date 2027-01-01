#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/missions.h"
#include "rm/characters.h"
#include "rm/common.h"
#include "rm/economy.h"
#include "rm/receipt.h"
#include "rm/rewards.h"
#include "rm/routes.h"
#include "rm/stops.h"
#include "rm/shop.h"
#include "rm/upgrade_stats.h"
#include "rm/weapons.h"

namespace rm {

/// Run phase state machine:
///   Idle --StartRun--> Idle(run active) --BeginArena--> ArenaActive --CompleteArena-->
///   ArenaResults --ContinueToRewards--> RewardSelection --ChooseReward-->
///   Shop --LeaveShop--> RouteSelection --ChooseRoute, BeginArena--> ArenaActive ...
///   The final arena offers no reward: its ContinueToRewards goes to RunComplete. OnPlayerDied/AbandonRun: RunFailed.
///   A "?" stop (rm/stops.h): ChooseRoute onto it --> Stop --ChooseStop--> RewardSelection (a pick) or RouteSelection;
///   a fight --> RouteSelection with the route chosen (its arena on the stop's map).
///   EndRun (from RunComplete/RunFailed) banks credits and returns to Idle (no run active).
enum class Phase {
    Idle,
    ArenaActive,
    ArenaResults,
    RewardSelection,
    Shop,
    RouteSelection,
    RunComplete,
    RunFailed,
    Stop,  // a "?" stop's choice (rm/stops.h)
};
std::string_view PhaseName(Phase p);

struct KillRecord {
    double time = 0.0;
    double extra_seconds = 0.0;  // bloodhound-style window extensions
};

/// Heal the adapter should apply, as a fraction of the player's max hp.
struct HealRequest {
    double fraction_of_max = 0.0;
    std::string source;  // perk id or "shop"
    // A kill's (a perk's heal_on_kill, the build's melee kill heal, a gun's Bloodthirst): now or never, as any heal at full
    // health; RunController::DropKillHeals lets it go while the player is at full. The others (the shop's, a stop's, a perk
    // taken) wait for a hurt player.
    bool on_kill = false;
};

/// What a run starts with, rolled from the loadout point budget (see LoadoutConfig).
struct LoadoutItem {
    std::string id;
    std::string name;
    int count = 1;
    std::int64_t game_item = -1;  // the adapter's inventory item id, -1 if none
};
struct Loadout {
    std::string weapon_id;
    std::vector<LoadoutItem> items;
    std::int64_t budget = 0;
    std::int64_t spent = 0;
};

/// What a "?" stop asks the adapter to do (RunController::ConsumeStopRequests): "hurt" `fraction` of max health (never the
/// last point), "ammo_all" (ammo for every gun carried), "ammo_in_hand", "take_item" (`game_item` handed over), "notice".
struct StopRequest {
    std::string kind;
    std::string text;  // "notice": a line to show (a boss's gift)
    double fraction = 0.0;
    std::int64_t game_item = -1;
    int count = 1;
};

/// An item a perk earned; the adapter puts it in the game inventory (ConsumeItemGrants).
struct ItemGrant {
    std::int64_t game_item = -1;
    int count = 1;
    std::string source;  // perk id
    std::string weapon_instance;  // a gun of the run's: its instance (InventoryPort::GiveWeapon), "" any other grant
};

struct ArenaMetrics {
    int arena = 0;  // 1-based
    std::string route_id;
    StopArenaMods stop;       // what a "?" stop put on it (rm/stops.h)
    double time_limit = 0.0;  // a stop's ambush: it ends at this many seconds, whatever is left standing (0: none)
    // The Quartermaster's Bet (StopArenaMods::round_pay): the rounds in the team's guns and bags at the adapter's last count
    // (RunController::NoteRoundsKept; -1 never counted). Its clear pays them.
    int rounds_kept = -1;
    // The Signal Flare (StopArenaMods::hold_seconds, crate): a hold fight's ring and the seconds it has been held (the
    // adapter's, RunController::NoteHold); the arena's crate, where it landed (none: no spot for it), whether it was broken
    // open, and the class of the elite on it ("" none).
    std::optional<std::array<double, 3>> ring;
    double held = 0.0;
    std::optional<std::array<double, 3>> crate_spot;
    bool crate_taken = false;
    std::string crate_guard;
    bool cult = false;  // Los Iluminados were there (EconomyConfig::ProjectBingo::Cult): it pays their reward_mult times
    int budget = 0;
    double start_time = 0.0;
    double end_time = 0.0;
    int player_kills = 0;
    std::array<int, 4> seat_kills{};
    int budget_kills = 0;  // kills that reduced the budget (player kills, plus others if configured)
    int non_player_kills = 0;
    int duplicate_kills = 0;
    int damage_events = 0;
    double damage_taken = 0.0;
    std::array<double, 4> seat_damage_taken{};
    std::array<std::int64_t, 4> seat_supplies{};  // with own wallets: each player's part of supplies_awarded
    double hp_max_seen = 0.0;
    int deaths = 0;
    std::int64_t supplies_awarded = 0;
    std::int64_t credits_accrued = 0;
    int cheat_death_used = 0;
    int written_off = 0;  // enemies the director could not make, counted as killed (RunController::DirectorGiveUp)
    bool completed = false;
    // Played again after its fight was left (the Cheaters workshop, 2026-12-17, "leave": QUIT, RETRY, SAVE AND LEAVE, Alt+F4,
    // the Task Manager): it began with the health and ammo of the moment it was left, and no clear of it is Untouched.
    bool redone = false;
    /// The damage its clear is judged by (the rating, the Untouched bonus, a no-damage perk or contract): a redone arena's is
    /// never none.
    [[nodiscard]] double JudgedDamage() const { return redone && damage_taken <= 0.0 ? 1.0e-6 : damage_taken; }
    [[nodiscard]] bool Untouched() const { return JudgedDamage() <= 0.0; }
    /// The same for one player's own hits (online, a perk that asks for none).
    [[nodiscard]] bool SeatUntouched(int seat) const {
        return !redone && seat >= 0 && seat < static_cast<int>(seat_damage_taken.size()) && seat_damage_taken[static_cast<std::size_t>(seat)] <= 0.0;
    }
    // Score climb (rm/score.h): the team's points, the scored kills' own points (x1.0) and count, the chain, when each
    // seat was last hit (from the arena's start), whether the last kill was in melee.
    std::int64_t score = 0;
    std::int64_t worth = 0;
    int scored_kills = 0;
    int chain = 0;
    int best_chain = 0;
    double last_kill_time = -1.0e9;
    // How long the last kill keeps the chain going: its killer's (RunController::ChainSeconds, Lazy Killer's 6 s); 0: the
    // economy's rating.score.chain_seconds.
    double chain_window = 0.0;
    std::array<double, 4> seat_last_hit{};
    // When each seat's taunt last kept the chain (RunController::TauntNear; its cooldown).
    std::array<double, 4> seat_taunt_at{-1.0e9, -1.0e9, -1.0e9, -1.0e9};
    bool last_kill_melee = false;
    std::int64_t last_gain = 0;  // what the last scored kill added (the HUD's "+450")
    int gain_serial = 0;         // counts the scored kills (a new gain to show)
    // A style stage (rm/style.h; 0 seconds for any other arena): its length, its par, the gauge as it was at its last
    // change and when, the last kills' kinds, the highest letter it reached. `score` holds its points.
    double style_seconds = 0.0;
    std::int64_t style_par = 0;
    double style_gauge = 0.0;
    double style_gauge_at = 0.0;
    std::vector<std::string> style_recent;
    int style_peak = 0;
    // The stage's end screen (the user's Stage Clear Screen page, 2026-12-01): the player's kills in melee, the hits taken
    // (damage over 0), and a style stage's big kills (KillGain's) and its kills and points at each letter (D..S).
    int melee_kills = 0;
    int hits = 0;
    int big_kills = 0;
    std::array<int, 5> style_letter_kills{};
    std::array<std::int64_t, 5> style_letter_points{};
    // A style stage's 20-second missions (rm/missions.h), each seat's own.
    std::array<MissionState, 4> missions{};
    // Bonus Time (rm/missions.h BonusTimeConfig). A normal arena's card (one at a time, both players' kills count) and the
    // seat that picked it up; the cards given, done and missed; the Naira the done ones paid each seat (at once, as the
    // card says it) and the last one's; what they owe each seat at the clear (a rarity on the next reward: both players').
    // Two players: the cards picked up while one runs wait in `bonus_next`, drawn when they are picked up (the HUD's "Next:").
    struct BonusNext {
        int seat = 0;  // who picked it up
        std::string mission;
        std::string name;
        std::string category;
    };
    MissionState bonus;
    std::vector<BonusNext> bonus_next;
    int bonus_owner = 0;
    int bonus_given = 0;
    int bonus_done = 0;
    int bonus_missed = 0;
    std::array<std::int64_t, 4> bonus_naira{};
    std::int64_t bonus_last_naira = 0;
    int bonus_last_seat = 0;  // the active seat when CreditTeam paid this card
    std::array<std::int64_t, 4> bonus_credits{};  // each wallet's share across all cards
    std::array<bool, 4> bonus_tier{};
    bool bonus_cursed = false;  // a missed card already made the next arena harder (once an arena)
    int bonus_waiting = -1;     // a boss's arena: the seat whose card starts once the boss is out (-1: none)
    double bonus_ticked_at = -1.0;  // the last BonusTick: a boss card's clock waits while the boss cannot be hurt
    // A style stage's clock: the seconds it gained (the cap's), the last change (+30, +15, -5) and a count of them (the
    // HUD's flash), the seconds over the cap (worth points at the run's end).
    double style_added = 0.0;
    double clock_change = 0.0;
    int clock_serial = 0;
    double spare_seconds = 0.0;

    /// The last kill's chain window (chain_window), else `fallback` (the economy's chain_seconds).
    [[nodiscard]] double ChainWindow(double fallback) const { return chain_window > 0.0 ? chain_window : fallback; }
};

/// How an arena ended (RunController::CompleteArena): cleared (or a style stage's time up), or cut short by the player's
/// END THIS ARENA (the kills paid, nothing for the clear).
enum class ArenaEnd { Cleared, Cut };

struct ArenaResult {
    int arena = 0;
    std::string route_id;
    bool cut = false;  // ended by END THIS ARENA (ArenaEnd::Cut)
    // A "?" stop taken in place of this arena (rm/stops.h): its id, its title and the choice made; no fight, no score.
    std::string stop_id;
    std::string stop_title;
    std::string stop_choice;
    double time_seconds = 0.0;
    int kills = 0;
    double damage_taken = 0.0;
    bool no_damage = true;
    int deaths = 0;
    Rating rating = Rating::C;
    std::int64_t supplies_awarded = 0;
    std::array<std::int64_t, 4> seat_supplies{};  // ArenaMetrics::seat_supplies
    std::int64_t credits_accrued = 0;
    std::string arena_name;  // the maps.json name of the map it was played on, empty when unknown
    bool boss = false;       // a boss arena
    bool redone = false;     // played again after its fight was left (ArenaMetrics::redone): the boards show it
    // Score climb: the final score (bonuses in), S+, the bonuses and the par it was graded on.
    std::int64_t score = 0;
    bool plus = false;
    std::int64_t bonus_untouched = 0, bonus_quick = 0, bonus_finisher = 0;
    std::int64_t score_par = 0;
    // A style stage (rm/style.h): `score` its points and `score_par` its par; its rank's marks (0..5) and the highest letter
    // its gauge reached (0 D .. 4 S).
    bool style = false;
    int style_marks = 0;
    int style_peak = 0;
    // The stage's end screen (2026-12-01): its kills in melee, hits taken, best chain, the marks its points passed
    // (0..5, before a death's cap), and a style stage's big kills and kills and points at each letter.
    int melee_kills = 0;
    int hits = 0;
    int best_chain = 0;
    int score_marks = 0;
    int big_kills = 0;
    std::array<int, 5> letter_kills{};
    std::array<std::int64_t, 5> letter_points{};
    // Its missions (rm/missions.h), every seat's together: given, done and what they paid.
    int missions_given = 0;
    int missions_done = 0;
    std::int64_t mission_points = 0;
    // Bonus Time (rm/missions.h BonusTimeConfig): a normal arena's cards given, done and missed, the score their share of the
    // par added and the Naira they paid (every seat's); a style stage's seconds gained.
    int bonus_given = 0;
    int bonus_done = 0;
    int bonus_missed = 0;
    std::int64_t bonus_points = 0;
    std::int64_t bonus_naira = 0;
    std::array<std::int64_t, 4> bonus_credits{};
    double style_added = 0.0;
    // A stop's contract on this arena (The Bounty Board; bug report 2026-12-11, "Betting Event has no follow up": the stage's
    // end never said whether it paid): its kind ("melee", "no_hit"; empty none), its target, met or not (never on an arena
    // cut short), what it paid (Naira, and the pick's rarity in place of the usual reward) and the deposit a failure lost.
    std::string contract;
    int contract_target = 0;
    bool contract_done = false;
    std::int64_t contract_naira = 0;
    std::string contract_reward;
    std::int64_t contract_deposit = 0;
    // The Quartermaster's Bet on this arena (StopArenaMods::round_pay; 0: none): what a round paid, the rounds counted at the
    // clear (-1 never counted), what they paid (nothing for an arena cut short), and whether herbs were off too.
    std::int64_t round_pay = 0;
    int rounds_kept = -1;
    std::int64_t rounds_naira = 0;
    bool no_herb_drops = false;
    // A stop's weapons rule on this arena (Wesker's Test, StopArenaMods::weapons): the rule ("knife", "handguns"; empty none),
    // the stop's id, whether the clear met it (not an arena ended early from the RUN card) and what it paid.
    std::string rule;
    std::string rule_stop;
    bool rule_done = false;
    std::int64_t rule_naira = 0;
    std::string rule_perk;
    // The Signal Flare on this arena: a hold fight's clock and the seconds its ring was held (0: none); a crate, and
    // whether it was broken open (its pick comes after the reward).
    double hold_seconds = 0.0;
    double held = 0.0;
    bool crate = false;
    bool crate_taken = false;
    // A Nightmare boss's arena (rm/nightmare.h): its name ("Nightmare Jill"; empty: none), and on the run's last arena the
    // Credits it added.
    std::string nightmare;
    std::int64_t nightmare_credits = 0;
    std::array<std::int64_t, 4> seat_deposits{};  // carried from the stop for the clear and its resume
};

/// A box a style stage gave (rm/style.h): its tier (0 the worst of EconomyConfig::Style::tiers), that tier's rarity, and
/// its loot, every one of it the player's (RunController::TakeStyleBoxes).
struct StyleBox {
    int tier = 0;
    Rarity rarity = Rarity::Common;
    std::vector<RewardChoice> loot;
};

/// What a run's first win over a ladder boss opened (EconomyConfig::Ladder), for its results.
struct LadderUnlock {
    enum class Kind {
        HardBoss,  // the length's hard boss is now a choice at its arena
        Nightmare, // the length's arena has a Nightmare boss as its second option from now on (rm/nightmare.h)
        Length,    // a length opened
        Finale,    // the length that opened can go on to the finale (its run beating the needs_hard bosses)
        Exotic,    // guns can be refined to Exotic now (economy refine.exotic_unlocked_by beaten)
        Ascension, // an Ascension level opened (`level`: Uroboros Wesker beaten opens 1, a climbing win the next)
    };
    Kind kind = Kind::HardBoss;
    std::string length_id;  // the length it concerns
    int arenas = 0;         // that length's arenas (without the finale)
    int boss = -1;          // the boss map it brings: the hard boss, the length's easy boss, the finale's
    int level = 0;          // Ascension: the level that opened
};

struct RunSummary {
    std::string run_id;
    std::string character_id;
    std::uint64_t seed = 0;
    bool completed = false;
    std::string end_reason;  // "complete", "died", "abandoned", "interrupted"
    int arenas_cleared = 0;
    int arena_count = 0;
    std::int64_t total_kills = 0;
    std::int64_t supplies_earned = 0;
    std::int64_t supplies_spent = 0;
    std::int64_t credits_pending = 0;
    std::int64_t credits_banked = 0;
    // A Nightmare beaten at an online run's last arena (2026-12-28, "Online: the next batch"): the Credits it added to
    // credits_pending (the run's times last_credits_mult, as solo's ArenaResult::nightmare_credits; BankOnlineEarnings).
    std::int64_t nightmare_credits = 0;
    bool already_banked = false;  // EndRun called again / ledger already had this run
    // Free Credits crates this run's end gave (rm/crates.h, qp-free: a Marathon won, the week's first daily): its screen says so.
    int free_crates = 0;
    std::vector<ArenaResult> arenas;
    StringMap<int> perks;
    // For the run's results screen.
    std::string skin_id;
    double time_seconds = 0.0;    // time spent in arenas, the one a failed run ended in included
    int previous_best_arena = 0;  // the profile's record before this run was banked
    std::vector<std::string> unlocked;  // characters and skins whose challenge this run met
    std::vector<LadderUnlock> ladder_unlocks;  // what the run's boss wins opened, in ladder order
    std::string final_arena;  // the map the run ended on (where the player died), empty when unknown
    bool endless = false;     // the endless length's run (no last arena: arena_count is its map's)
    std::string length_id;    // its ladder length ("" without the ladder)
    // Ascension (rm/ascension.h): the level it played at (0: none), and the level its win opened (0: none).
    int ascension = 0;
    int ascension_opened = 0;
    // Every run's score (the online leaderboards, rm/receipt.h): its arenas' scores and the points of the arena it ended in,
    // as a daily's and a style run's are counted; that unfinished arena's points, kills and time.
    std::int64_t run_score = 0;
    bool unfinished = false;
    // The Cheaters workshop (2026-12-17): fights left and played again, an older save put back (the seal), changed rule files
    // (the run pays Credits, never a board), and a trainer's marks (each kind's count). RunState's, at the run's end.
    int redos = 0;
    bool unfinished_redone = false;  // the arena it ended in was one played again
    bool save_mismatch = false;
    bool rules_changed = false;
    std::map<std::string, int> marks;
    bool enhanced_movement = false;  // played with Enhanced Movement in the game (RunState::enhanced_movement)
    bool unranked = false;           // an UNRANKED run (RunState::unranked): its record stays off the boards
    int random_seats = 0;  // RANDOM drew these seats' characters (RunState::random_seats)
    std::int64_t unfinished_points = 0;
    int unfinished_kills = 0;
    double unfinished_seconds = 0.0;
    // Its record for the boards, why it may not post ("" when it may), and whether it went in the profile's outbox.
    RunReceipt receipt;
    std::string receipt_refusal;
    bool receipt_queued = false;
    // A daily run (rm/daily.h): its day, its score (the arenas' scores and the points of the one it ended in), the day's
    // best before it and the best ever before it (0: none).
    std::string daily_date;
    std::int64_t daily_score = 0;
    std::int64_t daily_day_best_before = 0;
    std::int64_t daily_best_before = 0;
    // A style run (rm/style.h): its points (the stages' and those of the one it ended in), its par (the stages', each one
    // not played at the played ones' average), the rank's marks (0..5), and the best run's points before it (0: none).
    bool style = false;
    std::int64_t style_points = 0;
    std::int64_t style_par = 0;
    int style_marks = 0;
    std::int64_t style_best_before = 0;
};

/// Stats a run gains as it goes (a build's melee_kill_stats): additive fractions.
struct RunStats {
    double damage = 0.0;      // outgoing damage
    double defense = 0.0;     // less incoming damage
    double max_health = 0.0;  // maximum health (the adapter scales it)
    double crit = 0.0;        // crit chance
    double move_speed = 0.0;  // movement speed (the adapter plays the walk and run that much faster)
    double heal = 0.0;        // healing items heal more
    double supplies = 0.0;    // supplies gained
    int gains = 0;
    [[nodiscard]] double Get(std::string_view stat) const;
    double* Field(std::string_view stat);
};

/// The build's specials (slot 0 the special, 1 special_2, 2 and 3 special_3 and special_4): when each is usable again, the
/// cooldown its last use started (scaled per move), the arena of its last use (0 = never).
/// active_until: its move plays until then (the adapter's own estimate, or when it said the move was over), and its
/// recharge (`cooldown`) runs from that end (the user, 2026-11-30: "weird cooldowns for skills taking into account the
/// animations").
struct SpecialUse {
    double ready_at = 0.0;
    double active_until = 0.0;
    double cooldown = 0.0;
    int used_arena = 0;
    int uses = 0;
    /// A skill's charge (SkillCharge, the Character Skills workshop 2026-12-10): the counted kinds' charges held, and the
    /// way to the next one (kills counted, the streak's kills, or the share of health lost); the streak's last kill. They
    /// carry from arena to arena and are saved with the run.
    int charges = 0;
    double fill = 0.0;
    double last_kill_at = -1.0;
    /// A "charges" skill (SkillCharge, Battle Suit Jill's slide): when its next charge is back (-1: none on its way, it is full).
    /// Not saved: each arena begins with it full.
    double charge_at = -1.0;
    /// The shop's levels bought for this move (R7; every move its own since the Skills Upgrade workshop, 2026-12-27): 0 is
    /// Lv 1, 1 Lv 2 (its trick, and it charges faster), 2 Lv 3 (its trick, and it hits harder).
    int level = 0;
    /// A free second use until then (Excella's encore and Krauser's second drive at Lv 3; -1 none). Not saved.
    double encore_until = -1.0;
};

/// Where a curse a player holds came from, and the arena it was first fought in (the Curse HUD Notification workshop,
/// 2026-12-20, brody's "a small blurb ... with the description of the curse you have at the start of the run"): the HUD's
/// card names it at the start of that arena (its head says where it came from), then a small tag keeps it in sight.
struct CurseNote {
    std::string source;  // "ascension" (Cursed start), "stop" (a "?" stop's), "route" (a route's) or "dev" (a tester's)
    int arena = 0;       // the arena (arena_index) it was first fought in; 0: not yet
};

/// One player's own part of a run (M10, local co-op, 2026-11-17). RunState's fields of these names
/// hold the active seat's (RunController::ActivateSeat); the other seats wait in RunState::seats.
/// What is not here (the seed, the run map, the route, supplies, keys, chests, the arenas'
/// metrics) is the players' together. SwapSeat below exchanges every field listed here.
struct PlayerSeat {
    std::string character_id;
    std::string skin_id;
    CharacterDef character;
    Loadout loadout;
    std::vector<ItemGrant> item_grants;
    StringMap<int> perk_kill_counts;
    RunStats stats;
    double invulnerable_until = -1.0;
    double damage_buff = 0.0;
    double damage_buff_until = -1.0;
    std::array<SpecialUse, kSpecialSlots> specials{};
    StringMap<int> perks;
    StringMap<CurseNote> curse_notes;
    std::vector<WeaponInstance> weapons;
    int reroll_tokens = 0;
    int cheat_death_used_total = 0;
    std::vector<RewardChoice> reward_offer;
    double reward_rarity_shift = 0.0;
    int reward_rank_marks = -1;  // the arena's rank on its offer (OfferContext::rank_marks; rerolls too)
    bool reward_refine_sure = false;
    bool reward_chosen = false;
    std::vector<ShopOffer> shop_offers;
    int free_shop_rerolls = 0;
    int shop_restocks = 0;
    int shop_generation = 0;
    std::vector<KillRecord> kill_records;
    StringMap<int> weapon_hits;
    int arena_element = -1;
    std::optional<double> last_melee_time;
    std::optional<double> last_cheat_death;  // when a perk last kept the player standing, and which (ActivePerks); not saved
    std::string last_cheat_source;
    std::optional<double> player_hp;
    std::optional<double> player_hp_max;
    std::vector<HealRequest> heal_requests;
    std::vector<std::string> carried_charms;
    int charm_chests = 0;
    int charm_stacks = 0;
    SpecialUse transform_use{};
    SpecialUse transform_attack_use{};
    std::array<SpecialUse, kFormSlots> form_uses{};
    double transformed_until = -1.0;
    double transform_started_at = -1.0;
    double stacks_held_until = -1.0;
    int unhurt_kills = 0;
    double lady_death_until = -1.0;
    int basket_stacks = 0;
    bool survivor_used = false;
    double surge_until = -1.0;
    double surge_started = -1.0;
    double surge_most_until = -1.0;
    double surge_heal = 0.0;
    int sure_crits = 0;
    double sure_crit_mult = 0.0;
    double execute_until = -1.0;
    double execute_below = 0.0;
    double execute_most_until = -1.0;
    double no_reaction_until = -1.0;
    int craft_kills = 0;
    int craft_next = 0;
    std::string starting_gun_replaced_by;
    int overcharge_kills = 0;
    bool overcharged = false;
    int arrows_owed = 0;
    // With RunState::own_wallets: this player's own Naira, what it earned and spent. Else the run's is the players' together.
    Ledger supplies;
    std::int64_t supplies_earned = 0;
    std::int64_t supplies_spent = 0;
};

/// What a run's FEATS and SECRETS read (rm/achievements.h; RunController's achievements part), the team's in local co-op.
/// Not saved with a resume point: a run that went on from one has `resumed` (what came before it is not known).
struct AchievementTrack {
    bool hit = false;            // a player took damage
    bool other_kill = false;     // a kill with a gun that is no handgun, or a blast
    int handgun_kills = 0;
    int heals = 0;               // healing items used
    bool bought = false;         // something bought in the shop
    bool resumed = false;
    // The arena now (reset as it begins): the blast going on (its kills, when its first came) and the most one made, and
    // the hits its boss took (with the knife, with anything else).
    int blast = 0;
    double blast_at = -1.0;
    int best_blast = 0;
    bool boss_knife_hit = false;
    bool boss_other_hit = false;
    double clear_hp = -1.0;      // the player's health share at the clear (NoteClearHealth; -1 not told)
    void ResetArena() {
        blast = 0;
        blast_at = -1.0;
        best_blast = 0;
        boss_knife_hit = false;
        boss_other_hit = false;
        clear_hp = -1.0;
    }
};

/// Complete temporary state of one run. Rebuilt from scratch by StartRun.
struct RunState {
    bool active = false;
    std::string run_id;
    std::uint64_t seed = 0;
    std::string character_id;
    std::string skin_id;
    std::string length_id;   // the ladder length (EconomyConfig::Ladder; empty without one)
    std::string daily_date;  // a daily run's day ("2026-11-30", rm/daily.h); empty for any other run
    bool style = false;      // a style run (rm/style.h): timed stages, the style gauge, boxes for rewards, no Credits
    // Ascension (rm/ascension.h): the level this run plays at (0: none), and the level its win opened (0: none).
    int ascension = 0;
    int ascension_opened = 0;
    // A style run's boxes the last stage gave (RewardSelection, until RunController::TakeStyleBoxes), the roulette's slots
    // they came from (tier indices; empty at S+) and the slot each spin stopped on.
    std::vector<StyleBox> style_boxes;
    std::vector<int> style_wheel;
    std::vector<int> style_spins;
    std::vector<std::string> bosses_beaten_new;  // ladder keys this run beat for the first time
    std::vector<std::string> ladder_beaten;      // ladder keys this run beat ("short:hard"): the finale's needs_hard
    // Its boss arenas were planned as a simple boss and a Nightmare (rm/nightmare.h): a Nightmare beaten is the length's
    // ":hard", any other boss its ":easy". False: as before them (an online run, a run saved by an older version), by boss.
    bool nightmares = false;
    CharacterDef character;  // the character with the skin applied
    Loadout loadout;
    std::vector<ItemGrant> item_grants;  // earned, not yet handed to the adapter
    StringMap<int> perk_kill_counts;     // counted kills per perk, for every_kills
    int chests_opened = 0;
    int keys = 0;               // chest keys held (economy keys)
    RunStats stats;
    double invulnerable_until = -1.0;  // a build's heal or dash: no damage taken until then
    double damage_buff = 0.0;          // a build's heal: extra outgoing damage until damage_buff_until
    double damage_buff_until = -1.0;
    using SpecialUse = rm::SpecialUse;
    std::array<SpecialUse, kSpecialSlots> specials{};
    Phase phase = Phase::Idle;
    int arena_index = 0;  // arenas begun so far; the current arena number while active
    int arena_count = 3;
    std::string route_id;
    bool route_chosen = false;
    RunMap run_map;
    int map_layer = 0;  // the run map node of the current arena, or of the next once chosen
    int map_node = 0;

    // Each player's own Naira (online since 2026-12-21, the "same run as solo" workshop's M1 "give": what the team earns is split
    // as it is earned, RunController::CreditTeam); off: one purse for the players together, `supplies` below.
    bool own_wallets = false;
    Ledger supplies;
    std::int64_t supplies_earned = 0;
    std::int64_t supplies_spent = 0;
    std::int64_t credits_pending = 0;

    StringMap<int> perks;  // perk id -> stacks
    StringMap<CurseNote> curse_notes;  // each curse in perks: where it came from, the arena it was first fought in
    std::vector<WeaponInstance> weapons;
    int next_weapon_serial = 1;
    int reroll_tokens = 0;
    int cheat_death_used_total = 0;

    std::vector<ArenaMetrics> arenas;
    std::vector<ArenaResult> results;

    std::vector<RewardChoice> reward_offer;
    double reward_rarity_shift = 0.0;
    int reward_rank_marks = -1;  // the arena's rank on its offer (OfferContext::rank_marks; rerolls too)
    bool reward_refine_sure = false;  // the arena's rating guarantees a refine among the rewards (rerolls too)
    bool reward_chosen = false;
    std::vector<ShopOffer> shop_offers;
    int free_shop_rerolls = 0;  // left in this shop visit (the skin build's)
    int shop_restocks = 0;      // NEW STOCK bought in this shop visit
    int shop_generation = 0;    // stock rerolled this visit (keeps purchase transaction ids unique)
    std::vector<RouteChoice> route_choices;

    // Combat bookkeeping (reset per arena).
    // "?" stops (rm/stops.h): the stop met now (Phase::Stop), every one met this run, what the next arena gets, the flags
    // remembered choices left, the next pick's choices, a pick that came from a stop (no shop after it), the last outcome's
    // line, and what the adapter has to do.
    std::string stop_id;
    std::vector<std::string> stops_met;
    StopArenaMods stop_next;
    StringSet stop_flags;
    int next_reward_choices = 0;
    bool stop_pick = false;
    // The Signal Flare's crate (StopsConfig::crate), by seat (bit 1 << seat): the seats still owed its pick (a crate broken
    // open in the arena: after their reward), and those whose offer now is its pick (no reroll; a run-only perk allowed).
    int crate_owed = 0;
    int crate_picking = 0;
    // A Nightmare boss beaten (rm/nightmare.h): the same for its pick of run-only perks, after the reward and any crate.
    int nightmare_owed = 0;
    int nightmare_picking = 0;
    std::string stop_result;
    // The last choice's roll (its chance, 1 for a sure one; won or lost): the adapter's reveal plays it. Not saved, as stop_result.
    double stop_chance = 1.0;
    bool stop_won = true;
    int stop_serial = 0;  // counts the choices made (a new reveal)
    std::vector<StopRequest> stop_requests;
    // A stop's loan (Irving's Loan, StopLoan): its terms while it is owed (`loan.due` > 0), `loan.arenas` counting down the
    // arenas cleared since it was taken; the shop after the last of them takes it. Unpaid: `loan.due` 0 and
    // `loan_collectors` the arenas the lender's men still break into (`loan.lender`'s).
    StopLoan loan;
    int loan_collectors = 0;
    // A loan taken back (RunController::CollectLoan), by seat (bit 1 << seat) until the next arena begins: the seats whose
    // share the shop took, and those short of it (every Naira gone). With own wallets each player pays their own at their own
    // shop (RunController::LoanEach); else the one purse pays for all at once. Each PC's notice online (the intermission view).
    int loan_settled = 0;
    int loan_short = 0;

    std::vector<KillRecord> kill_records;
    StringMap<int> weapon_hits;  // hits per weapon instance this run (Chain Lightning's every N-th)
    int arena_element = -1;      // the build's random element this arena (rm::Element; -1 none)
    std::optional<double> last_melee_time;
    std::optional<double> last_cheat_death;  // when a perk last kept the player standing, and which (ActivePerks); not saved
    std::string last_cheat_source;
    std::optional<double> player_hp;
    std::optional<double> player_hp_max;
    StringSet seen_enemy_ids;
    std::int64_t hits_computed = 0;
    bool clamp_logged = false;  // first clamped hit per arena is always logged

    std::vector<HealRequest> heal_requests;
    // Charms (CharmDef): the ones the player carries now (the adapter's report), chests opened while one
    // with chest_weapon_every was carried, and the kill stacks one with kill_stack_stats holds.
    std::vector<std::string> carried_charms;
    int charm_chests = 0;
    int charm_stacks = 0;
    // A charm's transformation (CharmTransform): its cooldown (ready_at counts from its end), its attack's, and
    // until when it lasts.
    SpecialUse transform_use{};
    SpecialUse transform_attack_use{};
    // Its own moves' recharges (CharmTransform::moves), by button.
    std::array<SpecialUse, kFormSlots> form_uses{};
    double transformed_until = -1.0;
    // When it began (kills feed it up to its longest from then: CharmTransform::longest_seconds); online, a guest's as the
    // host mirrors it (MirrorTransformation).
    double transform_started_at = -1.0;
    // No kill stacks until then: the seat's player (an online guest) is transformed on its own machine
    // (RunController::MirrorTransformation).
    double stacks_held_until = -1.0;
    // Only the unfinished kill count carries over to another arena.
    int unhurt_kills = 0;
    double lady_death_until = -1.0;
    int basket_stacks = 0;
    bool survivor_used = false;
    // G-Virus Surge (the Sherry surge rework, 2026-12-27): until surge_until each of the seat's kills heals it surge_heal of its
    // health (a HealRequest "g_surge") and nothing makes it flinch. It began at surge_started; from Lv 2 each kill in it adds a
    // second, up to surge_most_until (-1: none). Not saved: an arena's.
    double surge_until = -1.0;
    double surge_started = -1.0;
    double surge_most_until = -1.0;
    double surge_heal = 0.0;
    // A perfect dodge's (Classic Jill): the next shots that are sure to crit, and until when a hit has no reaction.
    int sure_crits = 0;
    // Leon's Lucky Break (2026-12-10): those sure crits' multiplier (0: the economy's own).
    double sure_crit_mult = 0.0;
    // Ada's Assassin's Mark (2026-12-10): until then a gun hit on an enemy under execute_below of its health kills it.
    double execute_until = -1.0;
    double execute_below = 0.0;
    // ... at Lv 3 each kill in it adds a second to it, up to then (the Skills Upgrade workshop, 2026-12-27).
    double execute_most_until = -1.0;
    double no_reaction_until = -1.0;
    // A crafting charm's (CharmDef::craft_every_kills): kills while carried, and the next item of its list.
    int craft_kills = 0;
    int craft_next = 0;
    // A supply perk's gun that took the starting gun's place (RunController::StartingGunReplacedBy).
    std::string starting_gun_replaced_by;
    // Overcharge (SkinBuild::overcharge): kills toward the next charge, and the next gun hit charged.
    int overcharge_kills = 0;
    bool overcharged = false;
    // Krauser's arrows (SkinBuild::bow_arrows) earned by melee kills and clears, not yet put on the bow by the adapter
    // (RunController::ConsumeArrows).
    int arrows_owed = 0;
    std::string end_reason;
    AchievementTrack ach;
    // How many times the run went on from a resume point (RunController::ResumeRun). A resume between arenas draws its
    // streams anew by it: what a reroll or the next shop draws after it is never what an earlier one drew.
    int resumes = 0;
    // The Cheaters workshop (2026-12-17). A fight left (ActiveRunCheckpoint::fight_arena) and played again: their count, and the
    // arena (1-based) the last one was, which BeginArena marks redone. The seal said an older save was put back (the run plays
    // on, off the boards); the rule files were not the shipped ones at some point of it (Credits, never a board); a trainer's
    // marks seen during it, each kind's count (RunController::NoteMark; the server holds such a run for a look).
    int redos = 0;
    int redo_arena = 0;
    // That arena goes on from the fight's own state (the health and grid of when it was left): its start's supply drop, a
    // stop's gift and a gun back each arena are in it already, not given again. False: from its start state (left before the
    // fight's state was kept), its start's things given as at any start.
    bool redo_carried = false;
    bool save_mismatch = false;
    bool rules_changed = false;
    std::map<std::string, int> marks;
    // Enhanced Movement was in the game at some point of it (the Enhanced Movement in runs workshop, 2026-12-23: limited in runs,
    // and its runs on a board of their own, WITH EM / WITHOUT EM). Its record says so (RunReceipt::enhanced_movement).
    bool enhanced_movement = false;
    // UNRANKED (the Unranked runs for mods workshop, 2026-12-24): picked on RUN LENGTH, DAILY RUN or STYLE RUN before it
    // began and fixed for the whole run (CONTINUE RUN keeps it). Its mods run as the player set them; its record never goes
    // in the outbox (ReceiptRefusal "unranked"). It still pays Credits, unlocks, STATISTICS and this PC's achievements.
    bool unranked = false;
    // RANDOM (rm/random_pick.h): the seats whose character was drawn at random, hidden until the run began (bit i: seat i;
    // 0 none). The run's end shows it; a won run counts for ROLL THE DICE and WHEEL OF FORTUNE.
    int random_seats = 0;

    // M10 local co-op. One player: `seats` is empty. Two or more: seats[i] holds seat i's own
    // state (PlayerSeat) while another seat is active; the active seat's entry is empty, its state
    // being in the fields above. seat_status is every seat's, whichever is active.
    struct SeatStatus {
        bool down = false;       // at 0 health this arena (back in the next one)
        bool revive = false;     // came back at an arena's start: the adapter sets its health
        bool shop_done = false;  // left this shop visit
    };
    std::vector<PlayerSeat> seats;
    std::vector<SeatStatus> seat_status;
    int active_seat = 0;
};

/// Exchanges a seat's own state (PlayerSeat's fields) between the run's fields and `seat`.
inline void SwapSeat(RunState& run, PlayerSeat& seat) {
    using std::swap;
    swap(run.character_id, seat.character_id);
    swap(run.skin_id, seat.skin_id);
    swap(run.character, seat.character);
    swap(run.loadout, seat.loadout);
    swap(run.item_grants, seat.item_grants);
    swap(run.perk_kill_counts, seat.perk_kill_counts);
    swap(run.stats, seat.stats);
    swap(run.invulnerable_until, seat.invulnerable_until);
    swap(run.damage_buff, seat.damage_buff);
    swap(run.damage_buff_until, seat.damage_buff_until);
    swap(run.specials, seat.specials);
    swap(run.perks, seat.perks);
    swap(run.curse_notes, seat.curse_notes);
    swap(run.weapons, seat.weapons);
    swap(run.reroll_tokens, seat.reroll_tokens);
    swap(run.cheat_death_used_total, seat.cheat_death_used_total);
    swap(run.reward_offer, seat.reward_offer);
    swap(run.reward_rarity_shift, seat.reward_rarity_shift);
    swap(run.reward_rank_marks, seat.reward_rank_marks);
    swap(run.reward_refine_sure, seat.reward_refine_sure);
    swap(run.reward_chosen, seat.reward_chosen);
    swap(run.shop_offers, seat.shop_offers);
    swap(run.free_shop_rerolls, seat.free_shop_rerolls);
    swap(run.shop_restocks, seat.shop_restocks);
    swap(run.shop_generation, seat.shop_generation);
    swap(run.kill_records, seat.kill_records);
    swap(run.weapon_hits, seat.weapon_hits);
    swap(run.arena_element, seat.arena_element);
    swap(run.last_melee_time, seat.last_melee_time);
    swap(run.last_cheat_death, seat.last_cheat_death);
    swap(run.last_cheat_source, seat.last_cheat_source);
    swap(run.player_hp, seat.player_hp);
    swap(run.player_hp_max, seat.player_hp_max);
    swap(run.heal_requests, seat.heal_requests);
    swap(run.carried_charms, seat.carried_charms);
    swap(run.charm_chests, seat.charm_chests);
    swap(run.charm_stacks, seat.charm_stacks);
    swap(run.transform_use, seat.transform_use);
    swap(run.transform_attack_use, seat.transform_attack_use);
    swap(run.form_uses, seat.form_uses);
    swap(run.transformed_until, seat.transformed_until);
    swap(run.transform_started_at, seat.transform_started_at);
    swap(run.stacks_held_until, seat.stacks_held_until);
    swap(run.unhurt_kills, seat.unhurt_kills);
    swap(run.lady_death_until, seat.lady_death_until);
    swap(run.basket_stacks, seat.basket_stacks);
    swap(run.survivor_used, seat.survivor_used);
    swap(run.surge_until, seat.surge_until);
    swap(run.surge_started, seat.surge_started);
    swap(run.surge_most_until, seat.surge_most_until);
    swap(run.surge_heal, seat.surge_heal);
    swap(run.sure_crits, seat.sure_crits);
    swap(run.sure_crit_mult, seat.sure_crit_mult);
    swap(run.execute_until, seat.execute_until);
    swap(run.execute_below, seat.execute_below);
    swap(run.execute_most_until, seat.execute_most_until);
    swap(run.no_reaction_until, seat.no_reaction_until);
    swap(run.craft_kills, seat.craft_kills);
    swap(run.craft_next, seat.craft_next);
    swap(run.starting_gun_replaced_by, seat.starting_gun_replaced_by);
    swap(run.overcharge_kills, seat.overcharge_kills);
    swap(run.overcharged, seat.overcharged);
    swap(run.arrows_owed, seat.arrows_owed);
    if (run.own_wallets) {
        swap(run.supplies, seat.supplies);
        swap(run.supplies_earned, seat.supplies_earned);
        swap(run.supplies_spent, seat.supplies_spent);
    }
}

/// What `seat` has to spend, has earned and has spent: its own with own wallets, else the players' one purse.
struct Purse {
    std::int64_t balance = 0;
    std::int64_t earned = 0;
    std::int64_t spent = 0;
};
inline Purse PurseOf(const RunState& run, int seat) {
    if (run.own_wallets && seat != run.active_seat && seat >= 0 && static_cast<std::size_t>(seat) < run.seats.size()) {
        const PlayerSeat& s = run.seats[static_cast<std::size_t>(seat)];
        return {s.supplies.balance(), s.supplies_earned, s.supplies_spent};
    }
    return {run.supplies.balance(), run.supplies_earned, run.supplies_spent};
}

struct PerkView {
    std::string id;
    std::string name;
    std::string category;
    std::string rarity;
    int stacks = 0;
};

struct WeaponView {
    std::string instance_id;
    std::string base_id;
    std::string name;
    std::string rarity;
    int level = 1;
    std::vector<std::string> affixes;  // DescribeAffix lines
    double level_bonus = 0.0;          // damage its level adds (0.3 = +30 percent)
    double base_mult = 1.0;            // the gun's own damage factor (weapons.json base_damage_mult)
    std::string named_id;              // a named gun's id (weapons.json "named"), "" for any other
};

struct OfferView {
    std::string kind;    // "perk" | "weapon" | "supplies" | "heal" | "reroll" | "upgrade" | "route"
    std::string id;      // perk id / weapon base id / route id / instance id
    std::string title;
    std::string detail;
    std::string rarity;
    std::int64_t price = 0;
    bool purchased = false;
    int tier = 0;       // routes: difficulty tier
    bool boss = false;  // routes: a boss arena (titled with the boss)
    int map_key = -1;   // routes: the arena's map (its stage number), -1 unknown
    std::string look;   // routes: its look's name ("Night"), empty: the map as it is
    bool restricted = false;  // shop weapon the skin's build cannot use (not for sale)
    std::int64_t game_item = -1;  // resolved catalog item for an equipment offer
    int quantity = 0;
    bool named = false;        // a weapon: a named gun (weapons.json "named")
    /// The named gun a weapon, refine or upgrade offer is (its id; "" for any other): the menus show its own picture.
    std::string named_id;
    std::int64_t amount = 0;   // supplies: the Naira
    /// An upgrade: what it moves, now -> after (rm::UpgradeStats; the adapter adds the game's own tables' lines). A refine:
    /// its bonuses now -> after (refine.grow). The Shop Upgrade workshop, 2026-12-07.
    std::vector<StatChange> stats;
    int level = 0;          // an upgrade: the gun's level it raises (its target_level); a move's: its level now (0: Lv 1)
    int slot = -1;          // a move's upgrade ("skill"): its button (RunState::specials; the Skills Upgrade workshop, 2026-12-27)
    std::string base_id;    // an upgrade or a refine: its gun's base (weapons.json id), for its picture
    /// A refine: its sure and secret parts (rm::DescribeRefine); `detail` keeps the secret (rm::RefineText).
    RefineSummary refine;
    /// A gun for sale or among the rewards: the gun itself. A refine: the gun after it (`weapon`) and as it is now (`held`,
    /// empty when the run no longer holds it). The online screens send them, so each PC writes solo's own lines from its own
    /// content (2026-12-20, the "Online: the same run as solo" workshop, desk next-online-work: R1 "solo").
    WeaponInstance weapon;
    std::optional<WeaponInstance> held;
    /// A boss arena's route (rm/nightmare.h), for the two posters: the arena's name, a Nightmare's mutators by name, what it
    /// does (a simple boss: empty) and what it pays; where it leads ("The way to Midnight Wesker: 1 of 2").
    bool nightmare = false;
    std::string place;
    std::vector<std::string> mutators;
    std::string does;
    std::string pays;
    std::string leads;
};

struct RunMapNodeView {
    int map_key = -1;
    std::string arena_name;  // empty when the map is unknown
    std::string route_id;
    std::string route_name;
    int tier = 0;
    std::string boss_name;  // a boss arena's boss, empty otherwise
    std::string champion_name;  // a champion fight's champion (RunMapNode::champion), empty otherwise
    std::vector<int> next;
    bool current = false;  // the node of the current arena (or of the next once chosen)
    std::vector<std::string> guests;  // enemy classes of other maps it adds (ROADMAP M3.3)
    std::string guests_from;          // their home maps: "Ship Deck and Village"
    bool stop = false;                // a "?" stop (rm/stops.h): the map shows "?"
    std::string cult_name;            // Los Iluminados' arena (RunMapNode::bingo "cult"): their name; empty otherwise
    std::string look;                 // its look's name ("Night", EconomyConfig::MapLooks); empty: the map as it is
    bool nightmare = false;           // its boss is a Nightmare (rm/nightmare.h): boss_name is the boss's own
    std::vector<std::string> nightmare_traits;  // ... what makes it one (RunMapNode::nightmare: "own", mutators' ids)
};

/// Plain data for UI rendering; never references internal state.
struct RunSnapshot {
    bool run_active = false;
    Phase phase = Phase::Idle;
    std::string phase_name;
    std::string run_id;
    std::string character_id;
    std::string character_name;
    std::string skin_id;
    std::string loadout;  // "M92F, Hand Grenade x2, Green Herb"
    std::string route_id;
    std::string route_name;
    std::string arena_name;  // the run map node's arena (maps.json name), empty when unknown
    std::string arena_element;  // the build's random element this arena (its content name; empty: none)
    std::vector<std::vector<RunMapNodeView>> run_map;
    int arena = 0;  // current arena number (1-based), 0 before the first
    int arena_count = 0;
    bool endless = false;  // the endless length's run: arena_count is only how far its map reaches
    int kills = 0;
    int budget = 0;
    int remaining = 0;  // enemies still needed to clear the arena
    // The arena under way (the info panel, 2026-11-22): its time so far, its route's par time, the damage
    // taken in it, and the rating it would get if it were cleared now (none outside an arena).
    double arena_seconds = 0.0;
    double par_seconds = 0.0;
    double damage_taken = 0.0;
    std::optional<Rating> rating_now;
    // Score climb (rm/score.h): the team's score, its par, the next letter's score, the marks passed (0..5, S+ the 5th),
    // the chain and its multiplier, the active seat's clean streak (bonus and seconds). `score_enabled` false: none.
    bool score_enabled = false;
    std::int64_t score = 0;
    std::int64_t score_par = 0;
    std::optional<std::int64_t> score_next;
    int score_marks = 0;
    bool score_plus = false;
    int score_chain = 0;
    double score_chain_mult = 1.0;
    double score_clean = 0.0;
    double score_clean_seconds = 0.0;
    std::int64_t score_last_gain = 0;  // the last scored kill's points and its serial (a new one to show)
    int score_gain_serial = 0;
    // A style run (rm/style.h): the score fields above are the stage's points on its par. The stage's seconds left and its
    // length, the gauge's letter (0 D .. 4 S), how full that letter is, its multiplier; after a stage the boxes it gave
    // (each its tier's rarity and loot), the roulette's slots (tier indices) and where each spin stopped, the tiers' rarity
    // names (worst first), and the rank's marks.
    bool style = false;
    double style_seconds_left = 0.0;
    double style_seconds = 0.0;
    // A style stage's clock changes (Bonus Time, missions done and missed): the last one in seconds and its serial (a new
    // one to flash on the clock).
    double clock_change = 0.0;
    int clock_serial = 0;
    int style_letter = 0;
    double style_fill = 0.0;
    double style_mult = 1.0;
    struct BoxView {
        int tier = 0;
        std::string rarity;
        std::vector<OfferView> loot;
    };
    std::vector<BoxView> style_boxes;
    std::vector<int> style_wheel;
    std::vector<int> style_spins;
    std::vector<std::string> style_tiers;
    int style_rank = 0;
    std::int64_t supplies = 0;
    bool own_wallets = false;          // `supplies` is the active player's own (RunState::own_wallets)
    std::int64_t team_supplies = 0;    // the players' Naira together (a stop's cost is the team's); `supplies` with one purse
    std::int64_t credits = 0;          // profile balance
    std::int64_t credits_pending = 0;  // earned this run, banked at EndRun
    int reroll_tokens = 0;
    bool crate_pick = false;  // the offer is the Signal Flare's crate (RunState::crate_picking): its own header, no reroll
    bool nightmare_pick = false;  // the offer is a Nightmare boss's run-only perks (RunState::nightmare_picking): the same
    int cheat_death_remaining = 0;
    double kill_streak_bonus = 0.0;  // current kill-streak damage bonus (fraction)
    int kill_streak_kills = 0;       // kills inside the longest owned streak window
    double pending_heal = 0.0;
    std::vector<PerkView> perks;
    std::vector<WeaponView> weapons;
    std::optional<ArenaResult> last_result;
    bool reward_chosen = false;
    std::vector<OfferView> reward_offers;
    std::vector<OfferView> shop_offers;
    int free_shop_rerolls = 0;  // the skin build's, left in this shop visit
    std::int64_t restock_price = 0;  // the next NEW STOCK (0 free, -1 none; in the shop)
    std::vector<OfferView> route_offers;
    // Builds (M8): keys, gained stats, buffs (seconds left).
    bool keys_enabled = false;
    bool keys_needed = false;  // this run's chests need a key (not a key-exempt build)
    int keys = 0;
    RunStats stats;
    double invulnerable_left = 0.0;
    double damage_buff_left = 0.0;
    double damage_buff = 0.0;
    // M10 local co-op: the seat this snapshot is of (the active one) and the run's seats.
    int seat = 0;
    int seat_count = 1;
    bool seat_down = false;
    bool shop_done = false;  // this seat left the shop; the others are still in it
    bool can_return_to_shop = false;  // RunController::CanReturnToShop: B on the run map opens this seat's shop again
};

}  // namespace rm
