#include "rm/run_controller.h"
#include "rm/team_cost.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <utility>

#include "rm/fan_maps.h"
#include "rm/map_looks.h"
#include "rm/missions.h"
#include "rm/rosters.h"
#include "rm/run_resume.h"
#include "rm/score.h"
#include "rm/style.h"
#include "rm/stops.h"
#include "rm/supply_gifts.h"

namespace rm {
namespace {

std::string RunIdFor(std::int64_t number) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "run_%04lld", static_cast<long long>(number));
    return buf;
}

std::string ArenaTx(int arena, std::string_view what) {
    return "a" + std::to_string(arena) + ":" + std::string(what);
}

std::int64_t RoundAmount(double v) { return std::max<std::int64_t>(0, static_cast<std::int64_t>(std::llround(v))); }

const std::optional<ActiveRunCheckpoint> kNoCheckpoint;

}  // namespace

std::string_view UnlockKindName(UnlockKind k) {
    switch (k) {
        case UnlockKind::Character: return "character";
        case UnlockKind::Perk: return "perk";
        case UnlockKind::Weapon: return "weapon";
        case UnlockKind::Album: return "album";
        case UnlockKind::Voice: return "voice";
    }
    return "character";
}

std::string_view PhaseName(Phase p) {
    switch (p) {
        case Phase::Idle: return "idle";
        case Phase::ArenaActive: return "arena_active";
        case Phase::ArenaResults: return "arena_results";
        case Phase::RewardSelection: return "reward_selection";
        case Phase::Shop: return "shop";
        case Phase::RouteSelection: return "route_selection";
        case Phase::RunComplete: return "run_complete";
        case Phase::RunFailed: return "run_failed";
        case Phase::Stop: return "stop";
    }
    return "idle";
}

RunController::RunController(std::shared_ptr<const Content> content, Profile profile, RunControllerOptions options)
    : content_(std::move(content)),
      profile_(std::move(profile)),
      caps_(std::move(options.capabilities)),
      sink_(options.sink),
      store_(options.store),
      damage_sample_every_(options.damage_sample_every),
      bosses_(options.bosses),
      champions_(options.champions),
      boss_champion_(options.boss_champion ? std::make_shared<const EconomyConfig::Champions::Class>(*options.boss_champion) : nullptr),
      boss_stages_(options.boss_stages),
      elites_(options.elites),
      own_wallets_(options.own_wallets),
      wallet_players_(std::clamp(options.wallet_players, 1, 4)),
      break_ins_(options.break_ins),
      named_guns_(options.named_guns),
      online_run_(options.online),
      online_limits_(std::move(options.online_limits)) {
    if (content_ == nullptr) throw std::invalid_argument("RunController requires loaded content");
    // "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next"): only the stops whose every choice
    // works between two machines, each its online version (2026-12-20, the Online: Next Moves workshop, E1 and E2), their
    // fights within what the online run may field.
    if (online_run_)
        online_stops_ = std::make_shared<const StopsConfig>(OnlineStops(*content_, content_->stops(), &stops_left_out_, &online_limits_));
    // Challenges added after a profile was written, or met by an older build, unlock on load.
    if (!EvaluateCharacterUnlocks().empty()) (void)SaveProfile("character_unlocks");
}

void RunController::SetCapabilities(Capabilities caps) { caps_ = std::move(caps); }

const OnlineSeatContext* RunController::OnlineContext(int seat) const {
    if (seat < 0 || static_cast<std::size_t>(seat) >= online_seats_.size()) return nullptr;
    const auto& context = online_seats_[static_cast<std::size_t>(seat)];
    return context ? &*context : nullptr;
}

Status RunController::SetOnlineSeatContext(int seat, OnlineSeatContext context) {
    if (store_ != nullptr || run_.active)
        return Status::Error(ErrorCode::NotEligible, "online seat context requires an inactive in-memory controller");
    if (seat < 0 || static_cast<std::size_t>(seat) >= online_seats_.size() || seat >= content_->economy().coop.max_players)
        return Status::Error(ErrorCode::InvalidIndex, "invalid online seat");
    for (const auto& id : context.unlocked_perks)
        if (!content_->FindPerk(id)) return Status::Error(ErrorCode::UnknownId, "unknown unlocked perk '" + id + "'");
    for (const auto& id : context.unlocked_weapons)
        if (!content_->FindWeapon(id)) return Status::Error(ErrorCode::UnknownId, "unknown unlocked weapon '" + id + "'");
    for (const auto& id : context.placeable_weapons)
        if (!content_->FindWeapon(id)) return Status::Error(ErrorCode::UnknownId, "unknown placeable weapon '" + id + "'");
    online_seats_[static_cast<std::size_t>(seat)] = std::move(context);
    return Status::Success();
}

// ---- events / helpers ---------------------------------------------------------------------

Event RunController::MakeEvent(EventType type, EventLevel level) const {
    Event e;
    e.type = type;
    e.level = level;
    if (run_.active) {
        e.run_id = run_.run_id;
        e.arena = run_.arena_index;
        if (!run_.seats.empty()) e.Add("seat", run_.active_seat);
    }
    return e;
}

void RunController::Emit(Event event) const {
    if (sink_ != nullptr) sink_->OnEvent(event);
}

void RunController::EmitError(std::string_view operation, const Status& status) const {
    Event e = MakeEvent(EventType::Error, EventLevel::Error);
    e.Add("operation", operation).Add("code", ErrorCodeName(status.code)).Add("message", status.message);
    Emit(std::move(e));
}

Status RunController::Fail(std::string_view operation, ErrorCode code, std::string message) const {
    Status s = Status::Error(code, std::move(message));
    EmitError(operation, s);
    return s;
}

Status RunController::SaveProfile(std::string_view reason) {
    if (store_ == nullptr) return Status::Success();
    // The seal (the Cheaters workshop, 2026-12-17): each save counts one more; the adapter keeps the highest one written.
    ++profile_.seal_serial;
    for (const Status& failed : store_->PumpBackground()) EmitError("profile_save:background", failed);
    // A purchase rolls back when its save fails, so it waits for the file (a Credits crate opened, a drop scrapped, a pose
    // bought: rm/crates.h); the rest (a run's saves, in the middle of play) go to the store's worker when it has one.
    const bool wait = reason == "unlock" || reason == "crate" || reason == "crate_scrap" || reason == "pose";
    Status s = wait ? store_->Save(profile_) : store_->SaveInBackground(profile_);
    if (!s.ok()) EmitError(std::string("profile_save:") + std::string(reason), s);
    return s;
}

bool RunController::DropFromOutbox(std::string_view record) {
    auto& outbox = profile_.leaderboard_outbox;
    const auto it = std::find(outbox.begin(), outbox.end(), record);
    if (it == outbox.end()) return false;
    outbox.erase(it);
    (void)SaveProfile("leaderboard");
    return true;
}

const CharacterDef* RunController::Character() const {
    // During a run the skin's overrides apply (weapons, passive, skill pool).
    return run_.active ? &run_.character : content_->FindCharacter(run_.character_id);
}

const RouteDef* RunController::Route() const { return content_->FindRoute(run_.route_id); }

ArenaMetrics* RunController::CurrentArena() { return run_.arenas.empty() ? nullptr : &run_.arenas.back(); }

void RunController::PauseArenaClock(double seconds) {
    if (!run_.active || run_.phase != Phase::ArenaActive || !(seconds > 0.0) || seconds > 3600.0) return;
    if (ArenaMetrics* a = CurrentArena()) {
        a->start_time += seconds;
        a->style_gauge_at += seconds;  // a style stage's gauge does not drain while the game is paused either
    }
}

namespace {
// A pause from `from`, `seconds` long (RunController::PauseClocks): a time still ahead when it began moves on by it (one
// already past stays past: a ready special stays ready); a moment a window looks back to moves on by it too, so the window
// does not run out over it.
struct PauseShift {
    double from = 0.0;
    double seconds = 0.0;
    void Ahead(double& t) const {
        if (t > from) t += seconds;
    }
    void Since(double& t) const { t += seconds; }
    void Use(SpecialUse& u) const {
        Ahead(u.ready_at);
        Ahead(u.active_until);
        Ahead(u.charge_at);  // a "charges" skill's next charge
        Ahead(u.encore_until);  // a free second use's window
        if (u.last_kill_at >= 0.0) Since(u.last_kill_at);  // a streak skill's window
    }
    void Mission(MissionState& m) const {
        if (m.ends > from) {
            m.ends += seconds;
            m.started += seconds;  // its length (the card's bar) stays its own
        }
        Since(m.last_kill);
        Since(m.done_at);
        Since(m.failed_at);
        for (double& t : m.seat_at) Since(t);  // In Step's kills, High Five's taunts
    }
};

// A "charges" skill's charges at `now` (SkillCharge: Battle Suit Jill's slide): one back each `seconds`, one at a time, from
// its clock (SpecialUse::charge_at); `next_at` when the next one is back then (-1: full).
int TimedCharges(const SpecialUse& u, const SkillCharge& c, double now, double* next_at) {
    const int most = c.Most();
    const double step = std::max(0.1, c.seconds);
    int charges = std::clamp(u.charges, 0, most);
    double at = u.charge_at;
    if (c.all_back && charges < most && at >= 0.0 && now + 1e-9 >= at) charges = most;  // every one back at once
    while (charges < most && at >= 0.0 && now + 1e-9 >= at) {
        ++charges;
        at = charges < most ? at + step : -1.0;
    }
    if (charges >= most) at = -1.0;
    if (next_at != nullptr) *next_at = at;
    return charges;
}
void SettleTimedCharges(SpecialUse& u, const SkillCharge& c, double now) {
    double at = -1.0;
    u.charges = TimedCharges(u, c, now, &at);
    u.charge_at = at;
}
}  // namespace

void RunController::PauseClocks(double now, double seconds) {
    if (!run_.active || run_.phase != Phase::ArenaActive || !(seconds > 0.0) || seconds > 3600.0 || !std::isfinite(now)) return;
    PauseArenaClock(seconds);
    const PauseShift p{now - seconds, seconds};
    // A "charges" special's charges back before the pause began are counted first: its next one's time is then still
    // ahead, and the pause moves it on (a time already past would not move, and the charge after it would come in the pause).
    ForEachSeat([&](int) {
        for (int slot = 0; slot < kSpecialSlots; ++slot) {
            const SkillCharge c = MoveCharge(slot);
            if (c.kind == "charges") SettleTimedCharges(run_.specials[static_cast<std::size_t>(slot)], c, p.from);
        }
    });
    if (ArenaMetrics* a = CurrentArena()) {
        p.Since(a->last_kill_time);  // the chain's window
        for (double& t : a->seat_taunt_at) p.Since(t);  // a taunt's cooldown
        for (double& t : a->seat_last_hit) p.Since(t);  // the clean streaks
        for (MissionState& m : a->missions) p.Mission(m);
        p.Mission(a->bonus);
        if (a->bonus_ticked_at >= 0.0) p.Since(a->bonus_ticked_at);  // the pause moved the card already
    }
    ForEachSeat([&](int) {
        p.Ahead(run_.invulnerable_until);
        p.Ahead(run_.damage_buff_until);
        p.Ahead(run_.transformed_until);
        p.Ahead(run_.stacks_held_until);
        if (run_.transform_started_at >= 0.0) p.Since(run_.transform_started_at);  // its longest counts play, not the pause
        p.Ahead(run_.no_reaction_until);
        p.Ahead(run_.execute_until);  // Assassin's Mark
        p.Ahead(run_.execute_most_until);
        p.Ahead(run_.lady_death_until);
        p.Ahead(run_.surge_until);  // G-Virus Surge
        p.Ahead(run_.surge_most_until);
        if (run_.surge_started >= 0.0) p.Since(run_.surge_started);
        for (SpecialUse& u : run_.specials) p.Use(u);
        p.Use(run_.transform_use);
        p.Use(run_.transform_attack_use);
        for (SpecialUse& u : run_.form_uses) p.Use(u);
        for (KillRecord& r : run_.kill_records) p.Since(r.time);
        if (run_.last_melee_time) p.Since(*run_.last_melee_time);
        if (run_.last_cheat_death) p.Since(*run_.last_cheat_death);
    });
}

const ArenaMetrics* RunController::CurrentArena() const {
    return run_.arenas.empty() ? nullptr : &run_.arenas.back();
}

bool RunController::WeaponIdMode() const { return caps_.Has(cap::kWeaponId); }
bool RunController::GunsBesideBase() const { return WeaponIdMode() && !online_run_; }

std::string RunController::NextInstanceId() { return "w" + std::to_string(run_.next_weapon_serial++); }

OfferContext RunController::MakeOfferContext(double rarity_shift) const {
    OfferContext ctx;
    const OnlineSeatContext* online = OnlineContext(run_.active_seat);
    ctx.content = content_.get();
    ctx.character = Character();
    ctx.capabilities = &caps_;
    ctx.unlocked_perks = online ? &online->unlocked_perks : &profile_.unlocked_perks;
    ctx.unlocked_weapons = online ? &online->unlocked_weapons : &profile_.unlocked_weapons;
    ctx.placeable_weapons = online ? &online->placeable_weapons : placeable_weapons_ ? &*placeable_weapons_ : nullptr;
    ctx.owned_weapons = &run_.weapons;
    ctx.owned_perks = &run_.perks;
    ctx.rarity_shift = rarity_shift + run_.character.build.rarity_shift;
    ctx.build = &run_.character.build;
    // A STYLE RUN: its boxes in place of the rewards (no reroll for them) and its guns only from the boxes (the user,
    // 2026-12-01).
    ctx.rewards_ahead = !run_.style && RewardsAfterNextArena();
    ctx.shop_weapons = !run_.style;
    ctx.online = online_run_ || online != nullptr;
    ctx.online_seat = online != nullptr ? run_.active_seat : -1;
    ctx.beside = GunsBesideBase();
    // Named guns (EconomyConfig::Rewards::named): likelier after a boss and a champion. Online (champions_) the champion
    // fights where a boss would be, and a boss that became its champion fight, are a champion's (2026-12-11, the Online: Next
    // Moves workshop: "after a boss half the time, a champion about a third").
    if (named_guns_ && !content_->named_weapons().empty()) {
        const auto& named = content_->economy().rewards.named;
        const bool boss = !run_.results.empty() && run_.results.back().boss;
        // A champion boss: the story boss's chance (pq-named).
        const bool asBoss = ChampionBossNow() && content_->economy().champions.boss.named_as_boss;
        const auto& layers = run_.run_map.layers;
        const auto layer = static_cast<std::size_t>(run_.map_layer);
        const auto node = static_cast<std::size_t>(run_.map_node);
        const bool championFight = online_run_ && (boss_fell_back_ || (champions_ && run_.map_layer >= 0 && run_.map_node >= 0 &&
                                                                       layer < layers.size() && node < layers[layer].size() &&
                                                                       layers[layer][node].champion));
        ctx.named_chance = boss || asBoss ? named.boss : RouteChampionNow() || championFight ? named.champion : named.other;
    }
    // A champion boss's reward is at least its floor (q.cboss "route": "It always gives epic or better").
    if (ChampionBossNow()) {
        if (const std::optional<Rarity> floor = ParseRarity(content_->economy().champions.boss.floor)) ctx.floor = *floor;
    }
    // A Nightmare boss's is too (the answer "perk").
    if (NightmareNow()) {
        if (const std::optional<Rarity> floor = ParseRarity(content_->economy().nightmare.pay.floor); floor && RarityIndex(*floor) > RarityIndex(ctx.floor))
            ctx.floor = *floor;
    }
    // A pack unique only with its mod: online the seat's own PC's packs (the lobby's word; none known: none), solo this PC's.
    ctx.installed_named = online != nullptr ? &online->installed_named : online_run_ ? nullptr : &installed_mod_weapons_;
    // More flash grenades where plagas are common (pq-flash): from the config's threat level. Online too since 2026-12-28 (desk
    // next-things-for-online's "Online: the next batch"): the host's run draws each seat's shop and the chests (plaga forms come
    // online since 2026-12-23), and a flash grenade reaches its player as any shop item or chest's (a consumable online).
    const EconomyConfig::FlashGrenades& flash = content_->economy().flash_grenades;
    if (!flash.item.empty() && flash.from_level > 0 && ArenaThreatLevel() >= flash.from_level) {
        ctx.favoured_item = flash.item;
        ctx.favoured_weight = flash.weight_mult;
    }
    ctx.choices = Ascension().reward_choices;  // Ascension's Slim pickings (the shop ignores it)
    const RouteDef* route = Route();
    ctx.reward_mult = RewardMult(route) * run_.character.build.supplies_mult;
    // M10: what the other players were offered, their shop and their rewards (the user, 2026-11-22: "stores
    // and rewards should be separated for each player"): left out while anything else is left.
    offer_avoid_.clear();
    for (std::size_t i = 0; i < run_.seats.size(); ++i) {
        if (static_cast<int>(i) == run_.active_seat) continue;
        const PlayerSeat& other = run_.seats[i];
        for (const ShopOffer& o : other.shop_offers) {
            if (o.kind == ShopOfferKind::Weapon) offer_avoid_.insert("weapon:" + o.weapon.base_id);
            if (o.kind == ShopOfferKind::Perk) offer_avoid_.insert("perk:" + o.perk_id);
            if (o.kind == ShopOfferKind::Item) offer_avoid_.insert("item:" + o.item_id);
        }
        for (const RewardChoice& c : other.reward_offer) {
            if (c.kind == RewardKind::Weapon) offer_avoid_.insert("weapon:" + c.weapon.base_id);
            if (c.kind == RewardKind::Perk) offer_avoid_.insert("perk:" + c.perk_id);
            if (c.kind == RewardKind::Item) offer_avoid_.insert("item:" + c.item_id);
        }
    }
    ctx.avoid = offer_avoid_.empty() ? nullptr : &offer_avoid_;
    return ctx;
}

PerkGateInput RunController::MakeGateInput(CursePolicy curses) const {
    PerkGateInput in;
    const OnlineSeatContext* online = OnlineContext(run_.active_seat);
    in.character = Character();
    in.capabilities = &caps_;
    in.unlocked_perks = online ? &online->unlocked_perks : &profile_.unlocked_perks;
    in.owned = &run_.perks;
    in.curses = curses;
    return in;
}

namespace {
// Local co-op: a seat other than the first gets transaction ids of its own, so the same perk or
// reward pays each seat (the ledger refuses an id twice).
std::string SeatTx(const RunState& run, const std::string& tx) {
    return run.active_seat > 0 ? tx + ":seat" + std::to_string(run.active_seat) : tx;
}

// The Signal Flare's ring with none named (the workshop: "The flare burns in the arena's centre"): the map's chest spot
// nearest the middle of its spawn points across the ground (a spot a statue stands on, so one a player can), else the spawn
// point nearest it. None without points.
std::optional<std::array<double, 3>> MiddleSpot(const MapDef& map) {
    if (map.points.empty()) return std::nullopt;
    double x = 0.0, z = 0.0;
    for (const auto& p : map.points) {
        x += p[0];
        z += p[2];
    }
    x /= static_cast<double>(map.points.size());
    z /= static_cast<double>(map.points.size());
    const auto nearest = [&](const std::vector<std::array<double, 3>>& spots) -> const std::array<double, 3>* {
        const std::array<double, 3>* best = nullptr;
        double bestD = 0.0;
        for (const auto& s : spots) {
            const double d = (s[0] - x) * (s[0] - x) + (s[2] - z) * (s[2] - z);
            if (best == nullptr || d < bestD) {
                best = &s;
                bestD = d;
            }
        }
        return best;
    };
    const std::array<double, 3>* spot = nearest(map.chests);
    if (spot == nullptr) spot = nearest(map.points);
    return *spot;
}

std::string SpotText(const std::optional<std::array<double, 3>>& p) {
    if (!p) return "none";
    char buf[96];
    std::snprintf(buf, sizeof buf, "%.0f,%.0f,%.0f", (*p)[0], (*p)[1], (*p)[2]);
    return buf;
}

int SeatBit(const RunState& run) { return 1 << std::clamp(run.active_seat, 0, 3); }
}  // namespace

bool RunController::CreditSupplies(const std::string& seat_tx, std::int64_t amount, std::string_view reason, bool build_mult) {
    if (build_mult) amount = RoundAmount(static_cast<double>(amount) * run_.character.build.supplies_mult * (1.0 + run_.stats.supplies));
    return amount > 0 && CreditWallet(run_.active_seat, SeatTx(run_, seat_tx), amount, reason);
}

RunController::Wallet RunController::WalletOf(int seat) {
    if (run_.own_wallets && seat != run_.active_seat && seat >= 0 && static_cast<std::size_t>(seat) < run_.seats.size()) {
        PlayerSeat& s = run_.seats[static_cast<std::size_t>(seat)];
        return {s.supplies, s.supplies_earned, s.supplies_spent};
    }
    return {run_.supplies, run_.supplies_earned, run_.supplies_spent};
}

bool RunController::CreditWallet(int seat, const std::string& tx, std::int64_t amount, std::string_view reason) {
    const Wallet w = WalletOf(seat);
    const TxResult r = w.ledger.Credit(tx, amount);
    if (r != TxResult::Applied) {
        EmitError("credit_supplies", Status::Error(ErrorCode::AlreadyApplied,
                                                   tx + ": " + std::string(TxResultName(r))));
        return false;
    }
    w.earned += amount;
    if (run_.phase == Phase::ArenaActive) {
        if (ArenaMetrics* a = CurrentArena()) {
            a->supplies_awarded += amount;
            if (run_.own_wallets) a->seat_supplies[static_cast<std::size_t>(std::clamp(seat, 0, 3))] += amount;
        }
    }
    Event e = MakeEvent(EventType::CurrencyChanged);
    e.Add("currency", "supplies").Add("delta", amount).Add("balance", w.ledger.balance())
        .Add("tx", tx).Add("reason", reason);
    if (run_.own_wallets) e.Add("wallet", seat);
    Emit(std::move(e));
    return true;
}

bool RunController::CreditTeam(const std::string& seat_tx, std::int64_t amount, std::string_view reason, bool build_mult) {
    const int seats = SeatCount();
    if (!run_.own_wallets || seats < 2) return CreditSupplies(seat_tx, amount, reason, build_mult);
    if (build_mult) amount = RoundAmount(static_cast<double>(amount) * run_.character.build.supplies_mult * (1.0 + run_.stats.supplies));
    if (amount <= 0) return false;
    const std::string tx = SeatTx(run_, seat_tx);  // each wallet logs it as its own: the same id twice pays nobody twice
    bool paid = false;
    for (int seat = 0; seat < seats; ++seat) {
        const std::int64_t share = amount / seats + (seat == run_.active_seat ? amount % seats : 0);
        if (share > 0) paid = CreditWallet(seat, tx, share, reason) || paid;
    }
    return paid;
}

std::int64_t RunController::TeamSupplies() const {
    if (!run_.own_wallets) return run_.supplies.balance();
    std::int64_t total = 0;
    for (int seat = 0; seat < SeatCount(); ++seat) total += PurseOf(run_, seat).balance;
    return total;
}

// A change's own id. The count starts again when the run is resumed, and the saved wallets still hold the ids from before it
// ("sold:1"): one of those would refuse the change (a sale took the item and paid nothing).
std::string RunController::NextSupplyTx(std::string_view reason) {
    const auto used = [this](const std::string& tx) {
        const std::string seat_tx = SeatTx(run_, tx);
        for (int seat = 0; seat < std::max(1, SeatCount()); ++seat) {
            const Ledger& wallet = WalletOf(seat).ledger;
            if (wallet.Contains(tx) || wallet.Contains(seat_tx)) return true;
        }
        return false;
    };
    std::string tx;
    do tx = std::string(reason) + ":" + std::to_string(++external_supply_changes_);
    while (used(tx));
    return tx;
}

Status RunController::GiveSupplies(int to, std::int64_t amount) {
    constexpr std::string_view op = "give_supplies";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!run_.own_wallets) return Fail(op, ErrorCode::NotEligible, "the players share one purse");
    if (!CanShop()) return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    const int from = run_.active_seat;
    if (to < 0 || to >= SeatCount() || from == to) return Fail(op, ErrorCode::InvalidIndex, "no such player");
    if (amount <= 0) return Fail(op, ErrorCode::InvalidAmount, "amount must be positive");
    const Wallet giver = WalletOf(from);
    if (giver.ledger.balance() < amount) {
        return Fail(op, ErrorCode::InsufficientFunds, "balance " + std::to_string(giver.ledger.balance()) + ", " + std::to_string(amount) + " to give");
    }
    // Neither earned nor spent: it only changes hands.
    const std::string tx = NextSupplyTx("give:" + std::to_string(from));
    if (giver.ledger.Debit(tx, amount) != TxResult::Applied) return Fail(op, ErrorCode::AlreadyApplied, "refused");
    if (WalletOf(to).ledger.Credit(tx, amount) != TxResult::Applied) {
        giver.ledger.Rollback(tx);
        return Fail(op, ErrorCode::AlreadyApplied, "refused");
    }
    Event e = MakeEvent(EventType::CurrencyChanged);
    e.Add("currency", "supplies").Add("delta", amount).Add("balance", WalletOf(to).ledger.balance()).Add("tx", tx).Add("reason", "give")
        .Add("wallet", to).Add("from", from).Add("from_balance", giver.ledger.balance());
    Emit(std::move(e));
    UpdateCheckpoint();
    return Status::Success();
}

TxResult RunController::DebitSupplies(const std::string& seat_tx, std::int64_t amount, std::string_view reason) {
    return DebitWallet(run_.active_seat, SeatTx(run_, seat_tx), amount, reason);
}

TxResult RunController::DebitWallet(int seat, const std::string& tx, std::int64_t amount, std::string_view reason) {
    const Wallet w = WalletOf(seat);
    const TxResult r = w.ledger.Debit(tx, amount);
    if (r == TxResult::Applied) {
        w.spent += amount;
        Event e = MakeEvent(EventType::CurrencyChanged);
        e.Add("currency", "supplies").Add("delta", -amount).Add("balance", w.ledger.balance())
            .Add("tx", tx).Add("reason", reason);
        if (run_.own_wallets) e.Add("wallet", seat);
        Emit(std::move(e));
    }
    return r;
}

TxResult RunController::DebitTeam(const std::string& seat_tx, std::int64_t amount, std::string_view reason) {
    const int seats = SeatCount();
    if (!run_.own_wallets || seats < 2) return DebitSupplies(seat_tx, amount, reason);
    if (amount <= 0) return TxResult::InvalidAmount;
    if (amount > TeamSupplies()) return TxResult::InsufficientFunds;
    const std::string tx = SeatTx(run_, seat_tx);
    for (int seat = 0; seat < seats; ++seat)
        if (WalletOf(seat).ledger.Contains(tx)) return TxResult::AlreadyApplied;
    const auto share = TeamCostShares(run_, seats, amount, reason == "stop");
    for (int seat = 0; seat < seats; ++seat) {
        if (const std::int64_t pays = share[static_cast<std::size_t>(seat)]; pays > 0) (void)DebitWallet(seat, tx, pays, reason);
    }
    return TxResult::Applied;
}

Status RunController::GrantPerk(std::string_view perk_id, std::string_view source, CursePolicy curses,
                                bool ignore_unlock, bool allow_run_only) {
    const PerkDef* def = content_->FindPerk(perk_id);
    if (def == nullptr) return Status::Error(ErrorCode::UnknownId, "unknown perk '" + std::string(perk_id) + "'");
    PerkGateInput in = MakeGateInput(curses);
    in.ignore_unlock = ignore_unlock;
    // A "?" stop's perk (its outcome or its pick), or a tester's grant that asks for one (DevGrantPerk's run_only).
    in.allow_run_only = allow_run_only || source.rfind("stop", 0) == 0;
    const PerkGate gate = CheckPerk(*def, in);
    if (gate != PerkGate::Eligible) {
        return Status::Error(ErrorCode::NotEligible,
                             "perk '" + def->id + "' is not eligible: " + std::string(PerkGateName(gate)));
    }
    const int stacks = ++run_.perks[def->id];
    // A curse: where it came from, for the HUD's card (the first grant's, if one were ever taken twice).
    if (def->IsCurse() && run_.curse_notes.find(def->id) == run_.curse_notes.end()) {
        const std::string_view from = source == "ascension" ? "ascension" : source.rfind("stop", 0) == 0 ? "stop"
                                      : source == "route_curse"                        ? "route"
                                                                                       : "dev";
        run_.curse_notes[def->id] = CurseNote{std::string(from), 0};
    }
    Event e = MakeEvent(EventType::PerkAcquired);
    e.Add("perk", def->id).Add("name", def->name).Add("stacks", stacks).Add("source", source)
        .Add("rarity", RarityName(def->rarity)).Add("category", PerkCategoryName(def->category));
    if (def->heal_on_take > 0.0) e.Add("heal", def->heal_on_take);
    Emit(std::move(e));
    // Health back as it is taken (the Signal Flare's Field Medkit: "full health"), the adapter's once the player can take it.
    if (def->heal_on_take > 0.0) run_.heal_requests.push_back(HealRequest{def->heal_on_take, def->id});
    // Supply perks: their items go to the adapter's queue (applied at the first arena, or at
    // once when granted mid-run).
    if (caps_.Has(cap::kInventory)) {
        // The perk's items for this skin (rm/supply_gifts.h): its skin_effects' for a skin that cannot hold its gun
        // (S.T.A.R.S. and RE4 Wesker's Lightning Hawk; the Wesker Supply Perk workshop, 2026-12-09), else its own, a gun the
        // build cannot use still coming as a usable one of its kind (the Perk Workshop, 2026-11-24). With no such gun none
        // of the perk's items come (rounds for a gun the player never holds).
        const SupplyGifts gifts = SupplyGiftsFor(*content_, *def, run_.character.build, run_.skin_id, stacks);
        for (const SupplyGift& g : gifts.items) {
            if (g.listed == nullptr) continue;
            Event u = MakeEvent(EventType::PerkTriggered);
            u.Add("source", def->id).Add("trigger", "unusable_gun").Add("weapon", g.listed->id).Add("given", g.gun != nullptr ? g.gun->id : std::string());
            Emit(std::move(u));
        }
        for (const SupplyGift& g : gifts.nothing ? std::vector<SupplyGift>{} : gifts.items) {
            run_.item_grants.push_back(ItemGrant{g.game_item, g.count, def->id});
            // A gun is one of the run's guns too, as the build's starting gun is: its level, the
            // upgrades and refines, the build's elements and its stats (2026-11-19, the user: "the
            // extra weapons that come from perks are not upgradeable", Excella's Dragunov without
            // Field Trials' element). One the run holds already (the build's) keeps its instance.
            const auto& weapons = content_->weapons();
            const auto base = std::find_if(weapons.begin(), weapons.end(),
                                           [&g](const WeaponBaseDef& w) { return w.game_item >= 0 && w.game_item == g.game_item; });
            if (base != weapons.end() &&
                std::none_of(run_.weapons.begin(), run_.weapons.end(), [&base](const WeaponInstance& w) { return w.base_id == base->id; })) {
                GrantWeapon(MakeStartingWeapon(base->id, NextInstanceId()), def->id);
            }
        }
    }
    return Status::Success();
}

void RunController::GrantWeapon(WeaponInstance weapon, std::string_view source) {
    if (!WeaponIdMode()) {
        run_.weapons.clear();  // single sidearm slot
        run_.weapons.push_back(weapon);
    } else {
        // One of each base, or beside its base one of each base and unique (research/beside.md): a new gun takes the place of
        // the run's own of the same base and the same unique (none: the plain one).
        const bool beside = GunsBesideBase();
        const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(), [&weapon, beside](const WeaponInstance& w) {
            return w.base_id == weapon.base_id && (!beside || w.named_id == weapon.named_id);
        });
        if (it != run_.weapons.end()) {
            *it = weapon;
        } else {
            run_.weapons.push_back(weapon);
        }
    }
    Event e = MakeEvent(EventType::PerkAcquired, EventLevel::Debug);
    e.Add("weapon_instance", weapon.instance_id).Add("weapon", weapon.base_id)
        .Add("named", weapon.named_id).Add("rarity", RarityName(weapon.rarity)).Add("affixes", weapon.affixes.size())
        .Add("slot", WeaponIdMode() ? std::string_view("by_weapon_id") : kSidearmSlot).Add("source", source);
    Emit(std::move(e));
}

void RunController::UpdateCheckpoint() {
    if (!run_.active) return;
    ActiveRunCheckpoint cp;
    cp.run_id = run_.run_id;
    cp.character_id = run_.seats.empty() || run_.active_seat == 0 ? run_.character_id : run_.seats.front().character_id;
    cp.seed = run_.seed;
    cp.arenas_cleared = static_cast<int>(run_.results.size());
    for (const ArenaMetrics& a : run_.arenas) cp.kills += a.player_kills;
    cp.credits_pending = run_.credits_pending;
    // The run's resume point stays until a newer one is saved (SaveResumePoint).
    if (profile_.active_run && profile_.active_run->run_id == run_.run_id) {
        cp.resume = std::move(profile_.active_run->resume);
        cp.resume_adapter = std::move(profile_.active_run->resume_adapter);
        // ... and the fight under way (the Cheaters workshop), until SaveResumePoint writes the point after it.
        cp.fight_arena = profile_.active_run->fight_arena;
        cp.fight_adapter = std::move(profile_.active_run->fight_adapter);
        cp.fight_crashed = profile_.active_run->fight_crashed;
        cp.fight_left = profile_.active_run->fight_left;
        cp.fight_marks = std::move(profile_.active_run->fight_marks);
        cp.save_mismatch = profile_.active_run->save_mismatch;
    }
    profile_.active_run = std::move(cp);
}

Status RunController::SaveResumePoint(std::string adapter_state) {
    constexpr std::string_view op = "save_resume_point";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    const bool beforeFirst = run_.phase == Phase::Idle && run_.arena_index == 0;
    const bool beforeNext = run_.phase == Phase::RouteSelection && run_.route_chosen;
    // S3 (the user's "keep", 2026-12-09): every screen between arenas too, the same offers coming back.
    if (!beforeFirst && !beforeNext && !ResumesBetweenArenas(run_)) {
        return Fail(op, ErrorCode::WrongPhase, std::string("a resume point is saved before or between arenas, not in ") + std::string(PhaseName(run_.phase)));
    }
    UpdateCheckpoint();
    profile_.active_run->resume = SerializeRunResume(run_);
    profile_.active_run->resume_adapter = std::move(adapter_state);
    // A point before or after a fight: no fight is under way from it (the Cheaters workshop); its marks are the run's, in it.
    ForgetFight(*profile_.active_run);
    return SaveProfile("resume_point");
}

// ---- the Cheaters workshop (2026-12-17): a fight left, a crash, the seal, the rule files, a trainer's marks ----------

Status RunController::NoteFight(std::string adapter_state) {
    constexpr std::string_view op = "note_fight";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::ArenaActive) return Fail(op, ErrorCode::WrongPhase, "a fight is saved during an arena");
    if (!profile_.active_run || profile_.active_run->run_id != run_.run_id || profile_.active_run->resume.empty()) {
        return Fail(op, ErrorCode::NotEligible, "run " + run_.run_id + " has no resume point");
    }
    ActiveRunCheckpoint& cp = *profile_.active_run;
    cp.fight_arena = run_.arena_index;
    cp.fight_crashed = false;
    cp.fight_left = false;
    if (!adapter_state.empty()) cp.fight_adapter = std::move(adapter_state);
    return SaveProfile("fight");
}

void RunController::ForgetFight(ActiveRunCheckpoint& cp) {
    cp.fight_arena = 0;
    cp.fight_adapter.clear();
    cp.fight_crashed = false;
    cp.fight_left = false;
    cp.fight_marks.clear();
}

bool RunController::NoteFightCrashed() {
    // Only the session right after the fight's says how it ended: once it was found left (NoteFightLeft), it stays left.
    if (run_.active || !profile_.active_run || profile_.active_run->resume.empty() || profile_.active_run->fight_arena <= 0 ||
        profile_.active_run->fight_left || profile_.active_run->fight_crashed) {
        return false;
    }
    profile_.active_run->fight_crashed = true;
    Event e = MakeEvent(EventType::FairPlay);
    e.Add("what", "crash").Add("arena", profile_.active_run->fight_arena).Add("run", profile_.active_run->run_id);
    Emit(std::move(e));
    (void)SaveProfile("fight_crashed");
    return true;
}

bool RunController::NoteFightLeft() {
    if (run_.active || !profile_.active_run || profile_.active_run->resume.empty() || profile_.active_run->fight_arena <= 0 ||
        profile_.active_run->fight_left || profile_.active_run->fight_crashed) {
        return false;
    }
    profile_.active_run->fight_left = true;
    (void)SaveProfile("fight_left");
    return true;
}

int RunController::SavedFightKind() const {
    if (!CanResumeRun() || profile_.active_run->fight_arena <= 0) return 0;
    return profile_.active_run->fight_crashed ? 2 : 1;
}

bool RunController::CheckSeal(std::uint64_t sealed, std::uint64_t slack) {
    if (sealed <= profile_.seal_serial + slack) return false;
    const std::uint64_t had = profile_.seal_serial;
    profile_.seal_serial = sealed;  // the count catches up: the next saves are past the seal again
    std::string run;
    if (profile_.active_run) {
        profile_.active_run->save_mismatch = true;
        run = profile_.active_run->run_id;
    }
    if (run_.active) run_.save_mismatch = true;
    Event e = MakeEvent(EventType::FairPlay);
    e.Add("what", "seal").Add("profile", static_cast<std::int64_t>(had)).Add("sealed", static_cast<std::int64_t>(sealed)).Add("run", run);
    Emit(std::move(e));
    (void)SaveProfile("seal");
    return true;
}

const std::string& RunController::SealId() {
    if (profile_.seal_id.empty()) {
        std::random_device device;
        std::uint64_t v = (static_cast<std::uint64_t>(device()) << 32) ^ device() ^
                          static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        static constexpr char kHex[] = "0123456789abcdef";
        for (int i = 0; i < 16; ++i, v >>= 4) profile_.seal_id += kHex[v & 15];
    }
    return profile_.seal_id;
}

void RunController::SetRulesChanged(std::vector<std::string> files) {
    rules_changed_ = std::move(files);
    if (run_.active && !rules_changed_.empty()) run_.rules_changed = true;
}

void RunController::SetEnhancedMovement(bool running) {
    enhanced_movement_ = running;
    if (run_.active && running) run_.enhanced_movement = true;
}

void RunController::NoteMark(std::string_view kind) {
    if (!run_.active || kind.empty()) return;
    const int n = ++run_.marks[std::string(kind)];
    if (n == 1) {
        Event e = MakeEvent(EventType::FairPlay);
        e.Add("what", "mark").Add("mark", kind);
        Emit(std::move(e));
    }
    // With the fight under way in the profile: leaving it keeps them (ResumeRun). Saved at once on a kind's first; the counts
    // after it go with the fight's next save.
    if (profile_.active_run && profile_.active_run->run_id == run_.run_id && !profile_.active_run->resume.empty() &&
        profile_.active_run->fight_arena > 0) {
        if (profile_.active_run->fight_marks[std::string(kind)]++ == 0) (void)SaveProfile("fight_mark");
    }
}

// ---- the ladder (EconomyConfig::Ladder) ----------------------------------------------------

bool RunController::Beaten(std::string_view key) const {
    return profile_.stats.bosses_beaten.find(std::string(key)) != profile_.stats.bosses_beaten.end();
}

bool RunController::LengthOpen(const EconomyConfig::Ladder::Length& length) const {
    return length.unlocked_by.empty() || Beaten(length.unlocked_by);
}

bool RunController::FinalePossible(const EconomyConfig::Ladder::Length& length) const {
    const auto& finale = content_->economy().ladder.finale;
    return finale.boss >= 0 && finale.after == length.id;
}

bool RunController::RewardsAfterNextArena() const {
    if (EndlessRun()) return true;  // its map grows past each boss: there is always a next reward
    const int next = run_.arena_index + 1;
    if (next < run_.arena_count) return true;
    // The run's last arena offers no reward, unless the finale's arena comes after it (CompleteArena adds it then).
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    const auto* length = ladder.enabled ? ladder.Find(run_.length_id) : nullptr;
    return length != nullptr && next == length->arenas && run_.arena_count == length->arenas && FinalePossible(*length) &&
           FinaleEarned() && run_.run_map.layers.size() > static_cast<std::size_t>(length->arenas);
}

bool RunController::FinaleEarned() const {
    const auto& needs = content_->economy().ladder.finale.needs_hard;
    return std::all_of(needs.begin(), needs.end(), [this](const std::string& id) {
        return std::find(run_.ladder_beaten.begin(), run_.ladder_beaten.end(), id + ":hard") != run_.ladder_beaten.end();
    });
}

std::vector<int> RunController::BossChoices(const EconomyConfig::Ladder::Length& length) const {
    std::vector<int> out{length.easy_boss};
    const bool choice = Beaten(length.id + ":easy");
    if (choice) out.insert(out.end(), length.hard_bosses.begin(), length.hard_bosses.end());
    // El Gigante beside them (the user's "boss", at arena 8 since 2026-12-16: "beside Aheri and Jill"). His first tests offer him
    // at the first length's end too, whatever was beaten.
    const EconomyConfig& eco = content_->economy();
    const auto& giant = eco.project_bingo.giant;
    if (BingoHas(bingo::kGiant) && giant.key >= 0) {
        const bool first = !eco.ladder.lengths.empty() && eco.ladder.lengths.front().id == length.id;
        if (giant.length == length.id ? choice || bingo_test_ : bingo_test_ && first) out.push_back(giant.key);
    }
    // Nemesis beside them (desk nemesis-as-a-boss, 2026-12-25: "A hard boss at arena 4", with his mod found).
    if (NemesisOffered(length)) out.push_back(NemesisArena());
    return out;
}

int RunController::NemesisArena() const {
    const auto& nem = content_->economy().nemesis;
    if (!nem.enabled) return -1;
    // Online (2026-12-28) the cemetery is the session's to give: among its boss arenas when both PCs have its fan map.
    const bool cemetery = !online_run_ || std::find(boss_stages_.begin(), boss_stages_.end(), nem.fan_key) != boss_stages_.end();
    if (nem.fan_key >= 0 && FanMapsPlay() && cemetery && content_->FindMapByStage(nem.fan_key) != nullptr) return nem.fan_key;
    return content_->FindMapByStage(nem.key) != nullptr ? nem.key : -1;
}

bool RunController::NemesisOffered(const EconomyConfig::Ladder::Length& length) const {
    const auto& nem = content_->economy().nemesis;
    if (!nem.enabled || nem.length != length.id || installed_enemy_mods_.count(nem.mod) == 0 || !run_.daily_date.empty() || run_.style)
        return false;
    return NemesisArena() >= 0 && (nemesis_test_ || Beaten(length.id + ":easy") || Beaten(length.id + ":hard"));
}

void RunController::ReplaceNemesis() {
    const EconomyConfig& eco = content_->economy();
    const auto& nem = eco.nemesis;
    const auto* length = nem.enabled ? eco.ladder.Find(nem.length) : nullptr;
    if (length == nullptr) return;
    const int now = NemesisOffered(*length) || (installed_enemy_mods_.count(nem.mod) != 0 && run_.daily_date.empty()) ? NemesisArena() : -1;
    auto& layers = run_.run_map.layers;
    for (std::size_t d = static_cast<std::size_t>(std::max(0, run_.map_layer)); d < layers.size(); ++d) {
        for (RunMapNode& n : layers[d]) {
            if (!nem.Is(n.map_key) || n.map_key == now) continue;
            // Online the arena it goes on at is the one its lobby loaded (its stage chosen before the PCs knew which fan maps both
            // have): Nemesis stays on the arena of his he was saved on there.
            if (online_run_ && now >= 0 && static_cast<int>(d) == run_.map_layer) continue;
            int instead = now;
            if (instead < 0) {
                // As El Gigante's (ReplaceGiant): a boss of his length not on this layer yet, its easy one last.
                std::vector<int> others = length->hard_bosses;
                others.push_back(length->easy_boss);
                instead = others.front();
                for (auto it = others.rbegin(); it != others.rend(); ++it) {
                    if (std::none_of(layers[d].begin(), layers[d].end(), [&](const RunMapNode& o) { return o.map_key == *it; })) instead = *it;
                }
                n.nightmare.clear();  // his Nightmare's traits are his
            }
            const int was = n.map_key;
            n.map_key = instead;
            for (RouteChoice& c : run_.route_choices) {
                if (static_cast<int>(d) == run_.map_layer + 1 && c.map_key == was) c.map_key = instead;
            }
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "nemesis").Add("trigger", "arena_replaced").Add("layer", static_cast<int>(d)).Add("map", was).Add("instead", instead);
            Emit(std::move(e));
        }
    }
}

bool RunController::BingoRuns() const {
    // Online (2026-12-25, desk project-bingo-online) its parts are the host's session's (both PCs hold them), boss arenas or
    // none: an online run without them (the public packages' online_bosses off) still has the cult and the Sisters.
    return !bingo_parts_.empty() && content_->economy().project_bingo.enabled && (online_run_ || bosses_) &&
           (!run_.active || (run_.daily_date.empty() && !run_.style));
}

// The Zealots among the Majini come with the cult's files (bingo::FilesOf).
bool RunController::BingoHas(std::string_view part) const { return bingo_parts_.count(std::string(bingo::FilesOf(part))) != 0 && BingoRuns(); }

int RunController::BossWidth(const RunMapPlan& plan) const {
    const auto& bingo = content_->economy().project_bingo;
    std::size_t most = static_cast<std::size_t>(std::max(1, content_->economy().run_map.width));
    const auto& nem = content_->economy().nemesis;
    const auto count = [&](const std::vector<int>& keys) {
        if (std::any_of(keys.begin(), keys.end(), [&](int key) { return bingo.IsGiant(key) || nem.Is(key); })) most = std::max(most, keys.size());
    };
    count(plan.bosses);
    for (const auto& [arena, keys] : plan.earlier_bosses) count(keys);
    return static_cast<int>(most);
}

void RunController::PlanBingo(std::uint64_t seed) {
    ProjectBingoContext ctx;
    ctx.cult = BingoHas(bingo::kCult);
    ctx.sisters = BingoHas(bingo::kSisters);
    ctx.zealots = BingoHas(bingo::kZealots);
    ctx.test = bingo_test_;
    ctx.threat_add = Ascension().threat_add;
    ctx.installed_mods = installed_enemy_mods_;
    ctx.pool = MapPool();
    PlanProjectBingo(*content_, seed, run_.run_map, ctx);
}

std::string RunController::PlannedBingo() const {
    if (content_->economy().project_bingo.IsGiant(PlannedMapKey())) return std::string(bingo::kGiant);
    if (!BingoRuns()) return {};
    const RunMapNode* node = NodeNow();
    return node != nullptr ? node->bingo : std::string();
}

const RunMapNode::Taken* RunController::PlannedTaken() const {
    const RunMapNode* node = NodeNow();
    return node != nullptr && !node->bingo.empty() ? &node->taken : nullptr;
}

std::string RunController::GiveBackUnready() {
    const RunMapNode* now = NodeNow();
    if (now == nullptr || now->bingo.empty() || (BingoRuns() && BingoReady(now->bingo))) return {};
    RunMapNode& node = run_.run_map.layers[static_cast<std::size_t>(run_.map_layer)][static_cast<std::size_t>(run_.map_node)];
    std::string part = node.bingo;
    GiveBack(node);
    return part;
}

void RunController::ReplaceGiant(RunState& run) const {
    const EconomyConfig& eco = content_->economy();
    const auto* length = eco.ladder.Find(eco.project_bingo.giant.length);
    if (length == nullptr) return;
    std::vector<int> others = length->hard_bosses;
    others.push_back(length->easy_boss);
    const auto& layers = run.run_map.layers;
    for (std::size_t d = 0; d < layers.size(); ++d) {
        int instead = others.front();
        for (auto it = others.rbegin(); it != others.rend(); ++it) {
            if (std::none_of(layers[d].begin(), layers[d].end(), [&](const RunMapNode& n) { return n.map_key == *it; })) instead = *it;
        }
        for (RunMapNode& n : run.run_map.layers[d]) {
            if (!eco.project_bingo.IsGiant(n.map_key)) continue;
            n.map_key = instead;
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "project_bingo").Add("trigger", "giant_replaced").Add("layer", static_cast<int>(d)).Add("map", instead);
            Emit(std::move(e));
        }
        for (RouteChoice& c : run.route_choices) {
            if (static_cast<int>(d) == run.map_layer + 1 && eco.project_bingo.IsGiant(c.map_key)) c.map_key = instead;
        }
    }
}

void RunController::ReplaceGoneMaps() {
    const std::vector<int> pool = MapPool();
    std::vector<std::vector<RunMapNode>>& layers = run_.run_map.layers;
    const auto gone = [&](int key) {
        const MapDef* map = key >= 0 ? content_->FindMapByStage(key) : nullptr;
        // Online (2026-12-28) one its session's pool has not (the partner's PC lacks it); a session without a pool plays its stage.
        return key >= fanmaps::kFirstKey && key <= fanmaps::kLastKey &&
               (map == nullptr || (map->fan && !FanMapsPlay()) || (map->fan && online_run_ && !arena_pool_.empty() && !FanMapPlays(*map)));
    };
    const ThreatTable& table = content_->economy().enemy_threat.table;
    for (std::size_t d = static_cast<std::size_t>(std::max(0, run_.map_layer)); d < layers.size(); ++d) {
        for (std::size_t n = 0; n < layers[d].size(); ++n) {
            RunMapNode& node = layers[d][n];
            if (!gone(node.map_key)) continue;
            // As the run map draws one: its enemies at the node's level, not the map before, beside or after it.
            const RouteDef* route = content_->FindRoute(node.route_id);
            const int level = content_->economy().enemy_threat.Level(static_cast<int>(d) + 1, route != nullptr ? route->difficulty_tier : 1);
            std::vector<int> fitting, apart;
            for (const int key : pool) {
                const MapDef* map = content_->FindMapByStage(key);
                if (map == nullptr || map->boss || (level > 0 && table.Lowest(*map) > level)) continue;
                fitting.push_back(key);
                bool near_it = false;
                for (std::size_t l = d > 0 ? d - 1 : 0; l < std::min(d + 2, layers.size()); ++l)
                    for (const RunMapNode& o : layers[l]) near_it = near_it || o.map_key == key || SharesStage(*content_, o.map_key, key);
                if (!near_it) apart.push_back(key);
            }
            const std::vector<int>& from = apart.empty() ? fitting : apart;
            if (from.empty()) continue;
            Rng rng = Rng::Derive(run_.seed, "gone_map_" + std::to_string(d) + "_" + std::to_string(n));
            const int was = node.map_key;
            node.map_key = from[rng.Index(from.size())];
            node.look.clear();
            for (RouteChoice& c : run_.route_choices)
                if (static_cast<int>(d) == run_.map_layer + 1 && c.map_key == was) c.map_key = node.map_key;
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "fan_maps").Add("trigger", "map_gone").Add("layer", static_cast<int>(d)).Add("map", was).Add("instead", node.map_key);
            Emit(std::move(e));
        }
    }
}

std::vector<int> RunController::DailyBossChoices(const EconomyConfig::Ladder::Length& length) {
    std::vector<int> out{length.easy_boss};
    out.insert(out.end(), length.hard_bosses.begin(), length.hard_bosses.end());
    return out;
}

namespace {
// The length a ladder boss beaten (or fought) at the run's current arena belongs to: the one whose
// arena it is (a shorter length's boss inside a longer run), else the run's own.
const EconomyConfig::Ladder::Length* BossTier(const EconomyConfig& eco, const EconomyConfig::Ladder::Length& run, int arena,
                                             int map_key) {
    // El Gigante is one of his length's hard bosses (EconomyConfig::ProjectBingo).
    const auto fights = [&](const EconomyConfig::Ladder::Length& l) {
        return map_key == l.easy_boss || l.IsHard(map_key) || (eco.project_bingo.IsGiant(map_key) && eco.project_bingo.giant.length == l.id) ||
               (eco.nemesis.Is(map_key) && eco.nemesis.length == l.id);  // Nemesis too
    };
    if (const auto* tier = eco.ladder.TierAt(run.id, arena); tier != nullptr && fights(*tier)) return tier;
    return fights(run) ? &run : nullptr;
}
}  // namespace

double RunController::BossHpMult(int map_key) const {
    if (EndlessRun()) return EndlessBossHpMult(run_.arena_index, map_key);
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    const auto* length = ladder.enabled ? ladder.Find(run_.length_id) : nullptr;
    if (length == nullptr) return 1.0;
    if (run_.arena_index > length->arenas && map_key == ladder.finale.boss) return ladder.finale.boss_hp_mult;
    const auto* tier = BossTier(content_->economy(), *length, run_.arena_index, map_key);
    return tier != nullptr ? tier->boss_hp_mult : 1.0;
}

void RunController::RecordBossBeaten(int map_key) {
    const MapDef* map = content_->FindMapByStage(map_key);
    if (map == nullptr || !map->boss) return;
    std::vector<std::string> keys{map->boss->Key()};
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    const bool ladderCounts = run_.daily_date.empty() || content_->economy().daily.ladder;
    if (const auto* length = ladder.enabled && ladderCounts ? ladder.Find(run_.length_id) : nullptr) {
        std::string key;
        if (run_.arena_index > length->arenas && map_key == ladder.finale.boss) {
            key = "finale";
        } else if (const auto* tier = BossTier(content_->economy(), *length, run_.arena_index, map_key)) {
            // The Nightmare is the length's hard boss, whoever it is; a run planned before there were any goes by the boss.
            const bool hard = run_.nightmares ? NightmareNow() : map_key != tier->easy_boss;
            key = tier->id + (hard ? ":hard" : ":easy");
        }
        if (!key.empty()) {
            run_.ladder_beaten.push_back(key);
            keys.push_back(std::move(key));
        }
    }
    if (NightmareNow()) keys.push_back(nightmare::BeatenKey(map->boss->unit_class));  // the achievements'
    for (const std::string& key : keys) {
        if (!profile_.stats.bosses_beaten.insert(key).second) continue;
        run_.bosses_beaten_new.push_back(key);
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "ladder").Add("trigger", "boss_beaten").Add("key", key).Add("map", map_key);
        Emit(std::move(e));
    }
}

bool RunController::EndlessRun() const {
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    return ladder.enabled && ladder.endless.Is(run_.length_id);
}

bool RunController::EndlessOpen() const {
    const EconomyConfig::Ladder::Endless& e = content_->economy().ladder.endless;
    return content_->economy().ladder.enabled && !e.id.empty() && (e.unlocked_by.empty() || Beaten(e.unlocked_by));
}

std::vector<RunController::EndlessTier> RunController::EndlessTiers() const {
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    std::vector<EndlessTier> out;
    for (const auto& length : ladder.lengths) {
        if (LengthOpen(length)) out.push_back({run_.nightmares ? NightmarePool(length) : BossChoices(length), length.boss_hp_mult});
    }
    if (ladder.finale.boss >= 0 && Beaten("finale")) out.push_back({{ladder.finale.boss}, ladder.finale.boss_hp_mult});
    return out;
}

std::vector<int> RunController::EndlessBossesAt(int arena) const {
    if (run_.nightmares) {
        const nightmare::Offer offer = BossOfferAt(arena);
        std::vector<int> out;
        for (const int key : {offer.simple, offer.hard}) {
            if (key >= 0) out.push_back(key);
        }
        return out;
    }
    const EconomyConfig::Ladder::Endless& e = content_->economy().ladder.endless;
    const int every = e.boss_every;
    const std::vector<EndlessTier> tiers = EndlessTiers();
    if (tiers.empty() || every <= 0 || arena <= 0 || arena % every != 0) return {};
    if (e.scramble_after > 0 && arena > e.scramble_after && !e.scramble_choices.empty()) {
        // Scrambled: every open boss once, drawn for this arena by the run's seed; fewer to choose from each boss arena.
        std::vector<int> pool;
        for (const EndlessTier& t : tiers) {
            for (const int b : t.bosses) {
                if (std::find(pool.begin(), pool.end(), b) == pool.end()) pool.push_back(b);
            }
        }
        const int first = (e.scramble_after / every + 1) * every;
        const auto step = static_cast<std::size_t>(std::max(0, (arena - first) / every));
        const int count = e.scramble_choices[std::min(step, e.scramble_choices.size() - 1)];
        Rng rng = Rng::Derive(run_.seed, "endless_scramble_" + std::to_string(arena));
        rng.Shuffle(pool);
        pool.resize(std::min(pool.size(), static_cast<std::size_t>(std::max(1, count))));
        return pool;
    }
    return tiers[static_cast<std::size_t>(arena / every - 1) % tiers.size()].bosses;
}

double RunController::EndlessBossHpMult(int arena, int map_key) const {
    const EconomyConfig::Ladder::Endless& e = content_->economy().ladder.endless;
    const std::vector<EndlessTier> tiers = EndlessTiers();
    if (tiers.empty() || e.boss_every <= 0 || arena <= 0 || arena % e.boss_every != 0) return 1.0;
    const std::size_t k = static_cast<std::size_t>(arena / e.boss_every - 1);
    const double round = static_cast<double>(k / tiers.size());
    double tier = tiers[k % tiers.size()].hp_mult;
    // A scrambled arena's boss keeps its own length's multiplier.
    if (map_key >= 0 && e.scramble_after > 0 && arena > e.scramble_after) {
        for (const EndlessTier& t : tiers) {
            if (std::find(t.bosses.begin(), t.bosses.end(), map_key) != t.bosses.end()) {
                tier = t.hp_mult;
                break;
            }
        }
    }
    return tier * (1.0 + e.boss_hp_per_round * round);
}

RunMap RunController::EndlessMap(int layers, Rng& rng) const {
    const int every = std::max(1, content_->economy().ladder.endless.boss_every);
    RunMapPlan plan;
    plan.layers = layers;
    if (bosses_) {
        // Online, only the bosses made to work there (RunControllerOptions::boss_stages): a turn with none is a regular arena.
        for (int a = every; a < layers; a += every) plan.earlier_bosses[a] = AllowedBosses(EndlessBossesAt(a));
        plan.bosses = AllowedBosses(EndlessBossesAt(layers));
        plan.boss_width = std::max(BossWidth(plan), run_.nightmares ? 2 : 0);
    }
    LineUpMaps(plan);
    if (!run_.run_map.layers.empty()) plan.kept = &run_.run_map.layers;  // growing: the new arenas know the ones so far
    return GenerateRunMap(*content_, rng, MapPool(), first_arena_, plan);
}

bool RunController::FanMapsPlay() const {
    return content_->economy().fan_maps.enabled && !run_.style && run_.daily_date.empty();
}

bool RunController::FanMapPlays(const MapDef& map) const {
    return map.fan && FanMapsPlay() &&
           (!online_run_ || std::find(arena_pool_.begin(), arena_pool_.end(), map.stage) != arena_pool_.end());
}

bool RunController::OurMapName(std::string_view name) const {
    const auto named = [&](const auto& m) { return m.name == name; };
    const auto& known = content_->economy().fan_maps.known;
    return std::any_of(known.begin(), known.end(), named) ||
           std::any_of(content_->hidden_maps().begin(), content_->hidden_maps().end(), named) ||
           std::any_of(content_->maps().begin(), content_->maps().end(), [&](const MapDef& m) { return !m.fan && named(m); });
}

std::vector<int> RunController::MapPool() const {
    const bool bosses = bosses_ && !run_.style;  // a style run has no boss arenas
    std::vector<int> pool;
    for (const int key : arena_pool_) {
        const MapDef* map = content_->FindMapByStage(key);
        // Online, only the bosses made to work there (boss_stages, 2026-12-09): a layer left without one is no boss layer.
        if (map != nullptr && map->fan && !FanMapPlays(*map)) continue;
        if (map == nullptr || !map->boss || (bosses && BossAllowed(key))) pool.push_back(key);
    }
    return pool;
}

void RunController::ExtendEndless() {
    const int from = run_.arena_count;
    const int to = from + content_->economy().ladder.endless.boss_every;
    // The whole map to `to` from its own stream (the same for a seed), of which the new arenas are
    // kept: their tiers and boss turns are those of their depth.
    Rng rng = Rng::Derive(run_.seed, "endless_map_" + std::to_string(to));
    RunMap grown = EndlessMap(to, rng);
    std::vector<std::vector<RunMapNode>>& layers = run_.run_map.layers;
    if (layers.empty() || layers.size() != static_cast<std::size_t>(from) || grown.layers.size() != static_cast<std::size_t>(to)) {
        Event e = MakeEvent(EventType::Error);
        e.Add("op", "endless").Add("reason", "run map shape").Add("arenas", from);
        Emit(std::move(e));
        return;
    }
    // The boss that ended the map leads to every node of the first new arena.
    for (RunMapNode& p : layers.back()) {
        p.next.clear();
        for (std::size_t k = 0; k < grown.layers[static_cast<std::size_t>(from)].size(); ++k) p.next.push_back(static_cast<int>(k));
    }
    for (int d = from; d < to; ++d) layers.push_back(std::move(grown.layers[static_cast<std::size_t>(d)]));
    run_.arena_count = to;
    MarkNightmares(static_cast<std::size_t>(from));
    MarkChampions(static_cast<std::size_t>(from));
    MarkRouteChampions(run_.seed);
    // The guests again from the start of their own stream: the arenas already planned keep theirs.
    Rng rosters = Rng::Derive(run_.seed, streams::kRoster);
    PlanRunRosters(*content_, rosters, run_.run_map, online_run_);
    PlanNewEnemiesBefore(run_.seed);
    Rng breakIns = Rng::Derive(run_.seed, streams::kBreakIn);
    if (break_ins_) PlanBreakIns(*content_, breakIns, run_.run_map, AscensionBreakIns());
    PlanNewEnemiesAfter(run_.seed);
    if (!run_.style) MarkStops(*content_, Stops(), run_.seed, run_.run_map, static_cast<std::size_t>(from), StopsUntil(), FreshMaps());
    PlanBingo(run_.seed);
    Rng looks = Rng::Derive(run_.seed, streams::kLook);
    PlanLooks(*content_, looks, run_.run_map, static_cast<std::size_t>(from), online_run_);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "ladder").Add("trigger", "endless_grown").Add("arenas", to);
    Emit(std::move(e));
}

std::string RunController::PacingLengthId() const {
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    if (!EndlessRun()) return run_.length_id;
    if (!ladder.endless.paced_as.empty()) return ladder.endless.paced_as;
    return ladder.lengths.empty() ? run_.length_id : ladder.lengths.back().id;
}

int RunController::PacingArenas() const {
    if (!EndlessRun()) return run_.arena_count;
    const auto* length = content_->economy().ladder.Find(PacingLengthId());
    return length != nullptr ? length->arenas : run_.arena_count;
}

std::vector<LadderUnlock> RunController::LadderUnlocksFor(const std::vector<std::string>& fresh_keys) const {
    std::vector<LadderUnlock> out;
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    if (!ladder.enabled || fresh_keys.empty()) return out;
    const auto fresh = [&fresh_keys](std::string_view key) {
        return std::find(fresh_keys.begin(), fresh_keys.end(), key) != fresh_keys.end();
    };
    for (const auto& length : ladder.lengths) {
        // The easy boss beaten for the first time: its alternates are a choice from now on; with Nightmares, one of them all.
        if (NightmareRuns()) {
            if (fresh(length.id + ":easy") && !Beaten(length.id + ":hard"))
                out.push_back({LadderUnlock::Kind::Nightmare, length.id, length.arenas, -1});
        } else if (fresh(length.id + ":easy")) {
            for (const int hard : length.hard_bosses) out.push_back({LadderUnlock::Kind::HardBoss, length.id, length.arenas, hard});
            const auto& giant = content_->economy().project_bingo.giant;
            if (BingoHas(bingo::kGiant) && giant.key >= 0 && giant.length == length.id)
                out.push_back({LadderUnlock::Kind::HardBoss, length.id, length.arenas, giant.key});
        }
        if (!length.unlocked_by.empty() && fresh(length.unlocked_by) && LengthOpen(length)) {
            out.push_back({LadderUnlock::Kind::Length, length.id, length.arenas, length.easy_boss});
            // The length that can go on to the finale: how to earn it.
            if (FinalePossible(length)) out.push_back({LadderUnlock::Kind::Finale, length.id, length.arenas, ladder.finale.boss});
        }
    }
    // Endless opened by this run's win.
    if (!ladder.endless.id.empty() && !ladder.endless.unlocked_by.empty() && fresh(ladder.endless.unlocked_by) && EndlessOpen()) {
        out.push_back({LadderUnlock::Kind::Length, ladder.endless.id, 0, -1});
    }
    const std::string& exotic = content_->economy().refine.exotic_unlocked_by;
    if (!exotic.empty() && fresh(exotic) && MaxRefineRarity() == Rarity::Exotic) {
        out.push_back({LadderUnlock::Kind::Exotic, std::string(), 0, -1});
    }
    // Ascension's first level, opened by its unlock key (Uroboros Wesker) beaten for the first time.
    const std::string& asc = content_->economy().ascension.unlock;
    if (AscensionLevels() > 0 && !asc.empty() && fresh(asc)) out.push_back({LadderUnlock::Kind::Ascension, std::string(), 0, -1, 1});
    return out;
}

namespace {

// A per-kill amount that need not be whole: the k-th counted kill of an arena pays what takes the
// arena's total from (k - 1) to k kills' worth, so the arena pays kills x amount (its whole part)
// with no rounding per kill (2 x 1.75 paid 4 a kill; the user, 2026-11-11: the economy by the numbers).
std::int64_t KillShare(double per_kill, int k) {
    if (per_kill <= 0.0 || k <= 0) return 0;
    constexpr double kEps = 1e-9;
    return static_cast<std::int64_t>(std::floor(k * per_kill + kEps)) - static_cast<std::int64_t>(std::floor((k - 1) * per_kill + kEps));
}

// A refine's chance for this run: longer than the runs the odds are set for, the same odds are spread
// over its arenas (a long run ended with three or four legendary guns, 2026-11-09).
double RefineChance(const EconomyConfig::Refine& refine, double chance, int arena_count) {
    if (refine.chances_for_arenas <= 0 || arena_count <= refine.chances_for_arenas) return chance;
    return chance * static_cast<double>(refine.chances_for_arenas) / static_cast<double>(arena_count);
}

}  // namespace

double RefineShopChance(const EconomyConfig::Refine& refine, std::string_view length_id, int arena_count) {
    const auto own = refine.shop_chance_by_length.find(std::string(length_id));
    return own != refine.shop_chance_by_length.end() ? own->second : RefineChance(refine, refine.shop_chance, arena_count);
}

Rarity RunController::MaxRefineRarity() const {
    const EconomyConfig& eco = content_->economy();
    const auto& exotic = eco.weapon_rarity[RarityIndex(Rarity::Exotic)];
    const bool has_tier = exotic.magnitude_mult > 0.0 && (exotic.affix_count > 0 || exotic.element_count > 0 || exotic.unique_count > 0);
    return has_tier && !eco.refine.exotic_unlocked_by.empty() && Beaten(eco.refine.exotic_unlocked_by) ? Rarity::Exotic
                                                                                                        : Rarity::Legendary;
}

const WeaponInstance* RunController::RefineTarget(const std::optional<std::string>& preferred) const {
    const Rarity top = MaxRefineRarity();
    const WeaponInstance* best = nullptr;
    for (const WeaponInstance& w : run_.weapons) {
        if (RarityIndex(w.rarity) >= RarityIndex(top)) continue;
        if (preferred && w.base_id == *preferred) return &w;
        if (best == nullptr || RarityIndex(w.rarity) > RarityIndex(best->rarity) ||
            (w.rarity == best->rarity && w.level >= best->level)) {
            best = &w;
        }
    }
    return best;
}

// A reward's and the shop's refines go to any gun that can go up, as likely (2026-11-11, the user: "in
// my run the flamethrower never got a chance to get refinement, only upgrades": they went to the best
// gun, so one gun took every refine); a chest's to the gun in hand (RefineTarget).
const WeaponInstance* RunController::RandomRefineTarget(Rng& rng) const {
    const Rarity top = MaxRefineRarity();
    std::vector<const WeaponInstance*> open;
    for (const WeaponInstance& w : run_.weapons) {
        if (RarityIndex(w.rarity) < RarityIndex(top)) open.push_back(&w);
    }
    return open.empty() ? nullptr : open[rng.Index(open.size())];
}

void RunController::AddRefineReward(bool sure) {
    const EconomyConfig::Refine& refine = content_->economy().refine;
    if (!refine.enabled || run_.reward_offer.empty()) return;
    if (RefineTarget(std::nullopt) == nullptr) return;  // no gun can go up
    const double chance = RefineChance(refine, refine.reward_chance, PacingArenas());
    if (!sure && !(chance > 0.0 && streams_->reward.NextDouble() < chance)) return;
    const WeaponInstance* target = RandomRefineTarget(streams_->reward);
    if (target == nullptr) return;
    RewardChoice choice;
    choice.kind = RewardKind::Refine;
    choice.weapon = RefineWeapon(streams_->reward, *content_, caps_, *target, BuildElements(target->base_id));
    choice.rarity = choice.weapon.rarity;
    choice.target_instance_id = target->instance_id;
    run_.reward_offer.back() = std::move(choice);  // in place of the last choice: the offer keeps its size
}

void RunController::AddSkillOffer() {
    const SkillsConfig& skills = content_->skills();
    if (!skills.enabled) return;
    // Every move its own levels (the Skills Upgrade workshop, 2026-12-27): each one with a level to go, at the price for a
    // character with this many moves ("Cheaper the more moves").
    std::vector<int> open;
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        if (MoveUpgradeOf(slot) != nullptr && MoveLevel(slot) < 2) open.push_back(slot);
    }
    const std::array<std::int64_t, 2> prices = skills.PricesFor(LevelledMoves());
    // More than two to go (Battle Suit Jill's four): two of them, drawn from the shop's stream; RESTOCK draws again (the
    // workshop's "Two moves a shop"). One or two use no draw, so every other character's shop is as it was.
    while (open.size() > 2) open.erase(open.begin() + static_cast<std::ptrdiff_t>(streams_->shop.Index(open.size())));
    for (const int slot : open) {
        const int level = MoveLevel(slot);
        ShopOffer o;
        o.kind = ShopOfferKind::SkillUpgrade;
        o.target_slot = slot;
        o.target_level = level;
        o.price = prices[static_cast<std::size_t>(level)];
        o.rarity = level == 0 ? Rarity::Rare : Rarity::Epic;
        run_.shop_offers.push_back(std::move(o));
    }
}

void RunController::AddRefineOffer() {
    const EconomyConfig::Refine& refine = content_->economy().refine;
    if (!refine.enabled) return;
    const SkinBuild& build = run_.character.build;
    if (RefineTarget(std::nullopt) == nullptr) return;  // no gun can go up
    const double chance = RefineShopChance(refine, PacingLengthId(), PacingArenas());
    if (!build.refine_every_shop && !(chance > 0.0 && streams_->shop.NextDouble() < chance)) return;
    const WeaponInstance* target = RandomRefineTarget(streams_->shop);
    if (target == nullptr) return;
    ShopOffer o;
    o.kind = ShopOfferKind::Refine;
    o.weapon = RefineWeapon(streams_->shop, *content_, caps_, *target, BuildElements(target->base_id));
    o.rarity = o.weapon.rarity;
    o.target_instance_id = target->instance_id;
    o.price = static_cast<std::int64_t>(std::llround(static_cast<double>(refine.price[RarityIndex(o.rarity)]) * build.refine_price_mult));
    run_.shop_offers.push_back(std::move(o));
}

Status RunController::ApplyRefine(const std::string& instance_id, const WeaponInstance& refined, std::string_view source) {
    const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(),
                                 [&instance_id](const WeaponInstance& w) { return w.instance_id == instance_id; });
    if (it == run_.weapons.end()) return Status::Error(ErrorCode::GrantFailed, "weapon " + instance_id + " is no longer held");
    if (RarityIndex(refined.rarity) != RarityIndex(it->rarity) + 1) {
        return Status::Error(ErrorCode::GrantFailed, "weapon " + instance_id + " changed since the refine was offered");
    }
    const int level = it->level;
    const Rarity from = it->rarity;
    *it = refined;
    it->level = level;  // a refine never touches the level
    Event e = MakeEvent(EventType::WeaponRefined);
    e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("source", source).Add("refined_from", RarityName(from))
        .Add("rarity", RarityName(it->rarity)).Add("affixes", it->affixes.size()).Add("elements", it->elements.size());
    Emit(std::move(e));
    return Status::Success();
}

std::vector<RunController::LadderLengthView> RunController::LadderLengths() const {
    std::vector<LadderLengthView> out;
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    if (!ladder.enabled) return out;
    for (const auto& length : ladder.lengths) {
        LadderLengthView v;
        v.id = length.id;
        v.name = length.name;
        v.open = LengthOpen(length);
        v.easy_beaten = Beaten(length.id + ":easy");
        v.hard_beaten = Beaten(length.id + ":hard");
        v.nightmares = NightmareRuns();
        v.hard_open = v.nightmares ? v.easy_beaten || v.hard_beaten : !length.hard_bosses.empty() && v.easy_beaten;
        v.finale_possible = FinalePossible(length);
        v.arenas = length.arenas;
        v.unlocked_by = length.unlocked_by;
        out.push_back(std::move(v));
    }
    if (!ladder.endless.id.empty()) {
        LadderLengthView v;
        v.id = ladder.endless.id;
        v.name = ladder.endless.name;
        v.open = EndlessOpen();
        v.endless = true;
        v.boss_every = ladder.endless.boss_every;
        v.unlocked_by = ladder.endless.unlocked_by;
        out.push_back(std::move(v));
    }
    return out;
}

// ---- Ascension (rm/ascension.h; the user's Ascension Workshop, answered 2026-12-07) --------------------------------------

int RunController::AscensionLevels() const { return content_->economy().ascension.Levels(); }

int RunController::AscensionOpen() const {
    const EconomyConfig::Ascension& asc = content_->economy().ascension;
    const int levels = AscensionLevels();
    if (levels <= 0) return 0;
    // Level 1 opens with the unlock key (Uroboros Wesker beaten: a profile that beat him before 0.3.7 has it at once).
    const int floor = asc.unlock.empty() || Beaten(asc.unlock) ? 1 : 0;
    return std::clamp(std::max(profile_.ascension.open, floor), 0, levels);
}

int RunController::AscensionPick() const {
    const int open = AscensionOpen();
    return profile_.ascension.pick < 0 ? open : std::min(profile_.ascension.pick, open);
}

Status RunController::SetAscensionPick(int level) {
    constexpr std::string_view op = "set_ascension";
    if (level < 0 || level > AscensionOpen()) {
        return Fail(op, ErrorCode::Locked, "ascension level " + std::to_string(level) + " is not open (open: " +
                                               std::to_string(AscensionOpen()) + ")");
    }
    // The highest open is kept as "the highest" (-1): the pick follows the climb as a new level opens.
    const int pick = level == AscensionOpen() ? -1 : level;
    if (profile_.ascension.pick == pick) return Status::Success();
    profile_.ascension.pick = pick;
    return SaveProfile(op);
}

Status RunController::SetUnrankedPick(bool unranked) {
    if (profile_.unranked_pick == unranked) return Status::Success();
    profile_.unranked_pick = unranked;
    return SaveProfile("set_unranked");
}

const EconomyConfig::Ascension::Debuff* RunController::AscensionDebuff(int level) const {
    const EconomyConfig::Ascension& asc = content_->economy().ascension;
    if (level < 1 || level > AscensionLevels()) return nullptr;
    return &asc.debuffs[static_cast<std::size_t>(level - 1)];
}

int RunController::AscensionWon(std::string_view character_id) const {
    const auto it = profile_.ascension.won.find(std::string(character_id));
    return it != profile_.ascension.won.end() ? it->second : 0;
}

const AscensionMods& RunController::Ascension() const {
    const int level = RunAscension();
    if (asc_mods_level_ != level) {
        asc_mods_ = ResolveAscension(content_->economy().ascension, level);
        asc_mods_level_ = level;
    }
    return asc_mods_;
}

BreakInOverrides RunController::AscensionBreakIns() const {
    const AscensionMods& asc = Ascension();
    BreakInOverrides over;
    over.from_arena = asc.break_in_from_arena;
    over.chance = asc.break_in_chance;
    over.from_level = asc.break_in_from_level;
    over.threat_add = asc.threat_add;
    return over;
}

double RunController::AscensionCreditsMult(int level) const {
    return 1.0 + content_->economy().ascension.credits_per_level * static_cast<double>(std::max(0, level));
}

double RunController::RunCreditsMult() const {
    // An online run's arena awards are checked against the plain economy (MatchesEconomy): its level's Credits come when it
    // is banked (BankOnlineEarnings, the checkpoint's level).
    return online_run_ ? 1.0 : AscensionCreditsMult(run_.ascension);
}

bool RunController::AscensionClimbRun() const {
    const EconomyConfig::Ascension& asc = content_->economy().ascension;
    if (!run_.active || AscensionLevels() <= 0 || !run_.daily_date.empty() || run_.style) return false;
    if (EndlessRun()) return asc.endless_climb_arenas > 0;
    return std::find(asc.climb_lengths.begin(), asc.climb_lengths.end(), run_.length_id) != asc.climb_lengths.end();
}

// A climbing run's win (its length's last arena cleared, or an endless run past endless_climb_arenas) at the profile's top
// level opens the next (the user's pick, "Only a Marathon win"); each character in it keeps the highest level it won.
void RunController::RecordAscensionWin() {
    if (!AscensionClimbRun() || run_.ascension <= 0) return;
    const EconomyConfig::Ascension& asc = content_->economy().ascension;
    const int cleared = static_cast<int>(run_.results.size());
    const EconomyConfig::Ladder::Length* length = content_->economy().ladder.Find(run_.length_id);
    const int needed = EndlessRun() ? asc.endless_climb_arenas : length != nullptr ? length->arenas : run_.arena_count;
    if (cleared != needed) return;  // once, as the arena that wins it is cleared
    const auto keepWon = [&](const std::string& id) {
        int& won = profile_.ascension.won[id];
        won = std::max(won, run_.ascension);
    };
    keepWon(run_.character_id);
    for (std::size_t i = 1; i < run_.seats.size(); ++i) keepWon(run_.seats[i].character_id);
    const int open = AscensionOpen();
    if (run_.ascension == open && open < AscensionLevels()) {
        profile_.ascension.open = open + 1;
        run_.ascension_opened = open + 1;
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "ascension").Add("trigger", "won").Add("level", run_.ascension).Add("opened", run_.ascension_opened)
        .Add("character", run_.character_id).Add("arenas", cleared);
    Emit(std::move(e));
}

bool RunController::CanResumeRun() const {
    return !run_.active && profile_.active_run && !profile_.active_run->resume.empty();
}

Result<std::string> RunController::ResumeRun(bool secondPlayerMovement) {
    constexpr std::string_view op = "resume_run";
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "run " + run_.run_id + " is active");
    if (!CanResumeRun()) return Fail(op, ErrorCode::NoActiveRun, "no run to go on with");
    SetNextRunRandom(0, {});  // a run gone on with keeps its own (RunState::random_seats)
    RunState r;
    const Status parsed = ParseRunResume(profile_.active_run->resume, r);
    if (!parsed.ok()) return Fail(op, parsed.code, parsed.message);
    // Older offline saves have no look on the day Village. Preserve every other roll.
    if (!online_run_ && content_->economy().map_looks.enabled) {
        for (auto& layer : r.run_map.layers) for (auto& node : layer) {
            if (node.stop || !node.look.empty()) continue;
            const auto* map = content_->FindMapByStage(node.map_key);
            if (map && map->id == "fan_village_by_day") node.look = "night";
        }
    }
    // Each player's character as StartRun (AddSeat) made it: the skin, then the builds of their perks.
    const auto build = [this](RunState& view) -> bool {
        const CharacterDef* ch = content_->FindCharacter(view.character_id);
        const SkinDef* skin = ch != nullptr ? FindSkin(*ch, view.skin_id) : nullptr;
        if (ch == nullptr || skin == nullptr) return false;
        view.character = ApplySkin(*ch, *skin);
        for (const auto& [id, stacks] : view.perks) {
            const PerkDef* def = content_->FindPerk(id);
            if (def != nullptr && def->build) ApplyPerkBuild(view.character.build, *def->build);
        }
        ApplyCharmSpecial(view.character.build);
        return true;
    };
    for (std::size_t i = 0; i < std::max<std::size_t>(r.seats.size(), 1); ++i) {
        RunState other;
        if (i > 0) SwapSeat(other, r.seats[i]);
        RunState& view = i == 0 ? r : other;
        const bool ok = build(view);
        const std::string who = "the run's character '" + view.character_id + "' or skin '" + view.skin_id + "' is gone";
        if (i > 0) SwapSeat(other, r.seats[i]);
        if (!ok) return Fail(op, ErrorCode::UnknownId, who);
    }
    r.active = true;
    // Between arenas (a version 2 point): the screen it was left on, with its offers as they were drawn. Else before the
    // arena it was saved before.
    const bool between = ResumesBetweenArenas(r);
    if (!between) {
        r.phase = r.arena_index == 0 ? Phase::Idle : Phase::RouteSelection;
        r.route_chosen = true;
    }
    ++r.resumes;
    // The Cheaters workshop (2026-12-17): a fight left (QUIT, RETRY, SAVE AND LEAVE, Alt+F4, the Task Manager) is played again
    // with the health and ammo of the moment it was left (the adapter's state of it, NoteFight) and no Untouched bonus there;
    // one a real crash ended (NoteFightCrashed) as before it. The seal's and the rule files' word go with the run.
    const ActiveRunCheckpoint& saved = *profile_.active_run;
    const bool fight = !between && saved.fight_arena > 0 && saved.fight_arena == r.arena_index + 1;
    const bool redo = fight && !saved.fight_crashed;
    if (redo) {
        // Left again before its state was kept anew: the point is still the moment it was first left (ResumeRun put it there).
        const bool pointCarried = r.redo_carried && r.redo_arena == saved.fight_arena;
        ++r.redos;
        r.redo_arena = saved.fight_arena;
        r.redo_carried = !saved.fight_adapter.empty() || pointCarried;
        // The items waiting at the point (a supply perk's, a reward's) were given before the fight's state was kept (the adapter
        // keeps none while one waits): the grid of then holds them.
        if (r.redo_carried) r.item_grants.clear();
    }
    // A trainer's marks seen in the fight are the run's whatever came of it.
    for (const auto& [kind, n] : saved.fight_marks) r.marks[kind] += n;
    const bool fightKept = saved.fight_arena > 0 || !saved.fight_marks.empty();
    if (saved.save_mismatch) r.save_mismatch = true;
    if (!rules_changed_.empty()) r.rules_changed = true;
    const bool addedMovement = (enhanced_movement_ || (secondPlayerMovement && r.seats.size() > 1)) && !r.enhanced_movement;
    if (addedMovement) r.enhanced_movement = true;
    std::string adapter = redo && !saved.fight_adapter.empty() ? saved.fight_adapter : saved.resume_adapter;
    run_ = std::move(r);
    if (!BingoHas(bingo::kGiant)) ReplaceGiant(run_);
    ReplaceNemesis();
    // The map it started on, as when it began: an endless run's growth draws the same arenas after a break as without one.
    if (const auto& layers = run_.run_map.layers; !layers.empty() && !layers.front().empty()) first_arena_ = layers.front().front().map_key;
    ReplaceGoneMaps();
    // The arenas marked for a part that is not here any more are the ordinary ones they were planned over.
    for (auto& layer : run_.run_map.layers) {
        for (RunMapNode& node : layer) {
            if (!node.bingo.empty() && !BingoHas(node.bingo)) GiveBack(node);
        }
    }
    run_.ach.resumed = true;  // achievements: what the run did before its resume point is not known (RunState::ach)
    ach_arena_.clear();
    ach_run_.clear();
    // Streams for the arena it goes on at: drawn anew (an arena played again rolls anew). Between arenas, by the resume's
    // count too: a reroll, a new stock or the next shop after it never draws what an earlier resume of this arena drew,
    // and no stream of an arena's start ("@N") is drawn twice.
    std::string at = "@" + std::to_string(run_.arena_index);
    if (between) at += "~between" + std::to_string(run_.resumes);
    auto derive = [&](std::string_view stream) { return Rng::Derive(run_.seed, std::string(stream) + at); };
    streams_.emplace(Streams{derive(streams::kReward), derive(streams::kRoute), derive(streams::kLoot), derive(streams::kShop),
                             derive(streams::kCombat), derive(streams::kLoadout), derive(streams::kDirector)});
    last_summary_.reset();
    Event e = MakeEvent(EventType::RunResumed);
    e.Add("character", run_.character_id).Add("arena_index", run_.arena_index).Add("arenas_cleared", static_cast<std::int64_t>(run_.results.size()))
        .Add("phase", PhaseName(run_.phase)).Add("resumes", run_.resumes)
        .Add("fight", fight ? (redo ? "left" : "crashed") : "none").Add("redos", run_.redos);
    Emit(std::move(e));
    // Its point again with what this resume added (the redo, the fight's marks, the seal's word), and a fight left its state:
    // backing out before the arena begins brings back the same (no second redo), a crash in the redone fight too; leaving it
    // again counts once more, never back to before.
    if (redo || fightKept || run_.save_mismatch || run_.rules_changed || addedMovement) {
        profile_.active_run->resume = SerializeRunResume(run_);
        if (redo) profile_.active_run->resume_adapter = adapter;
        ForgetFight(*profile_.active_run);
        (void)SaveProfile("resume_redo");
    }
    return adapter;
}

Status RunController::SuspendRun(double now, std::string_view reason) {
    constexpr std::string_view op = "suspend_run";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!profile_.active_run || profile_.active_run->run_id != run_.run_id || profile_.active_run->resume.empty()) {
        return Fail(op, ErrorCode::NotEligible, "run " + run_.run_id + " has no resume point");
    }
    Event e = MakeEvent(EventType::RunSuspended);
    e.Add("phase", PhaseName(run_.phase)).Add("arena_index", run_.arena_index).Add("time", now).Add("reason", reason);
    Emit(std::move(e));
    // QUIT, RETRY or SAVE AND LEAVE during a fight: it was left (no later crash makes it one).
    if (run_.phase == Phase::ArenaActive && profile_.active_run->fight_arena > 0) profile_.active_run->fight_left = true;
    // The run as it was at its resume point; this arena is played again (a screen between arenas comes back as saved).
    run_ = RunState{};
    streams_.reset();
    director_.reset();
    return SaveProfile("run_suspended");
}

// ---- meta progression ----------------------------------------------------------------------

CharacterGate RunController::SkinGate(const SkinDef& skin) const {
    const CharacterGate gate = CheckSkin(skin, profile_.unlocked_characters);
    if (gate == CharacterGate::Selectable && skin.mod && !installed_mod_skins_.count(skin.id)) return CharacterGate::NotInstalled;
    return gate;
}

std::vector<CharacterAvailability> RunController::Characters() const {
    std::vector<CharacterAvailability> out;
    for (const CharacterDef& c : content_->characters()) {
        if (c.tester_only && !tester_characters_) continue;
        CharacterAvailability a{c.id, c.name, CheckCharacter(&c, profile_.unlocked_characters), c.unlock_cost_credits,
                                c.unlock.text, CheckChallenge(c.unlock, profile_.stats, &profile_.achievements), c.costume_index};
        for (const SkinDef& s : c.skins) {
            a.skins.push_back({s.id, s.name, s.costume_index, SkinGate(s), s.unlock.text, CheckChallenge(s.unlock, profile_.stats, &profile_.achievements)});
        }
        // A character that is only mod skins (Leon) waits for one of its mods.
        const bool allMods = !c.skins.empty() && std::all_of(c.skins.begin(), c.skins.end(), [](const SkinDef& s) { return s.mod.has_value(); });
        if (allMods && a.gate == CharacterGate::Selectable &&
            std::none_of(a.skins.begin(), a.skins.end(), [](const SkinAvailability& s) { return s.gate == CharacterGate::Selectable; })) {
            a.gate = CharacterGate::NotInstalled;
        }
        // A character whose every skin is locked (Wesker, until a boss opens one of his) is locked
        // too, with his skins' text and no progress shown: nothing of him can be played yet.
        if (!a.skins.empty() && a.gate == CharacterGate::Selectable &&
            std::all_of(a.skins.begin(), a.skins.end(), [](const SkinAvailability& s) { return s.gate == CharacterGate::Locked; })) {
            a.gate = CharacterGate::Locked;
            a.unlock_text = a.skins.front().unlock_text;
            a.challenge = {};
        }
        if (!c.skins.empty() && c.skins.front().costume_index >= 0) a.costume_index = c.skins.front().costume_index;
        out.push_back(std::move(a));
    }
    return out;
}

std::vector<std::string> RunController::EvaluateCharacterUnlocks() {
    std::vector<Event> events;
    auto unlocked = ApplyCharacterUnlocks(events);
    for (auto& e : events) Emit(std::move(e));
    return unlocked;
}

std::vector<std::string> RunController::ApplyCharacterUnlocks(std::vector<Event>& events) {
    std::vector<std::string> unlocked;
    auto consider = [&](const std::string& id, const Challenge& challenge, const char* kind) {
        if (challenge.kind == ChallengeKind::None || profile_.unlocked_characters.count(id)) return;
        const ChallengeProgress progress = CheckChallenge(challenge, profile_.stats, &profile_.achievements);
        if (!progress.met()) return;
        profile_.unlocked_characters.insert(id);
        unlocked.push_back(id);
        Event e = MakeEvent(EventType::CharacterUnlocked);
        e.Add(kind, id).Add("challenge", std::string(ChallengeKindName(challenge.kind))).Add("target", progress.target);
        events.push_back(std::move(e));
    };
    for (const CharacterDef& c : content_->characters()) {
        if (!c.enabled) continue;
        consider(c.id, c.unlock, "character");
        for (const SkinDef& s : c.skins) consider(s.id, s.unlock, "skin");
    }
    return unlocked;
}

Result<UnlockReceipt> RunController::PurchaseUnlock(UnlockKind kind, std::string_view id) {
    constexpr std::string_view op = "purchase_unlock";
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "unlocks can only be bought between runs");
    std::int64_t cost = 0;
    bool enabled = false;
    StringSet* target = nullptr;
    switch (kind) {
        case UnlockKind::Character:
            if (const CharacterDef* d = content_->FindCharacter(id)) {
                cost = d->unlock_cost_credits;
                enabled = d->enabled;
                target = &profile_.unlocked_characters;
            }
            break;
        case UnlockKind::Perk:
            if (const PerkDef* d = content_->FindPerk(id)) {
                cost = d->unlock_cost_credits;
                enabled = d->enabled;
                target = &profile_.unlocked_perks;
            }
            break;
        case UnlockKind::Weapon:
            if (const WeaponBaseDef* d = content_->FindWeapon(id)) {
                cost = d->unlock_cost_credits;
                enabled = d->enabled;
                target = &profile_.unlocked_weapons;
            }
            break;
        case UnlockKind::Album:
        case UnlockKind::Voice:
            break;  // PurchaseAlbum, PurchaseVoice: their prices are not in the content
    }
    return BuyUnlock(kind, id, cost, enabled, target);
}

Result<UnlockReceipt> RunController::PurchaseAlbum(std::string_view id, std::int64_t cost) {
    return BuyUnlock(UnlockKind::Album, id, cost, !id.empty(), &profile_.unlocked_albums);
}

Result<UnlockReceipt> RunController::PurchaseVoice(std::string_view id, std::int64_t cost) {
    return BuyUnlock(UnlockKind::Voice, id, cost, !id.empty(), &profile_.unlocked_voices);
}

Result<UnlockReceipt> RunController::BuyUnlock(UnlockKind kind, std::string_view id, std::int64_t cost, bool enabled, StringSet* target) {
    constexpr std::string_view op = "purchase_unlock";
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "unlocks can only be bought between runs");
    const std::string label = std::string(UnlockKindName(kind)) + " '" + std::string(id) + "'";
    if (target == nullptr) return Fail(op, ErrorCode::UnknownId, "unknown " + label);
    if (!enabled) return Fail(op, ErrorCode::Disabled, label + " is not available yet");
    if (cost <= 0) return Fail(op, ErrorCode::NotUnlockable, label + " is unlocked by default");
    if (target->find(id) != target->end()) return Fail(op, ErrorCode::AlreadyUnlocked, label + " is already unlocked");

    const std::string tx = "unlock:" + std::string(UnlockKindName(kind)) + ":" + std::string(id);
    const TxResult r = profile_.credits.Debit(tx, cost);
    if (r == TxResult::AlreadyApplied) {
        target->emplace(id);  // ledger says it was bought: repair the unlock set
        (void)SaveProfile("unlock_repair");
        return Fail(op, ErrorCode::AlreadyUnlocked, label + " was already purchased");
    }
    if (r == TxResult::InsufficientFunds) {
        return Fail(op, ErrorCode::InsufficientFunds,
                    label + " costs " + std::to_string(cost) + ", balance " + std::to_string(profile_.credits.balance()));
    }
    if (r != TxResult::Applied) return Fail(op, ErrorCode::InvalidAmount, std::string(TxResultName(r)));
    target->emplace(id);
    const Status saved = SaveProfile("unlock");
    if (!saved.ok()) {
        profile_.credits.Rollback(tx);
        target->erase(target->find(id));
        return Fail(op, ErrorCode::PersistenceFailed, "unlock rolled back: " + saved.message);
    }
    Event e = MakeEvent(EventType::UnlockPurchased);
    e.Add("kind", UnlockKindName(kind)).Add("id", id).Add("cost", cost).Add("balance", profile_.credits.balance());
    Emit(std::move(e));
    Event c = MakeEvent(EventType::CurrencyChanged);
    c.Add("currency", "credits").Add("delta", -cost).Add("balance", profile_.credits.balance()).Add("tx", tx)
        .Add("reason", "unlock");
    Emit(std::move(c));
    return UnlockReceipt{kind, std::string(id), cost, profile_.credits.balance()};
}

const std::optional<ActiveRunCheckpoint>& RunController::interrupted_run() const {
    return run_.active ? kNoCheckpoint : profile_.active_run;
}

Result<RunSummary> RunController::SettleCheckpoint(const ActiveRunCheckpoint& checkpoint, std::string_view reason) {
    const EconomyConfig& eco = content_->economy();
    const auto amount = static_cast<std::int64_t>(
        std::floor(static_cast<double>(checkpoint.credits_pending) * eco.credits.death_rate));
    RunSummary s;
    s.run_id = checkpoint.run_id;
    s.character_id = checkpoint.character_id;
    s.seed = checkpoint.seed;
    s.completed = false;
    s.end_reason = std::string(reason);
    s.arenas_cleared = checkpoint.arenas_cleared;
    s.total_kills = checkpoint.kills;
    s.credits_pending = checkpoint.credits_pending;
    const TxResult r = BankRunCredits(profile_, checkpoint.run_id, amount);
    s.already_banked = r == TxResult::AlreadyApplied;
    if (r == TxResult::Applied) {
        s.credits_banked = amount;
        ++profile_.stats.runs_failed;
        profile_.stats.best_arena = std::max<std::int64_t>(profile_.stats.best_arena, checkpoint.arenas_cleared);
        profile_.stats.total_kills += checkpoint.kills;
        profile_.stats.credits_earned += amount;
    }
    profile_.active_run.reset();
    (void)EvaluateCharacterUnlocks();
    (void)SaveProfile("settle_interrupted_run");
    Event e;
    e.type = EventType::RunEnded;
    e.run_id = checkpoint.run_id;
    e.Add("reason", reason).Add("completed", false).Add("credits_banked", s.credits_banked)
        .Add("already_banked", s.already_banked).Add("arenas_cleared", s.arenas_cleared);
    Emit(std::move(e));
    return s;
}

Result<RunSummary> RunController::RecoverInterruptedRun() {
    if (run_.active) return Fail("recover_run", ErrorCode::RunInProgress, "a run is active");
    if (!profile_.active_run) return Fail("recover_run", ErrorCode::NoActiveRun, "no interrupted run in the profile");
    const ActiveRunCheckpoint cp = *profile_.active_run;
    return SettleCheckpoint(cp, "interrupted");
}

// ---- run lifecycle -------------------------------------------------------------------------

namespace {

// Spends the loadout budget: one of the character's starting weapons (by category cost),
// then random affordable equipment until nothing fits.
Loadout RollLoadout(const CharacterDef& ch, const Content& content, Rng& rng) {
    const LoadoutConfig& cfg = content.loadouts();
    Loadout out;
    out.budget = cfg.budget;
    if (ch.starting_weapons.empty()) return out;
    // Without a budget there is no roll: the first starting weapon is the sidearm, as before.
    const auto pick = cfg.budget > 0
                          ? static_cast<std::size_t>(rng.UniformInt(0, static_cast<std::int64_t>(ch.starting_weapons.size()) - 1))
                          : std::size_t{0};
    out.weapon_id = ch.starting_weapons[pick];
    std::int64_t cost = cfg.default_weapon_cost;
    if (const WeaponBaseDef* def = content.FindWeapon(out.weapon_id)) {
        const auto it = cfg.weapon_cost.find(WeaponCategoryName(def->category));
        if (it != cfg.weapon_cost.end()) cost = it->second;
    }
    out.spent = std::min(cost, out.budget);
    std::vector<int> counts(cfg.equipment.size(), 0);
    int distinct = 0;
    for (int guard = 0; guard < 64; ++guard) {
        std::vector<std::size_t> options;
        for (std::size_t i = 0; i < cfg.equipment.size(); ++i) {
            const EquipmentDef& e = cfg.equipment[i];
            if (counts[i] >= e.max_count || out.spent + e.cost > out.budget) continue;
            if (!e.for_weapons.empty()) continue;  // a launcher's rounds: no launcher at the start
            // The inventory has few free slots: past the cap only top up what was already picked.
            if (cfg.max_items > 0 && counts[i] == 0 && distinct >= cfg.max_items) continue;
            options.push_back(i);
        }
        if (options.empty()) break;
        const std::size_t i =
            options[static_cast<std::size_t>(rng.UniformInt(0, static_cast<std::int64_t>(options.size()) - 1))];
        if (counts[i] == 0) ++distinct;
        ++counts[i];
        out.spent += cfg.equipment[i].cost;
    }
    for (std::size_t i = 0; i < cfg.equipment.size(); ++i) {
        if (counts[i] > 0) {
            out.items.push_back({cfg.equipment[i].id, cfg.equipment[i].name, counts[i], cfg.equipment[i].game_item});
        }
    }
    return out;
}

}  // namespace

std::string FormatLoadout(const Loadout& loadout, const Content& content) {
    std::string text;
    if (const WeaponBaseDef* def = content.FindWeapon(loadout.weapon_id)) {
        text = def->name;
    } else {
        text = loadout.weapon_id;
    }
    for (const LoadoutItem& item : loadout.items) {
        text += ", " + item.name;
        if (item.count > 1) text += " x" + std::to_string(item.count);
    }
    return text;
}

Status RunController::StartRun(std::string_view character_id, std::uint64_t seed) {
    return StartRun(character_id, seed, std::string_view());
}

Status RunController::StartRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id) {
    return StartRun(character_id, seed, skin_id, std::string_view());
}

Status RunController::StartRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id,
                               std::string_view length_id) {
    return StartRunWith("start_run", character_id, seed, skin_id, length_id, nullptr);
}

DailyPlan RunController::Daily(std::string_view date) const { return PlanDaily(*content_, date); }

bool RunController::DailyOpen(std::string_view date) const {
    if (run_.active || !Daily(date).valid()) return false;
    const DailyRecord* played = profile_.DailyFor(date);
    return played == nullptr || played->attempts == 0 || content_->economy().daily.retries;
}

Status RunController::StartDailyRun(std::string_view date, std::string_view character_id, std::string_view skin_id) {
    constexpr std::string_view op = "start_daily_run";
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "run " + run_.run_id + " has not ended");
    const DailyPlan plan = Daily(date);
    if (!plan.valid()) return Fail(op, ErrorCode::NotEligible, "no daily run for '" + std::string(date) + "'");
    if (!DailyOpen(date)) return Fail(op, ErrorCode::NotEligible, "the daily run of " + plan.date + " was played already");
    const EconomyConfig::Daily& daily = content_->economy().daily;
    std::string_view who = character_id, outfit = skin_id;
    if (daily.fixed_character) {
        if ((!who.empty() && who != plan.character_id) || (!outfit.empty() && outfit != plan.skin_id)) {
            return Fail(op, ErrorCode::NotEligible, "the daily run of " + plan.date + " is played as " + plan.character_id + " (" + plan.skin_id + ")");
        }
        who = plan.character_id;
        outfit = plan.skin_id;
    }
    if (Status s = StartRunWith(op, who, plan.seed, outfit, plan.length_id, &plan); !s.ok()) return s;
    // The attempt counts as it starts (one a day unless retries): a record for the day, its best score kept.
    DailyRecord* record = nullptr;
    for (DailyRecord& r : profile_.daily) {
        if (r.date == plan.date) record = &r;
    }
    if (record == nullptr) {
        profile_.daily.push_back(DailyRecord{});
        record = &profile_.daily.back();
        record->date = plan.date;
    }
    ++record->attempts;
    if (!record->finished) {
        record->character_id = run_.character_id;
        record->skin_id = run_.skin_id;
        record->length_id = run_.length_id;
        record->arena_count = run_.arena_count;
    }
    // The days kept: the newest keep_days (by date; the day started stays).
    std::sort(profile_.daily.begin(), profile_.daily.end(), [](const DailyRecord& a, const DailyRecord& b) { return a.date < b.date; });
    const auto keep = static_cast<std::size_t>(std::max(1, daily.keep_days));
    if (profile_.daily.size() > keep) profile_.daily.erase(profile_.daily.begin(), profile_.daily.end() - static_cast<std::ptrdiff_t>(keep));
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "daily").Add("trigger", "daily_started").Add("date", plan.date).Add("character", run_.character_id)
        .Add("skin", run_.skin_id).Add("length", run_.length_id).Add("seed", std::to_string(plan.seed));
    Emit(std::move(e));
    (void)SaveProfile("start_daily_run");
    return Status::Success();
}

Status RunController::StartCoopDailyRun(std::string_view date) {
    constexpr std::string_view op = "start_coop_daily_run";
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "run " + run_.run_id + " has not ended");
    if (!online_run_) return Fail(op, ErrorCode::NotEligible, "a co-op daily is played online");
    const DailyPlan plan = Daily(date);
    if (!plan.has_partner()) return Fail(op, ErrorCode::NotEligible, "no daily run for two for '" + std::string(date) + "'");
    // Seat 0 the day's character (StartRunWith takes the plan's, opened or not), seat 1 the partner's, both before the run's
    // first arena; each seat's perks the day's for it (EquipSeat).
    if (Status s = StartRunWith(op, plan.character_id, plan.seed, plan.skin_id, plan.length_id, &plan); !s.ok()) return s;
    // A refused partner leaves the run half made: its caller (HostSession::Start) throws the whole controller away.
    return AddSeatAs(op, plan.partner_character_id, plan.partner_skin_id, &plan);
}

Status RunController::AddDailySeat(std::string_view date) {
    constexpr std::string_view op = "add_daily_seat";
    const DailyPlan plan = Daily(date);
    if (!online_run_ || !plan.has_partner() || run_.daily_date != plan.date || SeatCount() < 2)
        return Fail(op, ErrorCode::NotEligible, "no daily run for two for '" + std::string(date) + "' to join");
    const bool partner = SeatCount() % 2 == 1;
    return AddSeatAs(op, partner ? plan.partner_character_id : plan.character_id, partner ? plan.partner_skin_id : plan.skin_id, &plan);
}

bool RunController::CoopDailyOpen(std::string_view date) const {
    if (!Daily(date).has_partner()) return false;
    const DailyRecord* played = profile_.CoopDailyFor(date);
    return played == nullptr || played->attempts == 0 || played->open || content_->economy().daily.retries;
}

Status RunController::SpendCoopDaily(std::string_view date) {
    for (DailyRecord& r : profile_.coop_daily) {
        if (r.date != date || !r.open) continue;
        r.open = false;
        const Status saved = store_ ? store_->Save(profile_) : Status::Success();
        if (!saved.ok()) r.open = true;
        return saved;
    }
    return Status::Success();
}

Status RunController::CountCoopDaily(std::string_view date, int seat) {
    constexpr std::string_view op = "count_coop_daily";
    const DailyPlan plan = Daily(date);
    if (!plan.has_partner() || seat < 0 || seat > 3)
        return Fail(op, ErrorCode::NotEligible, "no daily run for two for '" + std::string(date) + "'");
    if (!CoopDailyOpen(date)) return Fail(op, ErrorCode::NotEligible, "the daily run for two of " + plan.date + " was played already");
    const EconomyConfig& eco = content_->economy();
    const Profile previous = profile_;
    DailyRecord* record = nullptr;
    for (DailyRecord& r : profile_.coop_daily) {
        if (r.date == plan.date) record = &r;
    }
    if (record == nullptr) {
        profile_.coop_daily.push_back(DailyRecord{});
        record = &profile_.coop_daily.back();
        record->date = plan.date;
    }
    if (!record->open) ++record->attempts;  // the same try again after a fault in its first arena
    record->open = true;
    if (!record->finished) {
        record->character_id = seat % 2 == 0 ? plan.character_id : plan.partner_character_id;
        record->skin_id = seat % 2 == 0 ? plan.skin_id : plan.partner_skin_id;
        record->length_id = plan.length_id;
        const auto* length = eco.ladder.enabled ? eco.ladder.Find(plan.length_id) : nullptr;
        record->arena_count = length != nullptr ? length->arenas : 0;
    }
    std::sort(profile_.coop_daily.begin(), profile_.coop_daily.end(), [](const DailyRecord& a, const DailyRecord& b) { return a.date < b.date; });
    const auto keep = static_cast<std::size_t>(std::max(1, eco.daily.keep_days));
    if (profile_.coop_daily.size() > keep)
        profile_.coop_daily.erase(profile_.coop_daily.begin(), profile_.coop_daily.end() - static_cast<std::ptrdiff_t>(keep));
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) {
        profile_ = previous;
        return saved;
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "daily").Add("trigger", "coop_daily_started").Add("date", plan.date).Add("seat", seat)
        .Add("character", seat == 0 ? plan.character_id : plan.partner_character_id).Add("length", plan.length_id);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::StartStyleRun(std::string_view character_id, std::uint64_t seed, std::string_view skin_id) {
    constexpr std::string_view op = "start_style_run";
    if (!content_->economy().style.enabled) return Fail(op, ErrorCode::NotEligible, "the style mode is off in economy.json");
    if (Status s = StartRunWith(op, character_id, seed, skin_id, {}, nullptr, true); !s.ok()) return s;
    const EconomyConfig::Style& st = content_->economy().style;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "style").Add("trigger", "style_started").Add("character", run_.character_id).Add("skin", run_.skin_id)
        .Add("stages", run_.arena_count).Add("seconds", st.seconds).Add("seed", std::to_string(seed));
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::StartRunWith(std::string_view op, std::string_view character_id, std::uint64_t seed,
                                   std::string_view skin_id, std::string_view length_id, const DailyPlan* daily, bool style) {
    if (run_.active) return Fail(op, ErrorCode::RunInProgress, "run " + run_.run_id + " has not ended");
    const CharacterDef* ch = nullptr;
    const SkinDef* skin = nullptr;
    const EconomyConfig& eco = content_->economy();
    if (daily != nullptr && eco.daily.fixed_character) {
        // The day's character and outfit, open or not, its mod here or not: everyone plays the same (a tester's is never
        // drawn; a mod's from EconomyConfig::Daily::mods_from on, worn in its costume slot's own model without its files).
        ch = content_->FindCharacter(character_id);
        skin = ch != nullptr ? FindSkin(*ch, skin_id) : nullptr;
        if (ch == nullptr || skin == nullptr || !ch->enabled || ch->tester_only) {
            return Fail(op, ErrorCode::UnknownId, "the daily run's character '" + std::string(character_id) + "' (" + std::string(skin_id) + ") is not playable");
        }
    } else if (Status s = CheckPlayable(op, character_id, skin_id, ch, skin, 0); !s.ok()) {
        return s;
    }
    // The ladder's length (EconomyConfig::Ladder): the first one unless named; a daily's whatever the profile opened. A style
    // run has none: its stages (EconomyConfig::Style).
    const EconomyConfig::Ladder::Length* length = nullptr;
    const bool endless = !style && daily == nullptr && eco.ladder.enabled && eco.ladder.endless.Is(length_id);
    if (endless) {
        if (!EndlessOpen()) return Fail(op, ErrorCode::Locked, "run length '" + eco.ladder.endless.id + "' is locked");
    } else if (eco.ladder.enabled && !style) {
        length = length_id.empty() ? &eco.ladder.lengths.front() : eco.ladder.Find(length_id);
        if (length == nullptr) return Fail(op, ErrorCode::UnknownId, "unknown run length '" + std::string(length_id) + "'");
        if (daily == nullptr && !LengthOpen(*length)) return Fail(op, ErrorCode::Locked, "run length '" + length->id + "' is locked");
    }
    const RouteDef* start = content_->FindRoute(eco.run.starting_route);
    if (start == nullptr || !start->enabled || start->enemy_budget <= 0) {
        return Fail(op, ErrorCode::InvalidEncounter, "starting route '" + eco.run.starting_route + "' is not playable");
    }
    if (profile_.active_run) (void)SettleCheckpoint(*profile_.active_run, "interrupted");

    RunState fresh;
    fresh.active = true;
    fresh.run_id = RunIdFor(profile_.next_run_number);
    fresh.seed = seed;
    fresh.phase = Phase::Idle;
    fresh.own_wallets = own_wallets_;
    // The finale's arena is added when the run earns it (CompleteArena).
    // Endless: its map reaches its first boss; it grows as the run goes (ExtendEndless).
    fresh.arena_count = style      ? std::max(1, eco.style.stages)
                        : endless ? std::max(1, eco.ladder.endless.boss_every)
                        : length != nullptr ? length->arenas
                                            : eco.run.arena_count;
    fresh.length_id = endless ? eco.ladder.endless.id : length != nullptr ? length->id : std::string();
    if (daily != nullptr) fresh.daily_date = daily->date;
    fresh.style = style;
    // Ascension: the profile's pick (an online run: the host's, its throwaway profile a copy of theirs); never in a daily or
    // style run (the user's page: "The daily and style runs have no levels").
    fresh.ascension = daily == nullptr && !style ? AscensionPick() : 0;
    fresh.route_id = start->id;
    fresh.route_chosen = true;  // the first arena uses the starting route
    fresh.rules_changed = !rules_changed_.empty();  // the Cheaters workshop: changed rule files keep it off the boards
    fresh.enhanced_movement = enhanced_movement_;   // Enhanced Movement in the game: the boards' WITH EM side
    fresh.unranked = profile_.unranked_pick;        // RANKING's pick (UNRANKED: mods free, never on the boards), fixed now
    // RANDOM (rm/random_pick.h): the seats it drew for this start, and the next draw's "not this one again".
    fresh.random_seats = std::exchange(next_random_seats_, 0);
    if (fresh.random_seats != 0 && !next_random_drawn_.empty()) profile_.random_last = next_random_drawn_;
    next_random_drawn_.clear();
    run_ = std::move(fresh);
    run_developer_ = false;  // MarkDeveloperRun: each run its own
    run_start_at_ = 0;       // StartAtArena: each run its own
    ach_arena_.clear();
    ach_run_.clear();
    streams_.emplace(Streams{
        Rng::Derive(seed, streams::kReward),
        Rng::Derive(seed, streams::kRoute),
        Rng::Derive(seed, streams::kLoot),
        Rng::Derive(seed, streams::kShop),
        Rng::Derive(seed, streams::kCombat),
        Rng::Derive(seed, streams::kLoadout),
        Rng::Derive(seed, streams::kDirector),
    });
    SetUpSeat(*ch, *skin);
    run_.keys = eco.keys.enabled ? eco.keys.start : 0;
    run_.nightmares = NightmareRuns();  // its boss arenas: a simple boss and a Nightmare, drawn by the seed (BossOfferAt)
    if (endless) {
        run_.run_map = EndlessMap(run_.arena_count, streams_->route);
    } else if (length != nullptr) {
        // Every shorter length's bosses at their arenas, its own at its end (each its easy boss,
        // then its alternates too once the easy one is beaten); the finale's arena after them,
        // played only when the run earns it.
        RunMapPlan plan;
        plan.layers = run_.arena_count;
        if (bosses_) {
            // A daily run: every tier's bosses, easy and hard, and no finale: the same map for everyone.
            const bool finale = daily == nullptr && FinalePossible(*length) && BossAllowed(eco.ladder.finale.boss);
            // Online, only the bosses made to work there (RunControllerOptions::boss_stages, 2026-12-09): a length whose
            // choices are all left out has a regular arena there, its champion fight with champions.
            const auto choices = [&](const EconomyConfig::Ladder::Length& tier) {
                if (run_.nightmares) {
                    const nightmare::Offer offer = BossOfferAt(tier.arenas);
                    std::vector<int> two;
                    if (offer.simple >= 0) two.push_back(offer.simple);
                    if (offer.hard >= 0) two.push_back(offer.hard);
                    return two;
                }
                return AllowedBosses(daily != nullptr ? DailyBossChoices(tier) : BossChoices(tier));
            };
            plan.layers += finale ? 1 : 0;
            for (const auto* tier : eco.ladder.BossTiers(length->id)) {
                if (tier != length) plan.earlier_bosses[tier->arenas] = choices(*tier);
            }
            plan.bosses = choices(*length);
            plan.finale = finale ? eco.ladder.finale.boss : -1;
            plan.boss_width = std::max(BossWidth(plan), run_.nightmares ? 2 : 0);
        }
        if (daily == nullptr) LineUpMaps(plan);  // a daily run: the same map for everyone, whatever they played
        run_.run_map = GenerateRunMap(*content_, streams_->route, MapPool(), first_arena_, plan);
    } else {
        // A style run's stages, every one a regular arena (MapPool leaves the boss maps out of it), or a run with no ladder.
        RunMapPlan plan;
        plan.layers = run_.arena_count;
        LineUpMaps(plan);
        run_.run_map = GenerateRunMap(*content_, streams_->route, MapPool(), first_arena_, plan);
    }
    MarkNightmares(0);
    MarkChampions(0);
    MarkRouteChampions(seed);
    // Its own stream: planning the guests never shifts the run map or anything else.
    Rng rosters = Rng::Derive(seed, streams::kRoster);
    PlanRunRosters(*content_, rosters, run_.run_map, online_run_);
    PlanNewEnemiesBefore(seed);  // an Ascension band's heavyweights, before the break-ins avoid them
    Rng breakIns = Rng::Derive(seed, streams::kBreakIn);
    if (break_ins_) PlanBreakIns(*content_, breakIns, run_.run_map, AscensionBreakIns());
    PlanNewEnemiesAfter(seed);  // the mods folder's enemies, plagas and variants (the New Enemies workshop)
    // "?" stops (rm/stops.h): never in a style run (the user's answers: style "no"); online since 2026-12-09 (the Online:
    // What's Next workshop, q-stops "next"), from its own pool and never on its last layer.
    if (!style) MarkStops(*content_, Stops(), seed, run_.run_map, 1, StopsUntil(), daily == nullptr ? FreshMaps() : std::set<int>{});
    PlanBingo(seed);  // Project Bingo's enemies, around all of it
    // Night and fog (the New Maps and Arenas workshop): solo, together, daily and style alike.
    Rng looks = Rng::Derive(seed, streams::kLook);
    PlanLooks(*content_, looks, run_.run_map, 0, online_run_);
    last_summary_.reset();
    ++profile_.next_run_number;
    ++profile_.stats.runs_started;

    Event e = MakeEvent(EventType::RunStarted);
    e.Add("character", ch->id).Add("seed", std::to_string(seed)).Add("rng_version", kRngVersion)
        .Add("arena_count", run_.arena_count).Add("route", start->id).Add("map", PlannedMapKey())
        .Add("capabilities", caps_.ToString())
        .Add("weapon_mode", WeaponIdMode() ? std::string_view("by_weapon_id") : kSidearmSlot)
        .Add("skin", skin->id).Add("length", run_.length_id).Add("loadout_weapon", run_.loadout.weapon_id)
        .Add("loadout", FormatLoadout(run_.loadout, *content_)).Add("loadout_spent", run_.loadout.spent);
    if (daily != nullptr) e.Add("daily", daily->date);
    if (style) e.Add("style", true);
    if (run_.ascension > 0) e.Add("ascension", run_.ascension);
    for (const auto& [key, value] : environment_) e.Add(key, value);
    Emit(std::move(e));
    EquipSeat(*ch);
    UpdateCheckpoint();
    (void)SaveProfile("start_run");
    return Status::Success();
}

Status RunController::CheckPlayable(std::string_view op, std::string_view character_id, std::string_view skin_id,
                                    const CharacterDef*& ch, const SkinDef*& skin, int seat) const {
    const OnlineSeatContext* online = OnlineContext(seat);
    ch = content_->FindCharacter(character_id);
    CharacterGate gate = CheckCharacter(ch, online ? online->unlocked_characters : profile_.unlocked_characters);
    if (ch != nullptr && ch->tester_only && !tester_characters_) gate = CharacterGate::Disabled;  // not on this install
    switch (gate) {
        case CharacterGate::Unknown:
            return Fail(op, ErrorCode::UnknownId, "unknown character '" + std::string(character_id) + "'");
        case CharacterGate::Disabled:
            return Fail(op, ErrorCode::Disabled, "character '" + std::string(character_id) + "' is not available yet");
        case CharacterGate::Locked:
            return Fail(op, ErrorCode::Locked, "character '" + std::string(character_id) + "' is locked");
        case CharacterGate::Selectable:
        case CharacterGate::NotInstalled: break;  // a skin's gate only
    }
    skin = FindSkin(*ch, skin_id);
    if (skin == nullptr) {
        return Fail(op, ErrorCode::UnknownId, "unknown skin '" + std::string(skin_id) + "' for " + ch->id);
    }
    CharacterGate skinGate = online ? CheckSkin(*skin, online->unlocked_characters) : SkinGate(*skin);
    if (online && skinGate == CharacterGate::Selectable && skin->mod && !online->installed_mod_skins.count(skin->id))
        skinGate = CharacterGate::NotInstalled;
    switch (skinGate) {
        case CharacterGate::Locked: return Fail(op, ErrorCode::Locked, "skin '" + skin->id + "' is locked");
        case CharacterGate::NotInstalled:
            return Fail(op, ErrorCode::NotEligible, "skin '" + skin->id + "' needs its mod (" + skin->mod->name + ")");
        default: break;
    }
    if (online) {
        // Validate exactly what EquipSeat will grant. Silent fallback to the
        // host's profile or silently skipped invalid selections is not safe.
        const CharacterDef effective = ApplySkin(*ch, *skin);
        const std::array<PerkCategory, 3> categories{PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support};
        StringMap<int> owned;
        auto validate = [&](const std::string& id, PerkCategory category, bool isDefault) -> Status {
            if (id.empty()) return Status::Success();
            const PerkDef* def = content_->FindPerk(id);
            if (!def || def->category != category)
                return Status::Error(ErrorCode::NotEligible, "invalid online equipped perk '" + id + "'");
            PerkGateInput input;
            input.character = &effective;
            input.capabilities = &caps_;
            input.unlocked_perks = &online->unlocked_perks;
            input.owned = &owned;
            input.curses = CursePolicy::Exclude;
            input.ignore_unlock = isDefault;
            if (CheckPerk(*def, input) != PerkGate::Eligible)
                return Status::Error(ErrorCode::NotEligible, "online equipped perk '" + id + "' is not eligible");
            owned[id] = 1;
            return Status::Success();
        };
        for (std::size_t i = 0; i < categories.size(); ++i) {
            const bool defaultStyle = i == 0 && online->equipped[i].empty();
            const std::string& id = defaultStyle ? ch->starting_passive : online->equipped[i];
            if (Status s = validate(id, categories[i], defaultStyle); !s.ok()) return s;
        }
        if (!effective.starting_passive.empty() && !owned.count(effective.starting_passive)) {
            const PerkDef* passive = content_->FindPerk(effective.starting_passive);
            if (!passive) return Status::Error(ErrorCode::UnknownId, "online skin passive is unavailable");
            if (Status s = validate(passive->id, passive->category, true); !s.ok()) return s;
        }
    }
    return Status::Success();
}

void RunController::SetUpSeat(const CharacterDef& ch, const SkinDef& skin) {
    run_.character_id = ch.id;
    run_.skin_id = skin.id;
    run_.character = ApplySkin(ch, skin);
    run_.loadout = RollLoadout(run_.character, *content_, streams_->loadout);
    // A build's own handgun is the run's pistol, in the rolled one's place (MrPatriot's report "Character Loadout Problems
    // Found", 2026-12-09: Agent Ada, "Her own Px4", started with her M92F beside it).
    const SkinBuild& build = run_.character.build;
    const WeaponBaseDef* own = build.starting_weapon.empty() ? nullptr : content_->FindWeapon(build.starting_weapon);
    const WeaponBaseDef* rolled = content_->FindWeapon(run_.loadout.weapon_id);
    if (own != nullptr && rolled != nullptr && own->id != rolled->id && own->category == WeaponCategory::Handgun &&
        rolled->category == WeaponCategory::Handgun) {
        run_.loadout.weapon_id = own->id;
    }
}

void RunController::EquipSeat(const CharacterDef& character) {
    const CharacterDef* ch = &character;
    const EconomyConfig& eco = content_->economy();
    // Unspent loadout points become supplies (the run's starting supplies once, with the first seat; with own wallets each
    // player has their part of it). Ascension's Empty start: none at all.
    // Hand out leftover units in seat order so three wallets still receive the full starting balance.
    const std::int64_t team_start = run_.own_wallets
        ? eco.run.starting_supplies / wallet_players_ + (run_.active_seat < eco.run.starting_supplies % wallet_players_ ? 1 : 0)
        : run_.active_seat == 0 ? eco.run.starting_supplies : 0;
    const std::int64_t starting_supplies = Ascension().empty_start
                                               ? 0
                                               : team_start +
                                                     std::max<std::int64_t>(run_.loadout.budget - run_.loadout.spent, 0) +
                                                     std::max<std::int64_t>(run_.character.build.starting_supplies, 0);
    const std::string start_tx = SeatTx(run_, "start");
    if (run_.supplies.Credit(start_tx, starting_supplies) == TxResult::Applied && starting_supplies > 0) {
        Event c = MakeEvent(EventType::CurrencyChanged);
        c.Add("currency", "supplies").Add("delta", starting_supplies).Add("balance", run_.supplies.balance())
            .Add("tx", start_tx).Add("reason", "starting_supplies");
        Emit(std::move(c));
    }
    // Only the rolled weapon (the pistol): every other gun comes from supply perks, rewards or
    // the shop, so the run's weapon list matches what is really in the player's hands.
    if (!run_.loadout.weapon_id.empty()) {
        // The build's own starting gun is this very gun (Midnight Wesker's P8, Josh's SIG 556): its rarity and starting
        // level go on it.
        const SkinBuild& own = run_.character.build;
        const bool buildGun = own.starting_weapon == run_.loadout.weapon_id;
        const Rarity rarity = buildGun ? ParseRarity(own.starting_weapon_rarity).value_or(Rarity::Common) : Rarity::Common;
        WeaponInstance start = rarity == Rarity::Common
                                   ? MakeStartingWeapon(run_.loadout.weapon_id, NextInstanceId())
                                   : GenerateWeapon(streams_->loot, *content_, caps_, run_.loadout.weapon_id, rarity, NextInstanceId(),
                                                    BuildElements(run_.loadout.weapon_id));
        if (buildGun && own.starting_weapon_level > 1) {
            const int most = own.Uncapped(start.base_id, "") ? own.starting_weapon_level : std::max(1, content_->economy().upgrades.max_level);
            start.level = std::clamp(own.starting_weapon_level, 1, std::max(1, most));
        }
        GrantWeapon(std::move(start), "starting_weapon");
    }
    // The skin's build may hand over a weapon of its own (a rolled rarity, e.g. a legendary).
    const SkinBuild& build = run_.character.build;
    if (!build.starting_weapon.empty() && build.starting_weapon != run_.loadout.weapon_id) {
        const Rarity rarity = ParseRarity(build.starting_weapon_rarity).value_or(Rarity::Common);
        WeaponInstance w = rarity == Rarity::Common
                               ? MakeStartingWeapon(build.starting_weapon, NextInstanceId())
                               : GenerateWeapon(streams_->loot, *content_, caps_, build.starting_weapon, rarity, NextInstanceId(),
                                                BuildElements(build.starting_weapon));
        // Its level from the start (SkinBuild::starting_weapon_level), within the upgrades' most for it.
        if (build.starting_weapon_level > 1) {
            const int most = build.Uncapped(w.base_id, "") ? build.starting_weapon_level : std::max(1, content_->economy().upgrades.max_level);
            w.level = std::clamp(build.starting_weapon_level, 1, std::max(1, most));
        }
        // Queued, not placed at once: the adapter first cuts the game's loadout down to the gun in
        // hand (which may be this very gun) and then hands the queue over.
        const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
        if (base != nullptr && base->game_item >= 0 && caps_.Has(cap::kInventory)) {
            run_.item_grants.push_back(ItemGrant{base->game_item, 1, "build"});
        }
        GrantWeapon(std::move(w), "build");
    }
    // The build's starting items (Business Sheva's rounds), queued with its guns.
    if (caps_.Has(cap::kInventory)) {
        for (const auto& [item, count] : build.starting_items) run_.item_grants.push_back(ItemGrant{item, count, "build"});
    }
    // More of the build's guns (the tester's Gatling and rocket launcher), at common rarity, queued
    // the same way.
    for (const std::string& id : build.more_starting_weapons) {
        if (id == run_.loadout.weapon_id || id == build.starting_weapon) continue;
        WeaponInstance w = MakeStartingWeapon(id, NextInstanceId());
        const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
        if (base != nullptr && base->game_item >= 0 && caps_.Has(cap::kInventory)) {
            run_.item_grants.push_back(ItemGrant{base->game_item, 1, "build"});
        }
        GrantWeapon(std::move(w), "build");
    }
    // The menu's choice, one perk per category (the style slot falls back to the character's
    // own trait); the skin's trait is granted separately below.
    std::vector<std::string> equipped;
    bool dayPerks = false;
    // A daily run with the day's perks (EconomyConfig::Daily::fixed_perks): those, whatever the menu's; DAILY FOR TWO's
    // partner seat (seat 1 of an online daily) the day's for the partner, whatever its player's lobby picks were.
    if (!run_.daily_date.empty() && content_->economy().daily.fixed_perks) {
        const DailyPlan day = PlanDaily(*content_, run_.daily_date);
        const bool partnerSeat = online_run_ && run_.active_seat % 2 == 1;  // seat 3 of a group too (AddDailySeat)
        if (const auto& perks = partnerSeat ? day.partner_perks : day.perks; !perks.empty()) {
            equipped = perks;
            dayPerks = true;
        }
    }
    if (!dayPerks) {
        if (const OnlineSeatContext* online = OnlineContext(run_.active_seat)) {
            for (std::size_t i = 0; i < online->equipped.size(); ++i) {
                const std::string& id = i == 0 && online->equipped[i].empty() ? ch->starting_passive : online->equipped[i];
                if (!id.empty()) equipped.push_back(id);
            }
        } else {
            equipped = EquippedPerks(ch->id);
        }
    }
    // The trait granted below: a skin's own trait (a 'skin' perk, in no menu) always; the character's own only while the
    // style slot holds it, as PERKS shows it (MrPatriot's report "Claire Biker Charge Problem", 2026-12-08: "Claire has her
    // Biker Charge even when you don't choose that perk": a skin without a trait of its own handed over the character's
    // whatever the slot held, since 2026-10-28). A daily run's drawn perks keep it: the day never draws it, the run has it.
    const std::string& trait = run_.character.starting_passive;  // ApplySkin: the skin's trait, else the character's
    const bool traitGranted = !trait.empty() && (trait != ch->starting_passive || dayPerks ||
                                                 std::find(equipped.begin(), equipped.end(), trait) != equipped.end());
    for (const std::string& id : equipped) {
        if (id == trait) continue;  // granted as the starting passive below
        (void)GrantPerk(id, "equipped", CursePolicy::Exclude, true);
    }
    if (traitGranted) {
        const Status s = GrantPerk(run_.character.starting_passive, "starting_passive", CursePolicy::Exclude, true);
        if (!s.ok()) {
            Event w = MakeEvent(EventType::Error, EventLevel::Info);
            w.Add("operation", "starting_passive").Add("code", ErrorCodeName(s.code)).Add("message", s.message);
            Emit(std::move(w));
        }
    }
    // A perk's rule with its cost changes the run's build (Boulder Puncher, Superior Being).
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def != nullptr && def->build) ApplyPerkBuild(run_.character.build, *def->build);
    }
    // Ascension's Cursed start: one of the "?" stops' curses, each player its own; a kind first (Frailty, Dull Blades, Empty
    // Pockets, Marked, Shaky Hands: a curse's name before its ':'), then one of that kind.
    if (Ascension().cursed_start) GrantAscensionCurse();
    // Charms (CharmDef): one's special fills an empty special slot, and each is handed over (the adapter
    // puts it in a cell of the grid, with its picture and name).
    ApplyCharmSpecial(run_.character.build);
    if (caps_.Has(cap::kInventory)) {
        for (const CharmDef& charm : run_.character.build.charms) {
            run_.item_grants.push_back(ItemGrant{charm.game_item, 1, "charm:" + charm.id});
        }
    }
}

void RunController::GrantAscensionCurse() {
    std::vector<std::vector<std::string>> kinds;
    std::vector<std::string> names;
    // Stops(): an online run's own (OnlineStops: only the curses that work between two machines, PerkWorksOnline).
    for (const std::string& id : Stops().curses) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr || CheckPerk(*def, MakeGateInput(CursePolicy::Only)) != PerkGate::Eligible) continue;
        const std::string kind = def->name.substr(0, def->name.find(':'));
        const auto at = std::find(names.begin(), names.end(), kind);
        if (at == names.end()) {
            names.push_back(kind);
            kinds.push_back({id});
        } else {
            kinds[static_cast<std::size_t>(at - names.begin())].push_back(id);
        }
    }
    if (kinds.empty()) return;
    Rng rng = Rng::Derive(run_.seed, "ascension_curse:" + std::to_string(run_.active_seat));
    const auto& kind = kinds[rng.Index(kinds.size())];
    std::string curse = kind[rng.Index(kind.size())];
    // The last one drawn with no arena cleared since comes again (the Frailty Rework workshop, "It sticks until you clear an
    // arena"). Online too since 2026-12-28 (desk next-things-for-online's "Online: the next batch"): each seat its own player's,
    // as their PC's profile keeps it (OnlineSeatContext::kept_curse, from the lobby's selection); the host's copy of the profile
    // is never saved, so each PC records its own player's drawn curse and lets it go at a cleared arena (KeepOnlineCurse,
    // RecordOnlineEarnings).
    const auto seat = static_cast<std::size_t>(std::max(0, run_.active_seat));
    const OnlineSeatContext* online = online_run_ ? OnlineContext(run_.active_seat) : nullptr;
    auto& kept = profile_.ascension.kept_curse;
    if (!online_run_ && kept.size() <= seat) kept.resize(seat + 1);
    const std::string keptNow = online_run_ ? (online != nullptr ? online->kept_curse : std::string()) : kept[seat];
    const bool stands = !keptNow.empty() && std::any_of(kinds.begin(), kinds.end(), [&](const std::vector<std::string>& k) {
        return std::find(k.begin(), k.end(), keptNow) != k.end();
    });
    if (stands) {
        curse = keptNow;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "ascension").Add("trigger", "curse_kept").Add("perk", curse).Add("seat", run_.active_seat);
        Emit(std::move(e));
    }
    if (!online_run_) kept[seat] = curse;
    if (const Status st = GrantPerk(curse, "ascension", CursePolicy::Only, true); !st.ok()) EmitError("ascension_curse", st);
}

void RunController::ReleaseKeptCurse() {
    // Another run's clear leaves it for the next Cursed start. Online each PC lets its own player's go (RecordOnlineEarnings).
    if (online_run_ || !Ascension().cursed_start) return;
    // Its own players': a solo run's clear leaves a split-screen partner's.
    auto& kept = profile_.ascension.kept_curse;
    for (std::size_t seat = 0; seat < kept.size() && static_cast<int>(seat) < SeatCount(); ++seat) kept[seat].clear();
    while (!kept.empty() && kept.back().empty()) kept.pop_back();
}

// ---- local co-op (ROADMAP M10) -------------------------------------------------------------

int RunController::SeatCount() const {
    if (!run_.active) return 0;
    return run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
}

Status RunController::ActivateSeat(int seat) {
    if (seat == run_.active_seat) return Status::Success();
    const int count = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
    if (seat < 0 || seat >= count) return Status::Error(ErrorCode::InvalidIndex, "no seat " + std::to_string(seat));
    SwapSeat(run_, run_.seats[static_cast<std::size_t>(run_.active_seat)]);  // the active seat waits
    SwapSeat(run_, run_.seats[static_cast<std::size_t>(seat)]);              // `seat` comes in
    run_.active_seat = seat;
    return Status::Success();
}

Status RunController::AddSeat(std::string_view character_id, std::string_view skin_id) {
    return AddSeatAs("add_seat", character_id, skin_id, nullptr);
}

Status RunController::AddSeatAs(std::string_view op, std::string_view character_id, std::string_view skin_id, const DailyPlan* day) {
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    // A daily run is played alone, but DAILY FOR TWO's partner seat (StartCoopDailyRun): online, the plan's own partner.
    // A group of three or four (AddDailySeat): seat 2 the day's character again, seat 3 the partner's.
    const int joining = SeatCount();
    const bool partnerTurn = joining % 2 == 1;
    const bool coopPartner = day != nullptr && online_run_ && run_.daily_date == day->date && day->has_partner() && joining >= 1 &&
                             character_id == (partnerTurn ? day->partner_character_id : day->character_id) &&
                             skin_id == (partnerTurn ? day->partner_skin_id : day->skin_id);
    if (!run_.daily_date.empty() && !coopPartner) return Fail(op, ErrorCode::NotEligible, "a daily run is played alone");
    if (run_.style) return Fail(op, ErrorCode::NotEligible, "a style run is played alone");
    if (run_.phase != Phase::Idle || run_.arena_index != 0) {
        return Fail(op, ErrorCode::WrongPhase, "a player joins before the run's first arena");
    }
    const int count = SeatCount();
    if (count >= content_->economy().coop.max_players) {
        return Fail(op, ErrorCode::NotEligible, "the run has " + std::to_string(count) + " players already");
    }
    const CharacterDef* ch = nullptr;
    const SkinDef* skin = nullptr;
    if (coopPartner) {
        // The day's partner and outfit, opened or not, its mod here or not (as StartRunWith takes the day's own).
        ch = content_->FindCharacter(character_id);
        skin = ch != nullptr ? FindSkin(*ch, skin_id) : nullptr;
        if (ch == nullptr || skin == nullptr || !ch->enabled || ch->tester_only)
            return Fail(op, ErrorCode::UnknownId, "the daily run's partner '" + std::string(character_id) + "' (" + std::string(skin_id) + ") is not playable");
    } else if (Status s = CheckPlayable(op, character_id, skin_id, ch, skin, count); !s.ok()) {
        return s;
    }
    // Two outfits in one game costume slot are worn together: the slot's first player wears its archive and a later one their
    // own look beside it (rm/costume_looks.h; 2026-12-07, Piers, a mod in S.T.A.R.S. Barry's slot 16, with Barry), on one
    // machine and online alike.
    if (run_.seats.empty()) {
        run_.seats.resize(1);  // seat 0, the active one: its state is in the run's fields
        run_.seat_status.resize(1);
    }
    run_.seats.emplace_back();
    run_.seat_status.emplace_back();
    const int seat = count;
    const int previous = run_.active_seat;
    (void)ActivateSeat(seat);
    SetUpSeat(*ch, *skin);
    Event e = MakeEvent(EventType::PlayerJoined);
    e.Add("character", ch->id).Add("skin", skin->id).Add("loadout_weapon", run_.loadout.weapon_id)
        .Add("loadout", FormatLoadout(run_.loadout, *content_)).Add("loadout_spent", run_.loadout.spent);
    Emit(std::move(e));
    EquipSeat(*ch);
    (void)ActivateSeat(previous);
    UpdateCheckpoint();
    (void)SaveProfile("add_seat");
    return Status::Success();
}

bool RunController::SeatDown(int seat) const {
    return seat >= 0 && static_cast<std::size_t>(seat) < run_.seat_status.size() &&
           run_.seat_status[static_cast<std::size_t>(seat)].down;
}

std::vector<int> RunController::ConsumeRevivedSeats() {
    std::vector<int> out;
    for (std::size_t i = 0; i < run_.seat_status.size(); ++i) {
        if (!run_.seat_status[i].revive) continue;
        run_.seat_status[i].revive = false;
        out.push_back(static_cast<int>(i));
    }
    return out;
}

RunState::SeatStatus* RunController::ActiveSeatStatus() {
    const auto i = static_cast<std::size_t>(run_.active_seat);
    return i < run_.seat_status.size() ? &run_.seat_status[i] : nullptr;
}

const RunState::SeatStatus* RunController::ActiveSeatStatus() const {
    const auto i = static_cast<std::size_t>(run_.active_seat);
    return i < run_.seat_status.size() ? &run_.seat_status[i] : nullptr;
}

bool RunController::EverySeatChoseReward() const {
    if (!run_.reward_chosen) return false;
    for (std::size_t i = 0; i < run_.seats.size(); ++i) {
        if (static_cast<int>(i) != run_.active_seat && !run_.seats[i].reward_chosen) return false;
    }
    return true;
}

bool RunController::EverySeatLeftShop() const {
    for (const RunState::SeatStatus& s : run_.seat_status) {
        if (!s.shop_done) return false;
    }
    return true;
}

Status RunController::AbandonRun(double now) {
    if (!run_.active) return Fail("abandon_run", ErrorCode::NoActiveRun, "no active run");
    if (run_.phase == Phase::RunComplete || run_.phase == Phase::RunFailed) {
        return Fail("abandon_run", ErrorCode::WrongPhase, "run already finished; call EndRun");
    }
    FailRun(now, "abandoned");
    return Status::Success();
}

void RunController::FailRun(double now, std::string_view reason) {
    if (run_.phase == Phase::ArenaActive) {
        if (ArenaMetrics* a = CurrentArena()) {
            a->end_time = now;
            if (reason == "died") ++a->deaths;
            const RouteDef* route = Route();
            const double mult = route != nullptr ? route->credit_mult : 1.0;
            const std::int64_t partial = RoundAmount(
                static_cast<double>(content_->economy().credits.per_kill * a->player_kills) * mult * RunCreditsMult());
            a->credits_accrued += partial;
            run_.credits_pending += partial;
        }
    }
    run_.phase = Phase::RunFailed;
    run_.end_reason = std::string(reason);
    ForEachSeat([this](int) {
        run_.reward_offer.clear();
        run_.shop_offers.clear();
    });
    run_.route_choices.clear();
    UpdateCheckpoint();
    (void)SaveProfile("run_failed");
}

Status RunController::OnPlayerDied(double now) {
    if (!run_.active) return Fail("player_died", ErrorCode::NoActiveRun, "no active run");
    if (run_.phase == Phase::RunComplete || run_.phase == Phase::RunFailed) {
        return Fail("player_died", ErrorCode::WrongPhase, "run already finished");
    }
    if (SeatCount() > 1) {
        RunState::SeatStatus* status = ActiveSeatStatus();
        if (status != nullptr && !status->down) {
            status->down = true;
            if (run_.phase == Phase::ArenaActive) {
                if (ArenaMetrics* a = CurrentArena()) ++a->deaths;
            }
            Event d = MakeEvent(EventType::PlayerDamaged);
            d.Add("down", true);
            Emit(std::move(d));
        }
        bool everyone = true;
        for (const RunState::SeatStatus& s : run_.seat_status) everyone = everyone && s.down;
        if (!everyone) {
            UpdateCheckpoint();
            return Status::Success();
        }
    }
    FailRun(now, "died");
    Event e = MakeEvent(EventType::PlayerDamaged);
    e.Add("died", true).Add("pending_credits", run_.credits_pending);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::BeginArena(double now) {
    constexpr std::string_view op = "begin_arena";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    const bool first = run_.phase == Phase::Idle && run_.arena_index == 0;
    const bool next = run_.phase == Phase::RouteSelection && run_.route_chosen;
    if (!first && !next) {
        return Fail(op, ErrorCode::WrongPhase,
                    "BeginArena needs a fresh run or a chosen route (phase " + std::string(PhaseName(run_.phase)) + ")");
    }
    if (run_.arena_index >= run_.arena_count) return Fail(op, ErrorCode::WrongPhase, "all arenas already played");
    const RouteDef* route = Route();
    run_.ach.ResetArena();  // achievements: this arena's blasts, boss hits and health at the clear
    ach_arena_.clear();
    if (route == nullptr || !route->enabled || route->enemy_budget <= 0) {
        return Fail(op, ErrorCode::InvalidEncounter, "route '" + run_.route_id + "' is not playable");
    }
    ++run_.arena_index;
    StampCurses();  // the curses this arena is the first fight of: the HUD's card names them
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    // The group's numbers: a pair's, or three's and four's online (economy.json coop "groups", 2026-12-29).
    const EconomyConfig::Coop::Group coop = content_->economy().coop.For(SeatCount());
    const bool together = SeatCount() > 1;
    // What a "?" stop put on this arena (rm/stops.h): taken now, kept on its metrics.
    StopArenaMods stopMods = std::exchange(run_.stop_next, StopArenaMods{});
    const bool ambush = stopMods.fight == "ambush";
    const bool swarm = stopMods.fight == "swarm";  // only its class, so many at once, on its time (Chela's Dream)
    const bool hold = stopMods.fight == "hold";    // the Signal Flare's ring: it ends once held long enough
    int budget = route->enemy_budget + ladder.budget_per_arena * ladder.Steps(run_.arena_index);
    if (together) budget = std::max(1, static_cast<int>(std::lround(static_cast<double>(budget) * coop.enemy_mult)));
    budget = std::max(1, static_cast<int>(std::lround(static_cast<double>(budget) * stopMods.enemy_mult * (stopMods.easier ? 0.75 : 1.0))));
    // Ascension's Crowded: more enemies an arena.
    const AscensionMods& asc = Ascension();
    budget = std::max(1, static_cast<int>(std::lround(static_cast<double>(budget) * asc.budget_mult)));
    // The ambush, the swarm and the hold end on their time, whatever is left; online at most what the heartbeat counts
    // (kOnlineTimedBudget), as no two players kill that many in a fight's time.
    if (ambush || swarm || hold) budget = online_run_ ? kOnlineTimedBudget : 100000;
    // A style stage (EconomyConfig::Style) ends on its time: its budget only has to outlast it (the director's spawns go on
    // until then), its par by its length and its threat level.
    const EconomyConfig::Style& styleRules = content_->economy().style;
    constexpr int kStyleBudget = 100000;
    if (run_.style) budget = kStyleBudget;
    ArenaMetrics m;
    m.arena = run_.arena_index;
    m.route_id = route->id;
    m.budget = budget;
    m.start_time = now;
    // The Cheaters workshop (2026-12-17): an arena played again after its fight was left (ResumeRun) is marked redone, and the
    // fight under way is in the profile at once (the adapter's NoteFight keeps it up with the players' health and grid; a
    // redone arena's own state stays until then: leaving again at once brings back the same).
    m.redone = run_.redo_arena == run_.arena_index;
    if (profile_.active_run && profile_.active_run->run_id == run_.run_id && !profile_.active_run->resume.empty()) {
        ActiveRunCheckpoint& cp = *profile_.active_run;
        if (cp.fight_arena != run_.arena_index) cp.fight_adapter.clear();
        cp.fight_arena = run_.arena_index;
        cp.fight_crashed = false;
        cp.fight_left = false;
        (void)SaveProfile("fight_started");
    }
    m.seat_last_hit.fill(now);  // Score climb: every clean streak starts with the arena
    if (run_.style) {
        m.style_seconds = styleRules.seconds;
        const int level = content_->economy().enemy_threat.Level(run_.arena_index, route->difficulty_tier);
        m.style_par = style::Par(styleRules, styleRules.seconds, std::max(1, level));
        m.style_gauge_at = now;
    }
    if (ambush) m.time_limit = stopMods.time_limit > 0.0 ? stopMods.time_limit : 90.0;
    if (swarm) m.time_limit = stopMods.time_limit > 0.0 ? stopMods.time_limit : 60.0;
    m.stop = stopMods;
    bool swarmSet = false;  // the director took the swarm (its class is on this map)
    // A redone arena from the fight's own state has its start's things in it already (its grid as it was left).
    const bool carried = m.redone && run_.redo_carried;
    run_.arenas.push_back(std::move(m));
    // A loan taken back in the last intermission is said there alone (an online run's notices).
    if (!run_.loan.Any()) run_.loan_settled = run_.loan_short = 0;
    // Its supply drop, and a boss's gift from a choice remembered (the soldier you helped). The drop's own source (Josh on the
    // Radio, 2026-12-28): an online run's host hands each player theirs at the arena's start (HostSession::TakeGifts).
    const MapDef* arenaMap = content_->FindMapByStage(map_stage_);
    const bool bossArena = arenaMap != nullptr && arenaMap->boss.has_value();
    ForEachSeat([&](int) {
        if (!caps_.Has(cap::kInventory) || carried) return;
        for (const auto& [item, count] : stopMods.supply_drop) run_.item_grants.push_back(ItemGrant{item, count, "stop_drop"});
        if (!bossArena) return;
        for (const StopGift& gift : Stops().gifts) {
            if (run_.stop_flags.count(gift.flag) == 0) continue;
            for (const auto& [item, count] : gift.items) run_.item_grants.push_back(ItemGrant{item, count, "stop_gift"});
        }
    });
    // A "charges" skill is full again each arena (Battle Suit Jill's slide: its clock is the arena's).
    ForEachSeat([&](int) { RefillTimedCharges(); });
    if (bossArena) {
        for (const StopGift& gift : Stops().gifts) {
            if (run_.stop_flags.erase(gift.flag) == 0 || carried) continue;
            StopRequest r;
            r.kind = "notice";
            r.text = gift.text;
            run_.stop_requests.push_back(std::move(r));
            Event g = MakeEvent(EventType::PerkTriggered);
            g.Add("source", "stop").Add("trigger", "gift").Add("flag", gift.flag);
            Emit(std::move(g));
        }
    }
    run_.seen_enemy_ids.clear();
    ForEachSeat([this](int) {
        run_.kill_records.clear();
        run_.last_melee_time.reset();
        run_.last_cheat_death.reset();
        run_.basket_stacks = 0;
        run_.survivor_used = false;
        run_.lady_death_until = -1.0;  // the unfinished count carries to the next arena
        run_.surge_until = run_.surge_most_until = -1.0;  // G-Virus Surge is an arena's
        // A build with arena_element: every gun carries one random element this arena.
        run_.arena_element = -1;
        if (run_.character.build.arena_element && !content_->elements().empty() && streams_) {
            const auto& elements = content_->elements();
            run_.arena_element = static_cast<int>(elements[streams_->loot.Index(elements.size())].element);
        }
        run_.reward_offer.clear();
        run_.reward_chosen = false;
        run_.shop_offers.clear();
    });
    // A player who went down in the last arena is back (the adapter sets their health).
    for (RunState::SeatStatus& s : run_.seat_status) {
        if (s.down) s.revive = true;
        s.down = false;
        s.shop_done = false;
    }
    run_.clamp_logged = false;
    run_.route_choices.clear();
    run_.route_chosen = false;
    run_.phase = Phase::ArenaActive;
    NoteMapFought(map_stage_, run_.arena_index == 1);  // the next runs' line of maps (RunMapPlan)

    // The director runs the arena when the adapter can spawn and the map is known.
    director_.reset();
    boss_phases_used_ = 0;
    boss_add_kills_ = 0;
    champion_ = nullptr;
    champion_adds_used_ = 0;
    champion_adds_.clear();
    guards_total_ = 0;
    guards_to_come_ = 0;
    guards_at_once_ = 0;
    guard_pool_.clear();
    guards_down_said_ = false;
    champion_quiet_ = false;
    champion_damage_scale_ = 1.0;
    champion_adds_count_ = 0;
    champion_view_.reset();
    champion_pause_until_ = -1.0;
    enraged_add_.reset();
    boss_fell_back_ = false;
    enraged_adds_used_ = 0;
    nightmare_.reset();
    nightmare_escorts_ = 0;
    nightmare_refills_.clear();
    nightmare_crew_out_ = false;
    nightmare_crew_kills_ = 0;
    nightmare_second_off_ = false;
    nightmare_second_since_ = -1.0;
    nightmare_held_ = false;
    nightmare_tick_at_ = -1.0;
    nightmare_pack_at_ = -1.0;
    nightmare_pack_out_ = false;
    nightmare_packs_ = 0;
    nightmare_pack_said_ = false;
    std::string guests;
    std::string breakIn;
    std::string bingoUsed;
    // Project Bingo's files did not fit: the ordinary arena, its guests and its big one back before they are read.
    if (const std::string gone = GiveBackUnready(); !gone.empty()) bingoUsed = gone + "_not_ready";
    if (caps_.Has(cap::kDirector)) {
        if (const std::optional<MapDef> map = ArenaMap(map_stage_)) {
            for (const MapEnemy& e : map->roster) {
                if (e.home >= 0) guests += (guests.empty() ? "" : ",") + e.unit_class;
            }
            // Ascension's Higher threat: every arena a threat level up.
            ArenaThreat threat = content_->economy().enemy_threat.ForArena(
                run_.arena_index, std::max(1, route->difficulty_tier - (stopMods.easier ? 1 : 0) + asc.threat_add));
            threat.boss_hp_mult = BossHpMult(map_stage_) * (together ? coop.boss_hp_mult : 1.0) * asc.boss_hp_mult;
            // Elites, once the profile holds their unlock (the 12th arena's boss beaten).
            const EconomyConfig::Elites& el = content_->economy().elites;
            const int arenaNumber = run_.arena_index;  // already the current arena's number (begun just above)
            // Ascension's Elites from the start: from the first arena, chance_mult times as often, more alive at once.
            const int eliteFrom = asc.elites_from_start ? 1 : el.from_arena;
            if (elites_ && el.chance > 0.0 && (!el.elements.empty() || !el.affixes.empty()) &&
                profile_.stats.bosses_beaten.count(el.unlock) != 0 && arenaNumber >= eliteFrom) {
                threat.elite_chance = std::min(1.0, std::min(el.max_chance, el.chance + el.chance_per_arena * std::max(0, arenaNumber - el.from_arena)) *
                                                        asc.elite_chance_mult);
                threat.elite_elements = el.elements;
                threat.elite_affixes = el.affixes;
                threat.elite_max_alive = asc.elite_max_alive > 0 ? std::max(el.max_alive, asc.elite_max_alive) : el.max_alive;
            }
            // A stop's ambush: elites only, whatever the unlock (their elements and affixes).
            if (ambush && (!el.elements.empty() || !el.affixes.empty())) {
                threat.elite_chance = 1.0;
                threat.elite_elements = el.elements;
                threat.elite_affixes = el.affixes;
                threat.elite_max_alive = 0;
                threat.timed_seconds = run_.arenas.back().time_limit;
            }
            MapDef arena = *map;
            if (together) {
                // Two players or more: more of them at once too (the map's cap and the arena's threat cap). A roster entry's own
                // cap stays as it is (the dogs' 2: the user, 2026-11-24, "maybe less dogs at one time in SP and MP?").
                auto scaled = [&](int n) { return std::clamp(static_cast<int>(std::lround(n * coop.alive_mult)), 1, 40); };
                arena.max_alive = scaled(arena.max_alive);
                if (threat.max_alive > 0) threat.max_alive = scaled(threat.max_alive);
            }
            // Ascension's Crowded: more alive at once (the map's cap and the arena's threat cap).
            if (asc.alive_add > 0) {
                arena.max_alive = std::clamp(arena.max_alive + asc.alive_add, 1, 40);
                if (threat.max_alive > 0) threat.max_alive = std::clamp(threat.max_alive + asc.alive_add, 1, 40);
            }
            if (map->narrow) arena.max_alive = std::min(arena.max_alive, map->max_alive);
            // An online ambush (2026-12-20, the Online: Next Moves workshop: "Fight stops online load their fight for both,
            // at co-op's numbers"): co-op's crowd of elites, up to the ones the heartbeat lists for the partner's PC.
            if (online_run_ && ambush) {
                arena.max_alive = std::min(arena.max_alive, kOnlineAmbushMostAlive);
                threat.max_alive = threat.max_alive > 0 ? std::min(threat.max_alive, kOnlineAmbushMostAlive) : kOnlineAmbushMostAlive;
            }
            // The New Enemies workshop: the arena's plaga forms, variant kinds and enemy from the mods folder as its node planned
            // them (online too since 2026-12-23, desk new-enemies-online: the host makes only what both PCs hold), Ascension's BOW
            // elites and packs (online too since 2026-12-28, desk next-things-for-online's "Online: the next batch": the host's
            // director rolls them, the heartbeat lists its elites for the partner's PC as any other's, a pack is more of a class
            // the map's stage loads on both PCs).
            const RunMapNode* planned = map_stage_ == PlannedMapKey() ? NodeNow() : nullptr;
            const EconomyConfig::EnemyMod* modEnemy = planned != nullptr ? PlannedModEnemy() : nullptr;
            {
                const EconomyConfig& eco = content_->economy();
                if (planned != nullptr && eco.plagas.enabled && !planned->plagas.empty()) {
                    threat.plaga_forms = planned->plagas;
                    threat.plaga_chance = eco.plagas.ChanceAt(threat.level);
                    threat.plaga_carriers = eco.plagas.carriers;
                }
                if (planned != nullptr && eco.variants.enabled && !swarm) {
                    for (const std::string& id : planned->variants) {
                        if (const auto* k = eco.variants.Find(id)) threat.variants.push_back({k->id, k->classes, k->fields});
                    }
                    threat.variant_chance = eco.variants.chance;
                }
                if (modEnemy != nullptr) {
                    threat.mod_enemy = modEnemy->id;
                    threat.mod_classes.insert(modEnemy->bases.begin(), modEnemy->bases.end());
                }
            }
            threat.elite_specials = asc.bow_elites;
            for (MapEnemy& e : arena.roster) {
                const auto pack = asc.packs.find(e.unit_class);
                if (e.special && pack != asc.packs.end()) e.max_alive = std::max(e.max_alive, pack->second);
            }
            // Los Iluminados (EconomyConfig::ProjectBingo::Cult): every regular enemy a Zealot, their Leader among them; no
            // other kind's plaga, variant or elite (the Leader is theirs).
            const EconomyConfig::ProjectBingo& bingoCfg = content_->economy().project_bingo;
            const std::string bingoPart = planned != nullptr && !swarm ? PlannedBingo() : std::string();
            const bool cult = bingoPart == bingo::kCult && BingoReady(bingoPart) && !arena.boss && stopMods.fight != "champion";
            if (cult) {
                arena.roster = CultRoster(bingoCfg);
                if (bingoCfg.cult.max_alive > 0) arena.max_alive = std::min(arena.max_alive, bingoCfg.cult.max_alive);
                threat.plaga_forms.clear();
                threat.variants.clear();
                threat.elite_chance = 0.0;
                run_.arenas.back().cult = true;
            }
            // A few Zealots among its own enemies (Cult::mix_share; the "Los Iluminados on every map" workshop's "few",
            // 2026-12-25): one more regular kind, never an elite, plaga or variant (the director's); its pay as it was.
            const bool zealots = bingoPart == bingo::kZealots && BingoReady(bingoPart) && !arena.boss && stopMods.fight != "champion";
            if (zealots) MixZealots(arena.roster, bingoCfg);
            // A champion fight (online, where a boss would be): the map's own heavyweight alone, as the arena's boss.
            const auto& layers = run_.run_map.layers;
            const auto layer = static_cast<std::size_t>(run_.map_layer);
            const auto nodeIndex = static_cast<std::size_t>(run_.map_node);
            // Online where a boss would be (MarkChampions); offline a route champion (MarkRouteChampions).
            const bool championNode = !swarm && (stopMods.fight == "champion" ||
                                      ((champions_ || (bosses_ && content_->economy().champions.route_chance > 0.0)) &&
                                       layer < layers.size() && nodeIndex < layers[layer].size() && layers[layer][nodeIndex].champion));
            if (championNode && !arena.boss) {
                // A stop's champion online: a heavyweight the online run may spawn (else the map's own fight, its prize kept).
                if (const auto* champion = ChampionFor(arena);
                    champion != nullptr && (stopMods.fight != "champion" || OnlineAllows(champion->unit_class))) {
                    MapBoss boss;
                    boss.unit_class = champion->unit_class;
                    boss.name = champion->name;
                    // The director multiplies it by the arena's boss_hp_mult (co-op's): at most 32000 after that. A heavyweight
                    // times hp_mult; the boss champion (the online boss probe) is a boss already.
                    const EconomyConfig::Champions& cc = content_->economy().champions;
                    // Online's champions (where a boss would be) keep the section's numbers; offline ones the class's own.
                    const double own = boss_champion_ ? 1.0 : ChampionScales() ? cc.HpMultOf(*champion) : cc.hp_mult;
                    // A heavyweight from the mods folder as the champion (rm::PlanEnemyMods): its own health.
                    const EconomyConfig::EnemyMod* championMod =
                        !boss_champion_ && modEnemy != nullptr && modEnemy->heavy && modEnemy->Wears(champion->unit_class) ? modEnemy : nullptr;
                    const int most = static_cast<int>(32000.0 / std::max(0.1, threat.boss_hp_mult));
                    // A stop's champion may have more (The Executioner's Promise, "Go for him alone": double health).
                    const double stopHp = stopMods.fight == "champion" ? std::max(0.1, stopMods.champion_hp_mult) : 1.0;
                    // Its health follows the run (Champions::Growth) and Ascension's Thick hides (q.balance "scale"); offline
                    // only (online's champions keep their numbers).
                    const double plain = (championMod != nullptr ? championMod->hp : champion->hp * own) * ChampionHpMult() *
                                         (ChampionScales() ? asc.enemy_hp_mult : 1.0);
                    boss.hp = std::clamp(static_cast<int>(std::lround(plain * stopHp)), 1, std::max(1, most));
                    // More than the game's health holds: his hits take less instead, so he lasts stopHp times what he would
                    // have had without the stop (that one capped as any champion).
                    if (stopHp > 1.0) {
                        const double without = std::clamp(plain, 1.0, static_cast<double>(std::max(1, most)));
                        champion_damage_scale_ = std::clamp(boss.hp / (without * stopHp), 0.05, 1.0);
                        if (champion_damage_scale_ > 0.999) champion_damage_scale_ = 1.0;
                    }
                    // Its adds: the map's regular enemies, most common first (the boss's director keeps the boss alone).
                    for (const MapEnemy& e : arena.roster) {
                        if (!e.special && e.weight > 0.0 && e.unit_class != champion->unit_class) champion_adds_.push_back(e);
                    }
                    std::stable_sort(champion_adds_.begin(), champion_adds_.end(),
                                     [](const MapEnemy& a, const MapEnemy& b) { return a.weight > b.weight; });
                    // A stop's champion with men (The Executioner's Promise, "Take the bet: kill his 12 men, then he falls to
                    // one hit"): the map's regular enemies by weight, as many at once as the arena's alive cap (two players: co-op's,
                    // as every arena) and refilled as they fall (QueueGuards); the count is the stop's promise, the same with two
                    // players, as a contract's is. They are his adds, so none come as his health falls. Or alone ("Go for him
                    // alone: no men"): no adds at all.
                    if (stopMods.fight == "champion" && (stopMods.guards > 0 || stopMods.no_adds)) {
                        champion_quiet_ = true;
                        if (stopMods.guards > 0 && !champion_adds_.empty()) {
                            guard_pool_ = champion_adds_;
                            guards_total_ = stopMods.guards;
                            guards_to_come_ = guards_total_;
                            const int cap = threat.max_alive > 0 ? std::min(arena.max_alive, threat.max_alive) : arena.max_alive;
                            guards_at_once_ = std::clamp(cap, 1, guards_total_);
                            guard_rng_ = Rng::Derive(run_.seed, "stop_guards_" + std::to_string(run_.arena_index));
                        }
                        champion_adds_.clear();
                    }
                    champion_adds_count_ = ChampionScales() ? cc.AddsAt(threat.level) : 0;
                    // The champion as a champion boss (q.cboss "route"): its title, affixes, enrage and pauses; offline a route
                    // champion's, online every champion fight's but a stop's (ChampionViewBoss).
                    ChampionBossView view = ChampionViewFor(*champion, championMod, ChampionViewBoss(stopMods.fight == "champion"));
                    boss.name = view.name;
                    champion_view_ = std::move(view);
                    arena.boss = std::move(boss);
                    champion_ = champion;
                }
            }
            // Ascension's Enraged bosses: a boss arena's boss calls in the run's last regular arena's enemy as it falls.
            if (arena.boss && champion_ == nullptr) enraged_add_ = EnragedBossAdd();
            // A big one breaking in midway (EconomyConfig::BreakIns, planned with the run): never in a boss or champion arena.
            // A stop's hunter (Hunted's, or the Executioner's Promise's who follows you) into a boss arena: it comes with the
            // boss, an elite, as one of his adds (the arena still clears on the boss; the user, 2026-12-04: "the threat should
            // also spawn with the boss and I'd say, make him an elite").
            std::optional<Director::AddSpec> hunter;
            if (const std::optional<MapEnemy> big = map_stage_ == PlannedMapKey() && !swarm ? PlannedBreakIn() : std::nullopt;
                big && (!arena.boss || (!stopMods.break_in_class.empty() && stopMods.break_in_class == big->unit_class))) {
                const auto& classes = content_->economy().champions.classes;
                const auto named = std::find_if(classes.begin(), classes.end(), [&](const auto& c) { return c.unit_class == big->unit_class; });
                if (named != classes.end() && arena.boss) {
                    Director::AddSpec add;
                    add.enemy = *big;
                    add.enemy.max_alive = 0;
                    add.hp = std::clamp(static_cast<int>(std::lround(named->hp * content_->economy().break_ins.hp_mult)), 1, 32000);
                    add.banner = named->name;
                    add.with_boss = true;
                    // An elite whatever the elites' unlock: an affix (a mini-boss) when there are any, else an element. Not where
                    // no elites are played (RunControllerOptions::elites: online, whose arena stops on an elite add): there he comes
                    // at his own health, as Nightmare's hunter (2026-12-28, Online: the next batch, R: Slip away online).
                    const EconomyConfig::Elites& elites = content_->economy().elites;
                    const std::vector<std::string>& kinds = elites.affixes.empty() ? elites.elements : elites.affixes;
                    if (elites_ && content_->economy().break_ins.boss_elite && !kinds.empty()) {
                        Rng rng = Rng::Derive(run_.seed, "stop_hunter_elite_" + std::to_string(run_.arena_index));
                        add.elite = kinds[rng.Index(kinds.size())];
                    }
                    hunter = std::move(add);
                    breakIn = big->unit_class;
                } else if (named != classes.end()) {
                    ArenaThreat::BreakIn b;
                    b.enemy = *big;
                    b.enemy.max_alive = 0;
                    // A heavyweight from the mods folder breaking in (rm::PlanEnemyMods): its own health and name.
                    const bool asMod = modEnemy != nullptr && modEnemy->heavy && modEnemy->Wears(big->unit_class);
                    const double hp = (asMod ? modEnemy->hp : named->hp) * content_->economy().break_ins.hp_mult * (together ? coop.boss_hp_mult : 1.0);
                    b.hp = std::clamp(static_cast<int>(std::lround(hp)), 1, 32000);
                    b.at = stopMods.break_in_start ? 0.0 : content_->economy().break_ins.at;
                    b.name = asMod ? modEnemy->name : named->name;
                    threat.break_in = std::move(b);
                    breakIn = big->unit_class;
                }
            }
            // Hunted online (2026-12-20, the Online: Next Moves workshop: "Hunted's break-in: the host applies it as solo does.
            // The break-in comes through the champion's spawn"): an online run loads no guests from other stages, so its hunter
            // is the arena map's own heavyweight (its champion class, loaded with the stage on both PCs), at the start, with
            // solo's break-in health.
            if (online_run_ && stopMods.break_in_start && !threat.break_in && !hunter && !arena.boss && !swarm && !ambush) {
                const auto* heavy = content_->economy().champions.For(*map, true);
                const auto entry = heavy == nullptr ? map->roster.end()
                    : std::find_if(map->roster.begin(), map->roster.end(), [&](const MapEnemy& e) { return e.unit_class == heavy->unit_class; });
                if (entry != map->roster.end() && OnlineAllows(heavy->unit_class)) {
                    ArenaThreat::BreakIn b;
                    b.enemy = *entry;
                    b.enemy.max_alive = 0;
                    const double hp = heavy->hp * content_->economy().break_ins.hp_mult * (together ? coop.boss_hp_mult : 1.0);
                    b.hp = std::clamp(static_cast<int>(std::lround(hp)), 1, 32000);
                    b.at = 0.0;
                    b.name = heavy->name;
                    threat.break_in = std::move(b);
                    breakIn = heavy->unit_class;
                }
            }
            // The Bella Sisters in its place (EconomyConfig::ProjectBingo::Sisters): both of them, unless a stop, a curse or a
            // loan sent another big one here.
            const bool sisters = bingoPart == bingo::kSisters && BingoReady(bingoPart) && !arena.boss && !threat.break_in;
            if (sisters) {
                threat.break_in = SistersBreakIn(bingoCfg, together ? coop.boss_hp_mult : 1.0);
                breakIn = std::string(bingo::kSisters);
            }
            if (run_.style) threat.timed_seconds = styleRules.seconds;  // specials and the big one by its time
            // A swarm (Chela's Dream): its class alone, as a regular enemy (not a special waiting its turn), `swarm_alive` at
            // once (two players: more, as every arena), its one-an-arena cap lifted, no threat level holding it back, no
            // elites; a dead one is replaced until the time is up. Not a boss map's (the loader names a map for it).
            if (swarm && !arena.boss) {
                std::vector<MapEnemy> only;
                for (MapEnemy e : arena.roster) {
                    if (e.unit_class != stopMods.swarm_class || !OnlineAllows(e.unit_class)) continue;
                    e.special = false;
                    e.weight = std::max(1.0, e.weight);
                    e.max_alive = 0;
                    e.home = -1;
                    only.push_back(std::move(e));
                    break;
                }
                if (!only.empty()) {
                    swarmSet = true;
                    arena.roster = std::move(only);
                    const int alive = together ? std::clamp(static_cast<int>(std::lround(stopMods.swarm_alive * coop.alive_mult)), 1, 40)
                                               : stopMods.swarm_alive;
                    arena.max_alive = alive;
                    threat.max_alive = alive;
                    threat.level = 0;
                    threat.table.max_per_arena.erase(stopMods.swarm_class);
                    threat.elite_chance = 0.0;
                    threat.break_in.reset();
                    threat.timed_seconds = run_.arenas.back().time_limit;
                }
            }
            // The Signal Flare: a hold fight's ring (named, else the map's middle), no chest in it; the next arena's crate at a
            // chest spot its own chests then leave free (else a spawn point), an elite of the map's most common enemy on it
            // (at the spawn point nearest it, ground an enemy can stand on beside the statue; not a boss's arena nor a
            // champion's), whatever the elites' unlock.
            ArenaMetrics& flare = run_.arenas.back();
            if (hold) {
                flare.ring = stopMods.ring ? stopMods.ring : MiddleSpot(arena);
                if (flare.ring) std::erase(arena.chests, *flare.ring);
                threat.timed_seconds = stopMods.hold_seconds;  // the specials join by the clock's length
            }
            if (stopMods.crate) {
                Rng crateRng = Rng::Derive(run_.seed, "stop_crate_" + std::to_string(run_.arena_index));
                if (!arena.chests.empty()) {
                    const std::size_t k = crateRng.Index(arena.chests.size());
                    flare.crate_spot = arena.chests[k];
                    arena.chests.erase(arena.chests.begin() + static_cast<std::ptrdiff_t>(k));
                } else if (!arena.points.empty()) {
                    flare.crate_spot = arena.points[crateRng.Index(arena.points.size())];
                }
                const MapEnemy* most = nullptr;
                for (const MapEnemy& e : arena.roster) {
                    if (!e.special && e.home < 0 && e.weight > 0.0 && (most == nullptr || e.weight > most->weight)) most = &e;
                }
                if (flare.crate_spot && !arena.boss && most != nullptr) {
                    ArenaThreat::Guard guard;
                    guard.enemy = *most;
                    guard.enemy.max_alive = 0;
                    guard.at = *flare.crate_spot;
                    double nearest = -1.0;
                    for (const auto& p : arena.points) {
                        const auto& c = *flare.crate_spot;
                        const double dx = p[0] - c[0], dy = p[1] - c[1], dz = p[2] - c[2];
                        const double d = dx * dx + dy * dy + dz * dz;
                        if (nearest < 0.0 || d < nearest) {
                            nearest = d;
                            guard.at = p;
                        }
                    }
                    const std::vector<std::string>& kinds = el.affixes.empty() ? el.elements : el.affixes;
                    if (!kinds.empty()) guard.elite = kinds[crateRng.Index(kinds.size())];
                    flare.crate_guard = most->unit_class;
                    threat.guard = std::move(guard);
                }
            }
            // The Nightmare its node planned: the boss's own difficulty or its mutators, and what comes with it.
            std::vector<Director::AddSpec> nightmareAdds;
            if (planned != nullptr && !planned->nightmare.empty() && run_.nightmares && arena.boss && champion_ == nullptr) {
                nightmareAdds = BeginNightmare(*arena.boss, planned->nightmare);
            }
            director_.emplace(arena, budget, route->difficulty_tier, streams_->director.Next(), threat);
            if (hunter) director_->AddWave({*hunter}, now);
            if (!nightmareAdds.empty()) director_->AddWave(std::move(nightmareAdds), now);
            director_->PickChests(content_->economy().chests.per_arena + run_.character.build.extra_chests);
            // Bonus Time hourglasses for a map without any of its own (the user's Hourglasses everywhere answers, 2026-12-15:
            // "in all maps, not only on the base mercenaries"): two on a campaign map at chest spots the chests leave free,
            // one near the start in a boss's. Their own dice: the run's others are not touched, the daily's are everyone's.
            if (const BonusTimeConfig& bt = content_->missions().bonus_time; bt.enabled && arena.NeedsHourglasses()) {
                hourglass_taken_.clear();
                hourglass_arrivals_.clear();
                if (flare.ring) hourglass_taken_.push_back(*flare.ring);
                if (flare.crate_spot) hourglass_taken_.push_back(*flare.crate_spot);
                DrawHourglasses();
            }
            // A boss arena: the boss alone, or both of a Nightmare's two.
            run_.arenas.back().budget = director_->budget() + (director_->second_boss() != Director::SecondBoss::None ? 1 : 0);
            if (cult || sisters || zealots || bingoPart == bingo::kGiant) bingoUsed = bingoPart;
            // El Gigante could not be made ready: the map's own heavyweight in his place, which beats no boss.
            if (bingoPart == bingo::kGiant && !BingoReady(bingoPart)) {
                bingoUsed = "giant_not_ready";
                if (const auto* instead = content_->economy().champions.For(*map, online_run_)) {
                    (void)BossToChampion(instead->unit_class, map->roster, now);
                }
            }
        }
    }

    // A swarm whose class this map doesn't have (its stage never loaded, a boss's map): a timed fight of the map's own roster,
    // its prize kept, but no swarm's kill pay for the map's plain enemies.
    if (swarm && !swarmSet) run_.arenas.back().stop.kill_naira_mult = 1.0;

    const auto* look = map_stage_ == PlannedMapKey() ? PlannedLook() : nullptr;  // another map (a dev's pick) as it is
    Event e = MakeEvent(EventType::ArenaStarted);
    e.Add("route", route->id).Add("tier", route->difficulty_tier).Add("budget", run_.arenas.back().budget)
        .Add("threat", director_ ? director_->threat_level() : 0).Add("threat_held_to", director_ ? director_->pick_level() : 0)
        .Add("max_alive", director_ ? director_->alive_cap() : 0)
        .Add("boss", director_ && director_->map().boss ? director_->map().boss->unit_class : std::string())
        .Add("champion", champion_ != nullptr)
        .Add("nightmare", nightmare_ ? nightmare_->name : std::string())
        .Add("guests", guests)
        .Add("break_in", breakIn)
        .Add("look", look != nullptr ? look->id : std::string())
        .Add("par_time_seconds", route->modifiers.par_time_seconds)
        .Add("incoming_mult", route->modifiers.incoming_damage_mult)
        .Add("outgoing_mult", route->modifiers.outgoing_damage_mult).Add("now", now);
    if (!bingoUsed.empty()) e.Add("project_bingo", bingoUsed);
    if (nightmare_) {
        std::string traits;
        for (const std::string& t : nightmare_->traits) traits += (traits.empty() ? "" : ",") + t;
        e.Add("nightmare_traits", traits).Add("second_boss_hp", director_ ? director_->SecondBossHp() : 0);
    }
    if (run_.style) e.Add("style_seconds", run_.arenas.back().style_seconds).Add("style_par", run_.arenas.back().style_par);
    if (!stopMods.collectors.empty()) {
        e.Add("loan_collectors", stopMods.collectors);
        if (!run_.loan.coming.empty() && !breakIn.empty()) {  // said only when one does break in (its map loaded)
            StopRequest r;
            r.kind = "notice";
            r.text = run_.loan.coming;
            run_.stop_requests.push_back(std::move(r));
        }
    }
    if (stopMods.Any()) {
        e.Add("stop_enemy_mult", stopMods.enemy_mult).Add("stop_naira_mult", stopMods.kill_naira_mult).Add("stop_easier", stopMods.easier)
            .Add("stop_partner", stopMods.partner).Add("stop_contract", stopMods.contract).Add("stop_fight", stopMods.fight)
            .Add("stop_time_limit", run_.arenas.back().time_limit);
        if (stopMods.round_pay > 0 || stopMods.no_ammo_drops || stopMods.no_herb_drops) {
            e.Add("stop_no_ammo_drops", stopMods.no_ammo_drops).Add("stop_no_herb_drops", stopMods.no_herb_drops)
                .Add("stop_round_pay", stopMods.round_pay);
        }
        if (!stopMods.weapons.empty()) {
            e.Add("stop_weapons", stopMods.weapons).Add("stop_flash_every", stopMods.flash_every).Add("stop_flash_most", stopMods.flash_most)
                .Add("stop_clear_naira", stopMods.clear_naira).Add("stop_clear_perk", stopMods.clear_perk);
        }
        if (swarmSet) e.Add("stop_swarm", stopMods.swarm_class).Add("stop_swarm_alive", director_->map().max_alive);
        if (hold) {
            e.Add("stop_hold_seconds", stopMods.hold_seconds).Add("stop_ring", SpotText(run_.arenas.back().ring))
                .Add("stop_ring_named", stopMods.ring.has_value());
        }
        if (stopMods.crate) e.Add("stop_crate", SpotText(run_.arenas.back().crate_spot)).Add("stop_crate_guard", run_.arenas.back().crate_guard);
        if (stopMods.blind_seconds > 0.0) e.Add("stop_blind_seconds", stopMods.blind_seconds);
        if (stopMods.guards > 0 || stopMods.no_adds || stopMods.champion_hp_mult != 1.0) {
            e.Add("stop_guards", guards_total_).Add("stop_guards_at_once", guards_at_once_).Add("stop_no_adds", stopMods.no_adds)
                .Add("stop_champion_hp_mult", stopMods.champion_hp_mult).Add("champion_hp", director_ ? director_->BossHp() : 0)
                .Add("champion_damage_scale", champion_damage_scale_);
        }
        if (!stopMods.break_in_class.empty()) e.Add("stop_break_in_class", stopMods.break_in_class).Add("stop_break_in_start", stopMods.break_in_start);
        if (swarm && !swarmSet) e.Add("stop_swarm_missing", stopMods.swarm_class);
    }
    Emit(std::move(e));
    return Status::Success();
}

std::optional<double> RunController::ArenaTimeLeft(double now) const {
    const ArenaMetrics* a = CurrentArena();
    if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr) return std::nullopt;
    // The Signal Flare's hold: what is left of its clock, which runs only while a player is in the ring (NoteHold); with no
    // ring to stand in (no map known), by itself.
    if (a->stop.hold_seconds > 0.0) {
        if (a->ring) return std::max(0.0, a->stop.hold_seconds - a->held);
        return std::max(0.0, a->start_time + a->stop.hold_seconds - now);
    }
    // A style stage's time, or a "?" stop's ambush (ArenaMetrics::time_limit).
    const double limit = run_.style ? a->style_seconds : a->time_limit;
    if (!(limit > 0.0)) return std::nullopt;
    return std::max(0.0, a->start_time + limit - now);
}

bool RunController::ArenaTimeUp(double now) const {
    const std::optional<double> left = ArenaTimeLeft(now);
    return left && *left <= 0.0;
}

RunController::StyleGaugeView RunController::StyleGauge(double now) const {
    StyleGaugeView v;
    const ArenaMetrics* a = CurrentArena();
    if (!run_.active || !run_.style || run_.phase != Phase::ArenaActive || a == nullptr) return v;
    const EconomyConfig::Style& rules = content_->economy().style;
    const double gauge = style::Drained(rules, a->style_gauge, now - a->style_gauge_at);
    v.letter = style::LetterOf(rules, gauge);
    v.fill = style::FillOf(rules, gauge);
    v.mult = rules.mult[static_cast<std::size_t>(v.letter)];
    return v;
}

namespace {

// A style mission done (rm/missions.h; the user's answers: "the gauge jumps a letter, plus points", "each in a row pays a
// quarter more"): the gauge (drained to now) gains its letters, S staying full, and the points are `points` times the
// letter it reaches times the streak's multiplier. Returns them.
// A style stage's clock gains `seconds` (negative: loses; rm/missions.h BonusTimeConfig), at most up to its own length
// plus the cap; what the cap leaves out is spare (points at the stage's end); it never ends sooner than a second from now.
// Returns the change.
double StyleClock(const BonusTimeConfig& bt, ArenaMetrics& a, double seconds, double now) {
    if (!bt.enabled || a.style_seconds <= 0.0 || seconds == 0.0) return 0.0;
    double change = seconds;
    if (seconds > 0.0) {
        const double base = a.style_seconds - a.style_added;
        change = std::clamp(base + bt.stage_cap - a.style_seconds, 0.0, seconds);
        a.spare_seconds += seconds - change;
    } else {
        change = std::min(0.0, std::max(seconds, now - a.start_time + 1.0 - a.style_seconds));
    }
    a.style_seconds += change;
    a.style_added += change;
    a.clock_change = change;
    ++a.clock_serial;
    return change;
}

// Whether a style stage's mission slot is past the stage's own (one its gained time let in: a finale, BonusTimeConfig).
bool FinaleSlot(const MissionsConfig& mc, const ArenaMetrics& a, int slot) {
    return mc.bonus_time.enabled && slot >= missions::SlotsIn(mc, a.style_seconds - a.style_added);
}

std::int64_t PayMission(const EconomyConfig::Style& st, const MissionsConfig& mc, ArenaMetrics& a, MissionState& s, const MissionDef& m,
                        double now) {
    double streak = missions::StreakMult(mc, s.streak);
    if (FinaleSlot(mc, a, s.slot)) streak *= mc.bonus_time.finale_pay_mult;
    StyleClock(mc.bonus_time, a, m.bonus_seconds, now);
    a.style_gauge = style::Drained(st, a.style_gauge, now - a.style_gauge_at);
    a.style_gauge_at = now;
    a.style_gauge = std::min(style::GaugeMax(st), a.style_gauge + static_cast<double>(mc.letters) * st.step);
    const int letter = style::LetterOf(st, a.style_gauge);
    a.style_peak = std::max(a.style_peak, letter);
    const auto points = static_cast<std::int64_t>(std::lround(mc.points * st.mult[static_cast<std::size_t>(letter)] * streak));
    a.score += points;
    a.last_gain = points;
    ++a.gain_serial;
    s.points += points;
    s.last_points = points;
    ++s.finished;
    ++s.streak;
    return points;
}

}  // namespace

void RunController::MissionTick(double now, MissionContext ctx) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.enabled || !run_.active || !run_.style || run_.phase != Phase::ArenaActive || a == nullptr) return;
    const int seat = std::clamp(ActiveSeat(), 0, 3);
    MissionState& s = a->missions[static_cast<std::size_t>(seat)];
    const EconomyConfig::Style& st = content_->economy().style;
    const int letter = style::LetterOf(st, style::Drained(st, a->style_gauge, now - a->style_gauge_at));
    const auto emit = [&](const char* trigger, std::int64_t points) {
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "mission").Add("trigger", trigger).Add("mission", s.id).Add("seat", seat).Add("target", s.target)
            .Add("progress", s.progress).Add("streak", s.streak).Add("now", now);
        if (points > 0) e.Add("points", points);
        Emit(std::move(e));
    };
    if (const MissionDef* m = mc.Find(s.id); m != nullptr && missions::OnLetter(mc, s, *m, letter, now)) {
        emit("done", PayMission(st, mc, *a, s, *m, now));
    }
    if (!s.id.empty() && !s.done && !s.failed && now >= s.ends) {
        s.failed = true;
        s.failed_at = s.ends;
        s.streak = 0;
        StyleClock(mc.bonus_time, *a, -mc.bonus_time.miss_seconds, now);  // a miss costs a little time
        emit("missed", 0);
    }
    const missions::MissionSlot slot = missions::SlotAt(mc, now - a->start_time, a->style_seconds);
    if (!slot.active || slot.index == s.slot) return;
    // Past the stage's own slots only the finale cards come (its gained time let them in).
    const bool finale = FinaleSlot(mc, *a, slot.index);
    if (finale && slot.index >= missions::SlotsIn(mc, a->style_seconds - a->style_added) + mc.bonus_time.finale_cards) {
        s.slot = slot.index;
        return;
    }
    ctx.letter = letter;
    FillMissionContext(ctx);
    std::string category;
    const MissionDef* m = missions::Draw(mc, ctx, run_.seed ^ (0x9E3779B97F4A7C15ull * static_cast<std::uint64_t>(seat + 1)), slot.index,
                                         s.id, &category);
    s.slot = slot.index;
    if (m == nullptr) return;
    int count = missions::CountFor(*m, ctx.stage, ctx.stages);
    if (finale) count = static_cast<int>(std::ceil(count * mc.bonus_time.finale_count_mult));
    missions::Start(s, *m, slot.index, count, category, a->start_time + slot.start, a->start_time + slot.end);
    emit(finale ? "finale" : "given", 0);
}

void RunController::NoteTaunt(double now, double boss_meters, double partner_meters) {
    if (!run_.style) {
        BonusTaunt(now, boss_meters, partner_meters);
        return;
    }
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.enabled || !run_.active || !run_.style || run_.phase != Phase::ArenaActive || a == nullptr) return;
    const int seat = std::clamp(ActiveSeat(), 0, 3);
    MissionState& s = a->missions[static_cast<std::size_t>(seat)];
    const MissionDef* m = mc.Find(s.id);
    if (m == nullptr) return;
    const int before = s.progress;
    const bool done = missions::OnTaunt(mc, s, *m, now);
    if (!done && s.progress == before) return;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "mission").Add("trigger", done ? "done" : "taunt").Add("mission", s.id).Add("seat", seat).Add("progress", s.progress)
        .Add("now", now);
    if (done) e.Add("points", PayMission(content_->economy().style, mc, *a, s, *m, now)).Add("streak", s.streak);
    Emit(std::move(e));
}

bool RunController::TauntNear(double now, double enemy_meters) {
    const EconomyConfig::RatingRules::Score& rules = content_->economy().rating.score;
    ArenaMetrics* a = CurrentArena();
    if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr || a->completed || IsArenaComplete()) return false;
    if (!(rules.taunt_meters > 0.0) || !(enemy_meters >= 0.0) || enemy_meters > rules.taunt_meters) return false;
    const int seat = std::clamp(ActiveSeat(), 0, 3);
    double& last = a->seat_taunt_at[static_cast<std::size_t>(seat)];
    if (now - last < rules.taunt_cooldown) return false;
    // The chain: kept as a kill would keep it (its window starts again), no points. A style stage: its clock, the cap's.
    const bool chained = rules.enabled && a->chain > 0 && now - a->last_kill_time <= a->ChainWindow(rules.chain_seconds);
    const double seconds = run_.style ? StyleClock(content_->missions().bonus_time, *a, rules.taunt_style_seconds, now) : 0.0;
    if (!chained && seconds == 0.0) return false;  // nothing kept: the next taunt may still
    last = now;
    if (chained) a->last_kill_time = now;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "taunt").Add("trigger", "near").Add("seat", seat).Add("meters", enemy_meters).Add("chain", chained ? a->chain : 0)
        .Add("seconds", seconds).Add("now", now);
    Emit(std::move(e));
    return true;
}

std::optional<RunController::MissionView> RunController::Mission(double now) const {
    const MissionsConfig& mc = content_->missions();
    const ArenaMetrics* a = CurrentArena();
    if (!mc.enabled || !run_.active || !run_.style || run_.phase != Phase::ArenaActive || a == nullptr) return std::nullopt;
    MissionView v;
    v.state = a->missions[static_cast<std::size_t>(std::clamp(ActiveSeat(), 0, 3))];
    v.length = mc.length;
    v.next_mult = missions::StreakMult(mc, v.state.streak);
    v.now = now;
    return v;
}

void RunController::FillMissionContext(MissionContext& ctx) const {
    const MissionsConfig& mc = content_->missions();
    ctx.stage = std::max(1, run_.arena_index);
    ctx.stages = std::max(1, run_.arena_count);
    ctx.categories.clear();
    ctx.cryo = false;
    ctx.element = false;
    for (const WeaponInstance& w : run_.weapons) {
        const bool skip = std::find(mc.category_skip.begin(), mc.category_skip.end(), w.base_id) != mc.category_skip.end();
        if (const WeaponBaseDef* base = content_->FindWeapon(w.base_id); base != nullptr && !skip) {
            ctx.categories.emplace_back(WeaponCategoryName(base->category));
        }
        if (!w.elements.empty()) ctx.element = true;
        if (std::find(w.elements.begin(), w.elements.end(), Element::Cryo) != w.elements.end()) ctx.cryo = true;
    }
    if (ctx.style) return;
    // A Bonus Time card: never more kills than enemies still to come, and in a boss's (a champion's) arena a boss's mission.
    // The Executioner's Promise is a fight against his men (nothing hurts him till the last one falls, then one hit ends him):
    // the kills' missions, his men and him still to come.
    const int men = ChampionGuardsLeft();
    ctx.enemies_left = RemainingEnemies() + std::max(0, men);
    ctx.team_size = SeatCount();
    ctx.players = 0;
    for (int seat = 0; seat < SeatCount(); ++seat) ctx.players += SeatDown(seat) ? 0 : 1;
    ctx.boss = men < 0 && director_ && director_->map().boss.has_value();
    if (ctx.boss) {
        const std::vector<std::string>& out = mc.bonus_time.no_melee_bosses;
        ctx.melee_reaches = std::find(out.begin(), out.end(), director_->map().boss->unit_class) == out.end();
    }
}

namespace {

// A missed Bonus Time card: the next arena's enemies a little more (a small curse), once an arena.
bool BonusCurse(const BonusTimeConfig& bt, ArenaMetrics& a, StopArenaMods& next) {
    if (a.bonus_cursed || bt.miss_enemy_mult <= 1.0) return false;
    a.bonus_cursed = true;
    next.enemy_mult *= bt.miss_enemy_mult;
    return true;
}

}  // namespace

double RunController::OnBonusTime(double now, MissionContext ctx) {
    const MissionsConfig& mc = content_->missions();
    const BonusTimeConfig& bt = mc.bonus_time;
    ArenaMetrics* a = CurrentArena();
    if (!bt.enabled || !run_.active || run_.phase != Phase::ArenaActive || a == nullptr) return 0.0;
    const int seat = std::clamp(ActiveSeat(), 0, 3);
    if (run_.style) {
        // A style stage: its seconds on the clock (the cap's; over it, spare).
        const double spare = a->spare_seconds;
        const double gained = StyleClock(bt, *a, bt.pickup_seconds, now);
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "bonus_time").Add("trigger", "seconds").Add("seat", seat).Add("seconds", gained)
            .Add("spare", a->spare_seconds - spare).Add("stage_seconds", a->style_seconds).Add("now", now);
        Emit(std::move(e));
        return gained;
    }
    if (!mc.enabled || IsArenaComplete()) return 0.0;  // the boss's fall plays on after its death: no card any more
    const bool together = SeatCount() > 1;
    const bool bossOut = !(director_ && director_->map().boss && !ctx.boss_here && ChampionGuardsLeft() < 0);
    if (together) {
        // Two players: the new one waits for the card under way (and the moment its result shows), its full time to come; the
        // one that waits for the boss goes first.
        const MissionState& s = a->bonus;
        const bool showing = s.done ? now < s.done_at + bt.next_delay : s.failed && now < s.failed_at + bt.next_delay;
        if (a->bonus_waiting >= 0 || !a->bonus_next.empty() || s.Open(now) || (bossOut && showing)) {
            ctx.boss_hp = bossOut ? ctx.boss_hp : 1.0;
            return QueueBonusCard(*a, seat, now, std::move(ctx));
        }
    }
    if (!bossOut) {
        // A boss's arena and it isn't out yet (or can't be hurt yet): the card starts with it. One waits at most (solo).
        a->bonus_waiting = seat;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "bonus_time").Add("trigger", "waiting").Add("seat", seat).Add("now", now);
        Emit(std::move(e));
        return -1.0;
    }
    return StartBonusCard(*a, seat, now, std::move(ctx));
}

std::uint64_t RunController::BonusSeed(const ArenaMetrics& a) const {
    return run_.seed ^ (0xB0B05EC5ull + static_cast<std::uint64_t>(a.arena) * 0x9E3779B97F4A7C15ull);
}

// Two players, a card under way: `seat`'s (the active one) is drawn now, for the HUD's "Next:", and starts after it
// (BonusTick). 2, or 0 when no mission is possible now.
double RunController::QueueBonusCard(ArenaMetrics& a, int seat, double now, MissionContext ctx) {
    const MissionsConfig& mc = content_->missions();
    ctx.style = false;
    FillMissionContext(ctx);
    std::string category;
    const std::string& previous = a.bonus_next.empty() ? a.bonus.id : a.bonus_next.back().mission;
    const int slot = a.bonus_given + static_cast<int>(a.bonus_next.size()) + (a.bonus_waiting >= 0 ? 1 : 0);
    const MissionDef* m = missions::Draw(mc, ctx, BonusSeed(a), slot, previous, &category);
    if (m == nullptr) return 0.0;
    a.bonus_next.push_back({seat, m->id, m->name, category});
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "queued").Add("mission", m->id).Add("seat", seat)
        .Add("waiting", a.bonus_next.size()).Add("now", now);
    Emit(std::move(e));
    return 2.0;
}

int RunController::BonusNextSeat() const {
    const ArenaMetrics* a = CurrentArena();
    if (a == nullptr || run_.phase != Phase::ArenaActive) return -1;
    if (a->bonus_waiting >= 0) return a->bonus_waiting;
    return a->bonus_next.empty() ? -1 : a->bonus_next.front().seat;
}

void RunController::EndBonusCards(double now, const char* why) {
    ArenaMetrics* a = CurrentArena();
    if (a == nullptr || run_.phase != Phase::ArenaActive) return;
    const bool open = a->bonus.Open(now);
    if (!open && a->bonus_next.empty() && a->bonus_waiting < 0) return;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "ended").Add("mission", open ? a->bonus.id : std::string()).Add("why", why)
        .Add("waiting", a->bonus_next.size()).Add("now", now);
    Emit(std::move(e));
    if (open) a->bonus.id.clear();  // no card: neither done nor missed
    a->bonus_next.clear();
    a->bonus_waiting = -1;
}

// A normal arena's card for `seat` (the active one), a card under way ended unpaid: 1, or 0 when no mission is possible now.
double RunController::StartBonusCard(ArenaMetrics& arena, int seat, double now, MissionContext ctx, const ArenaMetrics::BonusNext* drawn) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = &arena;
    MissionState& s = a->bonus;
    ctx.style = false;
    FillMissionContext(ctx);
    std::string category;
    const MissionDef* m = drawn != nullptr ? mc.Find(drawn->mission) : nullptr;
    if (m != nullptr) {
        category = drawn->category;
        const bool carried = category.empty() || std::find(ctx.categories.begin(), ctx.categories.end(), category) != ctx.categories.end();
        if (!carried || !missions::Possible(mc, *m, ctx)) m = nullptr;
    }
    // Not the last one again, nor (the one that waited for the boss) the one already drawn to follow it.
    const std::string previous = drawn == nullptr && s.id.empty() && !a->bonus_next.empty() ? a->bonus_next.front().mission : s.id;
    if (m == nullptr) m = missions::Draw(mc, ctx, BonusSeed(*a), a->bonus_given, previous, &category);
    if (m == nullptr) return 0.0;  // a card under way goes on
    if (s.Open(now)) {  // the new one replaces it: the old card ends, nothing paid
        s.failed = true;
        s.failed_at = now;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "bonus_time").Add("trigger", "replaced").Add("mission", s.id).Add("progress", s.progress).Add("now", now);
        Emit(std::move(e));
    }
    missions::Start(s, *m, a->bonus_given, missions::CountFor(*m, ctx.stage, ctx.stages), category, now, now + m->seconds);
    a->bonus_owner = seat;
    ++a->bonus_given;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "given").Add("mission", s.id).Add("text", s.text).Add("target", s.target)
        .Add("seconds", m->seconds).Add("seat", seat).Add("now", now);
    Emit(std::move(e));
    return 1.0;
}

std::uint64_t RunController::HourglassSeed() const {
    return Rng::Derive(run_.seed, "hourglass_" + std::to_string(run_.arena_index)).Next();
}

void RunController::DrawHourglasses() {
    const BonusTimeConfig& bt = content_->missions().bonus_time;
    const MapDef* own = content_->FindMapByStage(map_stage_);
    const bool bossMap = own != nullptr && own->boss.has_value();
    const int count = bossMap ? bt.boss_per_arena : online_run_ ? bt.online_per_arena : bt.campaign_per_arena;
    director_->PickHourglasses(count, HourglassSeed(), bossMap, hourglass_taken_, hourglass_arrivals_);
}

void RunController::HourglassArrivals(const std::vector<std::array<double, 3>>& players) {
    if (!director_ || players.empty() || director_->map().start || director_->hourglasses().empty()) return;
    hourglass_arrivals_ = players;
    DrawHourglasses();
}

void RunController::HourglassesElsewhere(const std::vector<std::array<double, 3>>& refused) {
    if (!director_ || refused.empty() || director_->hourglasses().empty()) return;
    hourglass_taken_.insert(hourglass_taken_.end(), refused.begin(), refused.end());
    DrawHourglasses();
}

void RunController::BonusTick(double now, const BonusBoss& boss) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.bonus_time.enabled || !run_.active || run_.style || run_.phase != Phase::ArenaActive || a == nullptr) return;
    const double last = a->bonus_ticked_at;
    a->bonus_ticked_at = now;
    // The last one is dead and its fall still plays (a boss's, three seconds): a card still open ends with it, neither paid
    // nor missed.
    if (IsArenaComplete()) return;
    if (a->bonus_waiting >= 0 && boss.here && !boss.held && boss.hp_max > 0.0) {
        const int seat = a->bonus_waiting;
        a->bonus_waiting = -1;
        MissionContext ctx;
        ctx.boss_here = true;
        ctx.boss_hp = boss.hp / boss.hp_max;
        ctx.grenades = boss.grenades;
        const int previous = ActiveSeat();
        if (seat != previous) (void)ActivateSeat(seat);  // its guns
        (void)StartBonusCard(*a, seat, now, std::move(ctx));
        if (seat != previous) (void)ActivateSeat(previous);
    }
    MissionState& s = a->bonus;
    // A card for two with one player down cannot be finished: it ends here, neither paid nor missed.
    if (const MissionDef* m = s.Open(now) ? mc.Find(s.id) : nullptr; m != nullptr && IsPairKind(m->kind)) {
        int standing = 0;
        for (int seat = 0; seat < SeatCount(); ++seat) standing += SeatDown(seat) ? 0 : 1;
        if (standing < 2) {
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "bonus_time").Add("trigger", "ended").Add("mission", s.id).Add("why", "a player is down").Add("now", now);
            Emit(std::move(e));
            s.id.clear();
        }
    }
    // Two players: the card that waited starts with its full time once the one before it is over and its result was shown. One
    // that can't be finished any more (nor any other) costs nothing.
    const bool over = s.id.empty() || s.done || s.failed;
    const double since = s.id.empty() ? -1.0e9 : s.done ? s.done_at : s.failed_at;
    const bool bossArena = director_ && director_->map().boss && ChampionGuardsLeft() < 0;
    if (over && !a->bonus_next.empty() && a->bonus_waiting < 0 && now >= since + mc.bonus_time.next_delay &&
        (!bossArena || (boss.here && !boss.held && boss.hp_max > 0.0))) {
        const ArenaMetrics::BonusNext next = a->bonus_next.front();
        a->bonus_next.erase(a->bonus_next.begin());
        MissionContext ctx;
        ctx.boss_here = boss.here;
        if (boss.here && boss.hp_max > 0.0) ctx.boss_hp = boss.hp / boss.hp_max;
        ctx.grenades = boss.grenades;
        ctx.hp_fraction = boss.hp_fraction;
        ctx.big_alive = boss.big_alive;
        const SeatScope turn(*this, next.seat);
        if (StartBonusCard(*a, next.seat, now, std::move(ctx), &next) == 0.0) {
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "bonus_time").Add("trigger", "dropped").Add("mission", next.mission).Add("seat", next.seat)
                .Add("enemies_left", RemainingEnemies()).Add("now", now);
            Emit(std::move(e));
        }
    }
    if (const MissionDef* m = mc.Find(s.id); m != nullptr && IsBossKind(m->kind)) {
        const int before = s.progress;
        if (boss.held && last >= 0.0) missions::Hold(s, *m, now - last);
        if ((boss.down && missions::OnBossDown(s, *m, now)) ||
            missions::OnBossTick(s, *m, now, boss.hp, boss.here ? boss.hp_max : 0.0)) {
            BonusDone(*a, now);
            return;
        }
        if (s.progress != before) {
            Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
            e.Add("source", "bonus_time").Add("trigger", "progress").Add("mission", s.id).Add("progress", s.progress)
                .Add("target", s.target).Add("now", now);
            Emit(std::move(e));
        }
    }
    if (s.id.empty() || s.done || s.failed || now < s.ends) return;
    s.failed = true;
    s.failed_at = s.ends;
    ++a->bonus_missed;
    const bool cursed = BonusCurse(mc.bonus_time, *a, run_.stop_next);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "missed").Add("mission", s.id).Add("progress", s.progress).Add("target", s.target)
        .Add("curse", cursed).Add("now", now);
    Emit(std::move(e));
}

void RunController::BonusDone(ArenaMetrics& a, double now) {
    const BonusTimeConfig& bt = content_->missions().bonus_time;
    const EconomyConfig& eco = content_->economy();
    const auto owner = static_cast<std::size_t>(std::clamp(a.bonus_owner, 0, 3));
    ++a.bonus_done;
    ++a.bonus.finished;
    // Twice a chest's Naira (a chest pays supplies_base, and supplies_per_arena more each arena after the first), paid at
    // once as a chest pays it: the card says "DONE +N" the moment it is done, and the Naira on the HUD has to move with it
    // (MrPatriot's report, 2026-12-08: "clock challenges don't give out the money they say, just the points"; it came at
    // the clear, lost in the stage's own Naira). The next reward a rarity better, both players', at the clear.
    const std::int64_t chest = eco.chests.supplies_base + eco.chests.supplies_per_arena * (std::max(1, run_.arena_index) - 1);
    const auto naira = static_cast<std::int64_t>(std::llround(static_cast<double>(chest) * bt.naira_chest_mult));
    const auto before = a.seat_supplies;
    const bool paid = naira > 0 && CreditTeam(ArenaTx(a.arena, "bonus_time" + std::to_string(a.bonus_done)), naira, "bonus_time", false);
    if (paid) a.bonus_naira[owner] += naira;
    a.bonus_last_naira = paid ? naira : 0;
    a.bonus_last_seat = paid && run_.own_wallets ? run_.active_seat : 0;
    for (std::size_t i = 0; i < before.size(); ++i) a.bonus_credits[i] += a.seat_supplies[i] - before[i];
    if (bt.reward_tier_up > 0.0) {
        a.bonus_tier[owner] = true;
        for (int seat = 0; seat < std::min(SeatCount(), 4); ++seat) a.bonus_tier[static_cast<std::size_t>(seat)] = true;  // both
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "done").Add("mission", a.bonus.id).Add("seat", static_cast<int>(owner))
        .Add("naira", naira).Add("paid", paid).Add("balance", run_.supplies.balance()).Add("now", now);
    Emit(std::move(e));
    NoteAchievementBonusMap();
}

void RunController::NoteBonusBossHit(std::string_view kind, double now) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.bonus_time.enabled || !run_.active || run_.style || run_.phase != Phase::ArenaActive || a == nullptr || IsArenaComplete()) return;
    MissionState& s = a->bonus;
    const MissionDef* m = s.Open(now) ? mc.Find(s.id) : nullptr;
    if (m == nullptr) return;
    const int before = s.progress;
    const bool done = missions::OnBossHit(s, *m, kind, now);
    if (s.progress != before) {
        Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
        e.Add("source", "bonus_time").Add("trigger", "boss_hit").Add("mission", s.id).Add("kind", std::string(kind))
            .Add("progress", s.progress).Add("target", s.target).Add("now", now);
        Emit(std::move(e));
    }
    if (done) BonusDone(*a, now);
}

void RunController::NoteBonusBossHurt(double damage, double hp_max, double now) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.bonus_time.enabled || !run_.active || run_.style || run_.phase != Phase::ArenaActive || a == nullptr || IsArenaComplete() ||
        !(damage > 0.0) || !(hp_max > 0.0)) {
        return;
    }
    MissionState& s = a->bonus;
    const MissionDef* m = s.Open(now) ? mc.Find(s.id) : nullptr;
    if (m == nullptr || (m->kind != MissionKind::PairBoss && m->kind != MissionKind::DuoBurst)) return;
    if (m->kind == MissionKind::DuoBurst && SeatDown(ActiveSeat())) return;
    const int before = s.progress;
    const bool done = missions::OnBossHurt(s, *m, ActiveSeat(), 100.0 * damage / hp_max, now);
    if (s.progress != before) {
        Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
        e.Add("source", "bonus_time").Add("trigger", "boss_hurt").Add("mission", s.id).Add("seat", ActiveSeat())
            .Add("progress", s.progress).Add("target", s.target).Add("now", now);
        Emit(std::move(e));
    }
    if (done) BonusDone(*a, now);
}

void RunController::BonusOnKill(ArenaMetrics& a, KillEvent kill, const WeaponInstance* weapon) {
    const MissionsConfig& mc = content_->missions();
    MissionState& s = a.bonus;
    const MissionDef* m = mc.bonus_time.enabled ? mc.Find(s.id) : nullptr;
    if (m == nullptr || !s.Open(kill.now)) return;
    if (kill.card) {  // the host's facts (online)
        const KillEvent::CardFacts& f = *kill.card;
        if (!kill.weapon_id) kill.weapon_id = f.weapon_id;
        if (f.melee) kill.was_melee = true;
        kill.headshot = kill.headshot || f.headshot;
        kill.from_behind = kill.from_behind || f.from_behind;
        kill.knee = kill.knee || f.knee;
        kill.grenade = kill.grenade || f.grenade;
        kill.target_is_boss = kill.target_is_boss || f.boss;
        if (!kill.killer_hp_fraction) kill.killer_hp_fraction = f.hp_fraction;
        if (weapon == nullptr && kill.weapon_id) weapon = ApplicableWeapon(kill.weapon_id, kill.was_melee, kill.weapon_instance_id);
    }
    MissionKill mk;
    mk.now = kill.now;
    mk.melee = kill.was_melee.value_or(false);
    if (mk.melee) {
        mk.kind = "melee";
    } else if (kill.grenade) {
        mk.kind = "grenade";
    } else if (kill.weapon_id) {
        const WeaponBaseDef* gun = content_->FindWeapon(*kill.weapon_id);
        mk.kind = gun != nullptr ? std::string(WeaponCategoryName(gun->category)) : *kill.weapon_id;
    }
    mk.big = kill.elite || kill.target_is_boss || kill.target_hp_max >= static_cast<double>(content_->economy().style.big_hp);
    mk.frozen = kill.target_frozen;
    mk.elemental = kill.by_element || (weapon != nullptr && !weapon->elements.empty());
    mk.headshot = kill.headshot;
    mk.behind = kill.from_behind;
    mk.knee = kill.knee;
    mk.grenade = kill.grenade;
    mk.boss = kill.target_is_boss;
    mk.seat = ActiveSeat();
    mk.helper = kill.last_helper;
    mk.standing = 0;
    for (int seat = 0; seat < SeatCount(); ++seat) if (!SeatDown(seat)) mk.standing |= 1u << seat;
    mk.hurt_by = kill.hurt_by & ((1u << SeatCount()) - 1u);  // only seats in this run can assist
    mk.hp_fraction = kill.killer_hp_fraction.value_or(1.0);
    const int before = s.progress;
    if (missions::OnKill(mc, s, *m, mk)) {
        BonusDone(a, kill.now);
    } else if (s.progress != before) {
        Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
        e.Add("source", "bonus_time").Add("trigger", "progress").Add("mission", s.id).Add("progress", s.progress).Add("target", s.target)
            .Add("seat", ActiveSeat()).Add("now", kill.now);
        Emit(std::move(e));
    }
}

void RunController::BonusOnHit(ArenaMetrics& a, double now) {
    MissionState& s = a.bonus;
    const MissionsConfig& mc = content_->missions();
    const MissionDef* m = mc.bonus_time.enabled ? mc.Find(s.id) : nullptr;
    if (m == nullptr || !s.Open(now) || IsArenaComplete()) return;
    // Two players (the user, 2026-12-17): Untouchable is the one's who picked it up, Show Off's seconds the one's who taunted.
    if (SeatCount() > 1 && ActiveSeat() != (m->kind == MissionKind::BossTaunt ? s.by : a.bonus_owner)) return;
    missions::OnHit(s, *m, now);
    if (!s.failed) return;
    ++a.bonus_missed;
    const bool cursed = BonusCurse(mc.bonus_time, a, run_.stop_next);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "bonus_time").Add("trigger", "missed").Add("mission", s.id).Add("why", "hit").Add("curse", cursed).Add("now", now);
    Emit(std::move(e));
}

void RunController::BonusTaunt(double now, double boss_meters, double partner_meters) {
    const MissionsConfig& mc = content_->missions();
    ArenaMetrics* a = CurrentArena();
    if (!mc.bonus_time.enabled || !run_.active || run_.phase != Phase::ArenaActive || a == nullptr || IsArenaComplete()) return;
    MissionState& s = a->bonus;
    const MissionDef* m = mc.Find(s.id);
    if (m == nullptr || !s.Open(now)) return;
    const int before = s.progress;
    const int step = s.step;
    if (missions::OnTaunt(mc, s, *m, now, boss_meters, ActiveSeat(), partner_meters)) {
        BonusDone(*a, now);
    } else if (s.progress != before || s.step != step || m->kind == MissionKind::BossTaunt || m->kind == MissionKind::PairTaunt) {
        Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
        e.Add("source", "bonus_time").Add("trigger", "taunt").Add("mission", s.id).Add("progress", s.progress)
            .Add("boss_meters", boss_meters).Add("partner_meters", partner_meters).Add("seat", ActiveSeat()).Add("step", s.step)
            .Add("now", now);
        Emit(std::move(e));
    }
}

std::optional<RunController::MissionView> RunController::BonusMission(double now) const {
    const MissionsConfig& mc = content_->missions();
    const ArenaMetrics* a = CurrentArena();
    if (!mc.enabled || !mc.bonus_time.enabled || !run_.active || run_.style || run_.phase != Phase::ArenaActive || a == nullptr ||
        a->bonus.id.empty() || (IsArenaComplete() && !a->bonus.done && !a->bonus.failed)) {
        return std::nullopt;
    }
    MissionView v;
    v.state = a->bonus;
    v.length = std::max(1.0, a->bonus.ends - a->bonus.started);
    v.now = now;
    v.owner = a->bonus_owner;
    if (!a->bonus_next.empty()) v.next = a->bonus_next.front().name;
    return v;
}

KillOutcome RunController::OnEnemyKilled(const KillEvent& kill, std::vector<HealRequest>* owner_heals) {
    KillOutcome out;
    if (!run_.active || run_.phase != Phase::ArenaActive) {
        out.ignored = true;
        Event e = MakeEvent(EventType::EnemyKilled, EventLevel::Debug);
        e.Add("ignored", true).Add("by_player", kill.by_player).Add("phase", PhaseName(run_.phase));
        Emit(std::move(e));
        return out;
    }
    ArenaMetrics& a = *CurrentArena();
    const EconomyConfig& eco = content_->economy();
    const RouteDef* route = Route();
    const double reward_mult = RewardMult(route);

    // With the director, only its own units exist and count; anything else is ignored.
    // Director ids are unique per spawn and counted once by the director itself, so they skip
    // the seen-id check (the engine reuses unit memory, and the adapter's ids name it).
    // A boss's add (MapBoss phases) is the director's but not part of the budget: the arena clears on the boss.
    // A Nightmare's second boss is in the budget as the first: the arena clears on both.
    const bool add = director_ && kill.enemy_id && director_->IsAdd(*kill.enemy_id) && !director_->IsSecondBoss(*kill.enemy_id);
    // Its crew comes back as long as a boss stands: only so many of them pay (counted below, once the kill is the director's).
    const bool crew = add && nightmare_ && nightmare_->own != nullptr && director_->IsCrew(*kill.enemy_id);
    const bool directorUnit = director_ && kill.enemy_id && director_->Died(*kill.enemy_id);
    if (director_ && !directorUnit) {
        out.ignored = true;
        out.remaining = RemainingEnemies();
        Event e = MakeEvent(EventType::EnemyKilled, EventLevel::Debug);
        e.Add("ignored", true).Add("reason", "not a director unit");
        if (kill.enemy_id) e.Add("enemy_id", *kill.enemy_id);
        Emit(std::move(e));
        return out;
    }
    if (add) NoteGuardsDown(kill.now);  // a champion's last man (The Executioner's Promise)
    if (!directorUnit && kill.enemy_id && !run_.seen_enemy_ids.insert(*kill.enemy_id).second) {
        ++a.duplicate_kills;
        out.duplicate = true;
        out.remaining = RemainingEnemies();
        Event e = MakeEvent(EventType::EnemyKilled, EventLevel::Debug);
        e.Add("duplicate", true).Add("enemy_id", *kill.enemy_id);
        Emit(std::move(e));
        return out;
    }
    // One of the crew past those that pay: no player kill either (no Credits, chain, charge or streak to farm), nor another's.
    const bool crewUnpaid = crew && ++nightmare_crew_kills_ > nightmare_->own->crew_paid;
    const bool playerKill = kill.by_player && kill.grant_seat_effects && !crewUnpaid;
    if (!playerKill && !crewUnpaid) ++a.non_player_kills;
    const bool counts = playerKill || eco.run.non_player_kills_count_toward_budget || director_.has_value();
    if (counts) {
        const bool within_budget = crewUnpaid ? false : add || a.budget_kills < a.budget;
        const int kill_index = add ? ++boss_add_kills_ : ++a.budget_kills;
        out.counted = true;
        // Every player kill feeds combat state (kill streaks, after-melee); only kills inside
        // the budget pay out supplies/heals so stragglers cannot be farmed.
        const WeaponInstance* weapon = playerKill ? ApplicableWeapon(kill.weapon_id, kill.was_melee, kill.weapon_instance_id) : nullptr;
        // The style mode (rm/style.h): the player's kill fills the gauge (drained to now, then the kill's gain by its kind)
        // and pays its points times the letter it reaches.
        if (run_.style && playerKill && !add && within_budget) {
            const EconomyConfig::Style& st = eco.style;
            const bool melee = kill.was_melee.value_or(false);
            std::string kind = "other";
            if (melee) {
                kind = "melee";
            } else if (kill.grenade) {
                kind = "grenade";  // a thrown one's kill, as the missions name it
            } else if (kill.weapon_id) {
                const WeaponBaseDef* gun = content_->FindWeapon(*kill.weapon_id);
                kind = gun != nullptr ? std::string(WeaponCategoryName(gun->category)) : *kill.weapon_id;
            }
            const bool big = kill.elite || kill.target_is_boss || kill.target_hp_max >= static_cast<double>(st.big_hp);
            a.style_gauge = style::Drained(st, a.style_gauge, kill.now - a.style_gauge_at);
            a.style_gauge_at = kill.now;
            a.style_gauge = std::min(style::GaugeMax(st), a.style_gauge + style::KillGain(st, kind, melee, big, a.style_recent));
            style::Remember(st, a.style_recent, std::move(kind));
            const int letter = style::LetterOf(st, a.style_gauge);
            a.style_peak = std::max(a.style_peak, letter);
            const auto& points_rules = eco.rating.score;
            const int points = score::KillPoints(points_rules, kill.target_hp_max, kill.target_is_boss, kill.elite);
            out.score_gained = static_cast<std::int64_t>(std::lround(points * st.mult[static_cast<std::size_t>(letter)]));
            // The stage's end screen: the big ones, and what each letter's kills paid.
            if (big) ++a.big_kills;
            ++a.style_letter_kills[static_cast<std::size_t>(letter)];
            a.style_letter_points[static_cast<std::size_t>(letter)] += out.score_gained;
            a.chain = kill.now - a.last_kill_time <= a.ChainWindow(points_rules.chain_seconds) ? a.chain + 1 : 1;
            a.best_chain = std::max(a.best_chain, a.chain);
            a.last_kill_time = kill.now;
            a.chain_window = ChainSeconds();  // the killer's (Lazy Killer)
            out.score_chain = a.chain;
            a.score += out.score_gained;
            a.last_gain = out.score_gained;
            ++a.gain_serial;
            a.worth += points;
            ++a.scored_kills;
            a.last_kill_melee = melee;
            // The seat's mission (rm/missions.h).
            const MissionsConfig& mc = content_->missions();
            MissionState& ms = a.missions[static_cast<std::size_t>(std::clamp(ActiveSeat(), 0, 3))];
            if (const MissionDef* m = mc.enabled ? mc.Find(ms.id) : nullptr; m != nullptr && ms.Open(kill.now)) {
                MissionKill mk;
                mk.now = kill.now;
                mk.melee = melee;
                if (melee) {
                    mk.kind = "melee";
                } else if (kill.grenade) {
                    mk.kind = "grenade";
                } else if (kill.weapon_id) {
                    const WeaponBaseDef* gun = content_->FindWeapon(*kill.weapon_id);
                    mk.kind = gun != nullptr ? std::string(WeaponCategoryName(gun->category)) : *kill.weapon_id;
                }
                mk.big = big;
                mk.frozen = kill.target_frozen;
                mk.elemental = kill.by_element || (weapon != nullptr && !weapon->elements.empty());
                mk.headshot = kill.headshot;
                mk.behind = kill.from_behind;
                mk.knee = kill.knee;
                mk.grenade = kill.grenade;
                mk.hp_fraction = kill.killer_hp_fraction.value_or(1.0);
                const int before = ms.progress;
                if (missions::OnKill(mc, ms, *m, mk)) {
                    const std::int64_t paid = PayMission(st, mc, a, ms, *m, kill.now);
                    out.score_gained += paid;
                    Event me = MakeEvent(EventType::PerkTriggered);
                    me.Add("source", "mission").Add("trigger", "done").Add("mission", ms.id).Add("seat", ActiveSeat())
                        .Add("points", paid).Add("streak", ms.streak).Add("now", kill.now);
                    Emit(std::move(me));
                } else if (ms.progress != before) {
                    Event me = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
                    me.Add("source", "mission").Add("trigger", "progress").Add("mission", ms.id).Add("progress", ms.progress)
                        .Add("target", ms.target).Add("now", kill.now);
                    Emit(std::move(me));
                }
            }
        } else if (const auto& rules = eco.rating.score; !run_.style && rules.enabled && !add && within_budget) {
            // Score climb (rm/score.h): every counted kill of the arena's own (not a boss's adds) scores for the team, its
            // points times the chain and the killer's clean streak.
            const int points = score::KillPoints(rules, kill.target_hp_max, kill.target_is_boss, kill.elite);
            a.chain = kill.now - a.last_kill_time <= a.ChainWindow(rules.chain_seconds) ? a.chain + 1 : 1;
            a.best_chain = std::max(a.best_chain, a.chain);
            a.last_kill_time = kill.now;
            a.chain_window = ChainSeconds();  // the killer's (Lazy Killer)
            const double clean = kill.now - a.seat_last_hit[static_cast<std::size_t>(ActiveSeat())];
            out.score_gained = score::KillScore(rules, points, a.chain, clean);
            out.score_chain = a.chain;
            a.score += out.score_gained;
            a.last_gain = out.score_gained;
            ++a.gain_serial;
            a.worth += points;
            ++a.scored_kills;
            a.last_kill_melee = playerKill && kill.was_melee.value_or(false);
        }
        // A normal arena's Bonus Time card; the Executioner's men count too (the arena is the fight against them). Online a
        // kill nobody is credited with can be a player's to the card all the same (KillEvent::card).
        if (!run_.style && within_budget && (!add || ChampionGuards() > 0)) {
            if (playerKill) {
                BonusOnKill(a, kill, weapon);
            } else if (kill.card && kill.card->seat >= 0 && kill.card->seat < SeatCount()) {
                const SeatScope turn(*this, kill.card->seat);
                BonusOnKill(a, kill, nullptr);
            }
        }
        // Online a kill nobody is credited with that a player held in a move (KillEvent::card's melee; since 2026-12-21 only one
        // that fell with its boss) is that player's melee kill for a stop's melee contract (the Bounty Board online, 2026-12-20).
        if (!playerKill && online_run_ && kill.card && kill.card->melee) ++a.melee_kills;
        if (playerKill) {
            ++a.player_kills;
            ++a.seat_kills[static_cast<std::size_t>(ActiveSeat())];
            if (kill.was_melee.value_or(false)) {
                run_.last_melee_time = kill.now;
                ++a.melee_kills;
            }
            NoteAchievementKill(kill);  // CAREER's kinds of kill, a blast's kills, handguns only (rm/achievements.h)
            if (run_.skin_id == "lady_hunk_v3" && ++run_.unhurt_kills >= 20) {
                run_.unhurt_kills = 0;
                run_.lady_death_until = kill.now + 20.0;
                Event started = MakeEvent(EventType::PerkTriggered);
                started.Add("source", "lady_death").Add("trigger", "unhurt_kills").Add("seconds", 20);
                Emit(std::move(started));
            }
            ApplyBuildKill(kill, out);
            ChargeSkillsOnKill(kill, kill.now < run_.surge_until);  // G-Virus Surge's own kills don't fill it again
            MoveTricksOnKill(kill, out);
            SurgeOnKill(kill, out, owner_heals);
            // The build's kill-chain items (Mr. Death): the arena's chain reaching a step pays it.
            for (const SkinBuild::ChainItem& ci : run_.character.build.chain_items) {
                if (a.chain != ci.at || !caps_.Has(cap::kInventory)) continue;
                if (StopKeepsItemOut(ItemAsGameItem(run_.character.build, ci.item))) continue;  // the Quartermaster's Bet
                run_.item_grants.push_back(ItemGrant{ItemAsGameItem(run_.character.build, ci.item), ci.amount, "chain"});
                Event ce = MakeEvent(EventType::PerkTriggered);
                ce.Add("source", "build").Add("trigger", "chain").Add("chain", a.chain).Add("game_item", ci.item).Add("now", kill.now);
                Emit(std::move(ce));
            }
            // Claire's Harvardville: each kill of hers brings her special (her charge) that much sooner.
            if (const double refund = run_.character.build.special_refund_per_kill; refund > 0.0 && run_.character.build.special.Any()) {
                RefundSpecialClock(refund);
            }
            // Overcharge (Piers): every `every` kills charge the next gun hit; not while his skill holds the bolts (its stock
            // fills with the kills instead and the button fires them).
            const bool boltsOnButton = run_.character.build.skill_slot >= 0 &&
                                       run_.character.build.Special(run_.character.build.skill_slot).kind == "overcharge";
            if (const auto& oc = run_.character.build.overcharge;
                oc.every > 0 && !boltsOnButton && !run_.overcharged && ++run_.overcharge_kills >= oc.every) {
                run_.overcharge_kills = 0;
                run_.overcharged = true;
                Event oe = MakeEvent(EventType::PerkTriggered);
                oe.Add("source", "build").Add("trigger", "overcharge").Add("now", kill.now);
                Emit(std::move(oe));
            }
            // A carried charm's crafting (the Reloading Tool): every n-th kill while carried makes the next of its items.
            for (const CharmDef* c : CarriedCharmDefs()) {
                if (c->craft_every_kills <= 0 || c->craft_items.empty()) continue;
                if (++run_.craft_kills % c->craft_every_kills != 0) continue;
                const std::int64_t item = c->craft_items[static_cast<std::size_t>(run_.craft_next++) % c->craft_items.size()];
                if (StopKeepsItemOut(item)) continue;  // the Quartermaster's Bet
                run_.item_grants.push_back(ItemGrant{item, std::max(1, c->craft_amount), "charm:" + c->id});
                Event cr = MakeEvent(EventType::PerkTriggered);
                cr.Add("source", "charm").Add("trigger", "craft").Add("charm", c->id).Add("game_item", item).Add("now", kill.now);
                Emit(std::move(cr));
            }
            // The build's kill refill (Scavenger): by its chance, a share of the gun in hand's magazine.
            // With categories (Claire's Shotgun Rush) only a kill with one of those guns, no roll otherwise.
            const SkinBuild& refill = run_.character.build;
            bool refillGun = refill.kill_refill_categories.empty();
            if (!refillGun && weapon != nullptr) {
                if (const WeaponBaseDef* gun = content_->FindWeapon(weapon->base_id)) {
                    const std::string_view category = WeaponCategoryName(gun->category);
                    refillGun = std::find(refill.kill_refill_categories.begin(), refill.kill_refill_categories.end(), category) !=
                                refill.kill_refill_categories.end();
                }
            }
            // (No rounds from kills while the Quartermaster's Bet keeps ammo out: StopKeepsItemOut.)
            const bool betNoAmmo = StopKeepsItemOut(0x0201);
            if (refillGun && !betNoAmmo && refill.kill_refill_chance > 0.0 && refill.kill_refill_fraction > 0.0 &&
                (refill.kill_refill_chance >= 1.0 || streams_->combat.NextDouble() < refill.kill_refill_chance)) {
                out.refill_fraction = std::max(out.refill_fraction, refill.kill_refill_fraction);  // Ada's Lv 2 whole one stays
            }
            // A named gun's kill reload (Striker's): rounds back to it.
            if (weapon != nullptr && !betNoAmmo) {
                if (const NamedWeaponDef* named = NamedOf(*content_, *weapon); named != nullptr && named->reload_on_kill > 0) {
                    out.refill_rounds = named->reload_on_kill;
                }
            }
            // Wesker's Approval (Wesker's Test's prize, the Next Improvements workshop, 2026-12-10: "a melee kill reloads the gun
            // in your hands"): the adapter fills the gun in hand's magazine, free.
            if (kill.was_melee.value_or(false) && HasPerkEffect(EffectKind::ReloadOnMeleeKill)) out.melee_reload = true;
            // Kills feed the transformation (the Uroboros Wesker Oomph workshop, 2026-12-10): its seconds, or a mirrored one's
            // held window (an online guest's form, on the host).
            FeedTransformation(kill.now, 1);
            // A carried charm's kill stacks (the Uroboros Virus): one more, up to its most; none while a transformation
            // that spends them lasts (the virus is in use, 2026-11-30).
            int most = 0;
            for (const CharmDef* c : CarriedCharmDefs()) {
                if (!c->kill_stack_stats.empty()) most = std::max(most, c->kill_stack_max);
            }
            const CharmDef* form = TransformCharm();
            const bool held = kill.now < run_.stacks_held_until || (form != nullptr && form->transform.spends_stacks && Transformed(kill.now));
            if (run_.charm_stacks < most && !held) {
                ++run_.charm_stacks;
                Event st = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
                st.Add("source", "charm").Add("trigger", "kill_stack").Add("stacks", run_.charm_stacks).Add("now", kill.now);
                Emit(std::move(st));
            }
            AddKillProcs(kill, weapon, out);

            // Kill-streak record (+ legendary window extensions from the killing weapon).
            double extend = 0.0;
            if (weapon != nullptr) {
                for (const Affix& af : weapon->affixes) {
                    if (af.kind == AffixKind::UniqueKillStreakExtend) {
                        extend += af.value;
                        out.triggered.push_back(af.unique_id);
                    }
                }
            }
            double longest = 0.0;
            for (const auto& [id, stacks] : run_.perks) {
                const PerkDef* def = content_->FindPerk(id);
                if (def == nullptr) continue;
                for (const EffectDef& ef : def->effects) {
                    if (ef.kind == EffectKind::OutgoingDamageMult && ef.condition == ConditionKind::KillStreak) {
                        longest = std::max(longest, ef.AtStacks(stacks).window_seconds);
                    }
                }
            }
            if (extend > 0.0) {
                for (KillRecord& r : run_.kill_records) {
                    if (kill.now < r.time + longest + r.extra_seconds) r.extra_seconds += extend;
                }
            }
            run_.kill_records.push_back(KillRecord{kill.now, extend});
            const double keep = std::max(longest, 1.0);
            run_.kill_records.erase(
                std::remove_if(run_.kill_records.begin(), run_.kill_records.end(),
                               [&](const KillRecord& r) { return kill.now >= r.time + keep + r.extra_seconds + 60.0; }),
                run_.kill_records.end());
            if (run_.kill_records.size() > 512) {
                run_.kill_records.erase(run_.kill_records.begin(),
                                        run_.kill_records.begin() + static_cast<std::ptrdiff_t>(run_.kill_records.size() - 512));
            }
        }
        if (within_budget) {  // counted kills pay out (non-player ones only when the economy says so)
            const std::string kill_tx = (add ? "add" : "kill") + std::to_string(kill_index);
            // Every per-kill amount is exact (KillShare), the build's multiplier in it.
            const double build_mult = kill.grant_seat_effects
                                          ? run_.character.build.supplies_mult * (1.0 + run_.stats.supplies)
                                          : 1.0;
            const double elite_mult = kill.elite ? eco.elites.supplies_mult : 1.0;  // an elite pays more
            // A stop's: the run-only perks' (Blood Money) and the arena's (The Nest's hatch).
            const double stop_mult = a.stop.kill_naira_mult *
                                     (kill.grant_seat_effects ? std::max(0.0, 1.0 + PerkEffectSum(EffectKind::SuppliesKillMult, &EffectParams::value)) : 1.0);
            // Ascension's Thin wallet: kills pay less.
            const std::int64_t base = KillShare(eco.supplies.per_kill * reward_mult * build_mult * elite_mult * stop_mult *
                                                    Ascension().supplies_mult, kill_index);
            if (CreditTeam(ArenaTx(a.arena, kill_tx + ":base"), base, "kill", false)) out.supplies_awarded += base;

            if (kill.grant_seat_effects) {
                for (const auto& [id, stacks] : run_.perks) {
                    const PerkDef* def = content_->FindPerk(id);
                    if (def == nullptr) continue;
                    for (const EffectDef& ef : def->effects) {
                        const EffectParams p = ef.AtStacks(stacks);
                        if (ef.kind == EffectKind::HealOnKill && caps_.Has(cap::kHeal)) {
                            auto& heals = owner_heals ? *owner_heals : run_.heal_requests;
                            heals.push_back(HealRequest{p.amount_fraction_of_max, id, true});
                            out.heal_fraction_queued += p.amount_fraction_of_max;
                            out.triggered.push_back(id);
                        } else if (ef.kind == EffectKind::SuppliesOnKill) {
                            if (ef.melee_only && !kill.was_melee.value_or(false)) continue;
                            const bool hit = p.chance >= 1.0 || streams_->loot.NextDouble() < p.chance;
                            if (!hit) continue;
                            const std::int64_t amount = KillShare(p.amount * build_mult, kill_index);
                            if (CreditTeam(ArenaTx(a.arena, kill_tx + ":perk:" + id), amount, id, false)) {
                                out.supplies_awarded += amount;
                                out.triggered.push_back(id);
                            }
                        } else if (ef.kind == EffectKind::ItemOnKill && caps_.Has(cap::kInventory)) {
                            if (ef.melee_only && !kill.was_melee.value_or(false)) continue;
                            const int every = std::max(1, static_cast<int>(std::lround(p.every_kills)));
                            int& kills = run_.perk_kill_counts[id];
                            if (++kills % every != 0) continue;
                            if (p.chance > 0.0 && p.chance < 1.0 && streams_->loot.NextDouble() >= p.chance) continue;
                            const std::int64_t item = ItemAsGameItem(run_.character.build, static_cast<std::int64_t>(std::lround(p.game_item)));
                            if (StopKeepsItemOut(item)) continue;  // the Quartermaster's Bet
                            run_.item_grants.push_back(ItemGrant{item, std::max(1, static_cast<int>(std::lround(p.amount))), id});
                            out.triggered.push_back(id);
                        }
                    }
                }
            }
            // The build's own (Femme Fatale's melee heal, Soldier of Fortune's Naira), for the player's kills.
            if (playerKill && kill.grant_seat_effects) {
                const SkinBuild& own = run_.character.build;
                if (own.melee_kill_heal > 0.0 && kill.was_melee.value_or(false) && caps_.Has(cap::kHeal)) {
                    auto& heals = owner_heals ? *owner_heals : run_.heal_requests;
                    heals.push_back(HealRequest{own.melee_kill_heal, "build", true});
                    out.heal_fraction_queued += own.melee_kill_heal;
                }
                if (own.kill_supplies > 0) {
                    const std::int64_t amount = KillShare(static_cast<double>(own.kill_supplies), kill_index);
                    if (CreditTeam(ArenaTx(a.arena, kill_tx + ":build"), amount, "build", false)) out.supplies_awarded += amount;
                }
                // Krauser's arrows back from a melee kill (the user: "including mutated arm": the adapter reports its kills as melee).
                if (own.bow_arrows.Any() && own.bow_arrows.per_melee_kill > 0 && kill.was_melee.value_or(false)) {
                    run_.arrows_owed += own.bow_arrows.per_melee_kill;
                    out.arrows += own.bow_arrows.per_melee_kill;
                }
            }
            if (weapon != nullptr) {
                double per_kill = 0.0;
                for (const Affix& af : weapon->affixes) {
                    if (af.kind == AffixKind::SuppliesOnKill) per_kill += af.value;
                }
                // Its supplies by level (weapons.json per_level supplies_per_kill: the pistols).
                if (const WeaponBaseDef* gun = content_->FindWeapon(weapon->base_id)) {
                    per_kill += gun->per_level.supplies_per_kill * std::max(0, weapon->level - 1);
                }
                const std::int64_t amount = KillShare(per_kill * build_mult, kill_index);
                if (amount > 0 && CreditTeam(ArenaTx(a.arena, kill_tx + ":weapon"), amount, weapon->instance_id, false)) {
                    out.supplies_awarded += amount;
                }
            }
            for (const std::string& id : out.triggered) {
                Event t = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
                t.Add("source", id).Add("trigger", "kill");
                Emit(std::move(t));
            }
        }
    }
    out.remaining = RemainingEnemies();
    out.arena_complete = IsArenaComplete();
    Event e = MakeEvent(EventType::EnemyKilled);
    e.Add("by_player", playerKill).Add("counted", out.counted).Add("remaining", out.remaining)
        .Add("supplies", out.supplies_awarded).Add("now", kill.now);
    if (kill.weapon_id) e.Add("weapon_id", *kill.weapon_id);
    if (kill.was_melee) e.Add("melee", *kill.was_melee);
    if (kill.by_element) e.Add("by_element", true);
    if (kill.enemy_id) e.Add("enemy_id", *kill.enemy_id);
    if (out.heal_fraction_queued > 0.0) e.Add("heal_queued", out.heal_fraction_queued);
    Emit(std::move(e));
    return out;
}

int RunController::LadyDeathClock(double now) const {
    if (run_.lady_death_until <= now) return run_.unhurt_kills;
    return 20 + std::clamp(static_cast<int>(std::ceil(10 * (run_.lady_death_until - now))), 1, 200);
}

void RunController::MirrorLadyDeath(int clock, double now) {
    if (run_.skin_id != "lady_hunk_v3" || clock < 0 || clock > 220) return;
    run_.unhurt_kills = clock < 20 ? clock : 0;
    run_.lady_death_until = clock > 20 ? now + (clock - 20) / 10.0 : -1.0;
}

bool RunController::EatGoldenEgg() {
    if (!run_.active || run_.phase != Phase::ArenaActive || run_.skin_id != "jill_fairytale") return false;
    run_.basket_stacks = std::min(run_.basket_stacks + 1, 5);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "grandmas_basket").Add("trigger", "gold_egg").Add("stacks", run_.basket_stacks);
    Emit(std::move(e));
    return true;
}

bool RunController::TriggerFifthSurvivor() {
    if (!run_.active || run_.phase != Phase::ArenaActive || !run_.character.build.fifth_survivor || run_.survivor_used) return false;
    run_.survivor_used = true;
    return true;
}

void RunController::OnPlayerDamaged(const DamageEvent& damage) {
    if (damage.hp_max > 0.0) {
        run_.player_hp = damage.hp_after;
        run_.player_hp_max = damage.hp_max;
    }
    if (!run_.active || run_.phase != Phase::ArenaActive) {
        Event e = MakeEvent(EventType::PlayerDamaged, EventLevel::Debug);
        e.Add("ignored", true).Add("amount", damage.amount);
        Emit(std::move(e));
        return;
    }
    ArenaMetrics& a = *CurrentArena();
    ++a.damage_events;
    if (damage.amount > 0.0) {
        NoteHealthLoss();
        ++a.hits;
        run_.ach.hit = true;  // achievements: Flawless
        a.damage_taken += damage.amount;
        a.seat_damage_taken[static_cast<std::size_t>(ActiveSeat())] += damage.amount;
        a.seat_last_hit[static_cast<std::size_t>(ActiveSeat())] = damage.now;  // Score climb: the clean streak starts again
        // The style mode: a hit drops the gauge hit_letters letters (drained to now first).
        if (run_.style) {
            const EconomyConfig::Style& st = content_->economy().style;
            const int before = style::LetterOf(st, style::Drained(st, a.style_gauge, damage.now - a.style_gauge_at));
            a.style_gauge = style::Hit(st, style::Drained(st, a.style_gauge, damage.now - a.style_gauge_at));
            a.style_gauge_at = damage.now;
            // An Untouched mission fails on the hit (and the streak with it).
            MissionState& ms = a.missions[static_cast<std::size_t>(std::clamp(ActiveSeat(), 0, 3))];
            if (const MissionDef* m = content_->missions().Find(ms.id); m != nullptr && ms.Open(damage.now)) {
                missions::OnHit(ms, *m, damage.now);
                if (ms.failed) {
                    ms.streak = 0;
                    StyleClock(content_->missions().bonus_time, a, -content_->missions().bonus_time.miss_seconds, damage.now);
                    Event me = MakeEvent(EventType::PerkTriggered);
                    me.Add("source", "mission").Add("trigger", "missed").Add("mission", ms.id).Add("why", "hit").Add("now", damage.now);
                    Emit(std::move(me));
                }
            }
            Event se = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
            se.Add("source", "style").Add("trigger", "hit").Add("from", style::kLetters[static_cast<std::size_t>(before)])
                .Add("to", style::kLetters[static_cast<std::size_t>(style::LetterOf(st, a.style_gauge))]).Add("now", damage.now);
            Emit(std::move(se));
        } else {
            BonusOnHit(a, damage.now);  // a normal arena's Untouched Bonus Time card fails on any player's hit
        }
    }
    a.hp_max_seen = std::max(a.hp_max_seen, damage.hp_max);
    // A hurt skill fills with the share of health lost (G-Virus Surge).
    if (damage.amount > 0.0 && damage.hp_max > 0.0) ChargeSkillsOnHurt(damage.amount / damage.hp_max, damage.now);
    if (damage.amount > 0.0 && run_.charm_stacks > 0) {
        const auto charms = CarriedCharmDefs();
        if (std::any_of(charms.begin(), charms.end(), [](const CharmDef* c) { return c->stacks_end_on_hit; })) {
            Event st = MakeEvent(EventType::PerkTriggered);
            st.Add("source", "charm").Add("trigger", "stacks_lost").Add("stacks", run_.charm_stacks).Add("now", damage.now);
            Emit(std::move(st));
            run_.charm_stacks = 0;
        }
    }
    Event e = MakeEvent(EventType::PlayerDamaged);
    e.Add("amount", damage.amount).Add("hp_before", damage.hp_before).Add("hp_after", damage.hp_after)
        .Add("hp_max", damage.hp_max).Add("now", damage.now);
    Emit(std::move(e));
}

double RunController::PendingHeal() const {
    double total = 0.0;
    for (const HealRequest& h : run_.heal_requests) total += h.fraction_of_max;
    return std::min(total, 1.0);
}

// The game item behind a weapon instance, when the adapter can place it: through the port at
// once (fails when nothing fits), else queued. Weapons without a game id stay run-only.
Status RunController::PlaceWeaponItem(const WeaponInstance& weapon, std::string_view source) {
    const WeaponBaseDef* base = content_->FindWeapon(weapon.base_id);
    if (base == nullptr || base->game_item < 0 || !caps_.Has(cap::kInventory)) return Status::Success();
    if (inventory_ != nullptr) {
        if (inventory_->GiveWeapon(weapon, base->game_item, source) <= 0) {
            return Status::Error(ErrorCode::GrantFailed, "inventory full: " + base->name + " did not fit");
        }
    } else {
        run_.item_grants.push_back(ItemGrant{base->game_item, 1, std::string(source), weapon.instance_id});
    }
    Event e = MakeEvent(EventType::ItemGranted);
    e.Add("weapon", base->id).Add("game_item", base->game_item).Add("source", source);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::GrantItem(std::string_view equipment_id, int count, std::string_view source) {
    const EquipmentDef* def = content_->loadouts().FindEquipment(equipment_id);
    if (def == nullptr) return Status::Error(ErrorCode::NotEligible, "unknown item " + std::string(equipment_id));
    {  // the build's own item in its place (items_as: Safari Chris's bombs), from wherever it comes
        OfferContext ctx;
        ctx.content = content_.get();
        ctx.build = &run_.character.build;
        def = ItemAs(ctx, def);
    }
    if (def->game_item < 0) return Status::Error(ErrorCode::NotEligible, "item " + def->id + " has no game item");
    if (!caps_.Has(cap::kInventory)) return Status::Error(ErrorCode::NotEligible, "inventory capability is not available");
    int placed = std::max(1, count);
    if (inventory_ != nullptr) {
        placed = inventory_->Give(def->game_item, placed, source);
        if (placed <= 0) return Status::Error(ErrorCode::GrantFailed, "inventory full: " + def->name + " did not fit");
    } else {
        run_.item_grants.push_back(ItemGrant{def->game_item, placed, std::string(source)});
    }
    Event e = MakeEvent(EventType::ItemGranted);
    e.Add("item", def->id).Add("count", placed).Add("source", source);
    Emit(std::move(e));
    return Status::Success();
}

namespace {
bool SelectableCategory(PerkCategory c) {
    return c == PerkCategory::Style || c == PerkCategory::Supply || c == PerkCategory::Support;
}
}  // namespace

Status RunController::EquipPerk(std::string_view character_id, std::string_view perk_id) {
    const CharacterDef* ch = content_->FindCharacter(character_id);
    if (ch == nullptr) return Status::Error(ErrorCode::UnknownId, "unknown character '" + std::string(character_id) + "'");
    const PerkDef* def = content_->FindPerk(perk_id);
    if (def == nullptr) return Status::Error(ErrorCode::UnknownId, "unknown perk '" + std::string(perk_id) + "'");
    if (!def->enabled || !SelectableCategory(def->category)) {
        return Status::Error(ErrorCode::NotEligible, "perk '" + def->id + "' cannot be equipped");
    }
    if (!CharacterMayUsePerk(*def, *ch)) {
        return Status::Error(ErrorCode::NotEligible, "perk '" + def->id + "' is for another character");
    }
    if (def->unlock_cost_credits > 0 && profile_.unlocked_perks.count(def->id) == 0) {
        return Status::Error(ErrorCode::NotEligible, "perk '" + def->id + "' is locked");
    }
    std::vector<std::string>& slots = profile_.equipped_perks[ch->id];
    std::erase_if(slots, [&](const std::string& id) {
        const PerkDef* other = content_->FindPerk(id);
        return other == nullptr || other->category == def->category;
    });
    slots.push_back(def->id);
    Event e = MakeEvent(EventType::PerkEquipped);
    e.Add("character", ch->id).Add("perk", def->id).Add("category", PerkCategoryName(def->category));
    Emit(std::move(e));
    return SaveProfile("equip");
}

Status RunController::UnequipPerk(std::string_view character_id, PerkCategory category) {
    const CharacterDef* ch = content_->FindCharacter(character_id);
    if (ch == nullptr) return Status::Error(ErrorCode::UnknownId, "unknown character '" + std::string(character_id) + "'");
    const auto it = profile_.equipped_perks.find(ch->id);
    if (it == profile_.equipped_perks.end()) return Status::Success();
    const auto before = it->second.size();
    std::erase_if(it->second, [&](const std::string& id) {
        const PerkDef* other = content_->FindPerk(id);
        return other == nullptr || other->category == category;
    });
    if (it->second.size() == before) return Status::Success();
    if (it->second.empty()) profile_.equipped_perks.erase(it);
    Event e = MakeEvent(EventType::PerkEquipped);
    e.Add("character", ch->id).Add("category", PerkCategoryName(category)).Add("cleared", true);
    Emit(std::move(e));
    return SaveProfile("equip");
}

const PerkDef* RunController::EquippedPerk(std::string_view character_id, PerkCategory category) const {
    const auto it = profile_.equipped_perks.find(std::string(character_id));
    if (it != profile_.equipped_perks.end()) {
        for (const std::string& id : it->second) {
            const PerkDef* def = content_->FindPerk(id);
            if (def != nullptr && def->category == category) return def;
        }
    }
    if (category == PerkCategory::Style) {
        if (const CharacterDef* ch = content_->FindCharacter(character_id)) {
            if (!ch->starting_passive.empty()) return content_->FindPerk(ch->starting_passive);
        }
    }
    return nullptr;
}

std::vector<std::string> RunController::EquippedPerks(std::string_view character_id) const {
    std::vector<std::string> out;
    for (PerkCategory c : {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support}) {
        if (const PerkDef* def = EquippedPerk(character_id, c)) out.push_back(def->id);
    }
    return out;
}

std::vector<ItemGrant> RunController::TakeItemGrantsFrom(std::size_t first) {
    if (first >= run_.item_grants.size()) return {};
    const auto from = run_.item_grants.begin() + static_cast<std::ptrdiff_t>(first);
    std::vector<ItemGrant> out(std::make_move_iterator(from), std::make_move_iterator(run_.item_grants.end()));
    run_.item_grants.erase(from, run_.item_grants.end());
    return out;
}

std::vector<ItemGrant> RunController::ConsumeItemGrants() {
    std::vector<ItemGrant> out;
    out.swap(run_.item_grants);
    return out;
}

std::vector<HealRequest> RunController::ConsumeHealRequests() {
    std::vector<HealRequest> out;
    out.swap(run_.heal_requests);
    return out;
}

int RunController::DropKillHeals() {
    const auto before = run_.heal_requests.size();
    run_.heal_requests.erase(std::remove_if(run_.heal_requests.begin(), run_.heal_requests.end(),
                                            [](const HealRequest& h) { return h.on_kill; }),
                             run_.heal_requests.end());
    return static_cast<int>(before - run_.heal_requests.size());
}

bool RunController::IsArenaComplete() const {
    if (!run_.active || run_.phase != Phase::ArenaActive) return false;
    const ArenaMetrics* a = CurrentArena();
    return a != nullptr && a->budget_kills >= a->budget;
}

BossAddSource FindBossAdd(const Content& content, const std::string& unit_class) {
    BossAddSource out;
    out.enemy.unit_class = unit_class;
    auto entryOn = [&unit_class](const MapDef& m) -> const MapEnemy* {
        for (const MapEnemy& e : m.roster) {
            if (e.unit_class == unit_class) return &e;
        }
        return nullptr;
    };
    const auto& guests = content.economy().run_rosters.guests;
    if (const auto g = guests.find(unit_class); g != guests.end()) {
        if (const MapDef* m = content.FindMapByStage(g->second)) {
            if (const MapEnemy* e = entryOn(*m)) {
                out.enemy = *e;
                out.home = m;
            }
        }
    }
    for (const MapDef& m : content.maps()) {
        if (out.home != nullptr) break;
        if (m.boss && m.boss->unit_class == unit_class) {
            out.home = &m;
            out.boss = true;
            out.hp = m.boss->hp;
        } else if (const MapEnemy* e = entryOn(m)) {
            out.enemy = *e;
            out.home = &m;
        }
    }
    // As an add it is no special of its map and no guest.
    out.enemy.special = false;
    out.enemy.max_alive = 0;
    out.enemy.home = -1;
    return out;
}

std::optional<RunController::BossPhaseStart> RunController::BossWouldDie(double now) {
    if (!run_.active || run_.phase != Phase::ArenaActive || !director_ || !director_->map().boss) return std::nullopt;
    const MapBoss& boss = *director_->map().boss;
    if (boss_phases_used_ >= static_cast<int>(boss.phases.size())) return std::nullopt;
    BossPhaseStart s;
    s.index = boss_phases_used_++;
    s.count = static_cast<int>(boss.phases.size());
    s.phase = boss.phases[static_cast<std::size_t>(s.index)];
    s.hp = std::max(1, static_cast<int>(std::lround(director_->BossHp() * std::clamp(s.phase.hp_fraction, 0.01, 1.0))));
    std::vector<Director::AddSpec> adds;
    std::vector<Director::AddSpec> bosses;  // adds that are bosses themselves: last when they come one by one
    std::string names;
    for (const BossAdd& a : s.phase.adds) {
        const BossAddSource source = FindBossAdd(*content_, a.unit_class);
        for (int i = 0; i < a.count; ++i) (source.boss && s.phase.add_every > 0.0 ? bosses : adds).push_back(Director::AddSpec{source.enemy, source.hp});
        names += (names.empty() ? "" : " ") + a.unit_class + "x" + std::to_string(a.count);
    }
    const double from = now + s.phase.down_seconds;
    if (s.phase.add_every > 0.0) {
        // One by one (BossPhase::add_every), a boss among them last.
        adds.insert(adds.end(), bosses.begin(), bosses.end());
        for (std::size_t i = 0; i < adds.size(); ++i) director_->AddWave({adds[i]}, from + s.phase.add_every * static_cast<double>(i));
    } else {
        director_->AddWave(std::move(adds), from);
    }
    Event e = MakeEvent(EventType::BossPhase);
    e.Add("boss", boss.unit_class).Add("phase", s.index + 1).Add("of", s.count).Add("hp", s.hp).Add("adds", names)
        .Add("down_seconds", s.phase.down_seconds).Add("now", now);
    Emit(std::move(e));
    return s;
}

int RunController::BossPhasesLeft() const {
    if (!run_.active || run_.phase != Phase::ArenaActive || !director_ || !director_->map().boss) return 0;
    return std::max(0, static_cast<int>(director_->map().boss->phases.size()) - boss_phases_used_);
}

const EconomyConfig::Champions::Class* RunController::Champion() const {
    if (!run_.active || run_.phase != Phase::ArenaActive || !director_ || !director_->map().boss) return nullptr;
    return champion_;
}

int RunController::ChampionHealth(double share, double now) {
    const auto* champion = Champion();
    if (champion == nullptr || !std::isfinite(share) || champion_quiet_) return 0;  // a stop's champion: his men or none
    const EconomyConfig::Champions& c = content_->economy().champions;
    int called = 0;
    while (champion_adds_used_ < c.add_at.size() && share <= c.add_at[champion_adds_used_]) {
        ++champion_adds_used_;
        // The map's most common regular enemy the director can make here (online, a class the adapter has not verified is
        // unavailable: the next most common comes instead, so the fight keeps its adds).
        std::vector<Director::AddSpec> adds;
        const auto found = std::find_if(champion_adds_.begin(), champion_adds_.end(),
                                        [&](const MapEnemy& e) { return !director_->IsUnavailable(e.unit_class); });
        const MapEnemy* common = found != champion_adds_.end() ? &*found : nullptr;
        // The champion boss stands still and can't be hurt for a moment after each chunk (the user's note on q.cboss).
        if (champion_view_ && champion_view_->boss && c.boss.pause_seconds > 0.0) champion_pause_until_ = now + c.boss.pause_seconds;
        const int count = champion_adds_count_ > 0 ? champion_adds_count_ : c.adds;
        if (common == nullptr || count <= 0) continue;
        for (int i = 0; i < count; ++i) {
            Director::AddSpec spec;
            spec.enemy = *common;
            spec.enemy.special = false;
            spec.enemy.max_alive = 0;
            spec.enemy.home = -1;
            adds.push_back(std::move(spec));
        }
        director_->AddWave(std::move(adds), now);
        called += count;
        Event e = MakeEvent(EventType::BossPhase);
        e.Add("boss", champion->unit_class).Add("champion", true).Add("phase", static_cast<int>(champion_adds_used_) + 1)
            .Add("of", static_cast<int>(c.add_at.size()) + 1).Add("share", share).Add("adds", common->unit_class + "x" + std::to_string(count))
            .Add("paused_until", champion_pause_until_)
            .Add("now", now);
        Emit(std::move(e));
    }
    return called;
}

// Online too since 2026-12-23 (desk new-enemies-online: the Shrieker's call on the host's run; the partner's PC sees them as the
// host's other enemies).
int RunController::CallReinforcements(int count, double now) {
    if (!run_.active || !director_ || count <= 0 || run_.phase != Phase::ArenaActive) return 0;
    const MapEnemy* common = nullptr;
    for (const MapEnemy& e : director_->map().roster) {
        if (e.special || e.weight <= 0.0 || director_->IsUnavailable(e.unit_class)) continue;
        if (common == nullptr || e.weight > common->weight) common = &e;
    }
    if (common == nullptr) return 0;
    MapEnemy called = *common;
    called.max_alive = 0;
    called.home = -1;
    int came = 0;
    bool joined = false;
    if (!director_->map().boss) {
        // A regular arena: they join its budget, so the counter shows them and the arena waits for them (the user, 2026-12-18:
        // "when they died they didn't count on the enemy counter, there's more enemies than the counter").
        // Online (2026-12-23) out of the arena's own count: both PCs show the opening count all arena long.
        came = director_->CallIn(called, count, now, !online_run_);
        if (ArenaMetrics* a = CurrentArena(); a != nullptr && came > 0 && !online_run_) a->budget += came;
        joined = came > 0 && !online_run_;
    } else {
        // A boss arena clears on its boss: they come as its adds, outside the budget.
        std::vector<Director::AddSpec> adds;
        for (int i = 0; i < count; ++i) {
            Director::AddSpec spec;
            spec.enemy = called;
            spec.called = true;  // regular enemies, not a boss's adds
            adds.push_back(std::move(spec));
        }
        director_->AddWave(std::move(adds), now);
        came = count;
    }
    if (came <= 0) return 0;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "enemy").Add("trigger", "call_two").Add("class", common->unit_class).Add("count", came).Add("budget", joined)
        .Add("remaining", RemainingEnemies()).Add("now", now);
    Emit(std::move(e));
    return came;
}

std::optional<MapEnemy> RunController::EnragedBossAdd() const {
    if (!run_.active || Ascension().boss_adds <= 0) return std::nullopt;
    for (auto it = run_.results.rbegin(); it != run_.results.rend(); ++it) {
        if (it->boss || it->arena_name.empty() || !it->stop_id.empty()) continue;
        for (const MapDef& m : content_->maps()) {
            if (m.boss || m.name != it->arena_name) continue;
            // Most common first; the first that travels (a guest's entry: its home map's, so it loads anywhere).
            std::vector<const MapEnemy*> regular;
            for (const MapEnemy& e : m.roster) {
                if (!e.special && e.weight > 0.0) regular.push_back(&e);
            }
            std::stable_sort(regular.begin(), regular.end(), [](const MapEnemy* a, const MapEnemy* b) { return a->weight > b->weight; });
            for (const MapEnemy* e : regular) {
                if (std::optional<MapEnemy> guest = GuestEntry(*content_, e->unit_class)) {
                    guest->special = false;
                    guest->max_alive = 0;
                    return guest;
                }
            }
        }
    }
    return std::nullopt;
}

int RunController::EnragedBossHealth(double share, double now) {
    if (!enraged_add_ || !std::isfinite(share) || Champion() != nullptr || !run_.active || run_.phase != Phase::ArenaActive || !director_ ||
        !director_->map().boss) {
        return 0;
    }
    const AscensionMods& asc = Ascension();
    int called = 0;
    while (enraged_adds_used_ < asc.boss_add_at.size() && share <= asc.boss_add_at[enraged_adds_used_]) {
        ++enraged_adds_used_;
        if (asc.boss_adds <= 0 || director_->IsUnavailable(enraged_add_->unit_class)) continue;
        std::vector<Director::AddSpec> adds;
        for (int i = 0; i < asc.boss_adds; ++i) {
            Director::AddSpec spec;
            spec.enemy = *enraged_add_;
            adds.push_back(std::move(spec));
        }
        director_->AddWave(std::move(adds), now);
        called += asc.boss_adds;
        Event e = MakeEvent(EventType::BossPhase);
        e.Add("boss", director_->map().boss->unit_class).Add("enraged", true).Add("call", static_cast<int>(enraged_adds_used_))
            .Add("of", static_cast<int>(asc.boss_add_at.size())).Add("share", share)
            .Add("adds", enraged_add_->unit_class + "x" + std::to_string(asc.boss_adds)).Add("now", now);
        Emit(std::move(e));
    }
    return called;
}

int RunController::ChampionPhase() const {
    return Champion() != nullptr ? static_cast<int>(champion_adds_used_) + 1 : 0;
}

int RunController::ChampionPhases() const {
    if (Champion() == nullptr) return 0;
    return champion_quiet_ ? 1 : static_cast<int>(content_->economy().champions.add_at.size()) + 1;
}

int RunController::ChampionGuardsLeft() const {
    if (Champion() == nullptr || guards_total_ <= 0 || !director_) return -1;
    // His men are the arena's only adds (a stop's fight on its own map has no big one breaking in and no enraged adds): those
    // out or asked for, and those still to come. One the director dropped (three failed spawns, its class not loaded) is gone.
    return guards_to_come_ + director_->adds_alive() + director_->adds_waiting();
}

void RunController::QueueGuards(double now) {
    if (guards_to_come_ <= 0 || !director_ || Champion() == nullptr) return;
    int room = guards_at_once_ - (director_->adds_alive() + director_->adds_waiting());
    std::vector<Director::AddSpec> wave;
    while (room > 0 && guards_to_come_ > 0) {
        std::vector<double> weights;
        weights.reserve(guard_pool_.size());
        for (const MapEnemy& e : guard_pool_) weights.push_back(director_->IsUnavailable(e.unit_class) ? 0.0 : std::max(0.0, e.weight));
        const std::size_t i = guard_rng_.WeightedIndex(weights);
        if (i >= guard_pool_.size()) {
            // None of them can be made here: the men still to come never will.
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "stop").Add("trigger", "guards_unavailable").Add("champion", champion_->unit_class)
                .Add("never_came", guards_to_come_).Add("now", now);
            Emit(std::move(e));
            guards_to_come_ = 0;
            break;
        }
        Director::AddSpec spec;
        spec.enemy = guard_pool_[i];
        spec.enemy.special = false;
        spec.enemy.max_alive = 0;
        spec.enemy.home = -1;
        spec.with_boss = true;  // with him, never before
        wave.push_back(std::move(spec));
        --guards_to_come_;
        --room;
    }
    if (!wave.empty()) director_->AddWave(std::move(wave), now);
    NoteGuardsDown(now);
}

void RunController::NoteGuardsDown(double now) {
    if (guards_down_said_ || ChampionGuardsLeft() != 0) return;
    guards_down_said_ = true;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "stop").Add("trigger", "guards_down").Add("champion", champion_->unit_class).Add("guards", guards_total_)
        .Add("now", now);
    Emit(std::move(e));
}

bool RunController::BossAllowed(int map_key) const {
    return boss_stages_.empty() || std::find(boss_stages_.begin(), boss_stages_.end(), map_key) != boss_stages_.end();
}

std::vector<int> RunController::AllowedBosses(std::vector<int> keys) const {
    keys.erase(std::remove_if(keys.begin(), keys.end(), [this](int key) { return !BossAllowed(key); }), keys.end());
    return keys;
}

Status RunController::BossToChampion(std::string_view champion_class, std::vector<MapEnemy> adds, double now) {
    constexpr std::string_view op = "boss_to_champion";
    if (!run_.active || run_.phase != Phase::ArenaActive) return Fail(op, ErrorCode::WrongPhase, "no arena running");
    if (!director_ || !director_->map().boss || champion_ != nullptr || boss_fell_back_)
        return Fail(op, ErrorCode::InvalidEncounter, "no boss of its own in this arena");
    const auto& classes = content_->economy().champions.classes;
    const auto found = std::find_if(classes.begin(), classes.end(), [&](const auto& c) { return c.unit_class == champion_class; });
    if (found == classes.end()) return Fail(op, ErrorCode::InvalidArgument, "no such champion class");
    // Its health as BeginArena gives a champion fight's: its own times hp_mult and the arena's champion multiplier, at most
    // 32000 once the director's boss multiplier (co-op's) is on it.
    const double mult = std::max(0.1, director_->boss_hp_mult());
    MapBoss boss;
    boss.unit_class = found->unit_class;
    boss.name = found->name;
    boss.hp = std::clamp(static_cast<int>(std::lround(found->hp * content_->economy().champions.hp_mult * ChampionHpMult())), 1,
                         std::max(1, static_cast<int>(32000.0 / mult)));
    const std::string was = director_->map().boss->unit_class;
    if (!director_->ReplaceBoss(boss)) return Fail(op, ErrorCode::InvalidEncounter, "the boss's arena has gone on");
    champion_ = &*found;
    champion_adds_used_ = 0;
    champion_adds_.clear();
    // Its title, affixes, enrage and pauses as any online champion fight's (2026-12-21, the Online: the next steps workshop's
    // B: "champion titles, affixes and enrage").
    champion_view_ = ChampionViewFor(*found, nullptr, ChampionViewBoss(false));
    champion_pause_until_ = -1.0;
    for (MapEnemy& e : adds) {
        if (!e.special && e.weight > 0.0 && e.unit_class != found->unit_class) champion_adds_.push_back(std::move(e));
    }
    std::stable_sort(champion_adds_.begin(), champion_adds_.end(), [](const MapEnemy& a, const MapEnemy& b) { return a.weight > b.weight; });
    enraged_add_.reset();
    // A Nightmare's boss that could not be made: nothing of it is left (its second, its crew), the champion is a plain one.
    if (nightmare_) {
        nightmare_.reset();
        director_->DropSecondBoss();
        if (ArenaMetrics* a = CurrentArena()) a->budget = director_->budget();
    }
    boss_fell_back_ = true;
    // A Bonus Time card under way was the boss's: it starts over with the champion, its full time to come.
    if (ArenaMetrics* a = CurrentArena(); a != nullptr && a->bonus.Open(now)) {
        if (a->bonus_waiting < 0) a->bonus_waiting = a->bonus_owner;
        a->bonus.id.clear();
        a->bonus_given = std::max(0, a->bonus_given - 1);
    }
    Event e = MakeEvent(EventType::BossPhase);
    e.Add("boss", was).Add("champion", true).Add("fell_back_to", found->unit_class).Add("hp", director_->BossHp()).Add("now", now);
    Emit(std::move(e));
    return Status::Success();
}

std::vector<int> RunController::BossPlaceArenas() const {
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    std::vector<int> arenas;
    if (EndlessRun()) {
        const int every = std::max(1, ladder.endless.boss_every);
        for (int a = every; a <= run_.arena_count; a += every) arenas.push_back(a);
    } else if (const auto* length = ladder.enabled ? ladder.Find(run_.length_id) : nullptr) {
        for (const auto* tier : ladder.BossTiers(length->id)) arenas.push_back(tier->arenas);
    }
    return arenas;
}

bool RunController::BossPlace(int arena) const {
    if (!champions_) return false;
    const std::vector<int> arenas = BossPlaceArenas();
    return std::find(arenas.begin(), arenas.end(), arena) != arenas.end();
}

void RunController::MarkChampions(std::size_t from_layer) {
    if (!champions_) return;
    // The arenas (1-based) where a boss would be: the ladder's boss arenas up to the run's length, or endless every
    // boss_every.
    const std::vector<int> arenas = BossPlaceArenas();
    auto& layers = run_.run_map.layers;
    for (const int arena : arenas) {
        const auto layer = static_cast<std::size_t>(arena - 1);
        if (arena < 1 || layer < from_layer || layer >= layers.size()) continue;
        for (RunMapNode& node : layers[layer]) {
            const MapDef* map = content_->FindMapByStage(node.map_key);
            node.champion = map != nullptr && !map->boss && ChampionFor(*map) != nullptr;
        }
    }
}

void RunController::SetArenaPool(std::vector<int> arenas, int first) {
    arena_pool_ = std::move(arenas);
    first_arena_ = first;
    // An online run's maps are its pool (a session without one plays its one stage): a stop's fight on another map would
    // ask the session for a stage it cannot load (Chela's Dream's The Mines, 2026-12-20).
    if (online_run_ && !arena_pool_.empty()) {
        online_limits_.maps = arena_pool_;
        stops_left_out_.clear();
        online_stops_ = std::make_shared<const StopsConfig>(OnlineStops(*content_, content_->stops(), &stops_left_out_, &online_limits_));
    }
}

bool RunController::OnlineAllows(const std::string& unit_class) const {
    const auto& classes = online_limits_.classes;
    return !online_run_ || classes.empty() || std::find(classes.begin(), classes.end(), unit_class) != classes.end();
}

const EconomyConfig::Champions::Class* RunController::ChampionFor(const MapDef& map) const {
    return boss_champion_ ? boss_champion_.get() : content_->economy().champions.For(map, online_run_);
}

void RunController::MarkRouteChampions(std::uint64_t seed) {
    const EconomyConfig::Champions& c = content_->economy().champions;
    // Offline with bosses; online too where its real bosses are on (2026-12-21, the Online: the next steps workshop's B: "the
    // 8 bosses ... champion titles, affixes and enrage", from the user's "whatever is left from the solo so it is more like
    // it"), the layers where a boss would be left to MarkChampions. Never with the boss probe (every champion its boss).
    if (!bosses_ || boss_champion_ || c.route_chance <= 0.0 || run_.style) return;  // a style run fights no champions
    Rng rng = Rng::Derive(seed, streams::kChampionRoute);
    auto& layers = run_.run_map.layers;
    const std::vector<int> places = champions_ ? BossPlaceArenas() : std::vector<int>{};
    bool last = false;  // the layer before held one
    for (std::size_t d = 0; d < layers.size(); ++d) {
        const int arena = static_cast<int>(d) + 1;
        std::vector<std::size_t> eligible;
        std::optional<std::size_t> home;  // the first node whose map is a champion's home: him, there, and more often
        // A boss's place (online): MarkChampions' marks kept, none of its own; as a boss layer for the next.
        bool bossLayer = std::find(places.begin(), places.end(), arena) != places.end();
        const bool place = bossLayer;
        for (std::size_t n = 0; n < layers[d].size(); ++n) {
            if (!place) layers[d][n].champion = false;
            const MapDef* m = content_->FindMapByStage(layers[d][n].map_key);
            if (m != nullptr && m->boss) bossLayer = true;
            // Online: a heavyweight its run may field (OnlineAllows; offline every one).
            const auto* champion = m != nullptr && !m->boss ? c.For(*m, online_run_) : nullptr;
            if (champion == nullptr || !OnlineAllows(champion->unit_class)) continue;
            eligible.push_back(n);
            if (!home && c.Home(*m, online_run_) != nullptr) home = eligible.size() - 1;
        }
        // Two draws a layer whatever it holds: a layer's marks never depend on another's draws.
        const bool hit = rng.Chance(c.RouteChance(home.has_value()));
        const std::size_t drawn = rng.Index(std::max<std::size_t>(1, eligible.size()));
        const std::size_t which = home.value_or(drawn);
        const bool fork = layers[d].size() > 1;
        last = hit && fork && !last && !bossLayer && arena >= c.route_from_arena && which < eligible.size();
        if (last) layers[d][eligible[which]].champion = true;
    }
}

bool RunController::RouteChampionAt(int layer, int node) const {
    if (!bosses_ || boss_champion_ || content_->economy().champions.route_chance <= 0.0 || run_.style || layer < 0 || node < 0) return false;
    const auto& layers = run_.run_map.layers;
    const auto l = static_cast<std::size_t>(layer);
    const auto n = static_cast<std::size_t>(node);
    // Online the champion where a boss would be is no route champion (MarkChampions).
    return l < layers.size() && n < layers[l].size() && layers[l][n].champion && !BossPlace(layer + 1);
}

bool RunController::RouteChampionNow() const { return run_.active && RouteChampionAt(run_.map_layer, run_.map_node); }

double RunController::RewardMult(const RouteDef* route) const {
    const double base = route != nullptr ? route->reward_mult : 1.0;
    const EconomyConfig::Champions& c = content_->economy().champions;
    if (CultArena()) return base * content_->economy().project_bingo.cult.reward_mult;  // as a champion route
    if (NightmareNow()) return base * content_->economy().nightmare.pay.reward_mult;
    // Its pay grows with its health (q.balance "scale").
    return RouteChampionNow() ? base * c.route_reward_mult * (c.pay_with_health ? c.Growth(run_.arena_index) : 1.0) : base;
}

bool RunController::ChampionScales() const {
    if (boss_champion_) return false;
    // Online (2026-12-21, the workshop's B): a route champion as solo's; where a boss would be, and a boss's fallback, the numbers
    // they had.
    return online_run_ || champions_ ? RouteChampionNow() : true;
}

bool RunController::ChampionViewBoss(bool stop_champion) const {
    if (!content_->economy().champions.boss.enabled || boss_champion_ || stop_champion) return false;
    // Offline a route champion's; online every champion fight's (2026-12-21, the Online: the next steps workshop's B: the solo
    // row "Titles, affixes, enrage; the boss bar names them" for online's "Plain").
    return online_run_ || RouteChampionNow();
}

RunController::ChampionBossView RunController::ChampionViewFor(const EconomyConfig::Champions::Class& champion,
                                                               const EconomyConfig::EnemyMod* mod, bool boss) const {
    const EconomyConfig::Champions& cc = content_->economy().champions;
    ChampionBossView view;
    view.name = mod != nullptr ? mod->name : champion.name;
    view.mod = mod;
    if (boss) {
        view.boss = true;
        view.title = mod != nullptr && !mod->title.empty() ? mod->title : champion.title;
        view.affixes = ChampionBossAffixes(cc, run_.seed, run_.arena_index, Ascension().champion_affixes);
        view.enrage_at = cc.boss.enrage_at;
        view.enrage_speed = cc.boss.enrage_speed;
    }
    if (mod != nullptr) {
        for (const std::string& a : mod->affixes) {
            if (std::find(view.affixes.begin(), view.affixes.end(), a) == view.affixes.end()) view.affixes.push_back(a);
        }
    }
    return view;
}

double RunController::ChampionHpMult() const {
    // The New Enemies workshop (q.balance "scale"): x1.0 at arena 2, about x1.5 by arena 10, endless too.
    const EconomyConfig::Champions& c = content_->economy().champions;
    if (c.growth_per_arena > 0.0 && ChampionScales()) return c.Growth(run_.arena_index);
    if (EndlessRun()) return EndlessBossHpMult(run_.arena_index);
    const EconomyConfig::Ladder& ladder = content_->economy().ladder;
    const auto* length = ladder.enabled ? ladder.Find(run_.length_id) : nullptr;
    if (length == nullptr) return 1.0;
    const auto* tier = ladder.TierAt(length->id, run_.arena_index);
    return tier != nullptr ? tier->boss_hp_mult : 1.0;
}

int RunController::RemainingEnemies() const {
    if (!run_.active || run_.phase != Phase::ArenaActive) return 0;
    const ArenaMetrics* a = CurrentArena();
    return a == nullptr ? 0 : std::max(0, a->budget - a->budget_kills);
}

Result<ArenaResult> RunController::CompleteArena(double now, ArenaEnd end) {
    constexpr std::string_view op = "complete_arena";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::ArenaActive) {
        return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    const bool cut = end == ArenaEnd::Cut;
    if (cut) {
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "run_card").Add("trigger", "arena_cut").Add("arena", run_.arena_index).Add("remaining", RemainingEnemies());
        Emit(std::move(e));
    }
    if (!cut && (run_.style ? !ArenaTimeUp(now) : !(IsArenaComplete() || ArenaTimeUp(now)))) {
        if (run_.style) {
            const std::optional<double> left = ArenaTimeLeft(now);
            return Fail(op, ErrorCode::ArenaNotComplete, std::to_string(static_cast<int>(std::ceil(left.value_or(0.0)))) + " s of the stage remain");
        }
        return Fail(op, ErrorCode::ArenaNotComplete, std::to_string(RemainingEnemies()) + " enemies remain");
    }
    ArenaMetrics& a = *CurrentArena();
    const RouteDef& route = *Route();
    const EconomyConfig& eco = content_->economy();
    ForEachSeat([&](int) {
        EndTransformation(now);  // a form ends with its arena, its seconds with it
        EndSurge(now);  // and G-Virus Surge
    });
    a.end_time = now;
    a.completed = true;
    const double elapsed = std::max(0.0, now - a.start_time);
    const double hp_max = a.hp_max_seen > 0.0 ? a.hp_max_seen : run_.player_hp_max.value_or(0.0);
    Rating rating = ComputeRating(eco.rating, elapsed, route.modifiers.par_time_seconds, a.JudgedDamage(), hp_max, a.deaths);
    // Score climb: the clear's bonuses, then the letter on the arena's own par (a death keeps it at C, without S+).
    score::Clear bonus;
    score::Grade grade;
    style::Grade styleGrade;
    const BonusTimeConfig& bonusTime = content_->missions().bonus_time;
    std::int64_t bonusTimePoints = 0;
    if (run_.style) {
        // The style mode: the stage's points on its par (no clear bonuses: points come from style alone).
        styleGrade = style::GradeOf(eco.style, a.score, a.style_par);
        rating = a.deaths > 0 ? Rating::C : style::RatingOf(styleGrade.passed).value_or(Rating::C);
        grade.plus = a.deaths == 0 && styleGrade.passed == 5;
        grade.passed = styleGrade.passed;
        grade.par = styleGrade.par;
    } else if (eco.rating.score.enabled) {
        if (!cut) {
            bonus = score::ClearBonuses(eco.rating.score, a.score, a.Untouched(), elapsed, route.modifiers.par_time_seconds,
                                        a.last_kill_melee);
        }
        a.score += bonus.Total();
        // Bonus Time cards done (rm/missions.h): each a share of the arena's par on its score.
        if (a.bonus_done > 0) {
            const double par = static_cast<double>(std::max<std::int64_t>(0, a.worth)) * eco.rating.score.par_mult;
            bonusTimePoints = static_cast<std::int64_t>(std::llround(par * bonusTime.par_share)) * a.bonus_done;
            a.score += bonusTimePoints;
        }
        grade = score::GradeOf(eco.rating.score, a.score, a.worth);
        rating = a.deaths > 0 ? Rating::C : grade.letter.value_or(Rating::C);
        if (a.deaths > 0) grade.plus = false;
    }
    if (cut) {
        // Cut short: graded C, no S+.
        rating = Rating::C;
        grade.plus = false;
    }
    // A style stage's seconds over the cap (rm/missions.h BonusTimeConfig): points once it is over, after its rank.
    if (run_.style && a.spare_seconds > 0.0 && bonusTime.enabled) {
        bonusTimePoints = static_cast<std::int64_t>(std::llround(a.spare_seconds * static_cast<double>(bonusTime.spare_second_points)));
        a.score += bonusTimePoints;
    }

    if (!cut) {
        CreditTeam(ArenaTx(a.arena, "clear"),
                   RoundAmount(static_cast<double>(eco.supplies.per_arena_clear) * RewardMult(&route) * Ascension().supplies_mult),
                   "arena_clear");
    }
    // (Bonus Time cards done paid their Naira when they were done: BonusDone.)
    if (!cut) ForEachSeat([&](int) {
        // The build's own items on every clear (RE6 Chris's hand grenade).
        if (caps_.Has(cap::kInventory)) {
            if (run_.skin_id == "jill_fairytale" && rating == Rating::S)
                run_.item_grants.push_back(ItemGrant{0x013E, 1, "build"});
            for (const auto& [item, amount] : run_.character.build.clear_items)
                run_.item_grants.push_back(ItemGrant{ItemAsGameItem(run_.character.build, item), amount, "build"});
        }
        // Krauser's arrows on every clear.
        if (const auto& bow = run_.character.build.bow_arrows; bow.Any() && bow.per_clear > 0) run_.arrows_owed += bow.per_clear;
        for (const auto& [id, stacks] : run_.perks) {
            const PerkDef* def = content_->FindPerk(id);
            if (def == nullptr) continue;
            for (const EffectDef& ef : def->effects) {
                if (ef.kind == EffectKind::ItemOnArenaClear && caps_.Has(cap::kInventory)) {
                    const EffectParams p = ef.AtStacks(stacks);
                    run_.item_grants.push_back(ItemGrant{ItemAsGameItem(run_.character.build, static_cast<std::int64_t>(std::lround(p.game_item))),
                                                         std::max(1, static_cast<int>(std::lround(p.amount))), id});
                    Event t = MakeEvent(EventType::PerkTriggered);
                    t.Add("source", id).Add("trigger", "arena_clear");
                    Emit(std::move(t));
                    continue;
                }
                if (ef.kind != EffectKind::SuppliesOnArenaClear) continue;
                // Clean Sweep, a stop's Clean Hands: split screen by the team's hits; online by the player's own (2026-12-21, the
                // "Online: the next steps" workshop: "Clean Sweep goes by the hits you take yourself").
                if (ef.require_no_damage && !(online_run_ ? a.SeatUntouched(ActiveSeat()) : a.Untouched())) continue;
                if (CreditTeam(ArenaTx(a.arena, "clear:perk:" + id), RoundAmount(ef.AtStacks(stacks).amount), id)) {
                    Event t = MakeEvent(EventType::PerkTriggered);
                    t.Add("source", id).Add("trigger", "arena_clear");
                    Emit(std::move(t));
                }
            }
        }
    });

    const double credits = (static_cast<double>(eco.credits.per_kill * a.player_kills) +
                            (cut ? 0.0 : static_cast<double>(eco.credits.per_arena_clear) * eco.credits.rating_mult[RatingIndex(rating)])) *
                           route.credit_mult;
    // A style run banks no Credits (the user's pick: "Only a style rank").
    const std::int64_t accrued =
        run_.style ? 0
                   : RoundAmount(credits * (grade.plus ? eco.rating.score.plus_credits_mult : 1.0) * std::max(0.0, a.stop.reward_mult) *
                                 RunCreditsMult());  // Ascension: more Credits a level
    a.credits_accrued += accrued;
    run_.credits_pending += accrued;

    ArenaResult result;
    result.arena = a.arena;
    result.route_id = a.route_id;
    result.cut = cut;
    result.time_seconds = elapsed;
    result.kills = a.player_kills;
    result.damage_taken = a.damage_taken;
    result.no_damage = a.Untouched();
    result.redone = a.redone;
    result.deaths = a.deaths;
    result.rating = rating;
    result.supplies_awarded = a.supplies_awarded;
    result.seat_supplies = a.seat_supplies;
    result.credits_accrued = a.credits_accrued;
    result.score = a.score;
    result.plus = grade.plus;
    result.bonus_untouched = bonus.untouched;
    result.bonus_quick = bonus.quick;
    result.bonus_finisher = bonus.finisher;
    result.score_par = grade.par;
    result.style = run_.style;
    result.style_marks = run_.style && a.deaths == 0 ? styleGrade.passed : 0;
    result.style_peak = a.style_peak;
    result.melee_kills = a.melee_kills;
    result.hits = a.hits;
    result.best_chain = a.best_chain;
    result.score_marks = run_.style ? styleGrade.passed : grade.passed;
    result.big_kills = a.big_kills;
    result.letter_kills = a.style_letter_kills;
    result.letter_points = a.style_letter_points;
    for (const MissionState& ms : a.missions) {
        result.missions_given += ms.given;
        result.missions_done += ms.finished;
        result.mission_points += ms.points;
    }
    result.bonus_given = a.bonus_given;
    result.bonus_done = a.bonus_done;
    result.bonus_missed = a.bonus_missed;
    result.bonus_points = bonusTimePoints;
    for (const std::int64_t n : a.bonus_naira) result.bonus_naira += n;
    result.bonus_credits = a.bonus_credits;
    result.style_added = a.style_added;
    std::string beatenBoss;  // "boss:<class>" when its boss was beaten here (achievements)
    if (!cut) NoteMapWon(map_stage_);  // a new map loses its NEW tag
    if (const MapDef* map = content_->FindMapByStage(map_stage_)) {
        result.arena_name = map->name;
        // A boss arena whose boss became its champion fight (BossToChampion) beat no boss.
        result.boss = map->boss.has_value() && !boss_fell_back_;
        // A boss left standing is not beaten, nor one the director could never make (DirectorGiveUp).
        if (result.boss && !cut && a.written_off == 0) {
            RecordBossBeaten(map_stage_);
            beatenBoss = map->boss->Key();
            if (nightmare_) result.nightmare = nightmare_->name;
        }
    }
    if (result.nightmare.empty()) nightmare_.reset();  // left standing or cut short: it pays as any arena
    AchievementArenaEnd(result, a, beatenBoss, route.modifiers.par_time_seconds);
    // The run's last boss beaten after the needs_hard bosses: the finale's arena follows.
    const EconomyConfig::Ladder& ladder = eco.ladder;
    if (const auto* length = ladder.enabled ? ladder.Find(run_.length_id) : nullptr;
        length != nullptr && result.boss && run_.arena_index == length->arenas && run_.arena_count == length->arenas &&
        FinalePossible(*length) && FinaleEarned() && run_.run_map.layers.size() > static_cast<std::size_t>(length->arenas)) {
        run_.arena_count = length->arenas + 1;
        Event f = MakeEvent(EventType::PerkTriggered);
        f.Add("source", "ladder").Add("trigger", "finale_earned").Add("map", ladder.finale.boss);
        Emit(std::move(f));
    }
    // Endless: its last arena (a boss) cleared, the map reaches boss_every arenas further.
    if (EndlessRun() && run_.arena_index >= run_.arena_count) ExtendEndless();
    // A Nightmare beaten (the answer "perk"): a key, and a pick of run-only perks after the reward. The run's last arena has no
    // reward after it: the run's Credits grow instead.
    if (!result.nightmare.empty()) {
        const EconomyConfig::Nightmare::Pay& pay = eco.nightmare.pay;
        if (run_.arena_index < run_.arena_count) {
            if (eco.keys.enabled) run_.keys += pay.keys;  // past the most one carries too: it is a prize
            if (pay.run_perks > 0) run_.nightmare_owed = (1 << std::clamp(SeatCount(), 1, 4)) - 1;
        } else if (pay.last_credits_mult > 1.0 && !online_run_) {
            // Online (2026-12-28, "Online: the next batch") each PC's banking pays it instead: the arena's record is checked
            // against the plain economy (RecordOnlineEarnings), and a won run whose record ends with a Nightmare beaten banks the
            // run's Credits times last_credits_mult (BankOnlineEarnings), from that PC's own record of the run.
            result.nightmare_credits = RoundAmount(static_cast<double>(run_.credits_pending) * (pay.last_credits_mult - 1.0));
            run_.credits_pending += result.nightmare_credits;
            a.credits_accrued += result.nightmare_credits;
            result.credits_accrued = a.credits_accrued;
        }
        Event n = MakeEvent(EventType::PerkTriggered);
        n.Add("source", "nightmare").Add("trigger", "beaten").Add("boss", result.nightmare).Add("keys", run_.keys)
            .Add("perk_picks", run_.nightmare_owed).Add("credits", result.nightmare_credits);
        Emit(std::move(n));
    }
    // A stop's loan: one arena fewer until the shop takes it.
    if (run_.loan.Any() && run_.loan.arenas > 0) {
        --run_.loan.arenas;
        Event le = MakeEvent(EventType::PerkTriggered);
        le.Add("source", "stop").Add("trigger", "loan_countdown").Add("lender", run_.loan.lender).Add("due", run_.loan.due)
            .Add("arenas_left", run_.loan.arenas);
        Emit(std::move(le));
    }
    // A stop's fight keeps the stop's name on its result.
    const StopDef* fightStop = a.stop.fight_stop.empty() ? nullptr : Stops().Find(a.stop.fight_stop);
    if (fightStop != nullptr) result.stop_title = fightStop->title;
    run_.results.push_back(result);
    if (!cut) RecordAscensionWin();  // Ascension: a climbing run's winning arena opens the next level (not one cut short)
    if (!cut) ReleaseKeptCurse();

    // A stop's contract (The Bounty Board) and a stop's fight: what they pay now, and the pick in place of the usual one.
    const StopOutcome* arenaPick = nullptr;
    StopOutcome contractPay;
    if (!a.stop.contract.empty()) {
        // A no-hit contract is not met by an arena cut short (END THIS ARENA): a minute of hiding then a cut was a clean arena.
        // A melee one counts its kills, which a cut arena pays as well.
        const bool done = a.stop.contract == "melee" ? a.melee_kills >= a.stop.contract_target
                                                     : !cut && a.hits == 0 && a.Untouched();
        // Its result on the stage's end (the adapter's line), and in the save with the others.
        ArenaResult& paid = run_.results.back();
        paid.contract = a.stop.contract;
        paid.contract_target = a.stop.contract_target;
        paid.contract_done = done;
        paid.contract_naira = done ? a.stop.contract_naira : 0;
        paid.contract_reward = done ? a.stop.contract_reward : std::string();
        paid.contract_deposit = a.stop.contract_deposit;
        paid.seat_deposits = a.stop.seat_deposits;
        result = paid;  // the caller's copy says so too
        Event c = MakeEvent(EventType::PerkTriggered);
        c.Add("source", "stop").Add("trigger", done ? "contract_done" : "contract_failed").Add("contract", a.stop.contract)
            .Add("target", a.stop.contract_target).Add("melee_kills", a.melee_kills).Add("hits", a.hits).Add("cut", cut)
            .Add("naira", paid.contract_naira).Add("deposit", a.stop.contract_deposit);
        Emit(std::move(c));
        if (done) {
            contractPay.naira = a.stop.contract_naira;
            contractPay.reward = a.stop.contract_reward;
            contractPay.text = "Contract done.";
            ApplyStopOutcome(contractPay, "stop_contract");
            if (contractPay.OffersPick()) arenaPick = &contractPay;
        }
    }
    // The Quartermaster's Bet: every round still in the team's guns and bags pays (the adapter counted them just before this).
    // An arena cut short pays nothing: ending it at once would keep every round.
    if (a.stop.round_pay > 0) {
        ArenaResult& paid = run_.results.back();
        paid.round_pay = a.stop.round_pay;
        paid.rounds_kept = a.rounds_kept;
        paid.no_herb_drops = a.stop.no_herb_drops;
        paid.rounds_naira = cut ? 0 : static_cast<std::int64_t>(std::max(0, a.rounds_kept)) * a.stop.round_pay;
        result = paid;
        Event b = MakeEvent(EventType::PerkTriggered);
        b.Add("source", "stop").Add("trigger", "rounds_paid").Add("rounds", a.rounds_kept).Add("round_pay", a.stop.round_pay)
            .Add("naira", paid.rounds_naira).Add("cut", cut);
        Emit(std::move(b));
        if (paid.rounds_naira > 0) {
            StopOutcome pay;
            pay.naira = paid.rounds_naira;
            ApplyStopOutcome(pay, "stop_bet");
        }
    }
    // A stop's weapons rule (Wesker's Test): cleared under it, its prize (Naira, a run-only perk); not an arena ended early.
    if (!a.stop.weapons.empty()) {
        const bool done = !cut;
        ArenaResult& paid = run_.results.back();
        paid.rule = a.stop.weapons;
        paid.rule_stop = a.stop.rule_stop;
        paid.rule_done = done;
        paid.rule_naira = done ? a.stop.clear_naira : 0;
        paid.rule_perk = done ? a.stop.clear_perk : std::string();
        result = paid;
        Event c = MakeEvent(EventType::PerkTriggered);
        c.Add("source", "stop").Add("trigger", done ? "rule_done" : "rule_cut").Add("stop", a.stop.rule_stop).Add("weapons", a.stop.weapons)
            .Add("naira", paid.rule_naira).Add("perk", paid.rule_perk).Add("cut", cut);
        Emit(std::move(c));
        if (done && a.stop.RulePays()) {
            StopOutcome rulePay;
            rulePay.naira = a.stop.clear_naira;
            rulePay.perk = a.stop.clear_perk;
            ApplyStopOutcome(rulePay, "stop_rule");
        }
    }
    // The Signal Flare on this arena: a hold's clock and its crate (the chopper's: an arena ended early from the RUN card
    // never held its ring long enough), a crate in it and whether it was broken open.
    const bool holdCut = a.stop.hold_seconds > 0.0 && cut;
    if (a.stop.hold_seconds > 0.0 || a.stop.crate) {
        ArenaResult& paid = run_.results.back();
        paid.hold_seconds = a.stop.hold_seconds;
        paid.held = a.ring ? std::min(a.held, a.stop.hold_seconds) : (cut ? 0.0 : a.stop.hold_seconds);
        paid.crate = a.stop.crate && a.crate_spot.has_value();
        paid.crate_taken = paid.crate && a.crate_taken;
        result = paid;
        Event f = MakeEvent(EventType::PerkTriggered);
        f.Add("source", "stop").Add("trigger", a.stop.hold_seconds > 0.0 ? (holdCut ? "hold_cut" : "hold_done") : "crate_arena")
            .Add("held", paid.held).Add("hold_seconds", paid.hold_seconds).Add("crate", paid.crate).Add("crate_taken", paid.crate_taken)
            .Add("cut", cut);
        Emit(std::move(f));
    }
    // A stop's fight is won by its clear; one ended from the RUN card (END THIS ARENA, open a minute after the arena's start
    // when its only kills are a champion's men) pays nothing, as a contract or a weapons rule.
    if (fightStop != nullptr && a.stop.fight_choice >= 0 && static_cast<std::size_t>(a.stop.fight_choice) < fightStop->choices.size()) {
        if (cut) {
            Event f = MakeEvent(EventType::PerkTriggered);
            f.Add("source", "stop").Add("trigger", "fight_cut").Add("stop", fightStop->id).Add("choice", a.stop.fight_choice);
            Emit(std::move(f));
        } else {
            const StopOutcome& prize = fightStop->choices[static_cast<std::size_t>(a.stop.fight_choice)].fight_win;
            ApplyStopOutcome(prize, "stop_fight");
            if (prize.OffersPick()) arenaPick = &prize;
        }
    }
    // A crate still owed after the run's last arena: nothing is offered after it (none should be: the stop needs an arena
    // after the crate's).
    if (run_.arena_index >= run_.arena_count && run_.crate_owed != 0) {
        Event f = MakeEvent(EventType::PerkTriggered);
        f.Add("source", "stop").Add("trigger", "crate_never_offered").Add("seats", run_.crate_owed);
        Emit(std::move(f));
        run_.crate_owed = 0;
    }

    // Each seat's own offer (its perks, weapons and build decide what it may get).
    const auto sure_rating = ParseRating(eco.refine.reward_rating);
    const double rated_chance = RefineChance(eco.refine, eco.refine.reward_rated_chance, PacingArenas());
    bool extended = false;  // a stop's four choices went to every seat's offer (cleared after the last seat's)
    ForEachSeat([&](int) {
        run_.reward_rarity_shift = route.rarity_bonus + eco.rewards.rating_rarity_bonus[RatingIndex(rating)];
        // The rank on the offer (EconomyConfig::Rewards::Rank): marks C 1 .. S 4, S+ 5.
        run_.reward_rank_marks = grade.plus ? 5 : 4 - static_cast<int>(RatingIndex(rating));
        // A refine among the rewards now and then; likelier after a top-rated arena. Decided here,
        // once an arena: a reroll of the offer keeps it.
        run_.reward_refine_sure = sure_rating && RatingIndex(rating) <= RatingIndex(*sure_rating) &&
                                  (rated_chance >= 1.0 || streams_->reward.NextDouble() < rated_chance);
        // The last arena offers nothing: there is nothing left to use a reward on.
        PruneLostWeapons();
        run_.reward_offer.clear();
        run_.style_boxes.clear();
        run_.style_wheel.clear();
        run_.style_spins.clear();
        run_.reward_rarity_shift += std::max(0.0, a.stop.reward_mult - 1.0);  // a stop's doubled reward: a rarity better
        // A Bonus Time card done by this seat (rm/missions.h): its next reward a rarity better.
        if (a.bonus_tier[static_cast<std::size_t>(std::clamp(ActiveSeat(), 0, 3))]) run_.reward_rarity_shift += bonusTime.reward_tier_up;
        if (run_.style) {
            if (run_.arena_index < run_.arena_count) DrawStyleBoxes(result.style_marks);  // the boxes in place of the offer
        } else if (run_.arena_index < run_.arena_count && arenaPick != nullptr) {
            BuildStopPick(*arenaPick);  // a stop's fight or contract: its own pick
        } else if (run_.arena_index < run_.arena_count) {
            OfferContext offer = MakeOfferContext(run_.reward_rarity_shift);
            offer.rank_marks = run_.reward_rank_marks;
            run_.reward_offer = GenerateRewardOffer(streams_->reward, offer, [this] { return NextInstanceId(); });
            AddRefineReward(run_.reward_refine_sure);
            // A stop's "your next reward offers four choices": online each seat's offer (both players, not the first alone);
            // solo and split screen as before (the first offer made).
            ExtendRewardOffer(online_run_ ? run_.next_reward_choices : std::exchange(run_.next_reward_choices, 0));
            extended = true;
        }
        run_.reward_chosen = false;
    });
    if (extended) run_.next_reward_choices = 0;
    run_.phase = Phase::ArenaResults;
    UpdateCheckpoint();
    (void)SaveProfile("arena_completed");

    Event e = MakeEvent(EventType::ArenaCompleted);
    e.Add("route", a.route_id).Add("time_seconds", elapsed).Add("kills", a.player_kills).Add("melee_kills", a.melee_kills)
        .Add("hits", a.hits)
        .Add("non_player_kills", a.non_player_kills).Add("damage_taken", a.damage_taken)
        .Add("no_damage", result.no_damage).Add("rating", RatingName(rating)).Add("supplies", a.supplies_awarded)
        .Add("credits", accrued).Add("reward_choices", run_.reward_offer.size());
    if (a.written_off > 0) e.Add("written_off", a.written_off);
    if (run_.style) {
        std::string tiers;
        for (const StyleBox& b : run_.style_boxes) tiers += (tiers.empty() ? "" : ",") + std::string(RarityName(b.rarity));
        e.Add("style_points", result.score).Add("style_par", result.score_par).Add("style_rank", score::MarkLetter(result.style_marks))
            .Add("style_peak", style::kLetters[static_cast<std::size_t>(std::clamp(a.style_peak, 0, 4))]).Add("best_chain", a.best_chain)
            .Add("big_kills", a.big_kills)
            .Add("boxes", tiers);
    } else if (eco.rating.score.enabled) {
        e.Add("score", result.score).Add("score_par", result.score_par).Add("plus", result.plus)
            .Add("bonus_untouched", result.bonus_untouched).Add("bonus_quick", result.bonus_quick)
            .Add("bonus_finisher", result.bonus_finisher).Add("best_chain", a.best_chain);
    }
    Emit(std::move(e));
    return result;
}

void RunController::DrawStyleBoxes(int marks) {
    const EconomyConfig::Style& st = content_->economy().style;
    // Its own stream by the stage: the same seed draws the same boxes, and no other draw moves.
    Rng rng = Rng::Derive(run_.seed, "style_" + std::to_string(run_.arena_index));
    style::Draw draw = style::DrawBoxes(st, marks, rng);
    run_.style_wheel = std::move(draw.wheel);
    run_.style_spins = std::move(draw.stops);
    run_.style_boxes.clear();
    OfferContext ctx = MakeOfferContext(0.0);
    ctx.named_chance = named_guns_ && !content_->named_weapons().empty() ? st.named_chance : 0.0;
    StringSet taken;  // no two of a thing across the stage's boxes
    for (const int tier : draw.tiers) {
        StyleBox box;
        box.tier = std::clamp(tier, 0, style::kTiers - 1);
        box.rarity = st.tiers[static_cast<std::size_t>(box.tier)];
        box.loot = GenerateBoxLoot(rng, ctx, box.rarity, st.loot, taken, [this] { return NextInstanceId(); });
        run_.style_boxes.push_back(std::move(box));
    }
}

Status RunController::GrantRewardChoice(const RewardChoice& choice, std::string_view source, const std::string& tx,
                                        std::int64_t& converted) {
    converted = 0;
    switch (choice.kind) {
        case RewardKind::Perk:
            // A Nightmare boss's pick of run-only perks (rm/nightmare.h) takes them as a stop's does.
            return GrantPerk(choice.perk_id, source, CursePolicy::Exclude, source.rfind("stop", 0) == 0 || source == "nightmare",
                             source == "nightmare");
        case RewardKind::Weapon: {
            const Status placed = PlaceWeaponItem(choice.weapon, source);
            if (!placed.ok()) {
                // No room for the gun: what selling it pays (half its shop price; The Merchant's share) instead.
                converted = SalePart(static_cast<double>(WeaponPrice(content_->economy(), content_->FindWeapon(choice.weapon.base_id),
                                                                     choice.rarity)), SaleShare());
                if (!CreditSupplies(tx, converted, source, false)) return Status::Error(ErrorCode::GrantFailed, placed.message);
            } else {
                GrantWeapon(choice.weapon, source);
            }
            return Status::Success();
        }
        case RewardKind::Supplies:
            if (!CreditSupplies(tx, choice.supplies, source, false)) {
                return Status::Error(ErrorCode::GrantFailed, "supplies reward could not be credited");
            }
            return Status::Success();
        case RewardKind::Refine:
            return ApplyRefine(choice.target_instance_id, choice.weapon, source);
        case RewardKind::Item: {
            const Status s = GrantItem(choice.item_id, choice.item_count, source);
            if (!s.ok()) {
                // A full inventory must never block the run: the item's shop value is paid in supplies instead (the adapter
                // shows why).
                const EquipmentDef* def = content_->loadouts().FindEquipment(choice.item_id);
                if (s.code != ErrorCode::GrantFailed || def == nullptr) return s;
                converted = def->price * std::max(1, choice.item_count);
                if (!CreditSupplies(tx, converted, source, false)) return Status::Error(ErrorCode::GrantFailed, s.message);
            }
            return Status::Success();
        }
    }
    return Status::Success();
}

Status RunController::TakeStyleBoxes() {
    constexpr std::string_view op = "take_style_boxes";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!run_.style) return Fail(op, ErrorCode::NotEligible, "not a style run");
    if (run_.reward_chosen) return Fail(op, ErrorCode::AlreadyChosen, "the boxes of stage " + std::to_string(run_.arena_index) + " are taken");
    if (run_.phase != Phase::RewardSelection) return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    int n = 0, given = 0;
    std::int64_t converted_total = 0;
    std::string kinds;
    for (const StyleBox& box : run_.style_boxes) {
        for (const RewardChoice& loot : box.loot) {
            std::int64_t converted = 0;
            const Status s = GrantRewardChoice(loot, "style_box", ArenaTx(run_.arena_index, "box" + std::to_string(n++)), converted);
            if (!s.ok()) {
                // One that cannot be given never holds the run up: the rest are the player's.
                Event w = MakeEvent(EventType::PerkTriggered, EventLevel::Error);
                w.Add("source", "style").Add("trigger", "box_loot_refused").Add("kind", RewardKindName(loot.kind)).Add("reason", s.message);
                Emit(std::move(w));
                continue;
            }
            ++given;
            converted_total += converted;
            kinds += (kinds.empty() ? "" : ",") + std::string(RewardKindName(loot.kind));
        }
    }
    run_.reward_chosen = true;
    Event e = MakeEvent(EventType::RewardSelected);
    e.Add("source", "style_boxes").Add("boxes", run_.style_boxes.size()).Add("given", given).Add("kinds", kinds);
    if (converted_total > 0) e.Add("inventory_full_supplies", converted_total);
    Emit(std::move(e));
    if (run_.arena_index >= run_.arena_count) {
        CompleteRun();
    } else {
        EnterShop();
    }
    return Status::Success();
}

Status RunController::ContinueToRewards() {
    if (!run_.active) return Fail("continue_to_rewards", ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::ArenaResults) {
        return Fail("continue_to_rewards", ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    if (run_.arena_index >= run_.arena_count) {
        CompleteRun();
        return Status::Success();
    }
    run_.phase = Phase::RewardSelection;
    return Status::Success();
}

void RunController::CompleteRun() {
    if (run_.loan.Any()) {
        // The run ended before its shop came (a stop's layers_after keeps this rare): nothing more is taken.
        Event le = MakeEvent(EventType::PerkTriggered);
        le.Add("source", "stop").Add("trigger", "loan_never_due").Add("lender", run_.loan.lender).Add("due", run_.loan.due)
            .Add("arenas_left", run_.loan.arenas);
        Emit(std::move(le));
    }
    run_.phase = Phase::RunComplete;
    run_.end_reason = "complete";
    UpdateCheckpoint();
    (void)SaveProfile("run_complete");
}

Status RunController::RerollReward() {
    constexpr std::string_view op = "reroll_reward";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::RewardSelection || run_.reward_chosen) {
        return Fail(op, ErrorCode::WrongPhase, "reroll is only possible before choosing a reward");
    }
    if ((run_.crate_picking & SeatBit(run_)) != 0) return Fail(op, ErrorCode::WrongPhase, "the crate's pick is not rerolled");
    if ((run_.nightmare_picking & SeatBit(run_)) != 0) return Fail(op, ErrorCode::WrongPhase, "a Nightmare's pick is not rerolled");
    if (run_.reroll_tokens <= 0) return Fail(op, ErrorCode::NoRerollTokens, "no reroll tokens");
    if (run_.stop_pick) return Fail(op, ErrorCode::WrongPhase, "a stop's pick is not rerolled");
    --run_.reroll_tokens;
    PruneLostWeapons();
    OfferContext offer = MakeOfferContext(run_.reward_rarity_shift);
    offer.rank_marks = run_.reward_rank_marks;
    run_.reward_offer = GenerateRewardOffer(streams_->reward, offer, [this] { return NextInstanceId(); });
    AddRefineReward(run_.reward_refine_sure);
    Event e = MakeEvent(EventType::RewardRerolled);
    e.Add("tokens_left", run_.reroll_tokens).Add("choices", run_.reward_offer.size());
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::ChooseReward(std::size_t index) {
    constexpr std::string_view op = "choose_reward";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.reward_chosen) {
        return Fail(op, ErrorCode::AlreadyChosen, "reward for arena " + std::to_string(run_.arena_index) + " already chosen");
    }
    if (run_.phase != Phase::RewardSelection) {
        return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    if (index >= run_.reward_offer.size()) return Fail(op, ErrorCode::InvalidIndex, "no reward at index " + std::to_string(index));
    const RewardChoice choice = run_.reward_offer[index];
    std::int64_t converted_supplies = 0;
    const bool cratePick = (run_.crate_picking & SeatBit(run_)) != 0;  // the Signal Flare's crate (a run-only perk in it)
    const bool nightmarePick = (run_.nightmare_picking & SeatBit(run_)) != 0;  // a Nightmare's run-only perks
    if (const Status s = GrantRewardChoice(choice, run_.stop_pick ? "stop_pick" : cratePick ? "stop_crate" : nightmarePick ? "nightmare" : "reward",
                                           ArenaTx(run_.arena_index, cratePick ? "crate" : nightmarePick ? "nightmare" : "reward"), converted_supplies);
        !s.ok()) {
        return Fail(op, ErrorCode::GrantFailed, s.message);
    }
    run_.reward_chosen = true;
    if (cratePick) run_.crate_picking &= ~SeatBit(run_);
    if (nightmarePick) run_.nightmare_picking &= ~SeatBit(run_);
    Event e = MakeEvent(EventType::RewardSelected);
    e.Add("index", index).Add("kind", RewardKindName(choice.kind)).Add("rarity", RarityName(choice.rarity));
    if (choice.kind == RewardKind::Perk) e.Add("perk", choice.perk_id);
    if (choice.kind == RewardKind::Item) e.Add("item", choice.item_id).Add("count", choice.item_count);
    if (converted_supplies > 0) e.Add("inventory_full_supplies", converted_supplies);
    if (choice.kind == RewardKind::Weapon) e.Add("weapon", choice.weapon.base_id).Add("weapon_instance", choice.weapon.instance_id);
    if (choice.kind == RewardKind::Supplies) e.Add("supplies", choice.supplies);
    if (choice.kind == RewardKind::Refine) e.Add("weapon_instance", choice.target_instance_id);
    if (cratePick) e.Add("source", "stop_crate");
    if (nightmarePick) e.Add("source", "nightmare");
    Emit(std::move(e));

    if (run_.arena_index >= run_.arena_count) {
        if (EverySeatChoseReward()) CompleteRun();
    } else if (run_.stop_pick) {
        // A stop's pick: no shop after it, the next route (once every seat has chosen).
        if (EverySeatChoseReward()) {
            run_.stop_pick = false;
            run_.route_chosen = false;
            PrepareRouteChoices(true);
            run_.phase = Phase::RouteSelection;
        }
    } else {
        NextPickOrShop();
    }
    return Status::Success();
}

void RunController::EnterShop() {
    // A loan due: the shop takes it first (Irving's Loan), once every player has their reward (split screen: the second
    // player's Naira reward counts too), before anyone buys. Each player's own (LoanEach, online): theirs at their own shop,
    // before they buy (online a player shops while the partner still picks).
    if (LoanEach() || EverySeatChoseReward()) CollectLoan();
    const RouteDef* route = Route();
    PruneLostWeapons();
    run_.shop_offers = GenerateShopOffers(streams_->shop, MakeOfferContext(route != nullptr ? route->rarity_bonus : 0.0),
                                          run_.weapons, run_.reroll_tokens, [this] { return NextInstanceId(); });
    AddRefineOffer();
    AddSkillOffer();
    DiscountShop();
    run_.free_shop_rerolls = run_.character.build.free_shop_rerolls;
    run_.shop_restocks = 0;
    run_.shop_generation = 0;
    if (EverySeatChoseReward()) run_.phase = Phase::Shop;
    Event e = MakeEvent(EventType::ShopEntered);
    e.Add("offers", run_.shop_offers.size()).Add("supplies", run_.supplies.balance());
    Emit(std::move(e));
}

double* RunStats::Field(std::string_view stat) {
    if (stat == "damage") return &damage;
    if (stat == "defense") return &defense;
    if (stat == "max_health") return &max_health;
    if (stat == "crit") return &crit;
    if (stat == "move_speed") return &move_speed;
    if (stat == "heal") return &heal;
    if (stat == "supplies") return &supplies;
    return nullptr;
}

double RunStats::Get(std::string_view stat) const {
    RunStats copy = *this;
    const double* field = copy.Field(stat);
    return field != nullptr ? *field : 0.0;
}

void RunController::ApplyBuildKill(const KillEvent& kill, KillOutcome& out) {
    const SkinBuild& build = run_.character.build;
    // A melee kill adds a random stat for the rest of the run (Excella): one below its cap (in a
    // stable order, so a seed rolls the same), up to the cap. "Below" leaves out a hair under it:
    // steps that add up just short of the cap (0.05 ten times) left a stat open for a gain of nothing.
    constexpr double kCapTolerance = 1e-9;
    if (kill.was_melee.value_or(false) && !build.melee_kill_stats.empty()) {
        // The run length's pace, when the build names one: a stat fills its cap in that many gains
        // (Excella, the user 2026-11-11: full by mid arena 3 of a short run, arena 7 of a long one).
        const auto pace = build.melee_kill_gains_by_length.find(PacingLengthId());
        const auto step = [&](const std::string& stat, double amount) {
            if (pace == build.melee_kill_gains_by_length.end()) return amount;
            const auto gains = pace->second.find(stat);
            const auto cap = build.melee_kill_caps.find(stat);
            return gains != pace->second.end() && cap != build.melee_kill_caps.end() && gains->second > 0 ? cap->second / gains->second : amount;
        };
        std::vector<std::pair<std::string, double>> open;
        for (const auto& [stat, amount] : build.melee_kill_stats) {
            const auto cap = build.melee_kill_caps.find(stat);
            if (cap == build.melee_kill_caps.end() || run_.stats.Get(stat) < cap->second - kCapTolerance) open.emplace_back(stat, step(stat, amount));
        }
        std::sort(open.begin(), open.end());
        if (!open.empty()) {
            const auto& [stat, amount] = open[streams_->loot.Index(open.size())];
            double* field = run_.stats.Field(stat);
            const auto cap = build.melee_kill_caps.find(stat);
            const double before = field != nullptr ? *field : 0.0;
            if (field != nullptr) *field = cap != build.melee_kill_caps.end() ? std::min(cap->second, before + amount) : before + amount;
            ++run_.stats.gains;
            out.stat_gained = stat;
            out.stat_amount = field != nullptr ? *field - before : 0.0;
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "build").Add("trigger", "melee_kill_stat").Add("stat", stat).Add("amount", out.stat_amount)
                .Add("total", field != nullptr ? *field : 0.0).Add("gains", run_.stats.gains);
            Emit(std::move(e));
        }
    }
    // An item every so many kills (Safari Chris: a bomb every 8; the user, 2026-11-23: "some way to generate mines"),
    // counted with the perks' every_kills (saved with the run).
    if (build.kill_item >= 0 && build.kill_item_every > 0 && caps_.Has(cap::kInventory)) {
        int& kills = run_.perk_kill_counts["build:kill_item"];
        if (++kills % build.kill_item_every == 0 && !StopKeepsItemOut(build.kill_item)) {
            const int count = std::max(1, build.kill_item_amount);
            run_.item_grants.push_back(ItemGrant{build.kill_item, count, "build"});
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "build").Add("trigger", "kill_item").Add("game_item", build.kill_item).Add("count", count);
            Emit(std::move(e));
        }
    }
    // Keys from the listed enemy classes, and always from a mini-boss (economy elites.key).
    const EconomyConfig::Keys& keys = content_->economy().keys;
    if (keys.enabled && kill.elite && content_->economy().elites.key && run_.keys < keys.max) {
        ++run_.keys;
        out.key_dropped = true;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "keys").Add("trigger", "elite_key").Add("keys", run_.keys).Add("class", kill.enemy_class.value_or(""));
        Emit(std::move(e));
    } else if (keys.enabled && kill.enemy_class && run_.keys < keys.max && keys.drop_chance > 0.0) {
        const bool listed = std::any_of(keys.classes.begin(), keys.classes.end(), [&kill](const std::string& prefix) {
            return kill.enemy_class->rfind(prefix, 0) == 0;
        });
        // Ascension's Rusty locks: keys drop less often.
        if (listed && streams_->loot.NextDouble() < keys.drop_chance * Ascension().key_drop_mult) {
            ++run_.keys;
            out.key_dropped = true;
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "keys").Add("trigger", "key_drop").Add("keys", run_.keys).Add("class", *kill.enemy_class);
            Emit(std::move(e));
        }
    }
}

HealOutcome RunController::OnPlayerHealed(const HealContext& heal) {
    HealOutcome out;
    out.amount = heal.amount;
    if (!run_.active || heal.amount <= 0.0) return out;
    ++run_.ach.heals;  // achievements: Iron Will, Field Medic
    const SkinBuild& build = run_.character.build;
    out.amount = heal.amount * build.heal_mult * (1.0 + run_.stats.heal);
    if (build.heal_buff_fraction > 0.0 && heal.hp_max > 0.0 && heal.amount >= build.heal_buff_fraction * heal.hp_max) {
        out.high_tier = true;
        out.invulnerable_seconds = build.heal_invulnerable_seconds;
        out.damage_bonus = build.heal_damage_bonus;
        out.damage_seconds = build.heal_damage_seconds;
        if (out.invulnerable_seconds > 0.0) run_.invulnerable_until = std::max(run_.invulnerable_until, heal.now + out.invulnerable_seconds);
        if (out.damage_seconds > 0.0 && out.damage_bonus > 0.0) {
            run_.damage_buff = out.damage_bonus;
            run_.damage_buff_until = heal.now + out.damage_seconds;
        }
    }
    if (out.amount != heal.amount || out.high_tier) {
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "build").Add("trigger", "heal").Add("game_heal", heal.amount).Add("heal", out.amount)
            .Add("high_tier", out.high_tier).Add("hp_max", heal.hp_max);
        Emit(std::move(e));
    }
    return out;
}

SpecialState RunController::Special(double now, int slot) const {
    SpecialState s;
    if (slot < 0 || slot >= kFormSlots || !run_.active) return s;
    const SkinSpecial& sp = ActiveSpecial(now, slot);
    if (!sp.Any()) return s;
    const RunState::SpecialUse& use = UseOf(now, slot);
    s.kind = sp.kind;
    s.name = sp.name;
    s.icon = sp.icon;
    s.cooldown_total = use.cooldown > 0.0 ? use.cooldown : sp.cooldown_seconds;
    // While its move plays its recharge has not begun (the user, 2026-11-30: "weird cooldowns for skills taking into
    // account the animations"): the whole of it is still ahead.
    s.active = now < use.active_until;
    s.cooldown_left = s.active ? use.cooldown : std::max(0.0, use.ready_at - now);
    if (const int every = slot < kSpecialSlots && &sp == &run_.character.build.Special(slot) ? MoveEveryArenas(slot) : sp.every_arenas;
        every > 0 && use.used_arena > 0) {
        s.arenas_left = std::max(0, use.used_arena + every - run_.arena_index);
    }
    s.ready = run_.phase == Phase::ArenaActive && !s.active && s.cooldown_left <= 0.0 && s.arenas_left == 0;
    if (const CharmDef* c = TransformCharm(); c != nullptr && &sp == &c->transform.special) {
        s.stacks = run_.charm_stacks;
        s.stacks_needed = c->TransformStacks();
        s.ready = TransformReady(now);
    }
    // The character's skill and its charge (the Character Skills workshop, 2026-12-10): a counted kind is ready with a charge.
    const SkinBuild& b = run_.character.build;
    const bool own = slot < kSpecialSlots && &sp == &b.Special(slot);
    s.skill = own && slot == b.skill_slot;
    // Each move's own level (the Skills Upgrade workshop, 2026-12-27): its charge and clock at it (MoveCharge, MoveCooldown).
    const SkillCharge own_charge = own ? MoveCharge(slot) : SkillCharge{};
    s.level = own ? MoveLevel(slot) : 0;
    if (own && use.cooldown <= 0.0) s.cooldown_total = MoveCooldown(slot);
    s.charge = own ? own_charge.kind : std::string();
    SkillCharge meter_charge;
    const SkillCharge* meter = nullptr;  // the charge whose charges it holds: its own, or a shared one's button's
    double next_charge_at = -1.0;        // a "charges" one's next charge back
    if (own && own_charge.Counted()) {
        // A shared one (Twin Fury's stream) shows and spends its button's charges (the spin's meter).
        const int from = own_charge.kind == "shared" ? own_charge.from : slot;
        const bool shared = from != slot && from >= 0 && from < kSpecialSlots;
        const RunState::SpecialUse& mu = shared ? run_.specials[static_cast<std::size_t>(from)] : use;
        meter_charge = shared ? MoveCharge(from) : own_charge;
        const SkillCharge& c = meter_charge;
        meter = &c;
        const double need = SkillNeed(c, MoveFaster(shared ? from : slot));
        double fill = mu.fill;
        int charges = mu.charges;
        if (c.kind == "streak") {
            s.chain_left = mu.last_kill_at >= 0.0 ? std::max(0.0, c.window_seconds - (now - mu.last_kill_at)) : 0.0;
            if (s.chain_left <= 0.0) fill = 0.0;  // the run broke: it starts again from the next kill
        }
        s.charges_max = c.kind == "shared" ? 1 : c.Most();
        s.cost = std::clamp(own_charge.cost, 1, s.charges_max);
        if (c.kind == "charges") {
            charges = TimedCharges(mu, c, now, &next_charge_at);
            s.charge_left = next_charge_at >= 0.0 ? std::max(0.0, next_charge_at - now) : 0.0;
            s.fill = charges >= s.charges_max ? 1.0
                     : next_charge_at >= 0.0 ? std::clamp(1.0 - (next_charge_at - now) / std::max(0.1, c.seconds), 0.0, 1.0)
                                             : 0.0;
        } else {
            s.fill_count = static_cast<int>(std::floor(fill + 1e-9));
            s.fill_need = c.kind == "hurt" ? 0 : static_cast<int>(std::lround(need));
            s.fill = charges >= s.charges_max ? 1.0 : need > 0.0 ? std::clamp(fill / need, 0.0, 1.0) : 0.0;
        }
        s.charges = c.kind == "shared" ? 0 : charges;
        s.ready = s.ready && s.charges >= s.cost;
    } else {
        s.fill = s.active ? 0.0 : s.cooldown_total > 0.0 ? std::clamp(1.0 - s.cooldown_left / s.cooldown_total, 0.0, 1.0) : 1.0;
    }
    // A free second use's window (Excella's encore, Krauser's second drive at Lv 3): ready now, nothing to spend.
    if (own && use.encore_until >= 0.0 && !s.active && now >= use.active_until && now <= use.encore_until &&
        run_.phase == Phase::ArenaActive) {
        s.encore = true;
        s.ready = true;
        s.cooldown_left = 0.0;
        s.fill = 1.0;
    }
    // The line under its ring (R8).
    char line[48] = "";
    if (s.encore) {
        std::snprintf(line, sizeof(line), "Again!");
    } else if (s.stacks_needed > 0) {
        std::snprintf(line, sizeof(line), "%d / %d", s.stacks, s.stacks_needed);
    } else if (s.charges_max > 0 && meter != nullptr) {
        const SkillCharge& c = *meter;
        if (c.kind == "stock") std::snprintf(line, sizeof(line), "%d of %d", s.charges, s.charges_max);
        else if (c.kind == "charges" && s.charges < 1 && next_charge_at >= 0.0)
            std::snprintf(line, sizeof(line), "%d s", static_cast<int>(std::ceil(std::max(0.0, next_charge_at - now))));
        else if (c.kind == "charges") std::snprintf(line, sizeof(line), "%d of %d", s.charges, s.charges_max);
        else if (s.charges >= 1) std::snprintf(line, sizeof(line), "Ready");
        else if (c.kind == "kills") std::snprintf(line, sizeof(line), "%d / %d kills", s.fill_count, s.fill_need);
        else if (c.kind == "style") std::snprintf(line, sizeof(line), "%d / %d %s", s.fill_count, s.fill_need, c.style == "melee" ? "melee" : "headshots");
        else if (c.kind == "streak") std::snprintf(line, sizeof(line), "%d / %d in a row", s.fill_count, s.fill_need);
        else if (c.kind == "hurt") std::snprintf(line, sizeof(line), "%d%%", static_cast<int>(std::floor(s.fill * 100.0)));
    } else if (s.arenas_left > 0) {
        std::snprintf(line, sizeof(line), "%d arena%s", s.arenas_left, s.arenas_left == 1 ? "" : "s");
    } else if (!s.active && s.cooldown_left > 0.0) {
        std::snprintf(line, sizeof(line), "%d s", static_cast<int>(std::ceil(s.cooldown_left)));
    } else if (s.ready) {
        std::snprintf(line, sizeof(line), "Ready");
    }
    s.line = line;
    return s;
}

int RunController::SkillLevel() const {
    const int slot = SkillSlot();
    return slot >= 0 && slot < kSpecialSlots ? run_.specials[static_cast<std::size_t>(slot)].level : 0;
}

double RunController::SkillPower(int slot) const {
    const MoveUpgrade* u = MoveUpgradeOf(slot);
    const double level = u != nullptr && u->harder && MoveLevel(slot) >= 2 ? 1.0 + content_->skills().harder : 1.0;
    return level * BasketMultiplier();
}

const MoveUpgrade* RunController::MoveUpgradeOf(int slot) const {
    if (!run_.active || slot < 0 || slot >= kSpecialSlots || !content_->skills().enabled) return nullptr;
    const SkinSpecial& sp = run_.character.build.Special(slot);
    if (!sp.Any()) return nullptr;
    return content_->skills().MoveOf(run_.character_id, sp.kind);
}

int RunController::MoveLevel(int slot) const {
    if (MoveUpgradeOf(slot) == nullptr) return 0;
    return std::clamp(run_.specials[static_cast<std::size_t>(slot)].level, 0, 2);
}

std::string RunController::MoveTrick(int slot) const {
    const MoveUpgrade* u = MoveUpgradeOf(slot);
    if (u == nullptr) return {};
    return u->trick.empty() ? run_.character.build.Special(slot).kind : u->trick;
}

int RunController::LevelledMoves() const {
    int count = 0;
    for (int slot = 0; slot < kSpecialSlots; ++slot) count += MoveUpgradeOf(slot) != nullptr ? 1 : 0;
    return count;
}

bool RunController::MoveFaster(int slot) const {
    const MoveUpgrade* u = MoveUpgradeOf(slot);
    return u != nullptr && u->faster && MoveLevel(slot) >= 1;
}

SkillCharge RunController::MoveCharge(int slot) const {
    if (slot < 0 || slot >= kSpecialSlots || !run_.active) return SkillCharge{};
    const SkinSpecial& sp = run_.character.build.Special(slot);
    SkillCharge c = sp.charge;
    if (MoveUpgradeOf(slot) == nullptr) return c;
    const int level = MoveLevel(slot);
    const std::string& k = sp.kind;
    // Lv 2's tricks (the workshop's answers, 2026-12-27).
    if (level >= 1) {
        if (k == "haymaker" || k == "overcharge") {
            c.stock = std::max(1, c.stock) + 1;  // Chris's holds two; Piers's four
        } else if (k == "smg_stream") {
            c.cost = std::max(1, c.cost / 2);  // a quarter of the spin's meter, not half
        } else if (k == "charge") {
            // Claire: two charges, each back in its clock's seconds.
            c.kind = "charges";
            c.stock = 2;
            c.seconds = sp.cooldown_seconds;
        } else if (k == "arm_sweep" && (c.kind.empty() || c.kind == "time")) {
            c.kind = "long";  // Krauser: each kill brings it 2 s nearer
            c.seconds_per_kill = 2.0;
        } else if (k == "max_straight" && c.kind == "style") {
            c.kind = "kills";  // Josh: any kill fills it (5 melee or 10 of any kind; a melee kill counts two)
            c.kills = 2 * std::max(1, c.kills);
            c.style.clear();
        } else if (k == "lucky_break" && c.kind == "streak") {
            c.window_seconds = std::max(c.window_seconds, 4.0);  // the kills in a row may be 4 s apart
        }
    }
    // Lv 3's.
    if (level >= 2) {
        if (k == "smg_slide") {
            c.stock = std::max(1, c.stock) + 1;  // a third charge
        } else if (MoveTrick(slot) == "wesker_dash") {
            // Midnight Wesker: three in a row before its clock starts, then all three back at once.
            c.kind = "charges";
            c.stock = 3;
            c.seconds = sp.cooldown_seconds;
            c.all_back = true;
        }
    }
    // Lv 2's boost on a "charges" one: each back a quarter sooner (its clock is the charges', not the cooldown).
    if (c.kind == "charges" && MoveFaster(slot)) c.seconds *= 1.0 - content_->skills().faster;
    return c;
}

double RunController::MoveCooldown(int slot) const {
    if (slot < 0 || slot >= kSpecialSlots || !run_.active) return 0.0;
    const SkinSpecial& sp = run_.character.build.Special(slot);
    double cd = sp.cooldown_seconds;
    if (MoveUpgradeOf(slot) == nullptr) return cd;
    const int level = MoveLevel(slot);
    // A move whose clock became charges keeps only a moment between two uses (the slide's own is 1.5 s).
    if (sp.kind == "charge" && level >= 1) cd = std::min(cd, 1.0);
    if (MoveTrick(slot) == "wesker_dash" && level >= 2) cd = std::min(cd, 0.25);
    if (MoveFaster(slot) && !MoveCharge(slot).Counted()) cd *= 1.0 - content_->skills().faster;
    return cd;
}

double RunController::EncoreSeconds(int slot) const {
    if (MoveLevel(slot) < 2) return 0.0;
    const std::string& k = run_.character.build.Special(slot).kind;
    if (k == "disco_spin") return 4.0;
    if (k == "arm_sweep") return 2.0;
    return 0.0;
}

std::uint8_t RunController::PackedMoveLevels() const {
    unsigned packed = 0;
    for (int slot = 0; slot < kSpecialSlots; ++slot) packed |= static_cast<unsigned>(MoveLevel(slot)) << (2 * slot);
    return static_cast<std::uint8_t>(packed);
}

void RunController::MirrorMoveLevels(std::uint8_t packed) {
    if (!run_.active) return;
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        const int level = (packed >> (2 * slot)) & 3;
        if (level > 2 || MoveUpgradeOf(slot) == nullptr) continue;
        SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
        if (use.level == level) continue;
        const SkillCharge before = MoveCharge(slot);
        const bool full = before.kind != "charges" || (use.charges >= before.Most() && use.charge_at < 0.0);
        use.level = level;
        const SkillCharge after = MoveCharge(slot);
        if (after.kind == "charges" && full) {
            // Its charges as the arena's start gives them at this level (the levels reach a guest's shadow after it: the
            // heartbeat): Midnight Wesker's three dashes, the third slide.
            use.charges = after.Most();
            use.charge_at = -1.0;
        } else {
            use.charges = std::clamp(use.charges, 0, after.Most());
        }
    }
}

bool RunController::SkillIsOwnSpecial() const {
    const SkillsConfig& skills = content_->skills();
    if (!run_.active || !skills.enabled || SkillSlot() < 0) return false;
    for (const SkillEntry& e : skills.characters)
        if (e.character == run_.character_id) return e.enabled && e.own_special;
    return false;
}

void RunController::RefundSpecialClock(double seconds) {
    SpecialUse& use = run_.specials[0];
    if (MoveCharge(0).kind == "charges") {
        if (use.charge_at >= 0.0) use.charge_at -= seconds;  // the next charge back that much sooner
    } else {
        use.ready_at -= seconds;
    }
}

void RunController::MoveRefund(double now, int slot, double kills, double share) {
    if (!run_.active || slot < 0 || slot >= kSpecialSlots || !std::isfinite(kills) || !std::isfinite(share)) return;
    kills = std::max(0.0, kills);
    share = std::clamp(share, 0.0, 1.0);
    if (kills <= 0.0 && share <= 0.0) return;
    const SkinSpecial& sp = run_.character.build.Special(slot);
    const SkillCharge c = MoveCharge(slot);
    if (!sp.Any() || !(c.kind == "kills" || c.kind == "stock" || c.kind == "style")) return;
    SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
    if (use.charges >= c.Most()) return;
    const double need = SkillNeed(c, MoveFaster(slot));
    use.fill += std::min(kills + share * need, need * c.Most());
    int gained = 0;
    while (use.fill + 1e-9 >= need && use.charges < c.Most()) {
        use.fill -= need;
        ++use.charges;
        ++gained;
    }
    if (use.charges >= c.Most()) use.fill = 0.0;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "skill").Add("trigger", "refund").Add("kind", sp.kind).Add("slot", slot).Add("kills", kills).Add("share", share)
        .Add("charges", use.charges).Add("now", now);
    Emit(std::move(e));
}

void RunController::SurgeOnKill(const KillEvent& kill, KillOutcome& out, std::vector<HealRequest>* owner_heals) {
    if (kill.now >= run_.surge_until || run_.surge_heal <= 0.0) return;
    if (caps_.Has(cap::kHeal)) {
        auto& heals = owner_heals ? *owner_heals : run_.heal_requests;
        heals.push_back(HealRequest{run_.surge_heal, "g_surge", true});
        out.heal_fraction_queued += run_.surge_heal;
    }
    if (run_.surge_most_until > 0.0) {
        run_.surge_until = std::min(run_.surge_until + 1.0, run_.surge_most_until);
        run_.no_reaction_until = std::max(run_.no_reaction_until, run_.surge_until);
    }
}

void RunController::MoveTricksOnKill(const KillEvent& kill, KillOutcome& out) {
    if (kill.now >= run_.execute_until) return;
    // Ada's Assassin's Mark at Lv 3: each kill in it adds a second, up to its most (20 s from its use).
    if (run_.execute_most_until > 0.0) run_.execute_until = std::min(run_.execute_until + 1.0, run_.execute_most_until);
    // ... and from Lv 2 each kill in it reloads the gun in her hands (the kill refill's whole magazine; none while the
    // Quartermaster's Bet keeps ammo out).
    if (const int slot = MoveSlotOf("assassin_mark"); slot >= 0 && MoveLevel(slot) >= 1 && !StopKeepsItemOut(0x0201)) {
        out.refill_fraction = 1.0;
    }
}

double RunController::GunShare(const WeaponInstance& w) const {
    const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
    double bonus = LevelDamageBonus(content_->economy(), w.level);
    for (const Affix& af : w.affixes)
        if (af.kind == AffixKind::DamagePct) bonus += af.value / 100.0;
    return (base != nullptr ? base->base_damage_mult : 1.0) * std::max(0.0, 1.0 + bonus);
}

const WeaponInstance* RunController::BestGun() const {
    if (!run_.active) return nullptr;
    const WeaponInstance* best = nullptr;
    double share = 0.0;
    for (const WeaponInstance& w : run_.weapons) {
        const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
        if (base == nullptr || base->game_item < 0) continue;
        const WeaponCategory c = base->category;
        if (c == WeaponCategory::Launcher || c == WeaponCategory::Bow || c == WeaponCategory::Flamethrower || c == WeaponCategory::Melee) continue;
        const double s = GunShare(w);
        if (best == nullptr || s > share + 1e-9) {
            best = &w;
            share = s;
        }
    }
    return best;
}

int RunController::MoveSlotOf(std::string_view trick) const {
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        if (MoveUpgradeOf(slot) != nullptr && MoveTrick(slot) == trick) return slot;
    }
    return -1;
}

int RunController::MoveEveryArenas(int slot) const {
    if (!run_.active || slot < 0 || slot >= kFormSlots) return 0;
    const int every = run_.character.build.Special(slot).every_arenas;
    if (every > 1 && slot < kSpecialSlots && MoveTrick(slot) == "backup" && MoveLevel(slot) >= 2) return 1;
    return every;
}

void RunController::GuardUntil(double until, bool unstoppable) {
    if (!run_.active || run_.phase != Phase::ArenaActive || !std::isfinite(until)) return;
    run_.invulnerable_until = std::max(run_.invulnerable_until, until);
    if (unstoppable) run_.no_reaction_until = std::max(run_.no_reaction_until, until);
}

std::int64_t RunController::MovePays(double now, int slot, int floored) {
    if (!run_.active || run_.phase != Phase::ArenaActive || floored <= 0 || slot < 0 || slot >= kSpecialSlots) return 0;
    if (MoveTrick(slot) != "disco_spin" || MoveLevel(slot) < 1) return 0;
    const std::int64_t amount = kSpinPaysEach * std::min(floored, 50);
    if (!CreditTeam(NextSupplyTx("spin_pays"), amount, "skill", false)) return 0;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "skill").Add("trigger", "spin_pays").Add("floored", floored).Add("naira", amount).Add("now", now);
    Emit(std::move(e));
    return amount;
}

double RunController::SkillNeed(const SkillCharge& c, bool faster_now) const {
    const double faster = faster_now ? 1.0 - content_->skills().faster : 1.0;
    if (c.kind == "hurt") return c.hurt_share * faster;
    const int kills = std::max(1, c.kills);
    double need = std::round(kills * faster);
    if (faster < 1.0 && kills >= 2) need = std::min(need, static_cast<double>(kills - 1));  // at least one kill less (2 -> 1)
    return std::max(1.0, need);
}

void RunController::ChargeSkillsOnKill(const KillEvent& kill, bool skip_skill) {
    const SkinBuild& b = run_.character.build;
    const bool melee = kill.was_melee.value_or(false);
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        if (skip_skill && slot == b.skill_slot) continue;
        const SkinSpecial& sp = b.Special(slot);
        const SkillCharge c = MoveCharge(slot);  // at its level (the Skills Upgrade workshop, 2026-12-27)
        if (!sp.Any() || c.kind.empty() || c.kind == "time" || c.kind == "hurt" || c.kind == "charges" || c.kind == "shared") continue;
        SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
        if (c.kind == "long") {
            // Each kill brings its clock that many seconds nearer (never before its move is over).
            if (c.seconds_per_kill > 0.0 && use.ready_at > kill.now) {
                use.ready_at = std::max({kill.now, use.active_until, use.ready_at - c.seconds_per_kill});
            }
            continue;
        }
        if (use.charges >= c.Most()) continue;  // full: kills wait for its use
        double need = SkillNeed(c, MoveFaster(slot));
        // Battle Suit Jill's spin at Lv 2: its own kills fill it again, a quarter (one of its four) for every 3.
        if (sp.kind == "smg_spin" && MoveLevel(slot) >= 1 && kill.now <= use.active_until + 0.25) need = std::min(need, 3.0);
        if (c.kind == "streak") {
            const bool keeps = use.last_kill_at >= 0.0 && kill.now - use.last_kill_at <= c.window_seconds;
            use.fill = keeps ? use.fill + 1.0 : 1.0;
            use.last_kill_at = kill.now;
        } else if (c.kind == "kills") {
            use.fill += melee ? 2.0 : 1.0;  // a melee kill counts as two
        } else if (c.kind == "stock") {
            use.fill += 1.0;
        } else if (c.kind == "style") {
            if (c.style == "melee" ? melee : kill.headshot) use.fill += 1.0;
        }
        int gained = 0;
        while (use.fill + 1e-9 >= need && use.charges < c.Most()) {
            use.fill -= need;
            ++use.charges;
            ++gained;
        }
        if (use.charges >= c.Most() || c.kind == "streak") use.fill = gained ? 0.0 : use.fill;
        if (gained > 0 && c.kind == "streak") use.last_kill_at = -1.0;
        if (gained > 0) {
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", "skill").Add("trigger", "charged").Add("kind", sp.kind).Add("charge", c.kind).Add("slot", slot)
                .Add("charges", use.charges).Add("now", kill.now);
            Emit(std::move(e));
        }
    }
}

void RunController::ChargeSkillsOnHurt(double share, double now) {
    const SkinBuild& b = run_.character.build;
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        const SkinSpecial& sp = b.Special(slot);
        if (!sp.Any() || sp.charge.kind != "hurt") continue;
        SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
        if (use.charges >= 1) continue;
        use.fill += std::max(0.0, share);
        const double need = SkillNeed(MoveCharge(slot), MoveFaster(slot));
        if (use.fill + 1e-9 < need) continue;
        use.fill = 0.0;
        use.charges = 1;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "skill").Add("trigger", "charged").Add("kind", sp.kind).Add("charge", "hurt").Add("slot", slot).Add("now", now);
        Emit(std::move(e));
    }
}

void RunController::ApplySkillEffects(const SkinSpecial& sp, double now, double power, int level) {
    if (sp.kind == "lucky_break") {
        // His next shots crit for three times their damage (the workshop's "critical for triple damage"); 8 at Lv 2.
        constexpr double kLuckyBreakMult = 3.0;
        const double shots = level >= 1 ? std::max(sp.power, 8.0) : sp.power;
        GrantSureCrits(std::max(1, static_cast<int>(std::lround(shots * power))), kLuckyBreakMult);
    } else if (sp.kind == "assassin_mark") {
        // 12 s at Lv 2; at Lv 3 each kill in it adds a second, up to 20 s (MoveTricksOnKill).
        const double seconds = (level >= 1 ? std::max(sp.duration_seconds, 12.0) : sp.duration_seconds) * power;
        run_.execute_until = std::max(run_.execute_until, now + seconds);
        run_.execute_below = sp.power > 0.0 ? std::min(sp.power, 1.0) : 0.5;
        run_.execute_most_until = level >= 2 ? now + std::max(seconds, 20.0) : -1.0;
    } else if (sp.kind == "field_surgery" && level >= 1) {
        // Lv 2: untouchable for 5 s after it (her partner too: the adapter's).
        run_.invulnerable_until = std::max(run_.invulnerable_until, now + 5.0);
    } else if (sp.kind == "g_surge") {
        // The Sherry surge rework (2026-12-27; the user: "we need to rework completely, she's basically inmortal"; the
        // workshop's 1A at its middle strength): for its seconds each of her kills heals her its power of her health (half again
        // at Lv 3) and nothing makes her flinch; nothing makes her untouchable any more. From Lv 2 each kill in it adds a second,
        // up to kSurgeMostSeconds from its use (SurgeOnKill).
        const double seconds = sp.duration_seconds > 0.0 ? sp.duration_seconds : 10.0;
        run_.surge_started = now;
        run_.surge_until = now + seconds;
        run_.surge_most_until = level >= 1 ? now + std::max(seconds, kSurgeMostSeconds) : -1.0;
        run_.surge_heal = std::clamp((sp.power > 0.0 ? sp.power : 0.1) * power, 0.0, 1.0);
        run_.no_reaction_until = std::max(run_.no_reaction_until, run_.surge_until);
    }
}

void RunController::MirrorSkill(double now, int charges, double fraction, int level, double long_left, bool pending) {
    const int slot = SkillSlot();
    if (slot < 0 || slot >= kSpecialSlots) return;
    SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
    use.level = std::clamp(level, 0, 2);
    if (pending) return;  // a use of its own still on its way to the host: its charges stay this machine's
    // An own special as the skill (Claire's charge, Krauser's arm): its uses never reach the host (they are the special's,
    // not a skill use), so the host's count for it says nothing; from Lv 2 it is counted (her two charges) or long (his clock
    // with kills off), which the host's numbers would refill every heartbeat (the second read, 2026-12-27).
    if (SkillIsOwnSpecial()) return;
    const SkillCharge c = MoveCharge(slot);  // at its level
    if (c.Counted()) {
        double fill = std::clamp(fraction, 0.0, 1.0) * SkillNeed(c, MoveFaster(slot));
        // Counted in kills, whole: the heartbeat's byte (of 255) brings 5 of 8 back as 4.988.
        if (c.kind != "hurt") fill = std::round(fill);
        if (c.kind == "streak" && fill > use.fill + 1e-9) use.last_kill_at = now;
        use.charges = std::clamp(charges, 0, c.Most());
        use.fill = fill;
    } else if (c.kind == "long" && now >= use.active_until) {
        use.ready_at = now + std::max(0.0, long_left);  // the host's clock for it, its kills taken off
    }
}

bool RunController::HostUsesSkill(double now) {
    const int slot = SkillSlot();
    if (slot < 0 || slot >= kSpecialSlots) return false;
    const SkinSpecial& sp = run_.character.build.Special(slot);
    SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
    // A free second use (Excella's encore, Krauser's second drive at Lv 3) spends nothing: its window as this seat saw the
    // first use, with room for the move's length and the wire.
    const bool encore = use.encore_until >= 0.0 && now <= use.encore_until;
    const SkillCharge c = MoveCharge(slot);
    if (encore) {
        use.encore_until = -1.0;
    } else if (c.Counted()) {
        if (use.charges < 1) return false;
        --use.charges;
    } else {
        use.cooldown = MoveCooldown(slot);
        use.active_until = now;
        use.ready_at = now + use.cooldown;
    }
    if (!encore) {
        if (const double w = EncoreSeconds(slot); w > 0.0) use.encore_until = now + w + 3.0;
    }
    ++use.uses;
    use.used_arena = run_.arena_index;
    ApplySkillEffects(sp, now, SkillPower(slot), MoveLevel(slot));
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "skill").Add("trigger", "partner_use").Add("kind", sp.kind).Add("slot", slot).Add("charges", use.charges).Add("now", now);
    Emit(std::move(e));
    return true;
}

const RunState::SpecialUse& RunController::UseOf(double now, int slot) const {
    const SkinSpecial& sp = ActiveSpecial(now, slot);
    if (const CharmDef* c = TransformCharm()) {
        if (&sp == &c->transform.special) return run_.transform_use;
        if (&sp == &c->transform.attack) return run_.transform_attack_use;
        for (const FormMove& m : c->transform.moves) {
            if (&sp == &m.move && m.slot >= 0 && m.slot < kFormSlots) return run_.form_uses[static_cast<std::size_t>(m.slot)];
        }
    }
    if (slot >= 0 && slot < kSpecialSlots) return run_.specials[static_cast<std::size_t>(slot)];
    static const RunState::SpecialUse kNone{};
    return kNone;
}

Status RunController::UseSpecial(double now, double cooldown_scale, int slot, double busy_seconds) {
    constexpr std::string_view op = "use_special";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (slot < 0 || slot >= kFormSlots) return Fail(op, ErrorCode::InvalidArgument, "no special slot " + std::to_string(slot));
    const SkinSpecial& sp = ActiveSpecial(now, slot);
    if (!sp.Any()) return Fail(op, ErrorCode::NotEligible, slot < kSpecialSlots ? "this build has no special" : "no move on this button now");
    // UseOf names a record of this run here (sp is one of its specials, never the static none's case).
    RunState::SpecialUse& use = const_cast<RunState::SpecialUse&>(UseOf(now, slot));
    const CharmDef* charm = TransformCharm();
    const bool transform = charm != nullptr && &sp == &charm->transform.special;
    if (transform && !TransformReady(now)) {
        return Fail(op, ErrorCode::NotEligible, sp.name + " needs " + std::to_string(charm->TransformStacks()) + " stacks, has " +
                                                    std::to_string(run_.charm_stacks));
    }
    if (slot == run_.character.build.special_charm_slot && slot < kSpecialSlots && &sp == &run_.character.build.Special(slot) &&
        !run_.character.build.special_charm.empty() && !CharmCarried(run_.character.build.special_charm)) {
        return Fail(op, ErrorCode::NotEligible, sp.name + " needs its charm in the grid");
    }
    if (run_.phase != Phase::ArenaActive) return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    const SpecialState state = Special(now, slot);
    if (state.active) return Fail(op, ErrorCode::NotEligible, sp.name + " still plays");
    if (!transform && state.cooldown_left > 0.0) return Fail(op, ErrorCode::NotEligible, sp.name + " is cooling down");
    if (state.arenas_left > 0) return Fail(op, ErrorCode::NotEligible, sp.name + " is used up for this arena");
    if (!state.encore && state.charges_max > 0 && state.charges < state.cost) {
        return Fail(op, ErrorCode::NotEligible, sp.name + " is not charged (" + state.line + ")");
    }
    if (!(cooldown_scale > 0.0) || cooldown_scale > 100.0) return Fail(op, ErrorCode::InvalidArgument, "cooldown scale out of range");
    if (!(busy_seconds >= 0.0) || busy_seconds > 60.0) return Fail(op, ErrorCode::InvalidArgument, "busy seconds out of range");
    if (sp.kind == "end") {
        // Back to himself now (the user, 2026-11-30: "end it early stays"): the end plays its own length, still untouchable,
        // and each whole second that was left before it is a kill stack again.
        const double left = run_.transformed_until - now;
        const double ending = std::max(0.0, sp.duration_seconds);
        if (!Transformed(now) || left <= ending) return Fail(op, ErrorCode::NotEligible, "the transformation is already ending");
        // Only its own seconds come back, not those its kills added (CharmTransform::kill_seconds): kill seconds were never
        // virus, and with them a fed form could give back every stack and turn again at once.
        double own = left;
        if (charm != nullptr && run_.transform_started_at >= 0.0) {
            own = std::min(left, run_.transform_started_at + charm->transform.special.duration_seconds - now);
        }
        const int back = static_cast<int>(std::floor(std::max(0.0, own - ending)));
        const int most = charm != nullptr ? std::max(charm->kill_stack_max, charm->TransformStacks()) : 0;
        const int before = run_.charm_stacks;
        run_.charm_stacks = std::clamp(run_.charm_stacks + back, 0, std::max(most, run_.charm_stacks));
        if (run_.invulnerable_until <= run_.transformed_until + 1e-9) run_.invulnerable_until = now + ending;
        run_.transformed_until = now + ending;
        run_.transform_use.ready_at = run_.transformed_until + run_.transform_use.cooldown;  // its cooldown from the new end
        ++use.uses;
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "build").Add("trigger", "special").Add("kind", sp.kind).Add("slot", slot).Add("left", left)
            .Add("stacks_back", run_.charm_stacks - before).Add("stacks", run_.charm_stacks).Add("now", now);
        Emit(std::move(e));
        return Status::Success();
    }
    // The move's own level (the Skills Upgrade workshop, 2026-12-27): its clock at it (Lv 2's boost a quarter off; a counted
    // kind's need is, SkillNeed), and Lv 3's free second use (Excella's encore, Krauser's second drive).
    const bool own = slot < kSpecialSlots && &sp == &run_.character.build.Special(slot);
    const bool skill = own && slot == run_.character.build.skill_slot;
    const bool encore = own && state.encore;
    if (encore) {
        // Nothing spent; its recharge as the first use left it.
        use.active_until = now + busy_seconds;
        use.ready_at = std::max(use.ready_at, use.active_until);
        use.encore_until = -1.0;
    } else {
        use.cooldown = (own ? MoveCooldown(slot) : sp.cooldown_seconds) * cooldown_scale;
        use.active_until = now + busy_seconds;
        use.ready_at = use.active_until + use.cooldown;
        const double window = own ? EncoreSeconds(slot) : 0.0;
        use.encore_until = window > 0.0 ? use.active_until + window : -1.0;
    }
    use.used_arena = run_.arena_index;
    ++use.uses;
    int charges_left = 0;
    if (state.charges_max > 0 && !encore) {
        // A counted kind spends its cost (a full stock fills again from here); a shared one its button's (the spin's meter).
        const SkillCharge oc = MoveCharge(slot);
        const int from = oc.kind == "shared" ? oc.from : slot;
        const bool shared = from != slot && from >= 0 && from < kSpecialSlots;
        RunState::SpecialUse& meter = shared ? run_.specials[static_cast<std::size_t>(from)] : use;
        const SkillCharge mc = shared ? MoveCharge(from) : oc;
        if (mc.kind == "charges") SettleTimedCharges(meter, mc, now);
        meter.charges = std::max(0, meter.charges - state.cost);
        // A "charges" one's clock runs from the move's end (SpecialMoveOver brings it nearer when the move ends sooner); one
        // whose charges come back all at once (Midnight Wesker's dashes at Lv 3) starts it again with each use.
        if (mc.kind == "charges" && (meter.charge_at < 0.0 || mc.all_back) && meter.charges < mc.Most()) {
            meter.charge_at = use.active_until + std::max(0.1, mc.seconds);
        }
        charges_left = meter.charges;
    }
    if (skill) ApplySkillEffects(sp, now, SkillPower(slot), MoveLevel(slot));
    int spent = 0;
    if (transform) {
        // Untouchable while it lasts; its moves once its scene is over; its cooldown from its end. A transformation that
        // spends its stacks takes them now (the virus is its price).
        run_.transformed_until = now + sp.duration_seconds;
        run_.transform_started_at = now;
        use.active_until = 0.0;
        use.ready_at = run_.transformed_until + use.cooldown;
        run_.invulnerable_until = std::max(run_.invulnerable_until, run_.transformed_until);
        const double scene = now + charm->transform.cinematic_seconds;
        run_.transform_attack_use.ready_at = scene;
        run_.transform_attack_use.cooldown = 0.0;
        for (RunState::SpecialUse& f : run_.form_uses) {
            f = {};
            f.ready_at = scene;
        }
        if (charm->transform.spends_stacks) {
            spent = std::min(run_.charm_stacks, charm->TransformStacks());
            run_.charm_stacks -= spent;
        }
    } else if ((sp.kind == "dash" || sp.kind == "burst" || sp.kind == "flip" || sp.kind == "perfect_dodge" || sp.kind == "charge" ||
                sp.kind == "arm_sweep") &&
               sp.duration_seconds > 0.0) {
        run_.invulnerable_until = std::max(run_.invulnerable_until, now + sp.duration_seconds);
        // A dodge is not even a flinch: the hit it slips leaves her in her dodge. Nor Krauser's arm (2026-11-30): a hit would
        // stop his ride and thrust.
        if (sp.kind == "perfect_dodge" || sp.kind == "arm_sweep") {
            run_.no_reaction_until = std::max(run_.no_reaction_until, now + sp.duration_seconds);
        }
    } else if (IsTwinFuryKind(sp.kind)) {
        // Unstoppable while it plays (the Twin Fury rebuilt workshop, 2026-12-14, "armor"): her hits hurt, no reaction, every
        // grab broken (BreaksGrabs); until its move is over (SpecialMoveOver ends it with a move that ends sooner).
        run_.no_reaction_until = std::max(run_.no_reaction_until, use.active_until);
        // Her slide at Lv 2: untouchable while it plays (the Skills Upgrade workshop, 2026-12-27).
        if (own && sp.kind == "smg_slide" && MoveLevel(slot) >= 1) run_.invulnerable_until = std::max(run_.invulnerable_until, use.active_until);
    }
    // Claire's Shotgun Rush: her special's use makes the next shots critical.
    if (slot == 0 && !transform && run_.character.build.special_sure_crits > 0) GrantSureCrits(run_.character.build.special_sure_crits);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "build").Add("trigger", "special").Add("kind", sp.kind).Add("slot", slot).Add("uses", use.uses)
        .Add("arena", run_.arena_index).Add("cooldown", use.cooldown).Add("now", now);
    if (busy_seconds > 0.0) e.Add("busy", busy_seconds);
    if (state.charges_max > 0) e.Add("charges", charges_left).Add("cost", state.cost);
    if (skill) e.Add("skill", true);
    if (own && MoveUpgradeOf(slot) != nullptr) e.Add("level", MoveLevel(slot));
    if (encore) e.Add("encore", true);
    if (transform) e.Add("stacks", run_.charm_stacks).Add("spent", spent).Add("until", run_.transformed_until);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::GiveBackSpecial(double now, int slot) {
    constexpr std::string_view op = "give_back_special";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (slot < 0 || slot >= kSpecialSlots) return Fail(op, ErrorCode::InvalidArgument, "no special slot " + std::to_string(slot));
    const SkinSpecial& sp = run_.character.build.Special(slot);
    if (!sp.Any()) return Fail(op, ErrorCode::NotEligible, "this build has no special");
    if (MoveCharge(slot).Counted()) return Fail(op, ErrorCode::NotEligible, sp.name + " holds counted charges");
    SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
    if (use.uses <= 0 || use.used_arena != run_.arena_index) return Fail(op, ErrorCode::NotEligible, sp.name + " was not used this arena");
    use.used_arena = 0;  // as if never used: its arena limit lets it again now (and in every later arena)
    use.ready_at = now;
    use.active_until = std::min(use.active_until, now);
    use.cooldown = 0.0;
    --use.uses;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "build").Add("trigger", "special_given_back").Add("kind", sp.kind).Add("slot", slot).Add("now", now);
    Emit(std::move(e));
    return Status::Success();
}

void RunController::SpecialMoveOver(double now, int slot, bool form) {
    if (!run_.active || slot < 0) return;
    RunState::SpecialUse* use = nullptr;
    if (form && slot < kFormSlots) use = &run_.form_uses[static_cast<std::size_t>(slot)];
    if (!form && slot < kSpecialSlots) use = &run_.specials[static_cast<std::size_t>(slot)];
    if (use == nullptr || use->active_until <= now) return;
    const double was = use->active_until;
    use->active_until = now;
    // Its clock from the move's real end, never later than it was: an encore (Krauser's free second drive) keeps the first
    // use's clock, and the kills a long one took off during it stay off (the second read, 2026-12-27).
    use->ready_at = std::min(use->ready_at, now + use->cooldown);
    // Its unstoppable seconds end with it (UseSpecial gave them until its estimate).
    if (!form && slot < kSpecialSlots && IsTwinFuryKind(run_.character.build.Special(slot).kind) &&
        std::abs(run_.no_reaction_until - was) < 1e-6) {
        run_.no_reaction_until = now;
    }
    if (!form && slot < kSpecialSlots && IsTwinFuryKind(run_.character.build.Special(slot).kind) &&
        std::abs(run_.invulnerable_until - was) < 1e-6) {
        run_.invulnerable_until = now;  // the slide's untouchable at Lv 2 too
    }
    // A free second use's window from the move's real end.
    if (!form && slot < kSpecialSlots && use->encore_until >= 0.0) {
        if (const double w = EncoreSeconds(slot); w > 0.0) use->encore_until = now + w;
    }
    // A "charges" one's clock from the move's real end (UseSpecial started it from its estimate).
    if (!form && slot < kSpecialSlots) {
        const SkillCharge c = MoveCharge(slot);
        const int from = c.kind == "shared" ? c.from : slot;
        if (from >= 0 && from < kSpecialSlots) {
            const SkillCharge mc = MoveCharge(from);
            SpecialUse& meter = run_.specials[static_cast<std::size_t>(from)];
            const double step = std::max(0.1, mc.seconds);
            if (mc.kind == "charges" && meter.charge_at > now + step) meter.charge_at = now + step;
        }
    }
}

bool RunController::CanShop() const {
    if (!run_.active || !run_.reward_chosen || (run_.phase != Phase::Shop && run_.phase != Phase::RewardSelection)) return false;
    return run_.seat_status.empty() || !run_.seat_status.at(static_cast<std::size_t>(run_.active_seat)).shop_done;
}

std::int64_t RunController::ShopRestockPrice() const {
    if (!CanShop()) return -1;
    if (run_.free_shop_rerolls > 0) return 0;
    const auto& shop = content_->economy().shop;
    if (shop.restock_price <= 0) return -1;
    // Ascension: the bench's rerolls (at most so many NEW STOCK a shop), and Dear shop's prices.
    const AscensionMods& asc = Ascension();
    if (asc.shop_rerolls >= 0 && run_.shop_restocks >= asc.shop_rerolls) return -1;
    const std::int64_t price = shop.restock_price + shop.restock_price_step * run_.shop_restocks;
    return asc.price_mult != 1.0 ? RoundAmount(static_cast<double>(price) * asc.price_mult) : price;
}

Status RunController::RerollShop() {
    constexpr std::string_view op = "reroll_shop";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!CanShop()) return Fail(op, ErrorCode::WrongPhase, "this player is not shopping");
    const std::int64_t price = ShopRestockPrice();
    if (price < 0) return Fail(op, ErrorCode::NotEligible, "no new stock at this shop");
    if (price > 0) {
        if (run_.supplies.balance() < price) {
            return Fail(op, ErrorCode::InsufficientFunds,
                        "price " + std::to_string(price) + ", balance " + std::to_string(run_.supplies.balance()));
        }
        const TxResult debit = DebitSupplies(ArenaTx(run_.arena_index, "restock" + std::to_string(run_.shop_restocks + 1)), price,
                                             "restock");
        if (debit != TxResult::Applied) return Fail(op, ErrorCode::InsufficientFunds, std::string(TxResultName(debit)));
        ++run_.shop_restocks;
    } else {
        --run_.free_shop_rerolls;
    }
    StringSet claimed;
    for (const auto& o : run_.shop_offers) {
        if (o.kind == ShopOfferKind::Item && !o.price && o.purchased) claimed.insert(o.target_instance_id);
    }
    PruneLostWeapons();
    const RouteDef* route = Route();
    run_.shop_offers = GenerateShopOffers(streams_->shop, MakeOfferContext(route != nullptr ? route->rarity_bonus : 0.0),
                                          run_.weapons, run_.reroll_tokens, [this] { return NextInstanceId(); });
    for (auto& o : run_.shop_offers) {
        if (o.kind == ShopOfferKind::Item && !o.price && claimed.count(o.target_instance_id)) o.purchased = true;
    }
    AddRefineOffer();
    AddSkillOffer();
    DiscountShop();
    ++run_.shop_generation;
    Event e = MakeEvent(EventType::ShopEntered);
    e.Add("offers", run_.shop_offers.size()).Add("supplies", run_.supplies.balance()).Add("reroll", run_.shop_generation)
        .Add("free_rerolls_left", run_.free_shop_rerolls).Add("price", price);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::Purchase(std::size_t index, std::optional<HealRequest>* owner_heal) {
    if (owner_heal) owner_heal->reset();
    constexpr std::string_view op = "purchase";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!CanShop()) return Fail(op, ErrorCode::WrongPhase, "this player is not shopping");
    if (index >= run_.shop_offers.size()) return Fail(op, ErrorCode::InvalidIndex, "no offer at index " + std::to_string(index));
    ShopOffer& offer = run_.shop_offers[index];
    if (offer.purchased) return Fail(op, ErrorCode::AlreadyBought, "offer already bought");
    if (offer.restricted) return Fail(op, ErrorCode::NotEligible, run_.character.name + " cannot use this weapon");
    if (run_.supplies.balance() < offer.price) {
        return Fail(op, ErrorCode::InsufficientFunds,
                    "price " + std::to_string(offer.price) + ", balance " + std::to_string(run_.supplies.balance()));
    }
    const std::string tx = ArenaTx(run_.arena_index, (run_.shop_generation > 0 ? "shop" + std::to_string(run_.shop_generation) : std::string("shop")) +
                                                         ":" + std::to_string(index) + ":" + std::to_string(offer.purchases));
    const TxResult debit = DebitSupplies(tx, offer.price, "shop");
    if (debit != TxResult::Applied) {
        return Fail(op, debit == TxResult::InsufficientFunds ? ErrorCode::InsufficientFunds : ErrorCode::AlreadyBought,
                    std::string(TxResultName(debit)));
    }

    Status grant = Status::Success();
    const EconomyConfig& eco = content_->economy();
    switch (offer.kind) {
        case ShopOfferKind::Heal:
            if (!caps_.Has(cap::kHeal)) {
                grant = Status::Error(ErrorCode::NotEligible, "heal capability is not available");
            } else if (owner_heal) {
                *owner_heal = HealRequest{offer.heal_fraction, "shop"};
            } else {
                run_.heal_requests.push_back(HealRequest{offer.heal_fraction, "shop"});
            }
            break;
        case ShopOfferKind::RerollToken:
            if (run_.reroll_tokens >= eco.run.max_reroll_tokens) {
                grant = Status::Error(ErrorCode::NotEligible, "reroll token limit reached");
            } else {
                ++run_.reroll_tokens;
            }
            break;
        case ShopOfferKind::WeaponUpgrade: {
            const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(), [&offer](const WeaponInstance& w) {
                return w.instance_id == offer.target_instance_id;
            });
            if (it == run_.weapons.end()) {
                grant = Status::Error(ErrorCode::GrantFailed, "weapon " + offer.target_instance_id + " is no longer held");
            } else if (it->level != offer.target_level || !WeaponUpgradeCost(MakeOfferContext(0.0), *it)) {
                grant = Status::Error(ErrorCode::GrantFailed, "weapon level changed since the offer was made");
            } else {
                ++it->level;
            }
            break;
        }
        case ShopOfferKind::Weapon:
            grant = PlaceWeaponItem(offer.weapon, "shop");
            if (grant.ok()) GrantWeapon(offer.weapon, "shop");
            break;
        case ShopOfferKind::Perk: grant = GrantPerk(offer.perk_id, "shop", CursePolicy::Exclude, false); break;
        case ShopOfferKind::Refine: grant = ApplyRefine(offer.target_instance_id, offer.weapon, "shop"); break;
        case ShopOfferKind::SkillUpgrade: {
            // Its move (ShopOffer::target_slot; an offer saved before 2026-12-27 has none: the skill's).
            const int slot = offer.target_slot >= 0 ? offer.target_slot : run_.character.build.skill_slot;
            if (MoveUpgradeOf(slot) == nullptr) {
                grant = Status::Error(ErrorCode::NotEligible, "no move to upgrade");
            } else if (run_.specials[static_cast<std::size_t>(slot)].level != offer.target_level || offer.target_level >= 2) {
                grant = Status::Error(ErrorCode::GrantFailed, "the move's level changed since the offer was made");
            } else {
                SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
                ++use.level;
                // A move whose charge changes with the level starts the next arena with what the new one holds: a "charges"
                // one full (RefillTimedCharges at the arena's start), counted charges kept within its new most.
                use.charges = std::clamp(use.charges, 0, MoveCharge(slot).Most());
            }
            break;
        }
        case ShopOfferKind::Item: {
            const EquipmentDef* def = content_->loadouts().FindEquipment(offer.item_id);
            grant = GrantItem(offer.item_id, def != nullptr ? def->bundle : 1, "shop");  // the same bundle a reward gives
            break;
        }
    }
    if (!grant.ok()) {
        // All-or-nothing: undo the debit so a failed grant never costs supplies.
        run_.supplies.Rollback(SeatTx(run_, tx));
        run_.supplies_spent -= offer.price;
        Event r = MakeEvent(EventType::CurrencyChanged);
        r.Add("currency", "supplies").Add("delta", offer.price).Add("balance", run_.supplies.balance()).Add("tx", tx)
            .Add("reason", "rollback");
        Emit(std::move(r));
        return Fail(op, ErrorCode::GrantFailed, grant.message);
    }
    ++offer.purchases;
    offer.purchased = offer.kind != ShopOfferKind::Item || offer.price == 0;
    run_.ach.bought = true;  // achievements: Frugal
    Event e = MakeEvent(EventType::Purchase);
    e.Add("index", index).Add("kind", ShopOfferKindName(offer.kind)).Add("price", offer.price)
        .Add("balance", run_.supplies.balance());
    if (!offer.perk_id.empty()) e.Add("perk", offer.perk_id);
    if (!offer.item_id.empty()) e.Add("item", offer.item_id);
    if (!offer.target_instance_id.empty()) e.Add("weapon_instance", offer.target_instance_id);
    if (offer.kind == ShopOfferKind::Weapon) e.Add("weapon", offer.weapon.base_id);
    Emit(std::move(e));
    // Append only after the last use of the offer reference, since this can reallocate the vector.
    if (offer.kind == ShopOfferKind::Weapon && run_.character.build.funded_ammo && caps_.Has(cap::kInventory))
        AddFundedAmmo(run_.shop_offers, *content_, offer.weapon);
    return Status::Success();
}

Status RunController::LeaveShop() {
    if (!run_.active) return Fail("leave_shop", ErrorCode::NoActiveRun, "no active run");
    if (!CanShop()) {
        return Fail("leave_shop", ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    if (RunState::SeatStatus* status = ActiveSeatStatus()) status->shop_done = true;
    const bool all_done = EverySeatLeftShop();
    if (run_.route_choices.empty()) PrepareRouteChoices(all_done);
    if (all_done) run_.phase = Phase::RouteSelection;
    return Status::Success();
}

bool RunController::CanReturnToShop() const {
    if (!run_.active || run_.route_chosen || run_.stop_pick || !run_.reward_chosen) return false;
    if (run_.phase != Phase::RouteSelection && run_.phase != Phase::Shop && run_.phase != Phase::RewardSelection) return false;
    // The last layer was a fight whose shop this was: after a "?" stop's result (its own entry in the results, a stop's id)
    // the seat's shop_done is still the earlier shop's and its offers still stand, but the run has gone past it.
    if (run_.results.empty() || !run_.results.back().stop_id.empty()) return false;
    // One player has no seats' list (AddSeat makes it): leaving the shop was the phase's change (LeaveShop, CanShop).
    const RunState::SeatStatus* status = ActiveSeatStatus();
    if (status == nullptr) return run_.seat_status.empty() && run_.phase == Phase::RouteSelection;
    return status->shop_done;
}

Status RunController::ReturnToShop() {
    constexpr std::string_view op = "return_to_shop";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.route_chosen) return Fail(op, ErrorCode::AlreadyChosen, "route already chosen");
    if (!CanReturnToShop()) return Fail(op, ErrorCode::WrongPhase, "no shop to go back to (phase " + std::string(PhaseName(run_.phase)) + ")");
    if (RunState::SeatStatus* status = ActiveSeatStatus()) status->shop_done = false;
    if (run_.phase == Phase::RouteSelection) run_.phase = Phase::Shop;  // Shop or RewardSelection: the others still there
    Event e = MakeEvent(EventType::ShopEntered);
    e.Add("offers", run_.shop_offers.size()).Add("supplies", run_.supplies.balance()).Add("returned", true);
    Emit(std::move(e));
    return Status::Success();
}

void RunController::PrepareRouteChoices(bool all_shoppers_done) {
    // The choices are the nodes the current one leads to in the run map.
    std::vector<RouteChoice> choices;
    const auto& layers = run_.run_map.layers;
    const auto layer = static_cast<std::size_t>(run_.map_layer);
    if (layer + 1 < layers.size() && static_cast<std::size_t>(run_.map_node) < layers[layer].size()) {
        for (const int n : layers[layer][static_cast<std::size_t>(run_.map_node)].next) {
            const RunMapNode& node = layers[layer + 1][static_cast<std::size_t>(n)];
            RouteChoice choice;
            choice.route_id = node.route_id;
            choice.map_key = node.map_key;
            choice.node = n;
            // A custom route's curse eligibility may change during shopping.
            // Keep the original roll at the final departure for those routes.
            const auto* route = content_->FindRoute(node.route_id);
            if (!all_shoppers_done && route && route->curse_chance > 0.0) return;
            choices.push_back(std::move(choice));
        }
    }
    RollRouteCurses(*content_, streams_->route, choices, [this](const PerkDef& p) {
        return CheckPerk(p, MakeGateInput(CursePolicy::Only)) == PerkGate::Eligible;
    });
    run_.route_choices = std::move(choices);
}

int RunController::PlannedMapKey() const {
    const auto& layers = run_.run_map.layers;
    if (!run_.active || static_cast<std::size_t>(run_.map_layer) >= layers.size()) return -1;
    const auto& layer = layers[static_cast<std::size_t>(run_.map_layer)];
    return static_cast<std::size_t>(run_.map_node) < layer.size() ? layer[static_cast<std::size_t>(run_.map_node)].map_key : -1;
}

std::vector<std::string> RunController::PlannedGuests() const {
    const auto& layers = run_.run_map.layers;
    if (!run_.active || static_cast<std::size_t>(run_.map_layer) >= layers.size()) return {};
    const auto& layer = layers[static_cast<std::size_t>(run_.map_layer)];
    return static_cast<std::size_t>(run_.map_node) < layer.size() ? layer[static_cast<std::size_t>(run_.map_node)].guests
                                                                   : std::vector<std::string>{};
}

bool RunController::UseOvercharge(double now) {
    if (!run_.active || !run_.overcharged) return false;
    run_.overcharged = false;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "build").Add("trigger", "overcharge_fired").Add("now", now);
    Emit(std::move(e));
    return true;
}

int RunController::ConsumeArrows() {
    if (!run_.active) return 0;
    const int owed = run_.arrows_owed;
    run_.arrows_owed = 0;
    return owed;
}

std::optional<MapEnemy> RunController::PlannedBreakIn() const {
    if (!break_ins_ || !content_->economy().break_ins.enabled) return std::nullopt;
    const auto& layers = run_.run_map.layers;
    if (!run_.active || static_cast<std::size_t>(run_.map_layer) >= layers.size()) return std::nullopt;
    const auto& layer = layers[static_cast<std::size_t>(run_.map_layer)];
    if (static_cast<std::size_t>(run_.map_node) >= layer.size()) return std::nullopt;
    const std::string& unit_class = layer[static_cast<std::size_t>(run_.map_node)].break_in;
    if (unit_class.empty()) return std::nullopt;
    return GuestEntry(*content_, unit_class);
}

const RunMapNode* RunController::NodeNow() const {
    const auto& layers = run_.run_map.layers;
    if (!run_.active || run_.map_layer < 0 || static_cast<std::size_t>(run_.map_layer) >= layers.size()) return nullptr;
    const auto& layer = layers[static_cast<std::size_t>(run_.map_layer)];
    return run_.map_node >= 0 && static_cast<std::size_t>(run_.map_node) < layer.size() ? &layer[static_cast<std::size_t>(run_.map_node)] : nullptr;
}

const EconomyConfig::MapLooks::Look* RunController::PlannedLook() const {
    const RunMapNode* node = NodeNow();
    return node != nullptr ? LookOf(*content_, *node) : nullptr;
}

// Online too since 2026-12-23 (desk new-enemies-online, the "Online: the same run as solo" workshop's X): the host's run plans
// them as solo's, both PCs load what the next node planned (the intermission view's extras, online_new_enemies.h) and the host
// makes only what both PCs hold.
std::vector<int> RunController::PlannedPlagas() const {
    const RunMapNode* node = NodeNow();
    return node != nullptr && content_->economy().plagas.enabled ? node->plagas : std::vector<int>{};
}

std::vector<std::string> RunController::PlannedVariants() const {
    const RunMapNode* node = NodeNow();
    return node != nullptr && content_->economy().variants.enabled ? node->variants : std::vector<std::string>{};
}

const EconomyConfig::EnemyMod* RunController::PlannedModEnemy() const {
    const RunMapNode* node = NodeNow();
    // Nemesis' arena: his mod is his look (EconomyConfig::Nemesis; his numbers are his fight's, never the mod enemy's).
    if (const auto& nem = content_->economy().nemesis; node != nullptr && nem.Is(node->map_key))
        return installed_enemy_mods_.count(nem.mod) != 0 ? content_->economy().FindEnemyMod(nem.mod) : nullptr;
    // Online the host's own mods folder (HostSession::SetInstalledEnemyMods); the partner's PC wears its look if it has it too.
    if (node == nullptr || node->mod_enemy.empty() || installed_enemy_mods_.count(node->mod_enemy) == 0) return nullptr;
    return content_->economy().FindEnemyMod(node->mod_enemy);
}

std::optional<EconomyConfig::EnemyNote> RunController::EnemyNoteFor(std::string_view key) const {
    const EconomyConfig& eco = content_->economy();
    if (const auto it = eco.enemy_notes.find(std::string(key)); it != eco.enemy_notes.end()) return it->second;
    if (key.rfind("variant:", 0) == 0) {
        if (const auto* k = eco.variants.Find(key.substr(8))) return EconomyConfig::EnemyNote{k->name, k->text};
    }
    if (key.rfind("mod:", 0) == 0) {
        if (const auto* m = eco.FindEnemyMod(key.substr(4)); m != nullptr && !m->text.empty()) return EconomyConfig::EnemyNote{m->name, m->text};
    }
    return std::nullopt;
}

bool RunController::MeetEnemy(std::string_view key) {
    if (key.empty() || !EnemyNoteFor(key)) return false;
    if (!profile_.stats.met_enemies.insert(std::string(key)).second) return false;
    SaveProfile("met_enemy");
    return true;
}

bool RunController::MapIsNew(int map_key) const {
    const MapDef* map = map_key >= 0 ? content_->FindMapByStage(map_key) : nullptr;
    return map != nullptr && (map->pack > 0 || map->fan) && profile_.stats.maps_won.count(map->id) == 0;
}

void RunController::NoteMapFought(int map_key, bool first_of_run) {
    const MapDef* map = map_key >= 0 ? content_->FindMapByStage(map_key) : nullptr;
    if (map == nullptr) return;
    ProfileStats& s = profile_.stats;
    if (first_of_run) s.last_run_maps.clear();
    s.maps_fought.insert(map->id);
    if (std::find(s.last_run_maps.begin(), s.last_run_maps.end(), map->id) == s.last_run_maps.end()) s.last_run_maps.push_back(map->id);
}

void RunController::NoteMapWon(int map_key) {
    if (const MapDef* map = map_key >= 0 ? content_->FindMapByStage(map_key) : nullptr) profile_.stats.maps_won.insert(map->id);
}

std::set<int> RunController::FreshMaps() const {
    std::set<int> out;
    for (const MapDef& map : content_->maps()) {
        const bool brought = map.pack > 0 || FanMapPlays(map);
        if (brought && !map.boss && profile_.stats.maps_fought.count(map.id) == 0) out.insert(map.stage);
    }
    return out;
}

void RunController::LineUpMaps(RunMapPlan& plan) const {
    const ProfileStats& s = profile_.stats;
    plan.fresh = FreshMaps();
    for (const MapDef& map : content_->maps()) {
        if (std::find(s.last_run_maps.begin(), s.last_run_maps.end(), map.id) != s.last_run_maps.end()) plan.last.insert(map.stage);
    }
}

std::vector<int> RunController::FirstInLine(const std::vector<int>& keys) const {
    RunMapPlan plan;
    LineUpMaps(plan);
    std::vector<int> fresh, others;
    for (const int key : keys) {
        // A fan map among the keys: asked before the run is made, when the state is still the last run's.
        const MapDef* map = content_->FindMapByStage(key);
        const bool fan = map != nullptr && map->fan && profile_.stats.maps_fought.count(map->id) == 0;
        if (fan || plan.fresh.count(key) != 0) fresh.push_back(key);
        if (plan.last.count(key) == 0) others.push_back(key);
    }
    return !fresh.empty() ? fresh : !others.empty() ? others : keys;
}

std::optional<RunController::ChampionBossView> RunController::ChampionBoss() const {
    return Champion() != nullptr ? champion_view_ : std::nullopt;
}

bool RunController::ChampionBossNow() const {
    // A route champion, online too since 2026-12-21 (the workshop's B): its epic floor and the boss's named-gun chance.
    return RouteChampionNow() && content_->economy().champions.boss.enabled;
}

NewEnemyContext RunController::NewEnemiesContext() const {
    NewEnemyContext ctx;
    const AscensionMods& asc = Ascension();
    ctx.threat_add = asc.threat_add;
    ctx.common_plaga = asc.common_plaga;
    ctx.heavy_specials = asc.heavy_specials;
    ctx.ascension = asc.level;
    ctx.mod_heavyweights = asc.mod_heavyweights;
    // A daily run is the same for everyone: no mods folder's enemies in it.
    if (run_.daily_date.empty()) ctx.installed_mods = installed_enemy_mods_;
    return ctx;
}

void RunController::PlanNewEnemiesBefore(std::uint64_t seed) {
    const NewEnemyContext ctx = NewEnemiesContext();
    Rng heavy = Rng::Derive(seed, "new_enemies_heavy");
    PlanHeavySpecials(*content_, heavy, run_.run_map, ctx);
}

void RunController::PlanNewEnemiesAfter(std::uint64_t seed) {
    const NewEnemyContext ctx = NewEnemiesContext();
    Rng mods = Rng::Derive(seed, "new_enemies_mods");
    PlanEnemyMods(*content_, mods, run_.run_map, ctx);
    Rng plagas = Rng::Derive(seed, "new_enemies_plagas");
    PlanPlagas(*content_, plagas, run_.run_map, ctx);
    Rng variants = Rng::Derive(seed, "new_enemies_variants");
    PlanVariants(*content_, variants, run_.run_map, ctx);
}

std::optional<MapDef> RunController::ArenaMap(int stage) const {
    const MapDef* found = content_->FindMapByStage(stage);
    if (found == nullptr) return std::nullopt;
    const auto edit = map_edits_.find(stage);
    MapDef map = edit != map_edits_.end() ? ApplyMapEdit(*found, edit->second) : *found;
    if (stage == PlannedMapKey()) map = WithGuests(*content_, map, PlannedGuests());
    // Offline-only enemies (MapEnemy::offline): the partner's PC would not load them.
    if (online_run_) std::erase_if(map.roster, [](const MapEnemy& e) { return e.offline; });
    return map;
}

Status RunController::EditorRestartArena() {
    constexpr std::string_view op = "editor_restart_arena";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::ArenaActive || run_.arenas.empty() || run_.arena_index <= 0) {
        return Fail(op, ErrorCode::WrongPhase, "only during an arena (phase " + std::string(PhaseName(run_.phase)) + ")");
    }
    run_.arenas.pop_back();
    --run_.arena_index;
    director_.reset();
    run_.phase = Phase::RouteSelection;
    run_.route_chosen = true;
    return Status::Success();
}

void RunController::SetMapEdits(MapEdits edits) {
    map_edits_ = std::move(edits);
    if (!director_ || map_stage_ < 0) return;
    if (const std::optional<MapDef> map = ArenaMap(map_stage_)) director_->ReplacePoints(map->points);
}

Status RunController::ChooseRoute(std::size_t index, double now) {
    constexpr std::string_view op = "choose_route";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::RouteSelection) {
        return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    if (run_.route_chosen) return Fail(op, ErrorCode::AlreadyChosen, "route already chosen");
    if (index >= run_.route_choices.size()) return Fail(op, ErrorCode::InvalidIndex, "no route at index " + std::to_string(index));
    const RouteChoice choice = run_.route_choices[index];
    const RouteDef* def = content_->FindRoute(choice.route_id);
    if (def == nullptr) return Fail(op, ErrorCode::InvalidEncounter, "unknown route '" + choice.route_id + "'");
    run_.route_id = def->id;
    run_.route_chosen = true;
    if (choice.node >= 0) {
        ++run_.map_layer;
        run_.map_node = choice.node;
    }
    if (!choice.curse_perk_id.empty()) {
        const Status s = GrantPerk(choice.curse_perk_id, "route_curse", CursePolicy::Only, true);
        if (!s.ok()) EmitError("route_curse", s);
    }
    RunMapNode* node = nullptr;
    if (choice.node >= 0 && static_cast<std::size_t>(run_.map_layer) < run_.run_map.layers.size() &&
        static_cast<std::size_t>(choice.node) < run_.run_map.layers[static_cast<std::size_t>(run_.map_layer)].size()) {
        node = &run_.run_map.layers[static_cast<std::size_t>(run_.map_layer)][static_cast<std::size_t>(choice.node)];
    }
    if (node != nullptr && node->stop) {
        // A "?" stop: its scene and choices now, no arena yet (a fight's arena comes with its choice).
        // Boss layers behind this one (a stop's after_bosses: Chela's Dream comes after the first boss).
        int bossesPassed = 0;
        for (int l = 0; l < run_.map_layer && static_cast<std::size_t>(l) < run_.run_map.layers.size(); ++l) {
            const auto& nodes = run_.run_map.layers[static_cast<std::size_t>(l)];
            if (std::any_of(nodes.begin(), nodes.end(), [&](const RunMapNode& n) {
                    const MapDef* m = content_->FindMapByStage(n.map_key);
                    return m != nullptr && m->boss.has_value();
                }))
                ++bossesPassed;
        }
        // The layers between this one and the run's last that are sure to be arenas, whatever road is taken: no "?" on them
        // (a stop's arenas_after: Irving's Loan falls due at a shop before the run ends). Endless: no end.
        int arenasAfter = 1 << 30;
        if (!EndlessRun()) {
            arenasAfter = 0;
            const int last = std::min(run_.arena_count, static_cast<int>(run_.run_map.layers.size())) - 1;
            for (int l = run_.map_layer + 1; l < last; ++l) {
                const auto& nodes = run_.run_map.layers[static_cast<std::size_t>(l)];
                if (std::none_of(nodes.begin(), nodes.end(), [](const RunMapNode& n) { return n.stop; })) ++arenasAfter;
            }
        }
        const StopDef* stop = DrawStop(Stops(), run_.seed, run_.map_layer, run_.stops_met, bossesPassed, arenasAfter,
                                       [this](const StopDef& s) { return StopAvailable(s); });
        if (stop != nullptr) {
            run_.stop_id = stop->id;
            run_.stops_met.push_back(stop->id);
            run_.stop_result.clear();
            run_.phase = Phase::Stop;
            Event st = MakeEvent(EventType::RouteSelected);
            st.Add("index", index).Add("route", def->id).Add("stop", stop->id).Add("map", choice.map_key).Add("now", now);
            Emit(std::move(st));
            return Status::Success();
        }
    }
    // A big one breaking into the next arena: a stop's (Hunted), a curse's (Marked) or an unpaid loan's collectors, when its
    // node has none.
    // The collectors come to an arena no other big one was coming to (planned with the run, or Hunted's named hunter), one
    // that can have one (never a boss's or a champion's): else they wait for the next. Marked's arenas all have one: there
    // the curse's is theirs.
    const bool collectors = run_.loan_collectors > 0 && node != nullptr && !node->stop && node->break_in.empty() &&
                            run_.stop_next.break_in_class.empty();
    // Marked online (2026-12-28, Online: the next batch, R): either player's curse, as the two fight in one arena. Solo and split
    // screen as before (the active seat's).
    bool marked = HasPerkEffect(EffectKind::BreakInEachArena);
    if (online_run_ && !marked) ForEachSeat([&](int) { marked = marked || HasPerkEffect(EffectKind::BreakInEachArena); });
    if (node != nullptr && ((node->break_in.empty() && (run_.stop_next.break_in_start || marked || collectors)) ||
                            !run_.stop_next.break_in_class.empty())) {
        ForceBreakIn(*node, run_.map_layer + 1);
    }
    if (collectors && !node->break_in.empty()) {
        --run_.loan_collectors;
        run_.stop_next.collectors = run_.loan.lender.empty() ? std::string("lender") : run_.loan.lender;
        Event c = MakeEvent(EventType::PerkTriggered);
        c.Add("source", "stop").Add("trigger", "loan_collectors").Add("lender", run_.stop_next.collectors).Add("class", node->break_in)
            .Add("arena", run_.map_layer + 1).Add("left", run_.loan_collectors);
        Emit(std::move(c));
    }
    Event e = MakeEvent(EventType::RouteSelected);
    e.Add("index", index).Add("route", def->id).Add("tier", def->difficulty_tier).Add("budget", def->enemy_budget)
        .Add("map", choice.map_key);
    if (!choice.curse_perk_id.empty()) e.Add("curse", choice.curse_perk_id);
    Emit(std::move(e));
    return Status::Success();
}

// ---- "?" stops (rm/stops.h; research/run-stops-design.md) ----------------------------------------------------------------

const StopDef* RunController::CurrentStop() const {
    if (!run_.active || run_.phase != Phase::Stop || run_.stop_id.empty()) return nullptr;
    return Stops().Find(run_.stop_id);
}

const StopsConfig& RunController::Stops() const { return online_stops_ != nullptr ? *online_stops_ : content_->stops(); }

std::size_t RunController::StopsUntil() const {
    // Online, never the last layer: a stop there would end the run at the stop, where an online run ends after an arena.
    if (!online_run_ || run_.run_map.layers.empty()) return static_cast<std::size_t>(-1);
    return run_.run_map.layers.size() - 1;
}

bool RunController::StopChoiceOpen(std::size_t index, bool has_item) const {
    const StopDef* stop = CurrentStop();
    if (stop == nullptr || index >= stop->choices.size()) return false;
    const StopChoice& c = stop->choices[index];
    if (c.cost_naira > 0 && TeamSupplies() < c.cost_naira) return false;
    if (c.needs_item >= 0 && !has_item) return false;
    // One loan at a time: none while one is owed or its collectors are still to come.
    if ((c.win.loan.Any() || c.lose.loan.Any()) && (run_.loan.Any() || run_.loan_collectors > 0)) return false;
    return true;
}

Status RunController::ChooseStop(std::size_t index, bool has_item, double now) {
    constexpr std::string_view op = "choose_stop";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    const StopDef* stop = CurrentStop();
    if (stop == nullptr) return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    if (index >= stop->choices.size()) return Fail(op, ErrorCode::InvalidIndex, "no choice at index " + std::to_string(index));
    const StopChoice& choice = stop->choices[index];
    if (choice.cost_naira > 0 && TeamSupplies() < choice.cost_naira) {
        return Fail(op, ErrorCode::InsufficientFunds, "it costs " + std::to_string(choice.cost_naira) + " Naira");
    }
    if (choice.needs_item >= 0 && !has_item) return Fail(op, ErrorCode::NotEligible, "it needs " + choice.needs_item_name);
    if ((choice.win.loan.Any() || choice.lose.loan.Any()) && (run_.loan.Any() || run_.loan_collectors > 0)) {
        return Fail(op, ErrorCode::NotEligible, "a loan is still open (" + LoanLine(run_.loan, run_.loan_collectors) + ")");
    }
    const std::string tx = ArenaTx(run_.map_layer + 1, "stop:" + stop->id);
    // DebitTeam charges the final voter's wallet any remainder and reallocates any shortfall.
    // Keep the actual debits before applying the stop's other rewards.
    std::array<std::int64_t, 4> deposits{};
    const int wallets = run_.own_wallets && choice.cost_naira > 0 ? std::min(SeatCount(), static_cast<int>(deposits.size())) : 0;
    for (int seat = 0; seat < wallets; ++seat) deposits[seat] = PurseOf(run_, seat).spent;
    if (choice.cost_naira > 0 && DebitTeam(tx + ":cost", choice.cost_naira, "stop") != TxResult::Applied) {
        return Fail(op, ErrorCode::InsufficientFunds, "the cost could not be paid");
    }
    for (int seat = 0; seat < wallets; ++seat) deposits[seat] = PurseOf(run_, seat).spent - deposits[seat];
    if (choice.needs_item >= 0) {
        StopRequest r;
        r.kind = "take_item";
        r.game_item = choice.needs_item;
        run_.stop_requests.push_back(std::move(r));
    }
    const bool win = RollStopChoice(choice, run_.seed, run_.map_layer);
    const StopOutcome& outcome = win ? choice.win : choice.lose;
    run_.stop_result = outcome.text;
    run_.stop_chance = choice.chance;
    run_.stop_won = win;
    ++run_.stop_serial;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "stop").Add("trigger", "choice").Add("stop", stop->id).Add("choice", index).Add("label", choice.label)
        .Add("chance", choice.chance).Add("won", win).Add("cost", choice.cost_naira).Add("now", now);
    Emit(std::move(e));
    CountAchievement("stops");  // CAREER's Wanderer
    AwardAchievementsNow({});

    // A fight: the stop's own map becomes its arena (its prize when it is cleared).
    if (!outcome.next.fight.empty()) {
        ApplyStopOutcome(outcome, "stop");
        run_.stop_next.fight_stop = stop->id;
        run_.stop_next.fight_choice = static_cast<int>(index);
        // A fight on a named map (Chela's Dream: The Mines): the node takes it, with its own roster (no guests) and no big one
        // breaking in; the adapter loads the node's map (PlannedMapKey).
        if (outcome.next.map >= 0 && static_cast<std::size_t>(run_.map_layer) < run_.run_map.layers.size()) {
            auto& nodes = run_.run_map.layers[static_cast<std::size_t>(run_.map_layer)];
            if (static_cast<std::size_t>(run_.map_node) < nodes.size()) {
                RunMapNode& node = nodes[static_cast<std::size_t>(run_.map_node)];
                node.map_key = outcome.next.map;
                node.guests.clear();
                node.break_in.clear();
            }
        }
        run_.stop_id.clear();
        run_.route_chosen = true;
        run_.phase = Phase::RouteSelection;
        return Status::Success();
    }

    // The stop is that layer's: its result (no fight, no score) in the arena's place.
    ApplyStopOutcome(outcome, "stop");
    if (outcome.loan.Any() && run_.loan.stop.empty()) {  // whose loan it is (each PC's lines online)
        run_.loan.stop = stop->id;
        run_.loan.choice = static_cast<int>(index);
    }
    if (!outcome.next.contract.empty()) {
        run_.stop_next.contract_deposit = choice.cost_naira;
        run_.stop_next.seat_deposits = deposits;
    }
    if (!outcome.next.weapons.empty()) run_.stop_next.rule_stop = stop->id;  // a weapons rule: whose (its card and its line)
    ++run_.arena_index;
    ArenaMetrics m;
    m.arena = run_.arena_index;
    m.route_id = run_.route_id;
    m.start_time = now;
    m.end_time = now;
    m.completed = true;
    run_.arenas.push_back(std::move(m));
    ArenaResult r;
    r.arena = run_.arena_index;
    r.route_id = run_.route_id;
    r.stop_id = stop->id;
    r.stop_title = stop->title;
    r.stop_choice = choice.label;
    r.no_damage = true;
    if (const MapDef* map = content_->FindMapByStage(PlannedMapKey())) r.arena_name = map->name;
    run_.results.push_back(std::move(r));
    RecordAscensionWin();
    if (EndlessRun() && run_.arena_index >= run_.arena_count) ExtendEndless();
    run_.stop_id.clear();
    run_.route_chosen = false;
    if (run_.arena_index >= run_.arena_count) {
        CompleteRun();
        return Status::Success();
    }
    if (outcome.OffersPick()) {
        ForEachSeat([&](int) {
            BuildStopPick(outcome);
            run_.reward_chosen = run_.reward_offer.empty();
        });
        if (!EverySeatChoseReward()) {
            run_.stop_pick = true;
            run_.phase = Phase::RewardSelection;
            UpdateCheckpoint();
            return Status::Success();
        }
    }
    PrepareRouteChoices(true);
    run_.phase = Phase::RouteSelection;
    UpdateCheckpoint();
    return Status::Success();
}

void RunController::ApplyStopOutcome(const StopOutcome& o, std::string_view source) {
    const std::string tx = ArenaTx(run_.map_layer + 1, std::string(source) + ":" + std::to_string(run_.results.size()));
    // A loan for two (LoanEach): its Naira whole into each player's wallet, as each owes it whole. Anything else the team's.
    if (o.naira > 0 && o.loan.Any() && LoanEach()) {
        const std::string each = SeatTx(run_, tx + ":naira");  // each wallet logs it as its own
        for (int seat = 0; seat < SeatCount(); ++seat) (void)CreditWallet(seat, each, o.naira, source);
    } else if (o.naira > 0) {
        CreditTeam(tx + ":naira", o.naira, source, false);
    }
    if (o.credits > 0) run_.credits_pending += o.credits;
    if (o.reroll_tokens > 0) ForEachSeat([&](int) { run_.reroll_tokens += o.reroll_tokens; });
    if (o.next_reward_choices > 0) run_.next_reward_choices = std::max(run_.next_reward_choices, o.next_reward_choices);
    if (!o.remember.empty()) run_.stop_flags.insert(o.remember);
    if (o.loan.Any()) {
        // A loan (Irving's Loan): its money is the outcome's `naira`, paid above; what comes back and when, from now on.
        // One at a time (StopChoiceOpen); one taken anyway adds to what is owed, on the sooner day (collectors still to come
        // stay theirs).
        if (run_.loan.Any()) {
            run_.loan.due += o.loan.due;
            run_.loan.arenas = std::min(run_.loan.arenas, o.loan.arenas);
        } else {
            run_.loan = o.loan;
            run_.loan_settled = run_.loan_short = 0;
        }
        Event le = MakeEvent(EventType::PerkTriggered);
        le.Add("source", std::string(source)).Add("trigger", "loan_taken").Add("lender", run_.loan.lender).Add("lent", o.naira)
            .Add("due", run_.loan.due).Add("arenas", run_.loan.arenas).Add("break_ins", run_.loan.break_ins)
            .Add("balance", run_.supplies.balance());
        if (LoanEach()) {  // each player's: the due is each one's, and every wallet's balance after its Naira
            std::string balances;
            for (int seat = 0; seat < SeatCount(); ++seat)
                balances += (seat ? "," : "") + std::to_string(PurseOf(run_, seat).balance);
            le.Add("each", true).Add("balances", balances);
        }
        Emit(std::move(le));
    }
    if (o.hurt > 0.0) {
        StopRequest r;
        r.kind = "hurt";
        r.fraction = o.hurt;
        run_.stop_requests.push_back(std::move(r));
    }
    if (o.ammo_all || o.ammo_in_hand) {
        StopRequest r;
        r.kind = o.ammo_all ? "ammo_all" : "ammo_in_hand";
        run_.stop_requests.push_back(std::move(r));
    }
    // The next arena's changes join any already waiting.
    StopArenaMods& n = run_.stop_next;
    n.enemy_mult *= o.next.enemy_mult;
    n.kill_naira_mult *= o.next.kill_naira_mult;
    n.reward_mult *= o.next.reward_mult;
    n.break_in_start = n.break_in_start || o.next.break_in_start;
    // A big one the stop names (The Executioner's Promise's "Slip away": "he breaks into your next arena"): that one, unless
    // another is already named.
    if (!o.next.break_in_class.empty() && n.break_in_class.empty()) n.break_in_class = o.next.break_in_class;
    // The hunter named at once (the user, 2026-12-04: "the text should say "the executioner is coming"..."): its line after
    // the choice's, the same one breaks in.
    if (o.next.break_in_start && n.break_in_class.empty()) {
        n.break_in_class = PickHunter();
        if (!n.break_in_class.empty()) {
            const std::string line = HunterLine(n.break_in_class);
            run_.stop_result += (run_.stop_result.empty() ? "" : " ") + line;
            Event he = MakeEvent(EventType::PerkTriggered);
            he.Add("source", std::string(source)).Add("trigger", "hunter").Add("class", n.break_in_class).Add("line", line);
            Emit(std::move(he));
        }
    }
    n.easier = n.easier || o.next.easier;
    n.partner = n.partner || o.next.partner;
    n.supply_drop.insert(n.supply_drop.end(), o.next.supply_drop.begin(), o.next.supply_drop.end());
    n.no_ammo_drops = n.no_ammo_drops || o.next.no_ammo_drops;
    n.no_herb_drops = n.no_herb_drops || o.next.no_herb_drops;
    n.round_pay = std::max(n.round_pay, o.next.round_pay);
    n.crate = n.crate || o.next.crate;
    n.blind_seconds = std::max(n.blind_seconds, o.next.blind_seconds);
    if (!o.next.contract.empty()) {
        n.contract = o.next.contract;
        n.contract_target = o.next.contract_target;
        n.contract_naira = o.next.contract_naira;
        n.contract_reward = o.next.contract_reward;
    }
    if (!o.next.weapons.empty()) {
        n.weapons = o.next.weapons;
        n.flash_every = o.next.flash_every;
        n.flash_most = o.next.flash_most;
        n.clear_naira = o.next.clear_naira;
        n.clear_perk = o.next.clear_perk;
    }
    if (!o.next.fight.empty()) {
        n.fight = o.next.fight;
        n.time_limit = o.next.time_limit;
        n.swarm_class = o.next.swarm_class;
        n.swarm_alive = o.next.swarm_alive;
        n.map = o.next.map;
        n.hold_seconds = o.next.hold_seconds;
        n.ring = o.next.ring;
        n.ring_radius = o.next.ring_radius;
        n.guards = o.next.guards;
        n.champion_hp_mult = o.next.champion_hp_mult;
        n.no_adds = o.next.no_adds;
    }
    ForEachSeat([&](int) {
        if (o.heal > 0.0) run_.heal_requests.push_back(HealRequest{o.heal, std::string(source)});
        if (caps_.Has(cap::kInventory)) {
            for (const auto& [item, count] : o.items) run_.item_grants.push_back(ItemGrant{item, count, std::string(source)});
        }
        // A run-only perk: a named one, or one drawn (its own stream by the layer: the same for a seed).
        std::string perk = o.perk;
        if (perk == "random") {
            Rng rng = Rng::Derive(run_.seed, "stop_perk_" + std::to_string(run_.map_layer) + ":" + std::to_string(run_.active_seat));
            const std::vector<std::string> pool = RunOnlyPerks(ParseRarity(o.perk_rarity).value_or(Rarity::Common));
            perk = pool.empty() ? std::string() : pool[rng.Index(pool.size())];
        }
        if (!perk.empty()) {
            if (const Status st = GrantPerk(perk, "stop", CursePolicy::Exclude, true); !st.ok()) EmitError("stop_perk", st);
        }
        std::string curse = o.curse;
        if (curse == "random") {
            std::vector<std::string> pool;
            for (const std::string& id : Stops().curses) {
                const PerkDef* def = content_->FindPerk(id);
                if (def != nullptr && CheckPerk(*def, MakeGateInput(CursePolicy::Only)) == PerkGate::Eligible) pool.push_back(id);
            }
            Rng rng = Rng::Derive(run_.seed, "stop_curse_" + std::to_string(run_.map_layer) + ":" + std::to_string(run_.active_seat));
            curse = pool.empty() ? std::string() : pool[rng.Index(pool.size())];
        }
        if (!curse.empty()) {
            if (const Status st = GrantPerk(curse, "stop_curse", CursePolicy::Only, true); !st.ok()) EmitError("stop_curse", st);
        }
        if (o.element_pick) OfferElementSwap();
    });
}

std::vector<std::string> RunController::RunOnlyPerks(Rarity at_least) const {
    std::vector<std::string> out;
    PerkGateInput in = MakeGateInput(CursePolicy::Exclude);
    in.allow_run_only = true;
    in.ignore_unlock = true;
    for (const PerkDef& p : content_->perks()) {
        if (!p.run_only || p.stop_prize || RarityIndex(p.rarity) < RarityIndex(at_least)) continue;  // a stop's own prize: its stop's
        if (online_run_ && !PerkWorksOnline(p)) continue;  // online: only the perks that work between two machines
        if (CheckPerk(p, in) == PerkGate::Eligible) out.push_back(p.id);
    }
    return out;
}

void RunController::BuildStopPick(const StopOutcome& o) {
    if (o.crate) {  // the Signal Flare's crate (a hold fight's prize)
        BuildCratePick();
        return;
    }
    run_.reward_offer.clear();
    run_.reward_chosen = false;
    const int choices = o.reward_choices > 0 ? o.reward_choices : std::max(1, content_->economy().rewards.choices);
    Rng rng = Rng::Derive(run_.seed, "stop_pick_" + std::to_string(run_.arena_index) + ":" + std::to_string(run_.active_seat));
    const auto id = [this] { return NextInstanceId(); };
    if (o.perk_offer > 0) {
        std::vector<std::string> pool = RunOnlyPerks(Rarity::Common);
        for (int i = 0; i < o.perk_offer && !pool.empty(); ++i) {
            const std::size_t k = rng.Index(pool.size());
            const PerkDef* def = content_->FindPerk(pool[k]);
            RewardChoice c;
            c.kind = RewardKind::Perk;
            c.perk_id = pool[k];
            c.rarity = def != nullptr ? def->rarity : Rarity::Common;
            run_.reward_offer.push_back(std::move(c));
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
        }
    } else if (o.refine) {
        // A free refine: each gun that can go up, three at most.
        const Rarity top = MaxRefineRarity();
        std::vector<const WeaponInstance*> open;
        for (const WeaponInstance& w : run_.weapons) {
            if (RarityIndex(w.rarity) < RarityIndex(top)) open.push_back(&w);
        }
        while (open.size() > 3) open.erase(open.begin() + static_cast<std::ptrdiff_t>(rng.Index(open.size())));
        for (const WeaponInstance* target : open) {
            RewardChoice c;
            c.kind = RewardKind::Refine;
            c.weapon = RefineWeapon(rng, *content_, caps_, *target, BuildElements(target->base_id));
            c.rarity = c.weapon.rarity;
            c.target_instance_id = target->instance_id;
            run_.reward_offer.push_back(std::move(c));
        }
    } else if (!o.gun.empty() || o.named_gun) {
        // Guns to pick from: of the rarity named, or one above the shop's best; a named one; with an element.
        OfferContext ctx = MakeOfferContext(0.0);
        Rarity rarity = Rarity::Rare;
        if (o.gun == "shop+1") {
            Rarity best = Rarity::Uncommon;
            for (const ShopOffer& s : run_.shop_offers) {
                if (s.kind == ShopOfferKind::Weapon && RarityIndex(s.rarity) > RarityIndex(best)) best = s.rarity;
            }
            rarity = static_cast<Rarity>(std::min<std::size_t>(RarityIndex(best) + 1, RarityIndex(Rarity::Legendary)));
        } else if (const auto r = ParseRarity(o.gun)) {
            rarity = *r;
        }
        // Named guns only where the run has them (online those whose traits work there, NamedAvailable; with none open The
        // Locked Case offers Legendary guns, as below).
        if (o.named_gun && named_guns_) {
            std::vector<const NamedWeaponDef*> named;
            for (const NamedWeaponDef& n : content_->named_weapons()) {
                // Not one the run holds, nor (unless it comes beside its base gun) one of a base the run holds.
                const bool held = std::any_of(run_.weapons.begin(), run_.weapons.end(), [&](const WeaponInstance& w) {
                    return w.named_id == n.id || (!ctx.beside && w.base_id == n.base);
                });
                if (!held && NamedAvailable(ctx, n)) named.push_back(&n);
            }
            if (!named.empty()) {
                const NamedWeaponDef* n = named[rng.Index(named.size())];
                RewardChoice c;
                c.kind = RewardKind::Weapon;
                c.weapon = MakeNamedWeapon(rng, *content_, caps_, *n, id(), BuildElements(n->base));
                c.rarity = n->rarity;
                run_.reward_offer.push_back(std::move(c));
            }
        }
        // A named gun alone (The Locked Case); else guns of the rarity, none of a base already offered.
        if (o.named_gun && o.gun.empty() && !run_.reward_offer.empty()) return;
        if (o.gun.empty()) rarity = Rarity::Legendary;
        std::vector<const WeaponBaseDef*> bases = OfferableWeapons(ctx);
        std::erase_if(bases, [&](const WeaponBaseDef* w) {
            return !UsableWeapon(ctx, *w) || std::any_of(run_.reward_offer.begin(), run_.reward_offer.end(),
                                                         [&](const RewardChoice& c) { return c.weapon.base_id == w->id; });
        });
        const auto& elements = content_->elements();
        while (static_cast<int>(run_.reward_offer.size()) < choices && !bases.empty()) {
            const std::size_t k = rng.Index(bases.size());
            std::vector<Element> el = BuildElements(bases[k]->id);
            if (o.gun_element && el.empty() && !elements.empty()) el.push_back(elements[rng.Index(elements.size())].element);
            RewardChoice c;
            c.kind = RewardKind::Weapon;
            c.weapon = GenerateWeapon(rng, *content_, caps_, bases[k]->id, rarity, id(), el);
            c.rarity = rarity;
            run_.reward_offer.push_back(std::move(c));
            bases.erase(bases.begin() + static_cast<std::ptrdiff_t>(k));
        }
    } else if (o.reward == "bump") {
        OfferContext ctx = MakeOfferContext(run_.reward_rarity_shift + 1.0);
        run_.reward_offer = GenerateRewardOffer(rng, ctx, id);
    } else if (const auto tier = ParseRarity(o.reward)) {
        StringSet taken;
        run_.reward_offer = GenerateBoxLoot(rng, MakeOfferContext(0.0), *tier, choices, taken, id);
    }
}

void RunController::ExtendRewardOffer(int want) {
    if (want <= static_cast<int>(run_.reward_offer.size())) return;
    OfferContext offer = MakeOfferContext(run_.reward_rarity_shift);
    offer.rank_marks = run_.reward_rank_marks;
    const auto key = [](const RewardChoice& c) {
        return std::string(RewardKindName(c.kind)) + ":" + c.perk_id + c.weapon.base_id + c.item_id + std::to_string(c.supplies);
    };
    for (int tries = 0; tries < 4 && static_cast<int>(run_.reward_offer.size()) < want; ++tries) {
        for (RewardChoice& c : GenerateRewardOffer(streams_->reward, offer, [this] { return NextInstanceId(); })) {
            if (static_cast<int>(run_.reward_offer.size()) >= want) break;
            const bool dup = std::any_of(run_.reward_offer.begin(), run_.reward_offer.end(), [&](const RewardChoice& o) { return key(o) == key(c); });
            if (!dup) run_.reward_offer.push_back(std::move(c));
        }
    }
}

void RunController::OfferElementSwap() {
    // The gun with an element (else the best gun): its element to choose again (PendingElementChoices).
    WeaponInstance* target = nullptr;
    for (WeaponInstance& w : run_.weapons) {
        if (!w.elements.empty() && (target == nullptr || RarityIndex(w.rarity) > RarityIndex(target->rarity))) target = &w;
    }
    for (WeaponInstance& w : run_.weapons) {
        if (target == nullptr || (target->elements.empty() && RarityIndex(w.rarity) > RarityIndex(target->rarity))) target = &w;
    }
    if (target == nullptr || content_->elements().empty()) return;
    std::vector<Element> pool;
    for (const ElementDef& d : content_->elements()) {
        if (std::find(target->elements.begin(), target->elements.end(), d.element) == target->elements.end()) pool.push_back(d.element);
    }
    Rng rng = Rng::Derive(run_.seed, "stop_element_" + std::to_string(run_.map_layer));
    std::vector<Element> offer;
    // Three, online too (and a random one; the online element screen's online_intermission::kRandomElement comes after them).
    // Online offered two until 2026-12-28 (the "Online: the next batch" workshop: three on both PCs, as solo).
    const std::size_t want = 3;
    while (offer.size() < want && !pool.empty()) {
        const std::size_t k = rng.Index(pool.size());
        offer.push_back(pool[k]);
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
    }
    target->elements.clear();
    target->element_offer = std::move(offer);
}

std::string RunController::PickHunter() const {
    const EconomyConfig::BreakIns& cfg = content_->economy().break_ins;
    if (!break_ins_ || !cfg.enabled) return {};
    std::vector<std::string> picks;
    for (const std::string& c : cfg.classes) {
        if (GuestEntry(*content_, c)) picks.push_back(c);
    }
    if (picks.empty()) return {};
    Rng rng = Rng::Derive(run_.seed, "stop_hunter_" + std::to_string(run_.map_layer + 1));
    return picks[rng.Index(picks.size())];
}

std::string RunController::HunterLine(const std::string& unit_class) const {
    const EconomyConfig::BreakIns& cfg = content_->economy().break_ins;
    for (const auto& [cls, line] : cfg.warnings) {
        if (cls == unit_class) return line;
    }
    return cfg.warning;
}

bool RunController::LoanEach() const { return run_.own_wallets && SeatCount() > 1; }

void RunController::CollectLoan() {
    if (!run_.loan.Any() || run_.loan.arenas > 0) return;
    const StopLoan loan = run_.loan;
    const EconomyConfig::BreakIns& cfg = content_->economy().break_ins;
    if (LoanEach()) {
        // Each player's own (2026-12-28): the active seat pays its own share at its own shop, before it buys anything; short of
        // it, every Naira of its own goes. Either short, his men break into the next arenas once, for both; once every seat has
        // paid what it could, the loan is done.
        const int bit = 1 << std::clamp(run_.active_seat, 0, 3);
        if ((run_.loan_settled & bit) != 0) return;
        const std::int64_t have = run_.supplies.balance();  // the active seat's own wallet
        const bool paid = have >= loan.due;
        const std::int64_t take = paid ? loan.due : have;
        if (take > 0 && DebitWallet(run_.active_seat, SeatTx(run_, ArenaTx(run_.arena_index, "loan")), take, "loan") != TxResult::Applied) {
            EmitError("collect_loan", Status::Error(ErrorCode::InsufficientFunds, "the loan's " + std::to_string(take) + " Naira could not be taken"));
            return;
        }
        const bool firstShort = !paid && run_.loan_short == 0;
        run_.loan_settled |= bit;
        if (!paid) run_.loan_short |= bit;
        if (firstShort && break_ins_ && cfg.enabled) run_.loan_collectors += loan.break_ins;
        const int all = (1 << std::clamp(SeatCount(), 1, 4)) - 1;
        if ((run_.loan_settled & all) == all) {
            run_.loan.due = 0;
            run_.loan.arenas = 0;
        }
        StopRequest r;
        r.kind = "notice";
        r.text = paid ? loan.paid : loan.unpaid;
        if (!r.text.empty()) run_.stop_requests.push_back(std::move(r));
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "stop").Add("trigger", paid ? "loan_paid" : "loan_unpaid").Add("lender", loan.lender).Add("due", loan.due)
            .Add("taken", take).Add("balance", run_.supplies.balance()).Add("collectors", run_.loan_collectors).Add("arena", run_.arena_index)
            .Add("each", true).Add("seat", run_.active_seat).Add("settled", run_.loan_settled).Add("short", run_.loan_short)
            .Add("done", !run_.loan.Any());
        Emit(std::move(e));
        return;
    }
    const std::int64_t have = TeamSupplies();  // lent to the team, owed by the team
    const bool paid = have >= loan.due;
    const std::int64_t take = paid ? loan.due : have;
    if (take > 0 && DebitTeam(ArenaTx(run_.arena_index, "loan"), take, "loan") != TxResult::Applied) {
        EmitError("collect_loan", Status::Error(ErrorCode::InsufficientFunds, "the loan's " + std::to_string(take) + " Naira could not be taken"));
        return;
    }
    run_.loan.due = 0;
    run_.loan.arenas = 0;
    // Every seat's (the one purse's), for an online run's screens.
    run_.loan_settled = (1 << std::clamp(SeatCount(), 1, 4)) - 1;
    run_.loan_short = paid ? 0 : run_.loan_settled;
    // Unpaid: the lender's men break into the next arenas that can have a big one (none when this run has no break-ins).
    if (!paid && break_ins_ && cfg.enabled) run_.loan_collectors += loan.break_ins;
    StopRequest r;
    r.kind = "notice";
    r.text = paid ? loan.paid : loan.unpaid;
    if (!r.text.empty()) run_.stop_requests.push_back(std::move(r));
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "stop").Add("trigger", paid ? "loan_paid" : "loan_unpaid").Add("lender", loan.lender).Add("due", loan.due)
        .Add("taken", take).Add("balance", TeamSupplies()).Add("collectors", run_.loan_collectors).Add("arena", run_.arena_index);
    Emit(std::move(e));
}

void RunController::ForceBreakIn(RunMapNode& node, int arena) {
    const EconomyConfig::BreakIns& cfg = content_->economy().break_ins;
    if (!break_ins_ || !cfg.enabled || node.stop) return;
    // A stop's hunter, named after its choice: that one, into any arena (a boss's or a route champion's: with the big one,
    // an elite, BeginArena). The stop said he follows you, so a champion's node takes him too.
    if (!run_.stop_next.break_in_class.empty()) {
        node.break_in = run_.stop_next.break_in_class;
        return;
    }
    if (node.champion) return;
    if (cfg.classes.empty()) return;
    const MapDef* m = content_->FindMapByStage(node.map_key);
    if (m == nullptr || m->boss) return;
    std::vector<std::string> picks;
    for (const std::string& c : cfg.classes) {
        const bool held = std::any_of(m->roster.begin(), m->roster.end(), [&](const MapEnemy& e) { return e.unit_class == c; }) ||
                          std::find(node.guests.begin(), node.guests.end(), c) != node.guests.end();
        if (!held && GuestEntry(*content_, c)) picks.push_back(c);
    }
    if (picks.empty()) return;
    Rng rng = Rng::Derive(run_.seed, "stop_break_in_" + std::to_string(arena));
    node.break_in = picks[rng.Index(picks.size())];
}

void RunController::DiscountShop() {
    // Ascension (before a perk's discount): Dear shop's prices and Short on herbs' heal.
    const AscensionMods& asc = Ascension();
    for (ShopOffer& o : run_.shop_offers) {
        if (asc.price_mult != 1.0 && o.price > 0) o.price = std::max<std::int64_t>(1, RoundAmount(static_cast<double>(o.price) * asc.price_mult));
        if (asc.heal_fraction >= 0.0 && o.kind == ShopOfferKind::Heal) o.heal_fraction = asc.heal_fraction;
    }
    const double off = std::clamp(PerkEffectSum(EffectKind::ShopDiscount, &EffectParams::value), 0.0, 0.9);
    if (off <= 0.0) return;
    for (ShopOffer& o : run_.shop_offers) if (o.price > 0) o.price = std::max<std::int64_t>(1, RoundAmount(static_cast<double>(o.price) * (1.0 - off)));
}

std::vector<StopRequest> RunController::ConsumeStopRequests() {
    std::vector<StopRequest> out;
    out.swap(run_.stop_requests);
    return out;
}

const StopArenaMods* RunController::ArenaStopMods() const {
    const ArenaMetrics* a = CurrentArena();
    return run_.active && run_.phase == Phase::ArenaActive && a != nullptr ? &a->stop : nullptr;
}

void RunController::BuildCratePick() {
    const StopCrate& crate = Stops().crate;
    run_.reward_offer.clear();
    run_.reward_chosen = false;
    run_.crate_picking |= SeatBit(run_);
    Rng rng = Rng::Derive(run_.seed, "stop_crate_pick_" + std::to_string(run_.arena_index) + ":" + std::to_string(run_.active_seat));
    const auto id = [this] { return NextInstanceId(); };
    PruneLostWeapons();
    // "A gun upgrade": the best gun that can still go up (its highest rarity under the top; a tie drawn), refined; none can,
    // a gun of the top rarity.
    const Rarity top = MaxRefineRarity();
    std::vector<const WeaponInstance*> best;
    for (const WeaponInstance& w : run_.weapons) {
        if (RarityIndex(w.rarity) >= RarityIndex(top)) continue;
        if (!best.empty() && RarityIndex(w.rarity) < RarityIndex(best.front()->rarity)) continue;
        if (!best.empty() && RarityIndex(w.rarity) > RarityIndex(best.front()->rarity)) best.clear();
        best.push_back(&w);
    }
    OfferContext ctx = MakeOfferContext(0.0);
    if (!best.empty()) {
        const WeaponInstance* target = best[rng.Index(best.size())];
        RewardChoice c;
        c.kind = RewardKind::Refine;
        c.weapon = RefineWeapon(rng, *content_, caps_, *target, BuildElements(target->base_id));
        c.rarity = c.weapon.rarity;
        c.target_instance_id = target->instance_id;
        run_.reward_offer.push_back(std::move(c));
    } else {
        std::vector<const WeaponBaseDef*> bases = OfferableWeapons(ctx);
        std::erase_if(bases, [&](const WeaponBaseDef* w) { return !UsableWeapon(ctx, *w); });
        if (!bases.empty()) {
            const WeaponBaseDef* base = bases[rng.Index(bases.size())];
            RewardChoice c;
            c.kind = RewardKind::Weapon;
            c.weapon = GenerateWeapon(rng, *content_, caps_, base->id, top, id(), BuildElements(base->id));
            c.rarity = top;
            run_.reward_offer.push_back(std::move(c));
        }
    }
    // "Full health plus 25 max health for the run": the crate's perk, unless the seat holds it (or cannot take it).
    bool perkOffered = false;
    if (const PerkDef* p = crate.perk.empty() ? nullptr : content_->FindPerk(crate.perk)) {
        PerkGateInput in = MakeGateInput(CursePolicy::Exclude);
        in.allow_run_only = true;
        in.ignore_unlock = true;
        if (CheckPerk(*p, in) == PerkGate::Eligible) {
            RewardChoice c;
            c.kind = RewardKind::Perk;
            c.perk_id = p->id;
            c.rarity = p->rarity;
            run_.reward_offer.push_back(std::move(c));
            perkOffered = true;
        }
    }
    // "A rare item": one of the crate's (one the build swaps for its own is left out), two when the perk is not offered.
    const std::vector<const EquipmentDef*> offerable = OfferableItems(ctx);
    std::vector<std::pair<const EquipmentDef*, int>> pool;
    for (const auto& [item, count] : crate.items) {
        const auto it = std::find_if(offerable.begin(), offerable.end(), [&](const EquipmentDef* e) { return e->id == item; });
        if (it != offerable.end()) pool.emplace_back(*it, count);
    }
    for (int n = perkOffered ? 1 : 2; n > 0 && !pool.empty(); --n) {
        const std::size_t k = rng.Index(pool.size());
        RewardChoice c;
        c.kind = RewardKind::Item;
        c.rarity = Rarity::Rare;
        c.item_id = pool[k].first->id;
        c.item_count = pool[k].second;
        run_.reward_offer.push_back(std::move(c));
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
    }
    // Nothing of it could be offered (no gun to refine nor any to give, no perk, no inventory): a rare box's thing, so the
    // pick never comes empty.
    if (run_.reward_offer.empty()) {
        StringSet taken;
        run_.reward_offer = GenerateBoxLoot(rng, ctx, Rarity::Rare, 1, taken, id);
    }
    std::string kinds;
    for (const RewardChoice& c : run_.reward_offer) kinds += (kinds.empty() ? "" : ",") + std::string(RewardKindName(c.kind));
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "stop").Add("trigger", "crate_pick").Add("seat", run_.active_seat).Add("choices", kinds);
    Emit(std::move(e));
}

std::optional<std::array<double, 3>> RunController::HoldRing() const {
    const StopArenaMods* mods = ArenaStopMods();
    const ArenaMetrics* a = CurrentArena();
    return mods != nullptr && mods->hold_seconds > 0.0 && a != nullptr ? a->ring : std::nullopt;
}

double RunController::HeldSeconds() const {
    const ArenaMetrics* a = CurrentArena();
    return ArenaStopMods() != nullptr && a != nullptr ? a->held : 0.0;
}

void RunController::NoteHold(double seconds) {
    ArenaMetrics* a = CurrentArena();
    if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr || a->stop.hold_seconds <= 0.0 || !a->ring) return;
    if (!(seconds > 0.0)) return;
    const bool first = a->held <= 0.0;
    a->held = std::min(a->stop.hold_seconds, a->held + std::min(seconds, 1.0));
    if (first) {
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", "stop").Add("trigger", "hold_first").Add("arena", run_.arena_index);
        Emit(std::move(e));
    }
}

std::optional<std::array<double, 3>> RunController::StopCrateSpot() const {
    const StopArenaMods* mods = ArenaStopMods();
    const ArenaMetrics* a = CurrentArena();
    if (mods == nullptr || !mods->crate || a == nullptr || a->crate_taken) return std::nullopt;
    return a->crate_spot;
}

bool RunController::TakeStopCrate() {
    ArenaMetrics* a = CurrentArena();
    if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr || !a->stop.crate || !a->crate_spot || a->crate_taken) return false;
    a->crate_taken = true;
    run_.crate_owed = (1 << std::clamp(SeatCount(), 1, 4)) - 1;  // every player's pick after their reward
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "stop").Add("trigger", "crate_taken").Add("arena", run_.arena_index).Add("seats", run_.crate_owed);
    Emit(std::move(e));
    return true;
}

void RunController::NoteRoundsKept(int rounds) {
    ArenaMetrics* a = CurrentArena();
    if (!run_.active || run_.phase != Phase::ArenaActive || a == nullptr || a->stop.round_pay <= 0) return;
    if (rounds < 0) return;  // not read: the last count stands
    a->rounds_kept = rounds;
}

bool RunController::StopKeepsItemOut(std::int64_t game_item) const {
    const StopArenaMods* mods = ArenaStopMods();
    if (mods == nullptr || game_item < 0) return false;
    const std::int64_t category = game_item >> 8;
    return (mods->no_ammo_drops && category == 2) || (mods->no_herb_drops && category == 3);
}

bool RunController::StopAvailable(const StopDef& stop) const {
    if (!StopTurnsDropsOff(stop)) return true;
    return stop_drops_work_ && caps_.Has(cap::kInventory);
}

double RunController::PerkEffectSum(EffectKind kind, double EffectParams::* field) const {
    double sum = 0.0;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == kind) sum += ef.AtStacks(stacks).*field;
        }
    }
    return sum;
}

double RunController::ChainSeconds(int seat) const {
    const double base = content_->economy().rating.score.chain_seconds;
    const StringMap<int>* perks = &run_.perks;
    if (seat >= 0 && seat != run_.active_seat && static_cast<std::size_t>(seat) < run_.seats.size()) {
        perks = &run_.seats[static_cast<std::size_t>(seat)].perks;
    }
    double longest = 0.0;
    for (const auto& [id, stacks] : *perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr || stacks <= 0) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == EffectKind::ChainSeconds) longest = std::max(longest, ef.AtStacks(stacks).value);
        }
    }
    return longest > 0.0 ? longest : base;
}

double RunController::SaleShare() const {
    double most = 0.0;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr || stacks <= 0) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == EffectKind::SaleFraction) most = std::max(most, ef.AtStacks(stacks).value);
        }
    }
    return most > 0.5 ? std::min(most, 1.0) : 0.5;
}

bool RunController::HasPerkEffect(EffectKind kind) const {
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr || stacks <= 0) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == kind) return true;
        }
    }
    return false;
}

std::string RunController::CurseText(const PerkDef& curse) {
    std::string_view text = curse.description;
    if (text.rfind("Curse.", 0) == 0) text.remove_prefix(6);
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    return std::string(text);
}

std::vector<RunController::HeldCurse> RunController::HeldCurses() const {
    std::vector<HeldCurse> out;
    std::vector<int> firstArena;
    if (!run_.active) return out;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr || stacks <= 0 || !def->IsCurse()) continue;
        const auto note = run_.curse_notes.find(id);
        HeldCurse c;
        c.id = def->id;
        c.name = def->name;
        c.text = CurseText(*def);
        if (note != run_.curse_notes.end()) {
            c.source = note->second.source;
            c.fresh = run_.phase == Phase::ArenaActive && note->second.arena > 0 && note->second.arena == run_.arena_index;
        }
        firstArena.push_back(note != run_.curse_notes.end() && note->second.arena > 0 ? note->second.arena : 1 << 30);
        out.push_back(std::move(c));
    }
    // Ascension's first, then the order they were first fought in, then by id (perks' own order).
    std::vector<std::size_t> order(out.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const bool ascA = out[a].source == "ascension", ascB = out[b].source == "ascension";
        if (ascA != ascB) return ascA;
        return firstArena[a] < firstArena[b];
    });
    std::vector<HeldCurse> sorted;
    sorted.reserve(out.size());
    for (const std::size_t i : order) sorted.push_back(std::move(out[i]));
    return sorted;
}

void RunController::StampCurses() {
    const auto stamp = [this](const StringMap<int>& perks, StringMap<CurseNote>& notes) {
        for (auto& [id, note] : notes) {
            const auto held = perks.find(id);
            if (note.arena == 0 && held != perks.end() && held->second > 0) note.arena = run_.arena_index;
        }
    };
    stamp(run_.perks, run_.curse_notes);
    for (std::size_t i = 0; i < run_.seats.size(); ++i) {
        if (static_cast<int>(i) != run_.active_seat) stamp(run_.seats[i].perks, run_.seats[i].curse_notes);
    }
}

RunController::GunToll RunController::GunDamageToll(int taken) {
    GunToll toll;
    if (!run_.active || run_.phase != Phase::ArenaActive || taken <= 0) return toll;
    toll.health = PerkEffectSum(EffectKind::HealthPerDamage, &EffectParams::fraction) * taken / kTollDamage;
    const double perDamage = PerkEffectSum(EffectKind::SuppliesPerDamage, &EffectParams::value);
    if (perDamage <= 0.0) return toll;
    double& owed = toll_naira_[static_cast<std::size_t>(std::clamp(run_.active_seat, 0, 3))];
    owed += perDamage * taken;
    const auto whole = static_cast<std::int64_t>(std::floor(owed + 1e-9));
    if (whole <= 0) return toll;
    owed = std::max(0.0, owed - static_cast<double>(whole));
    const std::int64_t pays = std::min(whole, run_.supplies.balance());
    if (pays <= 0) return toll;  // no Naira left: nothing to take, and nothing owed later
    // Its number is the arena's: a run is saved between arenas, so one continued never counts an arena's twice.
    const std::string tx = "shot:" + std::to_string(run_.arena_index) + ":" + std::to_string(++shot_payments_);
    if (DebitSupplies(tx, pays, "shot") == TxResult::Applied) toll.naira = pays;
    return toll;
}

Status RunController::DevGrantPerk(std::string_view perk_id, bool run_only) {
    if (!run_.active) return Fail("dev_grant_perk", ErrorCode::NoActiveRun, "no active run");
    const Status s = GrantPerk(perk_id, "dev", CursePolicy::Any, false, run_only);
    if (!s.ok()) EmitError("dev_grant_perk", s);
    return s;
}

std::vector<SpawnRequest> RunController::DirectorTick(double now, const std::optional<std::array<double, 3>>& player,
                                                     const Director::PointFilter& prefer) {
    if (!director_ || !run_.active || run_.phase != Phase::ArenaActive) return {};
    QueueGuards(now);
    DriveNightmare(now);
    return director_->Tick(now, player, prefer);
}

std::vector<SpawnRequest> RunController::DirectorTick(double now, const std::vector<PlayerSpot>& players,
                                                     const Director::PointFilter& prefer) {
    if (!director_ || !run_.active || run_.phase != Phase::ArenaActive) return {};
    QueueGuards(now);
    DriveNightmare(now);
    return director_->Tick(now, players, prefer);
}

void RunController::DirectorSpawned(std::uint64_t ticket, const std::string& unit_id) {
    if (director_) director_->Spawned(ticket, unit_id);
}

void RunController::DirectorSpawnFailed(std::uint64_t ticket, bool counted) {
    if (director_) director_->SpawnFailed(ticket, counted);
}

bool RunController::DirectorRetireMissing(const std::string& unit_id) {
    return run_.active && run_.phase == Phase::ArenaActive && director_ && director_->RetireMissing(unit_id);
}

int RunController::DirectorGiveUp(double now, std::string_view why) {
    if (!run_.active || run_.phase != Phase::ArenaActive || !director_ || ArenaTimeLeft(now).has_value()) return 0;
    ArenaMetrics* a = CurrentArena();
    if (a == nullptr) return 0;
    const int off = std::min(director_->GiveUp(), std::max(0, a->budget - a->budget_kills));
    if (off <= 0) return 0;
    a->budget_kills += off;
    a->written_off += off;
    Event e = MakeEvent(EventType::Rescue);
    e.Add("net", "spawn_give_up").Add("why", why).Add("time", now).Add("written_off", off)
        .Add("remaining", RemainingEnemies()).Add("budget", a->budget);
    Emit(std::move(e));
    return off;
}

void RunController::RecordRescue(std::string_view net, std::string_view why, double now) const {
    Event e = MakeEvent(EventType::Rescue);
    if (!run_.active && last_summary_) e.run_id = last_summary_->run_id;
    e.Add("net", net).Add("why", why).Add("time", now);
    if (run_.active) e.Add("phase", PhaseName(run_.phase));
    Emit(std::move(e));
}

void RunController::DirectorClassUnavailable(const std::string& unit_class) {
    if (director_) director_->Unavailable(unit_class);
}

std::optional<std::array<double, 3>> RunController::DirectorRelocate(const std::string& unit_id,
                                                                     const std::optional<std::array<double, 3>>& player,
                                                                     const Director::PointFilter& accept, bool nearest) {
    if (!director_ || run_.phase != Phase::ArenaActive) return std::nullopt;
    return director_->Relocate(unit_id, player, accept, nearest);
}

Result<ChestReward> RunController::OpenChest(double now, std::optional<std::string> held_weapon) {
    constexpr std::string_view op = "open_chest";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::ArenaActive) return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    const EconomyConfig& eco = content_->economy();
    Rng& rng = streams_->loot;
    ChestReward out;
    const SkinBuild& build = run_.character.build;
    if (eco.keys.enabled && !build.chest_keys_exempt) {
        if (run_.keys <= 0) {  // stays shut; the adapter puts the chest back
            out.locked = true;
            Event e = MakeEvent(EventType::ChestOpened);
            e.Add("locked", true).Add("keys", run_.keys).Add("now", now);
            Emit(std::move(e));
            return out;
        }
        --run_.keys;
        out.key_used = true;
    }
    out.number = ++run_.chests_opened;
    const int arena = std::max(1, run_.arena_index);
    std::int64_t supplies = eco.chests.supplies_base + eco.chests.supplies_per_arena * (arena - 1);

    const OfferContext ctx = MakeOfferContext(0.0);
    // Sometimes a chest refines the gun in hand one tier (the rarity remake): on top of the rest.
    const double chest_refine = RefineChance(eco.refine, eco.refine.chest_chance, PacingArenas());
    if (eco.refine.enabled && chest_refine > 0.0 && rng.NextDouble() < chest_refine) {
        if (const WeaponInstance* target = RefineTarget(held_weapon)) {
            const WeaponInstance refined = RefineWeapon(rng, *content_, caps_, *target, BuildElements(target->base_id));
            const std::string id = target->instance_id;
            if (ApplyRefine(id, refined, "chest").ok()) {
                out.refined_instance_id = id;
                const WeaponBaseDef* base = content_->FindWeapon(refined.base_id);
                out.refined_name = base != nullptr ? base->name : refined.base_id;
                out.refined_rarity = std::string(RarityName(refined.rarity));
            }
        }
    }
    // A carried charm's chest (the Fidelity Card): every n-th chest opened while it is carried holds a weapon
    // of at least its rarity.
    std::optional<Rarity> charm_rarity;
    for (const CharmDef* c : CarriedCharmDefs()) {
        if (c->chest_weapon_every <= 0) continue;
        if (++run_.charm_chests % c->chest_weapon_every == 0) {
            charm_rarity = ParseRarity(c->chest_weapon_rarity).value_or(Rarity::Common);
            out.charm = c->name;
        }
        break;
    }
    const double roll = rng.NextDouble();
    bool placed = false;
    // A build whose drops are one item (Safari Chris: mines) gets that item from every chest.
    if (build.drops_as >= 0 && !StopKeepsItemOut(build.drops_as)) {
        for (const EquipmentDef& e : content_->loadouts().equipment) {
            if (e.game_item != build.drops_as) continue;
            if (GrantItem(e.id, e.bundle, "chest").ok()) {
                out.item_id = e.id;
                out.item_name = e.name;
                out.item_count = e.bundle;
            }
            placed = true;
            break;
        }
    }
    if (!placed && (charm_rarity || roll < eco.chests.weapon_chance)) {
        std::vector<const WeaponBaseDef*> bases = OfferableWeapons(ctx);
        std::erase_if(bases, [this, &ctx](const WeaponBaseDef* b) {
            return !UsableWeapon(ctx, *b) || OwnsBase(ctx, b->id);
        });
        if (!bases.empty()) {
            const WeaponBaseDef* base = bases[rng.Index(bases.size())];
            Rarity rarity = RollRarity(rng, ShiftRarityWeights(eco.rewards.rarity_weights, ctx.rarity_shift));
            if (charm_rarity && static_cast<int>(rarity) < static_cast<int>(*charm_rarity)) rarity = *charm_rarity;
            WeaponInstance w = GenerateWeapon(rng, *content_, caps_, base->id, rarity, NextInstanceId(), BuildElements(base->id));
            if (PlaceWeaponItem(w, "chest").ok()) {
                out.weapon_rarity = std::string(RarityName(w.rarity));
                GrantWeapon(w, "chest");
                out.weapon_id = base->id;
                out.weapon_name = base->name;
                placed = true;
            }
        }
    }
    if (!placed && roll < eco.chests.weapon_chance + eco.chests.item_chance) {
        std::vector<const EquipmentDef*> items = OfferableItems(ctx);
        // The Quartermaster's Bet: its arena's chests hold no ammo (nor herbs on Double or nothing).
        std::erase_if(items, [this](const EquipmentDef* e) { return StopKeepsItemOut(e->game_item); });
        if (!items.empty()) {
            const EquipmentDef* e = items[PickItem(rng, ctx, items)];
            if (GrantItem(e->id, e->bundle, "chest").ok()) {
                out.item_id = e->id;
                out.item_name = e->name;
                out.item_count = e->bundle;
                placed = true;
            } else {
                // No room: what selling it pays (half its shop price, The Merchant's share; the price is the bundle's,
                // and paying it times the bundle made a chest of 30 rounds worth 360 supplies).
                supplies += SalePart(static_cast<double>(e->price), SaleShare());
            }
        }
    }
    if (supplies > 0 && CreditTeam(ArenaTx(run_.arena_index, "chest" + std::to_string(out.number)), supplies, "chest")) {
        out.supplies = supplies;
    }
    Event e = MakeEvent(EventType::ChestOpened);
    e.Add("number", out.number).Add("supplies", out.supplies).Add("now", now);
    if (out.key_used) e.Add("key_used", true).Add("keys", run_.keys);
    if (!out.item_id.empty()) e.Add("item", out.item_id).Add("count", out.item_count);
    if (!out.weapon_id.empty()) e.Add("weapon", out.weapon_id);
    if (!out.refined_instance_id.empty()) e.Add("refined", out.refined_instance_id).Add("refined_rarity", out.refined_rarity);
    if (!out.charm.empty()) e.Add("charm", out.charm);
    Emit(std::move(e));
    return out;
}

bool RunController::CreditChestOverflow(int chestNumber, std::int64_t amount) {
    if (!run_.active || chestNumber <= 0 || chestNumber > run_.chests_opened || amount <= 0 ||
        amount > INT64_MAX - run_.supplies.balance() || amount > INT64_MAX - run_.supplies_earned) return false;
    // With own wallets the opener's: the item that had no room was theirs (an online gun sold pays its seller alone).
    return CreditSupplies("chest_overflow:" + std::to_string(chestNumber), amount, "chest", false);
}

Status RunController::SwapStartingWeapon(std::string_view base_id, bool own_stays) {
    if (!run_.active) return Status::Error(ErrorCode::NoActiveRun, "no active run");
    const WeaponBaseDef* base = content_->FindWeapon(base_id);
    if (base == nullptr) return Status::Error(ErrorCode::UnknownId, "unknown weapon '" + std::string(base_id) + "'");
    if (run_.loadout.weapon_id == base->id) {
        SettleStartingGuns(own_stays);  // the hands hold the rolled gun (most costumes' pistol): the perks' guns still settle
        return Status::Success();
    }
    const std::string previous = run_.loadout.weapon_id;
    // The plain one: a unique beside it stays (GunsBesideBase).
    std::erase_if(run_.weapons, [&previous](const WeaponInstance& w) { return w.base_id == previous && w.named_id.empty(); });
    run_.loadout.weapon_id = base->id;
    // A gun the run already holds (a skin build's rolled starting gun) keeps its instance.
    const bool held = std::any_of(run_.weapons.begin(), run_.weapons.end(),
                                  [base](const WeaponInstance& w) { return w.base_id == base->id; });
    if (!held) GrantWeapon(MakeStartingWeapon(base->id, NextInstanceId()), "starting_weapon");
    Event e = MakeEvent(EventType::PerkAcquired, EventLevel::Debug);
    e.Add("starting_weapon", base->id).Add("replaced", previous);
    Emit(std::move(e));
    SettleStartingGuns(own_stays);
    return Status::Success();
}

// The Perk Workshop (2026-11-24, the user on Rapid Response: "Check all the weapon perks so the character doesn't
// start with 2 weapons of the same type and tweak them accordingly, if the character is an expert on that weapon
// type, then take the normal weapon and give a way better version of the weapon you are giving to them"): a supply
// perk's gun of the starting gun's kind takes its place, rare, or epic when the build's damage favours that kind
// (category_damage above 0). Its own gun (Sheva's VZ61 and Close Support's) only becomes the better one.
void RunController::SettleStartingGuns(bool own_stays) {
    run_.starting_gun_replaced_by.clear();
    const WeaponBaseDef* start = content_->FindWeapon(run_.loadout.weapon_id);
    if (start == nullptr) return;
    const SkinBuild& build = run_.character.build;
    for (const auto& [perk_id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(perk_id);
        if (def == nullptr || def->category != PerkCategory::Supply) continue;
        // The gun the perk really gives (GrantPerk, rm/supply_gifts.h): S.T.A.R.S. Wesker's Lightning Hawk for Hand Cannon,
        // never a gun the build cannot hold in the starting gun's place.
        const SupplyGifts gifts = SupplyGiftsFor(*content_, *def, build, run_.skin_id, stacks);
        for (const SupplyGift& gift : gifts.nothing ? std::vector<SupplyGift>{} : gifts.items) {
            const WeaponBaseDef* gun = gift.gun;
            if (gun == nullptr) continue;
            const auto held = std::find_if(run_.weapons.begin(), run_.weapons.end(), [gun](const WeaponInstance& w) { return w.base_id == gun->id; });
            // Of another kind than the starting gun, the build's own gun that is the perk's too only becomes the better one, the
            // starting gun staying (MrPatriot, 2026-12-08: "Both S.T.A.R.S. and RE4 Weskers are given no magnum": RE4 Wesker's
            // rare Lightning Hawk was Hand Cannon's gun as well, so the perk gave him 6 rounds alone).
            const bool sameKind = !own_stays && gun->category == start->category;
            const bool ownGun = held != run_.weapons.end() && held->named_id.empty() &&
                                (build.starting_weapon == gun->id ||
                                 std::find(build.more_starting_weapons.begin(), build.more_starting_weapons.end(), gun->id) !=
                                     build.more_starting_weapons.end());
            if (!sameKind && !ownGun) continue;
            const bool expert = FavouredKind(build, *gun);
            const Rarity rarity = expert ? Rarity::Epic : Rarity::Rare;
            if (held != run_.weapons.end() && static_cast<int>(held->rarity) >= static_cast<int>(rarity)) return;
            WeaponInstance better = GenerateWeapon(streams_->loot, *content_, caps_, gun->id, rarity,
                                                   held != run_.weapons.end() ? held->instance_id : NextInstanceId(), BuildElements(gun->id));
            if (held != run_.weapons.end()) better.level = std::max(better.level, held->level);  // never worse
            const bool replaces = sameKind && gun->id != start->id;
            if (replaces) {
                std::erase_if(run_.weapons, [start](const WeaponInstance& w) { return w.base_id == start->id; });
                run_.loadout.weapon_id = gun->id;
                run_.starting_gun_replaced_by = gun->id;
            }
            Event e = MakeEvent(EventType::PerkTriggered);
            e.Add("source", def->id).Add("trigger", sameKind ? "starting_gun" : "own_gun").Add("weapon", gun->id).Add("rarity", RarityName(rarity))
                .Add("expert", expert).Add("replaced", replaces ? start->id : std::string());
            Emit(std::move(e));
            GrantWeapon(std::move(better), def->id);
            return;  // one gun of each kind
        }
    }
}

// ---- Charms (CharmDef) ----------------------------------------------------------------------

std::vector<const CharmDef*> RunController::CarriedCharmDefs() const {
    std::vector<const CharmDef*> out;
    if (!run_.active) return out;
    for (const CharmDef& c : run_.character.build.charms) {
        if (std::find(run_.carried_charms.begin(), run_.carried_charms.end(), c.id) != run_.carried_charms.end()) out.push_back(&c);
    }
    return out;
}

void RunController::SetCarriedCharms(std::vector<std::string> ids) {
    if (!run_.active) return;
    std::sort(ids.begin(), ids.end());
    if (ids == run_.carried_charms) return;
    std::string list;
    for (const std::string& id : ids) list += (list.empty() ? "" : ",") + id;
    Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
    e.Add("source", "charm").Add("trigger", "carried").Add("charms", list);
    Emit(std::move(e));
    run_.carried_charms = std::move(ids);
}

Status RunController::MirrorOnlineArena(int arena, bool active, double now) {
    constexpr std::string_view op = "mirror_online_arena";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (store_ != nullptr) return Fail(op, ErrorCode::NotEligible, "only an online shadow run mirrors the host's arena");
    if (arena < 1) return Fail(op, ErrorCode::InvalidArgument, "arena " + std::to_string(arena));
    // Its arena over (or another begun): a transformation ends with it, as CompleteArena's does.
    if (now >= 0.0 && std::isfinite(now) && (!active || arena != run_.arena_index)) {
        EndTransformation(now);
        EndSurge(now);
    }
    // An arena begun: its "charges" specials full, as BeginArena's are.
    const bool begun = active && (run_.phase != Phase::ArenaActive || arena != run_.arena_index);
    run_.arena_index = arena;
    run_.phase = active ? Phase::ArenaActive : Phase::RouteSelection;
    if (begun) {
        run_.basket_stacks = 0;
        run_.survivor_used = false;
        run_.lady_death_until = -1.0;
        RefillTimedCharges();
        StampCurses();
    }
    return Status::Success();
}

void RunController::RefillTimedCharges() {
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        const SkillCharge c = MoveCharge(slot);
        if (c.kind != "charges") continue;
        SpecialUse& u = run_.specials[static_cast<std::size_t>(slot)];
        u.charges = c.Most();
        u.charge_at = -1.0;
    }
}

int RunController::FeedSpecials(double now, int kills) {
    if (!run_.active || run_.phase != Phase::ArenaActive || kills <= 0 || !std::isfinite(now)) return 0;
    kills = std::min(kills, 50);
    KillEvent k;
    k.now = now;
    k.by_player = true;
    // The character skill keeps the host's count (MirrorSkill), but an own special's (Claire's charge, Krauser's arm) is this
    // machine's alone: the host never hears its uses, so its kills come here.
    for (int i = 0; i < kills; ++i) ChargeSkillsOnKill(k, !SkillIsOwnSpecial());
    // Claire's Harvardville (special_refund_per_kill): her charge that much sooner a kill, as OnEnemyKilled counts it (online
    // the guest's own clock for it is this run's; its kills are the host's; 2026-12-21).
    if (const double refund = run_.character.build.special_refund_per_kill; refund > 0.0 && run_.character.build.special.Any())
        RefundSpecialClock(refund * kills);
    return kills;
}

void RunController::EndTransformation(double now) {
    if (run_.transformed_until > now) {
        // Its own untouchability goes with it; its cooldown runs from now.
        if (run_.invulnerable_until <= run_.transformed_until + 1e-9) run_.invulnerable_until = std::min(run_.invulnerable_until, now);
        run_.transform_use.ready_at = std::min(run_.transform_use.ready_at, now + run_.transform_use.cooldown);
        run_.transformed_until = now;
    }
    run_.stacks_held_until = std::min(run_.stacks_held_until, now);
    run_.transform_started_at = -1.0;
}

void RunController::EndSurge(double now) {
    if (run_.surge_until < 0.0) return;
    // Its no-flinch goes with it (another move's, longer, stays).
    if (run_.no_reaction_until > now && std::abs(run_.no_reaction_until - run_.surge_until) < 1e-6) run_.no_reaction_until = now;
    run_.surge_until = run_.surge_most_until = -1.0;
}

void RunController::MirrorTransformation(int stacks, double until, double started) {
    if (!run_.active) return;
    run_.charm_stacks = std::clamp(stacks, 0, 1000);
    run_.stacks_held_until = until;
    if (started >= 0.0) run_.transform_started_at = started;
}

double RunController::FeedTransformation(double now, int kills) {
    const CharmDef* c = TransformCharm();
    if (c == nullptr || kills <= 0 || !(c->transform.kill_seconds > 0.0) || run_.transform_started_at < 0.0) return 0.0;
    const CharmTransform& t = c->transform;
    const bool own = Transformed(now);
    const bool mirrored = !own && run_.active && now < run_.stacks_held_until;
    if (!own && !mirrored) return 0.0;
    double& until = own ? run_.transformed_until : run_.stacks_held_until;
    // Nothing once its end has begun (END IT's, or its last seconds: the adapter plays the mass folding in then).
    if (until - now <= t.EndingSeconds() + 1e-9) return 0.0;
    const double longest = std::max(t.longest_seconds, t.special.duration_seconds);
    const double room = run_.transform_started_at + longest - until;
    const double added = std::clamp(kills * t.kill_seconds, 0.0, std::max(0.0, room));
    if (added <= 0.0) return 0.0;
    const double before = until;
    until += added;
    if (own) {
        // Still untouchable to its new end, its cooldown from it.
        if (run_.invulnerable_until >= before - 1e-9) run_.invulnerable_until = std::max(run_.invulnerable_until, until);
        run_.transform_use.ready_at = until + run_.transform_use.cooldown;
    }
    Event e = MakeEvent(EventType::PerkTriggered, EventLevel::Debug);
    e.Add("source", "charm").Add("trigger", "transform_fed").Add("kills", kills).Add("added", added).Add("left", until - now)
        .Add("mirrored", mirrored).Add("now", now);
    Emit(std::move(e));
    return added;
}

double RunController::FormDamageScale() const {
    const CharmDef* c = TransformCharm();
    if (c == nullptr || !c->transform.damage_grows) return 1.0;
    const EconomyConfig& eco = content_->economy();
    return 1.0 + eco.ladder.toughness_per_arena * eco.ladder.Steps(run_.arena_index);
}

void RunController::MirrorCharmStacks(int stacks) {
    if (run_.active && store_ == nullptr) run_.charm_stacks = std::clamp(stacks, 0, 1000);
}

bool RunController::CharmCarried(std::string_view id) const {
    return run_.active && std::find(run_.carried_charms.begin(), run_.carried_charms.end(), id) != run_.carried_charms.end();
}

RunStats RunController::CharmStats() const {
    RunStats out;
    if (run_.charm_stacks <= 0) return out;
    for (const CharmDef* c : CarriedCharmDefs()) {
        for (const auto& [stat, amount] : c->kill_stack_stats) {
            if (double* field = out.Field(stat)) *field += amount * std::min(run_.charm_stacks, c->kill_stack_max);
        }
    }
    return out;
}

bool RunController::BreaksGrabs() const {
    if (!run_.active) return false;
    if (run_.character.build.break_grabs) return true;
    const auto charms = CarriedCharmDefs();
    return std::any_of(charms.begin(), charms.end(), [](const CharmDef* c) { return c->breaks_grabs; });
}

void RunController::GrantSureCrits(int count, double mult) {
    if (!run_.active || count <= 0) return;
    run_.sure_crits = std::min(run_.sure_crits + count, 20);
    if (mult > 0.0) run_.sure_crit_mult = std::max(run_.sure_crit_mult, mult);
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "build").Add("trigger", "sure_crits").Add("count", count).Add("left", run_.sure_crits);
    if (mult > 0.0) e.Add("mult", mult);
    Emit(std::move(e));
}

const CharmDef* RunController::TransformCharm() const {
    if (!run_.active) return nullptr;
    for (const CharmDef& c : run_.character.build.charms) {
        if (c.transform.Any() && c.transform.skin == run_.skin_id) return &c;
    }
    return nullptr;
}

bool RunController::TransformReady(double now) const {
    const CharmDef* c = TransformCharm();
    return c != nullptr && run_.phase == Phase::ArenaActive && !Transformed(now) && CharmCarried(c->id) &&
           run_.charm_stacks >= c->TransformStacks() && now >= run_.transform_use.ready_at;
}

bool RunController::Transformed(double now) const {
    return run_.active && run_.phase == Phase::ArenaActive && now < run_.transformed_until;
}

double RunController::TransformedLeft(double now) const { return Transformed(now) ? run_.transformed_until - now : 0.0; }

const SkinSpecial& RunController::ActiveSpecial(double now, int slot) const {
    static const SkinSpecial kNone;
    const SkinSpecial& own = run_.character.build.Special(slot);
    const CharmDef* c = TransformCharm();
    if (c == nullptr) return own;
    if (Transformed(now)) {
        // Its own moves on every button (2026-11-30), none on a button without one; else its attack on the other button.
        if (!c->transform.moves.empty()) {
            const FormMove* m = c->transform.MoveOn(slot);
            return m != nullptr ? m->move : kNone;
        }
        return slot != c->transform.slot && c->transform.attack.Any() ? c->transform.attack : own;
    }
    if (slot != c->transform.slot) return own;
    // A button of its own (the build has no special there) shows it while it is not ready; a shared one once it is.
    return !own.Any() || TransformReady(now) ? c->transform.special : own;
}

std::vector<std::int64_t> RunController::RestockWeaponItems() const {
    std::vector<std::int64_t> out;
    if (!run_.active) return out;
    for (const WeaponInstance& w : run_.weapons) {
        const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
        if (base != nullptr && base->restocks && base->game_item >= 0) out.push_back(base->game_item);
    }
    return out;
}

std::vector<ElementChoice> RunController::PendingElementChoices() const {
    std::vector<ElementChoice> out;
    if (!run_.active) return out;
    for (const WeaponInstance& w : run_.weapons) {
        if (w.element_offer.empty() || !w.elements.empty()) continue;
        ElementChoice c;
        c.instance_id = w.instance_id;
        c.base_id = w.base_id;
        c.rarity = w.rarity;
        c.evolved = w.element_evolved;
        c.offer = w.element_offer;
        out.push_back(std::move(c));
    }
    return out;
}

Status RunController::ChooseElement(std::string_view instance_id, int option) {
    constexpr const char* op = "choose_element";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(),
                                 [instance_id](const WeaponInstance& w) { return w.instance_id == instance_id; });
    if (it == run_.weapons.end()) return Fail(op, ErrorCode::UnknownId, "no gun " + std::string(instance_id));
    if (it->element_offer.empty() || !it->elements.empty()) return Fail(op, ErrorCode::NotEligible, "that gun has no element to choose");
    std::optional<Element> chosen;
    if (option >= 0) {
        if (option >= static_cast<int>(it->element_offer.size())) return Fail(op, ErrorCode::InvalidIndex, "no such element offered");
        chosen = it->element_offer[static_cast<std::size_t>(option)];
    } else {
        // Random: any element but the build's, each as likely (the rare ones too).
        const std::vector<Element> exclude = BuildElements(it->base_id);
        std::vector<Element> pool;
        for (const ElementDef& e : content_->elements()) {
            if (std::find(exclude.begin(), exclude.end(), e.element) == exclude.end()) pool.push_back(e.element);
        }
        if (pool.empty()) return Fail(op, ErrorCode::NotEligible, "no element to draw");
        chosen = pool[streams_->reward.Index(pool.size())];
    }
    it->elements = {*chosen};
    it->element_offer.clear();
    Event e = MakeEvent(EventType::WeaponRefined);
    e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("source", "element_choice")
        .Add("element", ElementName(*chosen)).Add("random", option < 0).Add("evolved", it->element_evolved);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::TesterSetElement(std::string_view base_id, std::optional<Element> element, bool evolved) {
    constexpr const char* op = "tester_set_element";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!run_.character.tester_only) return Fail(op, ErrorCode::NotEligible, "only the tester picks elements");
    const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(), [base_id](const WeaponInstance& w) { return w.base_id == base_id; });
    if (it == run_.weapons.end()) return Fail(op, ErrorCode::UnknownId, "the run has no " + std::string(base_id));
    it->elements.clear();
    if (element) it->elements.push_back(*element);
    it->element_evolved = element.has_value() && evolved;
    it->element_offer.clear();
    Event e = MakeEvent(EventType::WeaponRefined);
    e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("source", "tester")
        .Add("element", element ? std::string(ElementName(*element)) : std::string("none")).Add("evolved", it->element_evolved);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::TesterSetWeapon(std::string_view base_id, std::string_view named_id) {
    constexpr const char* op = "tester_set_weapon";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (!run_.character.tester_only) return Fail(op, ErrorCode::NotEligible, "only the tester picks its gun");
    const WeaponBaseDef* def = content_->FindWeapon(base_id);
    if (def == nullptr || def->game_item < 0) return Fail(op, ErrorCode::UnknownId, "no game weapon '" + std::string(base_id) + "'");
    const NamedWeaponDef* named = named_id.empty() ? nullptr : content_->FindNamedWeapon(named_id);
    if (!named_id.empty() && (named == nullptr || named->base != base_id)) {
        return Fail(op, ErrorCode::UnknownId, "no named gun '" + std::string(named_id) + "' on " + std::string(base_id));
    }
    // The run's own of that gun when it is the one asked for (the named one, or a plain one); else a new one.
    const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(),
                                 [base_id, named_id](const WeaponInstance& w) { return w.base_id == base_id && w.named_id == named_id; });
    WeaponInstance gun;
    if (it != run_.weapons.end()) {
        gun = *it;
    } else if (named != nullptr) {
        Rng rng = Rng::Derive(run_.seed, "tester_named_" + std::string(named_id));
        gun = MakeNamedWeapon(rng, *content_, caps_, *named, NextInstanceId());
    } else {
        gun = MakeStartingWeapon(std::string(base_id), NextInstanceId());
    }
    std::vector<std::string> dropped;
    for (const WeaponInstance& w : run_.weapons) {
        if (w.instance_id != gun.instance_id) dropped.push_back(w.base_id);
    }
    run_.weapons = {gun};
    Event e = MakeEvent(EventType::PerkAcquired, EventLevel::Debug);
    e.Add("weapon_instance", gun.instance_id).Add("weapon", gun.base_id).Add("rarity", RarityName(gun.rarity))
        .Add("level", gun.level).Add("dropped", dropped.size()).Add("source", "tester");
    if (!gun.named_id.empty()) e.Add("named", gun.named_id);
    Emit(std::move(e));
    return Status::Success();
}

Status RunController::DevSetWeaponLevel(std::string_view base_id, int level) {
    constexpr const char* op = "dev_set_weapon_level";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    const auto it = std::find_if(run_.weapons.begin(), run_.weapons.end(), [base_id](const WeaponInstance& w) { return w.base_id == base_id; });
    if (it == run_.weapons.end()) return Fail(op, ErrorCode::UnknownId, "the run has no " + std::string(base_id));
    const int max = std::max(1, content_->economy().upgrades.max_level);
    if (level < 1 || level > max) return Fail(op, ErrorCode::InvalidArgument, "level " + std::to_string(level) + " is not 1 to " + std::to_string(max));
    const int before = it->level;
    it->level = level;
    Event e = MakeEvent(EventType::PerkAcquired, EventLevel::Debug);
    e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("from_level", before).Add("to_level", level).Add("source", "dev_level");
    Emit(std::move(e));
    return Status::Success();
}

int StartAtGunLevel(const EconomyConfig& economy) { return std::max(1, economy.upgrades.max_level); }

std::int64_t StartAtNaira(const EconomyConfig& economy, int seats) {
    return (std::max<std::int64_t>(0, economy.shop.weapon_reference_price) + std::max<std::int64_t>(0, economy.shop.heal_price)) *
           std::max(1, seats);
}

Status RunController::ReadyStartAtGuns() {
    constexpr const char* op = "ready_start_at_guns";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_start_at_ <= 0) return Fail(op, ErrorCode::NotEligible, "the run began at its first arena");
    const int level = StartAtGunLevel(content_->economy());
    const Rarity top = MaxRefineRarity();
    for (WeaponInstance& w : run_.weapons) {
        while (RarityIndex(w.rarity) < RarityIndex(top)) {
            const auto was = RarityIndex(w.rarity);
            w = RefineWeapon(streams_->loot, *content_, caps_, w, BuildElements(w.base_id));
            if (RarityIndex(w.rarity) <= was) break;
        }
        // A refine to Epic asks for its element between arenas; a test's gun has it drawn.
        if (w.elements.empty() && !w.element_offer.empty()) w.elements = {w.element_offer[streams_->loot.Index(w.element_offer.size())]};
        w.element_offer.clear();
        w.level = std::max(w.level, level);
    }
    return Status::Success();
}

Status RunController::StartAtArena(int arena, int stage, bool nightmare) {
    constexpr std::string_view op = "start_at_arena";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase != Phase::Idle || run_.arena_index != 0 || !run_.arenas.empty())
        return Fail(op, ErrorCode::WrongPhase, "a run opens at a later arena before its first arena begins");
    auto& layers = run_.run_map.layers;
    if (arena < 2 || arena > run_.arena_count || static_cast<std::size_t>(arena) > layers.size())
        return Fail(op, ErrorCode::InvalidArgument, "arena " + std::to_string(arena) + " is not in this run of " +
                                                        std::to_string(run_.arena_count));
    if (nightmare && !run_.nightmares) return Fail(op, ErrorCode::InvalidArgument, "this run has no Nightmare bosses");
    const EconomyConfig& eco = content_->economy();
    auto& nodes = layers[static_cast<std::size_t>(arena - 1)];
    // With Nightmares, the node of the kind asked for: the boss as it is, or its Nightmare.
    const auto kind = [&](const RunMapNode& n) { return !run_.nightmares || n.nightmare.empty() != nightmare; };
    auto node = std::find_if(nodes.begin(), nodes.end(), [&](const RunMapNode& n) { return n.map_key == stage && !n.stop && kind(n); });
    // NIGHTMARE online (2026-12-23): the layer's offer drew two of its length's bosses (BossOfferAt), maybe not this one: its
    // node of that kind is made this boss, a Nightmare's traits drawn as MarkNightmares draws them. Only a boss of that arena's
    // length an online run may fight (BossAllowed).
    const MapDef* bossMap = content_->FindMapByStage(stage);
    const auto* arenaTier = eco.ladder.enabled ? eco.ladder.TierAt(run_.length_id, arena) : nullptr;
    const std::vector<int> tierBosses = arenaTier != nullptr ? NightmarePool(*arenaTier) : std::vector<int>{};
    const bool ofTier = bossMap != nullptr && bossMap->boss && BossAllowed(stage) &&
                        std::find(tierBosses.begin(), tierBosses.end(), stage) != tierBosses.end();
    if (node == nodes.end() && run_.nightmares && ofTier) {
        node = std::find_if(nodes.begin(), nodes.end(), [&](const RunMapNode& n) {
            const MapDef* m = content_->FindMapByStage(n.map_key);
            return !n.stop && m != nullptr && m->boss && kind(n);
        });
        if (node != nodes.end()) {
            node->map_key = stage;
            node->nightmare.clear();
            if (nightmare) {
                Rng rng = Rng::Derive(run_.seed, "nightmare_" + std::to_string(arena));
                node->nightmare = nightmare::DrawTraits(eco.nightmare, rng, bossMap->boss->unit_class, false);
            }
        }
    }
    if (node == nodes.end())
        return Fail(op, ErrorCode::InvalidEncounter, "arena " + std::to_string(arena) + " has no stage " + std::to_string(stage) +
                                                         (nightmare ? " as a Nightmare" : ""));
    const RouteDef* route = content_->FindRoute(node->route_id);
    if (route == nullptr || !route->enabled) return Fail(op, ErrorCode::InvalidEncounter, "the arena's route is not playable");
    // Each shorter length's boss, beaten for the plan (its hard one: the finale's needs_hard).
    std::string beaten;
    if (eco.ladder.enabled) {
        for (const auto* tier : eco.ladder.BossTiers(run_.length_id)) {
            if (tier->arenas >= arena) continue;
            const std::string key = tier->id + ":hard";
            if (std::find(run_.ladder_beaten.begin(), run_.ladder_beaten.end(), key) == run_.ladder_beaten.end()) run_.ladder_beaten.push_back(key);
            beaten += (beaten.empty() ? "" : " ") + key;
        }
    }
    run_.arena_index = arena - 1;
    run_.map_layer = arena - 1;
    run_.map_node = static_cast<int>(node - nodes.begin());
    run_.route_id = route->id;
    run_.route_chosen = true;
    run_.phase = Phase::RouteSelection;
    // Its loadout: a rocket launcher for each seat without one, every gun fully upgraded and refined.
    run_start_at_ = arena;
    const int level = StartAtGunLevel(eco);
    ForEachSeat([&](int) {
        const WeaponBaseDef* launcher = content_->FindWeapon(kStartAtLauncher);
        const bool held = std::any_of(run_.weapons.begin(), run_.weapons.end(), [](const WeaponInstance& w) { return w.base_id == kStartAtLauncher; });
        if (launcher != nullptr && launcher->game_item >= 0 && !held && WeaponIdMode() && caps_.Has(cap::kInventory)) {
            WeaponInstance w = MakeStartingWeapon(launcher->id, NextInstanceId());
            run_.item_grants.push_back(ItemGrant{launcher->game_item, 1, std::string(kStartAtSource), w.instance_id});
            GrantWeapon(std::move(w), kStartAtSource);
        }
        (void)ReadyStartAtGuns();
    });
    const std::int64_t naira = StartAtNaira(eco, SeatCount());
    const bool paid = naira > 0 && CreditTeam("start_at", naira, "start_at", false);
    MarkDeveloperRun();  // a test's run: it posts nothing
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "start_at").Add("trigger", "start_at").Add("arena", arena).Add("map", stage).Add("route", route->id)
        .Add("gun_level", level).Add("naira", paid ? naira : 0).Add("beaten", beaten);
    if (!node->nightmare.empty()) {
        std::string traits;
        for (const auto& t : node->nightmare) traits += (traits.empty() ? "" : ",") + t;
        e.Add("nightmare", traits);
    }
    Emit(std::move(e));
    return Status::Success();
}

std::int64_t RunController::SaleValue(std::int64_t game_item, std::int64_t count) const {
    if (game_item == 0x013E && run_.skin_id == "jill_fairytale") return 0;  // basket eggs stack with found eggs
    // A gun at the rarity the run holds it at (Common when it holds none).
    Rarity rarity = Rarity::Common;
    for (const WeaponBaseDef& base : content_->weapons()) {
        if (base.game_item != game_item) continue;
        for (const WeaponInstance& w : run_.weapons) {
            if (w.base_id == base.id) rarity = w.rarity;
        }
    }
    return ItemSaleValue(*content_, game_item, count, rarity, SaleShare());
}

// The shop's upgrade and refine offers for a gun that left the run (sold, lost): gone with it, never offered under its id.
void RunController::ForgetOffersFor(const std::string& instance_id) {
    const auto stale = [&instance_id](const ShopOffer& o) {
        return !o.purchased && (o.kind == ShopOfferKind::WeaponUpgrade || o.kind == ShopOfferKind::Refine ||
                                (o.kind == ShopOfferKind::Item && !o.price)) && o.target_instance_id == instance_id;
    };
    run_.shop_offers.erase(std::remove_if(run_.shop_offers.begin(), run_.shop_offers.end(), stale), run_.shop_offers.end());
}

Status RunController::DropWeapon(std::int64_t game_item, std::string_view reason, std::string_view instance_id) {
    if (!run_.active) return Fail("drop_weapon", ErrorCode::NoActiveRun, "no active run");
    const auto of_item = [this, game_item](const WeaponInstance& w) {
        const WeaponBaseDef* base = content_->FindWeapon(w.base_id);
        return base != nullptr && base->game_item == game_item;
    };
    // The gun named (a unique beside its base gun), else the item's plain gun, else its first.
    auto it = run_.weapons.end();
    if (!instance_id.empty()) {
        it = std::find_if(run_.weapons.begin(), run_.weapons.end(),
                          [&](const WeaponInstance& w) { return w.instance_id == instance_id && of_item(w); });
    }
    if (it == run_.weapons.end()) {
        it = std::find_if(run_.weapons.begin(), run_.weapons.end(), [&](const WeaponInstance& w) { return of_item(w) && w.named_id.empty(); });
    }
    if (it == run_.weapons.end()) it = std::find_if(run_.weapons.begin(), run_.weapons.end(), of_item);
    if (it == run_.weapons.end()) return Fail("drop_weapon", ErrorCode::UnknownId, "the run holds no gun " + std::to_string(game_item));
    Event e = MakeEvent(EventType::WeaponLost);
    e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("level", it->level).Add("reason", reason);
    Emit(std::move(e));
    const std::string gone = it->instance_id;
    run_.weapons.erase(it);
    ForgetOffersFor(gone);
    return Status::Success();
}

void RunController::PruneLostWeapons() {
    if (inventory_ == nullptr || !run_.active || !WeaponIdMode()) return;
    for (auto it = run_.weapons.begin(); it != run_.weapons.end();) {
        const WeaponBaseDef* base = content_->FindWeapon(it->base_id);
        const bool lost = base != nullptr && base->game_item >= 0 && !base->restocks &&
                          inventory_->HoldsWeapon(*it, base->game_item, run_.active_seat) == std::optional<bool>(false);
        if (!lost) {
            ++it;
            continue;
        }
        Event e = MakeEvent(EventType::WeaponLost);
        e.Add("weapon", it->base_id).Add("weapon_instance", it->instance_id).Add("level", it->level).Add("reason", "not_held");
        Emit(std::move(e));
        const std::string gone = it->instance_id;
        it = run_.weapons.erase(it);
        ForgetOffersFor(gone);
    }
}

Status RunController::DevGrantWeapon(WeaponInstance weapon) {
    if (!run_.active) return Fail("dev_grant_weapon", ErrorCode::NoActiveRun, "no active run");
    if (content_->FindWeapon(weapon.base_id) == nullptr) {
        return Fail("dev_grant_weapon", ErrorCode::UnknownId, "unknown weapon '" + weapon.base_id + "'");
    }
    if (weapon.instance_id.empty()) weapon.instance_id = NextInstanceId();
    GrantWeapon(std::move(weapon), "dev");
    return Status::Success();
}

Status RunController::DevRefineWeapon(const std::optional<std::string>& base) {
    if (!run_.active) return Fail("dev_refine_weapon", ErrorCode::NoActiveRun, "no active run");
    const WeaponInstance* target = RefineTarget(base);
    if (target == nullptr) return Fail("dev_refine_weapon", ErrorCode::NotEligible, "no gun can go up a tier");
    const WeaponInstance refined = RefineWeapon(streams_->loot, *content_, caps_, *target, BuildElements(target->base_id));
    const Status s = ApplyRefine(target->instance_id, refined, "dev");
    return s.ok() ? s : Fail("dev_refine_weapon", ErrorCode::GrantFailed, s.message);
}

Status RunController::DevGrantSupplies(std::int64_t amount) {
    if (!run_.active) return Fail("dev_grant_supplies", ErrorCode::NoActiveRun, "no active run");
    if (amount <= 0) return Fail("dev_grant_supplies", ErrorCode::InvalidAmount, "amount must be positive");
    if (!CreditSupplies("dev:supplies:" + std::to_string(++dev_supply_grants_), amount, "dev", false)) {
        return Fail("dev_grant_supplies", ErrorCode::AlreadyApplied, "credit refused");
    }
    return Status::Success();
}

Status RunController::AdjustSupplies(std::int64_t delta, std::string_view reason) {
    constexpr std::string_view op = "adjust_supplies";
    if (!run_.active) return Fail(op, ErrorCode::NoActiveRun, "no active run");
    if (run_.phase == Phase::Idle || run_.phase == Phase::ArenaActive || run_.phase == Phase::RunComplete ||
        run_.phase == Phase::RunFailed) {
        return Fail(op, ErrorCode::WrongPhase, "phase is " + std::string(PhaseName(run_.phase)));
    }
    if (delta == 0) return Status::Success();
    const std::string tx = NextSupplyTx(reason);
    if (delta > 0) {
        if (!CreditSupplies(tx, delta, reason, false)) return Fail(op, ErrorCode::AlreadyApplied, "credit refused");
    } else if (DebitSupplies(tx, -delta, reason) != TxResult::Applied) {
        return Fail(op, ErrorCode::InsufficientFunds, "debit of " + std::to_string(-delta) + " refused");
    }
    return Status::Success();
}

void RunController::RecordDaily(RunSummary& s) {
    if (run_.daily_date.empty()) return;
    // The run's score: its arenas' scores (bonuses in) and the points of the arena it ended in.
    std::int64_t score = 0;
    for (const ArenaResult& a : run_.results) score += a.score;
    for (const ArenaMetrics& a : run_.arenas) {
        if (!a.completed) score += a.score;
    }
    s.daily_date = run_.daily_date;
    s.daily_score = score;
    s.daily_best_before = profile_.daily_best ? profile_.daily_best->score : 0;
    DailyRecord* record = nullptr;
    for (DailyRecord& r : profile_.daily) {
        if (r.date == run_.daily_date) record = &r;
    }
    if (record == nullptr) {  // its day trimmed away meanwhile (a run resumed long after it): kept again
        DailyRecord fresh;
        fresh.date = run_.daily_date;
        fresh.attempts = 1;
        profile_.daily.push_back(std::move(fresh));
        std::sort(profile_.daily.begin(), profile_.daily.end(), [](const DailyRecord& a, const DailyRecord& b) { return a.date < b.date; });
        for (DailyRecord& r : profile_.daily) {
            if (r.date == run_.daily_date) record = &r;
        }
    }
    s.daily_day_best_before = record->finished ? record->score : 0;
    if (!record->finished || score > record->score) {
        record->character_id = run_.character_id;
        record->skin_id = run_.skin_id;
        record->length_id = run_.length_id;
        record->score = score;
        record->arenas_cleared = s.arenas_cleared;
        record->arena_count = run_.arena_count;
        record->completed = s.completed;
        record->unranked = run_.unranked;  // the kept run's kind (UNRANKED: never on today's board)
    }
    record->finished = true;
    if (!profile_.daily_best || score > profile_.daily_best->score) profile_.daily_best = *record;
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "daily").Add("trigger", "daily_ended").Add("date", run_.daily_date).Add("score", score)
        .Add("day_best", record->score).Add("best", profile_.daily_best->score).Add("completed", s.completed);
    Emit(std::move(e));
}

void RunController::RecordStyle(RunSummary& s) {
    if (!run_.style) return;
    const EconomyConfig::Style& st = content_->economy().style;
    // The run's points: its stages' and those of the one it ended in; its par the same stages', each one not played at the
    // played ones' average (a run cut short never ranks high).
    std::int64_t points = 0;
    double par = 0.0;
    int played = 0;
    for (const ArenaResult& r : run_.results) {
        points += r.score;
        par += static_cast<double>(r.score_par);
        ++played;
    }
    for (const ArenaMetrics& a : run_.arenas) {
        if (a.completed) continue;
        points += a.score;
        par += static_cast<double>(a.style_par);
        ++played;
    }
    const int stages = std::max(1, run_.arena_count);
    if (played == 0) {
        par = static_cast<double>(style::Par(st, st.seconds, 1)) * stages;
    } else if (played < stages) {
        par += par / played * (stages - played);
    }
    const style::Grade grade = style::GradeOf(st, points, static_cast<std::int64_t>(std::llround(par)));
    s.style = true;
    s.style_points = points;
    s.style_par = grade.par;
    s.style_marks = grade.passed;
    s.style_best_before = profile_.style_best ? profile_.style_best->points : 0;
    ++profile_.style_runs;
    if (!profile_.style_best || points > profile_.style_best->points) {
        profile_.style_best = StyleRecord{run_.character_id, run_.skin_id, points, grade.passed, s.arenas_cleared, run_.arena_count, s.completed};
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "style").Add("trigger", "style_ended").Add("points", points).Add("par", grade.par)
        .Add("rank", score::MarkLetter(grade.passed)).Add("best", profile_.style_best->points).Add("completed", s.completed);
    Emit(std::move(e));
}

Result<RunSummary> RunController::EndRun() {
    constexpr std::string_view op = "end_run";
    if (!run_.active) {
        if (last_summary_) {
            RunSummary repeat = *last_summary_;
            repeat.already_banked = true;
            repeat.credits_banked = 0;
            return repeat;
        }
        return Fail(op, ErrorCode::NoActiveRun, "no run to end");
    }
    if (run_.phase != Phase::RunComplete && run_.phase != Phase::RunFailed) {
        return Fail(op, ErrorCode::WrongPhase, "run is still in progress (phase " + std::string(PhaseName(run_.phase)) + ")");
    }
    (void)ActivateSeat(0);  // the summary is the first player's; every seat's character counts below
    const EconomyConfig& eco = content_->economy();
    const bool completed = run_.phase == Phase::RunComplete;
    // A style run banks no Credits, nor the completion bonus (the user's pick: "Only a style rank").
    const std::int64_t amount =
        run_.style  ? 0
        : completed ? run_.credits_pending + RoundAmount(static_cast<double>(eco.credits.run_complete_bonus) * RunCreditsMult())
                    : static_cast<std::int64_t>(std::floor(static_cast<double>(run_.credits_pending) * eco.credits.death_rate));

    RunSummary s;
    s.run_id = run_.run_id;
    s.character_id = run_.character_id;
    s.seed = run_.seed;
    s.completed = completed;
    s.end_reason = run_.end_reason;
    s.arenas_cleared = static_cast<int>(run_.results.size());
    s.arena_count = run_.arena_count;
    for (const ArenaMetrics& a : run_.arenas) s.total_kills += a.player_kills;
    s.supplies_earned = run_.supplies_earned;
    s.supplies_spent = run_.supplies_spent;
    s.credits_pending = run_.credits_pending;
    s.arenas = run_.results;
    s.perks = run_.perks;
    s.skin_id = run_.skin_id;
    for (const ArenaMetrics& a : run_.arenas) s.time_seconds += std::max(0.0, a.end_time - a.start_time);
    s.previous_best_arena = static_cast<int>(profile_.stats.best_arena);
    if (const MapDef* map = content_->FindMapByStage(map_stage_)) s.final_arena = map->name;
    s.endless = EndlessRun();
    s.length_id = run_.length_id;
    s.ascension = run_.ascension;
    s.ascension_opened = run_.ascension_opened;
    // Every run's score, counted as a daily's and a style run's are (the online leaderboards, rm/receipt.h).
    for (const ArenaResult& a : run_.results) s.run_score += a.score;
    for (const ArenaMetrics& a : run_.arenas) {
        if (a.completed) continue;
        s.unfinished = true;
        s.unfinished_points += a.score;
        s.unfinished_kills += a.player_kills;
        s.unfinished_seconds += std::max(0.0, a.end_time - a.start_time);
    }
    s.run_score += s.unfinished_points;
    for (const ArenaMetrics& a : run_.arenas) {
        if (!a.completed && a.redone) s.unfinished_redone = true;
    }
    s.redos = run_.redos;
    s.save_mismatch = run_.save_mismatch;
    s.rules_changed = run_.rules_changed || !rules_changed_.empty();
    s.marks = run_.marks;
    s.enhanced_movement = run_.enhanced_movement || enhanced_movement_;
    s.unranked = run_.unranked;
    s.random_seats = run_.random_seats;
    RecordDaily(s);
    RecordStyle(s);
    // Its record for the boards (rm/receipt.h); one that may post waits in the profile's outbox, saved with it below.
    {
        const bool online = OnlineContext(0) != nullptr;
        const int players = online ? 2 : static_cast<int>(std::max<std::size_t>(1, run_.seats.size()));
        s.receipt = MakeReceipt(s, receipt_context_, players, online, run_developer_);
        for (ReceiptArena& a : s.receipt.arenas) {
            if (!a.map.empty() && !OurMapName(a.map)) a.map = "Fan map";
        }
        s.receipt_refusal = ReceiptRefusal(s.receipt);
        if (s.receipt_refusal.empty()) {
            auto& outbox = profile_.leaderboard_outbox;
            outbox.push_back(SerializeReceipt(s.receipt));
            if (outbox.size() > kOutboxMax) outbox.erase(outbox.begin(), outbox.end() - static_cast<std::ptrdiff_t>(kOutboxMax));
            s.receipt_queued = true;
        }
    }

    const TxResult r = BankRunCredits(profile_, run_.run_id, amount);
    s.already_banked = r == TxResult::AlreadyApplied;
    if (r == TxResult::Applied) {
        s.credits_banked = amount;
        // A free Credits crate (rm/crates.h; the Credits Shop and Crate workshop's qp-free, 2026-12-27): a Marathon won, and the
        // first daily of each week (played to its end, won or not). Never the unlocked package's.
        if (!receipt_context_.unlocked) {
            if (completed && !run_.style && run_.length_id == "marathon" && crates::GiveFree(profile_, crates::FreeReason::Marathon, run_.run_id))
                ++s.free_crates;
            if (!run_.daily_date.empty() && crates::GiveFree(profile_, crates::FreeReason::Week, crates::IsoWeek(run_.daily_date))) ++s.free_crates;
        }
        if (completed) {
            ++profile_.stats.runs_completed;
        } else {
            ++profile_.stats.runs_failed;
        }
        profile_.stats.best_arena = std::max<std::int64_t>(profile_.stats.best_arena, s.arenas_cleared);
        profile_.stats.total_kills += s.total_kills;
        profile_.stats.credits_earned += amount;
        if (completed) {
            StringSet counted;
            counted.insert(run_.character_id);
            ++profile_.stats.runs_completed_as[run_.character_id];
            for (std::size_t i = 1; i < run_.seats.size(); ++i) {
                if (counted.insert(run_.seats[i].character_id).second) ++profile_.stats.runs_completed_as[run_.seats[i].character_id];
            }
        }
        for (const ArenaResult& a : s.arenas) {
            if (!a.stop_id.empty() || a.cut) continue;  // a "?" stop's result or a cut arena is no arena cleared
            if (a.no_damage) ++profile_.stats.no_damage_arenas;
            if (a.rating == Rating::S) ++profile_.stats.s_rank_arenas;
        }
        Event c = MakeEvent(EventType::CurrencyChanged);
        c.Add("currency", "credits").Add("delta", amount).Add("balance", profile_.credits.balance())
            .Add("tx", BankTxId(run_.run_id)).Add("reason", completed ? "run_complete" : "run_failed");
        Emit(std::move(c));
    }
    profile_.active_run.reset();
    s.unlocked = EvaluateCharacterUnlocks();
    if (r == TxResult::Applied) {  // after the stats are banked and the characters opened (nothing of the run pending)
        ach_banked_ = true;
        AchievementRunEnd(s);
        ach_banked_ = false;
    }
    s.ladder_unlocks = LadderUnlocksFor(run_.bosses_beaten_new);
    if (run_.ascension_opened > 0) s.ladder_unlocks.push_back({LadderUnlock::Kind::Ascension, std::string(), 0, -1, run_.ascension_opened});
    (void)SaveProfile("end_run");

    Event e = MakeEvent(EventType::RunEnded);
    e.Add("completed", completed).Add("reason", run_.end_reason).Add("arenas_cleared", s.arenas_cleared)
        .Add("kills", s.total_kills).Add("credits_pending", s.credits_pending).Add("credits_banked", s.credits_banked)
        .Add("already_banked", s.already_banked).Add("supplies_earned", s.supplies_earned)
        .Add("supplies_spent", s.supplies_spent).Add("credits_balance", profile_.credits.balance());
    Emit(std::move(e));

    run_.active = false;
    run_.phase = Phase::Idle;
    run_.heal_requests.clear();
    run_.seats.clear();
    run_.seat_status.clear();
    run_.active_seat = 0;
    streams_.reset();
    last_summary_ = s;
    return s;
}

}  // namespace rm
