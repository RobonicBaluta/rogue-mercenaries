#include "rm/ascension.h"
#include "rm/receipt.h"
#include "rm/run_controller.h"
#include "rm/stops.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
    // This player's kills by kind (2026-12-21): none above the team's kills, none at all when not said.
    if (a.kinds) {
        for (const int n : {a.own_headshots, a.own_melee, a.own_explosive, a.own_handgun})
            if (n < 0 || n > a.kills) return false;
    } else if (a.own_headshots || a.own_melee || a.own_explosive || a.own_handgun || a.own_other || a.own_hit) {
        return false;
    }
    // The arena's row on the boards (2026-12-21): a map's stage or none, its time and the team's hits.
    if (a.stage < -1 || a.stage > 65535 || !std::isfinite(a.seconds) || a.seconds < 0.0 || a.seconds > 1.0e7 || a.hits < 0 ||
        a.hits > 1000000) return false;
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
    if (a.nightmare && a.boss < 0) return false;  // a Nightmare beaten is a boss beaten (NIGHTMARE online, 2026-12-23)
    // GIANT SLAYERS (2026-12-25): both players on El Gigante's back, in his arena beaten.
    if (a.both_climbed && (a.boss < 0 || !content.economy().project_bingo.IsGiant(a.boss))) return false;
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

void RunController::NoteOnlineMovement(std::uint64_t epoch) {
    if (!epoch || !enhanced_movement_) return;
    online_em_epoch_ = epoch;
    auto& cp = profile_.online_run;
    if (!cp || cp->first_epoch != epoch || cp->enhanced_movement) return;
    cp->enhanced_movement = true;
    (void)SaveProfile("online_movement");
}

Status RunController::RecordOnlineEarnings(std::uint64_t epoch, std::string_view character, int arena,
                                          const OnlineArenaEarnings& award, bool replay, int ascension, std::string_view daily,
                                          bool unranked, const OnlineArenaFeats* feats) {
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
        cp->nightmares = content_->economy().nightmare.enabled;  // NIGHTMARE online (2026-12-23): the run plans them
    }
    cp->arenas.push_back(award);
    if (online_em_epoch_ == epoch) cp->enhanced_movement = true;
    // Ascension's kept curse online (2026-12-28, "Online: the next batch"): an arena cleared (not cut short) in a run whose level
    // has a Cursed start lets go of this PC's player's, as solo's ReleaseKeptCurse; a split-screen partner's stays.
    auto& keptCurse = profile_.ascension.kept_curse;
    const std::vector<std::string> keptBefore = keptCurse;
    if (award.rating && !award.cut && !keptCurse.empty() && !keptCurse.front().empty() &&
        ResolveAscension(content_->economy().ascension, cp->ascension).cursed_start) {
        keptCurse.front().clear();
        while (!keptCurse.empty() && keptCurse.back().empty()) keptCurse.pop_back();
    }
    const bool wasUnranked = cp->unranked;
    if (unranked) cp->unranked = true;  // UNRANKED (the host's pick): once marked, the run never posts
    // The co-op daily's first arena is over, cleared or wiped: its try is used (CountCoopDaily).
    DailyRecord* opened = nullptr;
    for (DailyRecord& r : profile_.coop_daily) {
        if (!daily.empty() && r.date == daily && r.open) opened = &r;
    }
    if (opened != nullptr) opened->open = false;
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) {
        if (opened != nullptr) opened->open = true;
        keptCurse = keptBefore;
        cp->unranked = wasUnranked;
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
        AchievementOnlineArena(character, award, feats);
        ach_online_ = false;
        (void)SaveProfile("achievements");
    }
    return saved;
}

Status RunController::KeepOnlineCurse(std::string_view curse) {
    const std::vector<std::string>& list = content_->stops().curses;
    if (curse.empty() || std::find(list.begin(), list.end(), curse) == list.end())
        return Status::Error(ErrorCode::UnknownId, "'" + std::string(curse) + "' is not one of the stops' curses");
    auto& kept = profile_.ascension.kept_curse;
    if (!kept.empty() && kept.front() == curse) return Status::Success();
    const std::vector<std::string> before = kept;
    if (kept.empty()) kept.resize(1);
    kept.front() = std::string(curse);
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) kept = before;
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

Status RunController::RecordOnlineFight(std::uint64_t epoch, std::string fight) {
    auto& cp = profile_.online_run;
    if (!epoch || !cp || cp->first_epoch != epoch || cp->own.empty())
        return Status::Error(ErrorCode::InvalidArgument, "no online run part to keep the fight with");
    if (profile_.IsRunBanked(OnlineBankId(epoch))) return Status::Error(ErrorCode::WrongPhase, "the online run is banked");
    if (fight == cp->fight) return Status::Success();
    std::string before = std::exchange(cp->fight, std::move(fight));
    const Status saved = store_ ? store_->Save(profile_) : Status::Success();
    if (!saved.ok()) cp->fight = std::move(before);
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

// The run as this PC's record has it, for its board record (2026-12-21, the workshop's L): each arena's result as the host's
// clear said it (its map, letter, points, time, kills, the team's hits), a stop's place as solo's stop result, and the arena
// the team wiped in as the unfinished one (its kills and time; no points: an online wipe sends none); the run's length and
// arenas (`arenas` as the host's run end says them, 13 with the finale; else its length's from economy.json's ladder, else
// `fallback`) and its totals.
void RunController::OnlineRecordArenas(const OnlineRunCheckpoint& cp, bool wiped, const std::string& length, int arenas,
                                       int fallback, RunSummary& s) const {
    const auto& ladder = content_->economy().ladder;
    s.length_id = length == "endless" ? ladder.endless.id : length;
    s.endless = length == "endless";
    s.arena_count = fallback;
    if (const auto* l = !s.endless && !length.empty() ? ladder.Find(length) : nullptr) s.arena_count = l->arenas;
    if (arenas > 0) s.arena_count = arenas;
    for (std::size_t i = 0; i < cp.arenas.size(); ++i) {
        const OnlineArenaEarnings& a = cp.arenas[i];
        const MapDef* map = a.stage >= 0 ? content_->FindMapByStage(a.stage) : nullptr;
        if (wiped && i + 1 == cp.arenas.size()) {
            s.unfinished = true;
            s.final_arena = map != nullptr ? map->name : std::string();
            s.unfinished_seconds = a.seconds;
            s.unfinished_kills = a.kills;
            s.time_seconds += a.seconds;
            break;
        }
        ArenaResult r;
        r.arena = static_cast<int>(i) + 1;
        if (a.stop) {
            r.stop_id = "stop";  // a "?" stop's place: no fight (the record has no name for it)
            s.arenas.push_back(std::move(r));
            continue;
        }
        r.arena_name = map != nullptr ? map->name : std::string();
        r.boss = a.boss >= 0;  // its own boss beaten there (a champion fight's arena is a regular one)
        r.rating = a.rating.value_or(Rating::C);
        r.plus = a.plus;
        r.cut = a.cut;
        r.no_damage = a.no_damage;
        r.time_seconds = a.seconds;
        r.kills = a.kills;
        r.hits = a.hits;
        r.score = a.score;
        s.run_score += a.score;
        s.time_seconds += a.seconds;
        s.arenas.push_back(std::move(r));
    }
}

achievements::RunFacts RunController::OnlineRunFeatFacts(const OnlineRunCheckpoint& cp, std::string_view character, bool completed,
                                                         const OnlineRunFacts& facts) const {
    achievements::RunFacts f;
    f.character = std::string(character);
    f.length = facts.length;
    f.completed = completed;
    // A wipe ends the record with the arena it happened in (no rating, no stop): died, and a run that died in its first arena
    // went that arena's seconds (quick_death).
    const bool wiped = !cp.arenas.empty() && !cp.arenas.back().rating && !cp.arenas.back().stop;
    f.died = !completed && wiped;
    if (f.died && cp.arenas.size() == 1) f.first_arena_seconds = cp.arenas.front().seconds;
    f.arenas_cleared = 0;
    bool all_plus = true, kinds = true, other = false;
    int handgun = 0;
    for (const OnlineArenaEarnings& a : cp.arenas) {
        if (a.stop) continue;
        kinds = kinds && a.kinds;
        f.hit = f.hit || a.own_hit;
        other = other || a.own_other;
        handgun += a.own_handgun;
        f.kills += a.own_kills >= 0 ? a.own_kills : a.kills;
        if (a.cut) {
            all_plus = false;
            continue;
        }
        if (!a.rating) continue;  // the arena the team wiped in: no arena cleared (solo's results have none for it)
        ++f.arenas_cleared;
        all_plus = all_plus && a.plus;
    }
    f.all_splus = all_plus && f.arenas_cleared > 0;
    // An arena whose kinds were not said (an older record) leaves the run's own facts unknown: as solo's resumed run.
    if (!kinds) f.hit = true;
    f.handgun_only = kinds && !other && handgun > 0;
    // This PC's count of its player's heals (every achievement online, 2026-12-28; a run that went on from a save is at least
    // one, as solo's resumed run: the adapter's): unknown counts as one.
    f.heals = facts.heals < 0 ? 1 : facts.heals;
    f.stats_full = facts.stats_full;
    f.top_level = facts.top_level;
    f.random = facts.random;
    f.bought = facts.bought;
    f.curses = facts.curses;
    f.naira_left = facts.naira_left;
    return f;
}

void RunController::QueueOnlineReceipt(RunSummary& s, bool host, std::string_view partner, bool developer, int players, int seat) {
    s.rules_changed = s.rules_changed || !rules_changed_.empty();
    s.receipt = MakeOnlineReceipt(s, receipt_context_, developer, host, partner, players, seat);
    // As solo's (EndRun): a fan map the mod does not name goes on the boards as "Fan map", never a player's own folder's name
    // (online since 2026-12-28: the fan maps both PCs have).
    for (ReceiptArena& a : s.receipt.arenas) {
        if (!a.map.empty() && !OurMapName(a.map)) a.map = "Fan map";
    }
    s.receipt_refusal = ReceiptRefusal(s.receipt);
    s.receipt_queued = false;
    if (!s.receipt_refusal.empty()) return;
    auto& outbox = profile_.leaderboard_outbox;
    for (const std::string& queued : outbox) {
        const auto r = ParseReceipt(queued);
        if (r && r->run_id == s.receipt.run_id) {  // queued once
            s.receipt_queued = true;
            return;
        }
    }
    outbox.push_back(SerializeReceipt(s.receipt));
    if (outbox.size() > kOutboxMax) outbox.erase(outbox.begin(), outbox.end() - static_cast<std::ptrdiff_t>(kOutboxMax));
    s.receipt_queued = true;
    (void)SaveProfile("leaderboard");
}

Result<RunSummary> RunController::BankOnlineEarnings(std::uint64_t epoch, bool completed, const OnlineRunFacts* facts) {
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
    OnlineRecordArenas(*cp, wiped, facts != nullptr ? facts->length : std::string(), facts != nullptr ? facts->arena_count : 0,
                       length, s);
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
    // A Nightmare beaten at the run's last arena (2026-12-28, "Online: the next batch"): no reward follows it, so the run's
    // Credits grow by last_credits_mult, as solo's CompleteArena grows them. Each PC from its own record of the run: its last
    // arena a Nightmare beaten, as the host's clear said it (OnlineArenaEarnings::nightmare), each arena's own amount checked
    // against the plain economy as ever (MatchesEconomy). An endless run has no last arena; a run that stopped none won.
    const double nightmareMult = economy.nightmare.pay.last_credits_mult;
    if (const OnlineArenaEarnings& last = cp->arenas.back();
        completed && !s.endless && nightmareMult > 1.0 && last.nightmare && last.boss >= 0 && last.rating && !last.cut) {
        const double grown = std::round(static_cast<double>(s.credits_pending) * (nightmareMult - 1.0));
        if (!(grown >= 0.0 && grown < 9.0e15) || !Fits(s.credits_pending, static_cast<std::int64_t>(grown)))
            return Status::Error(ErrorCode::InvalidAmount, "online Nightmare Credits exceed the profile limits");
        s.nightmare_credits = static_cast<std::int64_t>(grown);
        s.credits_pending += s.nightmare_credits;
    }
    // Never fewer arenas than it cleared (the boards refuse that): a run whose length was not known went on past the first's.
    if (!s.endless) s.arena_count = std::max(s.arena_count, s.arenas_cleared);
    const auto& eco = content_->economy().credits;
    if (completed && !Fits(s.credits_pending, eco.run_complete_bonus))
        return Status::Error(ErrorCode::InvalidAmount, "online completion bonus exceeds the profile limits");
    const double partial = std::floor(static_cast<double>(s.credits_pending) * eco.death_rate);
    s.credits_banked = completed ? s.credits_pending + eco.run_complete_bonus :
        eco.death_rate == 1.0 ? s.credits_pending : static_cast<std::int64_t>(partial);
    // Ascension: the run's level pays more Credits (its arenas' awards were the plain economy's).
    s.ascension = cp->ascension;
    s.unranked = cp->unranked;  // the host picked UNRANKED: QueueOnlineReceipt keeps it out of the outbox
    s.enhanced_movement = cp->enhanced_movement;  // Posting an untouched old save must ignore today's switch.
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

    // The run's end's achievements (2026-12-21, the workshop's L): its feats from this PC's record of the run, before the
    // record goes; its counters (a marathon won, a co-op daily played) saved with the banking.
    std::optional<achievements::RunFacts> feats;
    if (facts != nullptr && AchievementsCount()) feats = OnlineRunFeatFacts(*cp, s.character_id, completed, *facts);
    Profile previous = profile_;
    if (BankRunCredits(profile_, s.run_id, s.credits_banked) != TxResult::Applied)
        return Status::Error(ErrorCode::InvalidAmount, "online earnings exceed the credit balance");
    if (feats) {
        if (completed && economy.ladder.enabled && feats->length == "marathon") CountAchievement("marathons_as:" + s.character_id);
        if (!cp->daily_date.empty()) CountAchievement("dailies");
        // WHEEL OF FORTUNE (every achievement online, 2026-12-28): a won run as RANDOM's draw, each character once, as solo's.
        if (completed && feats->random && profile_.achievements.counters.count("random_win:" + s.character_id) == 0) {
            CountAchievement("random_win:" + s.character_id);
            CountAchievement("random_wins");
        }
    }
    ++profile_.stats.runs_started;
    if (completed) {
        ++profile_.stats.runs_completed;
        ++profile_.stats.runs_completed_as[s.character_id];
    } else ++profile_.stats.runs_failed;
    // A free Credits crate (rm/crates.h, qp-free): a Marathon won together, the week's first daily (DAILY FOR TWO's too).
    if (!receipt_context_.unlocked) {
        if (completed && facts != nullptr && facts->length == "marathon" && crates::GiveFree(profile_, crates::FreeReason::Marathon, s.run_id))
            ++s.free_crates;
        if (!cp->daily_date.empty() && crates::GiveFree(profile_, crates::FreeReason::Week, crates::IsoWeek(cp->daily_date))) ++s.free_crates;
    }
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
        std::vector<std::string> keys{map->boss->Key()};  // a mod's boss by its form, as solo's ("boss:el_gigante")
        // A co-op daily's bosses open the ladder only when a solo daily's do (EconomyConfig::Daily::ladder).
        const bool ladderCounts = cp->daily_date.empty() || economy.daily.ladder;
        for (const auto& tier : economy.ladder.lengths) {
            if (!economy.ladder.enabled || !ladderCounts || tier.arenas != static_cast<int>(i) + 1) continue;
            // A Nightmare is the length's hard win, whoever its boss, and in a run that plans them any other boss of it its easy
            // one (NIGHTMARE online, 2026-12-23: as solo's RecordBossBeaten; an online run with its bosses plans Nightmares as
            // solo's does, RunController::NightmareRuns). A run begun before them: the boss says which.
            if (cp->arenas[i].nightmare) keys.push_back(tier.id + ":hard");
            else if (stage == tier.easy_boss || (cp->nightmares && tier.IsHard(stage))) keys.push_back(tier.id + ":easy");
            else if (tier.IsHard(stage)) keys.push_back(tier.id + ":hard");
        }
        if (cp->arenas[i].nightmare) keys.push_back(nightmare::BeatenKey(map->boss->unit_class));  // the achievements'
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
    if (feats) {
        const std::size_t before = ach_queue_.size();
        AwardAchievementsNow(achievements::RunFeats(*feats));  // the run's end's feats (2026-12-21)
        if (ach_queue_.size() != before) (void)SaveProfile("achievements");
    }
    ach_online_ = false;
    return s;
}
}  // namespace rm
