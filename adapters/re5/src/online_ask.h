#pragma once
// One question after an online try, so the logs that come in say what the player wanted (desk online-2, the Online: The
// Next Things workshop, 2026-12-19; the user's note: "make so people that are on the beta when they play online get us logs
// and information if they don't already so we can continue working on the online aspect"):
//   I1 "ask": test builds, back at the menus after a try that reached no arena, ask WHAT HAPPENED? NOBODY TO PLAY WITH,
//      COULDN'T JOIN, MY PARTNER LEFT OR DROPPED, JUST LOOKING; B skips. At most once a day. The answer rides with that
//      try's logs (its `ended`, which the desk's row shows as "They said").
//   P1 "ask": a public build's first online try ends on HELP THE ONLINE WORK? SEND THIS ONE, ALWAYS SEND ONLINE LOGS, NOT
//      NOW, NEVER ASK AGAIN; MOD SETTINGS' ONLINE LOGS < ASK / ALWAYS / OFF > changes it. Only online tries and sessions,
//      never solo play; nothing goes without a yes.
// Pure: what is asked when, and what comes of each answer. send_logs_drive.inc holds the try's upload while the card waits
// and shows it above the Rogue menu (nativemenu::OpenAbove). Tests: tests/test_online_ask.cpp.

#include <array>
#include <string>
#include <string_view>

#include "online_try.h"

namespace rmre5::onlineask {

struct Choice {
    const char* label;  // the row
    const char* said;   // what the upload's `ended` says
    const char* help;   // the row's help
};

// ---- I1: WHAT HAPPENED? (test builds) -------------------------------------------------------------------------------------
inline constexpr char kWhatHeader[] = "WHAT HAPPENED?";
inline constexpr std::array<Choice, 4> kWhat{{
    {"NOBODY TO PLAY WITH", "Nobody to play with", "Nobody was hosting, or nobody came to my lobby."},
    {"COULDN'T JOIN", "Couldn't join", "I found a host, but joining failed or the arena never started."},
    {"MY PARTNER LEFT OR DROPPED", "My partner left or dropped", "We were in the lobby together, then they were gone."},
    {"JUST LOOKING", "Just looking", "Nothing went wrong: I was only looking around."},
}};
inline constexpr char kWhatNote[] = "Test build: your answer goes with this try's logs.\nAsked at most once a day. B skips.";

/// Asked at most once a day (the UTC day the card last showed).
inline bool WhatDue(std::string_view askedDay, std::string_view today) { return !today.empty() && askedDay != today; }

/// A try's `ended` with the answer in it, kept to the service's 160 characters: "no arena (said: Couldn't join): <steps>".
/// `index` -1: B skipped it ("no arena (skipped the question): ..."); out of range: not asked (the plain onlinetry::Ended).
inline std::string EndedSaid(int index, const onlinetry::Notes& notes) {
    std::string head;
    if (index == -1) head = "no arena (skipped the question): ";
    else if (index >= 0 && index < static_cast<int>(kWhat.size())) head = std::string("no arena (said: ") + kWhat[static_cast<std::size_t>(index)].said + "): ";
    else return onlinetry::Ended(notes);
    return head + notes.Line(160 - head.size());
}

// ---- P1: HELP THE ONLINE WORK? (public builds) ----------------------------------------------------------------------------
// MOD SETTINGS' ONLINE LOGS (menu_settings.json "online_logs").
enum class Consent { Ask, Always, Off };
inline Consent ConsentOf(std::string_view key) {
    if (key == "always") return Consent::Always;
    if (key == "off") return Consent::Off;
    return Consent::Ask;
}
inline const char* Key(Consent c) { return c == Consent::Always ? "always" : c == Consent::Off ? "off" : "ask"; }
inline const char* Label(Consent c) { return c == Consent::Always ? "ALWAYS" : c == Consent::Off ? "OFF" : "ASK"; }

inline constexpr char kHelpHeader[] = "HELP THE ONLINE WORK?";
inline constexpr char kHelpWhat[] =
    "Sends this try's logs, your settings and your Steam name\nto the mod's developer. MOD SETTINGS > ONLINE LOGS changes it.";
inline constexpr std::array<Choice, 4> kHelp{{
    {"SEND THIS ONE", "send this one", "Sends this try's logs now. Asked again another day."},
    {"ALWAYS SEND ONLINE LOGS", "always", "Every online try's and session's logs go by themselves.\nNever solo play's."},
    {"NOT NOW", "not now", "Nothing goes. Asked again another day."},
    {"NEVER ASK AGAIN", "never", "Nothing goes, and this card never comes back."},
}};

/// What becomes of an online try or session in a public build.
enum class Public { Send, Ask, Nothing };
inline Public PublicEnd(Consent c, bool askedToday) {
    if (c == Consent::Always) return Public::Send;
    if (c == Consent::Off || askedToday) return Public::Nothing;
    return Public::Ask;
}

/// The card's answer (`index` its row, -1 B): whether this one goes, and the setting kept.
struct HelpAnswer {
    bool send = false;
    Consent consent = Consent::Ask;
};
inline HelpAnswer AnswerHelp(int index) {
    switch (index) {
        case 0: return {true, Consent::Ask};
        case 1: return {true, Consent::Always};
        case 3: return {false, Consent::Off};
        default: return {false, Consent::Ask};  // NOT NOW, B
    }
}

/// A public build's own upload says so in its version ("0.3.9g public": the service keeps 24 characters).
inline std::string PublicVersion(std::string_view version) { return std::string(version) + " public"; }

// ---- the held upload ------------------------------------------------------------------------------------------------------
/// A held try whose card has not shown this long (the player never came back to the Rogue menu) is settled without an
/// answer: a test build's goes as it is, a public build's goes nowhere.
inline constexpr double kHeldFor = 600.0;
inline bool GiveUp(double heldAt, bool shown, double now) { return !shown && now - heldAt >= kHeldFor; }

}  // namespace rmre5::onlineask
