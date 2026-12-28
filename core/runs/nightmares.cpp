// RunController's Nightmare bosses (rm/nightmare.h, EconomyConfig::Nightmare; the Boss Alternative workshop, desk
// boss-alternative, answered 2026-12-17): each boss arena's two options, what comes with the Nightmare while it is fought,
// and its pick of run-only perks. Online too where its real bosses are on (NightmareRuns).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "rm/nightmare.h"
#include "rm/run_controller.h"

namespace rm {

namespace {
bool In(const std::vector<int>& keys, int key) { return std::find(keys.begin(), keys.end(), key) != keys.end(); }
int SeatBitOf(const RunState& run) { return 1 << std::clamp(run.active_seat, 0, 3); }
}  // namespace

bool RunController::NightmareRuns() const {
    const EconomyConfig& eco = content_->economy();
    // Online too since 2026-12-23 (NIGHTMARE online, desk nightmare-online; the Online: same run as solo workshop's
    // o-nightmare: "Second bosses, crews and mutators on both PCs"): where its real bosses are on (RunControllerOptions::
    // boss_stages), each offer drawn from those (BossOfferAt). Never where the boss probe makes every boss its champion, and a
    // style run has no bosses.
    return eco.nightmare.enabled && eco.ladder.enabled && bosses_ && !boss_champion_ && (!online_run_ || !boss_stages_.empty()) &&
           !(run_.active && run_.style);
}

std::vector<int> RunController::NightmarePool(const EconomyConfig::Ladder::Length& length) const {
    const EconomyConfig& eco = content_->economy();
    std::vector<int> out{length.easy_boss};
    out.insert(out.end(), length.hard_bosses.begin(), length.hard_bosses.end());
    const auto& giant = eco.project_bingo.giant;
    if (BingoHas(bingo::kGiant) && giant.key >= 0) {
        const bool first = !eco.ladder.lengths.empty() && eco.ladder.lengths.front().id == length.id;
        if (giant.length == length.id || ((bingo_test_ || nightmare_gigante_test_) && first)) out.push_back(giant.key);
    }
    if (NemesisOffered(length)) out.push_back(NemesisArena());  // Nemesis (EconomyConfig::Nemesis)
    return out;
}

nightmare::Offer RunController::BossOfferAt(int arena) const {
    const EconomyConfig& eco = content_->economy();
    const EconomyConfig::Ladder& ladder = eco.ladder;
    const bool daily = !run_.daily_date.empty();  // everyone has both, whatever they beat (p-daily)
    std::vector<int> pool, can_be_hard;
    // A length's bosses; those of one whose boss was beaten once can be the Nightmare (the answer "ladder"; a hard boss beaten
    // before there were any counts too). El Gigante only once he was beaten as he is (the Nightmare El Gigante workshop,
    // 2026-12-23: "beaten"; on the Boss Alternative workshop he was never one, "wait").
    const std::string giantBeaten = "boss:" + std::string(bingo::kElGigante);
    // Nemesis too, as El Gigante: his Nightmare once he was beaten as he is.
    const std::string nemesisBeaten = eco.nemesis.boss.Key();
    // Online, only the bosses made to work there (BossAllowed: RunControllerOptions::boss_stages); a length with none of them
    // has no boss there (an empty offer: a regular arena, its champion fight with champions).
    const auto add = [&](const EconomyConfig::Ladder::Length& length) {
        const bool open = daily || Beaten(length.id + ":easy") || Beaten(length.id + ":hard");
        for (const int key : NightmarePool(length)) {
            if (In(pool, key) || !BossAllowed(key)) continue;
            pool.push_back(key);
            if (open && (!eco.project_bingo.IsGiant(key) || Beaten(giantBeaten)) && (!eco.nemesis.Is(key) || Beaten(nemesisBeaten)))
                can_be_hard.push_back(key);
        }
    };
    bool simple_gone = false;
    bool every_boss = false;
    if (EndlessRun()) {
        const EconomyConfig::Ladder::Endless& e = ladder.endless;
        std::vector<const EconomyConfig::Ladder::Length*> open;
        for (const auto& length : ladder.lengths) {
            if (LengthOpen(length)) open.push_back(&length);
        }
        // Midnight Wesker once he was beaten, as he is: he is nobody's Nightmare.
        const bool finale = ladder.finale.boss >= 0 && Beaten("finale");
        const std::size_t turns = open.size() + (finale ? 1 : 0);
        if (turns == 0 || e.boss_every <= 0 || arena <= 0 || arena % e.boss_every != 0) return {};
        every_boss = e.scramble_after > 0 && arena > e.scramble_after;
        const std::size_t turn = static_cast<std::size_t>(arena / e.boss_every - 1) % turns;
        for (std::size_t i = 0; i < open.size(); ++i) {
            if (every_boss || i == turn) add(*open[i]);
        }
        if (finale && (every_boss || turn == open.size()) && !In(pool, ladder.finale.boss) && BossAllowed(ladder.finale.boss))
            pool.push_back(ladder.finale.boss);
        simple_gone = eco.nightmare.only_from > 0 && arena >= eco.nightmare.only_from;
    } else {
        const auto* length = ladder.TierAt(run_.length_id, arena);
        if (length == nullptr) return {};
        add(*length);
    }
    // El Gigante's first tests (adapter.json test_project_bingo): he is the simple one wherever he can be. His Nightmare's
    // (test_nightmare_gigante): he is the Nightmare there, the simple one another.
    const int giant = eco.project_bingo.giant.key;
    const bool nightmareTest = nightmare_gigante_test_ && !every_boss && In(pool, giant);
    const bool test = !nightmareTest && bingo_test_ && !every_boss && In(pool, giant);
    if (test || nightmareTest) {
        std::erase(pool, giant);
        std::erase(can_be_hard, giant);
    }
    // Nightmare U-8's test (SetNightmareU8Test): U-8 is the Nightmare wherever it can be, the simple one another.
    int u8 = -1;
    if (nightmare_u8_test_ && !nightmareTest && !every_boss) {
        for (const int key : pool) {
            const MapDef* map = content_->FindMapByStage(key);
            if (map != nullptr && map->boss && map->boss->unit_class == "uEm43") u8 = key;
        }
    }
    if (u8 >= 0) {
        std::erase(pool, u8);
        std::erase(can_be_hard, u8);
    }
    // Nemesis' test (SetNemesisTest): he is the simple one wherever he can be.
    const int nemesis = NemesisArena();
    const bool nemesisTest = nemesis_test_ && !test && !every_boss && nemesis >= 0 && In(pool, nemesis);
    if (nemesisTest) {
        std::erase(pool, nemesis);
        std::erase(can_be_hard, nemesis);
    }
    Rng rng = Rng::Derive(run_.seed, "boss_draw_" + std::to_string(arena));
    nightmare::Offer offer = nightmare::DrawOffer(rng, std::move(pool), can_be_hard, true, simple_gone);
    if (test) offer.simple = giant;
    if (nightmareTest) offer.hard = giant;
    if (u8 >= 0) offer.hard = u8;
    if (nemesisTest) offer.simple = nemesis;
    return offer;
}

void RunController::MarkNightmares(std::size_t from_layer) {
    if (!run_.nightmares) return;
    const EconomyConfig::Nightmare& cfg = content_->economy().nightmare;
    auto& layers = run_.run_map.layers;
    for (std::size_t d = from_layer; d < layers.size(); ++d) {
        const int arena = static_cast<int>(d) + 1;
        const nightmare::Offer offer = BossOfferAt(arena);
        const std::size_t at = offer.simple >= 0 ? 1 : 0;  // the order they were put on the map (EndlessBossesAt, StartRunWith)
        if (offer.hard < 0 || at >= layers[d].size() || layers[d][at].map_key != offer.hard) continue;
        const MapDef* map = content_->FindMapByStage(offer.hard);
        if (map == nullptr || !map->boss) continue;
        Rng rng = Rng::Derive(run_.seed, "nightmare_" + std::to_string(arena));
        const bool mixed = EndlessRun() && cfg.mixed_after > 0 && arena > cfg.mixed_after;
        layers[d][at].nightmare = nightmare::DrawTraits(cfg, rng, map->boss->unit_class, mixed);
    }
}

bool RunController::NightmareNow() const {
    if (!run_.active) return false;
    if (run_.phase == Phase::ArenaActive) return nightmare_.has_value();
    // After it: its result is the last, and the run still stands on its node (a stop after it moved on: ApplyStopOutcome pays
    // before the stop counts as an arena).
    const RunMapNode* node = NodeNow();
    return node != nullptr && !node->nightmare.empty() && !run_.results.empty() && run_.results.back().arena == run_.arena_index &&
           !run_.results.back().nightmare.empty();
}

std::vector<std::string> RunController::PlannedNightmareClasses() const {
    const RunMapNode* node = NodeNow();
    const MapDef* map = node != nullptr && !node->nightmare.empty() ? content_->FindMapByStage(node->map_key) : nullptr;
    if (map == nullptr || !map->boss) return {};
    return nightmare::Classes(content_->economy().nightmare, map->boss->unit_class, node->nightmare);
}

std::vector<Director::AddSpec> RunController::BeginNightmare(MapBoss& boss, const std::vector<std::string>& traits) {
    const EconomyConfig& eco = content_->economy();
    const EconomyConfig::Nightmare& cfg = eco.nightmare;
    NightmareView v;
    v.name = nightmare::Name(cfg, boss.name);
    v.traits = traits;
    v.mutators = nightmare::MutatorNames(cfg, traits);
    v.text = nightmare::Text(cfg, boss.unit_class, traits);
    v.own = nightmare::Has(traits, nightmare::kOwn) ? cfg.OwnOf(boss.unit_class) : nullptr;
    if (nightmare::Has(traits, nightmare::kSwift)) v.speed = cfg.swift_speed;
    if (nightmare::Has(traits, nightmare::kLastStand)) {
        v.enrage_at = cfg.last_stand_at;
        v.enrage_speed = cfg.last_stand_speed;
    }
    v.burning = nightmare::Has(traits, nightmare::kBurning);
    v.vampiric = nightmare::Has(traits, nightmare::kVampiric);
    std::vector<Director::AddSpec> adds;
    if (v.own != nullptr) {
        for (const auto& [key, value] : v.own->tuning) boss.tuning[key] = value;
        if (!v.own->second_class.empty()) {
            Director::AddSpec second;
            second.enemy = FindBossAdd(*content_, v.own->second_class).enemy;
            // A second of the boss's own class is the boss's own enemy: a mod's form (El Gigante's) too.
            if (v.own->second_class == boss.unit_class) second.enemy.form = boss.form;
            second.on_call = v.own->second_after == "climb";
            second.hp = std::max(1, static_cast<int>(std::lround(boss.hp * v.own->second_hp)));
            second.banner = v.own->second_name;
            second.with_boss = true;
            second.second = true;
            adds.push_back(std::move(second));
        }
    }
    if (nightmare::Has(traits, nightmare::kHunter)) {
        const auto& classes = eco.champions.classes;
        const auto named = std::find_if(classes.begin(), classes.end(), [&](const auto& c) { return c.unit_class == cfg.hunter_class; });
        if (named != classes.end()) {
            Director::AddSpec hunter;
            hunter.enemy = FindBossAdd(*content_, cfg.hunter_class).enemy;
            hunter.hp = std::clamp(static_cast<int>(std::lround(named->hp * eco.break_ins.hp_mult)), 1, 32000);
            hunter.banner = named->name;
            hunter.with_boss = true;
            adds.push_back(std::move(hunter));
        }
    }
    boss.name = v.name;
    nightmare_ = std::move(v);
    return adds;
}

void RunController::DriveNightmare(double now) {
    const bool held = nightmare_held_ && nightmare_.has_value();
    if (director_) director_->HoldAdds(held);
    const double passed = nightmare_tick_at_ < 0.0 ? 0.0 : std::max(0.0, now - nightmare_tick_at_);
    nightmare_tick_at_ = now;
    if (held) {
        for (double& at : nightmare_refills_) at += passed;
        if (nightmare_pack_at_ >= 0.0) nightmare_pack_at_ += passed;
    }
    if (!nightmare_ || !director_ || !run_.active || run_.phase != Phase::ArenaActive) return;
    ArenaMetrics& a = *CurrentArena();
    // A second boss still waiting for a point long after the fight began (a map whose points it can't take): written off, as
    // one that can't come. A big one waits up to a minute while the map's ground is learned (Director::PickPointFor), so the
    // wait is longer than that.
    constexpr double kSecondWait = 90.0;
    // One on call (El Gigante's second, after the first climb) comes once the boss fell too, should no climb have called it.
    if (director_->SecondOnCall() && director_->dead() > 0) (void)CallNightmareSecond(now, "the boss fell");
    if (director_->second_boss() == Director::SecondBoss::Coming && !director_->SecondOnCall() && director_->alive() + director_->dead() > 0) {
        if (nightmare_second_since_ < 0.0) nightmare_second_since_ = now;
        if (now - nightmare_second_since_ >= kSecondWait && director_->WriteOffSecondBoss()) {
            Event e = MakeEvent(EventType::BossPhase);
            e.Add("nightmare", nightmare_->name).Add("second_boss", "no point for it").Add("waited", now - nightmare_second_since_).Add("now", now);
            Emit(std::move(e));
        }
    }
    // A second boss that can't come: the arena ends with the first, which is still a win.
    if (!nightmare_second_off_ && director_->second_boss() == Director::SecondBoss::Gone) {
        nightmare_second_off_ = true;
        a.budget = std::max(1, a.budget - 1);
        Event e = MakeEvent(EventType::BossPhase);
        e.Add("nightmare", nightmare_->name).Add("second_boss", "never came").Add("remaining", RemainingEnemies()).Add("now", now);
        Emit(std::move(e));
    }
    const EconomyConfig::Nightmare::Own* own = nightmare_->own;
    if (own == nullptr || own->crew_class.empty() || own->crew_alive <= 0) return;
    if (IsArenaComplete() || director_->IsUnavailable(own->crew_class)) {
        nightmare_refills_.clear();
        nightmare_pack_at_ = -1.0;
        nightmare_pack_said_ = false;
        return;
    }
    if (own->crew_packs) {
        DriveNightmarePacks(*own, now);
        return;
    }
    int come = 0;
    if (!nightmare_crew_out_) {
        nightmare_crew_out_ = true;
        come = own->crew_alive;
    } else {
        for (int missing = own->crew_alive - director_->CrewOut() - static_cast<int>(nightmare_refills_.size()); missing > 0; --missing)
            nightmare_refills_.push_back(now + own->crew_refill);
        come = static_cast<int>(std::erase_if(nightmare_refills_, [&](double at) { return now >= at; }));
    }
    if (come <= 0) return;
    Director::AddSpec one;
    one.enemy = FindBossAdd(*content_, own->crew_class).enemy;
    one.with_boss = true;
    one.crew = true;
    director_->AddWave(std::vector<Director::AddSpec>(static_cast<std::size_t>(come), one), now);
}

// Its crew in packs (Own::crew_packs; the Nightmare U-8 rework workshop, answered 2026-12-28: "packs on a clock", "two", none at
// the start): the first crew_first seconds after the boss is out, the next crew_refill seconds after the last of a pack fell.
// The clock stands still while held (DriveNightmare shifts nightmare_pack_at_), and a pack waits in the director while held.
void RunController::DriveNightmarePacks(const EconomyConfig::Nightmare::Own& own, double now) {
    if (director_->alive() + director_->dead() == 0) return;  // the boss is not out yet
    if (nightmare_pack_out_) {
        if (director_->CrewOut() > 0) return;
        nightmare_pack_out_ = false;
        nightmare_pack_at_ = now + own.crew_refill;
        Event e = MakeEvent(EventType::BossPhase);
        e.Add("nightmare", nightmare_->name).Add("crew_pack_down", nightmare_packs_).Add("next_in", own.crew_refill).Add("now", now);
        Emit(std::move(e));
        return;
    }
    if (nightmare_pack_at_ < 0.0) {
        nightmare_pack_at_ = now + (nightmare_packs_ == 0 ? own.crew_first : own.crew_refill);
        return;
    }
    if (now < nightmare_pack_at_) return;
    ++nightmare_packs_;
    nightmare_pack_out_ = true;
    nightmare_pack_at_ = -1.0;
    nightmare_pack_said_ = false;
    Director::AddSpec one;
    one.enemy = FindBossAdd(*content_, own.crew_class).enemy;
    one.with_boss = true;
    one.crew = true;
    one.farthest = true;
    director_->AddWave(std::vector<Director::AddSpec>(static_cast<std::size_t>(own.crew_alive), one), now);
    Event e = MakeEvent(EventType::BossPhase);
    e.Add("nightmare", nightmare_->name).Add("crew_pack", nightmare_packs_).Add("count", own.crew_alive).Add("now", now);
    Emit(std::move(e));
}

double RunController::NightmareCrewDueIn(double now) const {
    const NightmareView* view = Nightmare();
    const EconomyConfig::Nightmare::Own* own = view != nullptr ? view->own : nullptr;
    if (own == nullptr || !own->crew_packs || nightmare_pack_out_ || nightmare_pack_at_ < 0.0 || IsArenaComplete()) return -1.0;
    // While held the clock stands still: the time since the last tick counts as DriveNightmare's next tick will count it.
    double at = nightmare_pack_at_;
    if (nightmare_held_ && nightmare_tick_at_ >= 0.0) at += std::max(0.0, now - nightmare_tick_at_);
    return std::max(0.0, at - now);
}

bool RunController::NightmareCrewSoon(double now) {
    const NightmareView* view = Nightmare();
    const EconomyConfig::Nightmare::Own* own = view != nullptr ? view->own : nullptr;
    const double due = NightmareCrewDueIn(now);
    if (own == nullptr || !(own->crew_warn > 0.0) || due < 0.0) return false;
    if (due <= own->crew_warn) nightmare_pack_said_ = true;
    return nightmare_pack_said_;
}

bool RunController::CallNightmareSecond(double now, std::string_view why) {
    if (Nightmare() == nullptr || !director_ || !director_->CallSecondBoss()) return false;
    nightmare_second_since_ = -1.0;  // its wait for a point begins now
    Event e = MakeEvent(EventType::BossPhase);
    e.Add("nightmare", nightmare_->name).Add("second_boss", "called").Add("why", std::string(why)).Add("now", now);
    Emit(std::move(e));
    return true;
}

int RunController::NightmareHealth(double share, double now) {
    if (Nightmare() == nullptr || !director_ || !std::isfinite(share) || !nightmare::Has(nightmare_->traits, nightmare::kEscort)) return 0;
    const EconomyConfig::Nightmare& cfg = content_->economy().nightmare;
    int called = 0;
    while (nightmare_escorts_ < cfg.escort_at.size() && share <= cfg.escort_at[nightmare_escorts_]) {
        ++nightmare_escorts_;
        if (cfg.escort_count <= 0 || director_->IsUnavailable(cfg.escort_class)) continue;
        Director::AddSpec one;
        one.enemy = FindBossAdd(*content_, cfg.escort_class).enemy;
        director_->AddWave(std::vector<Director::AddSpec>(static_cast<std::size_t>(cfg.escort_count), one), now);
        called += cfg.escort_count;
        Event e = MakeEvent(EventType::BossPhase);
        e.Add("nightmare", nightmare_->name).Add("escort", static_cast<int>(nightmare_escorts_)).Add("of", static_cast<int>(cfg.escort_at.size()))
            .Add("share", share).Add("adds", cfg.escort_class + "x" + std::to_string(cfg.escort_count)).Add("now", now);
        Emit(std::move(e));
    }
    return called;
}

bool RunController::BuildNightmarePick() {
    const int want = content_->economy().nightmare.pay.run_perks;
    std::vector<std::string> pool = RunOnlyPerks(Rarity::Common);
    if (want <= 0 || pool.empty()) return false;  // it holds them all
    run_.reward_offer.clear();
    run_.reward_chosen = false;
    run_.nightmare_picking |= SeatBitOf(run_);
    Rng rng = Rng::Derive(run_.seed, "nightmare_pick_" + std::to_string(run_.arena_index) + ":" + std::to_string(run_.active_seat));
    std::string ids;
    for (int i = 0; i < want && !pool.empty(); ++i) {
        const std::size_t k = rng.Index(pool.size());
        const PerkDef* def = content_->FindPerk(pool[k]);
        RewardChoice c;
        c.kind = RewardKind::Perk;
        c.perk_id = pool[k];
        c.rarity = def != nullptr ? def->rarity : Rarity::Common;
        ids += (ids.empty() ? "" : ",") + c.perk_id;
        run_.reward_offer.push_back(std::move(c));
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", "nightmare").Add("trigger", "perk_pick").Add("seat", run_.active_seat).Add("perks", ids);
    Emit(std::move(e));
    return true;
}

std::string RunController::BossPays(bool nightmare, const RouteDef* route) const {
    const EconomyConfig::Nightmare::Pay& pay = content_->economy().nightmare.pay;
    char buf[96];
    if (!nightmare) {
        std::snprintf(buf, sizeof buf, "Naira x%.2f and your reward", route != nullptr ? route->reward_mult : 1.0);
        return RewardsAfterNextArena() ? buf : std::string("The end of the run");
    }
    if (!RewardsAfterNextArena()) {  // the run's last arena: no reward follows (CompleteArena)
        // Online too since 2026-12-28 ("Online: the next batch"): each PC's banking grows the run's Credits (BankOnlineEarnings).
        std::snprintf(buf, sizeof buf, "Your run's Credits x%.2g", pay.last_credits_mult);
        return buf;
    }
    std::snprintf(buf, sizeof buf, "Naira x%.2f", (route != nullptr ? route->reward_mult : 1.0) * pay.reward_mult);
    std::string out = buf;
    if (const std::optional<Rarity> floor = ParseRarity(pay.floor)) {
        std::string name(RarityName(*floor));
        if (!name.empty()) name[0] = static_cast<char>(name[0] - 'a' + 'A');
        out += ", a reward " + name + " or better";
    }
    if (pay.keys > 0 && content_->economy().keys.enabled) out += pay.keys == 1 ? ", a key" : ", " + std::to_string(pay.keys) + " keys";
    if (pay.run_perks > 0) out += ", and one of " + std::to_string(pay.run_perks) + " run perks";
    return out;
}

std::string RunController::BossLeads(bool nightmare) const {
    const EconomyConfig& eco = content_->economy();
    const EconomyConfig::Ladder& ladder = eco.ladder;
    const auto* length = ladder.enabled && !EndlessRun() ? ladder.Find(run_.length_id) : nullptr;
    const auto* tier = length != nullptr ? ladder.TierAt(length->id, run_.map_layer + 2) : nullptr;  // the layer ahead, 1-based
    if (tier == nullptr || !run_.nightmares) return {};
    // The way to the finale: in the length that has one, each Nightmare it needs (BossTiers, FinaleEarned).
    const auto beaten = [&](const std::string& id) {
        return std::find(run_.ladder_beaten.begin(), run_.ladder_beaten.end(), id + ":hard") != run_.ladder_beaten.end();
    };
    const auto& needs = ladder.finale.needs_hard;
    if (run_.daily_date.empty() && FinalePossible(*length) && std::find(needs.begin(), needs.end(), tier->id) != needs.end()) {
        const auto done = static_cast<int>(std::count_if(needs.begin(), needs.end(), beaten));
        // One of them already gone by as a simple boss: the finale is out of this run's reach.
        const bool lost = std::any_of(needs.begin(), needs.end(), [&](const std::string& id) {
            const auto* l = ladder.Find(id);
            return l != nullptr && l->arenas < tier->arenas && !beaten(id);
        });
        const MapDef* finale = content_->FindMapByStage(ladder.finale.boss);
        const std::string who = finale != nullptr && finale->boss ? finale->boss->name : std::string("the finale");
        if (!lost && nightmare) return "The way to " + who + ", " + std::to_string(done + 1) + " of " + std::to_string(needs.size());
        if (!lost) return "Closes the way to " + who;
    }
    if (!run_.daily_date.empty() && !eco.daily.ladder) return {};
    const std::string key = tier->id + (nightmare ? ":hard" : ":easy");
    if (Beaten(key)) return {};
    for (const auto& l : ladder.lengths) {
        if (l.unlocked_by == key) return "Opens runs of " + std::to_string(l.arenas) + " arenas";
    }
    if (!nightmare && ladder.endless.unlocked_by == key && !Beaten(tier->id + ":hard")) return "Opens " + ladder.endless.name + " and this arena's Nightmare";
    if (ladder.endless.unlocked_by == key) return "Opens " + ladder.endless.name;
    if (!nightmare && !Beaten(tier->id + ":hard")) return "Opens this arena's Nightmare";
    return {};
}

void RunController::NextPickOrShop() {
    const int seat = SeatBitOf(run_);
    if ((run_.crate_owed & seat) != 0) {
        // The Signal Flare's crate, broken open in the arena: its pick after the reward, then the shop.
        run_.crate_owed &= ~seat;
        BuildCratePick();
        return;
    }
    if ((run_.nightmare_owed & seat) != 0) {
        run_.nightmare_owed &= ~seat;
        if (BuildNightmarePick()) return;
    }
    EnterShop();
}

}  // namespace rm
