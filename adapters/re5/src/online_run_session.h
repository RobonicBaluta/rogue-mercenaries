#pragma once

// Host-owned, in-memory Rogue run for the online integration. This module has
// no engine pointers, network transport, profile store, or global side effects.
// Callers must validate peer identity, own game objects on the game thread,
// and apply each seat's inventory only on that player's machine.
#include <cmath>
#include <array>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/run_controller.h"
#include "rm/routes.h"
#include "rm/shop.h"
#include "curse_toll.h"
#include "online_arena_codec.h"
#include "online_arena_pool.h"
#include "online_bosses.h"
#include "online_chest_codec.h"
#include "online_flare.h"
#include "online_inventory_codec.h"
#include "online_start_at.h"
#include "online_stop_vote.h"
#include "scene_look_math.h"

namespace rmre5::online_run {

// Equipment in RE5's weapon item group includes throwable consumables as well as firearms.
// The owner also verifies its native stack rule before any grant or charge.
using online_inventory::ShopConsumable;

struct Player {
    std::string character;
    std::string skin;
};

// ChooseElement (2026-11-29, M11b B5): the seat's first gun waiting for its element takes choice 0 to 2 (those offered: an Epic
// refine's two, the Tricell Lab Bench's three) or kRandomElementChoice (a random one), as offline's MatchElement. The Lab Bench
// offered two online until 2026-12-28 (the "Online: the next batch" workshop: three, as solo).
// VoteStop and PickStop ("?" stops online, 2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote"): a seat's
// vote for one of the stop's choices (`holds`: that player holds the item the choice hands over), and its own pick after it.
enum class CommandKind { ResultsReady, ChooseReward, Purchase, RerollShop, LeaveShop, VoteRoute, RerollReward, ChooseElement, VoteStop,
                         PickStop, GiveNaira, ReturnToShop };
// ChooseElement's random one (online_intermission::kRandomElement on the wire), after the three an element pick may offer.
constexpr std::size_t kRandomElementChoice = 3;
// A charm the online run plays for the player carrying it: every charm of a build's (its treasure in their own grid). The
// Fidelity Card's chests (chest_weapon_every) count each carrier's own since 2026-12-28 (the "Online: the next batch" workshop),
// left out before.
inline bool CharmPlaysOnline(const rm::CharmDef& c) { return c.game_item >= 0; }
// What one press of the shop's GIVE hands the partner (the workshop's M1: "1,000 at a time").
constexpr std::int64_t kGiveNaira = 1000;
struct Command {
    int seat = -1;
    std::uint32_t revision = 0; // starts at one and advances per seat, including refusals
    CommandKind kind = CommandKind::ResultsReady;
    std::size_t choice = 0;    // offer/route index, or zero for an action without an index
    bool holds = false;        // VoteStop: the voter holds the choice's item
};
struct CommandOutcome {
    rm::Status status;
    bool duplicate = false;   // the exact prior response is safe to resend
    double healFraction = 0;
};
struct GrantBatch {
    std::uint32_t revision = 0;
    std::vector<rm::ItemGrant> items;
};

// M11b B2 (2026-11-29): the online run's profile, a private copy never saved. What the run reads from a profile to open its
// content is the bosses beaten (the ladder's lengths and hard bosses, the finale, Exotic refines, elites' elements and
// affixes): the host's, as offline the player's own. Its unlocks and equipped perks are each seat's (OnlineSeatContext),
// and each player banks into their own profile.
inline rm::Profile OnlineRunProfile(const rm::Profile& host) {
    rm::Profile run;
    run.stats.bosses_beaten = host.stats.bosses_beaten;
    // The run map's line of arenas (rm::RunMapPlan; the New Maps workshop, 2026-12-15): the host's, as the starting arena is.
    run.stats.maps_fought = host.stats.maps_fought;
    run.stats.last_run_maps = host.stats.last_run_maps;
    run.ascension = host.ascension;  // the host's Ascension level and pick (the user's pick for co-op: "The host's")
    return run;
}

// M11b B3: a seat's incoming damage on the wire (the arena heartbeat), and back. The build's blast share and heals ride along.
struct SeatHeals {
    double mult = 1.0, buffFraction = 0.0, untouchable = 0.0;
};
inline netprobe::ArenaIncoming IncomingToWire(const rm::IncomingProfile& p, double explosion, const SeatHeals& heals = {}) {
    netprobe::ArenaIncoming w;
    const auto f = [](double v, double lo, double hi) { return static_cast<float>(std::clamp(std::isfinite(v) ? v : lo, lo, hi)); };
    w.base = f(p.base, 0.0, 100.0);
    w.bonus = f(p.bonus, -10.0, 10.0);
    w.leaveFraction = f(p.leave_fraction, 0.0, 1.0);
    w.explosion = f(explosion, 0.0, 10.0);
    w.healMult = f(heals.mult, 0.0, 10.0);
    w.healBuffFraction = f(heals.buffFraction, 0.0, 1.0);
    w.healUntouchable = f(heals.untouchable, 0.0, 60.0);
    w.cheatDeathsLeft = static_cast<std::uint8_t>(std::clamp(p.cheat_deaths_left, 0, 16));
    for (const auto& l : p.low_hp) {
        if (w.lowHpCount >= netprobe::ArenaIncoming::kLowHp) break;
        w.lowHpBelow[w.lowHpCount] = f(l.below, 0.0, 1.0);
        w.lowHpValue[w.lowHpCount] = f(l.value, -10.0, 10.0);
        ++w.lowHpCount;
    }
    return w;
}

inline rm::IncomingProfile IncomingFromWire(const netprobe::ArenaIncoming& w) {
    rm::IncomingProfile p;
    p.active = true;
    p.base = w.base;
    p.bonus = w.bonus;
    p.leave_fraction = w.leaveFraction;
    p.cheat_deaths_left = w.cheatDeathsLeft;
    p.explosion = w.explosion;  // the killing-blow check counts a blast's cut (the guest applies it after, OnlineIncoming)
    for (std::size_t i = 0; i < w.lowHpCount && i < netprobe::ArenaIncoming::kLowHp; ++i) p.low_hp.push_back({w.lowHpBelow[i], w.lowHpValue[i]});
    return p;
}

class HostSession {
public:
    // Up to four players online (desk 4-player-online-coop, 2026-12-29): seat 0 the host's, 1 to 3 the guests'. A pair's run has
    // two. Start's (one seat a player) or a save's (Resume).
    static constexpr int kMaxSeats = online_stops::kMaxSeats;
    int Seats() const { return seats_; }

    HostSession(std::shared_ptr<const rm::Content> content, rm::Profile profile, rm::Capabilities capabilities)
        : content_(std::move(content)), profile_(std::move(profile)), capabilities_(std::move(capabilities)) {
        // A player's existing suspended run must not be settled as a side effect
        // of creating an unrelated online sandbox, even within the copy.
        profile_.active_run.reset();
    }

    // A build may only announce classes whose online creation was actually
    // verified. This deliberately changes the stage roster, not its budget.
    // Supply a nonempty allowlist before Start; omitting it leaves the full
    // core roster and is appropriate only when the caller has verified it.
    rm::Status AllowOnlyClasses(const std::vector<std::string>& classes) {
        if (run_ || classes.empty() || classes.size() > 64)
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set a nonempty class allowlist before starting");
        std::unordered_set<std::string> allowed;
        for (const auto& cls : classes) {
            if (cls.empty() || cls.size() > 80)
                return rm::Status::Error(rm::ErrorCode::InvalidArgument, "invalid enemy class");
            allowed.insert(cls);
        }
        allowedClasses_ = std::move(allowed);
        return rm::Status::Success();
    }

    // Optional surveyed map pool for the core's normal run-map generator. The
    // adapter still validates/loads the chosen map and resources each arena.
    // Without a pool, the existing single-starting-stage behavior is retained.
    rm::Status SetArenaPool(std::vector<int> stages) {
        if (run_ || !content_ || stages.empty() || stages.size() > 64)
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set a nonempty map pool before starting");
        std::unordered_set<int> unique;
        for (const int stage : stages)
            if (stage < 0 || !content_->FindMapByStage(stage) || !unique.insert(stage).second)
                return rm::Status::Error(rm::ErrorCode::InvalidArgument, "map pool contains an unknown or duplicate stage");
        arenaPool_ = std::move(stages);
        return rm::Status::Success();
    }

    // Champion fights where an offline run fights its bosses (RunControllerOptions::champions; the user's pick for online
    // runs until bosses are seen on both machines). Before Start.
    rm::Status SetChampions(bool on) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set champion fights before starting");
        champions_ = on;
        return rm::Status::Success();
    }

    // The online boss probe (M11b B8, 2026-12-06): with champion fights, each one's champion is this boss on any map
    // (RunControllerOptions::boss_champion); nullopt: each map's heavyweight. Before Start.
    rm::Status SetBossChampion(std::optional<rm::EconomyConfig::Champions::Class> boss) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set the boss champion before starting");
        bossChampion_ = std::move(boss);
        return rm::Status::Success();
    }

    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads
    // the boss's own stage on both PCs, with its phases, adds and holds as in solo"): the boss arenas the run plans at the
    // ladder's arenas (endless every boss_every), on these stages only (online_bosses::SupportedStages); a boss arena with
    // none of them left is a champion fight with SetChampions. Empty: no boss arenas online. Before Start.
    rm::Status SetBosses(std::vector<int> stages) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set the online bosses before starting");
        for (const int stage : stages) {
            const rm::MapDef* map = content_ ? content_->FindMapByStage(stage) : nullptr;
            if (!map || !map->boss) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "an online boss stage is no boss arena");
        }
        bossStages_ = std::move(stages);
        return rm::Status::Success();
    }
    bool PlaysBosses() const { return !bossStages_.empty(); }
    bool PlaysBoss(int stage) const { return std::find(bossStages_.begin(), bossStages_.end(), stage) != bossStages_.end(); }

    // START AT (test builds' ONLINE CO-OP row, the Online: Next Moves workshop's B1, 2026-12-11: "arena 1 (a normal run), 4,
    // 8 or 12. The run opens at that boss with a loadout for its place (guns at its level, Naira for one shop) and posts
    // nothing"; since 2026-12-21 its guns fully upgraded and refined, with a rocket launcher each): Start opens the run at `arena` on `stage`, the boss arena both machines loaded, which must be a boss of that
    // arena's length among the online bosses (online_start_at::Fits; SetBosses first). Its length is the host's if it reaches
    // that arena, else the shortest that does (online_start_at::Length); it plans with online_start_at::PlanProfile (every
    // shorter length's bosses beaten, its own easy one too, so the run map offers its hard ones), never saved; the run itself
    // is RunController::StartAtArena's. Arena 1 (or 0): a normal run. `nightmare` (NIGHTMARE online, 2026-12-23): the boss's
    // Nightmare (the run plans its Nightmares: SetBosses' bosses on), else the boss as it is. Before Start.
    rm::Status SetStartAt(int arena, int stage, bool nightmare = false) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set START AT before starting");
        startNightmare_ = false;
        if (arena <= 1) {
            startAt_ = 0;
            startStage_ = -1;
            return rm::Status::Success();
        }
        const rm::MapDef* map = content_ ? content_->FindMapByStage(stage) : nullptr;
        if (!online_start_at::Valid(arena) || !map || !map->boss || !PlaysBoss(stage) ||
            !online_start_at::Fits(content_->economy(), arena, stage, bossStages_))
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "START AT needs arena 4, 8 or 12 on an online boss's stage");
        startAt_ = arena;
        startStage_ = stage;
        startNightmare_ = nightmare;
        return rm::Status::Success();
    }
    int StartAt() const { return startAt_; }
    bool StartsAtNightmare() const { return startAt_ > 1 && startNightmare_; }

    // DAILY FOR TWO (2026-12-20, the Online: Next Moves workshop's o-daily and D1 "pair"): Start begins that day's co-op
    // daily (RunController::StartCoopDailyRun: the day's seed and length, seat 0 the day's character, seat 1 the partner's,
    // each with the day's perks), on the day's first map of the pool (rm::DailyFirstStage), when the two players are the
    // day's pair; anything else is refused. Empty: a normal run. Before Start; never with START AT. The first map is drawn from
    // online_maps::DailyPool (any map an online run may start on, since 2026-12-28), whatever the session's route pool and HOST
    // ARENA's list.
    rm::Status SetDaily(std::string_view date) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set the daily before starting");
        if (date.empty()) {
            daily_.clear();
            return rm::Status::Success();
        }
        if (!content_ || !rm::PlanDaily(*content_, date).has_partner())
            return rm::Status::Error(rm::ErrorCode::NotEligible, "no daily run for two for " + std::string(date));
        daily_ = std::string(date);
        return rm::Status::Success();
    }
    const std::string& Daily() const { return daily_; }

    // A boss's phases online (2026-12-11, the two Weskers): the arena's own boss would die now; with a phase left that phase
    // starts instead (RunController::BossWouldDie: its adds come from the director). Only while the arena fights its boss.
    std::optional<rm::RunController::BossPhaseStart> BossWouldDie(double now) {
        if (Boss() == nullptr || !std::isfinite(now)) return std::nullopt;
        return run_->BossWouldDie(now);
    }
    int BossPhasesLeft() const { return Boss() != nullptr ? run_->BossPhasesLeft() : 0; }

    // Elites online (M11b B6, 2026-11-30): RunControllerOptions::elites, so the host's profile (its bosses beaten, the
    // online run's) opens them as offline's does; the adapter's arena plays them on both machines. Before Start.
    rm::Status SetElites(bool on) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set elites before starting");
        elites_ = on;
        return rm::Status::Success();
    }

    // Whether this PC's game keeps a stop's drops out (the item maker's hook, solo's SetStopDropsWork): without it the run
    // offers no stop that turns drops off (the Quartermaster's Bet). Before Start or Resume.
    void SetStopDropsWork(bool works) { stopDropsWork_ = works; }

    // The enemies of the host's mods folder (2026-12-23, desk new-enemies-online; solo's RunController::SetInstalledEnemyMods):
    // the run plans them as solo's; each PC wears its look when its own folder has it. Before Start or Resume.
    void SetInstalledEnemyMods(rm::StringSet ids) { installedEnemyMods_ = std::move(ids); }
    // The host's F8 map edits (map_edits.json; solo's RunController::SetMapEdits, 2026-12-28 desk next-things-for-online
    // p-edits): its spawn points added, taken out and marked for the big enemies, so the director spawns where the host's
    // solo runs do. Only the points: online neither moves the players to a start nor sends the hidden objects to the other
    // PC, so an edit's starts and hidden objects stay the map's own here. Before Start or Resume.
    void SetMapEdits(rm::MapEdits edits) {
        for (auto& [stage, edit] : edits) {
            edit.start.reset();
            edit.start2.reset();
            edit.hidden.clear();
            edit.shown.clear();
        }
        std::erase_if(edits, [](const auto& entry) { return entry.second.empty(); });
        mapEdits_ = std::move(edits);
    }
    // Nemesis' quick test (adapter.json test_nemesis; solo's RunController::SetNemesisTest): START AT arena 4 can be his. Before
    // Start or Resume.
    void SetNemesisTest(bool on) { nemesisTest_ = on; }

    // Project Bingo online (2026-12-25, desk project-bingo-online, the user's "both": "only what both PCs run"): the parts both
    // PCs hold (rm::bingo's kCult, kSisters, kGiant; the same version on both, the adapter's lobby check), which the run plans
    // as solo's (RunController::SetProjectBingo). Before Start or Resume.
    void SetProjectBingo(rm::StringSet parts) { bingoParts_ = std::move(parts); }
    const rm::StringSet& ProjectBingo() const { return bingoParts_; }
    // The host's adapter.json "test_project_bingo", as solo's (RunController::SetProjectBingoTest): the cult in arena 2, the
    // Sisters in 3, El Gigante offered at the first length's end. The host's plan alone: the guest learns it from the extras.
    void SetProjectBingoTest(bool on) { bingoTest_ = on; }
    // ... and what of it the arena about to begin can make on the host's PC (RunController::SetBingoReady: a part not ready
    // leaves its arena an ordinary one, El Gigante's a champion fight). Before Start, and before each next arena.
    void SetBingoReady(rm::StringSet parts) {
        bingoReady_ = std::move(parts);
        if (run_) run_->SetBingoReady(bingoReady_);
    }

    // A mod enemy's call (the Shrieker's "call_two", rm::RunController::CallReinforcements) on the host's run: how many came,
    // out of the arena's count (online the heartbeat's target stays the opening count).
    int CallReinforcements(int count, double now) { return active() && std::isfinite(now) ? run_->CallReinforcements(count, now) : 0; }

    // Each player's own Naira (2026-12-21, the "Online: the same run as solo" workshop's M1 "give"): what the team earns is
    // split as it is earned, each spends their own half (RunControllerOptions::own_wallets). Before Start; a run saved with
    // one purse goes on with it.
    rm::Status SetOwnWallets(bool on) {
        if (run_) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set the wallets before starting");
        ownWallets_ = on;
        return rm::Status::Success();
    }
    // What `seat` can spend (the one purse without own wallets).
    std::int64_t SeatSupplies(int seat) const { return run_ ? rm::PurseOf(run_->state(), seat).balance : 0; }
    // How many times the partner gave this seat Naira since the session began (its shop says so once each).
    std::uint8_t Gifts(int seat) const { return seat >= 0 && seat < seats_ ? gifts_[static_cast<std::size_t>(seat)] : 0; }

    const rm::StringSet* SeatPacks(int seat) const {
        return seat >= 0 && seat < seats_ && seatContexts_[seat] ? &seatContexts_[seat]->installed_named : nullptr;
    }

    // Optional per-player eligibility and equipped perks, supplied only after
    // validating each peer's session-bound claims against the live actor.
    rm::Status SetSeatContext(int seat, rm::OnlineSeatContext context) {
        if (run_ || seat < 0 || seat >= kMaxSeats)
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "set a valid seat before starting");
        seatContexts_[static_cast<std::size_t>(seat)] = std::move(context);
        return rm::Status::Success();
    }

    // `length`: the run length the host chose (economy.json ladder; empty = the first). Online runs have no boss arenas
    // until bosses are seen on both machines (M11b B8): every arena of any length is a regular one.
    rm::Status Start(const Player& host, const Player& guest, std::uint64_t seed, int stage, double now,
                     std::string_view length = {}) {
        return StartGroup(host, std::vector<Player>{guest}, seed, stage, now, length);
    }
    // A group of three or four (desk 4-player-online-coop): one guest a seat, seat 1 first. DAILY FOR TWO with three or four: seats
    // 2 and 3 play the day's two characters again, the day's character then the partner's.
    rm::Status StartGroup(const Player& host, const std::vector<Player>& guests, std::uint64_t seed, int stage, double now,
                          std::string_view length = {}) {
        if (run_) return rm::Status::Error(rm::ErrorCode::RunInProgress, "online run already started");
        if (guests.empty() || guests.size() >= static_cast<std::size_t>(kMaxSeats))
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "an online run takes one to three guests");
        const Player& guest = guests.front();
        const int seats = 1 + static_cast<int>(guests.size());
        const bool startAt = startAt_ > 1;  // SetStartAt: its boss's stage, no map of the pool
        if (!content_ || !std::isfinite(now) || now < 0.0 || !capabilities_.Has(rm::cap::kDirector) ||
            !capabilities_.Has(rm::cap::kKillEvents) || !content_->FindMapByStage(stage) ||
            (startAt && stage != startStage_) ||
            (!startAt && arenaPool_ && std::find(arenaPool_->begin(), arenaPool_->end(), stage) == arenaPool_->end()))
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "online run requires a known stage and verified director and kill hooks");
        std::string startLength(length);
        rm::Profile profile = profile_;
        // DAILY FOR TWO: the day's pair on the day's first map, never with START AT.
        std::optional<rm::DailyPlan> day;
        if (!daily_.empty()) {
            day = rm::PlanDaily(*content_, daily_);
            // The day's first map: any map an online run may start on (online_maps::DailyPool, since 2026-12-28; the five Duo
            // stages before), as the host's ONLINE CO-OP row draws it; the route pool is where later arenas go.
            const std::vector<int> pool = online_maps::DailyPool(*content_);
            bool pair = true;  // each seat the day's character or its partner's, in turn
            for (std::size_t i = 0; i < guests.size(); ++i) {
                const bool partner = i % 2 == 0;
                pair = pair && guests[i].character == (partner ? day->partner_character_id : day->character_id) &&
                       guests[i].skin == (partner ? day->partner_skin_id : day->skin_id);
            }
            if (startAt || !day->has_partner() || host.character != day->character_id || host.skin != day->skin_id || !pair ||
                rm::DailyFirstStage(*day, pool) != stage)
                return rm::Status::Error(rm::ErrorCode::NotEligible, "the daily run for two of " + daily_ + " is " + day->character_id + "/" +
                                         day->skin_id + " with " + day->partner_character_id + "/" + day->partner_skin_id + " on stage " +
                                         std::to_string(rm::DailyFirstStage(*day, pool)));
        }
        if (startAt) {
            startLength = online_start_at::Length(content_->economy(), startAt_, length);
            if (startLength.empty()) return rm::Status::Error(rm::ErrorCode::InvalidArgument, "no run length reaches the START AT arena");
            profile = online_start_at::PlanProfile(std::move(profile), content_->economy(), startAt_);
        }
        rm::RunControllerOptions options;
        options.capabilities = capabilities_;
        options.bosses = PlaysBosses();  // SetBosses (2026-12-09): the bosses made to work online, the rest champion fights
        options.boss_stages = bossStages_;
        options.champions = champions_;
        options.boss_champion = bossChampion_;
        options.elites = elites_;  // SetElites (M11b B6): off until the adapter's arena plays them
        options.own_wallets = ownWallets_;
        options.wallet_players = seats;  // the starting Naira split between everyone (own wallets)
        // Big ones breaking in as solo's since 2026-12-23 (desk new-enemies-online): planned with the run, Hunted's hunter one of
        // them (rm::RunController::PickHunter); both PCs load the next arena's (the intermission view's extras) and the host lets
        // one in only once the guest's PC holds its class (online_new_enemies::Check). Until then false (the map's own heavyweight
        // as Hunted's hunter, which the core still falls back to).
        options.break_ins = true;
        // Named guns as solo's (2026-12-11, the Online: Next Moves workshop): after a boss half the time, a champion about a
        // third; each seat's own offer, never a gun it holds; only those whose traits work online (rm::NamedWorksOnline).
        options.named_guns = true;
        options.online = true;       // its rewards reach the players as items and Naira only
        options.online_limits = Limits();  // its stops' fights keep to the allowlist and the map pool (2026-12-20)
        // Intentionally do not accept a store or an event sink from the caller.
        auto candidate = std::make_unique<rm::RunController>(content_, std::move(profile), options);
        candidate->SetStopDropsWork(stopDropsWork_);
        candidate->SetInstalledEnemyMods(installedEnemyMods_);
        candidate->SetMapEdits(mapEdits_);
        candidate->SetNemesisTest(nemesisTest_);
        candidate->SetProjectBingo(bingoParts_);
        candidate->SetProjectBingoTest(bingoTest_);
        candidate->SetBingoReady(bingoReady_);
        for (int seat = 0; seat < seats; ++seat) {
            const auto& context = seatContexts_[static_cast<std::size_t>(seat)];
            if (context) {
                const auto status = candidate->SetOnlineSeatContext(seat, *context);
                if (!status.ok()) return status;
            }
        }
        // START AT: the run's first layer is any map of the pool (never played); the run opens on its boss's layer.
        const int first = startAt && arenaPool_ && !arenaPool_->empty() ? arenaPool_->front() : stage;
        candidate->SetArenaPool(arenaPool_ ? *arenaPool_ : std::vector<int>{stage}, first);
        candidate->SetMapStage(stage);
        rm::Status status = day ? candidate->StartCoopDailyRun(daily_) : candidate->StartRun(host.character, seed, host.skin, startLength);
        if (!status.ok()) return status;
        if (!day) status = candidate->AddSeat(guest.character, guest.skin);
        if (!status.ok()) return status;
        for (std::size_t i = 1; i < guests.size(); ++i) {
            status = day ? candidate->AddDailySeat(daily_) : candidate->AddSeat(guests[i].character, guests[i].skin);
            if (!status.ok()) return status;
        }
        if (startAt) {
            status = candidate->StartAtArena(startAt_, stage, startNightmare_);
            if (!status.ok()) return status;
        }
        status = candidate->BeginArena(now);
        if (!status.ok()) return status;
        if (!candidate->DirectorActive())
            return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "online arena director was not created");
        if (allowedClasses_) {
            const auto& map = candidate->director()->map();
            if (map.boss && !PlaysBoss(stage))
                return rm::Status::Error(rm::ErrorCode::NotEligible, "boss arenas require separate online verification");
            bool eligible = false;
            for (const auto& enemy : map.roster) {
                // START AT's boss arena: its boss alone, allowed as BeginNextArena allows it.
                if (!(startAt ? Allowed(enemy.unit_class) : allowedClasses_->count(enemy.unit_class) != 0))
                    candidate->DirectorClassUnavailable(enemy.unit_class);
                else if (enemy.weight > 0.0) eligible = true;
            }
            if (!eligible && !map.boss)
                return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "stage has no allowed enemy class");
        }
        LeaveOutBossAdds(*candidate);
        run_ = std::move(candidate);
        SetSeats(seats);
        initialStage_ = stage;
        arenaStartedAt_ = now;
        TakeLook();
        return rm::Status::Success();
    }

    // M11b B9 (2026-11-30, the user: "maybe a way to continue playing the same run together after someone dropped instead of
    // playing alone"): the run between arenas (its route chosen) as the point both players go on from later: the
    // controller's own resume point (its run: rm::SerializeRunResume, both seats) with the session's part (the team box),
    // as JSON. Empty when the run is not between arenas.
    std::optional<std::string> SaveResume() {
        if (!run_ || run_->phase() != rm::Phase::RouteSelection || !run_->state().route_chosen) return std::nullopt;
        return WriteResume({});
    }

    // The run the moment its arena was won (the Online: what broke workshop, 2026-12-20: "the run is saved the moment an arena
    // is cleared"; until then only the next map's load saved it, and a drop on the results lost the arena): the same save with
    // the arena's result and both seats' reward offers as CompleteArena drew them, before either player took one. Resume then
    // comes back to that reward on the won arena's map, with nothing left to fight. Empty once a seat has gone on from the
    // results (its reward is in its bag by then), and for the run's last arena (nothing comes after it). `budget`: the
    // arena's enemies as the host announced them, which the resumed arena opens with again.
    std::optional<std::string> SaveCleared(std::uint32_t budget) {
        if (!run_ || run_->phase() != rm::Phase::ArenaResults || finishedArena_ <= 0 || budget == 0 ||
            run_->state().arena_index >= run_->state().arena_count || AnyResultsReady()) return std::nullopt;
        return WriteResume({{"cleared", finishedArena_}, {"budget", budget}});
    }

private:
    // Each seat's items queued before an arena begins (GrantsQueued), then those its start queued taken (TakeGifts): the soldier's
    // gift (card E, 2026-12-22), a boss arena's items from a choice remembered, and a stop's supply drop (Josh on the Radio's spray
    // and two grenades, online since 2026-12-28: each player's, as solo's at the next arena's start), queued by the core's
    // BeginArena for each seat (the only items it queues online), handed out by the adapter (TakeArenaGifts); the heartbeat's stop
    // block says which came, and each PC shows its own text.
    static std::array<std::size_t, kMaxSeats> GrantsQueued(rm::RunController& run) {
        std::array<std::size_t, kMaxSeats> queued{};
        for (int seat = 0; seat < std::min(run.SeatCount(), kMaxSeats); ++seat) {
            rm::SeatScope scope(run, seat);
            if (scope.ok()) queued[static_cast<std::size_t>(seat)] = run.state().item_grants.size();
        }
        return queued;
    }
    void TakeGifts(rm::RunController& run, const std::array<std::size_t, kMaxSeats>& before) {
        giftArena_ = dropArena_ = false;
        for (int seat = 0; seat < std::min(run.SeatCount(), kMaxSeats); ++seat) {
            auto& gifts = arenaGifts_[static_cast<std::size_t>(seat)];
            gifts.clear();
            rm::SeatScope scope(run, seat);
            if (!scope.ok()) continue;
            for (auto& grant : run.TakeItemGrantsFrom(before[static_cast<std::size_t>(seat)])) {
                if (grant.source != "stop_gift" && grant.source != "stop_drop") continue;
                (grant.source == "stop_gift" ? giftArena_ : dropArena_) = true;
                gifts.push_back(std::move(grant));
            }
        }
        (void)run.ConsumeStopRequests();
    }

    std::optional<std::string> WriteResume(const nlohmann::json& more) {
        nlohmann::json own = {{"box", nlohmann::json::array()}, {"kept", nlohmann::json::array()}};
        for (const auto& b : box_) own["box"].push_back({{"item", b.item}, {"count", b.count}});
        for (const auto& kept : kept_) {
            nlohmann::json list = nlohmann::json::array();
            for (const auto& k : kept)
                list.push_back({{"item", k.item}, {"count", k.count}, {"levels0", k.levels0}, {"levels1", k.levels1}, {"steps", k.steps}});
            own["kept"].push_back(std::move(list));
        }
        if (!run_->SaveResumePoint(own.dump()).ok() || !run_->profile().active_run) return std::nullopt;
        const auto& cp = *run_->profile().active_run;
        nlohmann::json saved = {{"run_id", cp.run_id}, {"character", cp.character_id}, {"seed", cp.seed},
                                {"arenas_cleared", cp.arenas_cleared}, {"kills", cp.kills},
                                {"credits_pending", cp.credits_pending}, {"run", cp.resume}, {"session", cp.resume_adapter}};
        if (more.is_object()) saved.update(more);
        return saved.dump();
    }

public:

    // The run again from SaveResume's JSON, at the arena it was saved before (its planned map), with Start's checks: the
    // seats' contexts, the class allowlist, the map pool and champion fights set first. The team box and each player's own
    // storage come back too.
    // `loaded` (when not -1): the map the players are on, which must be the planned one.
    rm::Status Resume(std::string_view saved, double now, int loaded = -1) {
        if (run_) return rm::Status::Error(rm::ErrorCode::RunInProgress, "online run already started");
        if (!content_ || !std::isfinite(now) || now < 0.0 || !capabilities_.Has(rm::cap::kDirector) || !capabilities_.Has(rm::cap::kKillEvents))
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "online run requires verified director and kill hooks");
        const nlohmann::json j = nlohmann::json::parse(saved, nullptr, false);
        if (!j.is_object() || !j.contains("run") || !j["run"].is_string() || !j.contains("character") || !j["character"].is_string() ||
            !j.contains("run_id") || !j["run_id"].is_string())
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "the online run's save point cannot be read");
        rm::ActiveRunCheckpoint cp;
        cp.run_id = j["run_id"].get<std::string>();
        cp.character_id = j["character"].get<std::string>();
        cp.seed = j.value("seed", std::uint64_t{0});
        cp.arenas_cleared = j.value("arenas_cleared", 0);
        cp.kills = j.value("kills", std::int64_t{0});
        cp.credits_pending = j.value("credits_pending", std::int64_t{0});
        cp.resume = j["run"].get<std::string>();
        cp.resume_adapter = j.value("session", std::string());
        // A drop mid-fight (card E, 2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): the arena `redo` is played
        // again from each player's own state of its fight (the host's part was kept as it went, online_fight_keep.h), as solo's
        // fight left (RunController::ResumeRun): marked redone (no Untouched), and what its start gave (the soldier's gift) is in
        // the bags already. Never for a won arena's save.
        const int redo = !j.contains("cleared") && j.contains("redo") && j["redo"].is_number_integer() ? j["redo"].get<int>() : 0;
        if (redo > 0) {
            cp.fight_arena = redo;
            cp.fight_adapter = cp.resume_adapter;
        }
        rm::Profile profile = profile_;
        profile.active_run = std::move(cp);
        rm::RunControllerOptions options;
        options.capabilities = capabilities_;
        options.bosses = PlaysBosses();  // as Start
        options.boss_stages = bossStages_;
        options.champions = champions_;
        options.boss_champion = bossChampion_;
        options.elites = elites_;  // as Start
        options.own_wallets = ownWallets_;  // (a run saved with one purse keeps it)
        options.break_ins = true;  // as Start (2026-12-23)
        options.named_guns = true;  // as Start
        options.online = true;  // as Start: its stops are the online pool's, so the same stop comes back (2026-12-09)
        options.online_limits = Limits();
        auto candidate = std::make_unique<rm::RunController>(content_, std::move(profile), options);
        candidate->SetStopDropsWork(stopDropsWork_);
        candidate->SetInstalledEnemyMods(installedEnemyMods_);
        candidate->SetMapEdits(mapEdits_);
        candidate->SetNemesisTest(nemesisTest_);
        candidate->SetProjectBingo(bingoParts_);
        candidate->SetProjectBingoTest(bingoTest_);
        candidate->SetBingoReady(bingoReady_);
        for (int seat = 0; seat < kMaxSeats; ++seat) {
            const auto& context = seatContexts_[static_cast<std::size_t>(seat)];
            if (context) {
                const auto status = candidate->SetOnlineSeatContext(seat, *context);
                if (!status.ok()) return status;
            }
        }
        // The pool before the run comes back (2026-12-28): a fan map of its route the partner's PC lacks is another map then
        // (RunController::ReplaceGoneMaps; the session's pool lists the fan maps both PCs have).
        if (arenaPool_) candidate->SetArenaPool(*arenaPool_, -1);
        const auto own = candidate->ResumeRun();
        if (!own.ok()) return own.status();
        if (candidate->SeatCount() < 2 || candidate->SeatCount() > kMaxSeats)
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "the saved run is not a run of two to four players");
        const int stage = candidate->PlannedMapKey();
        if (loaded >= 0 && stage != loaded)
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "the saved run goes on at another arena than the loaded one");
        if (stage < 0 || !content_->FindMapByStage(stage) ||
            (arenaPool_ && std::find(arenaPool_->begin(), arenaPool_->end(), stage) == arenaPool_->end() && !PlaysBoss(stage)))
            return rm::Status::Error(rm::ErrorCode::NotEligible, "the saved run's next arena is not in the online map pool");
        candidate->SetArenaPool(arenaPool_ ? *arenaPool_ : std::vector<int>{stage}, stage);
        candidate->SetMapStage(stage);
        // A save made as its arena was won (SaveCleared): back at that arena's results, no fight and no director.
        const int cleared = j.contains("cleared") && j["cleared"].is_number_integer() ? j["cleared"].get<int>() : 0;
        const auto grantsBefore = GrantsQueued(*candidate);
        const auto budget = j.contains("budget") && j["budget"].is_number_unsigned() ? j["budget"].get<std::uint32_t>() : 0u;
        if (cleared > 0) {
            const auto& results = candidate->state().results;
            const bool won = std::any_of(results.begin(), results.end(), [&](const auto& r) { return r.arena == cleared && r.stop_id.empty(); });
            if (candidate->phase() != rm::Phase::ArenaResults || candidate->state().arena_index != cleared || !won || budget == 0)
                return rm::Status::Error(rm::ErrorCode::InvalidArgument, "the saved run's won arena cannot be read");
        } else if (const rm::Status status = candidate->BeginArena(now); !status.ok()) {
            return status;
        } else if (!candidate->DirectorActive()) {
            return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "online arena director was not created");
        }
        if (cleared == 0 && allowedClasses_) {
            // A champion fight's director holds its champion alone: its map's own classes (the adds) are marked too.
            for (const auto* roster : {&candidate->director()->map().roster, &content_->FindMapByStage(stage)->roster})
                for (const auto& enemy : *roster)
                    if (!Allowed(enemy.unit_class)) candidate->DirectorClassUnavailable(enemy.unit_class);
        }
        if (cleared == 0) LeaveOutBossAdds(*candidate);
        if (cleared == 0) TakeGifts(*candidate, grantsBefore);  // a saved run going on at its boss arena: the gift as a new one's
        std::vector<BoxItem> box;
        const nlohmann::json session = nlohmann::json::parse(own.value(), nullptr, false);
        if (session.is_object() && session.contains("box") && session["box"].is_array()) {
            for (const auto& b : session["box"]) {
                const auto item = b.value("item", std::int64_t{0});
                const auto count = b.value("count", 0);
                if (ShopConsumable(item) && count > 0 && count <= online_inventory::kMaxCount && box.size() < kBigBoxSlots)
                    box.push_back({0, item, count});
            }
        }
        run_ = std::move(candidate);
        SetSeats(run_->SeatCount());
        box_.clear();
        for (auto& kept : kept_) kept.clear();
        for (auto& b : box) {
            b.id = NextBoxId();
            box_.push_back(b);
        }
        if (session.is_object() && session.contains("kept") && session["kept"].is_array()) {
            for (std::size_t seat = 0; seat < kept_.size() && seat < session["kept"].size(); ++seat) {
                if (!session["kept"][seat].is_array()) continue;
                for (const auto& k : session["kept"][seat]) {
                    if (!k.is_object()) continue;
                    (void)KeepIn(kept_[seat], {0, k.value("item", std::int64_t{0}), k.value("count", 0), k.value("levels0", 0u),
                                               k.value("levels1", 0u), k.value("steps", 0)});
                }
            }
        }
        initialStage_ = stage;
        arenaStartedAt_ = now;
        if (cleared > 0) {
            finishedArena_ = cleared;
            lastCompletedAt_ = now;
            resumedCleared_ = true;
            clearedBudget_ = budget;
        }
        TakeLook();
        return rm::Status::Success();
    }
    // Resume with a fight's own state (`redo`): the arena it opened on is one played again, its start's items not given again.
    bool ResumedRedone() const { return run_ && !run_->state().arenas.empty() && run_->state().arenas.back().redone; }
    // Resume from SaveCleared: the arena this session opened on is won already. Until FinishArena gives its result.
    bool ResumedCleared() const { return run_ && resumedCleared_ && !resultTaken_; }
    // The enemies the host announces for it (the won arena's own, as it was announced).
    std::uint32_t OpeningBudget() const { return ResumedCleared() ? clearedBudget_ : static_cast<std::uint32_t>(std::max(0, remaining())); }

    // Once the inventory barrier is fully acknowledged, exclude the elapsed
    // preparation time from this arena's time/rating. Never apply it twice.
    bool CompensateStartup(double now) {
        if (ResumedCleared() && !startupCompensated_ && std::isfinite(now)) return startupCompensated_ = true;  // no clock runs
        if (!active() || startupCompensated_ || !std::isfinite(now) || now < arenaStartedAt_ ||
            now - arenaStartedAt_ > 3600.0) return false;
        run_->PauseArenaClock(now - arenaStartedAt_);
        startupCompensated_ = true;
        return true;
    }

    bool active() const { return run_ && run_->phase() == rm::Phase::ArenaActive; }
    int remaining() const { return run_ ? run_->RemainingEnemies() : 0; }
    // How many of them may stand at once (the arena director's cap, co-op's alive_mult in it): for the log.
    int alive_cap() const { return run_ && run_->director() ? run_->director()->alive_cap() : 0; }
    rm::Phase phase() const { return run_ ? run_->phase() : rm::Phase::Idle; }
    const rm::RunController* controller() const { return run_.get(); }
    // The character and skin a seat plays (M11b B9: a resumed run's two players must be its own). Empty without a run.
    std::optional<Player> SeatPlayer(int seat) {
        if (!run_ || seat < 0 || seat >= run_->SeatCount()) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return Player{run_->state().character_id, run_->state().skin_id};
    }

    // The build a seat's run plays (its character, outfit and perks), in a fight or between two. Empty without a run.
    std::optional<rm::SkinBuild> SeatBuild(int seat) {
        if (!run_ || seat < 0 || seat >= run_->SeatCount()) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return run_->state().character.build;
    }

    // A sale in the shop's ORGANIZE (M11b B5, 2026-11-29): `count` of `item` (the content's game item) from the seat's grid,
    // at the seat's run value (half the shop's price; a gun at the rarity the seat holds it at), credited to the shared Naira;
    // a sold gun leaves the seat's run. Empty when the seat is not shopping or the item sells for nothing.
    std::optional<std::int64_t> Sell(int seat, std::int64_t item, std::int64_t count) {
        if (!run_ || item <= 0 || count < 0) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return std::nullopt;
        const std::int64_t value = run_->SaleValue(item, count);
        if (value <= 0) return std::nullopt;
        if (!run_->AdjustSupplies(value, "online_sold").ok()) return std::nullopt;
        if (IsGunItem(item)) (void)run_->DropWeapon(item, "online_sold");  // once it is paid
        return value;
    }

    std::optional<rm::ItemGrant> PreviewShopItem(int seat, std::size_t choice) {
        if (!run_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop() ||
            choice >= run_->ShopOffers().size()) return std::nullopt;
        const auto& offer = run_->ShopOffers()[choice];
        if (offer.purchased || offer.restricted) return std::nullopt;
        if (offer.kind == rm::ShopOfferKind::Weapon) {
            // M11b B5 (2026-11-29): a gun is one of its item (the core's PlaceWeaponItem grant); its owner makes it with a
            // full magazine.
            const auto* base = content_->FindWeapon(offer.weapon.base_id);
            if (!base || base->game_item < 0x0100 || base->game_item > 0x01FF || ShopConsumable(base->game_item)) return std::nullopt;
            return rm::ItemGrant{base->game_item, 1, "shop"};
        }
        if (offer.kind != rm::ShopOfferKind::Item) return std::nullopt;
        const auto* item = content_->loadouts().FindEquipment(offer.item_id);
        if (!item) return std::nullopt;
        rm::OfferContext context;
        context.content = content_.get();
        context.build = &run_->state().character.build;
        const auto* actual = rm::ItemAs(context, item);
        if (!actual || !ShopConsumable(actual->game_item))
            return std::nullopt;
        return rm::ItemGrant{actual->game_item, std::max(1, item->bundle), "shop"};
    }

    // Reconcile the owner's already-equipped native gun with the actual core
    // run, just as the offline adapter does. The caller validates the local
    // inventory or session-bound peer snapshot first; no game writes occur here.
    // Lock this to the first arena before any director tick and accept only an
    // exact retry, because SwapStartingWeapon can settle starting-gun perks.
    rm::Status SetObservedStartingWeapon(int seat, std::string_view id) {
        // The run's first arena: a START AT run's is its boss's (2026-12-21: at arena 4 both seats were refused, "starting
        // weapon cannot be changed now", and played the costumes' Mercenaries guns instead of the outfits').
        if (!active() || !run_ || run_->state().arena_index != std::max(1, startAt_) || directorTicked_ ||
            !pending_.empty() || !live_.empty() || seat < 0 || seat >= seats_ || id.empty())
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "starting weapon cannot be changed now");
        auto& observed = observedWeapons_[static_cast<std::size_t>(seat)];
        if (!observed.empty()) {
            if (observed == id) return rm::Status::Success();
            return rm::Status::Error(rm::ErrorCode::AlreadyChosen, "starting weapon already observed");
        }
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return rm::Status::Error(rm::ErrorCode::InvalidIndex, "no such player seat");
        // An outfit that starts with its own guns only keeps the one in hand beside a supply perk's of its kind (as offline,
        // where the costume's gun is the one replaced).
        const auto& build = run_->state().character.build;
        const auto status = run_->SwapStartingWeapon(id, build.only_build_weapons && build.starting_weapon == id);
        if (!status.ok()) return status;
        observed = id;
        // A START AT run's guns are fully upgraded and refined (RunController::StartAtArena): the one just taken up too.
        if (startAt_ > 1) (void)run_->ReadyStartAtGuns();
        return status;
    }

    std::optional<rm::Loadout> LoadoutForSeat(int seat) {
        if (!run_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return run_->state().loadout;
    }

    std::optional<rm::RunSnapshot> SnapshotForSeat(int seat, double now) {
        if (!run_ || !std::isfinite(now)) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return run_->Snapshot(now);
    }

    // M11b B6 (2026-11-29): `f` runs on the session's run with `seat` active, as solo's specials run on the local run: the
    // seat's specials, cooldowns, charm stacks, transformation and invulnerability are the session's (its hits and heals
    // already are). False, and `f` not run, when the run or the seat is unavailable.
    template <class F>
    bool WithSeatRun(int seat, F&& f) {
        if (!active() || seat < 0 || seat >= seats_) return false;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return false;
        f(*run_);
        return true;
    }

    // M11b B7: a class this arena's director must not ask for again (its archive is not in memory here).
    void ClassUnavailable(const std::string& cls) {
        if (run_ && run_->DirectorActive()) run_->DirectorClassUnavailable(cls);
    }

    // The seat's first gun refined to Epic and waiting for its element (M11b B5), if any.
    std::optional<rm::ElementChoice> PendingElementChoice(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        auto pending = run_->PendingElementChoices();
        if (pending.empty()) return std::nullopt;
        return std::move(pending.front());
    }

    // The seat's guns that are back at every arena (rm::WeaponBaseDef::restocks), as game items (online_restock.h).
    std::vector<std::int64_t> RestockWeaponItems(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return {};
        rm::SeatScope scope(*run_, seat);
        return scope.ok() ? run_->RestockWeaponItems() : std::vector<std::int64_t>{};
    }

    // The seat's share of a price its sales pay (The Merchant's, else the half), for its ORGANIZE's prices (2026-12-20).
    double SeatSaleShare(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return 0.5;
        rm::SeatScope scope(*run_, seat);
        return scope.ok() ? run_->SaleShare() : 0.5;
    }

    // The seat's chain window in seconds: solo's 3.5, or Lazy Killer's 6 (online since 2026-12-28), for its kills' chain on the
    // host (OnlineStageCombat's PersonalCombatStats) and so the heartbeat's chainLeftMs both PCs' HUD reads.
    double SeatChainSeconds(int seat) const {
        if (!run_ || seat < 0 || seat >= std::min(seats_, run_->SeatCount())) return 0.0;
        return run_->ChainSeconds(seat);
    }

    // The seat's gun of that instance, as the run holds it (its element after a choice).
    std::optional<rm::WeaponInstance> SeatWeapon(int seat, std::string_view instance) {
        if (!run_ || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        for (const auto& w : run_->state().weapons)
            if (w.instance_id == instance) return w;
        return std::nullopt;
    }

    // The director's chests by their place on the content's map, the one both PCs stand them at (online_arena_chests.inc): the
    // director's own list can lack a spot (the Signal Flare's ring or crate, RunController::BeginArena), which would shift the rest.
    std::uint64_t ChestSites() const {
        if (!run_ || !run_->director()) return 0;
        const auto& director = *run_->director();
        const rm::MapDef* shared = content_ ? content_->FindMapByStage(director.map().stage) : nullptr;
        const auto& points = shared ? shared->chests : director.map().chests;
        std::uint64_t sites = 0;
        for (const auto& selected : director.chests()) {
            const auto it = std::find(points.begin(), points.end(), selected);
            const auto index = static_cast<std::size_t>(it - points.begin());
            if (it != points.end() && index < online_chest::kMaxSites) sites |= UINT64_C(1) << index;
        }
        return sites;
    }

    struct ChestLoot {
        online_chest::Outcome outcome = online_chest::Outcome::Refused;
        std::uint16_t item = 0;
        std::uint32_t count = 0;
        std::int64_t supplies = 0;  // credited to the opener's purse before any overflow sale
        // Solo's chests online (2026-12-28, the "Online: the next batch" workshop): a gun as solo rolls it (item, count one and
        // its tier plus one), the refine of the gun in the opener's hands (its item and the tier it reached plus one), and
        // whether a charm made it hold a gun (the Fidelity Card's every third chest of its carrier's own).
        std::uint8_t gunTier = 0;
        std::uint16_t refinedItem = 0;
        std::uint8_t refinedTier = 0;
        bool charm = false;
    };
    std::uint64_t OpenedChests() const { return openedChests_; }
    bool ChestDeliveryPending(int seat) const { return pendingChests_.at(seat).count != 0; }

    // `held`: the gun in the opener's hands (its game item, as that player's own PC says; 0: none): a chest's refine goes to it,
    // as solo's goes to the gun in hand, else to the best gun that can go up (rm::RunController::RefineTarget).
    ChestLoot OpenChestSite(int seat, unsigned site, double now, std::uint16_t held = 0) {
        using online_chest::Outcome;
        if (!active() || (seat < 0 || seat >= seats_) || site >= online_chest::kMaxSites || !std::isfinite(now)) return {};
        const auto bit = UINT64_C(1) << site;
        if (!(ChestSites() & bit)) return {};
        if (openedChests_ & bit) return {Outcome::AlreadyOpened};
        if (run_->SeatDown(seat) || ChestDeliveryPending(seat)) return {};
        rm::SeatScope owner(*run_, seat);
        // Capture only this OpenChest call. Startup, combat perk and intermission grants
        // remain in their own queues. A gun of the run's (OpenChest's own roll, the Fidelity Card's) is the opener's: its
        // record goes to their grid as the chest's item does (one gun, its magazine full).
        struct Capture final : rm::InventoryPort {
            ChestLoot loot;
            int Give(std::int64_t item, int count, std::string_view source) override {
                if (source != "chest" || loot.count || !ShopConsumable(item) ||
                    count <= 0 || count > online_inventory::kMaxCount) return 0;
                loot.item = static_cast<std::uint16_t>(item);
                loot.count = static_cast<std::uint32_t>(count);
                return count;
            }
            int GiveWeapon(const rm::WeaponInstance&, std::int64_t item, std::string_view source) override {
                if (source != "chest" || loot.count || !IsGunItem(item) || item > UINT16_MAX) return 0;
                loot.item = static_cast<std::uint16_t>(item);
                loot.count = 1;
                return 1;
            }
        } capture;
        struct ResetPort {
            rm::RunController& run;
            ~ResetPort() { run.SetInventory(nullptr); }
        } reset{*run_};
        std::optional<std::string> inHand;
        if (const auto gun = held && IsGunItem(held) ? RunGun(held) : std::nullopt) inHand = gun->base_id;
        run_->SetInventory(&capture);
        const auto before = SeatSupplies(seat);
        const auto result = run_->OpenChest(now, inHand);
        if (!result.ok()) return {};
        if (result->locked) return {Outcome::Locked};
        openedChests_ |= bit;
        capture.loot.outcome = Outcome::Opened;
        // The core applies the opener's build and gives that seat any indivisible remainder.
        // Send the amount the opener actually received so both PCs display the same number.
        capture.loot.supplies = SeatSupplies(seat) - before;
        const auto tier = [](const std::string& rarity) {
            const auto r = rm::ParseRarity(rarity);
            return static_cast<std::uint8_t>(r ? rm::RarityIndex(*r) + 1 : 0);
        };
        const bool gun = capture.loot.count && IsGunItem(capture.loot.item);
        if (gun) capture.loot.gunTier = std::max<std::uint8_t>(1, tier(result->weapon_rarity));
        capture.loot.charm = gun && !result->charm.empty();  // a charm's count that found no gun to give says nothing
        if (!result->refined_instance_id.empty()) {
            for (const auto& w : run_->state().weapons) {
                const auto* base = w.instance_id == result->refined_instance_id ? content_->FindWeapon(w.base_id) : nullptr;
                if (!base || !IsGunItem(base->game_item) || base->game_item > UINT16_MAX) continue;
                capture.loot.refinedItem = static_cast<std::uint16_t>(base->game_item);
                capture.loot.refinedTier = std::max<std::uint8_t>(1, tier(result->refined_rarity));
            }
        }
        if (capture.loot.count) {
            // What it pays when it cannot be placed: a bundle's half catalog price; a gun what selling it pays.
            const auto* item = gun ? nullptr : content_->loadouts().FindEquipment(result->item_id);
            const std::int64_t sale = gun ? run_->SaleValue(capture.loot.item, 1) : item ? item->price / 2 : 0;
            pendingChests_[seat] = {site, capture.loot.count, sale, result->number, capture.loot.item};
        }
        return capture.loot;
    }

    // What a chest's item had no room for goes to its opener's own storage (`stored`), or is sold when that is full: the actual
    // sale proceeds, so both owners see the amount credited. A gun so sold leaves the opener's run.
    std::optional<std::int64_t> SettleChestItem(int seat, unsigned site, std::uint32_t delivered, bool* stored = nullptr) {
        if (stored) *stored = false;
        if (!run_ || (seat < 0 || seat >= seats_)) return std::nullopt;
        auto& pending = pendingChests_[seat];
        if (!pending.count || pending.site != site || delivered > pending.count) return std::nullopt;
        rm::SeatScope owner(*run_, seat);
        const auto remaining = pending.count - delivered;
        const bool gun = IsGunItem(pending.item);
        // A gun into the storage as solo's stash takes one that did not fit: never made yet, its magazine full.
        if (remaining && KeepIn(kept_[static_cast<std::size_t>(seat)], {0, pending.item, gun ? kFullGun : static_cast<int>(remaining)})) {
            if (stored) *stored = true;
            pending = {};
            return 0;
        }
        // A chest that cannot place its bundle pays half the bundle's catalog price.
        // Prorate that same fallback for a partially placed stack without overflowing.
        const auto credit = (pending.sale / pending.count) * remaining +
                            (pending.sale % pending.count) * remaining / pending.count;
        if (credit && !run_->CreditChestOverflow(pending.number, credit)) return std::nullopt;
        if (gun && remaining) (void)run_->DropWeapon(pending.item, "online_chest_overflow");
        pending = {};
        return credit;
    }

    // A curse's cost for this seat's shots, charged now and off its player's health a moment later, on their own PC.
    void ExpectToll(int seat, double share, double now) {
        if (active() && seat >= 0 && seat < seats_) tolls_[static_cast<std::size_t>(seat)].Add(share, now);
    }

    // RE5 synchronizes both actors' health on the host. Record net losses on the bound
    // actors, including a guest hit that only ran the game's local damage hook on the guest. `shared`: `max` already has this
    // seat's max health share on it (OnlineMaxShareApplied).
    void ObserveHealth(int seat, int hp, int max, double now, bool shared = false) {
        if (!active() || seat < 0 || seat >= seats_ || max <= 0 || max > INT16_MAX || hp < 0 || hp > max || !std::isfinite(now)) return;
        auto& prior = health_[static_cast<std::size_t>(seat)];
        // A max health share (a stop's Uroboros Strain, 2026-12-20) set on the player's own PC: health falling to that share
        // of the same max is the share's clamp, never a hit: that PC's change is heard before this one makes its own. With the
        // share on `max` here there is no clamp left to expect, and the same numbers are a hit.
        const double share = shared ? 1.0 : MaxHealthShare(seat);
        const int cap = static_cast<int>(std::lround(max * share));
        const bool shareClamp = share < 1.0 && prior.second == max && prior.first > cap && hp == cap;
        // What Frailty just took for this seat's own shots (curse_toll.h) is no hit either.
        auto& toll = tolls_[static_cast<std::size_t>(seat)];
        // Field Medkit's larger maximum may not be seen here: its player pays the share of it.
        const int full = static_cast<int>(std::lround(max * std::max(1.0, share)));
        const bool tolled = prior.second == max && hp < prior.first && !shareClamp && toll.Explains(prior.first - hp, full, now);
        if (prior.second == max && hp < prior.first && !shareClamp) {
            rm::SeatScope scope(*run_, seat);
            if (scope.ok() && tolled) run_->NoteHealthLoss();
            else if (scope.ok()) run_->OnPlayerDamaged({now, static_cast<double>(prior.first - hp),
                static_cast<double>(prior.first), static_cast<double>(hp), static_cast<double>(max)});
        }
        prior = {hp, max};
        // Hurt as its player has it: below the share's clamp of a maximum without it (a share under 1 is put on later, as the
        // fight's HUD runs: 875 of the game's 1,000 is full then), below the maximum otherwise (a raise not seen yet comes
        // filled on its player's PC, OnlineMaxHealth). Since when, for the waiting heals (SettleKillHeals).
        const auto at = static_cast<std::size_t>(seat);
        const int top = shared ? max : static_cast<int>(std::lround(max * std::min(1.0, share)));
        if (hp <= 0 || hp >= top) hurtSince_[at] = -1.0;
        else if (hurtSince_[at] < 0.0) hurtSince_[at] = now;
        seenAt_[at] = now;
        SettleKillHeals(seat);
    }

    // For the heartbeat to `recipient` (the wire's two: the host's, the recipient's).
    std::array<std::uint32_t, 2> EarnedHealHp(int recipient = 1) const {
        return {earnedHealHp_[0], recipient > 0 && recipient < seats_ ? earnedHealHp_[static_cast<std::size_t>(recipient)] : 0u};
    }

    // A champion fight (the user's pick for online runs until bosses are seen there): its champion while the arena runs,
    // nullptr otherwise; its health as the host reads it (its share calls its adds: RunController::ChampionHealth). The
    // adds called now.
    const rm::EconomyConfig::Champions::Class* Champion() const { return active() ? run_->Champion() : nullptr; }
    int ChampionHp() const { return Champion() != nullptr && run_->director() ? run_->director()->BossHp() : 0; }
    int ObserveChampion(int hp, int max, double now) {
        if (Champion() == nullptr || max <= 0 || hp < 0 || !std::isfinite(now)) return 0;
        championHealth_ = {std::min(hp, max), max};
        return run_->ChampionHealth(static_cast<double>(championHealth_.first) / max, now);
    }
    // The Executioner's Promise (2026-12-22, card E): his men still standing or to come (RunController::ChampionGuardsLeft);
    // -1 when no champion fight with men runs. Above 0 his hits are refused on both PCs; at 0 the host drops him to one hit.
    int ChampionGuardsLeft() const { return active() ? run_->ChampionGuardsLeft() : -1; }
    // "Go for him alone" past the game's health: the share his hits take on the host's PC (RunController::ChampionDamageScale).
    double ChampionDamageScale() const { return active() ? run_->ChampionDamageScale() : 1.0; }
    // The Quartermaster's Bet online (2026-12-22, card E): the team's rounds kept, both PCs' bags (online_bet::TeamRounds), as
    // the adapter counted them; the clear pays the last count (RunController::NoteRoundsKept).
    void NoteRoundsKept(int rounds) {
        if (active()) run_->NoteRoundsKept(rounds);
    }

    // Real bosses online (SetBosses): the arena's own boss while it runs and is no champion fight (BossFellBack), nullptr
    // otherwise; its health as the host reads it, for both players' boss bar (CombatHud).
    const rm::MapBoss* Boss() const {
        if (!active() || run_->Champion() != nullptr || !run_->director() || !run_->director()->map().boss) return nullptr;
        return &*run_->director()->map().boss;
    }
    bool BossFellBack() const { return run_ && run_->BossFellBack(); }
    // NIGHTMARE online (2026-12-23, desk nightmare-online): the arena's Nightmare while its boss's own fight runs
    // (RunController::Nightmare), its others held through the boss's scenes, its escort called as the boss's health falls, and
    // its second boss's state, as a solo run's (nightmare_drive.inc drives them on the host's arena).
    const rm::RunController::NightmareView* Nightmare() const { return Boss() != nullptr ? run_->Nightmare() : nullptr; }
    void HoldNightmareAdds(bool held) {
        if (run_) run_->HoldNightmareAdds(held);
    }
    bool NightmareCrewSoon(double now) { return Nightmare() != nullptr && run_->NightmareCrewSoon(now); }
    double NightmareCrewDueIn(double now) const { return Nightmare() != nullptr ? run_->NightmareCrewDueIn(now) : -1.0; }
    int NightmareHealth(double share, double now) { return Nightmare() != nullptr ? run_->NightmareHealth(share, now) : 0; }
    rm::Director::SecondBoss NightmareSecond() const { return active() ? run_->NightmareSecond() : rm::Director::SecondBoss::None; }
    // His Nightmare's second El Gigante walks in once the first Cut on him is done (Project Bingo online, 2026-12-25).
    bool CallNightmareSecond(double now, std::string_view why) { return Nightmare() != nullptr && run_->CallNightmareSecond(now, why); }
    // Project Bingo's part of the arena the vote settled (RunController::PlannedBingo; "" none).
    std::string PlannedBingo() const { return run_ ? run_->PlannedBingo() : std::string(); }
    void ObserveBoss(int hp, int max) {
        if (Boss() != nullptr && max > 0 && hp >= 0) championHealth_ = {std::min(hp, max), max};
    }

    // A boss the guest's PC does not see moving (online_bosses::SightCheck) or this machine cannot make: its arena goes on as
    // a champion fight (RunController::BossToChampion) of `champion` with adds of `add` (as the first map's roster holding it
    // has them). The tickets the boss's arena had live or pending leave the session: the caller has taken their units away.
    // Empty when refused (`why` says why).
    std::optional<std::vector<std::uint64_t>> FallBackToChampion(std::string_view champion, std::string_view add, double now,
                                                                 std::string* why = nullptr) {
        const auto refuse = [&](std::string text) -> std::optional<std::vector<std::uint64_t>> {
            if (why) *why = std::move(text);
            return std::nullopt;
        };
        if (Boss() == nullptr || !std::isfinite(now)) return refuse("no boss of its own in this arena");
        std::vector<rm::MapEnemy> adds;
        for (const auto& map : content_->maps()) {
            for (const auto& enemy : map.roster)
                if (enemy.unit_class == add && enemy.weight > 0.0 && !enemy.special) { adds.push_back(enemy); break; }
            if (!adds.empty()) break;
        }
        const auto status = run_->BossToChampion(champion, std::move(adds), now);
        if (!status.ok()) return refuse(status.message);
        std::vector<std::uint64_t> tickets(pending_.begin(), pending_.end());
        for (const auto& [ticket, id] : live_) tickets.push_back(ticket);
        pending_.clear();
        live_.clear();
        championHealth_ = {};
        return tickets;
    }

    bool PlayerFell(int seat, double now) {
        if (!active() || seat < 0 || seat >= seats_ || !std::isfinite(now)) return false;
        rm::SeatScope scope(*run_, seat);
        return scope.ok() && run_->OnPlayerDied(now).ok();
    }

    // `recipient`: the guest's seat the heartbeat goes to (its own Naira, incoming damage, kills and clean time are the wire's
    // second seat; the host's the first).
    std::optional<netprobe::ArenaHud> CombatHud(double now, int recipient = 1) {
        if (recipient < 1 || recipient >= seats_) return std::nullopt;
        if (!active() || !std::isfinite(now) || run_->state().arenas.empty()) return std::nullopt;
        const auto toUint = [](double value) {
            return static_cast<std::uint32_t>(std::clamp(value, 0.0, static_cast<double>(UINT32_MAX)));
        };
        // Sent once per heartbeat or kill; use the same clock and rating as the local HUD.
        const auto snapshot = run_->Snapshot(now);
        const auto& arena = run_->state().arenas.back();
        netprobe::ArenaHud hud;
        hud.supplies = snapshot.supplies;
        if (run_->state().own_wallets) {  // each player's by seat, whoever's turn it is
            hud.supplies = SeatSupplies(0);
            hud.guestSupplies = SeatSupplies(recipient);
        }
        hud.creditsPending = snapshot.credits_pending;
        hud.keys = snapshot.keys;
        hud.elapsedSeconds = toUint(snapshot.arena_seconds);
        hud.parSeconds = toUint(snapshot.par_seconds);
        hud.rating = snapshot.rating_now;
        const std::array<int, 2> wire{0, recipient};  // the host's seat, the recipient's
        for (std::size_t w = 0; w < wire.size(); ++w) {
            const int seat = wire[w];
            rm::SeatScope scope(*run_, seat);
            hud.seats[w].keysNeeded = snapshot.keys_enabled && !run_->SeatDown(seat) && !run_->state().character.build.chest_keys_exempt;
            hud.seats[w].creditedKills = static_cast<std::uint32_t>(arena.seat_kills[static_cast<std::size_t>(seat)]);
            hud.seats[w].damageTaken = toUint(arena.seat_damage_taken[static_cast<std::size_t>(seat)]);
        }
        // The guest's incoming damage (M11b B3): its hits land on its own machine.
        if (const auto guest = SeatIncoming(recipient)) hud.guestIncoming = *guest;
        // A champion fight's champion, for both players' boss bar.
        if (const auto* champion = Champion(); champion != nullptr && championHealth_.second > 0) {
            const auto& classes = content_->economy().champions.classes;
            // The boss probe's boss is no class of the list: its own kind, which the guest names from its probe.
            const auto kind = run_->BossChampionNow() ? std::size_t{netprobe::kBossChampionKind}
                                                       : static_cast<std::size_t>(champion - classes.data());
            if ((kind < classes.size() || kind == netprobe::kBossChampionKind) && kind <= UINT8_MAX) {
                hud.champion = netprobe::ArenaChampion{static_cast<std::uint8_t>(kind),
                    static_cast<std::uint8_t>(std::clamp(run_->ChampionPhase(), 1, 8)), static_cast<std::uint8_t>(std::clamp(run_->ChampionPhases(), 1, 8)),
                    static_cast<std::uint32_t>(std::min(championHealth_.first, 0xFFFF)), static_cast<std::uint32_t>(std::min(championHealth_.second, 0xFFFF))};
                // A champion boss (2026-12-21, the workshop's B): its affixes, its title and its pause for both players (its
                // enrage, armor and network id are the adapter's: OnlineStageCombat's HostChampionBlock).
                if (const auto view = run_->ChampionBoss(); view && view->boss) {
                    hud.champion->affixes = online_champion::AffixMask(view->affixes);
                    hud.champion->state = static_cast<std::uint8_t>(online_champion::kTitled | (run_->ChampionPaused(now) ? online_champion::kPaused : 0));
                }
            }
        } else if (const auto* boss = Boss(); boss != nullptr && championHealth_.second > 0) {
            // The arena's own boss (2026-12-09, real bosses online): its kind, which both machines name from the stage.
            const int phases = std::clamp(static_cast<int>(boss->phases.size()) + 1, 1, 8);
            const int phase = std::clamp(phases - run_->BossPhasesLeft(), 1, phases);
            hud.champion = netprobe::ArenaChampion{netprobe::kRealBossKind, static_cast<std::uint8_t>(phase), static_cast<std::uint8_t>(phases),
                static_cast<std::uint32_t>(std::min(championHealth_.first, 0xFFFF)), static_cast<std::uint32_t>(std::min(championHealth_.second, 0xFFFF))};
        }
        // Score climb: the team's score for both players' arena box (2026-11-29).
        if (snapshot.score_enabled) {
            netprobe::ArenaScore& sc = hud.score.emplace();
            sc.score = toUint(static_cast<double>(snapshot.score));
            sc.par = toUint(static_cast<double>(snapshot.score_par));
            sc.next = snapshot.score_next ? toUint(static_cast<double>(*snapshot.score_next)) : 0u;
            sc.marks = static_cast<std::uint8_t>(std::clamp(snapshot.score_marks, 0, 5));
            if (sc.marks == 5 && sc.par == 0) sc.marks = 0;
            sc.chain = static_cast<std::uint8_t>(std::clamp(snapshot.score_chain, 0, 255));
            for (std::size_t w = 0; w < wire.size(); ++w) {
                const double clean = std::max(0.0, now - arena.seat_last_hit[static_cast<std::size_t>(wire[w])]);
                sc.cleanTenths[w] = static_cast<std::uint16_t>(std::clamp(clean * 10.0, 0.0, 65535.0));
            }
            sc.lastGain = static_cast<std::uint16_t>(std::clamp<std::int64_t>(snapshot.score_last_gain, 0, 65535));
            sc.gainSerial = static_cast<std::uint16_t>(snapshot.score_gain_serial & 0xFFFF);
        }
        if (auto stop = StopHud(now, recipient)) hud.stop = *stop;
        return hud;
    }

    // The heartbeat's stop block (2026-12-20, the other 8 "?" stops online): the arena's stop fight and its time, its
    // contract, each seat's max health share; none when there is nothing to say.
    std::optional<netprobe::ArenaStop> StopHud(double now, int recipient = 1) const {
        using S = netprobe::ArenaStop;
        if (!active() || run_->state().arenas.empty()) return std::nullopt;
        S st;
        const auto& arena = run_->state().arenas.back();
        const rm::StopArenaMods& stop = arena.stop;
        st.fight = stop.fight == "ambush" ? S::kAmbush : stop.fight == "champion" ? S::kChampion : stop.fight == "swarm" ? S::kSwarm
                 : stop.fight == "hold" && stop.hold_seconds > 0.0 ? S::kHold : S::kNoFight;
        if (st.fight == S::kAmbush || st.fight == S::kSwarm || st.fight == S::kHold) {
            // The flare's hold: its clock in all, what is left of it (RunController::ArenaTimeLeft: it runs while someone
            // stands in the ring).
            const double limit = st.fight == S::kHold ? stop.hold_seconds : arena.time_limit;
            st.timeLimit = static_cast<std::uint16_t>(std::clamp<long>(std::lround(limit), 1L, 600L));
            const double left = TimeLeft(now).value_or(0.0);
            st.timeLeftTenths = static_cast<std::uint16_t>(std::clamp<long>(std::lround(left * 10.0), 0L, static_cast<long>(st.timeLimit) * 10L));
        }
        if (stop.contract == "melee" && stop.contract_target > 0) {
            st.contract = S::kMelee;
            st.contractTarget = static_cast<std::uint16_t>(std::clamp(stop.contract_target, 1, 500));
            st.contractCount = static_cast<std::uint16_t>(std::clamp(ContractMeleeKills(), 0, 1000));
        } else if (stop.contract == "no_hit") {
            st.contract = S::kNoHit;
            st.contractLost = ContractLost();
        } else if (const int men = ChampionGuardsLeft(); st.fight == S::kChampion && men >= 0) {
            // The Executioner's Promise (2026-12-22, card E): his men left and in all, for the guest's card and its guard on
            // its copy of him (OnlineGuardedChampion); 0 left: he has fallen to one hit.
            st.contract = S::kGuards;
            st.contractTarget = static_cast<std::uint16_t>(std::clamp(run_->ChampionGuards(), 1, 500));
            st.contractCount = static_cast<std::uint16_t>(std::clamp(men, 0, static_cast<int>(st.contractTarget)));
        } else if (const auto flare = FlareHud(arena); flare && st.fight == S::kHold) {
            // The Signal Flare (2026-12-22, card E; online_flare.h): the ring's spot and whether someone stands in it.
            st.contract = S::kFlare;
            st.contractTarget = static_cast<std::uint16_t>(flare->first);
            st.contractCount = static_cast<std::uint16_t>(flare->second);
        } else if (flare && st.fight == S::kNoFight) {
            // ... the crate's spot and state, or the Majini blinded at the start.
            st.contract = S::kFlare;
            st.contractTarget = static_cast<std::uint16_t>(flare->first);
            st.contractCount = static_cast<std::uint16_t>(flare->second);
        } else if (stop.round_pay > 0) {
            // The Quartermaster's Bet sends the full rate before the team payout is split across wallets.
            st.contract = S::kRounds;
            st.contractTarget = static_cast<std::uint16_t>(std::clamp<std::int64_t>(stop.round_pay, 1, S::kMaxRoundPay));
            st.contractCount = std::clamp(arena.rounds_kept, 0, S::kMaxRounds);
        }
        // ... its drops off, which each PC keeps out of its own ground items.
        st.noAmmo = stop.no_ammo_drops;
        st.noHerbs = stop.no_herb_drops;
        // ... Wesker's Test's rule (2026-12-22, card E): what each PC's hands may hold (online_rule::Wire's byte).
        st.rule = stop.weapons == "knife" ? 1 : stop.weapons == "handguns" ? 2 : 0;
        st.hunterIn = hunterIn_;
        st.gift = giftArena_;
        st.drop = dropArena_;
        if (run_->state().own_wallets && (st.contract == S::kMelee || st.contract == S::kNoHit))
            st.deposits = netprobe::WalletPartsFor(stop.seat_deposits, stop.contract_deposit, seats_, recipient);
        const std::array<int, 2> wire{0, recipient};  // the host's seat, the recipient's (CombatHud)
        for (std::size_t w = 0; w < wire.size(); ++w)
            st.maxHealth[w] = static_cast<std::uint16_t>(std::clamp<long>(std::lround(MaxHealthShare(wire[w]) * 1000.0), 100L, 4000L));
        if (st == S{}) return std::nullopt;
        return st;
    }

    // The Signal Flare's part of the stop block (online_flare.h): a hold's ring spot and 1 while someone stands in it; the
    // crate's spot and state; 0 and the Majini blinded for the blinding at the start. None when the arena has none of them, or
    // a hold's or crate's spot is not one of the map's own (a map editor's point: the guest could not find it).
    std::optional<std::pair<int, int>> FlareHud(const rm::ArenaMetrics& arena) const {
        const rm::StopArenaMods& stop = arena.stop;
        const rm::MapDef* director = DirectorMap();
        const rm::MapDef* map = director && content_ ? content_->FindMapByStage(director->stage) : nullptr;
        if (stop.hold_seconds > 0.0 && stop.fight == "hold")
            return std::pair<int, int>{map && arena.ring ? online_flare::SpotCode(*map, *arena.ring) : 0, ringIn_ ? 1 : 0};
        if (stop.crate) {
            const int code = map && arena.crate_spot ? online_flare::SpotCode(*map, *arena.crate_spot) : 0;
            if (code <= 0) return std::nullopt;
            const auto state = arena.crate_taken ? online_flare::Crate::Taken : flareCrate_;
            return std::pair<int, int>{code, static_cast<int>(state)};
        }
        if (stop.blind_seconds > 0.0) return std::pair<int, int>{0, std::clamp(flareBlinded_, 0, 1000)};
        return std::nullopt;
    }
    // The hold: whether either player stands in the ring as the host's PC sees them, and the step its clock runs (the adapter's
    // frame, flare::HoldStep); none outside a hold.
    void NoteRing(bool someoneIn, double step) {
        const auto* stop = ArenaStop();
        if (!stop || stop->fight != "hold" || stop->hold_seconds <= 0.0) return;
        ringIn_ = someoneIn;
        if (step > 0.0) run_->NoteHold(step);
    }
    bool RingIn() const { return ringIn_; }
    // The crate: its statue on the host's PC stood, or never will (online_flare::HostCrate); broken open on either PC, taken
    // for both (RunController::TakeStopCrate: each player's pick after their reward). False when it was not there to take.
    void NoteFlareCrate(online_flare::Crate state) {
        if (state == online_flare::Crate::Standing || state == online_flare::Crate::Lost) flareCrate_ = state;
    }
    bool TakeFlareCrate() { return active() && run_->TakeStopCrate(); }
    online_flare::Crate FlareCrate() const {
        return active() && !run_->state().arenas.empty() && run_->state().arenas.back().crate_taken ? online_flare::Crate::Taken : flareCrate_;
    }
    // The blinding at the start: the Majini the host's PC blinded so far, for the guest's notice.
    void NoteBlinded(int count) { flareBlinded_ = std::max(flareBlinded_, count); }
    int FlareBlinded() const { return flareBlinded_; }

    // A seat's incoming damage for the wire, while its arena runs.
    std::optional<netprobe::ArenaIncoming> SeatIncoming(int seat) const {
        if (!active() || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        const rm::IncomingProfile profile = run_->MakeIncomingProfile();
        if (!profile.active) return std::nullopt;
        const rm::SkinBuild& build = run_->state().character.build;
        const SeatHeals heals{build.heal_mult * (1.0 + run_->state().stats.heal), build.heal_buff_fraction, build.heal_invulnerable_seconds};
        return IncomingToWire(profile, build.explosion_damage_mult, heals);
    }

    // The host's own player's heal (seat 0), as offline: the build's share, and a big heal's windows in the session.
    std::optional<rm::HealOutcome> Healed(int seat, const rm::HealContext& heal) {
        if (!active() || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return run_->OnPlayerHealed(heal);
    }

    // The host's own player's hit (seat 0), as offline: the run's multiplier and its cheat death (counted here).
    std::optional<rm::IncomingResult> Incoming(int seat, const rm::IncomingContext& hit, double* explosion = nullptr) {
        if (!active() || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        if (explosion) *explosion = run_->state().character.build.explosion_damage_mult;
        return run_->ComputeIncoming(hit);
    }

    // Where a dog can walk to the players from: the host's ground check, as offline's (rm::Director::SetGroundPoints).
    void GroundPoints(const std::vector<std::array<double, 3>>& points, bool checking) {
        if (active()) run_->DirectorGroundPoints(points, checking);
    }

    std::vector<rm::SpawnRequest> Tick(double now, const std::vector<rm::PlayerSpot>& players) {
        if (!active() || !std::isfinite(now)) return {};
        directorTicked_ = true;
        auto requests = run_->DirectorTick(now, players);
        for (const auto& request : requests) {
            pending_.insert(request.ticket);
            // Hunted's online (2026-12-20); a big one the run planned (2026-12-23) is named in the heartbeat's units block instead.
            if (const auto* stop = ArenaStop(); request.break_in && !request.add && !request.boss && stop != nullptr && stop->break_in_start)
                breakInTicket_ = request.ticket;
        }
        return requests;
    }

    bool Spawned(std::uint64_t ticket) {
        if (!active() || !ticket || pending_.erase(ticket) != 1 || live_.count(ticket)) return false;
        const std::string id = UnitId(ticket);
        run_->DirectorSpawned(ticket, id);
        live_.emplace(ticket, id);
        if (ticket == breakInTicket_) hunterIn_ = true;
        return true;
    }

    bool SpawnFailed(std::uint64_t ticket) {
        if (!active() || !ticket || pending_.erase(ticket) != 1) return false;
        run_->DirectorSpawnFailed(ticket);
        return true;
    }
    // Not made yet, and no failure (2026-12-23, desk new-enemies-online): a new enemy waiting for the partner's PC to say it
    // holds it; the director asks again without using up a point or a break-in's tries.
    bool SpawnDeferred(std::uint64_t ticket) {
        if (!active() || !ticket || pending_.erase(ticket) != 1) return false;
        run_->DirectorSpawnFailed(ticket, false);
        return true;
    }

    // The caller must prove this exact tracked lifetime left the native match;
    // a transient scanner omission, disconnect or pointer reuse is not proof.
    // Retire the spawn without counting a death, so the director may replace it.
    bool RetireMissing(std::uint64_t ticket) {
        if (!active() || !ticket) return false;
        const auto found = live_.find(ticket);
        if (found == live_.end() || !run_->DirectorRetireMissing(found->second)) return false;
        live_.erase(found);
        return true;
    }

    // Where the director moves a live enemy that cannot reach the players (M11b A3, rm::RunController::DirectorRelocate:
    // a point of the map near `around`, one `accept` takes; `nearest` the point nearest it). None for a ticket not live.
    // (`near` and `far` are Windows macros.)
    std::optional<std::array<double, 3>> Relocate(std::uint64_t ticket, const std::optional<std::array<double, 3>>& around,
                                                  const rm::Director::PointFilter& accept, bool nearest) {
        if (!active() || !ticket) return std::nullopt;
        const auto found = live_.find(ticket);
        if (found == live_.end()) return std::nullopt;
        return run_->DirectorRelocate(found->second, around, accept, nearest);
    }

    // Whether a live enemy is a ground-bound regular one, a dog (rm::RunController::DirectorGroundBound: the 10 s rescue of
    // one stuck outside, stuck_enemies.h GroundClosing).
    bool GroundBound(std::uint64_t ticket) const {
        if (!active() || !ticket) return false;
        const auto found = live_.find(ticket);
        return found != live_.end() && run_->DirectorGroundBound(found->second);
    }

    // Whether a live enemy is still down in the water it started in (rm::RunController::DirectorInWater).
    bool InWater(std::uint64_t ticket, double height) const {
        if (!active() || !ticket) return false;
        const auto found = live_.find(ticket);
        return found != live_.end() && run_->DirectorInWater(found->second, height);
    }

    // The arena map's spawn points (where its floor ends: stuck_enemies.h MapFloor); none out of an arena.
    const std::vector<std::array<double, 3>>* MapPoints() const {
        return active() && run_->director() ? &run_->director()->map().points : nullptr;
    }

    // The arena map itself (its points and their rules: mod.cpp PlaceEntrance); none out of an arena.
    const rm::MapDef* DirectorMap() const { return active() && run_->director() ? &run_->director()->map() : nullptr; }

    // The run's outgoing multiplier for a hit by `seat`'s player (M11b B3): the host applies each hit's damage, the guest's
    // included, so the attacker's perks, build, streak and crit count there, once.
    std::optional<rm::OutgoingResult> Outgoing(int seat, const rm::HitContext& hit) {
        if (!active() || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        return run_->ComputeOutgoingMultiplier(hit);
    }

    rm::KillOutcome Killed(std::uint64_t ticket, int seat, rm::KillEvent kill) {
        rm::KillOutcome ignored;
        ignored.ignored = true;
        if (!active() || !std::isfinite(kill.now)) return ignored;
        const auto it = live_.find(ticket);
        if (it == live_.end()) return ignored;
        // A verified enemy death with no known owner may count for the shared
        // arena, but never impersonates a player's combat or inventory perks.
        // Seat zero is only a storage scope for the neutral core event.
        const int scopeSeat = seat == -1 && !kill.by_player && !kill.grant_seat_effects ? 0 : seat;
        rm::SeatScope scope(*run_, scopeSeat);
        if (!scope.ok()) return ignored;
        kill.enemy_id = it->second;
        std::vector<rm::HealRequest> heals;
        const std::size_t grantsBefore = run_->state().item_grants.size();
        auto outcome = run_->OnEnemyKilled(kill, &heals);
        if (outcome.counted && !heals.empty() && seat >= 0 && kill.grant_seat_effects) {
            unpricedKillHeals_[seat].push_back(std::move(heals));
            SettleKillHeals(seat);
        }
        // What the kill itself gave its player goes to their bag now; the arena's last kill's goes with the clear's items.
        if (outcome.counted && !outcome.arena_complete && seat >= 0) {
            auto& given = killGrants_[static_cast<std::size_t>(seat)];
            for (auto& grant : run_->TakeItemGrantsFrom(grantsBefore)) given.push_back(std::move(grant));
        }
        if (outcome.counted) live_.erase(it);
        return outcome;
    }
    // The soldier's gift and a stop's supply drop for `seat` at this arena's start (BeginNextArena, Resume), once: into its
    // player's bag as a kill's go (each grant's source says which: "stop_gift", "stop_drop").
    std::vector<rm::ItemGrant> TakeArenaGifts(int seat) {
        if (seat < 0 || seat >= seats_) return {};
        return std::exchange(arenaGifts_[static_cast<std::size_t>(seat)], {});
    }
    bool GiftArena() const { return giftArena_; }
    bool DropArena() const { return dropArena_; }

    // The items `seat`'s kills gave since it was last asked (a perk's grenade, a chain's, the Reloading Tool's rounds): solo has
    // them in the bag at once, and an online player got them with the arena's reward until 2026-12-21.
    std::vector<rm::ItemGrant> TakeKillGrants(int seat) {
        if (seat < 0 || seat >= seats_) return {};
        return std::exchange(killGrants_[static_cast<std::size_t>(seat)], {});
    }

    rm::Result<rm::ArenaResult> FinishArena(double now) {
        if (ResumedCleared()) {  // won before the save: its result as it was, once
            const rm::ArenaResult* won = FinishedArenaResult();
            if (!won || !std::isfinite(now)) return rm::Status::Error(rm::ErrorCode::ArenaNotComplete, "the won arena's result is gone");
            resultTaken_ = true;
            lastCompletedAt_ = std::max(lastCompletedAt_, now);
            return *won;
        }
        if (!active() || !std::isfinite(now) || (!cut_ && !timeUp_ && (!run_->IsArenaComplete() || !live_.empty() || !pending_.empty())))
            return rm::Status::Error(rm::ErrorCode::ArenaNotComplete, "online arena is not complete");
        auto result = run_->CompleteArena(now, cut_ ? rm::ArenaEnd::Cut : rm::ArenaEnd::Cleared);
        if (result.ok()) {
            lastCompletedAt_ = now;
            finishedArena_ = result->arena;
            // A cut arena's enemies left standing, and a timed fight's, are the adapter's to put down; none of them counts
            // any more.
            if (cut_ || timeUp_) {
                live_.clear();
                pending_.clear();
            }
            cut_ = false;
            timeUp_ = false;
        }
        return result;
    }

    // ---- A "?" stop's arena online (2026-12-20, the Online: Next Moves workshop, "the other 8 '?' stops online") --------
    // What a stop put on the running arena (its fight, its contract), null when none runs.
    const rm::StopArenaMods* ArenaStop() const {
        return active() && !run_->state().arenas.empty() ? &run_->state().arenas.back().stop : nullptr;
    }
    // A timed fight's time left (an ambush, a swarm; the Signal Flare's hold: what is left of its ring's clock), by the run's
    // own clock; none for any other arena.
    std::optional<double> TimeLeft(double now) const {
        const auto* stop = ArenaStop();
        if (!stop || (stop->fight != "ambush" && stop->fight != "swarm" && stop->fight != "hold") || !std::isfinite(now)) return std::nullopt;
        return run_->ArenaTimeLeft(now);
    }
    // A timed fight's time is up: its next FinishArena ends it as cleared (its prize paid, as solo's: the enemies left
    // standing count for nothing). False before its time, and for any other arena.
    bool EndOnTime(double now) {
        if (!TimeLeft(now) || !run_->ArenaTimeUp(now)) return false;
        timeUp_ = true;
        return true;
    }
    bool endingOnTime() const { return timeUp_; }
    // The running arena's contract: done so far (a melee one: both players' melee kills, counted on the host) or lost (a
    // no-hit one: either player was hit).
    int ContractMeleeKills() const {
        const auto* stop = ArenaStop();
        return stop && stop->contract == "melee" ? run_->state().arenas.back().melee_kills : 0;
    }
    bool ContractLost() const {
        const auto* stop = ArenaStop();
        if (!stop || stop->contract != "no_hit") return false;
        const auto& a = run_->state().arenas.back();
        return a.hits > 0 || !a.Untouched();
    }
    // A seat's max health as a share of its game's, as solo's ApplyBuildHealth has it: its outfit's (Barry S.T.A.R.S. half as
    // much again, Midnight Wesker seven tenths; until 2026-12-20 left out online, the Online: what broke workshop), what the run
    // gained it (Excella's and HUNK Mr. Death's melee kills) and its perks' (a stop's Uroboros Strain, a Field Medkit, at least
    // a tenth); 1 unchanged. Each PC sets its own player's from the heartbeat (netprobe::ArenaStop::maxHealth).
    double MaxHealthShare(int seat) const {
        if (!run_ || seat < 0 || seat >= seats_) return 1.0;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return 1.0;
        const auto& state = run_->state();
        return state.character.build.max_health_mult * (1.0 + state.stats.max_health) *
               std::max(0.1, 1.0 + run_->PerkEffectSum(rm::EffectKind::MaxHealthMult, &rm::EffectParams::value));
    }
    // Hunted's big one online has broken in this arena (the director's break-in, spawned).
    bool hunterIn() const { return hunterIn_; }

    // END THIS ARENA online (the Online: What's Next workshop, 2026-12-09, N2 "agree": both players agreed): the arena's
    // next FinishArena ends it the cut way (rm::ArenaEnd::Cut: the kills pay, no clear bonus or supplies, a C, a boss left
    // standing not beaten) with its enemies left standing. False when no arena runs.
    bool CutArena() {
        if (!active()) return false;
        cut_ = true;
        return true;
    }
    bool cutting() const { return cut_; }

    // The network layer must map the session-bound peer slot to this
    // seat before calling. An exact retry of the most recent command returns
    // its original result without executing it twice. Older, skipped, altered,
    // and overflowing revisions are rejected. Only two seats are supported.
    CommandOutcome ApplyCommand(const Command& command) {
        if (!run_ || command.seat < 0 || command.seat >= seats_ || command.revision == 0 ||
            (command.kind != CommandKind::ResultsReady && command.kind != CommandKind::ChooseReward && command.kind != CommandKind::RerollReward &&
             command.kind != CommandKind::Purchase && command.kind != CommandKind::RerollShop &&
             command.kind != CommandKind::LeaveShop && command.kind != CommandKind::VoteRoute && command.kind != CommandKind::ChooseElement &&
             command.kind != CommandKind::VoteStop && command.kind != CommandKind::PickStop && command.kind != CommandKind::GiveNaira &&
             command.kind != CommandKind::ReturnToShop) ||
            ((command.kind == CommandKind::ResultsReady || command.kind == CommandKind::RerollShop || command.kind == CommandKind::RerollReward ||
              command.kind == CommandKind::LeaveShop || command.kind == CommandKind::ReturnToShop) &&
             command.choice != 0) ||
            (command.kind == CommandKind::GiveNaira && GiveTarget(command.seat, command.choice) < 0) ||
            (command.kind == CommandKind::ChooseElement && command.choice > kRandomElementChoice))
            return {rm::Status::Error(rm::ErrorCode::InvalidArgument, "invalid online command"), false};
        auto& receipt = receipts_[static_cast<std::size_t>(command.seat)];
        if (receipt.revision == command.revision) {
            if (receipt.kind == command.kind && receipt.choice == command.choice)
                return {receipt.status, true, receipt.healFraction};
            return {rm::Status::Error(rm::ErrorCode::InvalidArgument, "command revision was reused"), false};
        }
        if (receipt.revision == UINT32_MAX || command.revision != receipt.revision + 1)
            return {rm::Status::Error(rm::ErrorCode::InvalidArgument, "command revision is out of order"), false};

        rm::Status result;
        std::optional<rm::HealRequest> heal;
        if (command.kind == CommandKind::ResultsReady) {
            if ((run_->phase() != rm::Phase::ArenaResults && run_->phase() != rm::Phase::RewardSelection) ||
                resultsReady_[static_cast<std::size_t>(command.seat)]) {
                result = rm::Status::Error(rm::ErrorCode::WrongPhase, "results are not awaiting this player");
            } else {
                bool othersReady = true;  // the run's last arena: its rewards once everyone else is ready too
                for (int other = 0; other < seats_; ++other)
                    if (other != command.seat && !resultsReady_[static_cast<std::size_t>(other)]) othersReady = false;
                const bool final = run_->state().arena_index >= run_->state().arena_count;
                if (run_->phase() == rm::Phase::ArenaResults && (!final || othersReady))
                    result = run_->ContinueToRewards();
                if (result.ok()) resultsReady_[static_cast<std::size_t>(command.seat)] = true;
            }
        } else {
            rm::SeatScope scope(*run_, command.seat);
            if (!scope.ok()) result = rm::Status::Error(rm::ErrorCode::InvalidIndex, "no such player seat");
            else switch (command.kind) {
                case CommandKind::ChooseReward:
                    result = ResultsReady(command.seat) ? run_->ChooseReward(command.choice)
                        : rm::Status::Error(rm::ErrorCode::WrongPhase, "this player is viewing results");
                    if (result.ok()) KeepTakeHeals(command.seat);
                    break;
                case CommandKind::RerollReward:
                    result = ResultsReady(command.seat) ? run_->RerollReward()
                        : rm::Status::Error(rm::ErrorCode::WrongPhase, "this player is viewing results");
                    break;
                case CommandKind::Purchase:
                    result = run_->Purchase(command.choice, &heal);
                    if (result.ok()) seatBought_[static_cast<std::size_t>(command.seat)] = true;  // no_shop's (L)
                    break;
                case CommandKind::RerollShop: result = run_->RerollShop(); break;
                case CommandKind::LeaveShop: result = run_->LeaveShop(); break;
                case CommandKind::ReturnToShop:
                    // B on the run map (2026-12-22): not once this player's vote is in (the partner's stays as it was).
                    result = routeVotes_[static_cast<std::size_t>(command.seat)] >= 0
                        ? rm::Status::Error(rm::ErrorCode::AlreadyChosen, "your route vote is in")
                        : run_->ReturnToShop();
                    break;
                case CommandKind::GiveNaira: {
                    const int to = GiveTarget(command.seat, command.choice);
                    result = run_->GiveSupplies(to, kGiveNaira);
                    if (result.ok()) ++gifts_[static_cast<std::size_t>(to)];
                    break;
                }
                case CommandKind::VoteRoute: result = RecordRouteVote(command.seat, command.choice); break;
                case CommandKind::VoteStop: result = RecordStopVote(command.seat, command.choice, command.holds); break;
                case CommandKind::PickStop: result = PickAtStop(command.seat, command.choice); break;
                case CommandKind::ChooseElement: {
                    const auto pending = run_->PendingElementChoices();
                    result = pending.empty() ? rm::Status::Error(rm::ErrorCode::NotEligible, "no gun is waiting for its element")
                        : run_->ChooseElement(pending.front().instance_id,
                                              command.choice == kRandomElementChoice ? -1 : static_cast<int>(command.choice));
                    break;
                }
                default: result = rm::Status::Error(rm::ErrorCode::InvalidArgument, "invalid online command"); break;
            }
        }
        receipt.revision = command.revision;
        receipt.kind = command.kind;
        receipt.choice = command.choice;
        receipt.status = result;
        receipt.healFraction = heal ? heal->fraction_of_max : 0.0;
        return {result, false, receipt.healFraction};
    }

    // GIVE's teammate (desk 4-player-online-coop: "Y gives 1,000 to a chosen teammate"): `choice` 0 the partner of a pair (as
    // before), 1 to 4 the seat one less; -1 for none (a seat of no player's, the giver's own, 0 in a group of three or four).
    int GiveTarget(int seat, std::size_t choice) const {
        if (seat < 0 || seat >= seats_) return -1;
        if (choice == 0) return seats_ == 2 ? 1 - seat : -1;
        const int to = static_cast<int>(choice) - 1;
        return choice <= static_cast<std::size_t>(kMaxSeats) && to < seats_ && to != seat ? to : -1;
    }
    bool AnyResultsReady() const {
        return std::any_of(resultsReady_.begin(), resultsReady_.begin() + seats_, [](bool ready) { return ready; });
    }

    bool ResultsReady(int seat) const {
        return seat >= 0 && seat < seats_ && resultsReady_[static_cast<std::size_t>(seat)];
    }

    // Each player's part of the run for their run's end's feats (2026-12-21, the workshop's L): whether the seat bought anything
    // in a shop (a run that went on from a save: yes, what it did before is not known), and the curses it carries.
    bool SeatBought(int seat) const {
        return seat >= 0 && seat < seats_ && (seatBought_[static_cast<std::size_t>(seat)] || (run_ && run_->state().ach.resumed));
    }
    // The perks the seat carries (its record on the boards, L); none without a run.
    // A seat's build feats (All of It, Old Reliable; every achievement online, 2026-12-28), in any phase (a clear's).
    rm::RunController::BuildFeatFacts SeatBuildFeats(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return {};
        rm::SeatScope scope(*run_, seat);
        return scope.ok() ? run_->BuildFeats() : rm::RunController::BuildFeatFacts{};
    }
    rm::StringMap<int> SeatPerks(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return {};
        rm::SeatScope scope(*run_, seat);
        return scope.ok() ? run_->state().perks : rm::StringMap<int>{};
    }
    int SeatCurses(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return 0;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return 0;
        int curses = 0;
        for (const auto& [perk, stacks] : run_->state().perks) {
            const rm::PerkDef* def = run_->content().FindPerk(perk);
            if (def != nullptr && def->IsCurse() && stacks > 0) ++curses;
        }
        return curses;
    }

    // The transport authenticates the actual seat and presents both votes.
    // Once both are present the core route is chosen exactly once; a split
    // uses the same shared random tie resolution as local co-op.
    std::optional<int> RouteVoteForSeat(int seat) const {
        if (seat < 0 || seat >= seats_ || routeVotes_[static_cast<std::size_t>(seat)] < 0) return std::nullopt;
        return routeVotes_[static_cast<std::size_t>(seat)];
    }
    std::optional<int> ResolvedRouteVote() const {
        return resolvedRouteVote_ < 0 ? std::nullopt : std::optional<int>{resolvedRouteVote_};
    }

    // Command revisions are per seat and continue across arenas. The transport
    // retains the exact command/response for retransmission; this accessor is
    // not a substitute for authenticating the sender or coordinating effects.
    std::optional<std::uint32_t> NextCommandRevision(int seat) const {
        if (seat < 0 || seat >= seats_) return std::nullopt;
        const auto previous = receipts_[static_cast<std::size_t>(seat)].revision;
        if (previous == UINT32_MAX) return std::nullopt;
        return previous + 1;
    }

    // Continue the same in-memory RunController after its own per-seat shop
    // and both players' route votes. The adapter must first establish a fresh arena
    // epoch, carry/verify both owners' inventories and other effects, and load
    // the selected map; this method does not perform those game/network tasks.
    rm::Status BeginNextArena(int stage, double now) {
        if (!run_ || run_->phase() != rm::Phase::RouteSelection || !run_->state().route_chosen)
            return rm::Status::Error(rm::ErrorCode::WrongPhase, "a chosen route is required");
        if (!std::isfinite(now) || now < lastCompletedAt_ || !pending_.empty() || !live_.empty() ||
            stage < 0 || stage != run_->PlannedMapKey())
            return rm::Status::Error(rm::ErrorCode::InvalidArgument, "next arena does not match the prepared run");
        // A boss arena online (SetBosses) is its own stage, no map of the pool.
        if (!PlaysBoss(stage) && ((arenaPool_ && std::find(arenaPool_->begin(), arenaPool_->end(), stage) == arenaPool_->end()) ||
                                  (!arenaPool_ && stage != initialStage_)))
            return rm::Status::Error(rm::ErrorCode::NotEligible, "next arena has not been approved in the map pool");
        for (int seat = 0; seat < seats_; ++seat)
            if (ChestDeliveryPending(seat) || grants_[static_cast<std::size_t>(seat)].lastRevision == UINT32_MAX || PendingGrantsForSeat(seat) ||
                StopGrantsPending(seat))
                return rm::Status::Error(rm::ErrorCode::NotEligible, "owner item grants have not been acknowledged");
        const auto map = run_->ArenaMap(stage);
        if (!map) return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "next arena map is unavailable");
        if (allowedClasses_) {
            if (map->boss && !PlaysBoss(stage))
                return rm::Status::Error(rm::ErrorCode::NotEligible, "boss arenas require separate online verification");
            bool eligible = map->boss.has_value();  // its boss alone (Allowed)
            for (const auto& enemy : map->roster)
                if (allowedClasses_->count(enemy.unit_class) && enemy.weight > 0.0) eligible = true;
            if (!eligible) return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "stage has no allowed enemy class");
        }
        run_->SetMapStage(stage);
        const auto grantsBefore = GrantsQueued(*run_);
        const auto status = run_->BeginArena(now);
        if (!status.ok()) return status;
        if (!run_->DirectorActive())
            return rm::Status::Error(rm::ErrorCode::InvalidEncounter, "online arena director was not created");
        TakeGifts(*run_, grantsBefore);
        // A champion fight's director holds its champion alone: its map's own classes (the adds) are marked too.
        if (allowedClasses_)
            for (const auto* roster : {&run_->director()->map().roster, &map->roster})
                for (const auto& enemy : *roster)
                    if (!Allowed(enemy.unit_class)) run_->DirectorClassUnavailable(enemy.unit_class);
        LeaveOutBossAdds(*run_);
        resultsReady_.fill(false);
        championHealth_ = {};
        health_ = {};
        hurtSince_.fill(-1.0);
        seenAt_ = {};
        tolls_ = {};
        earnedHealHp_ = {};
        unpricedKillHeals_ = {};
        ringIn_ = false;
        flareCrate_ = online_flare::Crate::Coming;
        flareBlinded_ = 0;
        openedChests_ = 0;
        routeVotes_.fill(-1);
        resolvedRouteVote_ = -1;
        stopVote_.Close();
        lastStop_.reset();
        finishedArena_ = 0;
        TakeLook();
        stopRouteVotes_.fill(-1);
        stopResolvedRoute_ = -1;
        timeUp_ = false;
        breakInTicket_ = 0;
        hunterIn_ = false;
        resumedCleared_ = false;
        arenaStartedAt_ = now;
        startupCompensated_ = false;
        return rm::Status::Success();
    }

    // ---- "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote") -------------------------
    // Every choice at a stop is one vote for both; a split vote is drawn (online_stops::StopVote). The host's session settles
    // it once with the core's ChooseStop: the shared Naira, Credits and the next arena's changes once for the team; each
    // seat's perk, curse, items, pick and element its own (the core's seats). What a seat gets as items waits in its own
    // queue here and goes to its owner one item at a time, as a purchase does (NextStopGrant, AcknowledgeGrants,
    // DropStopGrant).

    // The settled stop of this intermission: what both screens show and what each machine does once (by `serial`).
    struct StopRecord {
        std::string id;
        int index = -1;           // the stop's index in the run's stops (rm::RunController::Stops)
        int choice = -1;          // the choice that went
        std::array<int, kMaxSeats> votes{-1, -1, -1, -1};
        bool drawn = false;       // a split vote, drawn at random
        bool won = true;          // its chance came up (else its other outcome)
        std::uint32_t serial = 0; // the run's stop_serial after it
        std::string result;       // the outcome's line
        double hurt = 0.0;        // each player loses this share of max health on their own machine (never the last point)
        std::string ammo;         // "ammo_all" / "ammo_in_hand": ammo for each player's own guns (the adapter's, as items)
        std::int64_t takeItem = -1;  // the item handed over...
        int giver = -1;              // ... by this seat
        std::array<double, kMaxSeats> heal{};                      // each seat's healing (a share of max health)
        std::array<std::vector<std::string>, kMaxSeats> gained;     // each seat's perks and curses gained (their names)
        std::array<std::size_t, kMaxSeats> items{};                // each seat's items queued
        std::string split;        // online_stops::Describe of the outcome
        std::string fight;        // its fight ("ambush", "champion", "swarm"): the next arena is the stop's own, no route vote
    };
    const online_stops::StopVote& StopVoteState() const { return stopVote_; }
    const std::optional<StopRecord>& LastStop() const { return lastStop_; }
    // The look of the arena begun last for the heartbeat (netprobe::ArenaSnapshot::look), kept until the next one begins:
    // after the route vote the run's plan is already the next arena's.
    std::uint8_t ArenaLook() const { return arenaLook_; }
    // The result of the arena this session finished last (FinishArena: its clear or its cut), as the run holds it; null
    // before FinishArena and from the next arena's start. Not the run's last result: a "?" stop settled after the arena
    // takes the next arena number and a result of its own (core ChooseStop), and the clear's heartbeats must keep sending
    // this one (2026-12-09, lobby 243750444682252: the stop's result went out in its place, the wire refused the changed
    // result and the host stopped the run with "The arena result could not be sent.").
    const rm::ArenaResult* FinishedArenaResult() const {
        if (!run_ || finishedArena_ <= 0) return nullptr;
        const auto& results = run_->state().results;
        for (auto it = results.rbegin(); it != results.rend(); ++it)
            if (it->arena == finishedArena_ && it->stop_id.empty()) return &*it;
        return nullptr;
    }
    // The route votes that led to the stop (the stop's screen keeps them for the log and the draw).
    const std::array<int, kMaxSeats>& StopRouteVotes() const { return stopRouteVotes_; }
    // The stop met now, its index in the run's stops (-1: none).
    int CurrentStopIndex() const {
        const rm::StopDef* stop = run_ ? run_->CurrentStop() : nullptr;
        if (!stop) return -1;
        const auto& stops = run_->Stops().stops;
        for (std::size_t i = 0; i < stops.size(); ++i)
            if (&stops[i] == stop) return static_cast<int>(i);
        return -1;
    }
    // A player left mid-vote: the votes go (the same stop and offers come back when the run goes on).
    void StopVoteAbandoned() { stopVote_.Reset(); }
    // An item for `seat` from the stop (the adapter's ammo for that player's own guns).
    bool QueueStopGrant(int seat, rm::ItemGrant grant) {
        if (!run_ || seat < 0 || seat >= seats_ || grant.game_item <= 0 || grant.count <= 0 || grant.count > online_inventory::kMaxCount) return false;
        stopQueue_[static_cast<std::size_t>(seat)].push_back(std::move(grant));
        return true;
    }
    // Items from the stop still to reach `seat` (queued, or one on its way).
    bool StopGrantsPending(int seat) const {
        if (seat < 0 || seat >= seats_) return false;
        const auto& state = grants_[static_cast<std::size_t>(seat)];
        return !stopQueue_[static_cast<std::size_t>(seat)].empty() ||
               (state.pending && !state.pending->items.empty() && StopSource(state.pending->items.front().source));
    }
    // The next item from the stop for `seat`, as a batch of one, pending for that seat as a purchase's is (until
    // AcknowledgeGrants or DropStopGrant). Empty when none waits or a delivery of the seat's is still pending.
    std::optional<GrantBatch> NextStopGrant(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return std::nullopt;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        auto& queue = stopQueue_[static_cast<std::size_t>(seat)];
        if (state.pending || queue.empty() || state.lastRevision == UINT32_MAX) return std::nullopt;
        state.pending = GrantBatch{++state.lastRevision, {queue.front()}};
        state.rewardSettlementEligible = false;
        queue.erase(queue.begin());
        return state.pending;
    }
    // A stop's item that cannot reach its owner (no room): into that player's own storage, as solo; when that is full ammo,
    // healing items and grenades into the team box, else paid at what it sells for; its batch closed. What happened, for the log.
    std::optional<std::string> DropStopGrant(int seat, std::uint32_t revision) {
        if (!run_ || seat < 0 || seat >= seats_ || !revision) return std::nullopt;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (!state.pending || state.pending->revision != revision || state.pending->items.size() != 1 ||
            !StopSource(state.pending->items.front().source)) return std::nullopt;
        const rm::ItemGrant item = state.pending->items.front();
        std::string went;
        if (KeepIn(kept_[static_cast<std::size_t>(seat)], KeptGrant(item, item.count))) {
            went = "your storage";
        } else if (ShopConsumable(item.game_item) && box_.size() + BoxTakesPending() < BoxSlots()) {
            box_.push_back({NextBoxId(), item.game_item, item.count});
            went = "the team box";
        } else {
            rm::SeatScope scope(*run_, seat);
            if (!scope.ok()) return std::nullopt;
            const std::int64_t value = run_->SaleValue(item.game_item, item.count);
            if (value > 0 && !run_->AdjustSupplies(value, "online_stop_overflow").ok()) return std::nullopt;
            if (IsGunItem(item.game_item)) (void)run_->DropWeapon(item.game_item, "online_stop_overflow", item.weapon_instance);
            went = std::to_string(value) + " Naira";
        }
        state.lastAcknowledged = revision;
        state.pending.reset();
        return went;
    }

    // Under the seat's scope: its reward chosen, the shop next; or chosen with the Signal Flare's thrown crate's pick next (the
    // core's NextPickOrShop offers it at once: RewardSelection again, the seat's crate_picking bit set; 2026-12-22, card E), or
    // a Nightmare's pick of run-only perks (nightmare_picking; NIGHTMARE online, 2026-12-23).
    bool RewardSettles() const {
        const auto& s = run_->state();
        return run_->CanShop() || (s.active && s.phase == rm::Phase::RewardSelection && PickAfterReward(s));
    }
    // The active seat's pick that follows its reward: the Signal Flare's crate's, or a Nightmare's run-only perks.
    static bool PickAfterReward(const rm::RunState& s) {
        const int bit = 1 << std::clamp(s.active_seat, 0, 3);
        return (s.crate_picking & bit) != 0 || (s.nightmare_picking & bit) != 0;
    }

    // Grants are selected by the core, but have not been applied to game
    // inventory. This stable batch may be resent until acknowledged; the
    // receiving device must also deduplicate by session, seat and revision.
    std::optional<GrantBatch> PendingGrantsForSeat(int seat) {
        if (!run_ || seat < 0 || seat >= seats_) return std::nullopt;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.pending) return state.pending;
        if (state.lastRevision == UINT32_MAX) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return std::nullopt;
        auto items = run_->ConsumeItemGrants();
        if (items.empty()) return std::nullopt;
        // The Signal Flare's hold: its crate's pick is the arena's reward (RunController::BuildStopPick), delivered as one (a
        // thrown crate's pick never gets here: PickAtStop queues it for the stop's delivery at once).
        for (auto& item : items)
            if (item.source == "stop_crate") item.source = "reward";
        state.pending = GrantBatch{++state.lastRevision, std::move(items)};
        state.rewardSettlementEligible = RewardSettles() &&
            std::none_of(state.pending->items.begin(), state.pending->items.end(),
                         [](const rm::ItemGrant& item) { return item.source == "shop" || item.source == "start"; });
        return state.pending;
    }

    bool AcknowledgeGrants(int seat, std::uint32_t revision) {
        if (seat < 0 || seat >= seats_ || !revision) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.lastAcknowledged == revision) return true;
        if (!state.pending || state.pending->revision != revision) return false;
        // Out of the player's own storage: the entry is in it until its item has reached the bag.
        if (state.takingId) {
            auto& kept = kept_[static_cast<std::size_t>(seat)];
            const auto it = std::find_if(kept.begin(), kept.end(), [&](const KeptItem& k) { return k.id == state.takingId; });
            if (it != kept.end()) {
                if (!IsGunItem(it->item) && it->count > state.takingCount) it->count -= state.takingCount;
                else kept.erase(it);
            }
            state.takingId = 0;
        }
        state.lastAcknowledged = revision;
        state.pending.reset();
        state.rewardSettlementEligible = false;
        return true;
    }

    // Settle the owner's confirmed reward delivery. Quantities proven not to fit go to the player's own storage, as solo
    // (2026-12-21, K1 "own"); only what that has no room for is converted, at its share of the core catalog's price, which is
    // the bundle's (desk online-3: 30 rounds with no room paid 30 times it). A prior successful settlement is retryable only with the same
    // quantities. Shop and startup deliveries never use this path.
    bool SettleRewardGrants(int seat, std::uint32_t revision, const std::vector<int>& overflowCounts) {
        if (!run_ || !content_ || seat < 0 || seat >= seats_ || !revision) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.lastSettlementRevision == revision) {
            if (overflowCounts.empty())
                return std::all_of(state.lastSettlement.begin(), state.lastSettlement.end(), [](int n) { return n == 0; });
            return overflowCounts == state.lastSettlement;
        }
        if (!state.pending || state.pending->revision != revision || !state.rewardSettlementEligible ||
            (!overflowCounts.empty() && overflowCounts.size() != state.pending->items.size())) return false;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !RewardSettles()) return false;
        std::vector<int> counts = overflowCounts.empty() ? std::vector<int>(state.pending->items.size(), 0) : overflowCounts;
        auto kept = kept_[static_cast<std::size_t>(seat)];  // (put in place once the rest is paid)
        std::vector<bool> stored(counts.size(), false);
        std::int64_t credit = 0;
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const auto& grant = state.pending->items[i];
            const int count = counts[i];
            if (count < 0 || count > grant.count || grant.count <= 0) return false;
            if (!count || (stored[i] = KeepIn(kept, KeptGrant(grant, count)))) continue;
            std::optional<std::int64_t> price;
            int bundle = 1;  // what the price buys
            if (IsGunItem(grant.game_item)) {
                // M11b B5: a gun with no free cell and no room in the storage is paid at its shop price for its rarity, and
                // leaves the run below.
                const auto gun = RunGun(grant.game_item);
                const auto* base = gun ? content_->FindWeapon(gun->base_id) : nullptr;
                if (!base) return false;
                price = rm::WeaponPrice(content_->economy(), base, gun->rarity);
                if (*price <= 0) return false;
            }
            for (const auto& item : content_->loadouts().equipment) {
                if (price && IsGunItem(grant.game_item)) break;
                if (item.game_item != grant.game_item) continue;
                if (item.price <= 0 || (price && *price != item.price)) return false;
                price = item.price;
                bundle = std::max(1, item.bundle);
            }
            if (!price || *price > (std::numeric_limits<std::int64_t>::max() - credit) / count) return false;
            credit += std::max<std::int64_t>(1, *price * count / bundle);
        }
        if (credit > std::numeric_limits<std::int64_t>::max() - run_->state().supplies.balance() ||
            credit > std::numeric_limits<std::int64_t>::max() - run_->state().supplies_earned) return false;
        if (credit && !run_->AdjustSupplies(credit, "online_reward_overflow").ok()) return false;
        for (std::size_t i = 0; i < counts.size(); ++i)
            if (counts[i] && !stored[i] && IsGunItem(state.pending->items[i].game_item))
                (void)run_->DropWeapon(state.pending->items[i].game_item, "online_reward_overflow");
        kept_[static_cast<std::size_t>(seat)] = std::move(kept);
        state.lastSettlementRevision = revision;
        state.lastSettlement = std::move(counts);
        state.lastAcknowledged = revision;
        state.pending.reset();
        state.rewardSettlementEligible = false;
        return true;
    }

    // A shop delivery that cannot finish (M11b A2, 2026-11-29): its price back to the shared wallet and its batch closed, so
    // the shop goes on instead of the stage ending. Only a batch of shop items; the same refund again changes nothing.
    bool RefundShopGrants(int seat, std::uint32_t revision, std::int64_t price) {
        if (!run_ || seat < 0 || seat >= seats_ || !revision || price < 0) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.lastRefundRevision == revision) return state.lastRefund == price;
        if (!state.pending || state.pending->revision != revision || state.pending->items.empty() ||
            !std::all_of(state.pending->items.begin(), state.pending->items.end(), [](const rm::ItemGrant& item) { return item.source == "shop"; }))
            return false;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return false;
        if (price > std::numeric_limits<std::int64_t>::max() - run_->state().supplies.balance()) return false;
        if (price && !run_->AdjustSupplies(price, "online_shop_refund").ok()) return false;
        // M11b B5: a gun that never reached its owner leaves the run with its refund (its offer stays bought).
        for (const auto& item : state.pending->items)
            if (IsGunItem(item.game_item)) (void)run_->DropWeapon(item.game_item, "online_shop_refund");
        state.lastRefundRevision = revision;
        state.lastRefund = price;
        state.lastAcknowledged = revision;
        state.pending.reset();
        state.rewardSettlementEligible = false;
        return true;
    }

    // The team box (M11b B5, 2026-11-29, the user's pick "one team storage"): one box both seats share, as couch co-op's
    // storage is, for ammo, healing items and grenades (a gun's upgrades stay with its owner's run). Each entry keeps an id
    // of its own while it is there; what is in it at the run's end goes with the run.
    struct BoxItem {
        std::uint8_t id = 0;
        std::int64_t item = 0;
        int count = 0;
    };
    // Its places (desk 4-player-online-coop: "a team box of 24 places for 3-4"): a pair's 16, a group's 24.
    static constexpr std::size_t kBoxSlots = 16, kBigBoxSlots = 24;
    std::size_t BoxSlots() const { return seats_ > 2 ? kBigBoxSlots : kBoxSlots; }
    const std::vector<BoxItem>& TeamBox() const { return box_; }
    std::optional<BoxItem> BoxEntry(std::uint8_t id) const {
        const auto it = std::find_if(box_.begin(), box_.end(), [&](const BoxItem& b) { return b.id == id; });
        return it == box_.end() ? std::nullopt : std::optional<BoxItem>(*it);
    }
    // `count` of `item` from the seat's grid kept in the box: its entry's id. Empty when the seat is not shopping, the item is
    // not one the box takes, or the box is full (an entry on its way out still holds its place, so it can come back).
    std::optional<std::uint8_t> StoreInBox(int seat, std::int64_t item, int count) {
        if (!run_ || !ShopConsumable(item) || count <= 0 || count > online_inventory::kMaxCount ||
            box_.size() + BoxTakesPending() >= BoxSlots()) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return std::nullopt;
        const std::uint8_t id = NextBoxId();
        box_.push_back({id, item, count});
        return id;
    }
    // The entry out of the box for the seat: its grant, pending for that seat as a purchase's is (PendingGrantsForSeat), until
    // AcknowledgeGrants (delivered) or ReturnBoxGrants (back in the box). Empty when the entry is gone (the partner took it),
    // the seat is not shopping, or a delivery of its own is still pending.
    std::optional<GrantBatch> TakeFromBox(int seat, std::uint8_t id) {
        if (!run_ || seat < 0 || seat >= seats_ || !id) return std::nullopt;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.pending || state.lastRevision == UINT32_MAX) return std::nullopt;
        const auto it = std::find_if(box_.begin(), box_.end(), [&](const BoxItem& b) { return b.id == id; });
        if (it == box_.end()) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return std::nullopt;
        state.pending = GrantBatch{++state.lastRevision, {rm::ItemGrant{it->item, it->count, "team_box"}}};
        state.rewardSettlementEligible = false;
        box_.erase(it);
        return state.pending;
    }
    // A take whose delivery could not finish: the item back in the box (an id of its own again) and its batch closed. The
    // same return again changes nothing.
    bool ReturnBoxGrants(int seat, std::uint32_t revision) {
        if (seat < 0 || seat >= seats_ || !revision) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.lastBoxReturnRevision == revision) return true;
        if (!state.pending || state.pending->revision != revision || state.pending->items.empty() ||
            !std::all_of(state.pending->items.begin(), state.pending->items.end(), [](const rm::ItemGrant& item) { return item.source == "team_box"; }))
            return false;
        for (const auto& item : state.pending->items) box_.push_back({NextBoxId(), item.game_item, item.count});
        state.lastBoxReturnRevision = revision;
        state.lastAcknowledged = revision;
        state.pending.reset();
        return true;
    }

    // Each player's own storage (2026-12-21, the "Online: the same run as solo" workshop, K1 "own": "Solo's run storage for each
    // of you, guns included, with level and tier; you sell from it in ORGANIZE"): one entry a kind of ammo, healing item or
    // grenade, one of each gun. A gun's levels are its record's own bytes and stay with it (its tier and SHOP level are the
    // run's, RunState::weapons, where it still is); `steps` the SHOP steps already in them. What is left at the run's end goes
    // with the run.
    struct KeptItem {
        std::uint8_t id = 0;       // its own among both storages and the team box
        std::int64_t item = 0;     // the content's game item
        int count = 0;             // a gun's: the rounds in it (kFullGun: a full magazine)
        std::uint32_t levels0 = 0, levels1 = 0;
        int steps = 0;
    };
    static constexpr std::size_t kKeptSlots = 24, kKeptGuns = 8;
    static constexpr int kFullGun = online_inventory::kMaxCount;
    const std::vector<KeptItem>& Kept(int seat) const { return kept_.at(static_cast<std::size_t>(seat)); }
    std::optional<KeptItem> KeptEntry(int seat, std::uint8_t id) const {
        if (seat < 0 || seat >= seats_ || !id) return std::nullopt;
        for (const auto& k : kept_[static_cast<std::size_t>(seat)])
            if (k.id == id) return k;
        return std::nullopt;
    }
    bool KeepsGun(int seat, std::int64_t item) const {
        if (seat < 0 || seat >= seats_ || !IsGunItem(item)) return false;
        const auto& kept = kept_[static_cast<std::size_t>(seat)];
        return std::any_of(kept.begin(), kept.end(), [&](const KeptItem& k) { return k.item == item; });
    }
    // Whether the storage would take all of it now.
    bool RoomToKeep(int seat, std::int64_t item, int count) const {
        return seat >= 0 && seat < seats_ && CanKeep(kept_[static_cast<std::size_t>(seat)], item, count);
    }
    // A cell of the seat's own bag into its storage (ORGANIZE's MOVE TO STORAGE), a gun with its rounds and levels as the owner's
    // record has them. Empty when the seat is not shopping, there is no room, or the storage has that gun already.
    std::optional<std::uint8_t> Keep(int seat, std::int64_t item, int count, std::uint32_t levels0 = 0, std::uint32_t levels1 = 0) {
        if (!run_ || seat < 0 || seat >= seats_) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return std::nullopt;
        KeptItem add{0, item, count};
        if (IsGunItem(item)) {
            const auto gun = RunGun(item);
            add.levels0 = levels0;
            add.levels1 = levels1;
            add.steps = gun ? std::clamp(gun->level - 1, 0, 60) : 0;
        }
        std::uint8_t id = 0;
        if (!KeepIn(kept_[static_cast<std::size_t>(seat)], add, &id)) return std::nullopt;
        return id;
    }
    // `count` of an entry (a gun: the gun) to the seat's bag: its grant, pending as a purchase's is. The entry stays until the
    // delivery is acknowledged (AcknowledgeGrants), so one that cannot finish (DropKeptTake) leaves it as it was.
    std::optional<GrantBatch> TakeKept(int seat, std::uint8_t id, int count) {
        const auto entry = KeptEntry(seat, id);
        if (!run_ || !entry) return std::nullopt;
        const bool gun = IsGunItem(entry->item);
        if (count <= 0 || (gun ? count != 1 : count > entry->count)) return std::nullopt;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (state.pending || state.lastRevision == UINT32_MAX) return std::nullopt;
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok() || !run_->CanShop()) return std::nullopt;
        state.pending = GrantBatch{++state.lastRevision, {rm::ItemGrant{entry->item, count, "own_storage"}}};
        state.rewardSettlementEligible = false;
        state.takingId = id;
        state.takingCount = count;
        return state.pending;
    }
    bool DropKeptTake(int seat, std::uint32_t revision) {
        if (seat < 0 || seat >= seats_ || !revision) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (!state.pending || state.pending->revision != revision || !state.takingId) return false;
        state.takingId = 0;
        state.lastAcknowledged = revision;
        state.pending.reset();
        return true;
    }
    // An entry sold from the storage, as Sell pays one out of the bag.
    std::optional<std::int64_t> SellKept(int seat, std::uint8_t id) {
        const auto entry = KeptEntry(seat, id);
        if (!entry || grants_[static_cast<std::size_t>(seat)].takingId) return std::nullopt;
        const auto paid = Sell(seat, entry->item, entry->count);
        if (!paid) return std::nullopt;
        auto& kept = kept_[static_cast<std::size_t>(seat)];
        kept.erase(std::find_if(kept.begin(), kept.end(), [&](const KeptItem& k) { return k.id == id; }));
        return paid;
    }
    // A shop purchase with no room in the bag, straight into the storage (as solo's): its batch closed.
    bool KeepShopGrants(int seat, std::uint32_t revision) {
        if (!run_ || seat < 0 || seat >= seats_ || !revision) return false;
        auto& state = grants_[static_cast<std::size_t>(seat)];
        if (!state.pending || state.pending->revision != revision || state.pending->items.size() != 1 ||
            state.pending->items.front().source != "shop") return false;
        const auto& item = state.pending->items.front();
        if (!KeepIn(kept_[static_cast<std::size_t>(seat)], KeptGrant(item, item.count))) return false;
        state.lastAcknowledged = revision;
        state.pending.reset();
        state.rewardSettlementEligible = false;
        return true;
    }

private:
    // A firearm of RE5's weapon group (its grenades are consumables).
    static bool IsGunItem(std::int64_t item) { return item > 0 && (item >> 8) == 1 && !ShopConsumable(item); }
    static bool CanKeep(const std::vector<KeptItem>& list, std::int64_t item, int count) {
        const auto held = std::find_if(list.begin(), list.end(), [&](const KeptItem& k) { return k.item == item; });
        if (IsGunItem(item))
            return held == list.end() && count >= 0 && count <= kFullGun && list.size() < kKeptSlots &&
                   static_cast<std::size_t>(std::count_if(list.begin(), list.end(), [](const KeptItem& k) { return IsGunItem(k.item); })) < kKeptGuns;
        if (!ShopConsumable(item) || count <= 0 || count > online_inventory::kMaxCount) return false;
        return held == list.end() ? list.size() < kKeptSlots : count <= online_inventory::kMaxCount - held->count;
    }
    // Into a storage: joined to its kind's entry, else one of its own. False (nothing changed) when it has no room.
    bool KeepIn(std::vector<KeptItem>& list, KeptItem add, std::uint8_t* id = nullptr) {
        if (!CanKeep(list, add.item, add.count) || add.steps < 0 || add.steps > 60) return false;
        auto held = std::find_if(list.begin(), list.end(), [&](const KeptItem& k) { return k.item == add.item; });
        if (held != list.end()) {
            held->count += add.count;
        } else {
            add.id = NextBoxId();
            if (!IsGunItem(add.item)) add.levels0 = add.levels1 = 0, add.steps = 0;
            list.push_back(add);
            held = std::prev(list.end());
        }
        if (id) *id = held->id;
        return true;
    }
    // `count` of a grant that had no room, as the storage keeps it: a gun never made yet, its magazine full.
    static KeptItem KeptGrant(const rm::ItemGrant& grant, int count) { return {0, grant.game_item, IsGunItem(grant.game_item) ? kFullGun : count}; }
    // The active seat's gun of that item, as the run holds it.
    std::optional<rm::WeaponInstance> RunGun(std::int64_t item) const {
        for (const auto& w : run_->state().weapons) {
            const auto* base = content_->FindWeapon(w.base_id);
            if (base && base->game_item == item) return w;
        }
        return std::nullopt;
    }

    rm::Status RecordRouteVote(int seat, std::size_t choice) {
        const auto& state = run_->state();
        // At a stop, and while its picks are made, the route ahead is not voted on yet (its choices are the next layer's).
        if (state.phase == rm::Phase::Stop || state.stop_pick)
            return rm::Status::Error(rm::ErrorCode::WrongPhase, "route votes are not open at a stop");
        const bool early = (state.phase == rm::Phase::Shop || state.phase == rm::Phase::RewardSelection) &&
            state.seat_status[static_cast<std::size_t>(seat)].shop_done && !state.route_choices.empty();
        if ((!early && state.phase != rm::Phase::RouteSelection) || state.route_chosen)
            return rm::Status::Error(rm::ErrorCode::WrongPhase, "route votes are not open");
        if (choice >= run_->RouteChoices().size() || choice > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            return rm::Status::Error(rm::ErrorCode::InvalidIndex, "no route at that index");
        auto& vote = routeVotes_[static_cast<std::size_t>(seat)];
        if (vote >= 0) return rm::Status::Error(rm::ErrorCode::AlreadyChosen, "this player already voted");
        vote = static_cast<int>(choice);
        const int resolved = rm::ResolveRouteVote(std::span<const int>(routeVotes_.data(), static_cast<std::size_t>(seats_)));
        if (resolved < 0) return rm::Status::Success();
        const auto status = run_->ChooseRoute(static_cast<std::size_t>(resolved));
        if (!status.ok()) routeVotes_.fill(-1); // as in the local adapter: vote again if core refuses
        else if (run_->phase() == rm::Phase::Stop) {
            // A "?" stop (2026-12-09): no travel yet; its vote opens, and the route is voted on again after it.
            stopRouteVotes_ = routeVotes_;
            stopResolvedRoute_ = resolved;  // a fight's choice goes on there (SettleStop)
            routeVotes_.fill(-1);
            stopVote_.Open(static_cast<std::uint32_t>(run_->state().stops_met.size()));
            holds_ = {};
        } else resolvedRouteVote_ = resolved;
        return status;
    }

    static bool StopSource(const std::string& source) { return source.rfind("stop", 0) == 0; }

    // A seat's vote at the stop (the active seat is `seat`); both in, the stop is settled once.
    rm::Status RecordStopVote(int seat, std::size_t choice, bool holds) {
        const rm::StopDef* stop = run_->CurrentStop();
        if (run_->phase() != rm::Phase::Stop || !stop)
            return rm::Status::Error(rm::ErrorCode::WrongPhase, "no stop is open");
        const auto serial = static_cast<std::uint32_t>(run_->state().stops_met.size());
        stopVote_.Open(serial);
        const bool allowed = choice < stop->choices.size() && run_->StopChoiceOpen(choice, holds) &&
                             !online_stops::SharedPurseLoan(stop->choices[choice], run_->state().own_wallets);
        const auto refusal = stopVote_.Record(seat, serial, choice > 255 ? 256 : static_cast<int>(choice),
                                              static_cast<int>(stop->choices.size()), allowed);
        if (refusal != online_stops::Refusal::None) {
            const auto code = refusal == online_stops::Refusal::AlreadyVoted || refusal == online_stops::Refusal::Settled ? rm::ErrorCode::AlreadyChosen
                            : refusal == online_stops::Refusal::NoSuchChoice ? rm::ErrorCode::InvalidIndex
                            : refusal == online_stops::Refusal::ChoiceClosed ? rm::ErrorCode::NotEligible : rm::ErrorCode::WrongPhase;
            return rm::Status::Error(code, online_stops::RefusalText(refusal));
        }
        holds_[static_cast<std::size_t>(seat)] = holds;
        const auto resolved = stopVote_.Resolved();
        if (!resolved) return rm::Status::Success();
        return SettleStop(*stop, *resolved);
    }

    rm::Status SettleStop(const rm::StopDef& stop, int resolved) {
        const rm::StopChoice& choice = stop.choices[static_cast<std::size_t>(resolved)];
        const int giver = online_stops::Giver(stopVote_.Votes(), resolved, holds_);
        StopRecord record;
        record.id = stop.id;
        record.index = CurrentStopIndex();
        record.choice = resolved;
        record.votes = stopVote_.Votes();
        record.drawn = stopVote_.Drawn();
        std::array<std::vector<std::string>, kMaxSeats> before;
        for (int s = 0; s < seats_; ++s) {
            rm::SeatScope scope(*run_, s);
            for (const auto& [id, stacks] : run_->state().perks) before[static_cast<std::size_t>(s)].push_back(id);
        }
        const auto status = run_->ChooseStop(static_cast<std::size_t>(resolved), choice.needs_item < 0 || giver >= 0);
        if (!status.ok()) {
            stopVote_.Unsettle();  // as a route the core refuses: both vote again
            return status;
        }
        const auto& state = run_->state();
        record.won = state.stop_won;
        record.serial = state.stop_serial;
        record.result = state.stop_result;
        record.split = online_stops::Describe(online_stops::Split(choice, record.won ? choice.win : choice.lose));
        for (const auto& r : run_->ConsumeStopRequests()) {
            if (r.kind == "hurt") record.hurt = std::max(record.hurt, r.fraction);
            else if (r.kind == "ammo_all" || r.kind == "ammo_in_hand") record.ammo = r.kind;
            else if (r.kind == "take_item") {
                record.takeItem = r.game_item;
                record.giver = giver;
            }
        }
        for (int s = 0; s < seats_; ++s) {
            rm::SeatScope scope(*run_, s);
            if (!scope.ok()) continue;
            for (const auto& h : run_->ConsumeHealRequests()) record.heal[static_cast<std::size_t>(s)] += h.fraction_of_max;
            auto& gained = record.gained[static_cast<std::size_t>(s)];
            for (const auto& [id, stacks] : run_->state().perks) {
                const auto& had = before[static_cast<std::size_t>(s)];
                if (std::find(had.begin(), had.end(), id) != had.end()) continue;
                const auto* def = content_->FindPerk(id);
                gained.push_back(def ? def->name : id);
            }
            record.items[static_cast<std::size_t>(s)] = QueueSeatGrants(s);
        }
        // A fight (2026-12-20, the Online: Next Moves workshop: "Fight stops online load their fight for both"): the stop's
        // own node is the next arena (core ChooseStop chose its route), so the route the players voted for to reach the stop
        // goes on as chosen, to the fight's map (PlannedMapKey: the stop's own, or a named one as Chela's Dream's The Mines).
        record.fight = state.stop_next.fight;
        if (!record.fight.empty() && run_->phase() == rm::Phase::RouteSelection && state.route_chosen) resolvedRouteVote_ = stopResolvedRoute_;
        lastStop_ = std::move(record);
        return rm::Status::Success();
    }

    // The active seat's pick after the stop (its own offer), or from the Signal Flare's crate after its reward (2026-12-22,
    // card E: RunState::crate_picking, the core's NextPickOrShop).
    rm::Status PickAtStop(int seat, std::size_t choice) {
        // The Nightmare's run-only perks after the reward as the crate's (NIGHTMARE online, 2026-12-23).
        const bool crate = PickAfterReward(run_->state());
        if ((!run_->state().stop_pick && !crate) || run_->phase() != rm::Phase::RewardSelection)
            return rm::Status::Error(rm::ErrorCode::WrongPhase, "no pick after a stop is open");
        const auto status = run_->ChooseReward(choice);
        if (status.ok()) {
            KeepTakeHeals(seat);
            const std::size_t queued = QueueSeatGrants(seat);
            if (lastStop_ && !crate) lastStop_->items[static_cast<std::size_t>(seat)] += queued;
        }
        return status;
    }
    // What a pick's perk heals on taking it (the crate's Field Medkit), kept for the seat's next arena (BeginNextArena), with
    // any other heal still waiting in the seat's run then. Only once such a perk was taken: nothing else changes. In the seat's
    // scope.
    void KeepTakeHeals(int seat) {
        if (seat < 0 || seat >= seats_ || !content_) return;
        const auto& waiting = run_->state().heal_requests;
        if (std::none_of(waiting.begin(), waiting.end(), [&](const rm::HealRequest& h) {
                const rm::PerkDef* p = content_->FindPerk(h.source);
                return p != nullptr && p->heal_on_take > 0.0;
            }))
            return;
        for (auto& h : run_->ConsumeHealRequests()) takeHeals_[static_cast<std::size_t>(seat)].push_back(std::move(h));
    }

    // The seat's items the core gave since (a stop's or its pick's) into its stop queue; how many.
    std::size_t QueueSeatGrants(int seat) {
        rm::SeatScope scope(*run_, seat);
        if (!scope.ok()) return 0;
        std::size_t n = 0;
        for (auto& grant : run_->ConsumeItemGrants()) {
            if (grant.game_item <= 0 || grant.count <= 0) continue;
            if (!StopSource(grant.source)) grant.source = "stop";
            // One delivery is one stack at most (online_inventory::kMaxCount).
            while (grant.count > 0) {
                rm::ItemGrant part = grant;
                part.count = std::min(grant.count, static_cast<int>(online_inventory::kMaxCount));
                grant.count -= part.count;
                stopQueue_[static_cast<std::size_t>(seat)].push_back(std::move(part));
                ++n;
            }
        }
        return n;
    }
    struct Receipt {
        std::uint32_t revision = 0;
        CommandKind kind = CommandKind::ResultsReady;
        std::size_t choice = 0;
        rm::Status status;
        double healFraction = 0;
    };
    struct GrantState {
        std::uint32_t lastRevision = 0;
        std::uint32_t lastAcknowledged = 0;
        std::optional<GrantBatch> pending;
        bool rewardSettlementEligible = false;
        std::uint32_t lastSettlementRevision = 0;
        std::vector<int> lastSettlement;
        std::uint32_t lastRefundRevision = 0;
        std::int64_t lastRefund = 0;
        std::uint32_t lastBoxReturnRevision = 0;
        std::uint8_t takingId = 0;  // the own storage's entry `pending` takes from (TakeKept), and how many
        int takingCount = 0;
    };
    // Takes out of the box on their way to a seat (their places held).
    std::size_t BoxTakesPending() const {
        std::size_t n = 0;
        for (const auto& state : grants_) {
            if (state.pending && std::any_of(state.pending->items.begin(), state.pending->items.end(),
                                             [](const rm::ItemGrant& item) { return item.source == "team_box"; })) ++n;
        }
        return n;
    }
    // An id no entry of the box or of either storage has now, from 1 to 255 in turn.
    std::uint8_t NextBoxId() {
        for (int tries = 0; tries < 255; ++tries) {
            nextBoxId_ = static_cast<std::uint8_t>(nextBoxId_ % 255 + 1);
            const auto has = [&](const auto& list) {
                return std::any_of(list.begin(), list.end(), [&](const auto& entry) { return entry.id == nextBoxId_; });
            };
            if (!has(box_) && std::none_of(kept_.begin(), kept_.end(), has)) return nextBoxId_;
        }
        return nextBoxId_;  // unreachable: at most kBigBoxSlots and four times kKeptSlots entries (fewer than 255)
    }
    std::string UnitId(std::uint64_t ticket) const {
        return "online_" + std::to_string(run_->state().arena_index) + "_" + std::to_string(ticket);
    }
    void SettleKillHeals(int seat) {
        const int maximum = health_[seat].second;
        // A perk's heal on taking it (the Signal Flare's Field Medkit, KeepTakeHeals) waits for its player hurt in an arena (health
        // is seen only in a live one: ObserveHealth), as solo's ApplyHeals keeps it; then it is priced as a kill's heal and each
        // PC heals its own player (ServiceOnlineHeals). A kill's is now or never: the owner's PC lets go of what it hears at full
        // health (OwnerHeals::LetGoCombatAtFull).
        // Hurt for a second: the partner's PC raising its player's maximum (the Field Medkit's own, a melee kill's) shows
        // here a moment as health under it, until that PC's filled room is heard (the heal would be let go there at full).
        auto& waiting = takeHeals_[static_cast<std::size_t>(seat)];
        const auto at = static_cast<std::size_t>(seat);
        if (!waiting.empty() && hurtSince_[at] >= 0.0 && seenAt_[at] - hurtSince_[at] >= kWaitingHealHurtFor)
            unpricedKillHeals_[seat].push_back(std::exchange(waiting, {}));
        if (maximum <= 0 || unpricedKillHeals_[seat].empty()) return;
        for (const auto& kill : unpricedKillHeals_[seat]) {
            int amount = 0;
            for (const auto& request : kill) {
                if (std::isfinite(request.fraction_of_max) && request.fraction_of_max > 0)
                    amount = std::min(maximum, amount + static_cast<int>(std::lround(
                        std::min(1.0, request.fraction_of_max) * maximum)));
            }
            earnedHealHp_[seat] += static_cast<std::uint32_t>(amount);
        }
        unpricedKillHeals_[seat].clear();
    }
    online_stops::StopVote stopVote_;
    std::optional<StopRecord> lastStop_;
    std::array<int, kMaxSeats> stopRouteVotes_{-1, -1, -1, -1};
    int stopResolvedRoute_ = -1;  // the route the votes went to when it led to the stop (a fight goes on there)
    bool timeUp_ = false;         // EndOnTime: the next FinishArena ends a timed fight on its time
    std::uint64_t breakInTicket_ = 0;  // the arena's big one breaking in (the director's request)...
    bool hunterIn_ = false;            // ... spawned
    std::array<bool, kMaxSeats> holds_{};
    std::array<std::vector<rm::ItemGrant>, kMaxSeats> stopQueue_;
    std::array<std::vector<std::vector<rm::HealRequest>>, kMaxSeats> unpricedKillHeals_;
    std::array<std::vector<rm::ItemGrant>, kMaxSeats> killGrants_;  // each seat's kills' items not taken yet (TakeKillGrants)
    std::array<std::vector<rm::ItemGrant>, kMaxSeats> arenaGifts_;  // each seat's gift at this arena's start (TakeArenaGifts)
    bool giftArena_ = false;  // this arena brought the gift (the heartbeat's stop block)
    bool dropArena_ = false;  // ... a stop's supply drop
    // The Signal Flare (online_flare.h): someone in the hold's ring (NoteRing), the crate's statue on the host's PC, the Majini
    // blinded at the start; each player's heal on taking a perk, for their next arena (KeepTakeHeals).
    bool ringIn_ = false;
    online_flare::Crate flareCrate_ = online_flare::Crate::Coming;
    int flareBlinded_ = 0;
    std::array<std::vector<rm::HealRequest>, kMaxSeats> takeHeals_;
    std::array<std::uint32_t, kMaxSeats> earnedHealHp_{};
    std::shared_ptr<const rm::Content> content_;
    rm::Profile profile_;  // copy, with no persistence sink
    rm::Capabilities capabilities_;
    std::optional<std::unordered_set<std::string>> allowedClasses_;
    std::optional<std::vector<int>> arenaPool_;
    std::array<std::optional<rm::OnlineSeatContext>, kMaxSeats> seatContexts_{};
    std::unique_ptr<rm::RunController> run_;
    std::array<std::pair<int, int>, kMaxSeats> health_{};
    std::array<double, kMaxSeats> hurtSince_{-1.0, -1.0, -1.0, -1.0};  // each seat seen hurt since (ObserveHealth's clock), -1 not hurt
    std::array<double, kMaxSeats> seenAt_{};               // ... and its health last seen
    static constexpr double kWaitingHealHurtFor = 1.0;
    std::array<cursetoll::Expected, kMaxSeats> tolls_{};  // what Frailty is about to take from each
    struct PendingChest {
        unsigned site = 0;
        std::uint32_t count = 0;
        std::int64_t sale = 0;
        int number = 0;
        std::int64_t item = 0;
    };
    std::array<PendingChest, kMaxSeats> pendingChests_{};
    std::uint64_t openedChests_ = 0;
    std::unordered_set<std::uint64_t> pending_;
    std::unordered_map<std::uint64_t, std::string> live_;
    std::array<Receipt, kMaxSeats> receipts_{};
    std::array<bool, kMaxSeats> resultsReady_{};
    std::array<bool, kMaxSeats> seatBought_{};  // SeatBought: a purchase of the seat's went through this run
    std::array<int, kMaxSeats> routeVotes_{-1, -1, -1, -1};
    int resolvedRouteVote_ = -1;
    std::array<GrantState, kMaxSeats> grants_{};
    std::vector<BoxItem> box_;
    std::array<std::vector<KeptItem>, kMaxSeats> kept_;  // each player's own storage
    std::uint8_t nextBoxId_ = 0;
    bool champions_ = false;
    std::optional<rm::EconomyConfig::Champions::Class> bossChampion_;  // SetBossChampion
    // A class the director may make: the allowlist's, and the boss champion's (the boss probe: its preload loads it on
    // both machines, and seeing it there is the probe's test).
    bool Allowed(const std::string& cls) const {
        return !allowedClasses_ || allowedClasses_->count(cls) || (bossChampion_ && cls == bossChampion_->unit_class) || BossClass(cls);
    }
    // A boss's phase adds an online arena cannot play leave its director (2026-12-11, the two Weskers): one
    // online_bosses::PhaseAddOnline refuses, or a class outside the allowlist (one neither PC's director makes online) that is
    // no boss of the run's (Uroboros Mkono as Wesker's add since 2026-12-22: online_bosses::BossAdd). The director drops an
    // add wave's unavailable class (Director::Unavailable), so the phases call the rest.
    void LeaveOutBossAdds(rm::RunController& run) const {
        if (!run.DirectorActive() || !run.director()->map().boss || run.Champion() != nullptr) return;
        for (const auto& phase : run.director()->map().boss->phases)
            for (const auto& add : phase.adds)
                if (!online_bosses::PhaseAddOnline(add.unit_class) ||
                    (allowedClasses_ && !allowedClasses_->count(add.unit_class) && !BossClass(add.unit_class)))
                    run.DirectorClassUnavailable(add.unit_class);
    }
    int startAt_ = 0;       // SetStartAt: the arena the run opens at (0: its first)
    int startStage_ = -1;   // and its boss's stage
    bool startNightmare_ = false;  // and as its Nightmare
    std::string daily_;     // SetDaily: DAILY FOR TWO's day (empty: a normal run)
    // Real bosses online (SetBosses): their own classes and the champion fight a boss arena falls back to.
    std::vector<int> bossStages_;
    bool BossClass(const std::string& cls) const {
        if (bossStages_.empty()) return false;
        if (cls == online_bosses::kFallbackChampion || cls == online_bosses::kFallbackAdd) return true;
        for (const int stage : bossStages_) {
            const rm::MapDef* map = content_->FindMapByStage(stage);
            if (map && map->boss && map->boss->unit_class == cls) return true;
        }
        return false;
    }
    bool elites_ = false;  // SetElites
    bool stopDropsWork_ = true;  // SetStopDropsWork
    rm::StringSet installedEnemyMods_;  // SetInstalledEnemyMods
    rm::MapEdits mapEdits_;             // SetMapEdits
    bool nemesisTest_ = false;          // SetNemesisTest
    rm::StringSet bingoParts_;  // SetProjectBingo
    bool bingoTest_ = false;    // SetProjectBingoTest
    rm::StringSet bingoReady_;  // SetBingoReady
    bool ownWallets_ = false;  // SetOwnWallets
    std::array<std::uint8_t, kMaxSeats> gifts_{};  // Gifts
    int seats_ = 2;  // Seats
    void SetSeats(int seats) {
        seats_ = std::clamp(seats, 2, kMaxSeats);
        stopVote_.SetSeats(seats_);
    }
    // What the run's "?" stops may field (rm::RunControllerOptions::online_limits, 2026-12-20): the allowlist (with the boss
    // probe's boss), an empty list without one. Their maps: the run's arena pool (RunController::SetArenaPool, the pool or
    // the one stage).
    rm::OnlineLimits Limits() const {
        rm::OnlineLimits limits;
        if (allowedClasses_) {
            limits.classes.assign(allowedClasses_->begin(), allowedClasses_->end());
            if (bossChampion_) limits.classes.push_back(bossChampion_->unit_class);
            std::sort(limits.classes.begin(), limits.classes.end());
        }
        return limits;
    }
    std::pair<int, int> championHealth_{};  // the champion's health and its most, as the host last read them
    std::array<std::string, kMaxSeats> observedWeapons_{};
    double arenaStartedAt_ = 0.0;
    double lastCompletedAt_ = 0.0;
    bool cut_ = false;  // CutArena: the next FinishArena is END THIS ARENA's
    int finishedArena_ = 0;  // FinishedArenaResult: the run's number of the arena FinishArena ended (0: none since it began)
    bool resumedCleared_ = false, resultTaken_ = false;  // ResumedCleared
    std::uint32_t clearedBudget_ = 0;
    int initialStage_ = -1;
    std::uint8_t arenaLook_ = 0;  // ArenaLook
    void TakeLook() { arenaLook_ = scenelook::CodeOf(run_->content().economy().map_looks, run_->PlannedLook()); }
    bool startupCompensated_ = false;
    bool directorTicked_ = false;
};

// M11b B9, CONTINUE ONLINE RUN: the enemy budget a saved run's next arena opens with on `loaded`, as a session made the
// bridge's way opens it (the host publishes it before the two selections meet). `pool`: the online map pool (empty: none).
// Empty when the save cannot go on there. A save made as its arena was won (SaveCleared) opens with that arena's own again,
// and `*cleared` says so.
inline std::optional<std::uint32_t> ResumedArenaBudget(std::shared_ptr<const rm::Content> content, rm::Profile profile,
                                                       rm::Capabilities caps, std::vector<int> pool,
                                                       const std::vector<std::string>& classes, bool champions,
                                                       std::string_view saved, int loaded, double now, bool elites = false,
                                                       std::optional<rm::EconomyConfig::Champions::Class> bossChampion = std::nullopt,
                                                       std::vector<int> bossStages = {}, bool* cleared = nullptr,
                                                       rm::StringSet bingo = {}) {
    HostSession scratch(std::move(content), std::move(profile), std::move(caps));
    scratch.SetProjectBingo(std::move(bingo));  // a saved arena of Project Bingo's opens as it was planned (desk project-bingo-online)
    if ((!pool.empty() && !scratch.SetArenaPool(std::move(pool)).ok()) || !scratch.AllowOnlyClasses(classes).ok() ||
        !scratch.SetChampions(champions).ok() || !scratch.SetBossChampion(std::move(bossChampion)).ok() ||
        !scratch.SetBosses(std::move(bossStages)).ok() || !scratch.SetElites(elites).ok() || !scratch.Resume(saved, now, loaded).ok() ||
        scratch.OpeningBudget() == 0)
        return std::nullopt;
    if (cleared) *cleared = scratch.ResumedCleared();
    return scratch.OpeningBudget();
}

}  // namespace rmre5::online_run
