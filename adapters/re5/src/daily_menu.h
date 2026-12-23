#pragma once
// DAILY RUN's screen (the Daily Run Menu workshop, https://claude.ai/artifact/BT8pB5Q5rcsYA4oXaTwbuz; the user, 2026-12-22:
// "It is a bit confusing to have the last performances and the one from to day and the online one and all that at the same
// time in rows, come up with some other menu layout that shows the information and doens't overcrowd everything"). Their
// answers (2026-12-23): three rows with a card each, as the RUN card (PLAY TODAY'S RUN or TODAY, FOR TWO, YOUR DAYS, then
// BACK); DAILY FOR TWO its own row; the five days before and the best in YOUR DAYS' card; tomorrow inside today's card once
// played; once played the first row is TODAY and the score. Quick picks: the place on today's board in today's card, Y opens
// today's board, NEW BEST on today's row.
//
// What the screen shows is built here from words already made (the names, the lengths, the countdown), so it can be tested;
// mod.cpp's DailyScreen fills Input from the profile and the day's plan.
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "native_menu.h"

namespace rmre5::dailymenu {

inline constexpr std::uint32_t kGold = 0xFFE8C060u;  // a best: the line in the card's gold
inline constexpr int kDaysShown = 5;                 // YOUR DAYS: the days before today it lists

// One day's run as the screen shows it (a finished DailyRecord, its names made).
struct Day {
    std::string label;     // "21 DEC" ("TODAY" for today's)
    std::string full;      // "21 DEC 2026"
    std::string who;       // "Jill Valentine, BSAA"
    std::string shortWho;  // "JILL"
    std::int64_t score = 0;
    std::string points;    // "31,880"
    std::string reach;     // "4 of 4 arenas"
    int portrait = -1;
};

struct Tomorrow {
    std::string who;     // "Chris Redfield, Safari" (or "Your pick in CHARACTERS")
    std::string length;  // "SHORT, 4 ARENAS"
    int portrait = -1;
};

// DAILY FOR TWO (online_daily_two.h): today's pair and this player's own try at it, and its best.
struct ForTwo {
    bool today = false;          // the day has a pair (DailyPlan::has_partner)
    std::string host, partner;   // "Sheva Alomar, Tribal", "Josh Stone"
    int portrait = -1;           // the partner's bust, or the outfit the try was played in
    enum class Try { Open, Used, Finished } state = Try::Open;
    std::string points, reach;   // a finished try's
    std::optional<Day> best;     // Profile::coop_daily_best
};

struct Input {
    std::string date;          // "22 DEC 2026": the header's
    bool valid = true;         // a daily run in this install (economy.json)
    bool open = true;          // today's can be played (RunController::DailyOpen)
    bool retries = false;      // as often as you like (EconomyConfig::Daily::retries)
    bool banks = false;        // PLAY banks the run CONTINUE RUN would go on with
    bool resumable = false;    // CONTINUE RUN goes on with today's
    int attempts = 0;          // today's tries
    std::string who;           // today's: "Sheva Alomar, Tribal" (or "Your pick in CHARACTERS")
    std::string length;        // "LONG, 8 ARENAS"
    std::vector<std::pair<std::string, std::string>> perks;  // the day's, each slot's: {"STYLE", "IRON GRIP"}
    int portrait = -1;
    std::string clock;         // "ENDS IN 8H 54M" / "NEXT IN 8H 54M" (dailyclock::Line)
    std::string left;          // "8H 54M": to midnight UTC
    std::optional<Day> played; // today's finished run
    bool newBest = false;      // today's is the best daily yet (Profile::daily_best's day is today)
    std::string place;         // where today's stands on today's board: "14TH OF 230", "ASKING...", "NOT ON IT YET"; "": no line
    std::optional<Tomorrow> tomorrow;
    std::optional<ForTwo> two;
    std::vector<Day> days;     // the days before today, newest first (finished ones)
    std::optional<Day> best;   // Profile::daily_best
    bool boards = false;       // the leaderboards are there: Y opens today's board
};

inline std::string Caps(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

using Section = nativemenu::StatSection;
inline void Line(Section& s, std::string label, std::string value, std::uint32_t argb = 0) {
    nativemenu::StatRow r;
    r.label = std::move(label);
    r.now = std::move(value);
    r.nowArgb = argb;
    s.rows.push_back(std::move(r));
}
inline Section Text(std::string text) {
    Section s;
    s.text = std::move(text);
    return s;
}

// The game's own menu (before the overlay draws) shows a row's label and help alone: each help carries its card's gist.
inline std::string TomorrowHelp(const Input& in) {
    if (!in.tomorrow) return "";
    return "\nTomorrow: " + in.tomorrow->who + ", " + in.tomorrow->length + ", in " + in.left + ".";
}

// The first row: PLAY TODAY'S RUN (or PLAY AGAIN) while today's is open, TODAY and its score once it is played.
inline nativemenu::Item TodayRow(const Input& in) {
    nativemenu::Item go;
    go.key = "daily:play";
    go.portrait = in.portrait;
    if (!in.valid) {
        go.label = "NO DAILY RUN";
        go.icon = "clock";
        go.locked = true;
        go.help = "The daily run is off in this install's\neconomy.json.";
        return go;
    }
    Section today;
    today.title = "TODAY";
    if (in.open) {
        go.label = in.attempts > 0 ? "PLAY AGAIN" : "PLAY TODAY'S RUN";
        go.icon = "clock";
        go.detail = in.clock;
        Line(today, "WHO", Caps(in.who));
        Line(today, "LENGTH", in.length);
        for (const auto& [slot, perk] : in.perks) Line(today, slot, perk);
        Line(today, "TRIES", in.retries ? "AS OFTEN AS YOU LIKE: YOUR BEST COUNTS" : "ONE: IT COUNTS ONCE IT STARTS");
        // Retries on (economy.json): played and still open. The place shares the best's line so the card fits above the bust.
        if (in.played) Line(today, "TODAY'S BEST", in.played->points + (in.place.empty() ? "" : "   " + in.place), kGold);
        go.sections.push_back(std::move(today));
        if (in.banks) go.sections.push_back(Text("PLAY banks the run you can continue."));
        go.help = in.who + ".\n" + (in.banks ? std::string("Banks the run you can continue.")
                                  : in.retries ? std::string("As often as you like: your best counts.")
                                               : std::string("One try a day: it counts once it starts."));
        if (!in.perks.empty()) {
            go.help += "\nPerks:";
            for (std::size_t i = 0; i < in.perks.size(); ++i) go.help += (i ? ", " : " ") + in.perks[i].second;
            go.help += ".";
        }
        if (in.played) go.help += "\nToday's best: " + in.played->points + ".";
    } else {
        go.label = "TODAY";
        go.icon = "star";
        if (in.played) {
            go.detail = in.played->points;
            go.portrait = in.played->portrait;
            Line(today, "SCORE", in.played->points, kGold);
            Line(today, "REACHED", Caps(in.played->reach));
            if (!in.place.empty()) Line(today, "ON TODAY'S BOARD", in.place);
            go.help = in.played->who + ".\n" + in.played->reach + "." + TomorrowHelp(in);
        } else {
            // Started and not finished: it goes on (CONTINUE RUN) or was cut off.
            go.detail = "UNDER WAY";
            Line(today, "WHO", Caps(in.who));
            go.help = (in.resumable ? "Started, not finished: CONTINUE RUN\ngoes on with it." : "Started, not finished.") + TomorrowHelp(in);
        }
        // The countdown once: TOMORROW's COMES IN when tomorrow shows, NEXT DAILY when it can't (it fits MENU TEXT's biggest).
        if (!in.tomorrow) Line(today, "NEXT DAILY", "IN " + in.left);
        go.sections.push_back(std::move(today));
        if (!in.played) go.sections.push_back(Text(in.resumable ? "Started, not finished: CONTINUE RUN goes on with it." : "Started, not finished."));
    }
    if (in.newBest) go.badge = "NEW BEST";
    // A peek at tomorrow's once today's is played (the QoL Ideas workshop's quick pick), in today's card. Not while today's
    // is still open (retries on): PLAY's card is full with the day's perks.
    if (!in.open && in.attempts > 0 && in.tomorrow) {
        Section next;
        next.title = "TOMORROW";
        Line(next, "WHO", Caps(in.tomorrow->who));
        Line(next, "LENGTH", in.tomorrow->length);
        Line(next, "COMES IN", in.left);
        go.sections.push_back(std::move(next));
    }
    return go;
}

inline nativemenu::Item TwoRow(const ForTwo& two) {
    nativemenu::Item item;
    item.key = "daily:two";
    item.label = "FOR TWO";
    item.icon = "person";
    item.portrait = two.portrait;
    Section s;
    s.title = two.today ? "FOR TWO TODAY" : "FOR TWO";
    if (two.today) {
        Line(s, "HOST", Caps(two.host));
        Line(s, "PARTNER", Caps(two.partner));
        Line(s, "WHERE", "ONLINE CO-OP, DAILY FOR TWO");
        switch (two.state) {
            case ForTwo::Try::Open:
                item.detail = "OPEN";
                Line(s, "YOUR TRY", "OPEN");
                item.help = two.host + " (the host) and " + two.partner + " (the partner).\nHost it with DAILY FOR TWO in ONLINE CO-OP: its own try.";
                break;
            case ForTwo::Try::Used:
                item.detail = "PLAYED";
                Line(s, "YOUR TRY", "USED");
                item.help = "Your co-op daily goes on or was cut off.\n" + two.host + " (the host) and " + two.partner + " (the partner).";
                break;
            case ForTwo::Try::Finished:
                item.detail = two.points;
                Line(s, "YOUR TRY", two.points, kGold);
                Line(s, "REACHED", Caps(two.reach));
                item.help = "Your co-op daily today: " + two.points + ".\n" + two.reach + ".";
                break;
        }
    } else {
        item.detail = two.best ? "BEST " + two.best->points : "";
        item.help = "Your best daily for two.";
    }
    if (two.best) {
        Line(s, "YOUR BEST", two.best->points + "   " + two.best->label, kGold);
        if (two.today) item.help += "\nYour best for two: " + two.best->points + " on " + two.best->full + ".";
        else item.help = "Your best daily for two: " + two.best->points + " on " + two.best->full + ".";
    }
    item.sections.push_back(std::move(s));
    if (two.today && two.state == ForTwo::Try::Open) item.sections.push_back(Text("Host it with DAILY FOR TWO in ONLINE CO-OP: its own try."));
    return item;
}

inline nativemenu::Item DaysRow(const Input& in) {
    nativemenu::Item item;
    item.key = "daily:days";
    item.label = "YOUR DAYS";
    item.icon = "trophy";
    item.detail = in.best ? "BEST " + in.best->points : "NONE YET";
    item.portrait = in.best ? in.best->portrait : in.portrait;
    Section s;
    s.title = "YOUR LAST DAYS";
    int shown = 0;
    for (const Day& d : in.days) {
        if (shown++ >= kDaysShown) break;
        const bool best = in.best && d.full == in.best->full && d.score == in.best->score;
        Line(s, d.label, d.points + "   " + d.shortWho, best ? kGold : 0);
    }
    if (in.best) Line(s, "BEST", in.best->points + "   " + in.best->label, kGold);
    if (s.rows.empty()) {
        item.sections.push_back(Text("Your daily runs show here: the last five days and your best."));
        item.help = "Your daily runs show here:\nthe last five days and your best.";
    } else {
        item.sections.push_back(std::move(s));
        item.help = in.best ? "Your best: " + in.best->points + " on " + in.best->full + ", " + in.best->who + "." : "Your last days.";
        std::string days;
        int listed = 0;
        for (const Day& d : in.days) {
            if (listed++ >= kDaysShown) break;
            days += (days.empty() ? "" : ", ") + d.label + " " + d.points;
        }
        if (!days.empty()) item.help += "\n" + days + ".";
    }
    return item;
}

// The whole screen: the first row, FOR TWO (when the day has a pair or you have a best for two), YOUR DAYS, BACK.
inline nativemenu::Screen Build(const Input& in) {
    nativemenu::Screen screen;
    screen.header = "DAILY RUN   " + in.date;
    screen.portrait = in.portrait;
    screen.items.push_back(TodayRow(in));
    if (in.two && (in.two->today || in.two->best)) screen.items.push_back(TwoRow(*in.two));
    screen.items.push_back(DaysRow(in));
    screen.items.push_back(nativemenu::Item{"BACK", "Return to the Rogue Mercenaries menu.", false, 0, ""});
    if (in.boards) screen.yWord = "Today's board";
    return screen;
}

}  // namespace rmre5::dailymenu
