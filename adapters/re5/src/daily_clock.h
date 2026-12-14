#pragma once
// The daily run's countdown (the QoL Ideas workshop, 2026-12-14; MrPatriot on Discord #suggestions 1578320266856108152: "A
// countdown telling you how long you have to wait until the next daily match"). The user's answers: on the main menu's DAILY
// RUN row and on the DAILY RUN screen (the boards' strip keeps its own "Resets in"), ENDS IN before you play and NEXT IN
// after, "8H 54M" with the seconds in the last hour ("54M 12S"); quick picks: NEW on the DAILY RUN row from midnight until
// it is opened, a peek at tomorrow's daily, the countdown at a daily run's end.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace rmre5::dailyclock {

constexpr std::int64_t kDay = 86400;

// Seconds from `now` (Unix time) to the next midnight UTC, when the next daily run comes: 1 to 86400.
inline std::int64_t SecondsLeft(std::int64_t now) {
    const std::int64_t into = ((now % kDay) + kDay) % kDay;
    return kDay - into;
}

// "8H 54M"; in the last hour "54M 12S"; in the last minute "12S".
inline std::string Text(std::int64_t seconds) {
    seconds = std::max<std::int64_t>(0, seconds);
    const long long h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
    char out[32];
    if (h > 0) std::snprintf(out, sizeof(out), "%lldH %02lldM", h, m);
    else if (m > 0) std::snprintf(out, sizeof(out), "%lldM %02lldS", m, s);
    else std::snprintf(out, sizeof(out), "%lldS", s);
    return out;
}

// The DAILY RUN row's and screen's words: "ENDS IN 8H 54M" while today's can still be played (`open`), "NEXT IN 8H 54M" once
// it is done.
inline std::string Line(bool open, std::int64_t now) { return std::string(open ? "ENDS IN " : "NEXT IN ") + Text(SecondsLeft(now)); }

// The run's end of a daily run: "Next daily in 8H 54M."
inline std::string NextSentence(std::int64_t now) { return "Next daily in " + Text(SecondsLeft(now)) + "."; }

// The end of the daily run of `runDay` (its date, as rm::DailyDate writes it), `today` the day now: the next one's countdown,
// or, when the run went past midnight UTC, that it is already out.
inline std::string AfterRun(const std::string& runDay, const std::string& today, std::int64_t now) {
    return runDay == today ? NextSentence(now) : "A new daily is out now.";
}

// NEW on the main menu's DAILY RUN row: today's daily run is there to play (`open`, not started) and DAILY RUN has not been
// opened since it came (`seen`: the last day it was opened, "" never).
inline bool IsNew(const std::string& today, const std::string& seen, bool open, bool started) {
    return open && !started && !today.empty() && seen != today;
}

}  // namespace rmre5::dailyclock
