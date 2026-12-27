#pragma once

// The run's end screen's data (nativemenu::RunEnd) from a run's summary: the user's Run End Refined canvas (2026-12-02,
// https://claude.ai/artifact/AoagZvpHkiz1S77oKLvgSo, "add the run complete"). The panel plays it (intermission_panel.cpp
// DrawRunEnd): WHAT YOU DID counting up, EVERY ARENA's letters landing as the points add up on the RANK bar, the rank
// stamping, then the CREDITS and what the run opened. mod.cpp adds the chips that need the game's content and the boards.
//
// The rank is the canvas's drawn answer: the run's points on the sum of its cleared arenas' pars, on an arena's marks (C, B,
// A, S, S+ at 40, 60, 80, 100 and 130 per cent). A run that fell is ranked on the arenas it cleared; the points of the one it
// fell in are shown, not ranked (the boards count them). A style run keeps its own rank on its stages' par.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "native_menu.h"
#include "rm/economy.h"
#include "rm/run_state.h"
#include "rm/score.h"
#include "stage_clear.h"

namespace rmre5::runend {

struct Inputs {
    std::uint32_t id = 0;
    std::array<double, 5> marks{0.4, 0.6, 0.8, 1.0, 1.3};  // the economy's rating.score.marks
    std::vector<std::string> arenaNames;  // the summary's arenas' names as shown ("" unknown)
    std::string finalArena;               // the map it ended on, as shown ("" unknown)
    double deathRate = 0.5;               // the economy's credits.death_rate
    std::int64_t balance = -1;            // the Credits after it (-1 unknown)
    std::string dailyNext;                // a daily run's: "Next daily in 8H 54M." (daily_clock.h; "" none)
    std::string randomWho;                // a RANDOM pick's (RunSummary::random_seats): "Chris, Safari" ("" none or unknown)
    // A daily played in a mod's outfit (the Daily Run with Modded Characters workshop's qp-credit, 2026-12-27): the mod's
    // name as shown ("LEON DEFINITIVE EDITION") and its makers ("kreed, izacky"); "" none.
    std::string dailyMod, dailyModBy;
};

// "41:37", "1:28:14".
inline std::string Duration(double seconds) {
    const long long s = std::max(0LL, std::llround(seconds));
    char text[32];
    if (s >= 3600) std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld", s / 3600, (s / 60) % 60, s % 60);
    else std::snprintf(text, sizeof(text), "%lld:%02lld", s / 60, s % 60);
    return text;
}

inline std::string Plural(std::int64_t n, const char* one, const char* many) {
    return rm::score::FormatPoints(n) + " " + (n == 1 ? one : many);
}

// The panel's title: RUN COMPLETE, RUN OVER, "17 ARENAS DEEP" (an endless run), STYLE RUN COMPLETE or OVER.
inline std::string Title(const rm::RunSummary& s) {
    if (s.style) return s.completed ? "STYLE RUN COMPLETE" : "STYLE RUN OVER";
    if (s.endless) return std::to_string(s.arenas_cleared) + (s.arenas_cleared == 1 ? " ARENA DEEP" : " ARENAS DEEP");
    return s.completed ? "RUN COMPLETE" : "RUN OVER";
}

// An arena's letter as its stage's end gave it: S+, else its rating (a death's C included); a style stage's by its marks.
inline std::string ArenaLetter(const rm::ArenaResult& a, int& colour) {
    if (a.style) {
        colour = std::clamp(a.style_marks, 0, 5);
        return colour > 0 ? rm::score::MarkLetter(colour) : std::string();
    }
    colour = a.plus ? 5 : static_cast<int>(4 - std::min<std::size_t>(3, rm::RatingIndex(a.rating)));
    return a.plus ? std::string("S+") : std::string(rm::RatingName(a.rating));
}

inline nativemenu::RunEnd Build(const rm::RunSummary& s, const Inputs& in) {
    nativemenu::RunEnd e;
    e.id = in.id;
    const char* unit = s.style ? "stage" : "arena";
    const char* units = s.style ? "stages" : "arenas";
    const std::string Unit = s.style ? "STAGE " : "ARENA ";
    const int reached = s.arenas_cleared + 1;  // the one a run that fell ended in

    // RANK.
    std::int64_t points = 0, par = 0;
    for (const rm::ArenaResult& a : s.arenas) {
        points += a.score;
        par += a.score_par;
    }
    if (s.style) {
        e.points = s.style_points;
        e.par = s.style_par;
        e.marks = stageclear::Marks(e.par, in.marks);
        e.passed = std::clamp(s.style_marks, 0, 5);
        e.rankHead = "STYLE RANK";
    } else {
        e.points = points;
        e.par = par;
        e.marks = stageclear::Marks(par, in.marks);
        e.passed = stageclear::Passed(points, e.marks);
        e.rankHead = s.completed ? "RUN RANK" : "RANK ON THE ARENAS CLEARED";
    }
    e.rank = e.passed > 0 ? rm::score::MarkLetter(e.passed) : std::string();
    e.rankArgb = stageclear::kRankArgb[static_cast<std::size_t>(e.passed)];
    e.pointsSub = s.completed || s.style ? std::string("points") : "points in " + Plural(s.arenas_cleared, unit, units);
    if (e.par > 0) {
        const long long percent = std::llround(100.0 * static_cast<double>(e.points) / static_cast<double>(e.par));
        e.parLine = "par " + rm::score::FormatPoints(e.par) + " (" + std::to_string(percent) + "%)";
        e.note = stageclear::Distance(e.points, e.marks, stageclear::Passed(e.points, e.marks));
    } else {
        e.note = s.arenas_cleared == 0 ? "No " + std::string(unit) + " cleared, no rank." : "No par to rank it on.";
    }
    if (!s.style && s.unfinished && s.unfinished_points > 0) {
        e.note2 = Unit + std::to_string(reached) + "'s " + rm::score::FormatPoints(s.unfinished_points) +
                  " not ranked; the boards count them: " + rm::score::FormatPoints(s.run_score) + ".";
    }

    // WHAT YOU DID.
    using Tile = nativemenu::RunEnd::Tile;
    if (s.endless) e.tiles.push_back(Tile{"ARENAS CLEARED", "", "", s.arenas_cleared, false});
    else e.tiles.push_back(Tile{s.style ? "STAGES" : "ARENAS", std::to_string(s.arenas_cleared) + " / " + std::to_string(s.arena_count), "", -1, false});
    e.tiles.push_back(Tile{"TIME", Duration(s.time_seconds), "", -1, false});
    e.tiles.push_back(Tile{"KILLS", "", "", s.total_kills, false});
    int clean = 0;
    const rm::ArenaResult* best = nullptr;
    int fought = 0;  // arenas, not "?" stops (rm/stops.h)
    for (const rm::ArenaResult& a : s.arenas) {
        if (!a.stop_id.empty()) continue;
        ++fought;
        if (a.no_damage) ++clean;
        if (best == nullptr || a.score > best->score) best = &a;
    }
    e.tiles.push_back(Tile{s.style ? "NO-HIT STAGES" : "NO-HIT ARENAS", "", "", clean, false});
    if (best != nullptr && best->score > 0) {
        e.tiles.push_back(Tile{s.style ? "BEST STAGE" : "BEST ARENA", "", (best->boss ? "BOSS " : Unit) + std::to_string(best->arena),
                               best->score, false});
    } else {
        e.tiles.push_back(Tile{s.style ? "BEST STAGE" : "BEST ARENA", "-", "", -1, false});
    }
    e.tiles.push_back(Tile{"NAIRA EARNED", "", s.supplies_spent > 0 ? rm::NairaText(s.supplies_spent) + " SPENT" : std::string(),
                           s.supplies_earned, true});

    // EVERY ARENA: those cleared, the one it ended in, those not reached.
    for (std::size_t i = 0; i < s.arenas.size(); ++i) {
        const rm::ArenaResult& a = s.arenas[i];
        nativemenu::RunEnd::Arena cell;
        if (!a.stop_id.empty()) {
            // A "?" stop: its name, no letter, no points.
            cell.label = "STOP " + std::to_string(a.arena);
            cell.name = a.stop_title;
            cell.letter = "?";
            cell.argb = 0xFFF08A24u;
            cell.points = "-";
            e.arenas.push_back(std::move(cell));
            continue;
        }
        int colour = 0;
        cell.letter = ArenaLetter(a, colour);
        cell.argb = stageclear::kRankArgb[static_cast<std::size_t>(std::clamp(colour, 0, 5))];
        cell.label = (a.boss ? std::string("BOSS ") : Unit) + std::to_string(a.arena);
        cell.name = i < in.arenaNames.size() ? in.arenaNames[i] : std::string();
        cell.score = a.score;
        cell.points = rm::score::FormatPoints(a.score);
        cell.boss = a.boss;
        e.arenas.push_back(std::move(cell));
    }
    if (!s.completed && (s.endless || reached <= s.arena_count)) {
        nativemenu::RunEnd::Arena cell;
        cell.label = Unit + std::to_string(reached);
        cell.name = in.finalArena;
        cell.letter = s.end_reason == "died" ? "DOWN" : "LEFT";
        cell.points = s.unfinished ? rm::score::FormatPoints(s.unfinished_points) : std::string("-");
        cell.fell = true;
        e.arenas.push_back(std::move(cell));
        for (int n = reached + 1; !s.endless && n <= s.arena_count; ++n) {
            nativemenu::RunEnd::Arena later;
            later.label = Unit + std::to_string(n);
            later.name = "not reached";
            later.points = "-";
            later.later = true;
            e.arenas.push_back(std::move(later));
        }
    }

    // CREDITS.
    using Term = nativemenu::RunEnd::Term;
    const std::string balance = in.balance >= 0 ? "balance " + rm::score::FormatPoints(in.balance) : std::string();
    if (s.style) {
        e.creditsTotal = "NO CREDITS";
        e.creditsNote = "A style run plays for its rank alone.";
    } else if (s.credits_pending <= 0) {
        e.creditsTotal = "NO CREDITS";
        e.creditsNote = "This run earned none.";
    } else {
        e.credits.push_back(Term{"", rm::score::FormatPoints(s.credits_pending), "EARNED IN " + std::to_string(fought) +
                                                                                     (fought == 1 ? " ARENA" : " ARENAS")});
        if (s.completed) {
            const std::int64_t bonus = std::max<std::int64_t>(0, s.credits_banked - s.credits_pending);
            if (bonus > 0) e.credits.push_back(Term{"+", rm::score::FormatPoints(bonus), "FINISHED"});
        } else {
            const std::string kept = std::fabs(in.deathRate - 0.5) < 1e-9 ? std::string("1/2")
                                                                           : std::to_string(std::llround(in.deathRate * 100.0)) + "%";
            e.credits.push_back(Term{"x", kept, s.end_reason == "died" ? "A DEATH KEEPS HALF" : "A RUN LEFT KEEPS HALF"});
            if (std::fabs(in.deathRate - 0.5) >= 1e-9) e.credits.back().label = "A FALL KEEPS THIS MUCH";
        }
        e.creditsTotal = Plural(s.credits_banked, "CREDIT BANKED", "CREDITS BANKED");
        e.creditsNote = balance;
    }
    if (e.credits.empty() && !balance.empty() && !s.style) e.creditsNote += " " + balance + ".";

    // The chips this summary alone says: a new best, the daily, a style run's best.
    using Chip = nativemenu::RunEnd::Chip;
    constexpr std::uint32_t kGreen = 0xFFA6D46Fu, kGold = 0xFFF08A24u;
    if (!s.style && !s.already_banked && s.arenas_cleared > s.previous_best_arena) {
        e.badges.push_back(Chip{s.endless ? "DEEPEST YET" : "NEW BEST RUN",
                                s.previous_best_arena > 0 ? "Your record was " + Plural(s.previous_best_arena, "arena", "arenas") + "."
                                                          : std::string("Your first record."),
                                "medal", kGreen});
    }
    if (!s.daily_date.empty()) {
        const bool newBest = s.daily_score > s.daily_best_before;
        // The countdown to the next one (the QoL Ideas workshop's quick pick: "that's the moment you're wondering").
        e.badges.push_back(Chip{"DAILY RUN   " + rm::score::FormatPoints(s.daily_score) + (newBest ? "   NEW BEST" : ""),
                                (newBest ? std::string("Your best daily run yet.")
                                         : "Your best daily run: " + rm::score::FormatPoints(s.daily_best_before) + ".") +
                                    (in.dailyNext.empty() ? std::string() : "  " + in.dailyNext),
                                "clock", newBest ? kGreen : kGold});
        if (!in.dailyMod.empty()) {
            e.badges.push_back(Chip{"MOD   " + in.dailyMod,
                                    in.dailyModBy.empty() ? std::string("The day's outfit.") : "Made by " + in.dailyModBy + ".", "star", kGold});
        }
    }
    if (s.style) {
        const bool newBest = s.style_points > s.style_best_before;
        e.badges.push_back(Chip{newBest ? "NEW BEST STYLE RUN" : "STYLE RUN",
                                newBest ? (s.style_best_before > 0 ? "Your best was " + rm::score::FormatPoints(s.style_best_before) + "."
                                                                   : std::string("Your first style run."))
                                        : "Your best: " + rm::score::FormatPoints(s.style_best_before) + " points.",
                                "star", newBest ? kGreen : kGold});
    }
    // RANDOM (the Random Character and Skin workshop's "a chip on the run's end"): who plays was drawn as the run started.
    if (s.random_seats != 0) {
        e.badges.push_back(Chip{"RANDOM PICK",
                                in.randomWho.empty() ? std::string("Drawn as the run started.")
                                                     : "Drawn as the run started: " + in.randomWho + ".",
                                "dice", kGold});
    }

    // How it ended.
    if (s.completed) {
        const bool boss = !s.arenas.empty() && s.arenas.back().boss;
        const std::string last = s.arenas.empty() || in.arenaNames.size() < s.arenas.size() ? std::string() : in.arenaNames.back();
        e.ending = s.style ? std::string("Every stage of the style run played.")
                   : boss && !last.empty() ? "The boss of " + last + " is dead. Every arena of the run cleared."
                                           : std::string("Every arena of the run cleared.");
        e.endingIcon = "trophy";
    } else {
        e.ending = std::string(s.end_reason == "died" ? "Killed" : "Ended") + " in " + unit + " " + std::to_string(reached) +
                   (in.finalArena.empty() ? "" : ", " + in.finalArena);
        if (s.unfinished) {
            e.ending += ": " + stageclear::Clock(s.unfinished_seconds) + " in, " + Plural(s.unfinished_kills, "kill", "kills") + ", " +
                        Plural(s.unfinished_points, "point", "points");
        }
        e.ending += ".";
        e.endingIcon = "last_stand";
    }
    return e;
}

}  // namespace rmre5::runend
