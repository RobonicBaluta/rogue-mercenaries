#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rm/common.h"
#include "rm/mod_files.h"

namespace rm {

struct ProfileStats;
struct AchievementsRecord;

/// What a themed unlock challenge counts (configs/characters.json "unlock_kind").
enum class ChallengeKind {
    None,
    RunsCompleted,    // completed runs with any character
    RunsCompletedAs,  // completed runs as "unlock_character"
    TotalKills,
    BestArena,        // most arenas cleared in one run
    CreditsEarned,    // lifetime banked credits
    NoDamageArenas,   // arenas cleared without taking damage
    SRankArenas,      // arenas rated S
    SPlusArenas,      // all characters, from the profile achievement counters
    JillMirror,       // the secret earned by beating Jill as Jill
    BossBeaten,       // "unlock_boss" in the profile's bosses beaten (a ladder key or boss:<class>)
};
std::optional<ChallengeKind> ParseChallengeKind(std::string_view name);
std::string_view ChallengeKindName(ChallengeKind k);

/// A themed unlock condition shared by characters and skins (None = unlocked from the start).
struct Challenge {
    ChallengeKind kind = ChallengeKind::None;
    std::int64_t count = 0;  // target for the counted kind
    std::string character;   // for RunsCompletedAs
    std::string boss;        // for BossBeaten (ProfileStats::bosses_beaten)
    std::string text;        // shown to the player while locked
};

/// Weapons named by category ("shotgun", see weapons.h) or base id. Empty = every weapon.
struct WeaponFilter {
    std::vector<std::string> categories;
    std::vector<std::string> ids;
    [[nodiscard]] bool Empty() const { return categories.empty() && ids.empty(); }
    /// True for a weapon of a listed category or id; true for every weapon when empty.
    [[nodiscard]] bool Allows(std::string_view base_id, std::string_view category) const;
};

/// The special buttons: a build's special (0), its special_2 (1), a charm's transformation of its own or the build's special_3
/// (2) and the build's special_4 (3; Battle Suit Jill's four Twin Fury moves, the Twin Fury rebuilt workshop, 2026-12-14);
/// while transformed, its moves (CharmTransform::moves) on 0..2 and four more (3..6: Midnight Wesker's face buttons).
constexpr int kSpecialSlots = 4;
constexpr int kFormSlots = 7;

/// How a skill fills (the Character Skills workshop, 2026-12-10: "some skills should be kill based, some should be very
/// long but get charged with kills"). Empty or "time": the clock, cooldown_seconds after each use (every special until
/// then). "long": the same clock, each of the player's kills taking seconds_per_kill off it. The counted kinds hold
/// charges (RunState::SpecialUse::charges): "kills" fills with `kills` kills, a melee kill counting two; "style" with
/// `kills` kills of one `style` ("melee" or "headshot"); "stock" holds up to `stock` charges, one more each `kills` kills;
/// "streak" with `kills` kills in a row, each within window_seconds of the one before; "hurt" with the damage the player
/// takes, hurt_share of their health. Only the player's own kills count (R3). A counted skill starts the run empty, a timed
/// one ready; either keeps its charge from one arena to the next (R4).
/// Battle Suit Jill's Twin Fury moves (the Twin Fury rebuilt workshop, 2026-12-14: "slide (with 2 charges and a small cooldown
/// in between) ... forward stream is killing and tied to spin, so it takes charges from spin"): "charges" holds up to `stock`
/// charges, one coming back each `seconds` after its move is over (one at a time; full at the run's start and each arena's);
/// "shared" has none of its own: a use takes `cost` of the charges of the button `from` (a stock). A counted kind's use takes
/// `cost` charges (the spin its whole stock).
struct SkillCharge {
    std::string kind;
    int kills = 0;
    int stock = 1;
    double seconds_per_kill = 0.0;
    double window_seconds = 0.0;
    double hurt_share = 0.0;
    std::string style;
    double seconds = 0.0;  // charges: each charge's time back
    int cost = 1;          // the charges a use takes
    int from = -1;         // shared: the button whose charges it spends
    /// charges: every charge back at once, `seconds` after the last use (Midnight Wesker's three dashes at Lv 3, the Skills
    /// Upgrade workshop, 2026-12-27); never from the file (RunController::MoveCharge sets it).
    bool all_back = false;
    /// A kind with charges (kills, style, stock, streak, hurt, charges, shared); the clock's kinds (time, long) have none.
    [[nodiscard]] bool Counted() const {
        return kind == "kills" || kind == "style" || kind == "stock" || kind == "streak" || kind == "hurt" || kind == "charges" ||
               kind == "shared";
    }
    /// The charges it holds at most (a shared one: those of its button, RunController::Special). The file gives `stock` only to
    /// the stock and charges kinds; a level may give a kills or style one more (Chris's Haymaker holds two at Lv 2).
    [[nodiscard]] int Most() const {
        return kind == "stock" || kind == "charges" || kind == "kills" || kind == "style" ? std::max(1, stock) : 1;
    }
};

/// A build's special move, used with a button combo during an arena (the adapter reads the
/// input and performs it; the core keeps its cooldown and availability).
struct SkinSpecial {
    // "dash", "dual_smg" and the other Twin Fury moves (IsTwinFuryKind), "backup", "burst", "element_pick" (the tester), "flip", "perfect_dodge" (Classic Jill: power
    // the sure crits a perfect one gives, duration_seconds untouchable), "arm_sweep" (Krauser), "charge" (Claire's ride:
    // power the damage to each one knocked down in her path, duration_seconds untouchable); a charm's transformation's
    // "transform" and "uroboros_strike" (CharmTransform); empty = none
    std::string kind;
    std::string name;              // HUD label
    std::string icon;              // icons/<icon>.png
    double cooldown_seconds = 0.0;
    int every_arenas = 0;          // > 0: once per this many arenas (Josh: 2)
    double power = 0.0;            // dash: metres; dual_smg, burst: damage per enemy (per pulse)
    double duration_seconds = 0.0; // dash, burst: invulnerability; dual_smg: burst length
    std::string text;              // what it does, one line: the SKINS screen's moves (2026-11-30); empty: none shown
    /// A transformation's move: the chain of the form's attacks it needs first (the arm dance, a finisher at CHAIN x3: the
    /// Uroboros Wesker Oomph workshop, 2026-12-10, "chain finishers"); 0 none. The adapter keeps the chain.
    int needs_chain = 0;
    SkillCharge charge;            // how it fills (the clock unless a skill says otherwise)
    [[nodiscard]] bool Any() const { return !kind.empty(); }
};

/// Battle Suit Jill's Twin Fury moves (the Twin Fury rebuilt workshop, 2026-12-14): the sweep ("dual_smg", today's kind), the
/// spin ("smg_spin", her ultimate), the slide ("smg_slide") and the forward stream ("smg_stream"). Her two SMGs fire in each,
/// and each is unstoppable while it plays (RunState::no_reaction_until).
[[nodiscard]] inline bool IsTwinFuryKind(std::string_view kind) {
    return kind == "dual_smg" || kind == "smg_spin" || kind == "smg_slide" || kind == "smg_stream";
}

/// The character skills (configs/skills.json; the Character Skills workshop, 2026-12-10): one skill per character on
/// LB+RB from the run's start, a skin's own special moving to LB+R3. Every switch is in the file (the user's idea: "Make it
/// easy to rollback for each character independently"): `enabled` for all of them, each character's own, and each skin's.
struct SkillEntry {
    std::string character;
    bool enabled = true;
    /// The skin's own special (on LB+RB already, or a trait's that takes it at the run's start) is this character's skill:
    /// Claire's Biker Charge and Krauser's Mutated Arm, as today. Else `skill` is.
    bool own_special = false;
    SkinSpecial skill;
    /// Each skin's switch (false: that skin plays without the skill); a skin not listed has it.
    StringMap<bool> skins;
};
/// One move's two shop levels (the Skills Upgrade workshop, 2026-12-27, https://claude.ai/artifact/3spm3n6gZSiznHbz7zTK4R: "when
/// you upgrade the skills ... you should get more things, also for characters with more than one skill, they should upgrade
/// individually and do something cool"): each level its own trick (RunController and the adapter do them by the move's
/// kind) and today's boost with it, Lv 2 `faster` and Lv 3 `harder` where the move has something to charge or hit.
struct MoveUpgrade {
    std::string trick;                // whose tricks: "" its kind's; "wesker_dash", "piers_dash" (the two dashes differ)
    std::array<std::string, 2> text;  // Lv 2's and Lv 3's trick in a few words (the shop's tile, the SKINS screen); "" none
    bool faster = true;               // Lv 2 also charges it SkillsConfig::faster sooner
    bool harder = true;               // Lv 3 also hits SkillsConfig::harder harder
};
/// A character with several moves pays less for each level (the workshop's "less"): `prices` once it has `moves` or more.
struct MovePrices {
    int moves = 2;
    std::array<std::int64_t, 2> prices{};
};
struct SkillsConfig {
    bool enabled = false;  // the file's own switch; off (or no file): no character has a skill of its own
    /// The shop's skill upgrades (R7): level 1 makes it charge `faster` sooner (a quarter: its clock, kills or damage
    /// times 0.75), level 2 makes it `harder` stronger (half again: its damage, heal, length or shots); each level's price.
    double faster = 0.25;
    double harder = 0.5;
    std::array<std::int64_t, 2> prices{2500, 5000};
    std::vector<MovePrices> prices_by_moves;  // the most moves first that a character has at least
    /// The moves with levels, by kind, or "kind@character" for one character's (Midnight Wesker's dash is not Piers's): every
    /// skill and every skin's own move listed here has its own two levels (a move not listed has none).
    StringMap<MoveUpgrade> moves;
    std::vector<SkillEntry> characters;
    [[nodiscard]] const SkillEntry* Of(std::string_view character) const {
        for (const SkillEntry& e : characters) {
            if (e.character == character) return &e;
        }
        return nullptr;
    }
    [[nodiscard]] const MoveUpgrade* MoveOf(std::string_view character, std::string_view kind) const {
        if (kind.empty()) return nullptr;
        if (auto it = moves.find(std::string(kind) + "@" + std::string(character)); it != moves.end()) return &it->second;
        if (auto it = moves.find(kind); it != moves.end()) return &it->second;
        return nullptr;
    }
    /// Each level's price for a character with `count` moves with levels.
    [[nodiscard]] std::array<std::int64_t, 2> PricesFor(int count) const {
        const MovePrices* best = nullptr;
        for (const MovePrices& p : prices_by_moves) {
            if (count >= p.moves && (best == nullptr || p.moves > best->moves)) best = &p;
        }
        return best != nullptr ? best->prices : prices;
    }
};

/// One of a transformation's own moves (the user, 2026-11-30: "while wesker is in uroboros form the buttons don't change
/// names and you don't have stuff to do ... the LB combo option with the face buttons when he's in uroboros form for
/// extra attacks"): on the special button `slot` (0..kFormSlots-1) while transformed, with its own recharge. Kinds:
/// "lash", "javelin", "slam", "tornado", "surge", "eruption", "arm_dance" and "leap" (the boss's own, the Uroboros Wesker
/// Oomph workshop, 2026-12-10), and "end" (the transformation ends now: its duration_seconds the end's own length, each
/// whole second left before it back as a kill stack).
struct FormMove {
    int slot = 0;
    SkinSpecial move;
};

/// A charm's transformation (the user, 2026-11-24: "at 30 if you have midnight wesker the burst button combo
/// should transform you into uroboros wesker ... for 12 seconds you are invulnerable (don't even flinch) and the
/// other button combo lets you do some uroboros wesker attacks, with a high cooldown on the transformation (but
/// lets you do burst in the meantime)"). While the charm is carried with `stacks` kill stacks (0: its
/// kill_stack_max) on the skin `skin`, the special button `slot` transforms in place of its own special; for
/// special.duration_seconds the player takes no damage and no hit's reaction and breaks every grab, and the other
/// button does `attack`. special.cooldown_seconds runs from the transformation's end; meanwhile the button does
/// its own special again.
struct CharmTransform {
    std::string skin;
    int stacks = 0;
    int slot = 1;
    SkinSpecial special;             // kind "transform"; power: the blast as it starts
    double cinematic_seconds = 0.0;  // its start's scene: the enemies held, the camera on the player
    SkinSpecial attack;              // kind "uroboros_strike": the other button's while transformed
    /// Its own moves while it lasts (FormMove), in place of `attack`: every button its move, none else. With a slot the
    /// build has no special on (2), the button is the transformation's alone: its special shows there while not ready.
    std::vector<FormMove> moves;
    /// The transformation spends the stacks it needs (the virus is its price; 2026-11-30), and none are gained while it
    /// lasts.
    bool spends_stacks = false;
    /// Kills feed it (the Uroboros Wesker Oomph workshop, 2026-12-10, "kills feed it"): each kill while it lasts adds
    /// kill_seconds, until its end begins, up to longest_seconds from its start (0: no longest but its own length).
    double kill_seconds = 0.0;
    double longest_seconds = 0.0;
    /// Its hits grow with the arena as the enemies' toughness does (the economy ladder's toughness_per_arena from its
    /// growth_from_arena: RunController::FormDamageScale), and hit big ones (bosses, champions, elites, heavies) this
    /// much more (0.5: half as hard again). The same workshop, "both".
    bool damage_grows = false;
    double big_damage = 0.0;
    [[nodiscard]] bool Any() const { return special.Any(); }
    [[nodiscard]] const FormMove* MoveOn(int button) const {
        for (const FormMove& m : moves) {
            if (m.slot == button) return &m;
        }
        return nullptr;
    }
    /// Its end's own length (the "end" move's duration_seconds; 0 without one): kills add nothing once it has begun.
    [[nodiscard]] double EndingSeconds() const {
        for (const FormMove& m : moves) {
            if (m.move.kind == "end") return m.move.duration_seconds;
        }
        return 0.0;
    }
};

/// A charm (the user's Perk Workshop picks, 2026-11-24): an item that takes a cell of the grid and
/// acts while the player carries it (the adapter reports what is carried, RunController::SetCarriedCharms).
/// The game holds it as `game_item`, a treasure no run ever hands out; the adapter draws `picture` over
/// that treasure's picture and gives it `name`. A skin's build or a perk's brings it; it is handed over
/// when the run starts.
struct CharmDef {
    std::string id;                    // "fidelity_card"
    std::string name;                  // "Fidelity Card"
    std::string description;
    std::int64_t game_item = -1;       // a treasure (category 4)
    std::string picture;               // configs\charms\<file>.png, 102x102, or one the adapter makes when the game
                                       // runs from the player's own item pictures (adapters/re5/src/made_pictures.h)
    int chest_weapon_every = 0;        // every n-th chest opened while carried holds a weapon
    std::string chest_weapon_rarity;   // ... of at least this rarity (empty: any)
    /// Each of the player's kills while carried adds a stack (up to kill_stack_max); each stack adds
    /// these run stats ("damage", "defense", "crit", "move_speed").
    StringMap<double> kill_stack_stats;
    int kill_stack_max = 0;
    bool stacks_end_on_hit = false;    // a hit the player takes clears the stacks
    bool breaks_grabs = false;         // while carried, a grab is broken at once (as SkinBuild::break_grabs)
    SkinSpecial special;               // usable while carried, on the special's button when the build has none
    /// While carried, every `craft_every_kills` kills it makes `craft_amount` of the next of `craft_items`, in turn
    /// (Classic Jill's Reloading Tool: RE3's gunpowder, the grenade launcher's flame, acid and freeze rounds).
    int craft_every_kills = 0;
    std::vector<std::int64_t> craft_items;
    int craft_amount = 1;
    CharmTransform transform;          // the kill stacks' last step (Midnight Wesker's Uroboros)
    /// The stacks its transformation needs.
    [[nodiscard]] int TransformStacks() const { return transform.stacks > 0 ? transform.stacks : kill_stack_max; }
};

/// Rounds that come by themselves when every gun the player carries is empty and none of their
/// rounds is in the grid (Scavenger): for the gun in hand's category, after `seconds`.
struct AmmoRegen {
    double seconds = 0.0;
    int rounds = 0;
};

/// A skin's build (configs/characters.json skin "build", ROADMAP M8): rules a run of that skin
/// plays by. Defaults change nothing.
struct SkinBuild {
    std::string name;              // the build's name in the menus
    std::string icon;              // icons/<icon>.png next to it
    std::string summary;           // one line for the SKINS screen
    WeaponFilter offered_weapons;  // rewards, the shop and chests offer only these
    WeaponFilter usable_weapons;   // others: the shop shows them but cannot sell them, rewards skip them
    StringMap<double> category_damage;  // additive damage fraction per weapon category
    double supplies_mult = 1.0;    // supplies earned in arenas and from rewards
    int free_shop_rerolls = 0;     // shop rerolls without cost, per shop visit
    double rarity_shift = 0.0;     // added to the rarity of rewards and shop offers
    WeaponFilter uncapped_upgrades;  // weapons that level past economy upgrades.max_level (empty = none)
    std::string starting_weapon;     // base id handed over when the run starts
    std::string starting_weapon_rarity;  // its rarity name (empty = common)
    /// Its upgrade level (1..economy upgrades.max_level; Business Sheva's level 2 VZ61, the user 2026-11-30: "an
    /// upgraded one for starters"): its SHOP steps from the start, as if bought.
    int starting_weapon_level = 1;
    /// Game items handed over when the run starts, with their counts (JSON keys may be hex: Business Sheva's 80 rounds
    /// of Machine Gun Ammo, "more ammo for the smg").
    std::vector<std::pair<std::int64_t, int>> starting_items;
    /// Naira the run starts with besides the economy's (Clubbin' Sheva's and Jacket Leon's 200, the user 2026-11-30).
    std::int64_t starting_supplies = 0;
    /// More base ids handed over at common rarity when the run starts, after starting_weapon (the
    /// tester's Gatling and rocket launcher).
    std::vector<std::string> more_starting_weapons;
    /// The run starts with the build's own weapons only (the tester, 2026-11-22: "make my tester
    /// character have only the flamethrower"): the hands take its first one, and the pistol and its
    /// rounds go (the adapter). Later arenas carry what the run holds, guns bought or won included
    /// (Business Sheva, 2026-11-30: "she should only start with the SMG"); the tester's kit stays alone.
    bool only_build_weapons = false;
    double max_health_mult = 1.0;    // the adapter scales the player's maximum health
    /// Game item id -> the stack size the adapter allows for it during the run (JSON keys may be
    /// hex, "0x010A").
    std::vector<std::pair<std::int64_t, int>> stack_max;
    double ammo_stack_mult = 1.0;    // the adapter multiplies every ammo stack's size
    std::vector<std::string> extra_weapons;  // build-only weapons (weapons.json build_only) this build is offered
    double melee_damage = 0.0;       // additive damage fraction on melee hits (needs melee_detect)
    /// Each melee kill adds one stat for the rest of the run, picked at random: "damage",
    /// "defense", "max_health", "crit" -> the amount it adds (fractions).
    StringMap<double> melee_kill_stats;
    StringMap<double> melee_kill_caps;  // a stat at its cap is not rolled again (none: no cap)
    /// A run length's own pace (run length id -> stat -> gains): in a run of that length a stat
    /// reaches its cap in that many gains (each adds cap / gains), in place of melee_kill_stats.
    StringMap<StringMap<int>> melee_kill_gains_by_length;
    double heal_mult = 1.0;          // healing items heal this much
    /// A supply crate's take lasts this much of supply_crates.take_seconds (Sheva's Scavenger: 0.5, twice as fast; the Ammo
    /// on Bosses workshop, 2026-12-10).
    double supply_take_mult = 1.0;
    /// A supply crate holds this much of its rounds (Sheva's Scavenger: 1.5; the Better Resupply on Bosses workshop,
    /// 2026-12-25, the user's quick pick "her crates hold half again as much").
    double supply_rounds_mult = 1.0;
    /// A heal of at least this fraction of max health (spray, mixed herbs; 0 = never) also makes
    /// the player invulnerable and stronger for a while.
    double heal_buff_fraction = 0.0;
    double heal_invulnerable_seconds = 0.0;
    /// The boss Wesker's own dodge (Midnight Wesker; the Wesker and Uroboros Wesker workshop, 2026-12-28, "a dodge of his own"):
    /// the next blow, shot or grab misses as he sidesteps it, then again this many seconds later (0 = none).
    double dodge_seconds = 0.0;
    double heal_damage_bonus = 0.0;
    double heal_damage_seconds = 0.0;
    std::int64_t drops_as = -1;      // enemy drops and chest items become this game item (-1 = no)
    bool chest_keys_exempt = false;  // opens chests without keys
    int extra_chests = 0;            // chests placed in each arena besides economy chests.per_arena
    /// Game item id -> its stack size times this (after stack_max; JSON keys may be hex).
    std::vector<std::pair<std::int64_t, double>> stack_mult;
    WeaponFilter never_offered;      // rewards, the shop and chests never offer these
    bool drops_as_held_ammo = false; // ammo and recovery items picked up become ammo for the gun in hand
    /// The user's rework of the pickups-into-ammo builds (2026-11-24): a kill refills `kill_refill_fraction` of the gun
    /// in hand's magazine by `kill_refill_chance` (Scavenger: "killing enemies refills current weapon (not completely)
    /// on chance"), and a headshot with a gun of a listed category gives its round back by its chance (Separate Ways'
    /// rifles).
    double kill_refill_chance = 0.0;
    double kill_refill_fraction = 0.0;
    /// Whose refill it is, for its card (BonesKel on Discord, 2026-12-14: Fourth Survivor's refills came unseen): a perk's
    /// name when a perk's refill became the build's (ApplyPerkBuild); empty for the build's own (its `name`).
    std::string kill_refill_source;
    StringMap<double> headshot_refund;
    /// Game item picked up -> the item given instead (JSON keys and values may be hex).
    std::vector<std::pair<std::int64_t, std::int64_t>> pickup_as;
    /// Game item -> the item the run gets in its place wherever it comes from: picked up, a chest, a reward,
    /// the shop (which lists the item given) and the perks' items (Safari Chris, 2026-11-23: "should pick only
    /// change mines from grenades and stuff, also when bought from shop or given by chest, but should get ammo").
    std::vector<std::pair<std::int64_t, std::int64_t>> items_as;
    /// Proximity bombs (the adapter tells their hits by the bomb's unit): this much more damage (a fraction),
    /// and a wider blast: those within mine_blast_m metres of an enemy the blast hit take mine_blast_fraction
    /// of its biggest hit.
    double mine_damage = 0.0;
    double mine_blast_m = 0.0;
    double mine_blast_fraction = 0.0;
    /// An item every so many of the player's kills (Safari Chris: a bomb every 8; the user, 2026-11-23:
    /// "some way to generate mines"); -1 = none.
    std::int64_t kill_item = -1;
    int kill_item_every = 0;
    int kill_item_amount = 1;
    /// The damage explosions do to the player (the adapter: a hit by no character, a bomb's, a grenade's,
    /// a barrel's, a rocket's), times this (Safari Chris: 0.5; "he should also get less damage from explosions").
    double explosion_damage_mult = 1.0;
    /// Hand grenades (the adapter tells their hits by the grenade's unit, uWp06; the Perk Workshop's
    /// Grenade Pouch and Squad Tactics): this much more damage, a wider blast as the bombs' (mine_blast_*),
    /// and cluster_bomblets bomblets that go off around it a moment later, each cluster_damage_fraction of
    /// its biggest hit to the enemies within cluster_radius_m (never to a player).
    double grenade_damage = 0.0;
    double grenade_blast_m = 0.0;
    double grenade_blast_fraction = 0.0;
    int cluster_bomblets = 0;
    double cluster_damage_fraction = 0.0;
    double cluster_radius_m = 0.0;
    bool incendiary_burns = false;     // an incendiary grenade's hits burn as the Incendiary element (Fire Pouch)
    bool flash_masked = false;         // a flash grenade stuns the masked Majini too (Flash Pouch)
    double flash_extra_seconds = 0.0;  // ... and every stun it makes lasts this much longer
    /// Weapon category -> the rounds that come when everything is empty (Scavenger; the adapter).
    StringMap<AmmoRegen> empty_ammo_regen;
    std::vector<CharmDef> charms;      // handed over when the run starts
    bool break_grabs = false;        // a grab is broken at once: the grabber's own grab is ended (the adapter's families)
    /// Base id the shop always offers, with no unlock, until the run holds it (Heavy Metal's
    /// Gatling), at shop_weapon_price supplies (0: the common weapon price).
    std::string shop_weapon;
    std::int64_t shop_weapon_price = 0;
    // The rarity remake's elements on the build's guns (element names, rm::ParseElement): every gun's
    // hits carry gun_elements, and with arena_element one more random element, drawn each arena.
    std::vector<std::string> gun_elements;
    /// gun_elements only on guns of these categories (empty: every gun); the others keep the element they rolled
    /// (the user, 2026-11-24: Hound Wolf Sheva's and Winter Rebecca's "only their category").
    std::vector<std::string> gun_elements_categories;
    bool arena_element = false;
    bool refine_every_shop = false;  // every shop offers a refine (economy refine)
    double refine_price_mult = 1.0;  // refines in the shop cost this much
    double fuel_regen_mult = 1.0;    // the flamethrower's fuel comes back this much faster
    // The run starts with a handgun in the hands: a costume whose loadout holds another gun (Fairy
    // Tale Sheva's M3, under Hound Wolf Sheva) takes its own handgun instead (the adapter).
    bool pistol_in_hand = false;
    bool fifth_survivor = false;
    bool funded_ammo = false;
    bool elite_training = false;
    // Weapons whose rounds never run out (the tester): the adapter marks them the way the game's own
    // Infinite Ammo bonus does, so no shot uses a round and a one-use gun is never thrown away.
    WeaponFilter infinite_ammo;
    // The skins round of 2026-11-30 (the user's Skin Workshop picks, https://claude.ai/artifact/RYBnwMrPrJaHuRxi5cy7gz):
    /// HUNK's Neck Snap: a melee hit on an enemy (no boss) under this share of its health kills it (the adapter); 0: none.
    double melee_execute_below = 0.0;
    /// Damnation Ada's Femme Fatale: a melee kill of the player's heals this share of their maximum health; 0: none.
    double melee_kill_heal = 0.0;
    /// RE6 Chris's Alpha Team: game items handed over on every arena clear (JSON keys may be hex).
    std::vector<std::pair<std::int64_t, int>> clear_items;
    /// Krauser's Soldier of Fortune: Naira for every kill of the player's besides the economy's, and the shop's prices times
    /// shop_price_mult.
    std::int64_t kill_supplies = 0;
    double shop_price_mult = 1.0;
    /// Mr. Death's kill chains (the user: "Kill chains get him goodies, the more he chains the better it is"): when the
    /// arena's kill chain (the score climb's) reaches `at` with the player's kill, `amount` of `item`.
    struct ChainItem {
        int at = 0;
        std::int64_t item = -1;
        int amount = 1;
    };
    std::vector<ChainItem> chain_items;
    /// Piers's Overcharge: every `every` kills of the player's charge the next gun hit, a bolt through everything in its line
    /// (the adapter: `damage` to each enemy within `width_m` of the line from the player through the enemy hit, up to
    /// `range_m` from them); every 0: none.
    struct Overcharge {
        int every = 0;
        double damage = 0.0;
        double width_m = 1.0;
        double range_m = 30.0;
    } overcharge;
    /// Krauser's arrows (the user, 2026-11-30: "add arrows, right now bows are infinite ... so he needs arrows to play and
    /// he can get them back also by kiling melee (including mutated arm)"). The game's longbow never uses a round (its
    /// weapon record, research/re5-engine-map.md): with `start` above 0 the adapter makes the player's bow use one an
    /// arrow, `start` of them when it first comes and at most `max` carried; `per_melee_kill` more for each melee kill of
    /// the player's (the Mutated Arm's too) and `per_clear` for each arena cleared. start 0: the game's own bow.
    struct BowArrows {
        int start = 0;
        int max = 0;
        int per_melee_kill = 0;
        int per_clear = 0;
        [[nodiscard]] bool Any() const { return start > 0; }
    } bow_arrows;
    /// Sherry's Regeneration (the user's pick, with "heals cap at 80%"): `after_seconds` without a hit, health comes back
    /// by `per_second` of the maximum a second, up to `cap` of it (the adapter); per_second 0: none.
    struct Regen {
        double after_seconds = 5.0;
        double per_second = 0.0;
        double cap = 1.0;
    } regen;
    /// kill_refill only for kills with a gun of these categories (Claire's Shotgun Rush: "a shotgun kill may give a shell
    /// back"); empty: any gun in hand.
    std::vector<std::string> kill_refill_categories;
    /// Claire's Raccoon City Biker (the user's pick, 2026-11-30: "Shotgun hits push enemies back"): weapon category -> the chance
    /// a hit of the player's with it blows a regular enemy back (the adapter; a Majini's own reaction).
    StringMap<double> knockback;
    /// Her builds' twists on her charge (special 0): each kill of the player's takes this many seconds off its recharge
    /// (Harvardville), its hits burn (Rockfort Island), using it makes the next this many shots critical (Shotgun Rush).
    double special_refund_per_kill = 0.0;
    bool special_burns = false;
    int special_sure_crits = 0;
    /// The longbow aims with the game's laser sight (Krauser's, the user 2026-11-30: "make his bow have a laser"; the adapter
    /// sets the longbow's weapon record's mbLaserSight while the run wants it).
    bool bow_laser = false;
    SkinSpecial special;
    SkinSpecial special_2;  // a second special on its own button (Wesker's burst)
    SkinSpecial special_3;  // ... a third (LB+L3) and a fourth (LB+A): Battle Suit Jill's Twin Fury moves (2026-12-14)
    SkinSpecial special_4;
    std::string special_charm;  // the charm whose special is on special_charm_slot (ApplyCharmSpecial): usable while it is carried
    int special_charm_slot = 0;
    /// The button of the character's skill (configs/skills.json, ApplySkills): its charge's kinds, the shop's upgrades and
    /// the HUD's line are this one's; -1: no skill (a skin switched off, or skills off).
    int skill_slot = -1;
    [[nodiscard]] const SkinSpecial& Special(int slot) const {
        static const SkinSpecial kNone;
        return slot == 0 ? special : slot == 1 ? special_2 : slot == 2 ? special_3 : slot == 3 ? special_4 : kNone;
    }
    [[nodiscard]] bool Uncapped(std::string_view base_id, std::string_view category) const {
        return !uncapped_upgrades.Empty() && uncapped_upgrades.Allows(base_id, category);
    }
};

/// A character skin (costume). Overrides change the archetype a little: the weapons a run
/// can start with, the starting perk and extra character skills. Empty fields keep the
/// character's own values.
/// A third-party mod a skin wears (SkinMod, rm/mod_files.h): without it the skin is listed but not
/// selectable (CharacterGate::NotInstalled), with where to get it.
struct SkinDef {
    std::string id;
    std::string name;
    /// The adapter's costume/character slot for this skin (game-specific; -1 = unknown).
    std::int64_t costume_index = -1;
    std::vector<std::string> starting_weapons;
    std::string starting_passive;
    std::vector<std::string> skill_pool;
    Challenge unlock;
    SkinBuild build;
    std::optional<SkinMod> mod;  // a third-party mod's look (costume_index: the costume it stands in for)
};

/// Playable character definition (configs/characters.json).
struct CharacterDef {
    std::string id;
    std::string name;
    /// The name in a sentence ("Wesker", "Chris"; empty: `name`) and its "his" or "her" (the supply perks' rows,
    /// rm/supply_gifts.h: "RE4 Wesker starts with his Lightning Hawk made Epic").
    std::string short_name;
    std::string possessive;
    /// false = reserved/future entry; never selectable or purchasable until the adapter supports it.
    bool enabled = true;
    /// Listed and playable only on an install that asks for it (the adapter's "test_character",
    /// RunController::SetTesterCharacters): a character for testing, never shown to players.
    bool tester_only = false;
    /// Weapon base ids a run may start with (the loadout roll picks one). Without the
    /// "weapon_id" capability the pick is used as the single sidearm slot.
    std::vector<std::string> starting_weapons;
    /// Perk id granted at run start (empty = none).
    std::string starting_passive;
    /// Character-specific perk ids allowed in addition to the general pool.
    std::vector<std::string> skill_pool;
    /// Free-form mechanic id implemented by the adapter (empty = none).
    std::string exclusive_mechanic;
    /// 0 = not purchasable with credits.
    std::int64_t unlock_cost_credits = 0;
    /// Challenge that unlocks the character. A character with neither a cost nor a
    /// challenge is unlocked from the start.
    Challenge unlock;
    /// The adapter's costume/character slot for this character (game-specific; -1 = unknown).
    std::int64_t costume_index = -1;
    /// Skins; the loader guarantees at least one (the first is the default).
    std::vector<SkinDef> skins;
    /// The build of the skin a run plays (set by ApplySkin; a character has none of its own).
    SkinBuild build;
};

/// NotInstalled: a mod skin whose mod is not in RogueMercenaries\mods (RunController::SetInstalledModSkins).
enum class CharacterGate { Selectable, Unknown, Disabled, Locked, NotInstalled };
std::string_view CharacterGateName(CharacterGate g);

/// Selectability for StartRun: unknown/disabled/locked characters are rejected.
CharacterGate CheckCharacter(const CharacterDef* def, const StringSet& unlocked_characters);
/// Locked while the skin's challenge is unmet (skin ids share the unlocked_characters set).
CharacterGate CheckSkin(const SkinDef& skin, const StringSet& unlocked_characters);

/// Progress toward a challenge, clamped to the target. met() is false without a challenge.
struct ChallengeProgress {
    std::int64_t current = 0;
    std::int64_t target = 0;
    [[nodiscard]] bool met() const { return target > 0 && current >= target; }
};
/// Old profiles have only per-character counts. Keep those, then record one S+ per arena.
std::int64_t SPlusClears(const AchievementsRecord& achievements);
ChallengeProgress CheckChallenge(const Challenge& challenge, const ProfileStats& stats,
                                 const AchievementsRecord* achievements = nullptr);
ChallengeProgress CheckChallenge(const CharacterDef& def, const ProfileStats& stats);

/// The named skin, or the default (first) one for an empty id; nullptr if unknown.
const SkinDef* FindSkin(const CharacterDef& def, std::string_view skin_id);
/// The character with the skin's overrides applied (what a run plays).
CharacterDef ApplySkin(const CharacterDef& def, const SkinDef& skin);
/// A perk's build changes on top of the run's (a style perk with a cost: Boulder Puncher, Superior
/// Being): category damage, melee damage and rarity shift add; health, heals, supplies and stack
/// sizes multiply; filters, conversions and flags join. Name, icon, specials and weapons stay.
void ApplyPerkBuild(SkinBuild& build, const SkinBuild& perk);
/// A build without a special takes the first of its charms' (special_charm names that charm) on its first free button
/// (special_charm_slot: LB+R3 when the character's skill has LB+RB; Ada's Grapple Gun with her Assassin's Mark).
void ApplyCharmSpecial(SkinBuild& build);
/// configs/skills.json on the characters' skins (the content loader, once): each skin whose switches are on gets its
/// character's skill on LB+RB (skill_slot 0), its own special moving to LB+R3 (R2 "both"); an own_special entry marks the
/// skin's LB+RB special as the skill. Problems (no free button, an unknown character or skin) go to `errors`.
void ApplySkills(std::vector<CharacterDef>& characters, const SkillsConfig& skills, std::vector<std::string>& errors);
/// A move's level in one line (`level` 1: Lv 2, 2: Lv 3): its trick and that level's boost with it ("A third charge; 25%
/// faster"), the boost alone for a move without tricks ("Charges 25% faster"). The shop's tile (56 characters online), the
/// SKINS screen and the RUN card (the Skills Upgrade workshop, 2026-12-27).
std::string MoveLevelLine(const SkillsConfig& skills, const MoveUpgrade& u, int level);
/// A page the MOD screen may open in the browser: a Nexus Mods page, or a thread of the RE5 modding forum (Sherry's mod is
/// there, 2026-11-30). Nothing else.
bool AllowedModPage(std::string_view url);
/// Regeneration's health over `dt` seconds, as a share of the maximum: none until `unhurt_seconds` reaches
/// regen.after_seconds or while `health` (a share of the maximum) is at regen.cap; never past the cap.
double RegenHeal(const SkinBuild::Regen& regen, double unhurt_seconds, double dt, double health);

}  // namespace rm
