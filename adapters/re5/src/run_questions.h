#pragma once

// YOUR ONLINE RUN: a test build's questions after an online run (desk the-online-questionnaire-out-of-the-shop; the user,
// 2026-12-20: "the online questionaire in the shop is annoying as hell, I would rather have it separate and that's it"; their
// picks in the Questions out of the shop workshop, the same day):
//   W1 "after": one screen, once a run, back in ONLINE CO-OP, never between arenas; B closes it, and what was left open stays
//      in ONLINE CO-OP > TESTS.
//   L1 "list": one list, ALL OF IT WORKED its first row (one press and it is done), or each marked with TESTS' buttons.
//   R1 "once": a check answered is not asked again until a build changes that part (test_checks.h StandingOf).
// Only checks that need eyes are asked (Check::eyes), only those whose moment this PC's player met, and only those not
// answered yet: the arena's strip (T1 "keep") answers them too. The run's logs wait for the answers and go with them.
// The pure rules: what was met, what is asked, the screen and its buttons. send_logs_drive.inc holds the logs and opens the
// screen above the Rogue menu; test_guide.inc says what is met. Tests: tests/test_run_questions.cpp.

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "native_menu.h"
#include "test_checks.h"
#include "test_guide.h"

namespace rmre5::runquestions {

inline constexpr char kHeader[] = "YOUR ONLINE RUN";
inline constexpr char kAllKey[] = "runask:all";
inline constexpr char kCloseKey[] = "runask:close";
inline constexpr char kRowKey[] = "runask/";

/// The run's logs wait this long for the answers, from the run's end, then go without them.
inline constexpr double kWaitMost = 600.0;
/// An arena counts as played after this many seconds of its fight: one that stopped as it began is nothing to judge.
inline constexpr double kArenaPlayed = 15.0;

/// What this PC's player met since the run began: the guide's moments (test_guide.h), fed each tick with the live ones and the
/// boss of the arena. An arena counts once played, each boss by its own fight; a "?" stop once its vote settled (Meet).
class Met {
public:
    void See(unsigned live, double now, std::string_view boss = {}) {
        using testguide::Bit, testguide::Moment;
        const double dt = last_ < 0.0 ? 0.0 : std::clamp(now - last_, 0.0, 1.0);  // a map's load is no fight
        last_ = now;
        met_ |= live & ~(Bit(Moment::Arena) | Bit(Moment::Boss) | Bit(Moment::Stop));
        if ((live & Bit(Moment::Arena)) && (arenas_ += dt) >= kArenaPlayed) met_ |= Bit(Moment::Arena);
        if (!(live & Bit(Moment::Boss))) return;
        auto it = std::find_if(bosses_.begin(), bosses_.end(), [&](const auto& b) { return b.first == boss; });
        if (it == bosses_.end()) it = bosses_.insert(bosses_.end(), {std::string(boss), 0.0});
        if ((it->second += dt) < kArenaPlayed) return;
        met_ |= Bit(Moment::Boss);
        boss_ = it->first;
    }
    void Meet(testguide::Moment m) { met_ |= testguide::Bit(m); }
    unsigned met() const { return met_; }
    /// The last boss whose fight counts, for the question's words ("" none).
    const std::string& boss() const { return boss_; }

    // A group prompt belongs to the player who actually used this view.
    void GroupView(int seat, int check) {
        if (seat >= 0 && seat < 4 && check > 0 && check <= 15) {
            groupSeat = seat;
            views |= 1u << check;
        }
    }
    int groupSeat = -1;
    unsigned views = 0;
private:
    unsigned met_ = 0;
    double arenas_ = 0.0;                                 // the arenas' fights so far, in seconds
    std::vector<std::pair<std::string, double>> bosses_;  // each boss's
    std::string boss_;
    double last_ = -1.0;
};

/// One question: the check, its words as the strip says them ("Uroboros moves and attacks on both screens"), and whether it
/// was answered with DON'T KNOW: no mark, so a later run asks again, but this one's THE REST WORKED leaves it alone.
struct Question {
    std::string id;
    std::string step;
    bool dontKnow = false;
};
using Questions = std::vector<Question>;

/// The questions after a run: the checks needing eyes whose moment was met and that nothing answers yet, in the sheet's order.
inline Questions Ask(const testchecks::Sheet& sheet, const testchecks::Marks& marks, unsigned met, std::string_view boss) {
    Questions out;
    for (const testchecks::Check& c : sheet.checks) {
        if (!c.eyes || !(met & testguide::Bit(testguide::MomentFromKey(c.moment)))) continue;
        if (testchecks::StandingOf(marks, sheet, c).mark != testchecks::Mark::NotTried) continue;
        out.push_back({c.id, testguide::StepText(c, boss)});
    }
    return out;
}

inline void GroupQuestions(Questions& out, const testchecks::Sheet& sheet, const testchecks::Marks& marks, const Met& met) {
    if (met.groupSeat < 0 || !met.views) return;
    const char* steps[] = {"","Saved gear and Naira","Your outfit and ready status","Your reserved seat","Quick Join",
        "Backup charge","Teammate health and skills","Enemies across the team","Damage on the boss","Hourglass queue",
        "Your supply crate","Chest owner","Loading and retry","Run card health and ping","Shop and route votes","Team tally and poses"};
    Questions seen;
    for (int i=1;i<=15;++i) {
        if (!(met.views & (1u<<i))) continue;
        const auto id = "three-and-four-player-experience#" + std::to_string(i);
        for (const auto& c : sheet.checks) {
            if (c.id != id || testchecks::StandingOf(marks,sheet,c).mark != testchecks::Mark::NotTried) continue;
            if (std::none_of(out.begin(),out.end(),[&](const Question& q){return q.id==id;}))
                seen.push_back({id,"P" + std::to_string(met.groupSeat+1) + "   " + steps[i]});
        }
    }
    out.insert(out.begin(),seen.begin(),seen.end());
}

inline const testchecks::Check* Find(const testchecks::Sheet& sheet, std::string_view id) {
    for (const testchecks::Check& c : sheet.checks)
        if (c.id == id) return &c;
    return nullptr;
}
inline testchecks::Mark MarkOn(const testchecks::Sheet& sheet, const testchecks::Marks& marks, const Question& q) {
    const testchecks::Check* c = Find(sheet, q.id);
    return c ? testchecks::StandingOf(marks, sheet, *c).mark : testchecks::Mark::NotTried;
}
inline bool IsOpen(const testchecks::Sheet& sheet, const testchecks::Marks& marks, const Question& q) {
    return !q.dontKnow && MarkOn(sheet, marks, q) == testchecks::Mark::NotTried;
}
inline int Open(const Questions& asked, const testchecks::Sheet& sheet, const testchecks::Marks& marks) {
    return static_cast<int>(std::count_if(asked.begin(), asked.end(), [&](const Question& q) { return IsOpen(sheet, marks, q); }));
}

inline std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    return s;
}

/// A question's mark on its row: an unanswered one is NOT SAID (TESTS' word is NOT TRIED).
inline const char* Said(testchecks::Mark m, bool dontKnow) {
    return m != testchecks::Mark::NotTried ? testchecks::Word(m) : dontKnow ? "DON'T KNOW" : "NOT SAID";
}

/// The screen: ALL OF IT WORKED (THE REST WORKED once some are answered, ALL ANSWERED with none open), the questions, CLOSE.
/// The cursor starts on the first.
inline nativemenu::Screen Build(const Questions& asked, const testchecks::Sheet& sheet, const testchecks::Marks& marks) {
    nativemenu::Screen screen;
    screen.header = kHeader;
    screen.owner = "ONLINE CO-OP";
    screen.motion = "run questions";
    screen.chooseWord = "Worked";
    screen.xWord = "Didn't";
    screen.yWord = "Don't know";
    screen.backWord = "Skip";
    const int open = Open(asked, sheet, marks);
    const bool all_open = open == static_cast<int>(asked.size());
    nativemenu::Item all{open == 0 ? "ALL ANSWERED" : all_open ? "ALL OF IT WORKED" : "THE REST WORKED",
                         open == 0  ? "Closes this. Your answers go with this run's logs."
                         : all_open ? "One press: marks all of these as WORKED and closes this."
                                    : "Marks what you haven't answered as WORKED and closes this.",
                         false, 0, "star"};
    all.key = kAllKey;
    screen.items.push_back(std::move(all));
    for (const Question& q : asked) {
        const testchecks::Check* c = Find(sheet, q.id);
        const testchecks::Mark mark = MarkOn(sheet, marks, q);
        nativemenu::Item row{Upper(q.step),
                             (c && !c->text.empty() ? c->text + "\n" : std::string()) + "A: it worked. X: it didn't. Y: don't know.", false, 0,
                             mark == testchecks::Mark::Worked ? "star" : mark == testchecks::Mark::Didnt ? "skull" : "flag"};
        row.key = kRowKey + q.id;
        row.detail = Said(mark, q.dontKnow);
        screen.items.push_back(std::move(row));
    }
    nativemenu::Item close{"CLOSE", "Your answers go with this run's logs.\nWhat you left open stays in ONLINE CO-OP > TESTS.", false, 0, ""};
    close.key = kCloseKey;
    screen.items.push_back(std::move(close));
    return screen;
}

/// What a button did: marks made (`marks` already holds them), the screen closed, or the row the cursor goes to.
struct Pressed {
    std::vector<std::pair<std::string, testchecks::Mark>> made;
    bool close = false;
    bool refresh = false;
    std::string focus;
};

/// A, X or Y on row `index` of Build's. A on ALL OF IT WORKED marks what is still open and closes; A on CLOSE closes. On a
/// question A, X and Y (DON'T KNOW: any mark taken back) answer it and the cursor goes to the next one still open after it,
/// else to CLOSE.
inline Pressed Press(Questions& asked, const testchecks::Sheet& sheet, testchecks::Marks& marks, std::string_view button, int index) {
    Pressed out;
    const int n = static_cast<int>(asked.size());
    const auto mark = testchecks::MarkForButton(button);
    if (!mark || index < 0 || index > n + 1) return out;
    const auto set = [&](const Question& q, testchecks::Mark m) {
        const testchecks::Check* c = Find(sheet, q.id);
        if (c && testchecks::SetStanding(marks, sheet, *c, m)) out.made.emplace_back(q.id, m);
    };
    if (index == 0 || index == n + 1) {
        if (*mark != testchecks::Mark::Worked) return out;  // X and Y: nothing on these rows
        if (index == 0)
            for (const Question& q : asked)
                if (IsOpen(sheet, marks, q)) set(q, testchecks::Mark::Worked);
        out.close = true;
        return out;
    }
    Question& q = asked[static_cast<std::size_t>(index - 1)];
    set(q, *mark);
    q.dontKnow = *mark == testchecks::Mark::NotTried;
    out.refresh = true;
    out.focus = kCloseKey;
    for (int i = index; i < n; ++i) {
        const Question& after = asked[static_cast<std::size_t>(i)];
        if (!IsOpen(sheet, marks, after)) continue;
        out.focus = kRowKey + after.id;
        break;
    }
    return out;
}

/// The answers in one line, for the log and the upload's summary: "3 asked: online-work#2 worked, online#6 didnt, ...".
inline std::string Line(const Questions& asked, const testchecks::Sheet& sheet, const testchecks::Marks& marks) {
    std::string out = std::to_string(asked.size()) + " asked";
    for (std::size_t i = 0; i < asked.size(); ++i) {
        const testchecks::Mark m = MarkOn(sheet, marks, asked[i]);
        out += (i == 0 ? ": " : ", ") + asked[i].id + " " +
               (m != testchecks::Mark::NotTried ? testchecks::Key(m) : asked[i].dontKnow ? "don't know" : "not said");
    }
    return out;
}

}  // namespace rmre5::runquestions
