#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_lobby_input.h"
#include "../adapters/re5/src/online_maps.h"

using namespace rmre5::autopilot;
using namespace rmre5::autopilot::entry;

TEST_CASE("The online host menu offers only stages with a matching native world", "[online][online_lobby]") {
    using namespace rmre5::online_maps;
    for (const int key : {0, 1}) {
        REQUIRE(Supported(key));
        CHECK(NativeStage(key) == 400 + key);
        CHECK(FromNativeStage(NativeStage(key)) == key);
    }
    for (const int key : {-1, 2, 401}) {
        CHECK_FALSE(Supported(key));
        CHECK(NativeStage(key) == -1);
    }
    for (const int stage : {-1, 1, 402, 430}) CHECK(FromNativeStage(stage) == -1);
    // A campaign area (2026-12-06) is its own stage number, set up on the carrier row (test_online_campaign.cpp).
    CHECK(FromNativeStage(107) == 107);
    CHECK(NativeRow(107) == kCampaignCarrierRow);
}

TEST_CASE("Rogue submits each entry decision only when its native screen accepts input",
          "[online][online_lobby]") {
    for (const auto screen : {Screen::Role, Screen::Stage, Screen::Create, Screen::SearchType}) {
        for (const auto state : {0, 1, 3, 10, 90, 91, 92})
            CHECK(Input({screen, state, 0, 0}, OnlineEntryPhase::Connecting) == Button::None);
        CHECK(Input({screen, 2, 0, 0}, OnlineEntryPhase::Connecting) == Button::Confirm);
        CHECK(Input({screen, 2, 0, 0}, OnlineEntryPhase::Returning) == Button::Back);
        CHECK(Input({screen, 2, 0, 0}, OnlineEntryPhase::Idle) == Button::None);
    }
}

TEST_CASE("The host waits for a remote ready receipt before native start confirmation", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::WaitingForPartner;
    for (const int partner : {-1, 0, 1, 3, 5, 6}) {
        CHECK(Input({Screen::Lobby, 3, 0, 0, 0, partner}, phase) == Button::None);
        CHECK(Input({Screen::Lobby, 10, 0, 0, 0, partner}, phase) == Button::None);
    }
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase) == Button::Confirm); // guest readies
    CHECK(Input({Screen::Lobby, 30, 0, 1, 1, 2}, phase) == Button::None);  // waits on the host
    CHECK(Input({Screen::Lobby, 3, 0, 0, 0, 2}, phase) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 11, 0, 0, 0, 2}, phase) == Button::None);
    CHECK(Input({Screen::Lobby, 3, 0, 1, 0, 2}, phase) == Button::None);
    CHECK(Input({Screen::Lobby, 3, 0, 0, 1, 2}, phase) == Button::None);
}

TEST_CASE("Leaving and connection errors follow the native session cleanup prompts", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::Returning;
    for (const int state : {3, 10, 30})
        CHECK(Input({Screen::Lobby, state, 0, 1}, phase) == Button::Back);
    CHECK(Input({Screen::Lobby, 20, 0, 1}, phase) == Button::Confirm);
    for (const ScreenState s : {ScreenState{Screen::Role, 30, 0, 1},
                                ScreenState{Screen::Create, 10, 10, 0},
                                ScreenState{Screen::Lobby, 12, 10, 0},
                                ScreenState{Screen::Lobby, 70, 0, 1}}) {
        CHECK(ErrorPrompt(s));
        CHECK(Input(s, OnlineEntryPhase::Failed) == Button::None);
        CHECK(Input(s, phase) == Button::Confirm);
    }
    CHECK_FALSE(ErrorPrompt({Screen::Lobby, 30, 0, 1})); // guest is ready, no error
    CHECK_FALSE(ErrorPrompt({Screen::Create, 10, 1, 0})); // Steam creation is underway
}

// The Rogue lobby (2026-11-29): neither the guest's ready nor the host's start is pressed for RE5 until this player
// has pressed READY; then the same presses as before.
TEST_CASE("RE5's ready and start wait for the player's READY in the Rogue lobby", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::WaitingForPartner;
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase, false) == Button::None);  // the guest, choosing
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase, true) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 3, 0, 0, 0, 2}, phase, false) == Button::None);  // the host, partner ready, choosing
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, false) == Button::Back);  // READY taken back (2026-11-30)
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, true) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 1}, phase, true) == Button::None);   // the partner still choosing
    // Leaving still works while choosing.
    CHECK(Input({Screen::Lobby, 3, 0, 1}, OnlineEntryPhase::Returning, false) == Button::Back);
}

// Unready (2026-11-30, the user: "in online lobbies you cannot 'unready' yourself, that should be a feature"): READY
// taken back takes back RE5's own with its cancel: the guest's ready (30; RE5 tells the host "not ready" and goes back to
// choosing), the host's start prompt (10); choosing (3) gets nothing, B there being RE5's leave; a start is not undone.
TEST_CASE("Taking back READY takes back RE5's ready and start prompt", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::WaitingForPartner;
    CHECK(Input({Screen::Lobby, 30, 0, 1, 1, 1}, phase, true) == Button::None);    // the guest, ready, waits on the host
    CHECK(Input({Screen::Lobby, 30, 0, 1, 1, 1}, phase, false) == Button::Back);   // ... takes it back
    CHECK(Input({Screen::Lobby, 31, 0, 1, 1, 1}, phase, false) == Button::None);   // RE5 sends it, then back to 3
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase, false) == Button::None);    // choosing again, never RE5's leave
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase, true) == Button::Confirm);  // and READY again
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, false) == Button::Back);   // the host's start prompt
    CHECK(Input({Screen::Lobby, 3, 0, 0, 0, 1}, phase, false) == Button::None);    // the host choosing
    CHECK(Input({Screen::Lobby, 30, 0, 0, 0, 1}, phase, false) == Button::None);   // 30 is the guest's only
    CHECK(Input({Screen::Lobby, 10, 0, 1, 1, 1}, phase, false) == Button::None);   // 10 the host's only
    CHECK(Input({Screen::Lobby, 13, 0, 1, 1, 2}, OnlineEntryPhase::Starting, false) == Button::None);  // starting: too late
    CHECK(Input({Screen::Lobby, 11, 0, 0, 0, 2}, OnlineEntryPhase::Starting, false) == Button::None);
}

// The way back after a match (2026-11-29): the guest left RE5's lobby 0.4 s after it came up and the host, still on its
// way there, never got it. After a match the guest waits for the host to leave (its partner gone) or 12 s; a LEAVE from
// the lobby and the host go at once.
TEST_CASE("After a match the guest leaves RE5's lobby only after the host", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::Returning;
    ScreenState guest{Screen::Lobby, 3, 0, 1, 1, 1};
    guest.afterMatch = true;
    guest.lobbyWaitedMs = 400;
    CHECK(Input(guest, phase) == Button::None);           // the host is still there
    guest.lobbyWaitedMs = kGuestReturnWaitMs;
    CHECK(Input(guest, phase) == Button::Back);           // waited long enough
    guest.lobbyWaitedMs = 400;
    guest.partnerState = -1;
    CHECK(Input(guest, phase) == Button::Back);           // the host left
    guest.partnerState = 1;
    guest.state = 20;
    CHECK(Input(guest, phase) == Button::Confirm);        // RE5's "leave the lobby?" is answered whatever the wait
    ScreenState host{Screen::Lobby, 3, 0, 0, 0, 1};
    host.afterMatch = true;
    CHECK(Input(host, phase) == Button::Back);            // the host goes first
    ScreenState leave{Screen::Lobby, 3, 0, 1, 1, 1};      // LEAVE from the lobby, no match: at once
    CHECK(Input(leave, phase) == Button::Back);
    ScreenState error{Screen::Lobby, 0x46, 0, 1, 1, 1};
    error.afterMatch = true;
    CHECK(Input(error, phase) == Button::Confirm);        // the host's leaving shows the guest an error: answered
}
