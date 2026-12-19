// One question after an online try (adapters/re5/src/online_ask.h; desk online-2, the Online: The Next Things workshop's I1
// and P1): WHAT HAPPENED? in test builds, HELP THE ONLINE WORK? in public ones.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/online_ask.h"
#include "../adapters/re5/src/send_logs.h"

namespace oa = rmre5::onlineask;
namespace ot = rmre5::onlinetry;

namespace {
ot::Notes Steps(int n) {
    ot::Notes notes;
    for (int i = 0; i < n; ++i) notes.Add("step number " + std::to_string(i) + " of the online flow");
    return notes;
}
}  // namespace

TEST_CASE("WHAT HAPPENED? is asked at most once a day", "[online][online-ask]") {
    CHECK(oa::WhatDue("", "2026-12-19"));
    CHECK(oa::WhatDue("2026-12-18", "2026-12-19"));
    CHECK_FALSE(oa::WhatDue("2026-12-19", "2026-12-19"));
    CHECK_FALSE(oa::WhatDue("", ""));  // no clock: never asked
}

TEST_CASE("the answer rides in the try's ended, within the service's 160 characters", "[online][online-ask]") {
    ot::Notes few;
    few.Add("HOST PUBLIC");
    few.Add("the lobby up (hosting)");
    few.Add("left the lobby");
    CHECK(oa::EndedSaid(0, few) == "no arena (said: Nobody to play with): HOST PUBLIC; the lobby up (hosting); left the lobby");
    CHECK(oa::EndedSaid(2, few).rfind("no arena (said: My partner left or dropped): HOST PUBLIC", 0) == 0);
    CHECK(oa::EndedSaid(-1, few) == "no arena (skipped the question): HOST PUBLIC; the lobby up (hosting); left the lobby");
    CHECK(oa::EndedSaid(9, few) == ot::Ended(few));    // not asked: as before
    CHECK(oa::EndedSaid(-2, few) == ot::Ended(few));
    const ot::Notes many = Steps(30);
    for (int i = -1; i < static_cast<int>(oa::kWhat.size()); ++i) {
        const std::string e = oa::EndedSaid(i, many);
        INFO(e);
        CHECK(e.size() <= 160);
        CHECK(e.rfind("no arena", 0) == 0);  // the desk's "Online try" still
        CHECK(e.find("step number 29") != std::string::npos);  // how it ended kept
    }
}

TEST_CASE("a public build's try goes only with a yes, asked once a day", "[online][online-ask]") {
    CHECK(oa::ConsentOf("always") == oa::Consent::Always);
    CHECK(oa::ConsentOf("off") == oa::Consent::Off);
    CHECK(oa::ConsentOf("ask") == oa::Consent::Ask);
    CHECK(oa::ConsentOf("") == oa::Consent::Ask);
    CHECK(oa::ConsentOf("yes") == oa::Consent::Ask);
    for (const auto c : {oa::Consent::Ask, oa::Consent::Always, oa::Consent::Off}) CHECK(oa::ConsentOf(oa::Key(c)) == c);

    CHECK(oa::PublicEnd(oa::Consent::Always, false) == oa::Public::Send);
    CHECK(oa::PublicEnd(oa::Consent::Always, true) == oa::Public::Send);
    CHECK(oa::PublicEnd(oa::Consent::Ask, false) == oa::Public::Ask);
    CHECK(oa::PublicEnd(oa::Consent::Ask, true) == oa::Public::Nothing);
    CHECK(oa::PublicEnd(oa::Consent::Off, false) == oa::Public::Nothing);

    const auto one = oa::AnswerHelp(0), always = oa::AnswerHelp(1), notNow = oa::AnswerHelp(2), never = oa::AnswerHelp(3), skip = oa::AnswerHelp(-1);
    CHECK((one.send && one.consent == oa::Consent::Ask));
    CHECK((always.send && always.consent == oa::Consent::Always));
    CHECK((!notNow.send && notNow.consent == oa::Consent::Ask));
    CHECK((!never.send && never.consent == oa::Consent::Off));
    CHECK((!skip.send && skip.consent == oa::Consent::Ask));

    CHECK(oa::PublicVersion("0.3.9g") == "0.3.9g public");
    CHECK(oa::PublicVersion("0.3.10h").size() <= 24);
}

TEST_CASE("a held try waits for its card, then settles without an answer", "[online][online-ask]") {
    CHECK_FALSE(oa::GiveUp(100.0, false, 100.0 + oa::kHeldFor - 1.0));
    CHECK(oa::GiveUp(100.0, false, 100.0 + oa::kHeldFor));
    CHECK_FALSE(oa::GiveUp(100.0, true, 100.0 + oa::kHeldFor * 3));  // on screen: the answer is waited for
}

TEST_CASE("a public build's online upload holds only the try's lines of the log", "[online][online-ask]") {
    const std::string log =
        "2026-12-19 21:00:00.100 [INFO ] [t1] a solo run's arena 3\n"
        "2026-12-19 21:05:00.000 [INFO ] [t1] online lobby: Quick Join requested\n"
        "  a wrapped line of the one before\n"
        "2026-12-19 21:05:40.500 [WARN ] [t1] online lobby: native public join failed\n"
        "2026-12-19 21:06:10.000 [INFO ] [t1] a solo run again\n";
    const std::string cut = rmre5::sendlogs::CutLogWindow(log, "2026-12-19 21:05:00", "2026-12-19 21:05:59");
    CHECK(cut ==
          "2026-12-19 21:05:00.000 [INFO ] [t1] online lobby: Quick Join requested\n"
          "  a wrapped line of the one before\n"
          "2026-12-19 21:05:40.500 [WARN ] [t1] online lobby: native public join failed\n");
    CHECK(cut.find("solo") == std::string::npos);
    CHECK(rmre5::sendlogs::CutLogWindow(log, "", "") == log);  // open both sides: all of it
    CHECK(rmre5::sendlogs::CutLogWindow("no time here\n", "2026-12-19 21:00:00", "").empty());  // before any timed line: out
}
