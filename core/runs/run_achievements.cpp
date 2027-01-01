// RunController's achievements part (rm/achievements.h; the Achievements workshop, 2026-12-10): the run's counts and
// facts, what they earn and the queue the adapter shows. Solo and local co-op runs count as they go; online runs where their
// earnings are recorded and banked (core/runs/online_progress.cpp calls AchievementOnlineArena and AwardAchievements).
#include "rm/run_controller.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace rm {

namespace {

int LocalHourNow() {
    const std::time_t t = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    if (localtime_s(&local, &t) != 0) return -1;
#else
    if (localtime_r(&t, &local) == nullptr) return -1;
#endif
    return local.tm_hour;
}

}  // namespace

std::string RunController::AchievementTime() const {
    const std::time_t t = std::time(nullptr);
    std::tm utc{};
#if defined(_WIN32)
    if (gmtime_s(&utc, &t) != 0) return std::string();
#else
    if (gmtime_r(&t, &utc) == nullptr) return std::string();
#endif
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour,
                  utc.tm_min, utc.tm_sec);
    return buf;
}

std::string RunController::SeatCharacter(int seat) const {
    if (run_.seats.empty() || seat == run_.active_seat) return run_.character_id;
    if (seat < 0 || static_cast<std::size_t>(seat) >= run_.seats.size()) return std::string();
    return run_.seats[static_cast<std::size_t>(seat)].character_id;
}

achievements::Live RunController::AchievementLive() const {
    achievements::Live live;
    for (const CharacterDef& c : content_->characters()) {
        if (!c.enabled || c.tester_only) continue;
        if (CheckCharacter(&c, profile_.unlocked_characters) == CharacterGate::Selectable) ++live.characters_open;
    }
    // A local run going on: what EndRun banks (its kills, its clean and S arenas), and each seat's kills this arena (the
    // arenas before it are in kills_as already). Once EndRun banked them they are in the stats: nothing pending.
    if (run_.active && !ach_banked_) {
        std::int64_t kills = 0;
        for (const ArenaMetrics& a : run_.arenas) kills += a.player_kills;
        std::int64_t clean = 0, s = 0;
        for (const ArenaResult& r : run_.results) {
            if (!r.stop_id.empty() || r.cut) continue;
            if (r.no_damage) ++clean;
            if (r.rating == Rating::S) ++s;
        }
        if (kills > 0) live.pending["kills"] = kills;
        if (clean > 0) live.pending["clean_arenas"] = clean;
        if (s > 0) live.pending["s_ratings"] = s;
        if (const ArenaMetrics* a = CurrentArena(); a != nullptr && !a->completed) {
            const int seats = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
            for (int i = 0; i < seats && i < 4; ++i) {
                const int k = a->seat_kills[static_cast<std::size_t>(i)];
                if (k > 0) live.pending["kills_as:" + SeatCharacter(i)] += k;
            }
        }
    }
    return live;
}

std::vector<achievements::Earned> RunController::TakeAchievements() {
    std::vector<achievements::Earned> out;
    out.swap(ach_queue_);
    return out;
}

void RunController::NoteClearHealth(double hp, double hp_max) {
    if (!run_.active || !(hp_max > 0.0) || hp < 0.0) return;
    run_.ach.clear_hp = std::clamp(hp / hp_max, 0.0, 1.0);
}

bool RunController::ArenaHalfPar(double seconds) const {
    const RouteDef* route = Route();
    return !run_.style && route != nullptr && achievements::HalfPar(seconds, route->modifiers.par_time_seconds);
}

RunController::BuildFeatFacts RunController::BuildFeats() const {
    BuildFeatFacts out;
    const SkinBuild& build = run_.character.build;
    if (!build.melee_kill_caps.empty()) {
        out.stats_full = std::all_of(build.melee_kill_caps.begin(), build.melee_kill_caps.end(),
                                     [&](const auto& cap) { return run_.stats.Get(cap.first) + 1e-9 >= cap.second; });
    }
    for (const WeaponInstance& w : run_.weapons) {
        const WeaponBaseDef* gun = content_->FindWeapon(w.base_id);
        if (gun != nullptr && build.Uncapped(w.base_id, WeaponCategoryName(gun->category))) out.top_level = std::max(out.top_level, w.level);
    }
    return out;
}

void RunController::CountSPlusArena() {
    if (!AchievementsCount()) return;
    auto& record = profile_.achievements;
    const auto prior = SPlusClears(record);
    if (prior < INT32_MAX) record.counters["splus_arenas"] = prior + 1;
}

void RunController::CountAchievement(std::string_view counter, std::int64_t n) {
    if (!AchievementsCount() || n <= 0 || counter.empty()) return;
    profile_.achievements.counters[std::string(counter)] += n;
}

void RunController::AwardAchievementsNow(const StringSet& feats) {
    if (!AchievementsCount()) return;
    std::vector<achievements::Earned> earned = achievements::Award(*achievements_, profile_, AchievementLive(), feats, AchievementTime());
    for (achievements::Earned& e : earned) {
        Event ev = MakeEvent(EventType::PerkTriggered);
        ev.Add("source", "achievement").Add("trigger", "earned").Add("id", e.id).Add("tier", e.tier)
            .Add("metal", achievements::MetalName(e.metal)).Add("credits", e.credits);
        Emit(std::move(ev));
        if (ach_online_) {  // an online run's (2026-12-21): its own lists, a solo run's left alone (its write can land late)
            ach_online_arena_.push_back(e);
            ach_online_run_.push_back(e);
        } else if (run_.active) {
            ach_arena_.push_back(e);
            ach_run_.push_back(e);
        }
        ach_queue_.push_back(std::move(e));
    }
}

void RunController::NoteOnlineAchievementsOf(std::uint64_t epoch, int arena) {
    if (ach_online_epoch_ != epoch) {
        ach_online_run_.clear();
        ach_online_early_.clear();
        ach_online_epoch_ = epoch;
    }
    ach_online_arena_.clear();
    ach_online_arena_number_ = arena;
    // What the arena earned before it was recorded (a Bonus Time card, a stop before it): its stage clear lists it too (the run
    // end's list has it already).
    if (arena > 0) ach_online_arena_.insert(ach_online_arena_.end(), ach_online_early_.begin(), ach_online_early_.end());
    ach_online_early_.clear();
}

void RunController::AwardOnlineEarly(std::uint64_t epoch) {
    if (!AchievementsCount()) return;
    if (epoch != 0 && ach_online_epoch_ != epoch) {  // the run's first this session: its lists start here
        ach_online_run_.clear();
        ach_online_early_.clear();
        ach_online_epoch_ = epoch;
    }
    const std::size_t before = ach_queue_.size();
    AwardAchievementsNow({});
    if (epoch == 0) return;
    for (std::size_t i = before; i < ach_queue_.size(); ++i) {
        ach_online_early_.push_back(ach_queue_[i]);
        ach_online_run_.push_back(ach_queue_[i]);
    }
}

void RunController::CountOnlineStop(std::uint64_t epoch, int arena) {
    if (!AchievementsCount()) return;
    // Once a stop (the second read, 2026-12-28): its arena number in this run's checkpoint, so a stop met again after CONTINUE
    // from the arena before it never counts twice.
    if (auto& cp = profile_.online_run; cp && cp->first_epoch == epoch && arena > 0) {
        if (arena <= cp->stops_counted) return;
        cp->stops_counted = arena;
    }
    CountAchievement("stops");  // CAREER's Wanderer, as solo's ChooseStopChoice counts it
    AwardOnlineEarly(epoch);
    (void)SaveProfile("achievements");
}

void RunController::AwardAchievements() {
    if (!AchievementsCount()) return;
    const std::size_t before = ach_queue_.size();
    AwardAchievementsNow({});
    if (ach_queue_.size() != before) (void)SaveProfile("achievements");
}

int RunController::WelcomeAchievements() {
    if (!AchievementsCount() || profile_.achievements.welcomed) return -1;
    achievements::SeedFromPast(profile_);
    const std::vector<achievements::Earned> earned =
        achievements::Award(*achievements_, profile_, AchievementLive(), {}, AchievementTime());
    profile_.achievements.welcomed = true;
    profile_.achievements.welcome_count = static_cast<int>(earned.size());
    Event ev = MakeEvent(EventType::PerkTriggered);
    ev.Add("source", "achievement").Add("trigger", "welcome").Add("count", earned.size());
    Emit(std::move(ev));
    (void)SaveProfile("achievements");
    return static_cast<int>(earned.size());
}

void RunController::MarkAchievementsSeen(const std::vector<std::string>& ids) {
    bool changed = false;
    for (const std::string& id : ids) changed = profile_.achievements.unseen.erase(id) > 0 || changed;
    if (changed) (void)SaveProfile("achievements");
}

bool RunController::ToggleAchievementPin(std::string_view id) {
    if (!achievements_ || !achievements::TogglePin(*achievements_, profile_, id)) return false;
    (void)SaveProfile("achievements");
    return true;
}

std::optional<season::Kind> RunController::WearAchievementLook(std::string_view item, bool everything) {
    if (!achievements_) return std::nullopt;
    const auto slot = looks::Toggle(*achievements_, profile_, item, everything);
    if (slot) (void)SaveProfile("achievements");
    return slot;
}

bool RunController::WearTileLooks(std::string_view tile, bool everything) {
    if (!achievements_ || looks::TileLooks(*achievements_, profile_, tile, everything).empty()) return false;
    const bool on = looks::ToggleTile(*achievements_, profile_, tile, everything);
    (void)SaveProfile("achievements");
    return on;
}

void RunController::ClearAchievementLook(season::Kind slot) {
    std::string& worn = looks::Slot(profile_.achievements, slot);
    if (worn.empty()) return;
    worn.clear();
    (void)SaveProfile("achievements");
}

void RunController::MarkLooksSeen(const std::vector<std::string>& items) {
    if (looks::MarkSeen(profile_, items)) (void)SaveProfile("achievements");
}

void RunController::MergeServerAchievements(const std::vector<achievements::ServerEarned>& list) {
    if (!achievements_ || receipt_context_.unlocked) return;
    std::vector<achievements::Earned> earned = achievements::MergeServer(*achievements_, profile_, list);
    if (earned.empty()) return;
    for (achievements::Earned& e : earned) ach_queue_.push_back(std::move(e));
    (void)SaveProfile("achievements");
}

void RunController::NoteAchievementKill(const KillEvent& kill) {
    if (!AchievementsCount()) return;
    AchievementTrack& t = run_.ach;
    const bool melee = kill.was_melee.value_or(false);
    const WeaponBaseDef* gun = kill.weapon_id ? content_->FindWeapon(*kill.weapon_id) : nullptr;
    const bool launcher = !melee && gun != nullptr && gun->category == WeaponCategory::Launcher;
    const bool blast = kill.grenade || launcher;
    if (kill.headshot && !melee) CountAchievement("headshot_kills");
    if (melee) CountAchievement("melee_kills");
    if (blast) {
        CountAchievement("explosive_kills");
        // One grenade's or rocket's kills come together: a second apart at most.
        if (t.blast_at >= 0.0 && kill.now - t.blast_at <= 1.0) {
            ++t.blast;
        } else {
            t.blast = 1;
            t.blast_at = kill.now;
        }
        t.best_blast = std::max(t.best_blast, t.blast);
    }
    if (!melee) {
        if (blast || (gun != nullptr && gun->category != WeaponCategory::Handgun)) t.other_kill = true;
        else if (gun != nullptr) ++t.handgun_kills;
    }
    AwardAchievementsNow({});
}

void RunController::NoteAchievementBossBlast() {
    if (run_.active && run_.phase == Phase::ArenaActive) run_.ach.boss_other_hit = true;
}

void RunController::NoteAchievementHit(const HitContext& hit) {
    if (!run_.active || !hit.target_is_boss) return;
    const bool knife = hit.knife.value_or(hit.is_melee.value_or(false) && !hit.weapon_id);
    (knife ? run_.ach.boss_knife_hit : run_.ach.boss_other_hit) = true;
}

void RunController::NoteAchievementBonusMap() {
    if (CountBonusMap(content_->FindMapByStage(map_stage_))) AwardAchievementsNow({});
}

void RunController::RecordOnlineBonusMap(int stage, std::uint64_t epoch) {
    if (!AchievementsCount()) return;
    // Hourglass Hunter: listed with the online run's (its next stage clear's, its run end's) since 2026-12-28.
    if (CountBonusMap(content_->FindMapByStage(stage))) AwardOnlineEarly(epoch);
    (void)SaveProfile("achievements");
}

bool RunController::CountBonusMap(const MapDef* map) {
    if (!AchievementsCount() || map == nullptr) return false;
    const std::string here = "bonus_map:" + map->id;
    const bool first = profile_.achievements.counters.count(here) == 0;
    CountAchievement(here);
    if (!first) return false;
    CountAchievement("bonus_maps");
    return true;
}

void RunController::CountCultMap(const MapDef* map) {
    if (!AchievementsCount() || map == nullptr) return;
    const std::string here = "cult_map:" + map->id;
    const bool first = profile_.achievements.counters.count(here) == 0;
    CountAchievement(here);
    if (first) CountAchievement("cult_maps");
}

void RunController::AchievementArenaEnd(const ArenaResult& result, const ArenaMetrics& a, const std::string& boss_key, double par_seconds) {
    if (!AchievementsCount()) return;
    StringSet feats;
    if (!result.cut) {
        CountAchievement("arenas");
        if (result.plus) CountSPlusArena();
        const int seats = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
        for (int i = 0; i < seats && i < 4; ++i) {
            const std::string who = SeatCharacter(i);
            if (who.empty()) continue;
            CountAchievement("kills_as:" + who, a.seat_kills[static_cast<std::size_t>(i)]);
            if (result.plus) CountAchievement("splus_as:" + who);
            if (!boss_key.empty()) CountAchievement("bosses_as:" + who);
        }
        if (!boss_key.empty()) CountAchievement("bosses");
        if (a.cult) CountCultMap(content_->FindMapByStage(map_stage_));  // MISSIONARIES (Project Bingo)
        achievements::ArenaFacts f;
        f.character = SeatCharacter(0);
        f.boss = !boss_key.empty();
        f.boss_key = boss_key;
        if (!result.nightmare.empty() && boss_key.rfind("boss:", 0) == 0) f.nightmare_class = boss_key.substr(5);
        f.no_damage = result.no_damage;
        f.splus = result.plus;
        f.best_chain = result.best_chain;
        f.kills = a.player_kills;
        f.melee_kills = a.melee_kills;
        f.best_blast = run_.ach.best_blast;
        f.seconds = result.time_seconds;
        f.par_seconds = run_.style ? 0.0 : par_seconds;
        f.health_left = run_.ach.clear_hp >= 0.0 ? run_.ach.clear_hp : 1.0;
        f.knife_only = run_.ach.boss_knife_hit && !run_.ach.boss_other_hit;
        f.local_hour = clock_hour_ ? clock_hour_() : LocalHourNow();
        feats = achievements::ArenaFeats(f);
        // Local co-op shares its profile. Online awards run separately per owner.
        if (boss_key == "boss:uEm84") {
            for (int i = 1; i < seats; ++i)
                if (SeatCharacter(i) == "jill") feats.insert("boss_as:boss:uEm84:jill");
        }
    } else {
        // A cut arena still counts its kills toward each seat's.
        const int seats = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
        for (int i = 0; i < seats && i < 4; ++i) {
            const std::string who = SeatCharacter(i);
            if (!who.empty()) CountAchievement("kills_as:" + who, a.seat_kills[static_cast<std::size_t>(i)]);
        }
    }
    run_.ach.ResetArena();
    // The stage clear lists what this arena earned: its kills' (ach_arena_ since BeginArena) and its end's.
    AwardAchievementsNow(feats);
}

void RunController::AchievementRunEnd(const RunSummary& s) {
    if (!AchievementsCount()) return;
    const bool completed = s.completed;
    if (!run_.daily_date.empty()) CountAchievement("dailies");
    if (completed && !run_.style) {
        const EconomyConfig::Ladder& ladder = content_->economy().ladder;
        if (ladder.enabled && run_.length_id == "marathon") {
            StringSet counted;
            const int seats = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
            for (int i = 0; i < seats; ++i)
                if (const std::string who = SeatCharacter(i); !who.empty() && counted.insert(who).second) CountAchievement("marathons_as:" + who);
        }
    }
    achievements::RunFacts f;
    f.character = run_.character_id;  // seat 0's: EndRun activated it
    f.length = EndlessRun() ? std::string("endless") : run_.length_id;
    f.completed = completed;
    f.died = !completed && run_.end_reason == "died";
    f.style = run_.style;
    f.arenas_cleared = 0;
    bool all_plus = true;
    for (const ArenaResult& r : run_.results) {
        if (!r.stop_id.empty()) continue;
        if (r.cut) {
            all_plus = false;
            continue;
        }
        ++f.arenas_cleared;
        all_plus = all_plus && r.plus;
    }
    f.all_splus = all_plus && f.arenas_cleared > 0;
    const AchievementTrack& t = run_.ach;
    f.hit = t.hit || t.resumed;
    f.kills = static_cast<int>(s.total_kills);
    f.handgun_only = !t.other_kill && !t.resumed && t.handgun_kills > 0;
    f.heals = t.resumed ? std::max(t.heals, 1) : t.heals;  // a resumed run may have healed before its resume point
    f.bought = t.bought || t.resumed;
    for (const auto& [perk, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(perk);
        if (def != nullptr && def->IsCurse() && stacks > 0) ++f.curses;
    }
    f.naira_left = run_.supplies.balance();
    if (!completed && run_.results.empty() && !run_.arenas.empty()) {
        const ArenaMetrics& first = run_.arenas.front();
        f.first_arena_seconds = std::max(0.0, first.end_time - first.start_time);
    }
    const BuildFeatFacts build = BuildFeats();
    f.stats_full = build.stats_full;
    f.top_level = build.top_level;
    // RANDOM (rm/random_pick.h): a won run as its hidden pick (ROLL THE DICE), each character won as once drawn counted once
    // (WHEEL OF FORTUNE).
    f.random = run_.random_seats != 0;
    if (completed && f.random) {
        const int seats = run_.seats.empty() ? 1 : static_cast<int>(run_.seats.size());
        for (int i = 0; i < seats && i < 31; ++i) {
            if ((run_.random_seats & (1 << i)) == 0) continue;
            const std::string who = SeatCharacter(i);
            if (who.empty()) continue;
            const std::string key = "random_win:" + who;
            if (profile_.achievements.counters.count(key) != 0) continue;
            CountAchievement(key);
            CountAchievement("random_wins");
        }
    }
    AwardAchievementsNow(achievements::RunFeats(f));
}

void RunController::AchievementOnlineArena(std::string_view character, const OnlineArenaEarnings& award, const OnlineArenaFeats* feats) {
    if (!AchievementsCount() || !award.rating) return;
    const std::string who(character);
    if (award.cut) return;  // END THIS ARENA: no arena cleared, as offline (nothing of it counts)
    const int own = award.own_kills >= 0 ? award.own_kills : award.kills;
    CountAchievement("online_arenas");
    CountAchievement("kills_as:" + who, own);
    CountAchievement("arenas");
    if (award.kinds) {  // CAREER's kinds of kill (2026-12-21, the workshop's L): this player's, as the host's clear said them
        CountAchievement("headshot_kills", award.own_headshots);
        CountAchievement("melee_kills", award.own_melee);
        CountAchievement("explosive_kills", award.own_explosive);
    }
    if (award.plus) CountSPlusArena();
    if (award.plus) CountAchievement("splus_as:" + who);
    if (award.cult) CountCultMap(content_->FindMapByStage(award.stage));  // MISSIONARIES: each PC's own count
    std::string boss_key;
    if (award.boss >= 0) {
        if (const MapDef* map = content_->FindMapByStage(award.boss); map != nullptr && map->boss) boss_key = map->boss->Key();  // solo's
        CountAchievement("bosses");
        CountAchievement("bosses_as:" + who);
    }
    achievements::ArenaFacts f;
    f.character = who;
    f.online = true;
    f.boss = award.boss >= 0;
    f.boss_key = boss_key;
    // The team's: an arena without damage means neither player was hit.
    f.no_damage = award.no_damage;
    f.partner_no_damage = award.no_damage;
    f.splus = award.plus;
    f.kills = own;
    f.partner_kills = award.own_kills >= 0 ? std::max(0, award.kills - award.own_kills) : 0;
    f.local_hour = clock_hour_ ? clock_hour_() : LocalHourNow();
    f.both_climbed = award.both_climbed;
    // Every achievement online (2026-12-28, desk next-things-for-online's A): the feats solo's arena end reads. Melee only from
    // this player's own kinds (an older record's: unknown); a Nightmare's class as solo's; the rest as the host's clear says
    // them (the chain and the par time the team's) and this PC's health at the clear.
    if (award.kinds && award.own_kills >= 0) f.melee_kills = award.own_melee;
    f.seconds = award.seconds;
    if (award.nightmare && boss_key.rfind("boss:", 0) == 0) f.nightmare_class = boss_key.substr(5);
    bool half_par = false;
    if (feats != nullptr) {
        f.best_chain = feats->best_chain;
        f.best_blast = feats->best_blast;
        f.knife_only = feats->boss_knife && !feats->boss_other;
        f.health_left = std::clamp(feats->health_left, 0.0, 1.0);
        half_par = feats->half_par;
    }
    StringSet earned = achievements::ArenaFeats(f);
    if (half_par) earned.insert("half_par");  // the host's run knows the par (ArenaHalfPar)
    AwardAchievementsNow(earned);
}

}  // namespace rm
