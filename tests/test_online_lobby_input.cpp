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
    for (const int stage : {-1, 1, 107, 402}) CHECK(FromNativeStage(stage) == -1);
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
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, false) == Button::None);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, true) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 1}, phase, true) == Button::None);   // the partner still choosing
    // Leaving still works while choosing.
    CHECK(Input({Screen::Lobby, 3, 0, 1}, OnlineEntryPhase::Returning, false) == Button::Back);
}
