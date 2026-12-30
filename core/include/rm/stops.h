#pragma once

// "?" stops on the run map (configs/stops.json; research/run-stops-design.md, the user's Run Events Workshop answers of
// 2026-12-02). A stop is a node of its layer in place of an arena: taking it shows a short scene with three choices; most
// end there (Naira, items, a perk, a curse, a pick, something for the next arena), a fight turns the stop into an arena of
// its own. It counts as that layer's stop: the run keeps its length, a stop gives no arena score.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "rm/common.h"
#include "rm/rng.h"
#include "rm/routes.h"

namespace rm {

class Content;

/// What a stop puts on the next arena, or on its own arena when its choice is a fight.
struct StopArenaMods {
    double enemy_mult = 1.0;       // the arena's enemy budget (The Nest's hatch: 1.33)
    double kill_naira_mult = 1.0;  // Naira from its kills (The Nest's hatch: 2)
    double reward_mult = 1.0;      // its pick's rarity shift and its Credits (Hunted's face-off: 2)
    bool break_in_start = false;   // a big one breaks in at its start
    std::string break_in_class;    // ... this one, named when the choice was made (Hunted's line; EconomyConfig::BreakIns warnings)
    bool easier = false;           // one tier easier (Hunted's long road): its budget and threat a step down
    bool partner = false;          // a computer partner fights it with the player (Josh on the radio)
    std::vector<std::pair<std::int64_t, int>> supply_drop;  // game items at its start
    // A contract (The Bounty Board): "melee" (`target` melee kills) or "no_hit" (cleared without a hit). Paid on success:
    // `naira` and a pick of at least `reward` rarity; failed, the deposit paid on accepting is gone.
    std::string contract;
    int contract_target = 0;
    std::int64_t contract_naira = 0;
    std::string contract_reward;
    std::int64_t contract_deposit = 0;  // what taking it cost (its choice's cost_naira), lost when it fails: the arena's card says so
    // A fight on the stop's own map: "ambush" (elites only, `time_limit` seconds), "champion" (the map's heavyweight) or
    // "swarm" (only `swarm_class`, `swarm_alive` at once with its one-an-arena cap lifted, for `time_limit` seconds: Chela's
    // Dream, the Next Improvements workshop, 2026-12-10).
    std::string fight;
    double time_limit = 0.0;
    std::string swarm_class;
    int swarm_alive = 0;
    // > -1: the fight is on this map (its stage key) instead of the stop's own (Chela's Dream: The Mines, where the Reapers
    // load with the stage). Its node takes that map when the choice is made.
    int map = -1;
    std::string fight_stop;  // the stop and choice whose prize the fight pays (StopChoice::fight_win)
    int fight_choice = -1;
    // An unpaid loan's collectors (StopLoan): the lender whose men break into this arena (its notice at the start). Set by
    // ChooseRoute with the break-in on its node, never by a choice.
    std::string collectors;
    // The arena's weapons (Wesker's Test, the Next Improvements workshop, 2026-12-10: "Prove him wrong: guns put away for the
    // next arena, knife and a flash grenade every 15 s"; "Handguns only: no shotguns, rifles or magnums next arena"): "knife"
    // the knife and flash grenades only, "handguns" no gun but handguns. The adapter holds the rest from the arena's start and
    // gives them back at its end, rounds and levels as they were. Empty: every weapon.
    std::string weapons;
    double flash_every = 0.0;  // a flash grenade every this many seconds of the arena (the first at its start)
    int flash_most = 0;        // ... while fewer than this many are held (0: no flash grenades)
    // What clearing the arena under its weapons pays (not one ended early from the RUN card): Naira, a run-only perk.
    std::int64_t clear_naira = 0;
    std::string clear_perk;
    std::string rule_stop;  // the stop whose rule it is (its title on the arena's card and the stage's end)

    // The Quartermaster's Bet (the Next Improvements workshop, 2026-12-10: "No ammo drops next arena. Every round you keep
    // pays 40." and "Double or nothing: No ammo and no herbs. Every round pays 100."): what nothing drops in the arena (not
    // kills, not crates, not the stage's own items; JSON "no_drops": ["ammo", "herbs"]), and the Naira each round still in
    // the team's guns and bags pays at its clear (never an arena cut short).
    bool no_ammo_drops = false;
    bool no_herb_drops = false;  // herbs and the other healing items (sprays)
    std::int64_t round_pay = 0;

    // The Signal Flare (the Next Improvements workshop, 2026-12-10, kept "as drawn, with a 45 s hold"). "Light it: hold the
    // flare's ring for 45 seconds" is a fight of its own, "hold": "The flare burns in the arena's centre, inside a gold ring
    // on the ground. The 45-second clock runs only while you're in the ring (in co-op, either of you)", "Step out for ammo
    // and the clock waits for you": the arena ends once the ring has been held `hold_seconds`, whatever is left standing.
    // The ring stands at `ring` (none named: the map's chest spot nearest the middle of its spawn points), `ring_radius`
    // across (0: the adapter's own).
    double hold_seconds = 0.0;
    std::optional<std::array<double, 3>> ring;
    double ring_radius = 0.0;
    // "Throw it and run: the crate lands in your next arena, with an elite on it": a crate at a chest spot the arena's own
    // chests leave free, an elite of the map's own enemies on it (not in a boss's or a champion's arena); broken open, its
    // pick (StopsConfig::crate: "pick 1 of 3 from the crate") comes after the arena's reward.
    bool crate = false;
    // "Keep it: your next arena starts with every Majini blinded for 5 seconds": each enemy out in its first seconds is
    // flashed (the adapter's), and kept blind until then.
    double blind_seconds = 0.0;
    // A champion fight's own rules (The Executioner's Promise, the Next Improvements workshop, 2026-12-10: "An Executioner who
    // can't be hurt while one of his men stands"; decided "Take the bet: kill his 12 men, then he falls to one hit" and "Go for
    // him alone: no men, double health"). `guards`: his men, the map's regular enemies, as many at once as the arena's alive
    // cap and refilled as they fall until this many came (the same count with two players, as a contract's); while one stands
    // or is still to come he takes no damage, and when the last is gone he drops to one hit. `champion_hp_mult`: his health
    // times this.
    // `no_adds`: he calls in no adds as his health falls.
    int guards = 0;
    double champion_hp_mult = 1.0;
    bool no_adds = false;
    std::array<std::int64_t, 4> seat_deposits{};  // the actual contract cost per wallet, including any shortfall covered

    [[nodiscard]] bool Any() const {
        return enemy_mult != 1.0 || kill_naira_mult != 1.0 || reward_mult != 1.0 || break_in_start || !break_in_class.empty() || easier ||
               partner || !supply_drop.empty() || !contract.empty() || !fight.empty() || !collectors.empty() || no_ammo_drops ||
               no_herb_drops || round_pay > 0 || !weapons.empty() || flash_every > 0.0 || clear_naira > 0 || !clear_perk.empty() ||
               hold_seconds > 0.0 || crate || blind_seconds > 0.0;
    }
    /// The arena pays something for a clear under its weapons rule.
    [[nodiscard]] bool RulePays() const { return clear_naira > 0 || !clear_perk.empty(); }
};

/// A loan (Irving's Loan; the Next Improvements workshop, 2026-12-10: "Irving lends Naira now and wants it back three arenas
/// later", decided "+10,000 now, 15,000 due in three arenas ... When it's due the shop takes it first; if you can't pay,
/// break-ins in the next two arenas and your Naira goes to 0"). The choice's `naira` is what is lent; `due` comes back after
/// `arenas` arenas cleared, taken by the shop after the last of them before anything is bought. Short of it, every Naira
/// goes and the lender's men break into the next `break_ins` arenas (arenas a big one can break into: never a boss's or a
/// champion's).
struct StopLoan {
    std::int64_t due = 0;
    int arenas = 0;
    int break_ins = 0;
    std::string lender;  // "Irving": the run map's line
    std::string paid;    // the shop's line when it takes the loan
    std::string unpaid;  // ... when it cannot
    std::string coming;  // at the start of an arena his men break into
    // The run's own (never stops.json's): the stop and the choice it was taken at (RunController::ChooseStop), so each PC of an
    // online run says its lines from its own stops.json (the choice's online version). Empty and -1: not known (a save from
    // before them).
    std::string stop;
    int choice = -1;
    [[nodiscard]] bool Any() const { return due > 0; }
};

/// The run map's line for a loan owed (`loan.due` > 0, `loan.arenas` left) or, unpaid, for its collectors still to come
/// (`collectors` arenas): "Irving wants ₦15K in 3 arenas", "Irving's men break into the next 2 arenas". Empty when
/// neither. `each`: every player owes `due` from their own Naira (an online run's own wallets, 2026-12-28): "Irving wants
/// ₦15K each in 3 arenas".
std::string LoanLine(const StopLoan& loan, int collectors, bool each = false);

/// What a choice gives (each field optional).
struct StopOutcome {
    std::string text;              // the line shown after it
    std::int64_t naira = 0;        // Naira gained
    std::int64_t credits = 0;      // Credits, banked with the run's
    double heal = 0.0;             // a fraction of max health back
    double hurt = 0.0;             // a fraction of max health lost (never the last point)
    std::vector<std::pair<std::int64_t, int>> items;  // game items
    bool ammo_all = false;         // ammo for every gun carried (the adapter's)
    bool ammo_in_hand = false;     // ammo for the gun in hand (the adapter's)
    std::string perk;              // a run-only perk's id, or "random" (one of them)
    std::string perk_rarity;       // with "random": of this rarity at least
    int perk_offer = 0;            // a pick of this many run-only perks
    std::string curse;             // a curse's id, or "random"
    std::string reward;            // a pick of at least this rarity ("common".."legendary"; "bump": one better than usual)
    int reward_choices = 0;        // its choices (0: the usual)
    int next_reward_choices = 0;   // the next arena's pick offers this many
    std::string gun;               // a gun of this rarity ("shop+1": one above the shop's best)
    bool gun_element = false;      // with an element
    bool named_gun = false;        // a named (legendary) gun
    bool refine = false;           // a free refine pick
    bool element_pick = false;     // pick a gun's element
    int reroll_tokens = 0;
    StopArenaMods next;            // the next arena's changes
    StopLoan loan;                 // a loan to pay back (Irving's Loan): `naira` is the money lent
    std::string remember;          // a flag the run keeps (a boss's gift reads it)
    bool crate = false;            // the crate's pick (StopsConfig::crate; The Signal Flare's "pick 1 of 3 from the crate")

    [[nodiscard]] bool OffersPick() const {
        return !reward.empty() || perk_offer > 0 || refine || !gun.empty() || named_gun || crate;
    }
};

/// What a choice is in an online run instead (stops.json "online"; the Online: Next Moves workshop, 2026-12-11, E1 and E2):
/// its label and any of its outcomes, each in place of the solo one (Josh on the Radio: a partner cannot join an online
/// match, so his team clears the way; the Bounty Board's contracts for two players). Unset fields keep the solo ones.
struct StopChoiceOnline {
    std::string label;
    std::optional<StopOutcome> win, lose, fight_win;
};

struct StopChoice {
    std::string label;
    std::string odds;              // "likely", "maybe", "a long shot" (empty: sure)
    double chance = 1.0;           // `win`'s chance; else `lose`
    std::int64_t cost_naira = 0;   // paid on choosing (no choosing without it)
    std::int64_t needs_item = -1;  // a game item handed over (no choosing without it)
    std::string needs_item_name;
    StopOutcome win, lose;
    StopOutcome fight_win;         // a fight's prize, paid when its arena is cleared
    std::optional<StopChoiceOnline> online;  // the choice in an online run (OnlineVersion)
};

struct StopDef {
    std::string id;
    std::string kind;   // GIFT, DEAL, RISK, FIGHT, CHOICE, GAMBLE, UPGRADE, REST, CONTRACT, HELP, BET
    std::string title;
    std::string scene;
    double weight = 1.0;
    int after_bosses = 0;  // met only once the run has passed this many boss layers (Chela's Dream: 1, "after the first boss")
    // Met only when at least this many layers between its own and the run's last are sure to be arenas, whatever road is
    // taken (no "?" on them): Irving's Loan 3, so the shop after its third arena comes before the run ends. An endless run
    // always has them.
    int arenas_after = 0;
    // > -1: the map whose picture is behind its scene (its stage key; Wesker's Test: Ship Deck, as the workshop drew it), in
    // place of its node's. Only the picture: a fight is on its node's map or its choice's `next.map`.
    int map = -1;
    std::vector<StopChoice> choices;
};

/// A gift a remembered choice brings at a boss arena's start (the soldier you helped).
struct StopGift {
    std::string flag;
    std::string text;
    std::vector<std::pair<std::int64_t, int>> items;
};

/// The Signal Flare's crate (stops.json "crate"; the workshop: "The crate: a gun upgrade, full health plus 25 max health for
/// the run, or a rare item. You pick one."). Its pick: a refine of the best gun that can still go up (a gun of the top
/// rarity when none can), `perk` (a run-only perk: Field Medkit) and one of `items` (loadouts.json equipment ids and how
/// many), shown as rare; `perk` held already, a second item in its place.
struct StopCrate {
    std::string perk;
    std::vector<std::pair<std::string, int>> items;
    [[nodiscard]] bool Any() const { return !perk.empty() || !items.empty(); }
};

struct StopsConfig {
    bool enabled = false;
    double layer_chance = 0.25;  // each layer's chance of a "?" (the user: about one in four, "a bit more random")
    int min_gap = 2;             // layers from one "?" to the next (2: never two in a row)
    std::vector<StopDef> stops;
    std::vector<std::string> curses;  // the curses a "random" curse draws from
    std::vector<StopGift> gifts;
    StopCrate crate;
    [[nodiscard]] const StopDef* Find(std::string_view id) const {
        for (const StopDef& s : stops) {
            if (s.id == id) return &s;
        }
        return nullptr;
    }
};

/// Marks "?" nodes on `map` from layer `from` on: never the first layer nor a boss's (a node whose map has a boss), never
/// a champion's; at most one a layer, in a layer of two nodes or more; `min_gap` layers apart. Each layer draws from its
/// own stream (`seed`, "stops_<layer>"): the same seed marks the same nodes (the daily: the same for everyone). No layer
/// from `until` on gets one (an online run's last layer: a stop there would end the run at the stop). None on a node whose
/// map is in `keep` (RunMapPlan::fresh: a new map is there to be fought on, not behind a "?").
void MarkStops(const Content& content, const StopsConfig& config, std::uint64_t seed, RunMap& map, std::size_t from = 1,
               std::size_t until = static_cast<std::size_t>(-1), const std::set<int>& keep = {});

// ---- "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next": online stops come next) -------------
// An online run's stops are the solo ones whose every choice works between two machines; the others are left out of its
// pool (and said so in the log), never half-working.

/// Whether a perk works in an online run: none of its effects is one the solo adapter applies to its own run only (guns
/// that never run out, a melee kill's own, items mid-arena). A big one breaking in every arena (Marked), a kill's chain window
/// (Lazy Killer) and a sale's share (The Merchant) work since 2026-12-28 (Online: the next batch). A max health change
/// works since 2026-12-20 (the Online: Next Moves workshop's "Uroboros Sample's strain: the host applies it as solo does.
/// Your max health changes on your own PC"): the host's heartbeat names each seat's share, each PC sets its own player's.
bool PerkWorksOnline(const PerkDef& perk);

/// The online reward screen's most choices (online_reward::kMaxChoices): a stop asking for more cannot go online. Four since
/// 2026-12-20 (the workshop's "Shade in the Ruins' Pray: the online reward screen gets a fourth row").
constexpr int kOnlineRewardChoices = 4;

/// A timed fight online (an ambush, a swarm) has this budget in place of solo's endless one: the online heartbeat counts
/// at most 1000 enemies (online_arena_codec.h kMaxEnemies). It ends on its time all the same.
constexpr int kOnlineTimedBudget = 999;

/// An online ambush keeps at most this many elites alive at once (co-op's numbers up to it): the heartbeat lists the host's
/// live elites for the partner's PC, their looks and their threats (online_arena_codec.h ArenaElites::kMax).
constexpr int kOnlineAmbushMostAlive = 16;

/// What an online run may field (RunControllerOptions::online_limits, from the host session's allowlist and map pool): a
/// stop's fight needs its swarm's class and its named map among them. Empty lists: anything.
struct OnlineLimits {
    std::vector<std::string> classes;  // the enemy classes the online run may spawn
    std::vector<int> maps;             // the maps (stage keys) its arenas may load
};

/// `stop` as an online run has it: each choice's "online" label and outcomes in place of the solo ones.
StopDef OnlineVersion(const StopDef& stop);

/// Why `stop` cannot go in an online run's pool: empty when every choice of its online version (OnlineVersion) works
/// online, else the first thing that does not (the computer partner, a named hunter no online arena loads, a fight kind not
/// wired online, a fifth reward choice, a perk or curse that only works solo, a fight on a map or of a class `limits` leave
/// out). A supply drop at the next arena, a named hunter and a loan come online since 2026-12-28 (Online: the next batch).
std::string StopOnlineGap(const Content& content, const StopDef& stop, const OnlineLimits* limits = nullptr);

/// An online run's stops, each its online version: `config` without the stops StopOnlineGap refuses and without the curses
/// that only work solo (a random curse draws from the rest). `left_out` gets each stop left out and why.
StopsConfig OnlineStops(const Content& content, const StopsConfig& config,
                        std::vector<std::pair<std::string, std::string>>* left_out = nullptr,
                        const OnlineLimits* limits = nullptr);

/// The stop met at `layer`: drawn by weight from its own stream (`seed`, "stop_<layer>"), one not yet met this run when
/// there is one, among those whose `after_bosses` the run has passed (`bosses_passed` boss layers behind it), whose
/// `arenas_after` fit in the `arenas_after` sure arena layers the run has between this one and its last, and that `allowed`
/// lets in (the run's own reasons: RunController::StopAvailable). Null without stops.
const StopDef* DrawStop(const StopsConfig& config, std::uint64_t seed, int layer, const std::vector<std::string>& met,
                        int bosses_passed = 0, int arenas_after = 1 << 30,
                        const std::function<bool(const StopDef&)>& allowed = {});

/// Whether a choice of `stop` turns the next arena's drops off or pays for its rounds (the Quartermaster's Bet: no_drops,
/// round_pay): such a stop needs the adapter's drop control and its count of the rounds.
bool StopTurnsDropsOff(const StopDef& stop);

/// Whether `choice`'s win comes up: its own stream (`seed`, "stop_roll_<layer>"), sure at chance 1.
bool RollStopChoice(const StopChoice& choice, std::uint64_t seed, int layer);

}  // namespace rm
