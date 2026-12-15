#pragma once

// The stage's end screen's data (nativemenu::StageClear) from a stage's result, offline (mod.cpp) and online
// (online_stage_ui.h): the user's Stage Clear Screen page (2026-12-01, https://claude.ai/artifact/LBCfXD2vgD4eQ5KLxMCd9x),
// "Build it as shown", and "also add the points and rank bar on normal runs". The panel plays it (intermission_panel.cpp
// DrawStageClear): TIME UP for a style stage, WHAT YOU DID counting up, the POINTS adding up, the RANK bar filling.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "native_menu.h"
#include "rm/economy.h"
#include "rm/score.h"

namespace rmre5::stageclear {

// The ranks' colours (0xAARRGGBB; the HUD's rank badge, mod.cpp RatingColour): none, C, B, A, S, S+.
inline constexpr std::array<std::uint32_t, 6> kRankArgb{0xFF8E7360u, 0xFFBEBEBEu, 0xFF6EAAFFu, 0xFF78DC78u, 0xFFFFCE54u, 0xFFFFCE54u};

// "1:52".
inline std::string Clock(double seconds) {
    const long long s = std::max(0LL, std::llround(seconds));
    char text[24];
    std::snprintf(text, sizeof(text), "%lld:%02lld", s / 60, s % 60);
    return text;
}

// The points each mark (C, B, A, S, S+) needs on `par`, rounded as the grades round them (rm::score::GradeOf,
// rm::style::GradeOf); none without a par.
inline std::array<std::int64_t, 5> Marks(std::int64_t par, const std::array<double, 5>& fractions) {
    std::array<std::int64_t, 5> out{};
    if (par <= 0) return out;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = static_cast<std::int64_t>(std::llround(static_cast<double>(par) * fractions[i]));
    return out;
}

// The marks `points` passed (0..5); none without a par.
inline int Passed(std::int64_t points, const std::array<std::int64_t, 5>& marks) {
    if (marks[0] <= 0) return 0;
    int passed = 0;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        if (points >= marks[i]) passed = static_cast<int>(i) + 1;
    }
    return passed;
}

// Under the bar: how far the next mark was ("819 short of S"), or how far past S+ ("1,204 past S+").
inline std::string Distance(std::int64_t points, const std::array<std::int64_t, 5>& marks, int passed) {
    if (marks[0] <= 0) return "";
    if (passed >= 5) return rm::score::FormatPoints(points - marks[4]) + " past S+";
    return rm::score::FormatPoints(marks[static_cast<std::size_t>(std::max(0, passed))] - points) + " short of " +
           rm::score::MarkLetter(passed + 1);
}

// A normal arena's end (offline or online): its time, kills, best chain and hits (or, unknown, the damage), its Naira and
// Credits; its score's parts; the bar on its par (none: no par, Score climb off) to the rank it got.
struct ArenaInputs {
    double seconds = 0.0;
    int kills = 0;
    int bestChain = -1;  // -1: not known (online)
    int hits = -1;       // -1: not known (online): the damage taken instead
    double damage = 0.0;
    std::int64_t naira = 0, credits = 0;
    std::int64_t score = 0, par = 0, untouched = 0, quick = 0, finisher = 0;
    std::array<double, 5> marks{0.4, 0.6, 0.8, 1.0, 1.3};
    double chainSeconds = 3.5;
    rm::Rating rating = rm::Rating::C;
    bool plus = false;
    int deaths = 0;
    // Bonus Time's cards (rm::ArenaResult): none given, no row.
    int bonusGiven = 0, bonusDone = 0, bonusMissed = 0;
    std::int64_t bonusPoints = 0, bonusNaira = 0;
};

inline nativemenu::StageClear Arena(const ArenaInputs& in, std::uint32_t id) {
    nativemenu::StageClear s;
    s.id = id;
    using Line = nativemenu::StageClear::Line;
    s.did.push_back(Line{"TIME", "", Clock(in.seconds), "", -1, -1, false});
    s.did.push_back(Line{"KILLS", "", "", "", in.kills, -1, false});
    if (in.bestChain >= 0) {
        char sub[48];
        std::snprintf(sub, sizeof(sub), "kills %.4g seconds apart or less", in.chainSeconds);
        s.did.push_back(Line{"BEST CHAIN", sub, "", "", in.bestChain, -1, false});
    }
    if (in.hits >= 0) s.did.push_back(Line{"HITS TAKEN", "", "", "", in.hits, -1, false});
    else s.did.push_back(Line{"DAMAGE TAKEN", "", "", "", static_cast<std::int64_t>(std::ceil(std::max(0.0, in.damage))), -1, false});
    s.did.push_back(Line{"NAIRA", "", "", "+", in.naira, -1, true});
    s.did.push_back(Line{"CREDITS", "", "", "+", in.credits, -1, false});
    if (in.bonusGiven > 0) {
        // The user's quick pick (Hourglasses everywhere, 2026-12-15): "BONUS TIME: cards done and missed, and what they paid".
        // The done of the given in the number itself: the small line is left out when a full list has no room for it.
        std::string sub;
        const auto add = [&sub](const std::string& part) { sub += (sub.empty() ? "" : ", ") + part; };
        if (in.bonusMissed > 0) add(std::to_string(in.bonusMissed) + " missed");
        if (in.bonusPoints > 0) add("+" + rm::score::FormatPoints(in.bonusPoints) + " points");
        if (in.bonusNaira > 0) add("+" + rm::NairaText(in.bonusNaira));
        s.did.push_back(Line{"BONUS TIME", sub, std::to_string(in.bonusDone) + " OF " + std::to_string(in.bonusGiven), "", -1, -1, false});
    }
    const std::int64_t bonuses = in.untouched + in.quick + in.finisher;
    if (in.par > 0) {
        s.parts.push_back({"KILL POINTS", std::max<std::int64_t>(0, in.score - bonuses - in.bonusPoints)});
        s.parts.push_back({"UNTOUCHED", in.untouched});
        s.parts.push_back({"QUICK", in.quick});
        s.parts.push_back({"FINISHER", in.finisher});
        if (in.bonusPoints > 0) s.parts.push_back({"BONUS TIME", in.bonusPoints});
    }
    s.points = in.score;
    s.par = in.par;
    s.marks = Marks(in.par, in.marks);
    s.passed = Passed(in.score, s.marks);
    const int rank = in.plus ? 5 : static_cast<int>(4 - std::min<std::size_t>(3, rm::RatingIndex(in.rating)));  // S 4 .. C 1
    s.rank = in.plus ? "S+" : std::string(rm::RatingName(in.rating));
    s.rankArgb = kRankArgb[static_cast<std::size_t>(std::clamp(rank, 0, 5))];
    s.note = in.deaths > 0 ? std::string("A death keeps the rank at C") : Distance(in.score, s.marks, s.passed);
    return s;
}

// A style stage's end: TIME UP; its kills, kills in melee, big ones, best chain, best letter and hits; its kills and points
// at each letter; the bar on its par to its rank (none after a death: the roulette's poorest wheel).
struct StyleInputs {
    int kills = 0, melee = 0, big = 0, bestChain = 0, peak = 0, hits = 0;
    std::array<int, 5> letterKills{};
    std::array<std::int64_t, 5> letterPoints{};
    std::array<double, 5> mult{1.0, 1.5, 2.0, 2.5, 3.0};
    std::int64_t points = 0, par = 0;
    std::array<double, 5> marks{0.4, 0.6, 0.8, 1.0, 1.3};
    int rankMarks = 0;  // the result's style_marks: 0 after a death
    int deaths = 0;
    std::int64_t bigHp = 2000;
    double chainSeconds = 3.5;
    // Its missions (rm/missions.h): given, done, what they paid (none given: no row).
    int missionsGiven = 0, missionsDone = 0;
    std::int64_t missionPoints = 0;
};

inline nativemenu::StageClear Style(const StyleInputs& in, std::uint32_t id) {
    nativemenu::StageClear s;
    s.id = id;
    s.timeUp = true;
    using Line = nativemenu::StageClear::Line;
    s.did.push_back(Line{"KILLS", "", "", "", in.kills, -1, false});
    s.did.push_back(Line{"IN MELEE", "", "", "", in.melee, -1, false});
    s.did.push_back(Line{"BIG ONES", "elites, or " + rm::score::FormatPoints(in.bigHp) + " health and up", "", "", in.big, -1, false});
    char sub[48];
    std::snprintf(sub, sizeof(sub), "kills %.4g seconds apart or less", in.chainSeconds);
    s.did.push_back(Line{"BEST CHAIN", sub, "", "", in.bestChain, -1, false});
    s.did.push_back(Line{"BEST LETTER", "the style gauge's highest", "", "", -1, std::clamp(in.peak, 0, 4), false});
    s.did.push_back(Line{"HITS TAKEN", "", "", "", in.hits, -1, false});
    if (in.missionsGiven > 0) {
        // The user's answer on the Style Missions page: "A MISSIONS row: done of given and the style they paid".
        s.did.push_back(Line{"MISSIONS", "of " + std::to_string(in.missionsGiven) + ", " + rm::score::FormatPoints(in.missionPoints) + " points",
                             "", "", in.missionsDone, -1, false});
    }
    s.byLetter = true;
    s.letterKills = in.letterKills;
    s.letterPoints = in.letterPoints;
    for (std::size_t i = 0; i < s.letterMult.size(); ++i) s.letterMult[i] = static_cast<float>(in.mult[i]);
    s.points = in.points;
    s.par = in.par;
    s.marks = Marks(in.par, in.marks);
    s.passed = Passed(in.points, s.marks);
    const int rank = std::clamp(in.rankMarks, 0, 5);
    s.rank = rank > 0 ? rm::score::MarkLetter(rank) : std::string();
    s.rankArgb = kRankArgb[static_cast<std::size_t>(rank)];
    s.note = in.deaths > 0 ? std::string("A death takes the stage's rank away") : Distance(in.points, s.marks, s.passed);
    return s;
}

}  // namespace rmre5::stageclear
