#include "rm/run_controller.h"
#include "rm/stops.h"

#include <algorithm>
#include <cmath>

namespace rm {
namespace {
std::string OnlineBankId(std::uint64_t first_epoch) { return "online_" + std::to_string(first_epoch); }

bool Fits(std::int64_t balance, std::int64_t increase) {
    return increase >= 0 && balance >= 0 && increase <= INT64_MAX - balance;
}

// A "?" stop's Credits with an arena online (OnlineArenaEarnings::stop_credits): none, or one of the stops' own amounts (an
// outcome's, a fight's prize, or both of one choice; solo's or the online version's), never an arbitrary one.
bool StopCreditsFit(const Content& content, std::int64_t credits) {
    if (credits == 0) return true;
    if (credits < 0) return false;
    for (const StopDef& solo : content.stops().stops) {
        const StopDef online = OnlineVersion(solo);
        for (const StopDef* s : {&solo, &online}) {
            for (const StopChoice& c : s->choices) {
                if (credits == c.fight_win.credits) return true;
                for (const StopOutcome* o : {&c.win, &c.lose}) {
                    if (o->credits > 0 && (credits == o->credits || credits == o->credits + c.fight_win.credits)) return true;
                }
            }
        }
    }
    return false;
}

// The owner has the same economy and routes as the host. A packet can never
// mint an arbitrary amount: one of those routes must pay exactly these credits
// for these credited kills and this grade, using EndArena / FailRun's rounding.
bool MatchesEconomy(const Content& content, const OnlineArenaEarnings& a) {
    if (a.stop) return a == OnlineArenaEarnings::Stop();  // a fight-less "?" stop's place: nothing else
    if (!StopCreditsFit(content, a.stop_credits)) return false;
    if (a.target <= 0 || a.kills < 0 || a.kills > a.target || a.credits < 0 ||
        (a.rating ? RatingIndex(*a.rating) >= kRatingCount : a.no_damage)) return false;
    // A boss beaten (real bosses online, 2026-12-09): a boss arena's stage, in a cleared arena.
    if (a.boss >= 0) {
        const MapDef* map = content.FindMapByStage(a.boss);
        if (!a.rating || map == nullptr || !map->boss) return false;
    } else if (a.boss != -1) {
        return false;
    }
    // END THIS ARENA online (2026-12-09, N2 "agree"): the kills pay, no clear part, a C (CompleteArena's ArenaEnd::Cut),
    // and a cut arena's boss was not beaten.
    if (a.cut && (a.rating != Rating::C || a.boss >= 0)) return false;
    const auto& credits = content.economy().credits;
    const double base = static_cast<double>(credits.per_kill) * a.kills +
        (a.rating && !a.cut ? static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(*a.rating)] : 0);
    // Score climb: an S+ clear's credits once more by plus_credits_mult (CompleteArena's own rounding).
    const auto& score = content.economy().rating.score;
    const double plus = score.enabled && a.rating && *a.rating == Rating::S ? score.plus_credits_mult : 1.0;
    for (const auto& route : content.routes()) {
        for (const double mult : {1.0, plus}) {
            const double amount = std::llround(base * route.credit_mult) * mult;
            const double exact = base * route.credit_mult * mult;
            if (std::isfinite(exact) && exact >= 0 && exact < std::ldexp(1.0, 63) &&
                (std::llround(exact) == a.credits || std::llround(amount) == a.credits)) return true;
        }
    }
    return false;
}
}

Status RunController::RecordOnlineEarnings(std::uint64_t epoch, std::string_view character, int arena,
                                          const OnlineArenaEarnings& award, bool replay, int ascension, std::string_view daily) {
    if (!epoch || arena < 1 || !content_->FindCharacter(character) || !MatchesEconomy(*content_, award) ||
        award.score < 0 || award.score > 1000000000000LL || (!daily.empty() && !ValidDailyDate(daily)))
        return Status::Error(ErrorCode::InvalidArgument, "online award does not match the run economy");
    if (profile_.IsRunBanked(OnlineBankId(epoch))) return Status::Success();
    auto& cp = profile_.online_run;
    if (cp && (cp->first_epoch != epoch || cp->character_id != character || cp->daily_date != daily))
        return Status::Error(ErrorCode::RunInProgress, "another online run owns the checkpoint");
    const auto index = static_cast<std::size_t>(arena - 1);
    const auto count = cp ? cp->arenas.size() : 0;
    // M11b B9: a saved run that went on plays this arena again (it stopped after this arena's first clear, before the next
    // map's save): the replay's earnings replace the first attempt's and any after it, which were played from the same save.
    std::vector<OnlineArenaEarnings> dropped;
    if (index < count && replay) {
        dropped.assign(cp->arenas.begin() + static_cast<std::ptrdiff_t>(index), cp->arenas.end());
        cp->arenas.resize(index);
    } else if (index + 1 == count && cp->arenas[index].stop && !(cp->arenas[index] == award)) {
        // A stop recorded, then the run went back to the arena before it (CONTINUE from that arena's won save) and met its
        // layer again: what it holds now takes the stop's place.
        dropped.assign(cp->arenas.begin() + static_cast<std::ptrdiff_t>(index), cp->arenas.end());
        cp->arenas.resize(index);
    } else if (index < count) {
        return cp->arenas[index] == award ? Status::Success() :
            Status::Error(ErrorCode::InvalidArgument, "online arena award changed on retry");
    }
    const auto kept = cp ? cp->arenas.size() : 0;
    if (index != kept || (kept && !cp->arenas.back().rating && !cp->arenas.back().stop)) {
        if (!dropped.empty()) cp->arenas.insert(cp->arenas.end(), dropped.begin(), dropped.end());
        return Status::Error(ErrorCode::WrongPhase, "online arena earnings are out of order");
    }
    if (!cp) {
        cp.emplace(OnlineRunCheckpoint{epoch, std::string(character), {}});
        // DAILY FOR TWO: that day's co-op daily, with no level ("The daily and style runs have no levels").
        cp->daily_date = std::string(daily);
        cp->ascension = daily.empty() ? std::clamp(ascension, 0, std::max(0, AscensionLevels())) : 0;
    }
    cp->arenas.push_back(award);
    // The co-op daily's first arena is over, cleared or wiped: its try is used (CountCoopDaily).
    DailyRecord* opened = nullptr;
    for (DailyRecord& r : profile_.coop_daily) {
        if (!daily.empty() && r.date == daily && r.open) opened = &r;
    }
    if (opened != nullptr) opened->open = false;
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) {
        if (opened != nullptr) opened->open = true;
        cp->arenas.pop_back();
        cp->arenas.insert(cp->arenas.end(), dropped.begin(), dropped.end());
        if (cp->arenas.empty()) cp.reset();
        return saved;
    }
    // Achievements (rm/achievements.h): the arena counts as it is recorded, once (a retry returned above; a replay of an
    // arena the run counted before, from a save that went on, never counts again); saved again when it counted.
    // The stage's end lists what this arena earned (2026-12-21, the "Online: the same run as solo" workshop's V): its own.
    NoteOnlineAchievementsOf(epoch, arena);
    if (AchievementsCount() && award.rating && arena > cp->ach_counted) {
        cp->ach_counted = arena;
        ach_online_ = true;
        AchievementOnlineArena(character, award);
        ach_online_ = false;
        (void)SaveProfile("achievements");
    }
    return saved;
}

Status RunController::RecordOnlineResume(std::uint64_t epoch, bool host, std::string partner, std::string resume, std::string own) {
    auto& cp = profile_.online_run;
    if (!epoch || !cp || cp->first_epoch != epoch || own.empty() || (host && resume.empty()))
        return Status::Error(ErrorCode::InvalidArgument, "no online run checkpoint to go on from");
    if (profile_.IsRunBanked(OnlineBankId(epoch))) return Status::Error(ErrorCode::WrongPhase, "the online run is banked");
    const OnlineRunCheckpoint previous = *cp;
    cp->host = host;
    cp->partner = std::move(partner);
    cp->resume = host ? std::move(resume) : std::string();
    if (own != cp->own && !cp->own.empty()) cp->previous_own = std::move(cp->own);  // a new part: the last one kept
    cp->own = std::move(own);
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) *cp = previous;
    return saved;
}

Status RunController::KeepOnlinePart(std::uint64_t epoch, const std::string& own) {
    auto& cp = profile_.online_run;
    if (!cp || cp->first_epoch != epoch || own.empty() || (own != cp->own && own != cp->previous_own))
        return Status::Error(ErrorCode::InvalidArgument, "no such part of the online run to go on with");
    if (cp->previous_own.empty()) return Status::Success();
    const OnlineRunCheckpoint previous = *cp;
    cp->own = own;
    cp->previous_own.clear();
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) *cp = previous;
    return saved;
}

Result<RunSummary> RunController::BankOnlineEarnings(std::uint64_t epoch, bool completed) {
    RunSummary s;
    s.run_id = OnlineBankId(epoch);
    if (profile_.IsRunBanked(s.run_id)) { s.already_banked = true; return s; }
    const auto& cp = profile_.online_run;
    if (!cp || cp->first_epoch != epoch || cp->arenas.empty())
        return Status::Error(ErrorCode::NoActiveRun, "no matching online earnings checkpoint");
    const bool wiped = !cp->arenas.back().rating.has_value() && !cp->arenas.back().stop;
    // HostSession starts the default run length. A terminal view alone cannot
    // turn an unfinished route (including the unsupported boss exit) into a win.
    const auto& economy = content_->economy();
    const int length = economy.ladder.enabled && !economy.ladder.lengths.empty()
        ? economy.ladder.lengths.front().arenas : economy.run.arena_count;
    if (completed && (wiped || cp->arenas.size() < static_cast<std::size_t>(length)))
        return Status::Error(ErrorCode::WrongPhase, "the online run has not reached its final clear");
    s.character_id = cp->character_id;
    s.completed = completed;
    s.end_reason = completed ? "complete" : wiped ? "died" : "interrupted";
    std::int64_t clean = 0, ranks = 0;
    for (const auto& a : cp->arenas) {
        if (!Fits(s.credits_pending, a.credits) || !Fits(s.credits_pending + a.credits, a.stop_credits) || !Fits(s.total_kills, a.kills))
            return Status::Error(ErrorCode::InvalidAmount, "online earnings exceed the profile limits");
        s.credits_pending += a.credits + a.stop_credits;
        s.total_kills += a.kills;
        if (a.rating) {
            ++s.arenas_cleared;
            clean += a.no_damage;
            ranks += *a.rating == Rating::S;
        } else if (a.stop) {
            ++s.arenas_cleared;  // as solo's: a stop's result is one of the run's (BEST RUN, an Ascension climb's length)
        }
    }
    const auto& eco = content_->economy().credits;
    if (completed && !Fits(s.credits_pending, eco.run_complete_bonus))
        return Status::Error(ErrorCode::InvalidAmount, "online completion bonus exceeds the profile limits");
    const double partial = std::floor(static_cast<double>(s.credits_pending) * eco.death_rate);
    s.credits_banked = completed ? s.credits_pending + eco.run_complete_bonus :
        eco.death_rate == 1.0 ? s.credits_pending : static_cast<std::int64_t>(partial);
    // Ascension: the run's level pays more Credits (its arenas' awards were the plain economy's).
    s.ascension = cp->ascension;
    if (s.ascension > 0) {
        const double paid = std::round(static_cast<double>(s.credits_banked) * AscensionCreditsMult(s.ascension));
        if (paid >= 0.0 && paid < 9.0e15) s.credits_banked = static_cast<std::int64_t>(paid);
    }
    const auto& stats = profile_.stats;
    if (!Fits(stats.credits_earned, s.credits_banked) || !Fits(stats.total_kills, s.total_kills) ||
        !Fits(stats.no_damage_arenas, clean) || !Fits(stats.s_rank_arenas, ranks) ||
        !Fits(stats.runs_started, 1) || !Fits(completed ? stats.runs_completed : stats.runs_failed, 1) ||
        (completed && stats.runs_completed_as.contains(s.character_id) && !Fits(stats.runs_completed_as.at(s.character_id), 1)))
        return Status::Error(ErrorCode::InvalidAmount, "online run exceeds the profile counters");

    Profile previous = profile_;
    if (BankRunCredits(profile_, s.run_id, s.credits_banked) != TxResult::Applied)
        return Status::Error(ErrorCode::InvalidAmount, "online earnings exceed the credit balance");
    ++profile_.stats.runs_started;
    if (completed) {
        ++profile_.stats.runs_completed;
        ++profile_.stats.runs_completed_as[s.character_id];
    } else ++profile_.stats.runs_failed;
    profile_.stats.total_kills += s.total_kills;
    profile_.stats.credits_earned += s.credits_banked;
    s.previous_best_arena = static_cast<int>(profile_.stats.best_arena);  // the run's end's NEW BEST RUN (2026-12-21)
    profile_.stats.best_arena = std::max<std::int64_t>(profile_.stats.best_arena, s.arenas_cleared);
    profile_.stats.no_damage_arenas += clean;
    profile_.stats.s_rank_arenas += ranks;
    // Ascension (the user's pick for co-op: "A guest's win opens their next level only if it was their top"): a completed
    // run as long as a climbing length's, at this player's own top level, opens their next.
    if (completed && s.ascension > 0) {
        const EconomyConfig::Ascension& asc = economy.ascension;
        int climb = 0;
        for (const std::string& id : asc.climb_lengths) {
            if (const auto* l = economy.ladder.Find(id)) climb = climb == 0 ? l->arenas : std::min(climb, l->arenas);
        }
        if (climb > 0 && s.arenas_cleared >= climb) {
            int& won = profile_.ascension.won[s.character_id];
            won = std::max(won, s.ascension);
            const int open = AscensionOpen();
            if (s.ascension == open && open < AscensionLevels()) {
                profile_.ascension.open = open + 1;
                s.ascension_opened = open + 1;
                s.ladder_unlocks.push_back({LadderUnlock::Kind::Ascension, std::string(), 0, -1, open + 1});
            }
        }
    }
    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): each boss the two beat,
    // as solo's RecordBossBeaten keeps it: its class's key and its ladder length's (the length whose arena it was: easy or
    // hard), which open the hard bosses and the longer lengths as a solo win does.
    std::vector<std::string> fresh;
    for (std::size_t i = 0; i < cp->arenas.size(); ++i) {
        const int stage = cp->arenas[i].boss;
        const MapDef* map = stage >= 0 && cp->arenas[i].rating ? content_->FindMapByStage(stage) : nullptr;
        if (map == nullptr || !map->boss) continue;
        std::vector<std::string> keys{"boss:" + map->boss->unit_class};
        // A co-op daily's bosses open the ladder only when a solo daily's do (EconomyConfig::Daily::ladder).
        const bool ladderCounts = cp->daily_date.empty() || economy.daily.ladder;
        for (const auto& tier : economy.ladder.lengths) {
            if (!economy.ladder.enabled || !ladderCounts || tier.arenas != static_cast<int>(i) + 1) continue;
            if (stage == tier.easy_boss) keys.push_back(tier.id + ":easy");
            else if (tier.IsHard(stage)) keys.push_back(tier.id + ":hard");
        }
        for (auto& key : keys) {
            if (profile_.stats.bosses_beaten.insert(key).second) fresh.push_back(std::move(key));
        }
    }
    for (auto& unlock : LadderUnlocksFor(fresh)) s.ladder_unlocks.push_back(std::move(unlock));
    // DAILY FOR TWO (2026-12-20): the day's co-op record, as RecordDaily keeps a solo daily's: its score the arenas' sum (the
    // clears' scores, an unfinished arena's none), its best kept, apart from the solo daily's.
    if (!cp->daily_date.empty()) {
        std::int64_t score = 0;
        for (const auto& a : cp->arenas) score += a.score;
        s.daily_date = cp->daily_date;
        s.daily_score = score;
        s.daily_best_before = profile_.coop_daily_best ? profile_.coop_daily_best->score : 0;
        DailyRecord* record = nullptr;
        for (DailyRecord& r : profile_.coop_daily) {
            if (r.date == cp->daily_date) record = &r;
        }
        if (record == nullptr) {  // counted at its start on this PC (CountCoopDaily), or its day trimmed away since
            profile_.coop_daily.push_back(DailyRecord{});
            record = &profile_.coop_daily.back();
            record->date = cp->daily_date;
            record->attempts = 1;
            record->character_id = s.character_id;
            const DailyPlan plan = PlanDaily(*content_, cp->daily_date);
            record->skin_id = s.character_id == plan.character_id ? plan.skin_id : plan.partner_skin_id;
            record->length_id = plan.length_id;
            std::sort(profile_.coop_daily.begin(), profile_.coop_daily.end(),
                      [](const DailyRecord& a, const DailyRecord& b) { return a.date < b.date; });
            for (DailyRecord& r : profile_.coop_daily) {
                if (r.date == cp->daily_date) record = &r;
            }
        }
        s.daily_day_best_before = record->finished ? record->score : 0;
        if (!record->finished || score > record->score) {
            record->score = score;
            record->arenas_cleared = s.arenas_cleared;
            record->completed = completed;
        }
        record->finished = true;
        record->open = false;
        if (!profile_.coop_daily_best || score > profile_.coop_daily_best->score) profile_.coop_daily_best = *record;
    }
    profile_.online_run.reset();
    std::vector<Event> unlocks;
    s.unlocked = ApplyCharacterUnlocks(unlocks);
    const auto saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) { profile_ = std::move(previous); return saved; }
    for (auto& event : unlocks) {
        event.run_id = s.run_id;
        Emit(std::move(event));
    }
    Event ended;
    ended.type = EventType::RunEnded;
    ended.run_id = s.run_id;
    ended.Add("mode", "online").Add("completed", completed).Add("reason", s.end_reason)
        .Add("arenas_cleared", s.arenas_cleared).Add("kills", s.total_kills)
        .Add("credits_pending", s.credits_pending).Add("credits_banked", s.credits_banked)
        .Add("credits_balance", profile_.credits.balance());
    Emit(std::move(ended));
    NoteOnlineAchievementsOf(epoch, 0);  // the run's end's chips list them (2026-12-21)
    ach_online_ = true;
    AwardAchievements();  // achievements: the banked runs, kills, Credits and characters (saved when any)
    ach_online_ = false;
    return s;
}
}  // namespace rm
