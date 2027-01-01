#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "rm/achievements.h"
#include "rm/achievement_looks.h"
#include "rm/ascension.h"
#include "rm/capabilities.h"
#include "rm/content.h"
#include "rm/crates.h"
#include "rm/daily.h"
#include "rm/events.h"
#include "rm/map_edits.h"
#include "rm/new_enemies.h"
#include "rm/nightmare.h"
#include "rm/project_bingo.h"
#include "rm/profile.h"
#include "rm/rng.h"
#include "rm/rosters.h"
#include "rm/run_state.h"
#include "rm/status.h"

namespace rm {

// ---------------------------------------------------------------------------------------
// Adapter contract
//
//  * Threading: RunController is single-threaded. The adapter must serialise all calls
//    (e.g. queue engine callbacks and drain them on one thread).
//  * Time: every `now` is monotonic seconds supplied by the adapter (game or QPC clock).
//    The core never reads a clock. Kill-streak and after-melee windows compare these values.
//  * Capabilities: call SetCapabilities() with only runtime-verified features. Perks, weapon
//    affixes and shop offers whose capabilities are missing are never offered.
//  * Weapon ids: with "weapon_id", pass the weapon base id from weapons.json (e.g. "m92f")
//    in HitContext/KillEvent; instance modifiers apply only to matching hits/kills. Without
//    it the run has one sidearm instance that applies to every non-melee player hit/kill.
//  * Melee: is_melee/was_melee == true marks melee; weapon modifiers never apply to melee.
//    nullopt means "unknown" (treated as not melee).
//  * Heals: the core never heals directly. heal_on_kill and shop heals queue HealRequests
//    (fraction of max hp). Poll PendingHeal() / ConsumeHealRequests() and apply them in game;
//    consumed requests are gone, so apply exactly once.
//    A kill's heal is now or never: DropKillHeals() while the player is at full health.
//  * Damage hooks: call ComputeOutgoingMultiplier once per player hit (it may roll a crit) and
//    ComputeIncoming once per incoming hit before applying it (it may consume a cheat-death
//    charge). Then report the actual result with OnPlayerDamaged. Outside ArenaActive both
//    return a neutral 1.0 and never roll.
//  * Kills: only by_player kills count toward the enemy budget, perks and rewards unless
//    economy run.non_player_kills_count_toward_budget is true. Repeated reports of the same
//    enemy_id within one arena are ignored.
// ---------------------------------------------------------------------------------------

/// What a gun's element or legendary effect asks the adapter to do in the world (the rarity
/// remake): statuses on the target, blasts and arcs around it. The core decides; the adapter
/// plays it with the game's own reactions where the enemy class has them.
enum class ProcKind {
    Burn,          // the target burns: dps for seconds (a new burn keeps the higher dps, the later end)
    Poison,        // the target is poisoned: dps for seconds; it takes ElementDef(Toxic).taken_mult
    Freeze,        // the target is frozen for seconds; it takes ElementDef(Cryo).taken_mult
    Shock,         // the target is stunned; `damage` arcs to `targets` other enemies within `radius`
    IgniteAround,  // every enemy within `radius` of the target burns (dps, seconds)
    Arc,           // `damage` arcs to `targets` other enemies within `radius` (no stun on the target)
    Execute,       // the target dies now (never a boss)
    Explode,       // the victim blows up: `damage` to every enemy within `radius`, thrown
    Shatter,       // a frozen victim shatters: `damage` to every enemy within `radius`
    Overkill,      // `damage` to the nearest other enemy within `radius`
    Refill,        // the gun's magazine is full again
    PoisonCloud,   // the adapter's: a Plague-poisoned enemy died, every enemy within `radius` is poisoned (dps, seconds)
    FreezeAround,  // a Cryo gun's kill: each enemy within `radius` freezes for `seconds` by `chance` (its own roll)
};
std::string_view ProcKindName(ProcKind k);

struct WeaponProc {
    ProcKind kind = ProcKind::Burn;
    std::string source;      // the element's name or the legendary effect's id
    double damage = 0.0;     // Shock, Arc, Explode, Shatter, Overkill: per enemy reached
    double dps = 0.0;        // Burn, Poison, IgniteAround
    double seconds = 0.0;    // Burn, Poison, Freeze, IgniteAround
    double radius = 0.0;     // engine units around the target or the victim
    int targets = 0;         // Shock, Arc: enemies reached (0: every one in the radius)
    std::string element;     // the element ("incendiary"; empty: a legendary effect's), for its look
    bool evolved = false;    // its evolved form (a Legendary gun's)
    /// The element is the gun's own (WeaponInstance::elements), not the character build's or the arena's: what it kills is an
    /// elemental gun's kill to the missions (KillEvent::by_element), as the gun's own kills are.
    bool gun_own = false;
    int chain = 0;           // Explode: the blast's kills blow up too, this many times over
    double freeze_seconds = 0.0;  // Shatter: those it hits freeze this long
    /// Poison from Plague (evolved Toxic): when the poisoned enemy dies, however, a cloud of
    /// this fraction of its maximum health a second poisons those within cloud_radius.
    double cloud_dps_fraction = 0.0;
    double cloud_radius = 0.0;
    double chance = 0.0;  // FreezeAround: each enemy's
};

/// A gun refined to Epic waiting for its element (RunController::ChooseElement).
struct ElementChoice {
    std::string instance_id;
    std::string base_id;
    Rarity rarity = Rarity::Epic;
    bool evolved = false;          // already Legendary: the element comes evolved
    std::vector<Element> offer;    // the two offered (option 0 and 1); option -1 is a random one
};

struct KillEvent {
    double now = 0.0;
    bool by_player = false;
    std::optional<std::string> weapon_id;
    /// The run's gun in the hands (its instance id), when the adapter can tell which of two guns of one base it is (a unique
    /// beside its base gun, research/beside.md); nullopt: the run's gun of weapon_id (its plain one first).
    std::optional<std::string> weapon_instance_id;
    std::optional<bool> was_melee;
    std::optional<std::string> enemy_id;
    std::optional<std::string> enemy_class;  // the unit's class ("uEm10"): key drops
    // The killing hit, for the gun's kill effects (the rarity remake).
    double overkill = 0.0;       // damage past zero health
    double target_hp_max = 0.0;
    bool target_frozen = false;  // frozen by a Cryo gun when it died: it shatters
    bool target_is_boss = false;
    bool elite = false;          // an elite (SpawnRequest::elite): its kill pays EconomyConfig::Elites::supplies_mult times
    // What a style mission reads (rm/missions.h): a headshot (the hit's part), a melee kill from behind, a melee kill of an
    // enemy shot in the leg a moment before, a grenade's kill, the killer's health share.
    bool headshot = false;
    bool from_behind = false;
    bool knee = false;
    bool grenade = false;
    std::optional<double> killer_hp_fraction;
    /// The mod's own elemental damage killed it, no gun's hit (an elemental gun's burn or poison, its jump or blast, Plague's
    /// cloud): an elemental gun's kill to the missions (MissionKill::elemental) whatever weapon_id names (a tester's Plague
    /// flamethrower, 2026-12-26: its poison's kills never counted for "kills with an elemental gun").
    bool by_element = false;
    int last_helper = -1;
    unsigned hurt_by = 0;  // two players: the seats whose hits hurt it, a bit each (Tag Team)
    /// Online, what the host saw of the kill for the Bonus Time card alone: the fields above, the guest's gun unknown, go on
    /// deciding the score, the perks and the achievements. Each one adds to its field.
    struct CardFacts {
        int seat = -1;  // whose kill it is to the card when no player is credited with it (one that falls with its boss)
        std::optional<std::string> weapon_id;
        bool melee = false;
        bool headshot = false;
        bool from_behind = false;
        bool knee = false;
        bool grenade = false;
        bool boss = false;
        std::optional<double> hp_fraction;
    };
    std::optional<CardFacts> card;
    // An adapter may verify the death without verifying the player who caused
    // it. Count that death and shared supplies without giving a seat its perks.
    bool grant_seat_effects = true;
};

struct KillOutcome {
    bool counted = false;    // reduced the enemy budget
    bool duplicate = false;  // enemy_id already reported this arena
    bool ignored = false;    // no arena active
    std::int64_t supplies_awarded = 0;
    double heal_fraction_queued = 0.0;
    int remaining = 0;
    bool arena_complete = false;
    std::vector<std::string> triggered;  // perk ids / unique affix ids that fired
    bool key_dropped = false;            // a chest key (economy keys)
    std::string stat_gained;             // a build's melee-kill stat ("damage", ...), empty if none
    double stat_amount = 0.0;
    std::vector<WeaponProc> procs;       // the killing gun's kill effects (Explode, Shatter, Overkill, Refill)
    double refill_fraction = 0.0;        // the build's kill refill came up: this share of the gun in hand's magazine
    int refill_rounds = 0;               // a named gun's kill reload (NamedWeaponDef::reload_on_kill): rounds back to it
    bool melee_reload = false;           // Wesker's Approval (EffectKind::ReloadOnMeleeKill): the gun in hand filled, free
    std::int64_t score_gained = 0;       // Score climb: what the kill added to the arena's score
    int score_chain = 0;                 // the chain it made
    int arrows = 0;                      // Krauser's arrows the kill earned (SkinBuild::bow_arrows; ConsumeArrows hands them over)
};

/// A healing item's heal as the game applies it (the adapter's hook on the player's health add).
struct HealContext {
    double now = 0.0;
    double amount = 0.0;  // the game's heal amount
    double hp = 0.0;      // health before
    double hp_max = 0.0;
};

struct HealOutcome {
    double amount = 0.0;    // the heal to apply (the build's heal_mult)
    bool high_tier = false; // at least heal_buff_fraction of max health: the build's buffs started
    double invulnerable_seconds = 0.0;
    double damage_bonus = 0.0;
    double damage_seconds = 0.0;
};

/// A perk doing something right now (the Custom UI workshop, 2026-12-20: "a perk's icon shows beside your health while it's
/// doing something"): one whose damage or protection holds only at times (a kill streak, the seconds after a melee hit, low
/// health), while it holds, and the one that just kept the player standing.
struct ActivePerk {
    std::string id;             ///< the perk's (Content::FindPerk)
    double bonus = 0.0;         ///< what it adds now: 0.4 = 40 percent more damage, or that much less taken; 0 a cheat death
    double seconds_left = -1.0; ///< until it ends; under 0: as long as what it waits for holds (low health, the streak)
    bool saved = false;         ///< a cheat death, kActivePerkSaved seconds after it
    bool operator==(const ActivePerk&) const = default;
};
constexpr double kActivePerkSaved = 4.0;

/// The build's special for the HUD.
struct SpecialState {
    std::string kind;   // empty: the build has none
    std::string name;
    std::string icon;
    bool ready = false;          // usable now (an arena is running, cooled down, its arena allowed)
    bool active = false;         // its move plays: its recharge starts when the move ends
    double cooldown_left = 0.0;  // seconds (the whole recharge while its move plays)
    double cooldown_total = 0.0;
    int arenas_left = 0;         // every_arenas: arenas until it can be used again
    int stacks = 0;              // a transformation's button: the kill stacks it has ...
    int stacks_needed = 0;       // ... and needs
    // The character's skill (SkinBuild::skill_slot; the Character Skills workshop, 2026-12-10).
    bool skill = false;
    std::string charge;          // its charge's kind (SkillCharge::kind; empty: the clock)
    int charges = 0;             // the counted kinds: the charges it holds ...
    int charges_max = 0;         // ... and can hold (a shared one: its button's)
    int cost = 1;                // ... and a use takes (SkillCharge::cost)
    double charge_left = 0.0;    // a "charges" one's: seconds to its next charge (0: full)
    double fill = 0.0;           // the ring: the way to the next charge (0..1), or the clock's
    int fill_count = 0;          // ... counted (kills, the streak's) ...
    int fill_need = 0;           // ... of these (the shop's first upgrade lowers it)
    double chain_left = 0.0;     // a streak's: seconds the next kill has to keep it going
    int level = 0;               // the shop's levels bought for this move (R7; every move with levels its own, 2026-12-27)
    bool encore = false;         // a free second use is ready now (Excella's encore, Krauser's second drive)
    std::string line;            // the line under its ring (R8): "7 / 10 kills", "44 s", "2 of 3", "64%", "Ready"
};

struct DamageEvent {
    double now = 0.0;
    double amount = 0.0;  // damage actually taken (after ComputeIncoming)
    double hp_before = 0.0;
    double hp_after = 0.0;
    double hp_max = 0.0;
};

constexpr double BossBarDamage(int requested, int limit, bool groupSecond) {
    if (limit <= 0) return 1.0;
    const int cap = groupSecond && limit > 32000 ? 32000 : limit;
    return requested > cap ? static_cast<double>(cap) / requested : 1.0;
}

struct HitContext {
    double now = 0.0;
    double base_damage = 0.0;
    std::optional<double> target_hp;      // needs "enemy_hp"
    std::optional<double> target_hp_max;
    std::optional<std::string> weapon_id;  // needs "weapon_id"
    std::optional<std::string> weapon_instance_id;  // which of the run's guns of weapon_id (KillEvent::weapon_instance_id)
    std::optional<bool> is_melee;          // needs "melee_detect"
    std::optional<bool> knife;             // the hit is the knife's (the adapter's action name); nullopt: a melee hit without a gun
    std::optional<double> player_hp;       // optional; else last value seen in damage events
    std::optional<double> player_hp_max;
    // The rarity remake: the target's statuses (the adapter keeps them), whether it is the
    // arena's boss, and the rounds left in the gun's magazine after this shot (Last Word).
    bool target_frozen = false;
    bool target_poisoned = false;
    bool target_is_boss = false;
    bool online_boss_bar = false;  // compensate capped group gun hits without changing online perk or element rules
    bool target_is_second_boss = false;  // ... the Nightmare's other one (Director::second_boss): its own health for the cap
    // Sheva's Scout's Mark (2026-12-10): the target is marked, so the hit is a critical.
    bool target_marked = false;
    /// Online, the guest's gun as its own PC says it, for the Bonus Time card alone (the host's copy of the guest often holds none,
    /// or its costume's: `weapon_id`, which goes on deciding the damage). Unset: the hit's `weapon_id`.
    std::optional<std::string> card_weapon_id;
    std::optional<int> magazine_left;
    // The enemy's class (the game's name, "uEm30"; empty when unknown), for a perk that names classes (Dog Whisperer).
    std::string target_class;
    // A boss for a perk's condition (Unionized) only: online the host's boss or champion, and the flamethrower's stream on
    // the arena's boss. The rest of the boss rules (target_is_boss: thick hides, the health cap, executes, elements) are not
    // wired on those hits and stay as they were.
    bool target_is_boss_for_perks = false;
};

/// Dog Whisperer's and Unionized's conditions (ConditionKind::TargetClass, TargetBoss): whether `ef` counts on an enemy
/// of `target_class` (the arena's boss or champion when `target_is_boss`). False for any other condition.
[[nodiscard]] bool TargetConditionHolds(const EffectDef& ef, std::string_view target_class, bool target_is_boss);

/// Telemetry breakdown: final = clamp(raw, outgoing_min, outgoing_max) where
/// raw = route_mult * max(0, 1 + perk_bonus + kill_streak_bonus + build_bonus) * weapon_base_mult
///       * max(0, 1 + weapon_bonus) * (crit ? crit_multiplier : 1).
struct OutgoingBreakdown {
    double route_mult = 1.0;
    double perk_bonus = 0.0;
    double kill_streak_bonus = 0.0;
    double build_bonus = 0.0;  // the skin's build: damage by weapon category
    // (the build's uncapped levels count in weapon_bonus like any level)
    double weapon_base_mult = 1.0;
    double weapon_bonus = 0.0;
    double crit_chance = 0.0;
    double crit_multiplier = 1.0;
    bool crit = false;
    double raw = 1.0;
    double clamped = 1.0;
    std::string weapon_instance_id;  // empty when no instance applied
    double status_mult = 1.0;        // the target's statuses (frozen, poisoned): times raw
    double target_mult = 1.0;        // perks on the target's kind (Dog Whisperer's beasts, Unionized's bosses): times raw
};

struct OutgoingResult {
    double multiplier = 1.0;  // clamped; multiply the engine's damage by this
    bool crit = false;
    OutgoingBreakdown breakdown;
    std::vector<WeaponProc> procs;  // the gun's elements and legendary effects on this hit
};

struct IncomingContext {
    double now = 0.0;
    double amount = 0.0;  // engine damage before modification
    double hp = 0.0;      // player hp before the hit
    double hp_max = 0.0;
    std::string attacker_class;  // the hitting unit's class ("uEm30"; empty: unknown), for economy enemy_damage
    /// A hit that leaves this much health or less puts the player down: 0 where only zero does; the RE5 adapter's 2
    /// (the game turns a player its hit leaves at 2 or less into a dying one held at 1). A cheat death catches that hit.
    double down_at_hp = 0.0;
    /// An explosion or a thrown thing (no character: a grenade, a barrel, a rocket): the caller cuts it by the build's
    /// explosion share (IncomingProfile::explosion) after this multiplier, and the killing-blow check counts that cut.
    bool blast = false;
    /// The player is held in an enemy's grab and this hit is someone else's (any hit while a grab only holds the player for
    /// the others, as a Majini's from behind): it takes at most EconomyConfig::damage.held_hit_max_fraction of the maximum
    /// health (Discord "grab from behind deal a lot damage", 2026-12-21). A grab's own damage (a choke, an execution) is not.
    bool held = false;
};

struct IncomingResult {
    double multiplier = 1.0;  // clamped [incoming_min, incoming_max]; below incoming_min when the held cap cut the hit
    double raw_multiplier = 1.0;
    /// A hit on a held player (IncomingContext::held) cut to the held share of the maximum health.
    bool held_cut = false;
    /// The modified hit would put the player down (its whole points leave down_at_hp or less) but a cheat_death charge
    /// was consumed: the player gets up with leave_hp instead, the hit's damage cut to it or the health lifted to it
    /// (Sherry's G-Virus, Discord "Sherry's G-Virus" 1580967471244902601).
    bool prevent_death = false;
    double leave_hp = 0.0;
    /// The hit takes no reaction either (a transformation: "don't even flinch").
    bool no_reaction = false;
};

/// A seat's incoming damage in the current arena as plain numbers (M11b B3, 2026-11-29): what ComputeIncoming applies,
/// so a machine without the run (an online guest) applies the same to its own player. Not the timed windows (a heal's
/// or a dash's untouchable seconds, a transformation): those follow the player's own actions.
struct IncomingProfile {
    bool active = false;  // the seat's arena is running
    double base = 1.0;    // the route's incoming share times a long run's later arenas
    double bonus = 0.0;   // always on: the perks' incoming share, less a build's and the charms' defense
    struct LowHp {
        double below = 0.0;  // of the maximum health
        double value = 0.0;
        bool operator==(const LowHp&) const = default;
    };
    std::vector<LowHp> low_hp;    // a perk's share while health is under `below`
    int cheat_deaths_left = 0;    // this arena's cheat-death charges still unused
    double leave_fraction = 0.0;  // of the maximum health a cheat death leaves
    std::string cheat_source;     // its perk (for the event)
    bool fill_skill = false;      // it fills the character's skill too (Sherry's G-Virus; not on the wire: the host fills it)
    double explosion = 1.0;       // the build's share of an explosion's damage (Safari Chris: 0.5), applied by the caller
};

/// A hit of `incoming` under `profile`, the class's own share from `economy`: the multiplier, and a cheat death when the
/// hit would kill and a charge is left (the caller counts the charge). Inactive: x1.
IncomingResult ApplyIncomingProfile(const IncomingProfile& profile, const IncomingContext& incoming, const EconomyConfig& economy);

enum class UnlockKind { Character, Perk, Weapon, Album, Voice };
std::string_view UnlockKindName(UnlockKind k);

struct UnlockReceipt {
    UnlockKind kind = UnlockKind::Character;
    std::string id;
    std::int64_t cost = 0;
    std::int64_t balance_after = 0;
};

/// "M92F, Hand Grenade x2, Green Herb" for the HUD and telemetry.
std::string FormatLoadout(const Loadout& loadout, const Content& content);

struct SkinAvailability {
    std::string id;
    std::string name;
    std::int64_t costume_index = -1;
    CharacterGate gate = CharacterGate::Selectable;
    std::string unlock_text;
    ChallengeProgress challenge;
};

struct CharacterAvailability {
    std::string id;
    std::string name;
    CharacterGate gate = CharacterGate::Unknown;
    std::int64_t unlock_cost_credits = 0;
    /// Challenge text and progress while locked (target 0 = no challenge).
    std::string unlock_text;
    ChallengeProgress challenge;
    std::int64_t costume_index = -1;  // the default skin's
    std::vector<SkinAvailability> skins;
};

struct RunControllerOptions {
    /// Verified engine features. Default: none (safe for an adapter that has verified nothing).
    Capabilities capabilities;
    IEventSink* sink = nullptr;
    /// Optional persistence; when null the profile lives only in memory (simulator/tests).
    ProfileStore* store = nullptr;
    /// Emit a damage_modified event for every Nth ComputeOutgoingMultiplier call (and always
    /// when the clamp changed the value). 0 disables sampling except clamped hits.
    int damage_sample_every = 50;
    /// False: a run of any length has no boss arenas, every one is a regular arena of the pool (online, until bosses
    /// are seen on both machines: M11b B8; 2026-11-29, M11b B1: "the run's length chosen online").
    bool bosses = true;
    /// With bosses false: the arenas where a boss would be fought are champion fights (EconomyConfig::Champions, the
    /// user's pick for online runs until their bosses are seen on both machines). With bosses: those where no boss of
    /// boss_stages is (online, 2026-12-09); offline's route champions are not marked then.
    bool champions = false;
    /// With champions: every champion fight's champion, on any map (the online boss probe, M11b B8, 2026-12-06: a boss
    /// fought where an offline run fights its bosses, through the champion fight's spawn, boss bar and adds, until its own
    /// arena works online). Its hp is a boss's: times the arena's boss multipliers only (not Champions::hp_mult). Unset:
    /// each map's heavyweight (Champions::For).
    std::optional<EconomyConfig::Champions::Class> boss_champion;
    /// With bosses: the boss arenas this run may fight (maps.json stages; empty: every one). A boss the list leaves out is
    /// not planned: where it would be fought (its ladder arena, the finale, endless's turn) the run has its other choices,
    /// and with none left a regular arena, a champion fight with `champions` (online, 2026-12-09, the Online: What's Next
    /// workshop, q-bosses "first", N1 "own": the bosses not made to work online yet are their arena's champion fight).
    std::vector<int> boss_stages;
    /// Each player of the run has their own Naira (RunState::own_wallets): online (online_run_session.h). A run resumed keeps
    /// what it was saved with.
    bool own_wallets = false;
    /// With own wallets: how many players share the starting Naira (online: the group, 2 to 4; a pair's half each until
    /// 2026-12-29, when max_players went to 4).
    int wallet_players = 2;
    /// False: no elites, whatever the profile has opened (online, until elites are seen on both machines: M11b B6; the
    /// online combat stops an arena on an elite request).
    bool elites = true;
    /// False: no big ones breaking in (EconomyConfig::BreakIns; online, until they are seen on both machines).
    bool break_ins = true;
    /// False: no named guns among the rewards (weapons.json "named"; online, until the wire carries them).
    bool named_guns = true;
    /// An online run (online_run_session.h HostSession): its rewards reach the players as items and Naira only, so the
    /// rank's floor lifts Naira (OfferContext::online).
    bool online = false;
    /// With online: the enemy classes and maps the online run may field (HostSession's allowlist and map pool; empty: any).
    /// Its "?" stops' fights keep to them (rm::OnlineStops), and so do a stop's champion, swarm and big one breaking in.
    OnlineLimits online_limits;
};

/// Ephemeral online eligibility for a single seat. The adapter must bind the
/// live session and validate the actual actor/costume and peer's claims against
/// local content before setting this. Claims are not proof of ownership. Never
/// a persistent profile.
/// Capabilities passed to the controller must be the verified intersection of
/// both machines. An empty placeable set means no reward weapons are safe.
struct OnlineSeatContext {
    StringSet unlocked_characters;
    StringSet unlocked_perks;
    StringSet unlocked_weapons;
    StringSet installed_mod_skins;
    StringSet placeable_weapons;
    // The pack uniques (NamedWeaponDef::needs_mod) whose weapon mod this seat's PC has (desk next-things-for-online, G,
    // 2026-12-28: "by each player's own packs"): the seat's offers hold only those (OfferContext::installed_named).
    StringSet installed_named;
    // One optional id in each slot: style, supply, support; empty style uses
    // the character's normal starting trait, as in the menu.
    std::array<std::string, 3> equipped{};
    // Ascension's kept curse (AscensionRecord::kept_curse) of this seat's player, from their own PC's profile (the lobby's
    // selection; "" none): an online run's Cursed start gives that seat this one again when it is one of the run's curses.
    std::string kept_curse;
};

/// Single facade the game adapter (and the simulator) drives.
/// The adapter's inventory, when it can place items at once (in a match). Rewards and shop
/// purchases then succeed only when the item fits; without a port, grants queue up in
/// RunController::ConsumeItemGrants() for the adapter to apply later.
struct InventoryPort {
    virtual ~InventoryPort() = default;
    /// Returns the units placed (0 = nothing fit).
    virtual int Give(std::int64_t game_item, int count, std::string_view source) = 0;
    /// Whether the player of `seat` has this item now, in the inventory or the run's storage; nullopt
    /// when it cannot tell (that player not in the match, the Organize screen open). A gun it says is
    /// gone leaves that seat's run. The seat is the run's: the controller asks for each seat in turn
    /// (an arena's end), so it is never "whoever the adapter acts for now" (a tester, 2026-12-04:
    /// player 2's exotic guns left the run whenever player 1 held no gun of their kind).
    virtual std::optional<bool> Holds(std::int64_t game_item, int seat) { (void)game_item; (void)seat; return std::nullopt; }
    /// One of the run's guns, `weapon` (game item `game_item`): the record the adapter makes or keeps for it is that gun, so
    /// a unique beside its base gun is a second record of the base's item (research/beside.md). Units placed, as Give.
    virtual int GiveWeapon(const WeaponInstance& weapon, std::int64_t game_item, std::string_view source) {
        (void)weapon;
        return Give(game_item, 1, source);
    }
    /// Whether the player of `seat` still has the run's gun `weapon` (its record, or a record of its item in the run's
    /// storage that no other of the run's guns of its base stands for); nullopt when it cannot tell, as Holds.
    virtual std::optional<bool> HoldsWeapon(const WeaponInstance& weapon, std::int64_t game_item, int seat) {
        (void)weapon;
        return Holds(game_item, seat);
    }
};

/// What a chest held (all already applied: supplies credited, items in the inventory).
struct ChestReward {
    bool locked = false;       // keys: no key held, nothing granted (the chest stays shut)
    bool key_used = false;
    std::int64_t supplies = 0;
    std::string item_id;       // catalog item placed, if any
    std::string item_name;
    int item_count = 0;
    std::string weapon_id;     // weapon placed, if any
    std::string weapon_name;
    std::string weapon_rarity;  // its rarity's name (RarityName): the chest card's border
    std::string refined_instance_id;  // a gun refined one tier up (the rarity remake), if any
    std::string refined_name;
    std::string refined_rarity;       // the tier it reached
    std::string charm;         // a charm made it hold a weapon (CharmDef::chest_weapon_every): its name
    int number = 0;            // chests opened this run, this one included
};

/// Where a boss's add (MapBoss phases) comes from: its roster entry on its home map (economy
/// run_rosters guests; else the first map whose roster has it), or another map's boss, with that
/// boss's health (before boss_hp_mult) and that map (its preload). `home` is null when no map knows
/// the class (it comes as the class alone).
struct BossAddSource {
    MapEnemy enemy;
    int hp = 0;
    const MapDef* home = nullptr;
    bool boss = false;
};
BossAddSource FindBossAdd(const Content& content, const std::string& unit_class);

/// START AT (RunController::StartAtArena): the level a run's guns have when it opens at a boss, the most the SHOP's upgrades
/// give (the user, 2026-12-21: "for online direct boss match test we should have fully upgraded fully refined weapons and at
/// least 1 rocket launcher each"; until then a level every four arenas), and the Naira the team gets for one shop: a gun at
/// the shop's reference price and a heal for each of its `seats` players. kStartAtLauncher: the launcher each player has too.
inline constexpr std::string_view kStartAtLauncher = "rocket_launcher";
inline constexpr std::string_view kStartAtSource = "start_at";  // its item grant's source
int StartAtGunLevel(const EconomyConfig& economy);
std::int64_t StartAtNaira(const EconomyConfig& economy, int seats);

class RunController {
public:
    RunController(std::shared_ptr<const Content> content, Profile profile,
                  RunControllerOptions options = {});

    // --- configuration ---------------------------------------------------------------
    void SetCapabilities(Capabilities caps);
    /// Optional online-sandbox selection/eligibility, set before StartRun.
    /// Refused for a persistent profile store or an already-active run. Seats
    /// without a context retain the normal shared-profile behavior.
    Status SetOnlineSeatContext(int seat, OnlineSeatContext context);
    void SetInventory(InventoryPort* port) { inventory_ = port; }
    /// Weapons the adapter can place in the current match (base ids); rewards and the shop
    /// offer only those. Clear with std::nullopt.
    void SetPlaceableWeapons(std::optional<StringSet> bases) { placeable_weapons_ = std::move(bases); }
    /// The mod skins whose mod files the adapter found (SkinDef::mod); the others are NotInstalled.
    void SetInstalledModSkins(StringSet skin_ids) { installed_mod_skins_ = std::move(skin_ids); }
    /// The named guns whose weapon mod's files the adapter found (NamedWeaponDef::mod): a pack unique (needs_mod) is offered
    /// only when listed here; the others are offered either way (with their base gun's look without it).
    void SetInstalledModWeapons(StringSet named_ids) { installed_mod_weapons_ = std::move(named_ids); }
    [[nodiscard]] const StringSet& installed_mod_weapons() const { return installed_mod_weapons_; }
    /// The enemy mods (EconomyConfig::EnemyMod ids) whose files the adapter found in the mods folder: a run plans them from its
    /// start (rm::PlanEnemyMods).
    void SetInstalledEnemyMods(StringSet ids) { installed_enemy_mods_ = std::move(ids); }
    [[nodiscard]] const StringSet& installed_enemy_mods() const { return installed_enemy_mods_; }
    /// Project Bingo runs beside us (the adapter found it, loaded it and it answers), with the parts of it this game has the
    /// memory for (bingo::kCult asks for the 4GB Patch): runs that are no daily and no style run plan those from their start
    /// (EconomyConfig::ProjectBingo). Online (2026-12-25, desk project-bingo-online: "only what both PCs run") the host's
    /// session sets the parts both PCs hold, with or without its boss arenas (El Gigante needs them). Empty: every run is
    /// what it was.
    void SetProjectBingo(StringSet parts) { bingo_parts_ = std::move(parts); }
    /// Its first tests (adapter.json "test_project_bingo"): the cult in arena 2, the Sisters in arena 3, El Gigante offered at
    /// his length's end whatever was beaten.
    void SetProjectBingoTest(bool on) { bingo_test_ = on; }
    /// His Nightmare's test (adapter.json "test_nightmare_gigante"; the Nightmare El Gigante workshop's quick path): El Gigante
    /// is the Nightmare of the first boss arena where he can be (the first length's end), whatever was beaten.
    void SetNightmareGiganteTest(bool on) { nightmare_gigante_test_ = on; }
    /// Nightmare U-8's test (adapter.json "test_nightmare_u8"; the Nightmare U-8 rework workshop's quick path): U-8 is the
    /// Nightmare of the first boss arena where it can be (arena 4), whatever was beaten.
    void SetNightmareU8Test(bool on) { nightmare_u8_test_ = on; }
    /// Nemesis' test (adapter.json "test_nemesis"; the Nemesis as a boss workshop's quick path): with his mod found he is the
    /// first boss arena's boss (arena 4, the simple one of a Nightmare offer), whatever was beaten.
    void SetNemesisTest(bool on) { nemesis_test_ = on; }
    /// Nemesis' arena now (EconomyConfig::Nemesis): the cemetery's key where the fan map plays, else the other's; -1 none.
    [[nodiscard]] int NemesisArena() const;
    /// What of it the arena about to begin can make (bingo::kCult, kSisters, kGiant): the adapter's, once their files are in
    /// memory. A planned part that is not ready leaves its arena an ordinary one (El Gigante's: the map's champion instead).
    /// The Zealots among the Majini (bingo::kZealots) are ready with the cult's files.
    void SetBingoReady(StringSet parts) { bingo_ready_ = std::move(parts); }
    [[nodiscard]] bool BingoReady(std::string_view part) const { return bingo_ready_.count(std::string(bingo::FilesOf(part))) != 0; }
    /// Whether this run (or with none active, an offline one) may have them.
    [[nodiscard]] bool BingoRuns() const;
    /// ... and this part of it.
    [[nodiscard]] bool BingoHas(std::string_view part) const;
    /// What the planned arena wants of it: bingo::kCult, kSisters, kGiant (his own arena, whatever runs), or empty.
    [[nodiscard]] std::string PlannedBingo() const;
    /// What the planned arena has if that cannot come (RunMapNode::taken): its classes load with the stage until the part is
    /// known to fit. Null: no mark.
    [[nodiscard]] const RunMapNode::Taken* PlannedTaken() const;
    /// The arena running (or last run) is Los Iluminados'.
    [[nodiscard]] bool CultArena() const { return run_.active && !run_.arenas.empty() && run_.arenas.back().cult; }
    /// Lists and lets runs start with tester_only characters (an install's "test_character"); off,
    /// they are neither listed by Characters() nor playable.
    void SetTesterCharacters(bool on) { tester_characters_ = on; }
    /// Where the game runs (the adapter's: host, loader, plugins, unlocked, mod version, ...): each pair
    /// joins every run_started event, so the logs say which cell of the test matrix a run covers.
    void SetEnvironment(std::vector<std::pair<std::string, std::string>> tags) { environment_ = std::move(tags); }
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& environment() const { return environment_; }
    /// The arena's boss would die now (its health is gone). With a phase left (MapBoss phases) that
    /// phase starts instead: the boss stays down phase.down_seconds, then gets up with `hp` and the
    /// director brings the phase's adds (AddWave). None: no phase left, the death is real. Each
    /// call uses up one phase; the count starts again with every arena.
    struct BossPhaseStart {
        int index = 0;  // 0-based
        int count = 0;  // the boss's phases in all
        BossPhase phase;
        int hp = 0;     // its health when it gets up
    };
    std::optional<BossPhaseStart> BossWouldDie(double now);
    /// The phases the arena's boss has left this arena (0: none, or no boss arena running): while
    /// any is left, his health never reaches 0 (the adapter keeps his last point and puts him down).
    [[nodiscard]] int BossPhasesLeft() const;
    /// A champion fight's champion (RunMapNode::champion; EconomyConfig::Champions) while its arena runs; nullptr
    /// otherwise. Its health is the arena's boss's (Director::BossHp).
    [[nodiscard]] const EconomyConfig::Champions::Class* Champion() const;
    /// The champion's health share now (the adapter reads it): at each share of Champions::add_at it falls past (each
    /// once), it calls in Champions::adds of the map's regular enemies (Director::AddWave, at `now`). The adds called
    /// now; 0 when none (or no champion fight runs).
    int ChampionHealth(double share, double now);
    /// Ascension's Enraged bosses (AscensionMods::boss_adds): the enemy a boss arena's boss calls in, the run's last regular
    /// arena's most common enemy that travels (a run_rosters guest); nullopt without the debuff, or with no such enemy. The
    /// adapter loads it with a boss stage; BeginArena keeps it for EnragedBossHealth.
    [[nodiscard]] std::optional<MapEnemy> EnragedBossAdd() const;
    /// The boss's health share now (a boss arena with Enraged bosses, no champion fight): at each share of boss_add_at it
    /// falls past (each once), boss_adds of EnragedBossAdd come (Director::AddWave, at `now`). The adds called now; 0 none.
    int EnragedBossHealth(double share, double now);
    /// A mod enemy's call (EnemyMod rule "call_two", the Shrieker: "its call brings two more Majini"): `count` of the arena's
    /// most common regular enemy the director can make. In a regular arena they join its budget (Director::CallIn: the enemy
    /// counter goes up by them, each death takes one off, the arena waits for them); in a boss arena they are the boss's adds.
    /// Online (2026-12-23, desk new-enemies-online) they come out of the arena's count instead (the heartbeat's target is its
    /// opening count): fewer when fewer are left. How many came (0: none could, the director given up or no such enemy).
    int CallReinforcements(int count, double now);
    /// This arena's champion is the run's boss champion (RunControllerOptions::boss_champion), not a map's heavyweight.
    [[nodiscard]] bool BossChampionNow() const { return boss_champion_ && Champion() == boss_champion_.get(); }
    /// The arena's own boss cannot be fought here (online, 2026-12-09, the Online: What's Next workshop: "a boss the guest's PC
    /// doesn't see moving within 15 s turns into that arena's champion fight"): the arena becomes a champion fight on the
    /// same map, its champion the class `champion_class` of EconomyConfig::Champions (its health as a champion fight's at
    /// this arena), its adds `adds` (the commonest first). The boss's spawn is forgotten without a kill (the adapter
    /// removes its unit); the arena still clears on one death, and its boss is not beaten. Only while a boss arena of the
    /// map's own boss runs and nothing of its budget has died.
    Status BossToChampion(std::string_view champion_class, std::vector<MapEnemy> adds, double now);
    /// This arena's boss became its champion fight (BossToChampion).
    [[nodiscard]] bool BossFellBack() const { return boss_fell_back_; }
    /// A boss arena this run may fight (RunControllerOptions::boss_stages).
    [[nodiscard]] bool BossAllowed(int map_key) const;
    /// The champion's phase (1 + the add_at shares it fell past) and its phases in all (add_at's count + 1); 0 when no
    /// champion fight runs.
    [[nodiscard]] int ChampionPhase() const;
    [[nodiscard]] int ChampionPhases() const;
    /// The Executioner's Promise (StopArenaMods::guards; the Next Improvements workshop, 2026-12-10: "An Executioner who can't
    /// be hurt while one of his men stands"): the champion's men still standing or still to come in this champion fight; -1
    /// when no champion fight with men runs. Above 0 he takes no damage (the adapter refuses his hits); at 0 his men are gone
    /// and he falls to one hit (the adapter sets his health). Men the director had to drop (never made) count as gone.
    [[nodiscard]] int ChampionGuardsLeft() const;
    /// ... his men in all (0 without).
    [[nodiscard]] int ChampionGuards() const { return Champion() != nullptr ? guards_total_ : 0; }
    /// What a hit on the champion takes, as a share of its damage (1 all of it): below 1 when a stop gave him more health
    /// (StopArenaMods::champion_hp_mult, "Go for him alone: double health") than the game's health can hold (32000 after the
    /// arena's boss multiplier); the adapter scales his hits by it, so he lasts as long as the stop said.
    [[nodiscard]] double ChampionDamageScale() const { return Champion() != nullptr ? champion_damage_scale_ : 1.0; }
    /// This arena's champion boss (EconomyConfig::Champions::Boss, the New Enemies workshop's q.cboss "route"): a route
    /// champion's title, affixes, the share under which it is enraged and its pauses; or a mod's heavyweight as the champion.
    struct ChampionBossView {
        bool boss = false;      // a champion boss (its title, affixes, phases, enrage and pauses)
        std::string name;       // its name ("Executioner Majini", "Nemesis")
        std::string title;      // "THE BUTCHER"; empty: none
        std::vector<std::string> affixes;
        double enrage_at = 0.0;
        double enrage_speed = 1.0;
        const EconomyConfig::EnemyMod* mod = nullptr;  // a mod's heavyweight
    };
    /// The champion fight's own (name, title, affixes...); nullopt without a champion fight.
    [[nodiscard]] std::optional<ChampionBossView> ChampionBoss() const;
    /// The champion boss can't be hurt and stands still now (pause_seconds after each chunk of its health; the user's note:
    /// "give him also some invulnerability seconds (in which he's inactive) after each chunk").
    [[nodiscard]] bool ChampionPaused(double now) const { return Champion() != nullptr && now < champion_pause_until_; }
    /// The arena now (or its reward after it) is a route champion boss's (offline, and online since 2026-12-21).
    [[nodiscard]] bool ChampionBossNow() const;
    /// The Nightmare boss fought now (rm/nightmare.h, EconomyConfig::Nightmare): what the adapter makes of its boss. nullopt
    /// in any other arena.
    struct NightmareView {
        std::string name;                   // "Nightmare Jill"
        std::vector<std::string> traits;    // RunMapNode::nightmare
        std::vector<std::string> mutators;  // their names
        std::string text;                   // what it does
        const EconomyConfig::Nightmare::Own* own = nullptr;  // its own difficulty
        double speed = 1.0;                 // times its motions
        double enrage_at = 0.0;             // under this share of its health ...
        double enrage_speed = 1.0;          // ... it goes this much faster
        bool burning = false;
        bool vampiric = false;
    };
    [[nodiscard]] const NightmareView* Nightmare() const { return nightmare_ && run_.active && run_.phase == Phase::ArenaActive ? &*nightmare_ : nullptr; }
    /// The arena now, or its reward and shop after it, is a Nightmare boss's (its pay). Not a "?" stop taken right after it:
    /// the run stands on the stop's node by then.
    [[nodiscard]] bool NightmareNow() const;
    /// Its boss is out of the player's reach or in a scene (the adapter, each tick: U-8 up on the ceiling): until let go none
    /// of what it calls in comes, and the wait for its fallen crew's places (crew_refill) stands still.
    void HoldNightmareAdds(bool held) { nightmare_held_ = held; }
    /// Its crew's next pack (Own::crew_packs) comes within Own::crew_warn seconds: the adapter says Own::crew_line once as this
    /// turns true. False without a pack on the clock (none yet, one out, the arena over). While the boss is held the clock
    /// stands still (between DriveNightmare's ticks too). Once true it stays true until that pack comes or the arena ends, so
    /// a hold starting at the edge of the window never says the line twice (online: one rising edge of kCrewSoon a pack).
    [[nodiscard]] bool NightmareCrewSoon(double now);
    /// Seconds until its crew's next pack (Own::crew_packs; the hold's clock as above), -1 without a pack on the clock.
    [[nodiscard]] double NightmareCrewDueIn(double now) const;
    /// The packs of its crew called so far this arena (Own::crew_packs).
    [[nodiscard]] int NightmareCrewPacks() const { return nightmare_packs_; }
    /// Its second boss (nullopt without one); its health in this arena.
    [[nodiscard]] Director::SecondBoss NightmareSecond() const { return director_ ? director_->second_boss() : Director::SecondBoss::None; }
    /// The Nightmare's health is down to `share` of its maximum: its escort, when it has one. Returns how many it called.
    int NightmareHealth(double share, double now);
    /// The boss's first climb is done (the adapter: El Gigante's first Cut): its second boss on call (Own::second_after
    /// "climb") comes now. False when none waits for it. It also comes once the boss fell (DriveNightmare).
    bool CallNightmareSecond(double now, std::string_view why = "the first climb");
    /// The enemy classes the arena ahead needs for its Nightmare, besides the boss (nightmare::Classes): the adapter loads
    /// them with the stage.
    [[nodiscard]] std::vector<std::string> PlannedNightmareClasses() const;
    /// The planned node's Nightmare traits (RunMapNode::nightmare; empty: the boss as it is, or no boss): what the online
    /// partner's PC loads with the stage (NIGHTMARE online).
    [[nodiscard]] std::vector<std::string> PlannedNightmareTraits() const {
        const RunMapNode* node = NodeNow();
        return node != nullptr ? node->nightmare : std::vector<std::string>{};
    }
    /// Whether boss arenas are a simple boss and a Nightmare here (EconomyConfig::Nightmare, offline runs): the menus' words.
    [[nodiscard]] bool NightmareRuns() const;
    /// A skin's gate: its challenge, then (a mod skin) whether its mod is installed.
    [[nodiscard]] CharacterGate SkinGate(const SkinDef& skin) const;
    [[nodiscard]] const Capabilities& capabilities() const { return caps_; }
    void SetEventSink(IEventSink* sink) { sink_ = sink; }
    [[nodiscard]] const Content& content() const { return *content_; }

    // --- meta progression --------------------------------------------------------------
    [[nodiscard]] const Profile& profile() const { return profile_; }
    [[nodiscard]] std::vector<CharacterAvailability> Characters() const;
    /// Menu selection, one perk per category (style, supply, support) per character. The perk
    /// must be enabled, unlocked (or free), usable by the character and not a skin trait or
    /// curse; it replaces the perk held in its category. Saved to the profile.
    Status EquipPerk(std::string_view character_id, std::string_view perk_id);
    /// RANDOM on CHARACTERS (rm/random_pick.h; desk random-character-and-skin). X takes a character out of RANDOM's draw or
    /// puts it back (saved); false when the character is unknown, or when it is the last one left in the draw.
    bool SetRandomLeftOut(std::string_view character_id, bool out);
    /// The next StartRun's seats whose character RANDOM drew (bit i: seat i) and the character it drew for this player (the
    /// next draw's "not twice in a row"); StartRun takes them (RunState::random_seats), any other start forgets them.
    void SetNextRunRandom(int seats, std::string_view drawn) {
        next_random_seats_ = seats;
        next_random_drawn_ = seats != 0 ? std::string(drawn) : std::string();
    }
    /// The run's seats RANDOM drew (0: none, or no run).
    [[nodiscard]] int RandomSeats() const { return run_.active ? run_.random_seats : 0; }
    /// The online leaderboards (rm/receipt.h): the mod's version and the unlocked package, told once by the adapter; a run
    /// during which developer settings were on is marked (until the next run starts) and never posts.
    void SetReceiptContext(ReceiptContext context) { receipt_context_ = std::move(context); }
    void MarkDeveloperRun() {
        if (run_.active) run_developer_ = true;
    }
    [[nodiscard]] bool DeveloperRun() const { return run_developer_; }
    /// START AT (test builds' ONLINE CO-OP row, the Online: Next Moves workshop's B1, 2026-12-11: "The run opens at that boss
    /// with a loadout for its place (guns at its level, Naira for one shop) and posts nothing"): a run just started (StartRun,
    /// its seats added, no arena begun) opens at arena `arena` (2 or more) on the boss arena `stage` of its map's layer
    /// arena - 1. The layers before it are skipped; each shorter length's boss counts as beaten for the plan (its ":hard" in
    /// RunState::ladder_beaten, so a 12-arena run's finale can follow); every seat gets a rocket launcher (kStartAtLauncher) if
    /// it has none and its guns are made ready (ReadyStartAtGuns), the team's Naira gets StartAtNaira; the run is marked a developer run (nothing of it posts). The next BeginArena plays
    /// it. Refused (nothing changed) for any other phase, an arena outside the run, or a stage its layer does not hold.
    /// With Nightmares (NIGHTMARE online, 2026-12-23), `nightmare` picks the boss's Nightmare node or its plain one; a boss of
    /// that arena's length the layer's offer did not draw takes the place of the layer's node of that kind.
    Status StartAtArena(int arena, int stage, bool nightmare = false);
    /// The active seat's guns at StartAtGunLevel and refined as far as the run refines a gun (MaxRefineRarity), their elements
    /// drawn, for a run StartAtArena opened: again after its starting gun is swapped (SwapStartingWeapon). Never lowers one.
    Status ReadyStartAtGuns();
    /// The arena StartAtArena opened this run at; 0 for a run that began at its first.
    [[nodiscard]] int StartedAt() const { return run_.active ? run_start_at_ : 0; }

    // --- achievements (rm/achievements.h) ------------------------------------------------
    /// The catalogue (configs/achievements.json). Without one, or with the unlocked package (ReceiptContext::unlocked),
    /// nothing is counted or earned. Solo and local co-op runs count here, online runs where their earnings are recorded
    /// (RecordOnlineEarnings, BankOnlineEarnings): an online host's session controller has none.
    void SetAchievements(std::shared_ptr<const achievements::Catalogue> catalogue) { achievements_ = std::move(catalogue); }
    [[nodiscard]] const achievements::Catalogue* AchievementCatalogue() const { return achievements_.get(); }
    [[nodiscard]] bool AchievementsCount() const { return achievements_ != nullptr && !receipt_context_.unlocked; }
    /// What CAREER counts that the profile has not banked yet (the run going on) and the characters open.
    [[nodiscard]] achievements::Live AchievementLive() const;
    /// The ones earned since the last call, in order (the toasts, the stage clear's and the run end's lines).
    std::vector<achievements::Earned> TakeAchievements();
    /// The ones earned during the arena that ended last (its stage clear lists them again) and during the run (its end).
    [[nodiscard]] const std::vector<achievements::Earned>& ArenaAchievements() const { return ach_arena_; }
    [[nodiscard]] const std::vector<achievements::Earned>& RunAchievements() const { return ach_run_; }
    /// An online run's on this PC (2026-12-21, its stage clear's and run end's, apart from a solo run's): what recording arena
    /// `arena` of the online run `epoch` earned (RecordOnlineEarnings; null when the last arena recorded is not that one), and
    /// what the run earned here since its first arena recorded this session, its banking's included (null: another run's).
    [[nodiscard]] const std::vector<achievements::Earned>* OnlineArenaAchievements(std::uint64_t epoch, int arena) const {
        return epoch != 0 && ach_online_epoch_ == epoch && ach_online_arena_number_ == arena ? &ach_online_arena_ : nullptr;
    }
    [[nodiscard]] const std::vector<achievements::Earned>* OnlineRunAchievements(std::uint64_t epoch) const {
        return epoch != 0 && ach_online_epoch_ == epoch ? &ach_online_run_ : nullptr;
    }
    /// The player's health at the clear (Last Breath): the adapter tells it just before CompleteArena.
    void NoteClearHealth(double hp, double hp_max);
    /// Blitz (every achievement online, 2026-12-28): an arena of this run cleared in `seconds` took half its par time or less
    /// (an online host's session run says it for the team; a style run has no par).
    [[nodiscard]] bool ArenaHalfPar(double seconds) const;
    /// The run's build feats as its end reads them (solo's run end; online the host's session run in a seat's scope): a
    /// melee-stat build's every stat at its cap (All of It) and the level of the build's uncapped gun (Old Reliable).
    struct BuildFeatFacts {
        bool stats_full = false;
        int top_level = 0;
    };
    [[nodiscard]] BuildFeatFacts BuildFeats() const;
    /// Online (every achievement online, 2026-12-28): a "?" stop taken in the online run `epoch`, counted in this player's own
    /// profile (Wanderer; the host session's run has none) and listed with the run's achievements. Saved.
    void CountOnlineStop(std::uint64_t epoch, int arena = 0);
    /// A blast, a barrel or another hit no player's own weapon made landed on the boss (Sharp is the knife's alone).
    void NoteAchievementBossBlast();
    /// The hour on the player's clock (Night Shift); tests set their own.
    void SetClockHour(std::function<int()> hour) { clock_hour_ = std::move(hour); }
    /// The first look at a profile (AchievementsRecord::welcomed false): seeds the counters its records tell, awards what
    /// it already has (no toasts) and returns how many (the welcome card's number); -1 when welcomed already or not counting.
    int WelcomeAchievements();
    /// The screen was looked at: these are not NEW any more. Saved.
    void MarkAchievementsSeen(const std::vector<std::string>& ids);
    /// Pins one to the profile card or takes it off (rm::achievements::TogglePin). Saved.
    bool ToggleAchievementPin(std::string_view id);
    /// Wears one of the looks the PC-counted ones give (rm/achievement_looks.h; any with `everything`, developer mode) in
    /// its slot, or takes it off when it is worn there. The slot; nullopt when it is no look of theirs. Saved.
    std::optional<season::Kind> WearAchievementLook(std::string_view item, bool everything);
    /// Y on an ACHIEVEMENTS tile (rm::looks::ToggleTile): all its looks on, or off. True: on now. Saved when any.
    bool WearTileLooks(std::string_view tile, bool everything);
    /// Takes the PC's look off `slot` (a server item was worn there: one look a slot). Saved when it changed.
    void ClearAchievementLook(season::Kind slot);
    /// The WARDROBE looked at these: not NEW any more. Saved when it changed.
    void MarkLooksSeen(const std::vector<std::string>& items);
    /// The boards' server's achievements into the profile (rm::achievements::MergeServer); the new ones join the queue.
    /// Saved when anything changed.
    void MergeServerAchievements(const std::vector<achievements::ServerEarned>& list);
    /// Awards what the profile's counts have reached (after something outside a run changed them). Saved when any.
    void AwardAchievements();
    /// A record the boards are done with (posted, there already, or refused for good; rm/leaderboard.h): out of the
    /// profile's outbox, the profile saved. False when it was not there.
    bool DropFromOutbox(std::string_view record);
    Status UnequipPerk(std::string_view character_id, PerkCategory category);
    /// The perks a run of this character starts with: the equipped ones, with the character's
    /// own starting trait standing in for an empty style slot.
    [[nodiscard]] std::vector<std::string> EquippedPerks(std::string_view character_id) const;
    [[nodiscard]] const PerkDef* EquippedPerk(std::string_view character_id, PerkCategory category) const;
    /// Unlocks every character whose challenge the profile stats now meet (character_unlocked
    /// events) and returns their ids. Runs at construction and after each run ends.
    std::vector<std::string> EvaluateCharacterUnlocks();
    /// Spends credits on a character/perk/weapon unlock (tx "unlock:<kind>:<id>") and saves.
    /// Not allowed while a run is active. Rolled back if saving fails.
    Result<UnlockReceipt> PurchaseUnlock(UnlockKind kind, std::string_view id);
    /// Spends `cost` credits on a Rogue soundtrack album (tx "unlock:album:<id>"; its price is configs\music.json's, which
    /// the content does not hold), as PurchaseUnlock does.
    Result<UnlockReceipt> PurchaseAlbum(std::string_view id, std::int64_t cost);
    /// Spends `cost` credits on a Merchant's or announcer's voice pack (tx "unlock:voice:<id>"; its price is
    /// configs\voices.json's), as PurchaseAlbum does.
    Result<UnlockReceipt> PurchaseVoice(std::string_view id, std::int64_t cost);
    // The Credits crates (rm/crates.h; desk card shop, 2026-12-27). Each saves the profile and puts it back as it was when the
    // save fails. Not while a run is on (the menus' SHOP only).
    /// Opens `count` (1 or 5) of a crate (rm::crates::Open; `for_show`: the unlocked package's, nothing spent or kept).
    Result<crates::Opened> OpenCrate(const crates::Catalogue& cat, std::string_view crate, int count, std::uint64_t seed, std::string_view today,
                                     std::string_view now_iso, bool for_show);
    /// Scraps a drop for its Credits (rm::crates::Scrap).
    Result<std::int64_t> ScrapCrateDrop(const crates::Catalogue& cat, std::int64_t serial);
    /// Wears a drop on its gun or takes it off (rm::crates::WearDrop). True: worn now.
    Result<bool> WearCrateDrop(const crates::Catalogue& cat, std::int64_t serial);
    /// Takes the crate drop off `gun` (a season finish was put on it: one a gun). Saved when one was.
    void TakeOffCrateGun(std::string_view gun);
    /// Wears a crate's name look in its slot or takes it off (rm::crates::WearLook). The slot; nullopt for one not owned.
    std::optional<season::Kind> WearCrateLook(const crates::Catalogue& cat, std::string_view item, bool everything);
    /// Takes the crate's name look off `slot` (another look was worn there). Saved when it changed.
    void ClearCrateLook(season::Kind slot);
    /// Buys a taunt (rm::crates::BuyPose; into the set's first empty slot).
    Result<std::int64_t> BuyPose(const crates::Catalogue& cat, std::string_view pose);
    /// The taunts' set (the Taunts workshop, 2026-12-29): a taunt into a slot (rm::crates::SetTauntSlot), a slot emptied, the
    /// stage clear's pick (rm::crates::SetClearPose). Saved.
    Status SetTauntSlot(const crates::Catalogue& cat, int slot, std::string_view taunt, bool everything);
    bool ClearTauntSlot(int slot);
    Status SetClearPose(const crates::Catalogue& cat, std::string_view pose, bool everything);
    /// The SHOP looked at these drops, looks and poses: not NEW any more. Saved when it changed.
    void MarkCratesSeen(const std::vector<std::string>& keys);
    /// The free crates waiting (rm::crates::GiveFree: a Marathon win, a CAREER tier, the first daily of the week).
    [[nodiscard]] int FreeCrates() const { return profile_.crates.free; }
    /// A crash-interrupted run left in the profile (see ActiveRunCheckpoint).
    [[nodiscard]] const std::optional<ActiveRunCheckpoint>& interrupted_run() const;
    /// Banks an interrupted run's pending credits at the death rate (idempotent by run id).
    Result<RunSummary> RecoverInterruptedRun();
    /// Record each confirmed online arena in the owner's profile, independently of the local resume point.
    /// M11b B9: where the online run with this first epoch goes on from (OnlineRunCheckpoint's host, partner, resume and
    /// own), written into its checkpoint (made by its first arena's earnings) and saved. The host's needs a resume.
    Status RecordOnlineResume(std::uint64_t first_epoch, bool host, std::string partner, std::string resume, std::string own);
    /// The part (`own`, or the `previous_own` before it) the online run goes on with, the other dropped and the profile saved:
    /// a saved run that went on with one of them, or the next arena reached (the host's save holds the newest too).
    Status KeepOnlinePart(std::uint64_t first_epoch, const std::string& own);
    /// The fight under way online (card E, 2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): this PC's own
    /// state of it as it goes (its health and bag), kept beside the parts (OnlineRunCheckpoint::fight) until a newer one; the
    /// parts and where the run goes on from (the host's save) stay: the arena is still played again from its start, with this.
    /// Empty: forgotten. The profile is saved; the same again changes nothing. Refused without a part.
    Status RecordOnlineFight(std::uint64_t first_epoch, std::string fight);
    /// The online run the profile can go on with (a checkpoint with its own part, and the host's save when it hosted);
    /// nullptr otherwise.
    [[nodiscard]] const OnlineRunCheckpoint* OnlineContinue() const {
        const auto& cp = profile_.online_run;
        return cp && !cp->own.empty() && !cp->arenas.empty() && (!cp->host || !cp->resume.empty()) ? &*cp : nullptr;
    }
    /// A game start that finds an online run in the profile (the last game closed or crashed before the run's end): the first
    /// epoch of the one to bank now, a checkpoint nothing can go on from (no part of this player's, a host's without its save)
    /// or one whose last arena the team wiped in (the wipe's record came after the run was kept: a run over, banked "died" as
    /// SettleOnlineProfile banks a wipe); nullopt when there is none, or when CONTINUE ONLINE RUN can go on with it
    /// (OnlineContinue): that one stays until CONTINUE, ABANDON SAVED RUN or another online run banks it. Until 2026-12-24
    /// every start banked it, so a guest whose game crashed after the run was kept found no CONTINUE ONLINE RUN (Discord
    /// #bug-reports "not to continue", God-Wesker, 0.4.0).
    [[nodiscard]] std::optional<std::uint64_t> OnlineRunToBankAtStart() const {
        const auto& cp = profile_.online_run;
        if (!cp) return std::nullopt;
        const bool wiped = !cp->arenas.empty() && !cp->arenas.back().rating && !cp->arenas.back().stop;  // BankOnlineEarnings' rule
        if (OnlineContinue() != nullptr && !wiped) return std::nullopt;
        return cp->first_epoch;
    }
    /// `replay`: a saved run that went on plays `arena` again; its earnings replace those recorded for it and after it.
    /// `ascension`: the run's level (the host's), kept with the checkpoint as it is made (BankOnlineEarnings pays it).
    /// `daily`: DAILY FOR TWO's day when the run is that day's co-op daily (kept with the checkpoint as it is made; a run
    /// whose checkpoint names another day, or none, is another run).
    /// `unranked`: the host picked UNRANKED (its lobby's): the checkpoint is marked, and once marked stays so: the run's record
    /// is never sent (BankOnlineEarnings, QueueOnlineReceipt).
    /// `feats`: the arena's feats beyond the record (every achievement online, 2026-12-28), awarded with it.
    /// A cleared arena (not one cut short) of a run whose level has a Cursed start lets go of this PC's player's kept curse
    /// (AscensionRecord::kept_curse's first, as solo's ReleaseKeptCurse; 2026-12-28, "Online: the next batch").
    Status RecordOnlineEarnings(std::uint64_t first_epoch, std::string_view character, int arena,
                                const OnlineArenaEarnings& earnings, bool replay = false, int ascension = 0,
                                std::string_view daily = {}, bool unranked = false, const OnlineArenaFeats* feats = nullptr);
    /// Ascension's Cursed start online (2026-12-28, "Online: the next batch"): the curse this PC's player drew at the start of
    /// an online run (the host's run says it: its curse card's Ascension one), kept as solo's run keeps its own
    /// (AscensionRecord::kept_curse's first) until an arena is cleared (RecordOnlineEarnings), and saved. One of the stops'
    /// curses only; the same again changes nothing.
    Status KeepOnlineCurse(std::string_view curse);
    /// Bank this owner's durable online checkpoint once. Only a verified final uses the completion rate. `facts`: the run's
    /// end as this PC saw it (its length; at a win the host's run end's shopping, curses and purse), for the run's end's
    /// achievements (none: a run left before its end, none counted). The summary has the run's arenas as the record has them
    /// (its board record's, QueueOnlineReceipt).
    Result<RunSummary> BankOnlineEarnings(std::uint64_t first_epoch, bool completed, const OnlineRunFacts* facts = nullptr);
    /// An online run's record for the boards (2026-12-21, the workshop's L): `s` this PC's summary of it (the host's run with
    /// this PC's banking), queued in the outbox as a solo run's is unless it may not post (s.receipt, receipt_queued and
    /// receipt_refusal say). `developer`: this PC had developer settings on during it.
    void QueueOnlineReceipt(RunSummary& s, bool host, std::string_view partner, bool developer, int players = 2, int seat = -1);

    // --- run lifecycle -----------------------------------------------------------------
    /// Fails for unknown, disabled or locked characters or while a run is active. Settles
    /// any interrupted run, resets all temporary state, increments runs_started and saves.
    Status StartRun(std::string_view character_id, std::uint64_t seed);
    /// With a skin (empty id = the character's default skin). Locked skins are rejected.
    Status StartRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id);
    /// With a ladder length (EconomyConfig::Ladder; empty = the first): locked lengths are refused.
    Status StartRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id, std::string_view length_id);

    // --- the daily run (rm/daily.h; the user's pick on the Content Roadmap, 2026-11-30) ----------------------------------
    /// The day's plan: its seed, character, outfit and length (invalid without a daily in the content or for a bad date).
    [[nodiscard]] DailyPlan Daily(std::string_view date) const;
    /// The day can be started now: its plan is valid, no run is active, and it was not played yet that day (or
    /// EconomyConfig::Daily::retries).
    [[nodiscard]] bool DailyOpen(std::string_view date) const;
    /// Starts that day's daily run, alone, on the plan's seed and length (open or not). With
    /// EconomyConfig::Daily::fixed_character the plan's character and outfit, open or not (`character_id` and `skin_id`
    /// empty or naming them); else the player's, gated as StartRun gates them. The day's record counts the attempt at
    /// once (the profile is saved).
    Status StartDailyRun(std::string_view date, std::string_view character_id = {}, std::string_view skin_id = {});
    /// The active run is a daily run.
    [[nodiscard]] bool DailyRun() const { return run_.active && !run_.daily_date.empty(); }
    /// DAILY FOR TWO (2026-12-20, the Online: Next Moves workshop's D1 "pair"; online only): starts that day's co-op daily on
    /// an online run's controller (RunControllerOptions::online, online_run_session.h HostSession): the plan's seed and
    /// length, seat 0 the day's character and outfit and seat 1 the partner's (DailyPlan::partner_*), each with the day's
    /// perks for them, whatever either player has opened or equipped. No attempt is counted here: each PC counts its own
    /// (CountCoopDaily).
    Status StartCoopDailyRun(std::string_view date);
    /// DAILY FOR TWO with three or four players (desk 4-player-online-coop, 2026-12-29): one more seat after StartCoopDailyRun's
    /// two, before the first arena: seat 2 the day's character again, seat 3 its partner's, each with the day's perks for it.
    Status AddDailySeat(std::string_view date);
    /// The active run is a co-op daily (StartCoopDailyRun).
    [[nodiscard]] bool CoopDailyRun() const { return DailyRun() && online_run_; }
    /// DAILY FOR TWO on this player's own profile: the day can be played together now (a plan with a partner seat, and no
    /// co-op attempt that day unless EconomyConfig::Daily::retries; apart from the solo daily's try).
    [[nodiscard]] bool CoopDailyOpen(std::string_view date) const;
    /// Counts this player's co-op attempt of that day as its run starts (`seat` 0 the host's character, 1 the partner's; 2 and
    /// 3 of a group of three or four the day's character and the partner's again),
    /// saved at once; refused when the day is not open (CoopDailyOpen).
    /// The try stays open until its first arena is over (RecordOnlineEarnings: cleared or wiped) or SpendCoopDaily: until then
    /// the day can be started again and is not counted twice (a fault inside arena 1 gives the try back; desk online-3).
    Status CountCoopDaily(std::string_view date, int seat);
    /// This player left the day's co-op daily by choice: its try is used up. Nothing without an open one.
    Status SpendCoopDaily(std::string_view date);

    // --- the style mode (rm/style.h; the user's design on the Content Roadmap's round 2, 2026-12-01) ----------------------
    /// Starts a style run (EconomyConfig::Style), alone, gated as StartRun gates the character and skin: Style::stages
    /// arenas of Style::seconds each, no bosses and no champions; its rewards are boxes (TakeStyleBoxes); it banks no Credits.
    Status StartStyleRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id = {});
    /// The active run is a style run.
    [[nodiscard]] bool StyleRun() const { return run_.active && run_.style; }
    /// A style stage under way: its seconds left (0 once its time is up); nullopt otherwise.
    [[nodiscard]] std::optional<double> ArenaTimeLeft(double now) const;
    /// A style stage's time is up: CompleteArena(now) ends it (IsArenaComplete stays false, its budget being endless).
    [[nodiscard]] bool ArenaTimeUp(double now) const;
    /// The style gauge now: its letter (0 D .. 4 S), how full that letter is, its multiplier (letter 0 and x1 outside a
    /// style stage).
    struct StyleGaugeView {
        int letter = 0;
        double fill = 0.0;
        double mult = 1.0;
    };
    [[nodiscard]] StyleGaugeView StyleGauge(double now) const;
    /// A style stage's missions (rm/missions.h; content().missions()), for the active seat: starts the slot's mission when
    /// its time comes (drawn among those `ctx` allows; the run fills in the gun types, elements, letter and stage), lets the
    /// last one go when its time is up (a miss: the streak starts again) and checks a Climb. Call it often (each frame).
    void MissionTick(double now, MissionContext ctx);
    /// The active seat's player taunted (the game's provoke), `boss_meters` from the arena's boss (-1: none on the field) and
    /// `partner_meters` from the other player (-1: none in the arena).
    void NoteTaunt(double now, double boss_meters = -1.0, double partner_meters = -1.0);
    /// The active seat's player taunted with a live enemy `enemy_meters` away (-1: none; the Taunts workshop's qp-effect,
    /// 2026-12-29): within rating.score.taunt_meters, once each taunt_cooldown seconds a seat, it keeps the score chain going
    /// as a kill would (no points: the chain's window starts again) and a style stage's clock gains taunt_style_seconds (the
    /// cap's). True: it did one of them.
    bool TauntNear(double now, double enemy_meters);
    /// The active seat's mission now: `state` its state (empty `id`: none yet this stage), `slot` the schedule, `next_mult`
    /// the streak's multiplier for the next one done; nullopt outside a style stage or with missions off.
    struct MissionView {
        MissionState state;
        double length = 20.0;
        double next_mult = 1.0;
        double now = 0.0;
        // BonusMission: the seat that picked the card up, and the name of the one waiting after it ("" none).
        int owner = 0;
        std::string next;
    };
    [[nodiscard]] std::optional<MissionView> Mission(double now) const;
    /// Bonus Time picked up (rm/missions.h BonusTimeConfig) by the active seat: a style stage gains its seconds (up to the
    /// cap); a normal arena starts its card for that seat (a card under way ends unpaid; with two players the new one waits for
    /// its end instead), drawn among those `ctx` allows (the run fills in the gun types, the stage, the players standing, the
    /// enemies left and whether it is a boss's arena). What happened: the seconds gained, or 1 for a card started; 2 for one
    /// that waits for the card under way; 0 none possible now; -1 in a boss's arena before its boss is out: the card waits for
    /// it (BonusTick starts the waiting ones).
    double OnBonusTime(double now, MissionContext ctx);
    /// The arena's boss (or champion) as the adapter sees it: on the field and open to damage, its health, and whether the
    /// player whose card waits carries a grenade.
    /// With two players `hp_fraction` and `big_alive` are the player's whose card starts next (BonusNextSeat) and the field's.
    struct BonusBoss {
        bool here = false;
        double hp = 0.0;
        double hp_max = 0.0;
        bool grenades = false;
        bool down = false;  // between two phases: what it had left counts, its health is not read till it is up again
        bool held = false;  // it cannot be hurt now (down, a champion's pause): the card's clock waits
        double hp_fraction = 1.0;
        bool big_alive = false;
    };
    /// The seat whose card starts next (it waits for the boss or for the card under way): BonusTick wants its facts. -1 none.
    [[nodiscard]] int BonusNextSeat() const;
    /// The card under way and those waiting end here, neither paid nor missed (the partner left an online run).
    void EndBonusCards(double now, const char* why);
    /// A normal arena's Bonus Time card: what the seconds and the boss's lost health bring, a waiting card started once the
    /// boss is out, and the card let go when its time is up (missed: the next arena a little harder). Call it often (each
    /// frame).
    void BonusTick(double now, const BonusBoss& boss);
    void BonusTick(double now) { BonusTick(now, BonusBoss{}); }
    /// A map without a `start` of its own (Aheri's: the game puts the players at one of its entrances): the arena's hourglasses
    /// drawn again, the same dice, away from where the players stand (and near them in a boss's arena). Call it once, before
    /// they are placed; nothing on a map with a start.
    void HourglassArrivals(const std::vector<std::array<double, 3>>& players);
    /// Spots of the arena's hourglasses where none can stand (something solid is over them): all of them drawn again, the same
    /// dice, those left out. Before they are placed, as often as the new ones need it.
    void HourglassesElsewhere(const std::vector<std::array<double, 3>>& refused);
    /// A player's weapon hurt the arena's boss: `kind` "melee", "grenade" or the gun's type (Mixed Arsenal).
    void NoteBonusBossHit(std::string_view kind, double now);
    /// The active seat's hit took `damage` of the arena's boss's `hp_max` (Double Trouble).
    void NoteBonusBossHurt(double damage, double hp_max, double now);
    /// Online: a Bonus Time card done on `stage`'s map, counted in this player's own profile (Hourglass Hunter; the host
    /// session's run has none). Saved.
    /// `epoch`: the online run it was done in (since 2026-12-28: listed with that run's achievements, the next stage clear's
    /// and the run end's; 0 none).
    void RecordOnlineBonusMap(int stage, std::uint64_t epoch = 0);
    /// A normal arena's Bonus Time card now (its state; `length` its time); nullopt outside a normal arena, with Bonus Time
    /// off or before the arena's first.
    [[nodiscard]] std::optional<MissionView> BonusMission(double now) const;
    /// RewardSelection of a style run: every box's loot is the player's (a gun or an item with no room pays what
    /// ChooseReward would), then the shop. Once a stage.
    Status TakeStyleBoxes();

    // --- local co-op (ROADMAP M10) -------------------------------------------------------------
    // A run has one seat per player; seat 0 is the player StartRun was called for. Each seat has
    // its own character, skin, build, loadout, perks, weapons, stats, rewards, shop and health
    // (PlayerSeat); the seed, run map, route, supplies, keys and chests are the players'
    // together. Every player-facing call (kills, hits, damage, heals, specials, chests, rewards,
    // the shop, item grants, Snapshot, state()) acts for the active seat: make the player's seat
    // active first (ActivateSeat or SeatScope). A seat's supply transactions are its own (the same
    // perk pays each seat). The run goes to the shop once every seat chose its reward and to the
    // route once every seat left the shop; ChooseRoute decides for everyone. A seat at 0 health
    // (OnPlayerDied while it is active) is down until the next arena, which it starts with
    // EconomyConfig::Coop::revive_health of its health; the run fails when every seat is down.
    // With more than one seat an arena's enemy budget and boss health are scaled (Coop) and the
    // run cannot be resumed (no resume point is saved).
    /// Seats in the active run (1 without co-op; 0 with no run).
    [[nodiscard]] int SeatCount() const;
    [[nodiscard]] int ActiveSeat() const { return run_.active_seat; }
    /// Another player joins a run that has not begun its first arena, with this character and skin
    /// (gated as StartRun gates them). Two skins of one game costume slot are taken: the later
    /// player wears their own look beside the slot's (rm/costume_looks.h).
    Status AddSeat(std::string_view character_id, std::string_view skin_id);
    /// AddSeat's body. `day`: a co-op daily's partner seat, its character and outfit the plan's, opened or not.
    Status AddSeatAs(std::string_view op, std::string_view character_id, std::string_view skin_id, const DailyPlan* day);
    /// Makes `seat` the one the player-facing calls act for. Cheap (swaps); no event.
    Status ActivateSeat(int seat);
    [[nodiscard]] bool SeatDown(int seat) const;
    /// The seats that came back at this arena's start since the last call (their health is the
    /// adapter's to set: EconomyConfig::Coop::revive_health of the maximum).
    std::vector<int> ConsumeRevivedSeats();

    /// The ladder for the menu: every length in order, with what the profile has opened.
    struct LadderLengthView {
        std::string id;
        std::string name;
        int arenas = 0;           // without the finale's
        bool open = false;        // can be played
        bool hard_open = false;   // its hard boss is offered (its easy one beaten)
        bool nightmares = false;  // ... which is a Nightmare (NightmareRuns)
        bool finale_possible = false;  // the finale can follow its boss (in a run beating the needs_hard bosses)
        bool easy_beaten = false;
        bool hard_beaten = false;
        bool endless = false;     // the endless length (EconomyConfig::Ladder::Endless; arenas 0), last
        int boss_every = 0;       // endless: a boss every this many arenas
        std::string unlocked_by;  // what opens it (a beaten key; empty: open)
    };
    [[nodiscard]] std::vector<LadderLengthView> LadderLengths() const;

    // --- Ascension (rm/ascension.h; the user's Ascension Workshop, answered 2026-12-07) ---------------------------------
    /// The levels there are (EconomyConfig::Ascension::Levels; 0 without the section).
    [[nodiscard]] int AscensionLevels() const;
    /// The highest level this profile has open: 0 until the Ascension's unlock key is beaten, then at least 1.
    [[nodiscard]] int AscensionOpen() const;
    /// The level the next run plays at: the profile's pick (the highest open when none), at most the highest open.
    [[nodiscard]] int AscensionPick() const;
    /// Picks the level the next runs play at (0 .. AscensionOpen); saved to the profile.
    Status SetAscensionPick(int level);

    // --- UNRANKED (the Unranked runs for mods workshop, 2026-12-24) ------------------------------------------------------
    /// RANKING on RUN LENGTH, DAILY RUN and STYLE RUN: the next run starts UNRANKED (its mods free, its record never sent;
    /// RunState::unranked). The profile keeps the last pick.
    [[nodiscard]] bool UnrankedPick() const { return profile_.unranked_pick; }
    /// Saves RANKING's pick to the profile.
    Status SetUnrankedPick(bool unranked);
    /// A level's debuff (1-based; nullptr outside the ladder's levels).
    [[nodiscard]] const EconomyConfig::Ascension::Debuff* AscensionDebuff(int level) const;
    /// The highest level a character has won a climbing run at (0: none).
    [[nodiscard]] int AscensionWon(std::string_view character_id) const;
    /// The active run's level (0: none, and outside a run) and what its debuffs come to.
    [[nodiscard]] int RunAscension() const { return run_.active ? run_.ascension : 0; }
    [[nodiscard]] const AscensionMods& Ascension() const;
    /// The Credits a run at `level` pays, times this (1 + credits_per_level a level).
    [[nodiscard]] double AscensionCreditsMult(int level) const;
    /// The active run is one a win of which climbs (a climb length, or endless; never a daily or style run).
    [[nodiscard]] bool AscensionClimbRun() const;

    /// The active run is the endless length's.
    [[nodiscard]] bool EndlessRun() const;
    /// Endless: the boss arena choices at `arena` (a multiple of boss_every; 1-based), in the order
    /// the run map offers them, and their health multiplier there.
    [[nodiscard]] std::vector<int> EndlessBossesAt(int arena) const;
    /// ... and its health multiplier: the length's whose turn it is (a scrambled arena, EconomyConfig::Ladder::Endless
    /// scramble_after: the length of `map_key`, the boss chosen), with boss_hp_per_round more each time round.
    [[nodiscard]] double EndlessBossHpMult(int arena, int map_key = -1) const;
    /// Marks the active run failed ("abandoned"); call EndRun afterwards to bank.
    Status AbandonRun(double now);

    // --- going on with a run (2026-11-07: long runs must survive a crash or a quit) ----------
    /// Before the run's first arena (Idle), between two arenas (an arena's results, its reward, the shop, the next route,
    /// a "?" stop: rm::ResumesBetweenArenas) or before the next arena (its route chosen): the run is written into the
    /// profile's active run as the point it goes on from, with `adapter_state` (JSON the adapter reads back: what the
    /// player carries). Saves the profile. Refused during an arena and once the run is over.
    Status SaveResumePoint(std::string adapter_state);
    /// No run active and the profile holds one with a resume point.
    [[nodiscard]] bool CanResumeRun() const;
    /// The profile's run again where it was saved: before an arena (route selection with its route chosen; the first arena
    /// from Idle), the random streams drawn anew for that arena; or between two arenas, at the phase it was left in with
    /// the same offers (its reward, its shop, its route choices, its stop), the streams drawn anew by the run's resume
    /// count so later draws never repeat what was shown. The character rebuilt from content (skin and perk builds),
    /// cooldowns ready. Returns the adapter's state saved with it. Fails when the content no longer has its character or
    /// skin.
    // A movement option specific to local player two only counts if the save has that seat.
    Result<std::string> ResumeRun(bool secondPlayerMovement = false);
    /// The active run's match was left (a quit, a crash's aftermath): the run stops without being
    /// settled and goes on later from its resume point (the arena it was in is played again; a
    /// screen between arenas comes back as saved). `reason` goes in the RunSuspended event.
    /// Fails without a resume point (the caller abandons it instead).
    Status SuspendRun(double now, std::string_view reason = "unknown");

    // --- the Cheaters workshop (2026-12-17) ----------------------------------------------------
    /// During an arena (ArenaActive): the adapter's state of the fight as it goes (JSON as SaveResumePoint's: the players'
    /// health and grid now) kept in the profile's active run, which is saved. CONTINUE RUN after the fight was left (QUIT,
    /// RETRY, SAVE AND LEAVE, Alt+F4, the Task Manager) plays the arena again from it, no Untouched bonus there (ResumeRun).
    /// Refused outside an arena or without the run's checkpoint.
    Status NoteFight(std::string adapter_state);
    /// At the game's start, the last session ended in a real crash (the mod's crash filter, the game's fatal error): a fight
    /// under way in the saved run comes back as before it (ResumeRun's clean restart, as before the workshop). True when there
    /// was such a fight. Saves the profile. Refused once the fight was found left (NoteFightLeft): a later session's crash is
    /// not the fight's.
    bool NoteFightCrashed();
    /// At the game's start, the last session ended without a real crash (or SuspendRun left the fight): the fight stays left
    /// for good. True when it was newly marked. Saves the profile.
    bool NoteFightLeft();
    /// What CONTINUE RUN does with the saved run: 0 nothing special (before or between arenas), 1 a fight left (played again
    /// with its health and ammo, no Untouched), 2 a fight a crash ended (played again as before it).
    [[nodiscard]] int SavedFightKind() const;
    /// The seal (Profile::seal_serial; the adapter keeps the highest one written to disk outside the profile, by seal_id()):
    /// `sealed` ahead of this profile's (by more than `slack`, 1 after a load from the .bak copy) means an older save was put
    /// back. A run in it plays on, off the boards (RunState::save_mismatch); the profile's count catches up with the seal.
    /// True on a mismatch. Saves the profile then.
    bool CheckSeal(std::uint64_t sealed, std::uint64_t slack = 0);
    /// The profile's seal id, made on first use (16 hex digits).
    const std::string& SealId();
    [[nodiscard]] std::uint64_t SealSerial() const { return profile_.seal_serial; }
    /// The rule files (rm/rule_files.h) are not the shipped ones: every run of this game is marked (RunState::rules_changed):
    /// it pays Credits, never a board. `files`: their names, for the menu and the log.
    void SetRulesChanged(std::vector<std::string> files);
    [[nodiscard]] const std::vector<std::string>& RulesChanged() const { return rules_changed_; }
    /// Built-in walking or Enhanced Movement puts runs on the WITH EM boards. A marked run keeps
    /// its category when walking is switched off. It still posts and pays as any run.
    void SetEnhancedMovement(bool running);
    [[nodiscard]] bool EnhancedMovement() const { return enhanced_movement_; }
    /// Called while this PC plays an online arena. Remember its category before the first
    /// award, and on an existing save even if the player leaves before the next award.
    void NoteOnlineMovement(std::uint64_t first_epoch);
    /// A trainer's mark seen during the active run ("hit_no_health", "endless_magazine", "fast_fire"): counted in the run and
    /// its record; the server holds such a run for a look. Nothing outside the game is looked at.
    void NoteMark(std::string_view kind);
    /// A safety net caught a stuck run (the adapter's safety_nets.h, 2026-12-09: "every rescue writes why it fired in the
    /// log and the run's history"): a Rescue event with the net, why and the time, in the active run (or, after its end, the
    /// run that just ended: a run's end that never comes).
    void RecordRescue(std::string_view net, std::string_view why, double now) const;
    /// Valid from Idle with a fresh run (first arena) or RouteSelection after ChooseRoute.
    Status BeginArena(double now);
    KillOutcome OnEnemyKilled(const KillEvent& kill, std::vector<HealRequest>* owner_heals = nullptr);
    void OnPlayerDamaged(const DamageEvent& damage);
    /// Fails the run (no further arenas). Pending credits are banked at the death rate by EndRun.
    Status OnPlayerDied(double now);
    OutgoingResult ComputeOutgoingMultiplier(const HitContext& hit);
    IncomingResult ComputeIncoming(const IncomingContext& incoming);
    /// The active seat's incoming damage now (ComputeIncoming's own numbers), for a player whose hits land elsewhere.
    [[nodiscard]] IncomingProfile MakeIncomingProfile() const;
    /// A healing item's heal: scaled by the build's heal_mult; one of at least heal_buff_fraction
    /// of max health starts the build's invulnerability and damage buff. Needs an active run.
    HealOutcome OnPlayerHealed(const HealContext& heal);
    /// The build's special (cooldown, arena limit) for the HUD: the button `slot` (0..kFormSlots-1; 3 and up only while
    /// transformed).
    [[nodiscard]] SpecialState Special(double now, int slot = 0) const;
    /// Uses the build's special during an arena: NotEligible without one, while it cools down or
    /// before its arena limit allows it; a dash also starts its invulnerability. The adapter
    /// performs the move itself; `cooldown_scale` (> 0) lengthens or shortens this use's cooldown
    /// (a dash build's stronger moves recover longer). `slot` 1 is the build's special_2, with
    /// its own cooldown and arena limit; 2 a charm's transformation of its own; while transformed, its moves on 0..6.
    /// `busy_seconds`: how long the move plays (the adapter's estimate): its recharge starts after it, or when
    /// SpecialMoveOver says it ended. A transformation that spends its stacks takes them; an "end" move ends it.
    Status UseSpecial(double now, double cooldown_scale = 1.0, int slot = 0, double busy_seconds = 0.0);
    /// The move UseSpecial started on `slot` (`form`: a transformation's move) is over now: its recharge starts.
    void SpecialMoveOver(double now, int slot, bool form);
    /// The use UseSpecial made on `slot` this arena gave nothing (Josh's Call for Backup with nobody able to come: the Two
    /// Joshes workshop, 2026-12-23, "keep his charge"): it is ready again, its arena limit and clock as if unused. NotEligible
    /// when that special was not used this arena, or holds counted charges (those are not given back).
    Status GiveBackSpecial(double now, int slot = 0);

    // ---- The character skills (configs/skills.json; the Character Skills workshop, 2026-12-10) ----
    /// The button of the active seat's skill (-1: none) and its shop level (0..2).
    [[nodiscard]] int SkillSlot() const { return run_.active ? run_.character.build.skill_slot : -1; }
    [[nodiscard]] int SkillLevel() const;
    /// How much harder the special on `slot` hits now: 1, or 1 + SkillsConfig::harder once the move is Lv 3 (and its
    /// levels hit harder, MoveUpgrade::harder). The adapter scales the move's damage, heal, length or shots by it.
    [[nodiscard]] double SkillPower(int slot = 0) const;

    // ---- Each move's own levels (the Skills Upgrade workshop, 2026-12-27) ----
    /// The levels of the build's own move on `slot` (skills.json "moves": its kind, or kind@character); null: it has none.
    [[nodiscard]] const MoveUpgrade* MoveUpgradeOf(int slot) const;
    /// The move on `slot`'s level: 0 (Lv 1) to 2 (Lv 3); 0 for a move without levels.
    [[nodiscard]] int MoveLevel(int slot) const;
    /// Whose tricks the move on `slot` has (MoveUpgrade::trick, else its kind; "" without levels): the adapter's switch.
    [[nodiscard]] std::string MoveTrick(int slot) const;
    /// How many of the build's moves have levels (the shop's prices go by it, SkillsConfig::PricesFor).
    [[nodiscard]] int LevelledMoves() const;
    /// The move on `slot`'s charge at its level: Chris's Haymaker holds two at Lv 2, the slide a third at Lv 3, Claire's
    /// Biker Charge two charges, Krauser's arm a long clock, Midnight Wesker's dash three in a row; a "charges" one's
    /// seconds a quarter shorter with Lv 2's boost.
    [[nodiscard]] SkillCharge MoveCharge(int slot) const;
    /// Its recharge's seconds at its level, before a use's scale (Lv 2's boost a quarter off a clock).
    [[nodiscard]] double MoveCooldown(int slot) const;
    /// Every move's level in one byte, two bits a button (the online heartbeat), and the guest's mirror of it.
    [[nodiscard]] std::uint8_t PackedMoveLevels() const;
    void MirrorMoveLevels(std::uint8_t packed);
    /// The adapter's word that a move's trick paid off in the run: Cobra Chain's last blow killed (`share` 0.5: half the
    /// next chain back, Lv 3), an enemy dashed through by Piers (`kills` 1 toward Overcharge, Lv 3).
    void MoveRefund(double now, int slot, double kills, double share = 0.0);
    /// The first of the active seat's buttons whose move has `trick` (MoveTrick), -1 none.
    [[nodiscard]] int MoveSlotOf(std::string_view trick) const;
    /// The character's skill is its own special (skills.json own_special: Claire's charge, Krauser's arm): its uses are the
    /// special's, never sent to the host as a skill use, so an online guest's shadow keeps its clock and charges itself.
    [[nodiscard]] bool SkillIsOwnSpecial() const;
    /// Claire's Harvardville: her special that many seconds sooner (its clock, or from Lv 2 its next charge).
    void RefundSpecialClock(double seconds);
    /// How many arenas apart the move on `slot` can be used (SkinSpecial::every_arenas; Josh's Backup every arena at Lv 3).
    [[nodiscard]] int MoveEveryArenas(int slot) const;
    /// The partner's skill keeps the active seat's player untouchable until `until` (Rebecca's Field Surgery at Lv 2).
    /// `unstoppable`: the hits meanwhile take no reaction either, and grabs break (Midnight Wesker's dodge and its kick).
    void GuardUntil(double until, bool unstoppable = false);
    /// Excella's Disco Spin at Lv 2: `floored` enemies its blow floored pay kSpinPaysEach Naira each (the team's, as a kill's);
    /// what it paid.
    std::int64_t MovePays(double now, int slot, int floored);
    static constexpr std::int64_t kSpinPaysEach = 100;
    /// G-Virus Surge at Lv 2: each kill in it adds a second, up to this long from its use (the Sherry surge rework, 2026-12-27).
    static constexpr double kSurgeMostSeconds = 16.0;
    /// A gun's damage away from its player (Josh's Backup at Lv 2: Sheva carries it): its base's share times its level's and its
    /// damage affixes' bonus, none of the player's own.
    [[nodiscard]] double GunShare(const WeaponInstance& w) const;
    /// The active seat's best gun by GunShare (a game gun; no launcher, bow, flamethrower or melee weapon), null none.
    [[nodiscard]] const WeaponInstance* BestGun() const;
    /// An online guest's skill, mirrored from the host's count for its seat (the host counts its kills and the damage
    /// it takes): charges, the way to the next (`fraction` of what it needs), the shop level and a long clock's seconds
    /// left. While uses of the guest's own wait for the host (`pending`), its charges and clock stay its own.
    void MirrorSkill(double now, int charges, double fraction, int level, double long_left, bool pending);
    /// The host applies an online guest's use of its skill on the guest's seat (the active one): a charge spent, and
    /// what the skill does in the run (Lucky Break's crits, Assassin's Mark's window). False: nothing to spend.
    bool HostUsesSkill(double now);
    /// The active seat's skill full at once (Sherry's G-Virus: a get-up gives her the surge, the Sherry surge rework
    /// 2026-12-27): its counted charges all there, or its clock run out. False: no skill, or full already.
    bool FillSkill(double now, std::string_view source);
    /// The active seat's get-up fills its skill (the perk a cheat death would use has fill_skill): an online host fills its
    /// guest's when the guest says it got up (the guest counts its own get-ups).
    [[nodiscard]] bool GetUpFillsSkill() const { return MakeIncomingProfile().fill_skill; }
    /// The active seat's G-Virus Surge: its seconds still to run (0: none), and when it began (RunState::surge_until).
    [[nodiscard]] double SurgeLeft(double now) const {
        return run_.active && now < run_.surge_until ? run_.surge_until - now : 0.0;
    }
    // A verified local item use or a bound, deduplicated online use from the owner.
    // Gas Grenade uses stock, leaving the skill clock free for Lady Death's
    // unhurt count (0..19) or remaining tenths (20 + 1..200).
    // A health cost can end Lady Death's streak without counting as an enemy hit.
    void NoteHealthLoss() { run_.unhurt_kills = 0; }
    [[nodiscard]] double BasketMultiplier() const { return 1.0 + 0.2 * run_.basket_stacks; }
    [[nodiscard]] int LadyDeathClock(double now) const;
    void MirrorLadyDeath(int clock, double now);
    bool EatGoldenEgg();
    bool TriggerFifthSurvivor();
    [[nodiscard]] double SurgeStarted() const { return run_.surge_started; }
    /// An online guest's shadow: its surge as the host counts it (each kill in it adds a second from Lv 2), `left` seconds.
    /// Taken when it says over half a second more than this machine's own count (the byte is tenths; a message's delay
    /// alone is less, a kill's second more).
    void MirrorSurge(double now, double left);

    // ---- Charms (CharmDef; the Perk Workshop's picks, 2026-11-24) ----
    /// The adapter's report: the charms (CharmDef ids) the active seat's player carries now.
    void SetCarriedCharms(std::vector<std::string> ids);
    [[nodiscard]] bool CharmCarried(std::string_view id) const;
    /// What the carried charms' kill stacks add to the run stats now (damage, defense, crit, move_speed).
    [[nodiscard]] RunStats CharmStats() const;
    [[nodiscard]] int CharmStacks() const { return run_.charm_stacks; }
    /// M11b B6 (2026-11-29): a shadow of an online guest's own seat, a run with no profile store that is never ticked:
    /// the arena the host runs is on (`active`, its number `arena`) or over, so the seat's specials can be used; and its
    /// charm stacks are the host's count for that seat (kills and hits count there). NotEligible for a run with a store.
    /// `now` (>= 0): when its arena ends or another begins, a transformation ends then (as CompleteArena's does).
    Status MirrorOnlineArena(int arena, bool active, double now = -1.0);
    void MirrorCharmStacks(int stacks);
    /// M11b B6: the active seat's player (an online guest) transformed, or ended it, on its own machine: its stacks are
    /// `stacks` now and none are gained until `until`. `started` (>= 0): it began then (a transformation, not its end):
    /// the seat's kills feed the held window as they feed the guest's form (FeedTransformation).
    void MirrorTransformation(int stacks, double until, double started = -1.0);
    /// Kills feed the transformation (CharmTransform::kill_seconds, the Uroboros Wesker Oomph workshop, 2026-12-10): `kills`
    /// more while it lasts and before its end begins add their seconds, up to its longest from its start; a mirrored one
    /// (an online guest's, on the host) holds the seat's stacks that much longer. The seconds added (0: none).
    double FeedTransformation(double now, int kills);
    /// An online guest's shadow has no kills of its own (Twin Fury rebuilt, 2026-12-14): the host's count of the seat's new
    /// kills charge the build's counted specials and shorten a long clock as its kills would (not the character skill's:
    /// MirrorSkill keeps the host's count of it), and take SkinBuild::special_refund_per_kill off the special's recharge. The
    /// kills taken (0: no arena on).
    int FeedSpecials(double now, int kills);
    /// What the transformation's hits are worth this arena (CharmTransform::damage_grows): 1 + the ladder's toughness a step
    /// from its growth_from_arena on, as the enemies grow; 1 without.
    [[nodiscard]] double FormDamageScale() const;
    /// A grab is broken at once: the build's own rule, or a carried charm's (at `now`: a transformation's too).
    [[nodiscard]] bool BreaksGrabs() const;
    /// ... and while a move is unstoppable (no_reaction_until: Twin Fury's, a dodge's, Krauser's arm, the G-Surge).
    [[nodiscard]] bool BreaksGrabs(double now) const { return BreaksGrabs() || Transformed(now) || now < run_.no_reaction_until; }
    /// A move's no-flinch seconds (no_reaction_until): an online guest's hits take the host's numbers, and no reaction then.
    [[nodiscard]] bool Unstoppable(double now) const { return run_.active && now < run_.no_reaction_until; }

    /// The build's elements a gun of `base_id` carries (gun_elements, on its gun_elements_categories).
    [[nodiscard]] std::vector<Element> BuildElements(std::string_view base_id) const;
    /// The build's own elements (gun_elements): never a gun's own.
    [[nodiscard]] std::vector<Element> BuildElements() const;

    // ---- A charm's transformation (CharmTransform: Midnight Wesker's Uroboros, 2026-11-24) ----
    /// The carried charm whose transformation the run's skin has (nullptr: none).
    [[nodiscard]] const CharmDef* TransformCharm() const;
    /// It is ready on its button now: the skin, the charm carried with its stacks, cooled down, an arena on.
    [[nodiscard]] bool TransformReady(double now) const;
    /// While it lasts: no damage, no hit's reaction (IncomingResult::no_reaction), every grab broken, the other
    /// button its attack. It ends with the arena.
    [[nodiscard]] bool Transformed(double now) const;
    [[nodiscard]] double TransformedLeft(double now) const;
    /// What the special button `slot` does now: its own special, the transformation while that is ready, its
    /// attack on the other button while transformed. UseSpecial uses it, and starts the transformation.
    [[nodiscard]] const SkinSpecial& ActiveSpecial(double now, int slot) const;

    /// A perfect dodge's reward (Classic Jill): her next `count` shots crit; `mult` > 0: they crit for that much
    /// (Leon's Lucky Break: three times).
    void GrantSureCrits(int count, double mult = 0.0);
    /// Ada's Assassin's Mark: until `until` a gun hit kills an enemy (no boss) under `below` of its health.
    [[nodiscard]] bool Executes(double now) const { return run_.active && now < run_.execute_until; }
    [[nodiscard]] int SureCrits() const { return run_.sure_crits; }
    /// The gun a supply perk gave in place of the starting gun of its kind (SwapStartingWeapon; the
    /// Perk Workshop's "doesn't start with 2 weapons of the same type"): the adapter puts it in the
    /// hands and takes the starting gun away. Empty: none.
    [[nodiscard]] const std::string& StartingGunReplacedBy() const { return run_.starting_gun_replaced_by; }
    [[nodiscard]] bool Invulnerable(double now) const { return run_.active && now < run_.invulnerable_until; }
    /// The acting player's perks that do something at this moment, the one that just saved them first, then as they are held.
    /// `hp_fraction`: their health now (0..1); none: as the last hit found it. Empty out of a fight.
    [[nodiscard]] std::vector<ActivePerk> ActivePerks(double now, std::optional<double> hp_fraction = std::nullopt) const;
    /// Score climb: how long `seat` has gone without a hit in the arena under way (0 outside one).
    [[nodiscard]] double ScoreCleanSeconds(double now, int seat) const {
        const ArenaMetrics* a = CurrentArena();
        if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr || seat < 0 || seat >= 4) return 0.0;
        return now > a->seat_last_hit[static_cast<std::size_t>(seat)] ? now - a->seat_last_hit[static_cast<std::size_t>(seat)] : 0.0;
    }
    /// The current arena's enemy threat level (economy enemy_threat; 0 without a director or levels).
    [[nodiscard]] int ArenaThreatLevel() const { return director_ ? director_->threat_level() : 0; }
    /// Sum of queued heal fractions (capped at 1.0).
    [[nodiscard]] double PendingHeal() const;
    /// Items earned by perks since the last call (item_on_kill / item_on_arena_clear).
    std::vector<ItemGrant> ConsumeItemGrants();
    /// Only those queued from place `first` on (online: what one kill gave its player), the others left for ConsumeItemGrants.
    std::vector<ItemGrant> TakeItemGrantsFrom(std::size_t first);
    std::vector<HealRequest> ConsumeHealRequests();
    /// Lets go of the kills' heals waiting (HealRequest::on_kill), the others kept: the adapter calls it while the player is
    /// alive at full health, so a kill's heal is now or never (Discord "jill battlesuit no animation online", 2026-12-21:
    /// Field Medic's heals kept at full health put the next hits back at once). Returns how many went.
    int DropKillHeals();

    [[nodiscard]] bool IsArenaComplete() const;
    [[nodiscard]] int RemainingEnemies() const;
    /// Requires ArenaActive and IsArenaComplete(). Grades the arena, awards clear supplies,
    /// accrues credits, generates the reward offer (none after the final arena) and moves to ArenaResults.
    /// ArenaEnd::Cut (END THIS ARENA on the RUN card, the user's pick in the Smaller Improvements workshop, 2026-12-09:
    /// "pays for what you killed, without the clear bonus, so it can't be used to skip arenas"): whatever is left standing,
    /// the kills' Credits only: no clear Naira, no clear Credits, no clear bonuses or perks' clear payouts, rating C.
    Result<ArenaResult> CompleteArena(double now, ArenaEnd end = ArenaEnd::Cleared);
    /// ArenaResults -> RewardSelection, or RunComplete after the final arena.
    Status ContinueToRewards();

    [[nodiscard]] const std::vector<RewardChoice>& RewardOffer() const { return run_.reward_offer; }
    /// Spends a reroll token to regenerate the current offer (RewardSelection, before choosing).
    Status RerollReward();
    /// Exactly once per arena; a second call fails with AlreadyChosen. Moves to Shop.
    Status ChooseReward(std::size_t index);

    [[nodiscard]] const std::vector<ShopOffer>& ShopOffers() const { return run_.shop_offers; }
    [[nodiscard]] bool CanShop() const;
    /// Validates phase, index, not-yet-bought and balance; debit and grant are all-or-nothing.
    /// A weapon the skin's build cannot use is refused (NotEligible).
    /// A network owner can take delivery of this purchase's heal through owner_heal.
    /// Other queued heals stay with the run. Local callers drain their normal queue.
    Status Purchase(std::size_t index, std::optional<HealRequest>* owner_heal = nullptr);
    /// New shop stock for free while the skin's build has free rerolls left this visit
    /// (SkinBuild::free_shop_rerolls, reset on entering the shop); NotEligible otherwise.
    Status RerollShop();
    /// What the shop's next NEW STOCK costs: 0 while the build's free ones last, -1 when there is
    /// none (outside the shop, or no paid restock configured).
    [[nodiscard]] std::int64_t ShopRestockPrice() const;
    /// Shop -> RouteSelection (route choices are generated here).
    Status LeaveShop();
    /// The way back from the run map to the shop (2026-12-22, the user: "you should be able to go back from the map to the
    /// shop in case you missclicked"): the active seat left this arena's shop and no route is chosen yet. Not after a "?"
    /// stop's result (the run has moved past that shop) nor at a stop's pick (no shop after it).
    [[nodiscard]] bool CanReturnToShop() const;
    /// RouteSelection -> Shop for the active seat (CanReturnToShop): its shop as it left it (the same offers, what it bought,
    /// its NEW STOCK count and free rerolls; no new stock, no loan again). The route choices drawn on leaving stay, their
    /// curses too, so going back and forth never draws them again. WrongPhase otherwise.
    Status ReturnToShop();

    [[nodiscard]] const std::vector<RouteChoice>& RouteChoices() const { return run_.route_choices; }
    /// Once per RouteSelection; grants the route's curse if it carries one and moves the run
    /// map to the chosen node. A "?" node (rm/stops.h) goes to Phase::Stop with its stop drawn.
    Status ChooseRoute(std::size_t index, double now = 0.0);

    /// The "?" stop met now (Phase::Stop), else null.
    [[nodiscard]] const StopDef* CurrentStop() const;
    /// Whether choice `index` can be taken now: its Naira cost paid from the run's, its item held (`has_item`).
    [[nodiscard]] bool StopChoiceOpen(std::size_t index, bool has_item) const;
    /// Takes choice `index` of the stop met now: its cost paid, its chance rolled (its own stream), its outcome applied;
    /// a pick goes to RewardSelection (no shop after it), a fight to RouteSelection with its arena chosen, the rest to
    /// RouteSelection for the next layer. The outcome's line is RunState::stop_result.
    Status ChooseStop(std::size_t index, bool has_item, double now = 0.0);
    /// What the stops asked of the adapter since the last call.
    std::vector<StopRequest> ConsumeStopRequests();
    /// The stops this run meets: content's, or an online run's own (OnlineStops: the ones whose every choice works between
    /// two machines; 2026-12-09, the Online: What's Next workshop, q-stops "next").
    [[nodiscard]] const StopsConfig& Stops() const;
    /// An online run's stops left out of its pool and why (empty offline).
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& StopsLeftOut() const { return stops_left_out_; }
    /// The current arena's stop changes (rm/stops.h), or null.
    [[nodiscard]] const StopArenaMods* ArenaStopMods() const;
    /// The Quartermaster's Bet (StopArenaMods::round_pay): the adapter's count of the rounds in the team's guns and bags,
    /// kept while the arena runs (the HUD's) and taken again just before CompleteArena, which pays them. Ignored outside an
    /// arena with a bet on it. A negative count (the adapter could not read the grids) leaves the last one standing.
    void NoteRoundsKept(int rounds);
    /// The Signal Flare's hold fight (StopArenaMods::hold_seconds): where its ring stands in the current arena (none: no
    /// hold fight, or no spot for it) and the seconds it has been held.
    [[nodiscard]] std::optional<std::array<double, 3>> HoldRing() const;
    [[nodiscard]] double HeldSeconds() const;
    /// The adapter's word that a standing player was in the ring for `seconds` more (the clock waits while nobody is, and
    /// while the game is paused). The arena ends on ArenaTimeUp once it has been held long enough. Ignored outside a hold.
    void NoteHold(double seconds);
    /// The Signal Flare's crate in the current arena (StopArenaMods::crate): where it landed while it is still to be broken
    /// open (none: no crate, taken, or no spot for it).
    [[nodiscard]] std::optional<std::array<double, 3>> StopCrateSpot() const;
    /// The adapter broke the crate open: every seat is owed its pick after the arena's reward. True the first time.
    bool TakeStopCrate();
    /// The Quartermaster's Bet's drops (StopArenaMods::no_ammo_drops, no_herb_drops): whether the current arena keeps
    /// `game_item` out (ammo 0x02xx; on Double or nothing healing 0x03xx too). The run's own items leave it out as the
    /// ground drops do (the workshop: "nothing drops ammo: not kills, not crates"): a chest's item, a kill's, a chain's, a
    /// charm's craft.
    [[nodiscard]] bool StopKeepsItemOut(std::int64_t game_item) const;
    /// Whether `stop` can be met in this run: one that turns drops off (StopTurnsDropsOff, the Quartermaster's Bet) needs
    /// the adapter's drop control (SetStopDropsWork) and the inventory capability (its count of the rounds).
    [[nodiscard]] bool StopAvailable(const StopDef& stop) const;
    /// The adapter's word that it can keep ammo and herb drops off for an arena (the RE5 adapter: its item-maker hook).
    void SetStopDropsWork(bool works) { stop_drops_work_ = works; }
    /// The sum of `field` over the active seat's perks' effects of `kind` (their stacks in): e.g. MaxHealthMult's value.
    [[nodiscard]] double PerkEffectSum(EffectKind kind, double EffectParams::* field) const;
    /// Whether the active seat holds a perk with an effect of `kind` (HealthPerDamage, NoCrits ...).
    [[nodiscard]] bool HasPerkEffect(EffectKind kind) const;
    /// A curse the active seat holds, as the HUD's curse card and the pause screen's RUN card name it (the Curse HUD
    /// Notification workshop, 2026-12-20).
    struct HeldCurse {
        std::string id, name;
        std::string text;    // what it does: its description without the "Curse." it starts with (CurseText)
        std::string source;  // CurseNote::source; "" for one a save from before the notes holds
        bool fresh = false;  // the arena under way is the first it is fought in: the card names it at its start
    };
    /// The active seat's curses: Ascension's first, then in the order they were first fought in, then by id.
    [[nodiscard]] std::vector<HeldCurse> HeldCurses() const;
    /// A curse's description without the "Curse." it starts with ("No critical hits.").
    [[nodiscard]] static std::string CurseText(const PerkDef& curse);
    /// Lazy Killer (EffectKind::ChainSeconds): how long a kill of `seat` (-1: the active one) keeps the score chain going,
    /// the longest of its chain_seconds perks, else the economy's rating.score.chain_seconds.
    [[nodiscard]] double ChainSeconds(int seat = -1) const;
    /// The Merchant (EffectKind::SaleFraction): the share of an item's price selling pays the active seat, the most of its
    /// sale_fraction perks, else 0.5 (half, every sale's).
    [[nodiscard]] double SaleShare() const;
    /// Irving's Loan for two (2026-12-28, Online: the next batch, R: "Each player gets 10,000 and a 15,000 debt in their own
    /// Naira; if either leaves theirs unpaid, Irving's men break into the next two arenas for both"): with own wallets and two
    /// players or more, a loan's Naira goes whole into each wallet, `loan.due` is each player's and each pays it from their own
    /// at their own shop (CollectLoan). False: the players' one purse takes the loan and pays it once (solo, split screen).
    [[nodiscard]] bool LoanEach() const;
    /// The player's thrown grenades (they never come through ComputeOutgoingMultiplier): the damage multiplier of the
    /// active seat's perks whose condition names the target (Dog Whisperer's classes, Unionized's bosses; each x(1 + value),
    /// as OutgoingBreakdown::target_mult).
    [[nodiscard]] double TargetDamageMult(std::string_view target_class, bool target_is_boss) const;
    /// What the active seat's guns have just cost it under a curse (the Frailty Rework workshop, 2026-12-20): `taken` is the
    /// health a gun's hit took off an enemy, so a miss and the damage past a kill are free. Health: Frailty's, a share of the
    /// player's max health the adapter takes (never the last of it). Naira: Empty Pockets', paid here; with less than it
    /// costs the rest is taken, with none nothing.
    struct GunToll {
        double health = 0.0;
        std::int64_t naira = 0;
    };
    GunToll GunDamageToll(int taken);

    /// The arenas (map keys) the next StartRun builds its run map from, and the one it starts
    /// on (-1: drawn from them). Without a pool every node's map key is -1. An online run's stops keep to it (a stop's fight on
    /// a named map outside it is left out: OnlineLimits::maps, 2026-12-20).
    void SetArenaPool(std::vector<int> arenas, int first);
    /// The map key of the run map node being played, or of the next one once a route is
    /// chosen (-1: none or unknown).
    [[nodiscard]] int PlannedMapKey() const;
    /// That node's guests (ROADMAP M3.3): enemy classes of other maps its arena adds to its
    /// map's own; the arena fields them when it is played on PlannedMapKey(). Empty without a plan.
    [[nodiscard]] std::vector<std::string> PlannedGuests() const;
    /// That node's big one breaking in (EconomyConfig::BreakIns, RunMapNode::break_in): its guest roster entry, which the
    /// adapter loads with the stage when it is PlannedMapKey(); empty without one (or with break-ins off).
    [[nodiscard]] std::optional<MapEnemy> PlannedBreakIn() const;
    /// That node's plaga forms (RunMapNode::plagas, mPlagaType values; each loads with its stage), variant kinds
    /// (RunMapNode::variants) and enemy from the mods folder (RunMapNode::mod_enemy; nullptr: none, or its mod not found now).
    [[nodiscard]] std::vector<int> PlannedPlagas() const;
    [[nodiscard]] std::vector<std::string> PlannedVariants() const;
    [[nodiscard]] const EconomyConfig::EnemyMod* PlannedModEnemy() const;
    /// The look that node's map is fought in (RunMapNode::look, rm::LookOf: night, fog); nullptr: as it is.
    [[nodiscard]] const EconomyConfig::MapLooks::Look* PlannedLook() const;
    /// The first time this profile meets `key` (one EnemyNoteFor knows): true once, and it is kept (pq-new).
    bool MeetEnemy(std::string_view key);
    /// A map of a pack (MapDef::pack), or a fan-made one (MapDef::fan), this player has not won on yet: the menus' NEW tag (the New Maps and Arenas workshop,
    /// 2026-12-15, p-new: "until your first win there").
    [[nodiscard]] bool MapIsNew(int map_key) const;
    /// This player fights on a map (an arena begins there; `first_of_run`: a run's first) and has won there. BeginArena and
    /// CompleteArena tell it themselves; an online run's adapter for each player's own profile. Online the caller saves.
    void NoteMapFought(int map_key, bool first_of_run);
    void NoteMapWon(int map_key);
    /// Those of `keys` a run's first arena is drawn from, as its map draws the others (RunMapPlan): the pack's maps this
    /// player has not fought on yet, else those the last run did not play, else all. Not for a daily run (everyone's same).
    [[nodiscard]] std::vector<int> FirstInLine(const std::vector<int>& keys) const;
    /// A kind's name and line for ARENA INTEL's NEW (pq-new): an enemy_notes key (a class, "plaga:<type>"), "variant:<id>"
    /// (its kind's name and text) or "mod:<id>" (the enemy mod's). None for anything else.
    [[nodiscard]] std::optional<EconomyConfig::EnemyNote> EnemyNoteFor(std::string_view key) const;
    /// Overcharge (SkinBuild::overcharge, Piers): the next gun hit of the seat now is charged; UseOvercharge spends it
    /// (false when it was not charged). The adapter fires the bolt.
    [[nodiscard]] bool Overcharged() const { return run_.active && run_.overcharged; }
    bool UseOvercharge(double now);
    /// Krauser's arrows (SkinBuild::bow_arrows) the seat now earned since the last call: its melee kills' and clears'.
    /// The adapter puts them on the bow, up to its most.
    int ConsumeArrows();
    /// The map an arena on `stage` is fought on: its maps.json entry with the planned guests when
    /// `stage` is PlannedMapKey(), as it is otherwise (a dev pick); empty for an unknown stage.
    [[nodiscard]] std::optional<MapDef> ArenaMap(int stage) const;
    /// The map editor's changes (map_edits.json): ArenaMap and every arena after this call use
    /// them, and the arena being played takes its map's points at once (Director::ReplacePoints).
    void SetMapEdits(MapEdits edits);
    /// The map editor's jump to another map: the arena being played is taken back (its number
    /// and metrics, the director) and the run waits with its route chosen, so the adapter's stage
    /// change and BeginArena play the same arena again on the map it loads.
    Status EditorRestartArena();
    [[nodiscard]] const MapEdits& map_edits() const { return map_edits_; }

    /// From RunComplete/RunFailed: banks credits into the profile exactly once per run id and
    /// saves. Calling again returns the same summary with already_banked = true.
    Result<RunSummary> EndRun();

    // --- developer commands (debug menu / tests) -----------------------------------------
    /// Grants a perk to the active run under the normal rules (character, capabilities,
    /// unlocks, stacks, exclusions); curses are allowed. Emits perk_acquired with source "dev".
    /// `run_only`: a run-only perk too, as a stop gives it (the game's tester grants: "grant <id>", adapter.json dev
    /// grant_perks; the Perk ideas build, 2026-12-14, so a stop's perk can be tried without finding it).
    Status DevGrantPerk(std::string_view perk_id, bool run_only = false);
    /// Adds a weapon instance under the normal slot rules (see weapons.h).
    Status DevGrantWeapon(WeaponInstance weapon);
    /// The run's gun of `base_id` at `level` (1 to economy upgrades max_level; the tester's screen and the
    /// dev command "level"), as if upgraded that far (perk_acquired, source "dev_level").
    Status DevSetWeaponLevel(std::string_view base_id, int level);
    /// Refines the run's gun of `base` (else RefineTarget's pick) one tier, as a reward would.
    Status DevRefineWeapon(const std::optional<std::string>& base);
    /// Credits supplies to the active run; each call is its own transaction (reason "dev").
    Status DevGrantSupplies(std::int64_t amount);
    /// Supplies earned (> 0) or spent (< 0) outside the run's own screens (the game's
    /// Organize/Buy screen between arenas). Each call is its own transaction; a debit larger
    /// than the balance is refused.
    Status AdjustSupplies(std::int64_t delta, std::string_view reason);
    /// With own wallets (RunControllerOptions::own_wallets), in the shop: `amount` of the active player's Naira to `to`. Neither earned nor spent.
    Status GiveSupplies(int to, std::int64_t amount);
    /// The players' Naira together (the purse with one).
    [[nodiscard]] std::int64_t TeamSupplies() const;
    /// What the players pay together (a stop's cost, a loan): equal shares; who has less pays what they have, the others the
    /// rest. `tx`: once each.
    TxResult DebitTeam(const std::string& tx, std::int64_t amount, std::string_view reason);
    /// The adapter found another gun in the player's hands at match start: it becomes the
    /// run's starting weapon (replacing the rolled one), so upgrades and the shop follow it.
    /// `own_stays`: the gun is the build's own, in the hands as the run starts (online, where an only_build_weapons outfit
    /// takes its own gun first): a supply perk's gun of its kind comes beside it, and the perk's gun that is the build's own
    /// still becomes the better one.
    Status SwapStartingWeapon(std::string_view base_id, bool own_stays = false);
    /// The run's guns that come back every arena (WeaponBaseDef::restocks), as game items: the
    /// adapter hands out one of each the player does not hold.
    [[nodiscard]] std::vector<std::int64_t> RestockWeaponItems() const;
    /// A gun the player gave up (sold): it leaves the run, so it is not upgraded or restocked. `instance_id`: which of the
    /// run's guns of that item (a unique beside its base gun); empty: the first of the item, its plain one first.
    Status DropWeapon(std::int64_t game_item, std::string_view reason, std::string_view instance_id = {});
    /// The run holds a unique beside its base gun (research/beside.md; the user, 2026-12-01: "it should be its own gun"):
    /// one gun of each base and of each unique, not one of each base. Off without weapon ids and online (each machine's
    /// grid is its own there).
    [[nodiscard]] bool GunsBesideBase() const;
    /// Guns refined to Epic waiting for their element (the user, 2026-11-11: two offered and a
    /// random one); the adapter asks between arenas, a chest's refine at the next screen.
    [[nodiscard]] std::vector<ElementChoice> PendingElementChoices() const;
    /// Gives the gun its element: `option` 0 or 1 the offered one, -1 a random one (any element but
    /// the build's, each as likely, so the rare ones too).
    Status ChooseElement(std::string_view instance_id, int option);
    /// The tester's element pick (special element_pick, 2026-11-22: "let me select what element my
    /// gun has from the special menu"): the run's gun of base `base_id` gets `element` (none: no
    /// element), evolved or not, at once; only while the active seat plays a tester_only character.
    Status TesterSetElement(std::string_view base_id, std::optional<Element> element, bool evolved);
    /// The tester's gun (2026-11-22, the user: "something to select what weapon I have so I can test
    /// everything"): the run holds that one gun alone (the one it had of that base, else a new Common one
    /// at level 1); the adapter puts it in the hands and takes the others out of the grid. Only while the
    /// active seat plays a tester_only character.
    /// `named_id`: one of that gun's named guns (a player's own from mods\Custom too), its look and stats.
    Status TesterSetWeapon(std::string_view base_id, std::string_view named_id = {});
    /// The elements of the run's gun `base_id` (as its hits carry them, the build's too), each with
    /// whether it plays evolved; empty when the run holds no such gun. The adapter's flamethrower
    /// stream plays them on the enemies in its flame.
    [[nodiscard]] std::vector<std::pair<Element, bool>> ElementsOf(std::string_view base_id) const;
    /// What selling `count` of `game_item` is worth in supplies: half its shop price (a gun of the
    /// run by its rarity, any other gun as a common one; an item by its catalog price per unit),
    /// 0 for anything the shop does not price; The Merchant's share instead of the half (SaleShare). The game's Organize screen pays this, never its gold.
    [[nodiscard]] std::int64_t SaleValue(std::int64_t game_item, std::int64_t count) const;
    /// A chest was opened in the arena (adapter: a time-bonus pickup). Only while an arena is
    /// active; rolls from the "loot" stream.
    /// `held_weapon`: the base id of the gun in the player's hands (a chest's refine goes to it).
    Result<ChestReward> OpenChest(double now, std::optional<std::string> held_weapon = std::nullopt);
    /// Settle an owner-confirmed overflow from a previously opened chest, counted once per chest.
    bool CreditChestOverflow(int chestNumber, std::int64_t amount);
    /// The highest tier a gun can be refined to: Exotic once economy refine.exotic_unlocked_by is
    /// beaten (and the content has an exotic tier), else Legendary.
    [[nodiscard]] Rarity MaxRefineRarity() const;
    /// The gun a refine goes to: `preferred` (a base id) if it can go up, else the highest tier,
    /// then level, then the newest; nullptr when none can.
    [[nodiscard]] const WeaponInstance* RefineTarget(const std::optional<std::string>& preferred) const;
    /// The gun a reward's or the shop's refine offers to raise: any of the run's guns that can go
    /// up a tier, each as likely (as the shop's upgrades); nullptr when none can.
    [[nodiscard]] const WeaponInstance* RandomRefineTarget(Rng& rng) const;

    // ---- Director (ROADMAP M1): the adapter tells the map, the core decides the spawns.
    /// The map (engine stage) the next and current arenas are played on.
    void SetMapStage(int stage) { map_stage_ = stage; }
    /// True while the current arena is run by the director (map known, capability present).
    [[nodiscard]] bool DirectorActive() const { return director_.has_value(); }
    /// Spawns the adapter should perform now, from points `prefer` takes when there are any
    /// (Director::Tick).
    std::vector<SpawnRequest> DirectorTick(double now, const std::optional<std::array<double, 3>>& player,
                                           const Director::PointFilter& prefer = {});
    /// The same with every standing player (co-op): the spawns shared evenly between them.
    std::vector<SpawnRequest> DirectorTick(double now, const std::vector<PlayerSpot>& players, const Director::PointFilter& prefer = {});
    void DirectorSpawned(std::uint64_t ticket, const std::string& unit_id);
    void DirectorSpawnFailed(std::uint64_t ticket, bool counted = true);  // Director::SpawnFailed
    /// Release a verified missing main-arena unit without counting it as dead.
    bool DirectorRetireMissing(const std::string& unit_id);
    /// The adapter cannot create this class on the stage (its archive is not loaded): the
    /// director stops picking it this arena (Director::Unavailable).
    void DirectorClassUnavailable(const std::string& unit_class);
    /// Spawns kept failing (the adapter's give-up: six within 30 s, as online's): the director asks for no more of the
    /// arena's budget, and the enemies it never made count as killed (budget kills, ArenaMetrics::written_off; no player
    /// kills, score or pay), so the arena ends once those standing fall. A boss arena whose boss was written off is not a boss
    /// beaten. Not in an arena that ends on its time (a style stage, an ambush): it ends then anyway. Records a Rescue
    /// (net spawn_give_up) when it wrote any off. Returns how many it wrote off.
    int DirectorGiveUp(double now, std::string_view why);
    /// A director unit cannot reach the player: where to move it, a point `accept` takes when
    /// given (Director::Relocate).
    std::optional<std::array<double, 3>> DirectorRelocate(const std::string& unit_id,
                                                          const std::optional<std::array<double, 3>>& player,
                                                          const Director::PointFilter& accept = {}, bool nearest = false);
    /// Points a ground-bound one can walk to the players from, the adapter's check (Director::SetGroundPoints).
    void DirectorGroundPoints(const std::vector<std::array<double, 3>>& points, bool checking) {
        if (director_) director_->SetGroundPoints(points, checking);
    }
    /// Whether a live unit of ours is a ground-bound regular one (Director::GroundBound).
    [[nodiscard]] bool DirectorGroundBound(const std::string& unit_id) const { return director_ && director_->GroundBound(unit_id); }
    /// Whether a live unit of ours is still down in the water it started in (Director::InWater).
    [[nodiscard]] bool DirectorInWater(const std::string& unit_id, double height) const { return director_ && director_->InWater(unit_id, height); }
    [[nodiscard]] const Director* director() const { return director_ ? &*director_ : nullptr; }

    [[nodiscard]] RunSnapshot Snapshot(double now) const;
    [[nodiscard]] Phase phase() const { return run_.phase; }
    /// The game was paused `seconds` in the arena (its pause menu; 2026-11-22, the user: "timer
    /// continues in pause menu"): the arena's clock (its time, the par, the rating) leaves them out.
    void PauseArenaClock(double seconds);
    /// The game was paused in the arena from `now - seconds` to `now` (its pause menu, a world the mod's screens pause):
    /// what runs on the game's time stops with it (MrPatriot's report "Claire Biker Charge Problem", 2026-12-08: "The
    /// cooldown keeps ticking even when the game is paused"; the user: every ability's). The arena's clock
    /// (PauseArenaClock), the chain, the clean streak, the missions and the Bonus Time card, and every player's timers: the
    /// specials' recharges and moves, a transformation and its moves, untouchable, damage-buff and no-reaction windows,
    /// kill-streak and after-melee windows. A time already past when the pause began stays past.
    void PauseClocks(double now, double seconds);
    [[nodiscard]] bool HasActiveRun() const { return run_.active; }
    [[nodiscard]] const RunState& state() const { return run_; }
    [[nodiscard]] const std::optional<RunSummary>& last_summary() const { return last_summary_; }

private:
    ReceiptContext receipt_context_;  // SetReceiptContext
    // Achievements (rm/achievements.h; core/runs/run_achievements.cpp): the catalogue, the queue TakeAchievements hands
    // over, the arena's and the run's, and the clock.
    std::shared_ptr<const achievements::Catalogue> achievements_;
    std::vector<achievements::Earned> ach_queue_;
    std::vector<achievements::Earned> ach_arena_;
    std::vector<achievements::Earned> ach_run_;
    bool ach_banked_ = false;  // EndRun banked the run's stats: AchievementLive counts nothing of it as pending
    bool ach_online_ = false;  // an online run's earnings or banking awarding: the online lists below keep them
    std::vector<achievements::Earned> ach_online_arena_;  // OnlineArenaAchievements
    std::vector<achievements::Earned> ach_online_run_;    // OnlineRunAchievements
    std::uint64_t ach_online_epoch_ = 0;                  // the online run they are of
    int ach_online_arena_number_ = 0;                     // the arena ach_online_arena_ is of
    // Earned in an online arena before it is recorded (a Bonus Time card's Hourglass Hunter, a stop's Wanderer; 2026-12-28):
    // the next arena recorded lists them (NoteOnlineAchievementsOf).
    std::vector<achievements::Earned> ach_online_early_;
    void AwardOnlineEarly(std::uint64_t epoch);  // AwardAchievementsNow({}) into ach_online_early_ and the run's list
    void NoteOnlineAchievementsOf(std::uint64_t epoch, int arena);  // starts the arena's list (and a new run's)
    std::function<int()> clock_hour_;
    std::string AchievementTime() const;
    void CountSPlusArena();
    void CountAchievement(std::string_view counter, std::int64_t n = 1);
    /// Awards with the run's live counts and these facts; queued (and the arena's and run's lists).
    void AwardAchievementsNow(const StringSet& feats);
    void NoteAchievementKill(const KillEvent& kill);
    void NoteAchievementHit(const HitContext& hit);
    /// A Bonus Time card done: the map counts once toward "bonus_maps" (Hourglass Hunter).
    void NoteAchievementBonusMap();
    bool CountBonusMap(const MapDef* map);  // true: a map counted the first time (award then)
    /// Los Iluminados' arena cleared on `map`: it counts once toward "cult_maps" (MISSIONARIES, the "Los Iluminados on every
    /// map" workshop, 2026-12-25).
    void CountCultMap(const MapDef* map);
    void AchievementArenaEnd(const ArenaResult& result, const ArenaMetrics& a, const std::string& boss_key, double par_seconds);
    void AchievementRunEnd(const RunSummary& s);
    void AchievementOnlineArena(std::string_view character, const OnlineArenaEarnings& award, const OnlineArenaFeats* feats);
    /// The run's end's feats online (2026-12-21): from this PC's record of the run and what its results screen said.
    [[nodiscard]] achievements::RunFacts OnlineRunFeatFacts(const OnlineRunCheckpoint& cp, std::string_view character, bool completed,
                                                          const OnlineRunFacts& facts) const;
    void OnlineRecordArenas(const OnlineRunCheckpoint& cp, bool wiped, const std::string& length, int arenas, int fallback,
                            RunSummary& s) const;
    [[nodiscard]] std::string SeatCharacter(int seat) const;
    bool run_developer_ = false;      // MarkDeveloperRun: this run had developer settings on
    int next_random_seats_ = 0;       // SetNextRunRandom: for the next StartRun
    std::string next_random_drawn_;
    std::vector<std::string> rules_changed_;  // SetRulesChanged: the rule files that are not the shipped ones
    bool enhanced_movement_ = false;          // SetEnhancedMovement: built-in walking or Enhanced Movement
    std::uint64_t online_em_epoch_ = 0;       // WITH EM on this PC before an online checkpoint exists
    int run_start_at_ = 0;            // StartAtArena: the arena this run opened at (0: its first)
    std::vector<std::string> ApplyCharacterUnlocks(std::vector<Event>& events);
    /// The active seat's carried charms, as the build defines them.
    [[nodiscard]] std::vector<const CharmDef*> CarriedCharmDefs() const;
    /// The active seat's transformation (its own, or a mirrored one's held window) over at `now`: its arena ended. Kills
    /// can stretch it past the arena's last enemy (CharmTransform::kill_seconds), and the next arena must not begin with it.
    void EndTransformation(double now);
    /// The active seat's G-Virus Surge over at `now` (its arena ended): no more heals, and the no-flinch it gave goes with it.
    void EndSurge(double now);
    /// The cooldown record the special button `slot` uses now (ActiveSpecial's).
    [[nodiscard]] const RunState::SpecialUse& UseOf(double now, int slot) const;
    /// A supply perk's gun of the starting gun's kind takes its place, better (StartingGunReplacedBy); the build's own gun of
    /// another kind that is the perk's too (RE4 Wesker's Lightning Hawk) only becomes the better one.
    void SettleStartingGuns(bool own_stays = false);
    // The ladder (EconomyConfig::Ladder): what the profile has beaten and opened.
    [[nodiscard]] bool Beaten(std::string_view key) const;
    /// Ascension: a climbing run's win as its winning arena is cleared (RecordAscensionWin's comment in the .cpp).
    void RecordAscensionWin();
    /// Ascension's Cursed start: one of the stops' curses for the active seat (an online run's: one that works online).
    void GrantAscensionCurse();
    /// An arena of a run with a Cursed start cleared: its curse sticks no longer (AscensionRecord::kept_curse).
    void ReleaseKeptCurse();
    /// Every seat's curses not yet fought in: this arena (arena_index) is their first (CurseNote::arena).
    void StampCurses();
    /// Ascension's Break-ins and threat for PlanBreakIns (none at level 0).
    [[nodiscard]] BreakInOverrides AscensionBreakIns() const;
    /// The active run's Credits, times this for its level (1 for an online run: BankOnlineEarnings pays it).
    [[nodiscard]] double RunCreditsMult() const;
    // The rarity remake's refines: a refine reward added to the offer; one for the shop.
    void AddRefineReward(bool sure);
    void AddRefineOffer();
    Status ApplyRefine(const std::string& instance_id, const WeaponInstance& refined, std::string_view source);
    [[nodiscard]] bool LengthOpen(const EconomyConfig::Ladder::Length& length) const;
    /// The finale's arena can follow this length's boss (a run of it may earn it).
    [[nodiscard]] bool FinalePossible(const EconomyConfig::Ladder::Length& length) const;
    /// Whether a reward screen follows the arena after the current one (or one later): false in the shop before a
    /// run's last arena, where a reroll token would have nothing left to reroll.
    [[nodiscard]] bool RewardsAfterNextArena() const;
    /// This run has earned the finale: it beat a hard boss of every length in finale.needs_hard.
    [[nodiscard]] bool FinaleEarned() const;
    /// A length's boss arena choices: its easy boss, then its hard ones once the easy one is beaten.
    [[nodiscard]] std::vector<int> BossChoices(const EconomyConfig::Ladder::Length& length) const;
    /// A daily run's boss arena choices for a length's tier: its easy boss and every hard one, whatever the profile beat
    /// (the same run map for everyone).
    [[nodiscard]] static std::vector<int> DailyBossChoices(const EconomyConfig::Ladder::Length& length);
    /// StartRun's work; `daily` set: that day's run (the length unchecked, the character and outfit as given when the
    /// daily fixes them, its boss choices for everyone, no finale); `style`: a style run (EconomyConfig::Style: its
    /// stages, no ladder length, no bosses).
    Status StartRunWith(std::string_view op, std::string_view character_id, std::uint64_t seed, std::string_view skin_id,
                        std::string_view length_id, const DailyPlan* daily, bool style = false);
    /// One reward of an offer or a box made the player's (ChooseReward's grant): a gun or an item with no room pays its
    /// sale value in supplies instead (`converted`), under transaction `tx`.
    Status GrantRewardChoice(const RewardChoice& choice, std::string_view source, const std::string& tx, std::int64_t& converted);
    /// A style run's end into the profile's best (EndRun), filling the summary's style fields.
    void RecordStyle(RunSummary& summary);
    /// A style stage's boxes (CompleteArena): the roulette by its rank, each box's loot rolled at its tier.
    void DrawStyleBoxes(int marks);
    /// A daily run's end into the day's record and the best (EndRun), filling the summary's daily fields.
    void RecordDaily(RunSummary& summary);
    /// What these first-time ladder keys opened (the run's results).
    [[nodiscard]] std::vector<LadderUnlock> LadderUnlocksFor(const std::vector<std::string>& fresh_keys) const;
    [[nodiscard]] double BossHpMult(int map_key) const;
    /// A boss arena cleared: its ladder key, and its class, into the profile's bosses beaten.
    void RecordBossBeaten(int map_key);
    // Endless (EconomyConfig::Ladder::Endless): its turn of bosses (each open length's choices and
    // health, then the finale's once beaten), its run map `layers` arenas long, and the map grown
    // by boss_every arenas once its last boss falls.
    struct EndlessTier {
        std::vector<int> bosses;
        double hp_mult = 1.0;
    };
    [[nodiscard]] bool EndlessOpen() const;
    [[nodiscard]] std::vector<EndlessTier> EndlessTiers() const;
    [[nodiscard]] RunMap EndlessMap(int layers, Rng& rng) const;
    /// RunMapPlan::fresh and last from this profile.
    void LineUpMaps(RunMapPlan& plan) const;
    [[nodiscard]] std::set<int> FreshMaps() const;
    void ExtendEndless();
    /// The run length rewards, refines and builds are paced by (endless: its paced_as length).
    [[nodiscard]] std::string PacingLengthId() const;
    [[nodiscard]] int PacingArenas() const;
    struct Streams {
        Rng reward;
        Rng route;
        Rng loot;
        Rng shop;
        Rng combat;
        Rng loadout;
        Rng director;
    };

    Event MakeEvent(EventType type, EventLevel level = EventLevel::Info) const;
    void Emit(Event event) const;
    void EmitError(std::string_view operation, const Status& status) const;
    Status Fail(std::string_view operation, ErrorCode code, std::string message) const;

    Status SaveProfile(std::string_view reason);
    Result<UnlockReceipt> BuyUnlock(UnlockKind kind, std::string_view id, std::int64_t cost, bool enabled, StringSet* target);
    const CharacterDef* Character() const;
    const RouteDef* Route() const;
    ArenaMetrics* CurrentArena();
    const ArenaMetrics* CurrentArena() const;
    bool WeaponIdMode() const;
    /// The guns the inventory says are gone (InventoryPort::Holds) leave the run, but restocking
    /// ones; done before rewards and shop stock are drawn, so none is offered for them.
    void PruneLostWeapons();
    void ForgetOffersFor(const std::string& instance_id);
    // The rarity remake (combat.cpp): a hit's element and effect procs (`dealt`: the hit's damage
    // after the multiplier); a kill's (blasts, overkill, refill, Bloodthirst's heal).
    void AddHitProcs(const WeaponInstance& weapon, double dealt, bool execute, std::vector<WeaponProc>& procs);
    void AddKillProcs(const KillEvent& kill, const WeaponInstance* weapon, KillOutcome& out);
    /// A gun's elements with the build's (gun_elements, the arena's element), each once.
    /// The gun's elements, each with whether it plays evolved: its own (evolved on a Legendary
    /// gun), then the build's (gun_elements, the arena's element), each once.
    [[nodiscard]] std::vector<std::pair<Element, bool>> GunElements(const WeaponInstance& weapon) const;
    const WeaponInstance* ApplicableWeapon(const std::optional<std::string>& weapon_id, const std::optional<bool>& melee,
                                           const std::optional<std::string>& instance_id = std::nullopt) const;
    std::string NextInstanceId();
    OfferContext MakeOfferContext(double rarity_shift) const;
    PerkGateInput MakeGateInput(CursePolicy curses) const;

    /// build_mult: scale by the skin build's supplies_mult (supplies earned in an arena; rewards
    /// are scaled when they are rolled, external changes never).
    bool CreditSupplies(const std::string& tx, std::int64_t amount, std::string_view reason, bool build_mult = true);
    /// A player kill's build effects: a melee-kill stat, a key drop.
    void ApplyBuildKill(const KillEvent& kill, KillOutcome& out);
    /// The shop's move upgrade tiles (R7): each of the seat's moves with a level to go; two of them, drawn from the shop's
    /// stream, for a character with more than two (the Skills Upgrade workshop's "two").
    void AddSkillOffer();
    /// A free second use's window after a use at Lv 3 (Excella's encore 4 s, Krauser's second drive 2 s; 0 none).
    [[nodiscard]] double EncoreSeconds(int slot) const;
    /// A kill's level tricks in the run itself: Ada's mark reloads her gun at Lv 2 and lasts a second longer at Lv 3.
    void MoveTricksOnKill(const KillEvent& kill, KillOutcome& out);
    /// G-Virus Surge's kill (the Sherry surge rework, 2026-12-27): while it runs a kill heals her its share (a HealRequest
    /// "g_surge", the owner's online), and from Lv 2 adds a second to it, up to kSurgeMostSeconds from its use.
    void SurgeOnKill(const KillEvent& kill, KillOutcome& out, std::vector<HealRequest>* owner_heals);
    /// The active seat's own kill fills its skills' counted charges and shortens a long clock (SkillCharge).
    /// `skip_skill`: all but the character skill (FeedSpecials).
    void ChargeSkillsOnKill(const KillEvent& kill, bool skip_skill = false);
    /// A "charges" special is full again each arena (Battle Suit Jill's slide): the active seat's.
    void RefillTimedCharges();
    /// The damage the active seat's player took fills a hurt charge.
    void ChargeSkillsOnHurt(double share, double now);
    /// A skill's charge needed now (kills, or the share of health for hurt), the shop's first upgrade taken off (`faster`:
    /// it charges faster now).
    [[nodiscard]] double SkillNeed(const SkillCharge& c, bool faster) const;
    /// The move on `slot` charges faster now (Lv 2 or more, and its levels do, MoveUpgrade::faster).
    [[nodiscard]] bool MoveFaster(int slot) const;
    /// What a skill does in the run itself as it is used (Lucky Break's crits, Assassin's Mark's window, the heals and
    /// G-Virus Surge's untouchable), at `power` (SkillPower).
    void ApplySkillEffects(const SkinSpecial& sp, double now, double power, int level);
    TxResult DebitSupplies(const std::string& tx, std::int64_t amount, std::string_view reason);
    /// What the players earn together (kills, clears, chests, Bonus Time, a stop's): the purse, or with own wallets an equal
    /// share for each, the odd ones the active player's. As CreditSupplies otherwise.
    bool CreditTeam(const std::string& tx, std::int64_t amount, std::string_view reason, bool build_mult = true);
    bool CreditWallet(int seat, const std::string& full_tx, std::int64_t amount, std::string_view reason);
    TxResult DebitWallet(int seat, const std::string& full_tx, std::int64_t amount, std::string_view reason);
    /// `seat`'s Naira: the run's own fields for the active one (and for everybody with one purse), else its PlayerSeat's.
    struct Wallet {
        Ledger& ledger;
        std::int64_t& earned;
        std::int64_t& spent;
    };
    Wallet WalletOf(int seat);
    std::string NextSupplyTx(std::string_view reason);
    Status GrantPerk(std::string_view perk_id, std::string_view source, CursePolicy curses,
                     bool ignore_unlock, bool allow_run_only = false);
    /// Queues an inventory item (loadouts.json equipment) for the adapter; needs the inventory capability.
    Status GrantItem(std::string_view equipment_id, int count, std::string_view source);
    Status PlaceWeaponItem(const WeaponInstance& weapon, std::string_view source);
    void GrantWeapon(WeaponInstance weapon, std::string_view source);

    int ActiveKills(double now, double window) const;
    double KillStreakBonus(double now, int* kills_in_longest_window) const;
    int CheatDeathCharges() const;
    void UpdateCheckpoint();
    /// No fight under way in the checkpoint any more (a point saved before or after one, or ResumeRun took it in).
    static void ForgetFight(ActiveRunCheckpoint& cp);
    Result<RunSummary> SettleCheckpoint(const ActiveRunCheckpoint& checkpoint,
                                        std::string_view reason);
    void EnterShop();
    void PrepareRouteChoices(bool all_shoppers_done);
    // "?" stops (rm/stops.h): an outcome's effects (not its pick), the run-only perks a draw takes from, a stop's pick as
    // the active seat's offer, the next offer's extra choices, an element to choose again, a big one into a node, the
    // shop's discount.
    void ApplyStopOutcome(const StopOutcome& outcome, std::string_view source);
    [[nodiscard]] std::vector<std::string> RunOnlyPerks(Rarity at_least) const;
    void BuildStopPick(const StopOutcome& outcome);
    /// The Signal Flare's crate pick for the active seat (StopsConfig::crate): a refine of its best gun that can still go up
    /// (a gun of the top rarity when none can), the crate's perk unless held (a second item then), one of its items.
    void BuildCratePick();
    /// MarkStops' `until`: an online run's last layer (no stop there), else none.
    [[nodiscard]] std::size_t StopsUntil() const;
    /// The active seat's offer grown to `want` choices (a stop's "your next reward offers four choices"): every seat's, so
    /// the caller clears run_.next_reward_choices once all seats have theirs.
    void ExtendRewardOffer(int want);
    void OfferElementSwap();
    void ForceBreakIn(RunMapNode& node, int arena);
    /// A stop's loan (StopLoan) once due: the shop takes it before anything is bought, or every Naira and the lender's
    /// men break into the next arenas (RunState::loan_collectors). One purse: once, when every seat has its reward. Each
    /// player's own (LoanEach): the active seat's share at its own shop, his men once for both if either is short.
    void CollectLoan();
    void DiscountShop();
    void CompleteRun();
    void FailRun(double now, std::string_view reason);
    // Local co-op helpers. ForEachSeat runs `fn` with every seat active in turn (seat 0 first)
    // and the seat active before active again afterwards.
    template <class Fn>
    void ForEachSeat(Fn&& fn) {
        const int previous = run_.active_seat;
        const int count = SeatCount();
        for (int i = 0; i < count; ++i) {
            (void)ActivateSeat(i);
            fn(i);
        }
        (void)ActivateSeat(previous);
    }
    [[nodiscard]] bool EverySeatChoseReward() const;
    [[nodiscard]] bool EverySeatLeftShop() const;
    RunState::SeatStatus* ActiveSeatStatus();
    [[nodiscard]] const RunState::SeatStatus* ActiveSeatStatus() const;
    // Bonus Time in a normal arena (OnBonusTime): the card's events. A kill of any seat's counts, a hit on the one who picked
    // it up fails an Untouched one, the active seat's taunt counts.
    void BonusOnKill(ArenaMetrics& a, KillEvent kill, const WeaponInstance* weapon);
    void BonusOnHit(ArenaMetrics& a, double now);
    void BonusTaunt(double now, double boss_meters, double partner_meters);
    /// `drawn`: the card drawn for it when it was picked up, taken if it can still be finished (else another).
    [[nodiscard]] double StartBonusCard(ArenaMetrics& a, int seat, double now, MissionContext ctx,
                                        const ArenaMetrics::BonusNext* drawn = nullptr);
    [[nodiscard]] double QueueBonusCard(ArenaMetrics& a, int seat, double now, MissionContext ctx);
    [[nodiscard]] std::uint64_t BonusSeed(const ArenaMetrics& a) const;
    void BonusDone(ArenaMetrics& a, double now);
    /// A stop's hunter (Hunted): a break-in class drawn when the choice is made (its line said then), and that line.
    [[nodiscard]] std::string PickHunter() const;
    [[nodiscard]] std::string HunterLine(const std::string& unit_class) const;
    /// The gun types, elements, stage and stages of a mission's draw (the active seat's guns).
    void FillMissionContext(MissionContext& ctx) const;
    /// The arena's hourglass dice (Director::PickHourglasses), its own: a daily's are everyone's.
    [[nodiscard]] std::uint64_t HourglassSeed() const;
    void DrawHourglasses();
    /// The character and its skin a seat may play, or the failure (StartRun's gates).
    Status CheckPlayable(std::string_view op, std::string_view character_id, std::string_view skin_id,
                         const CharacterDef*& ch, const SkinDef*& skin, int seat) const;
    const OnlineSeatContext* OnlineContext(int seat) const;
    /// The active seat's character, skin and rolled loadout (StartRun's first step for a player).
    void SetUpSeat(const CharacterDef& ch, const SkinDef& skin);
    /// The active seat's starting supplies (the unspent loadout points), weapons and perks.
    void EquipSeat(const CharacterDef& ch);

    std::shared_ptr<const Content> content_;
    Profile profile_;
    Capabilities caps_;
    InventoryPort* inventory_ = nullptr;
    int map_stage_ = -1;
    std::vector<int> arena_pool_;
    int first_arena_ = -1;
    std::optional<Director> director_;
    MapEdits map_edits_;
    std::optional<StringSet> placeable_weapons_;
    std::array<std::optional<OnlineSeatContext>, 4> online_seats_{};
    StringSet installed_mod_skins_;
    StringSet installed_mod_weapons_;  // SetInstalledModWeapons
    StringSet installed_enemy_mods_;   // SetInstalledEnemyMods
    StringSet bingo_parts_;            // SetProjectBingo
    bool bingo_test_ = false;          // SetProjectBingoTest
    bool nightmare_gigante_test_ = false;  // SetNightmareGiganteTest
    bool nightmare_u8_test_ = false;       // SetNightmareU8Test
    bool nemesis_test_ = false;            // SetNemesisTest
    StringSet bingo_ready_;            // SetBingoReady
    /// The arena about to begin was marked for a part that is not ready: it is the ordinary one again. The part, or empty.
    std::string GiveBackUnready();
    /// Marks the run map for Project Bingo (rm::PlanProjectBingo), after everything else of it is planned.
    void PlanBingo(std::uint64_t seed);
    /// How many bosses a layer of `plan` may hold: the map's width, or every choice of one with El Gigante among them.
    [[nodiscard]] int BossWidth(const RunMapPlan& plan) const;
    /// A run saved with the mod and gone on with without it: El Gigante's nodes ahead become another boss of their length.
    /// A length's bosses an offline run draws its boss arena from (rm/nightmare.h): all of them, El Gigante too when his mod
    /// is there.
    [[nodiscard]] std::vector<int> NightmarePool(const EconomyConfig::Ladder::Length& length) const;
    /// The run's boss arena's two options, drawn by its seed (the same each time asked): {} for any other arena.
    [[nodiscard]] nightmare::Offer BossOfferAt(int arena) const;
    /// What makes each Nightmare one, on the run map's boss arenas from `from_layer` on.
    void MarkNightmares(std::size_t from_layer);
    /// Makes the arena's boss the Nightmare its node says (nightmare_, the boss's tuning); returns what comes with it.
    std::vector<Director::AddSpec> BeginNightmare(MapBoss& boss, const std::vector<std::string>& traits);
    /// Each tick: its crew refilled, and an arena no longer waiting for a second boss that can't come.
    void DriveNightmare(double now);
    void DriveNightmarePacks(const EconomyConfig::Nightmare::Own& own, double now);
    /// Its pick of run-only perks, after the reward; false when there is none left to offer.
    bool BuildNightmarePick();
    /// The poster's lines of the boss arena ahead: what it pays, and where beating it leads.
    [[nodiscard]] std::string BossPays(bool nightmare, const RouteDef* route) const;
    [[nodiscard]] std::string BossLeads(bool nightmare) const;
    /// After a seat's reward: what it is still owed (a crate, a Nightmare's perks), else the shop.
    void NextPickOrShop();
    void ReplaceGiant(RunState& run) const;
    /// Whether `length`'s boss arena may offer Nemesis (EconomyConfig::Nemesis): his mod found, no daily run, his arena here,
    /// and the length's easy boss beaten (his test: whatever was beaten).
    [[nodiscard]] bool NemesisOffered(const EconomyConfig::Ladder::Length& length) const;
    /// A run saved with Nemesis ahead and gone on with without him: his nodes ahead go to his other arena (the cemetery gone, or
    /// back), or to another boss of their length when his mod is gone.
    void ReplaceNemesis();
    /// A run gone on with after a fan map of its was taken out of the mods folder: another map at each such node ahead.
    void ReplaceGoneMaps();
    /// Whether a map's name may stand on the online boards: the game's own maps' and the fan maps' the mod names itself. Another fan
    /// map's is whatever its file or the player's own folder is called.
    [[nodiscard]] bool OurMapName(std::string_view name) const;
    /// Whether the run now has the player's own fan maps (MapDef::fan): one that is no daily and no style run. Online (2026-12-28,
    /// the "Online: the next batch" workshop's M) only those in its arena pool: the host's session lists the ones both PCs have.
    [[nodiscard]] bool FanMapsPlay() const;
    /// Whether the fan map `map` plays in this run (FanMapsPlay, and online in the arena pool).
    [[nodiscard]] bool FanMapPlays(const MapDef& map) const;
    /// Plans the new enemies of the run map's layers (rm/new_enemies.h): its band's heavyweights before the break-ins
    /// (`heavy`), its mods, plagas and variants after them. Offline runs only.
    void PlanNewEnemiesBefore(std::uint64_t seed);
    void PlanNewEnemiesAfter(std::uint64_t seed);
    [[nodiscard]] NewEnemyContext NewEnemiesContext() const;
    /// An offline champion (route, stop or break-in), and an online route champion: the New Enemies workshop's numbers
    /// (q.balance "scale": the class's own hp_mult, growth with the run, adds by threat). Online's other champions (where a
    /// boss would be, a boss's fallback, a stop's) keep the numbers they had.
    [[nodiscard]] bool ChampionScales() const;
    /// Whether this arena's champion fight is a champion boss (its title, affixes, enrage and pauses): offline a route
    /// champion; online every champion fight (2026-12-21) but a stop's (`stop_champion`) and the boss probe's.
    [[nodiscard]] bool ChampionViewBoss(bool stop_champion) const;
    /// A champion fight's own (ChampionBoss) for `champion` (or `mod`'s heavyweight wearing it): with `boss`, its title, the
    /// arena's affixes (ChampionBossAffixes), its enrage.
    [[nodiscard]] ChampionBossView ChampionViewFor(const EconomyConfig::Champions::Class& champion, const EconomyConfig::EnemyMod* mod,
                                                   bool boss) const;
    /// The run map node of the arena now (nullptr: none).
    [[nodiscard]] const RunMapNode* NodeNow() const;
    bool tester_characters_ = false;
    std::vector<std::pair<std::string, std::string>> environment_;
    int boss_phases_used_ = 0;  // this arena's (BossWouldDie)
    // Ascension (Ascension()): the mods of the level they were worked out for (-1: none yet).
    mutable AscensionMods asc_mods_;
    mutable int asc_mods_level_ = -1;
    int boss_add_kills_ = 0;    // this arena's adds killed (their supplies' transaction ids)
    int dev_supply_grants_ = 0;
    int external_supply_changes_ = 0;
    IEventSink* sink_ = nullptr;
    ProfileStore* store_ = nullptr;
    int damage_sample_every_ = 50;
    bool bosses_ = true;  // RunControllerOptions::bosses
    bool champions_ = false;  // RunControllerOptions::champions
    bool elites_ = true;      // RunControllerOptions::elites
    bool own_wallets_ = false;  // RunControllerOptions::own_wallets, for the next run started
    int wallet_players_ = 2;    // RunControllerOptions::wallet_players
    bool break_ins_ = true;   // RunControllerOptions::break_ins
    bool named_guns_ = true;  // RunControllerOptions::named_guns
    bool online_run_ = false;  // RunControllerOptions::online
    OnlineLimits online_limits_;  // RunControllerOptions::online_limits
    /// Whether an online run may spawn `unit_class` (online_limits_; anything offline).
    [[nodiscard]] bool OnlineAllows(const std::string& unit_class) const;
    bool stop_drops_work_ = true;  // SetStopDropsWork
    std::vector<int> boss_stages_;  // RunControllerOptions::boss_stages
    bool boss_fell_back_ = false;   // this arena's boss became its champion fight (BossToChampion)
    /// `keys` without the bosses this run may not fight (BossAllowed), in their order.
    [[nodiscard]] std::vector<int> AllowedBosses(std::vector<int> keys) const;
    std::shared_ptr<const StopsConfig> online_stops_;  // an online run's stops (Stops())
    std::vector<std::pair<std::string, std::string>> stops_left_out_;
    std::int64_t shot_payments_ = 0;  // shots paid in Naira (a stop's curse): their transaction ids
    std::array<double, 4> toll_naira_{};  // each seat's part of a Naira owed to Empty Pockets, till it makes a whole one
    std::shared_ptr<const EconomyConfig::Champions::Class> boss_champion_;  // RunControllerOptions::boss_champion
    const EconomyConfig::Champions::Class* champion_ = nullptr;  // this arena's champion (a champion fight)
    std::size_t champion_adds_used_ = 0;                         // the add_at shares it fell past
    // Its adds: the map's regular enemies, most common first (the boss's director has none); each wave the first the
    // director can make (online: a class the adapter has not verified is unavailable).
    std::vector<MapEnemy> champion_adds_;
    // The Nightmare fought this arena (Nightmare()): its escort's shares it fell past, when each fallen one of its crew is
    // replaced, how many of the crew were killed, and whether its second boss was written off.
    std::optional<NightmareView> nightmare_;
    std::size_t nightmare_escorts_ = 0;
    std::vector<double> nightmare_refills_;
    bool nightmare_crew_out_ = false;  // the first of them were asked for
    int nightmare_crew_kills_ = 0;
    bool nightmare_second_off_ = false;
    bool nightmare_held_ = false;      // HoldNightmareAdds
    double nightmare_tick_at_ = -1.0;  // DriveNightmare's last tick (the refills wait while held)
    double nightmare_pack_at_ = -1.0;  // its crew's next pack comes then (Own::crew_packs; -1: none on the clock)
    bool nightmare_pack_out_ = false;  // a pack was called and not all of it fell yet
    int nightmare_packs_ = 0;          // packs called this arena
    bool nightmare_pack_said_ = false; // NightmareCrewSoon turned true for the pack on the clock
    double nightmare_second_since_ = -1.0;  // its second boss still on its way since (DriveNightmare writes it off after a while)
    // Ascension's Enraged bosses this arena (EnragedBossHealth): its add and the boss_add_at shares it fell past.
    std::optional<MapEnemy> enraged_add_;
    std::size_t enraged_adds_used_ = 0;
    // The champion's men this arena (StopArenaMods::guards, ChampionGuardsLeft): how many in all, still to be asked for, out at
    // once at most (the arena's alive cap), the regular enemies they are drawn from (by weight, their own stream), and whether
    // the last one's fall was said. No adds as his health falls with men (they are his adds) or with StopArenaMods::no_adds.
    int guards_total_ = 0;
    std::vector<std::array<double, 3>> hourglass_taken_;  // what a stop put on this arena's ground (its ring, its crate), and refused spots
    std::vector<std::array<double, 3>> hourglass_arrivals_;  // where the players stood, on a map without a start
    int guards_to_come_ = 0;
    int guards_at_once_ = 0;
    std::vector<MapEnemy> guard_pool_;
    Rng guard_rng_{0};
    bool guards_down_said_ = false;
    bool champion_quiet_ = false;
    double champion_damage_scale_ = 1.0;  // ChampionDamageScale
    int champion_adds_count_ = 0;         // its adds a wave (Champions::AddsAt the arena's level)
    std::optional<ChampionBossView> champion_view_;  // ChampionBoss
    double champion_pause_until_ = -1.0;  // ChampionPaused
    /// Asks the director for the champion's next men while fewer than guards_at_once_ are out (alive or asked for).
    void QueueGuards(double now);
    /// Says once (an event) that the champion's last man is gone.
    void NoteGuardsDown(double now);
    /// The arena pool the run map draws from: without bosses, its boss maps left out.
    [[nodiscard]] std::vector<int> MapPool() const;
    /// With champions: the nodes of the layers from `from_layer` on that stand where a boss arena would be (the ladder's
    /// boss arenas; endless every boss_every) and hold no boss (without bosses, or with none of boss_stages) are champion
    /// fights, where their map has one.
    void MarkChampions(std::size_t from_layer);
    /// The arenas (1-based) where a boss would be: the ladder's boss arenas up to the run's length, endless every boss_every.
    [[nodiscard]] std::vector<int> BossPlaceArenas() const;
    /// With champions (online): arena `arena` (1-based) stands where a boss would be (BossPlaceArenas).
    [[nodiscard]] bool BossPlace(int arena) const;
    /// A map's champion: the run's boss champion (RunControllerOptions::boss_champion) on any map, else its heavyweight.
    [[nodiscard]] const EconomyConfig::Champions::Class* ChampionFor(const MapDef& map) const;
    /// With bosses (offline; online since 2026-12-21 with its real bosses, the boss places left to MarkChampions) and
    /// Champions::route_chance: each fork layer from route_from_arena on that is no boss layer and does not follow a layer that
    /// held one gets one champion node by that chance (two draws a layer from the run's own stream, so a grown endless map
    /// keeps the earlier layers' marks). Online its champion is one the run may field (OnlineAllows).
    void MarkRouteChampions(std::uint64_t seed);
    /// The arena now is a route champion's (its supplies and rewards Champions::route_reward_mult times).
    [[nodiscard]] bool RouteChampionNow() const;
    /// The node `node` of layer `layer` is a route champion's (not online's champion where a boss would be).
    [[nodiscard]] bool RouteChampionAt(int layer, int node) const;
    /// A route's reward_mult for the arena now (a route champion's times route_reward_mult); 1 without a route.
    [[nodiscard]] double RewardMult(const RouteDef* route) const;
    /// A champion's health multiplier at the current arena: the boss's of its ladder arena (endless: of its depth).
    [[nodiscard]] double ChampionHpMult() const;

    RunState run_;
    std::optional<Streams> streams_;
    mutable StringSet offer_avoid_;  // MakeOfferContext's: the other players' offers (M10)
    std::optional<RunSummary> last_summary_;
};

/// Makes a seat active for a scope (RunController::ActivateSeat), then the one before again.
class SeatScope {
  public:
    SeatScope(RunController& rc, int seat) : rc_(rc), previous_(rc.ActiveSeat()) { ok_ = rc_.ActivateSeat(seat).ok(); }
    ~SeatScope() { (void)rc_.ActivateSeat(previous_); }
    SeatScope(const SeatScope&) = delete;
    SeatScope& operator=(const SeatScope&) = delete;
    [[nodiscard]] bool ok() const { return ok_; }

  private:
    RunController& rc_;
    int previous_ = 0;
    bool ok_ = false;
};

}  // namespace rm
