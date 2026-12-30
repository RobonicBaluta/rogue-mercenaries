#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_lobby_gate.h"
#include "../adapters/re5/src/online_lobby_input.h"
#include "../adapters/re5/src/online_lobby_roster.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_return_menu.h"

using namespace rmre5::autopilot;
using namespace rmre5::autopilot::entry;

TEST_CASE("The online host menu offers only stages with a matching native world", "[online][online_lobby]") {
    using namespace rmre5::online_maps;
    for (const int key : {0, 1}) {
        REQUIRE(Supported(key));
        CHECK(NativeStage(key) == 400 + key);
        CHECK(FromNativeStage(NativeStage(key)) == key);
    }
    for (const int key : {-1, 8, 401}) {
        CHECK_FALSE(Supported(key));
        CHECK(NativeStage(key) == -1);
    }
    for (const int stage : {-1, 1, 408, 430}) CHECK(FromNativeStage(stage) == -1);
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

TEST_CASE("A trip that stops in RE5's lobby goes back to ONLINE CO-OP from its error boxes or before the start", "[online][online_lobby]") {
    // Each leavable state is one the return presses at (OK on an error box, Back before the start), as host and as guest.
    const std::pair<int, int> leavable[] = {{0x46, 0}, {12, 10}, {3, 0}, {10, 0}, {30, 0}};
    for (const auto& [state, sub] : leavable) {
        CHECK(LobbyLeavable(state, sub));
        for (const int role : {0, 1}) CHECK(Input({Screen::Lobby, state, sub, role}, OnlineEntryPhase::Returning) != Button::None);
    }
    // The start under way (11..14 the countdown, 0x50..0x52 the load), states nothing is pressed at (0..2, 4..9, 31), the
    // leaving states (0x47, 0x5A..) and none read (-1, 255).
    for (const int state : {11, 12, 13, 14, 0x50, 0x51, 0x52, 0, 1, 2, 4, 9, 31, 0x47, 0x5A, 92, -1, 255})
        CHECK_FALSE(LobbyLeavable(state, 0));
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

TEST_CASE("The run questionnaire completes the menu return for hosts and guests", "[online][online_lobby][online_return]") {
    using rmre5::nativemenu::ScreenId;
    constexpr auto phase = OnlineEntryPhase::Returning;
    const auto questions = [](ScreenId id) { return id == ScreenId::OnlineRunAsk; };
    for (int seat : {0, 1, 2, 3}) {
        CAPTURE(seat);
        // The host backs out first, then each guest once the host has left.
        ScreenState lobby{Screen::Lobby, 3, 0, seat ? 1 : 0, seat, seat ? -1 : 1, true};
        REQUIRE(Input(lobby, phase) == Button::Back);
        CHECK_FALSE(AtReturnMenu(phase, lobby.afterMatch, false, [](ScreenId) { return false; }));
        CHECK(AtReturnMenu(phase, lobby.afterMatch, false, questions));
        CHECK(AtReturnMenu(phase, lobby.afterMatch, false, [](ScreenId id) { return id == ScreenId::OnlineLogsAsk; }));
    }
    const auto coop = [](ScreenId id) { return id == ScreenId::OnlineCoop; };
    CHECK(AtReturnMenu(phase, true, false, coop));
    CHECK(AtReturnMenu(phase, false, false, coop));
    CHECK_FALSE(AtReturnMenu(phase, false, false, questions)); // cancelling a lobby before any match
    CHECK_FALSE(AtReturnMenu(phase, true, false, [](ScreenId id) { return id == ScreenId::Main; }));
    // EndOnlineRematch(true) during a map transfer sets only the trip timer.
    CHECK(AtReturnMenu(phase, false, true, questions));
    CHECK(AtReturnMenu(phase, false, true, [](ScreenId id) { return id == ScreenId::OnlineLogsAsk; }));
    CHECK_FALSE(AtReturnMenu(phase, false, true, [](ScreenId) { return false; }));
    CHECK_FALSE(AtReturnMenu(phase, false, true, [](ScreenId id) { return id == ScreenId::OnlineTryAsk; }));
    for (auto other : {OnlineEntryPhase::Idle, OnlineEntryPhase::Connecting, OnlineEntryPhase::WaitingForPartner,
                       OnlineEntryPhase::ChoosingStage, OnlineEntryPhase::Starting, OnlineEntryPhase::Failed}) {
        CHECK_FALSE(AtReturnMenu(other, true, false, questions));
        CHECK_FALSE(AtReturnMenu(other, false, true, questions));
        CHECK_FALSE(AtReturnMenu(other, true, false, coop));
    }
}

// A joiner without the mod (the 9 Dec tester logs: a player with no Rogue handshake took SUPER HOT's public seat, was ready,
// and the host's READY started the match with them; it ended ten seconds later on "diagnostic status 6").
TEST_CASE("The host's start waits for the partner's Rogue hello; the guest's ready does not", "[online][online_lobby]") {
    const auto phase = OnlineEntryPhase::WaitingForPartner;
    // The 9 Dec stranger: ready (2) and the host READY, but no hello heard: RE5's start is not pressed, its prompt goes back.
    CHECK(Input({Screen::Lobby, 3, 0, 0, 0, 2}, phase, true, false) == Button::None);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, true, false) == Button::Back);
    // Heard: the same presses as before.
    CHECK(Input({Screen::Lobby, 3, 0, 0, 0, 2}, phase, true, true) == Button::Confirm);
    CHECK(Input({Screen::Lobby, 10, 0, 0, 0, 2}, phase, true, true) == Button::Confirm);
    // The guest's own ready never waits on it (the host it joined by Rogue's search has the mod).
    CHECK(Input({Screen::Lobby, 3, 0, 1, 1, 1}, phase, true, false) == Button::Confirm);
}

TEST_CASE("The Rogue lobby's hello crosses whole; anything else is not it", "[online][online_lobby]") {
    namespace gate = rmre5::online_lobby_gate;
    gate::Packet packet{};
    REQUIRE(gate::Encode({1, "0.3.7e"}, packet));
    CHECK(packet[0] == 15);
    CHECK(packet[2] == 21);
    CHECK(packet[3] == 0);
    // The native detour consumes it by its size and its tag at +4, "RML1" read as one little-endian word.
    const std::uint32_t tag = static_cast<std::uint32_t>(packet[4]) | static_cast<std::uint32_t>(packet[5]) << 8 |
                              static_cast<std::uint32_t>(packet[6]) << 16 | static_cast<std::uint32_t>(packet[7]) << 24;
    CHECK(tag == 0x314C4D52u);
    CHECK(gate::kPacketSize == 40);
    gate::Hello heard;
    REQUIRE(gate::Decode(packet.data(), packet.size(), heard));
    CHECK(heard.slot == 1);
    CHECK(heard.modVersion == "0.3.7e");
    CHECK_FALSE(gate::Encode({16, "0.3.7e"}, packet));  // no such member slot
    CHECK_FALSE(gate::Encode({0, ""}, packet));
    REQUIRE(gate::Encode({0, "0.3.7e"}, packet));
    auto bad = packet;
    bad[2] = 3;  // the handshake's protocol
    CHECK_FALSE(gate::Decode(bad.data(), bad.size(), heard));
    bad = packet;
    bad[7] = '2';
    CHECK_FALSE(gate::Decode(bad.data(), bad.size(), heard));
    bad = packet;
    bad[39] = 'x';  // a version with no end inside its 32 bytes
    CHECK_FALSE(gate::Decode(bad.data(), bad.size(), heard));
    CHECK_FALSE(gate::Decode(packet.data(), packet.size() - 1, heard));
}

TEST_CASE("A partner without a Rogue hello is refused after the grace; one with it is Rogue; a late hello lifts it",
          "[online][online_lobby]") {
    namespace gate = rmre5::online_lobby_gate;
    using V = gate::Verdict;
    // The 9 Dec stranger: in the lobby at 10.0, never a hello.
    gate::Gate stranger;
    CHECK(stranger.Step(false, -1.0, 9.0) == V::NoPartner);
    CHECK(stranger.Step(true, -1.0, 10.0) == V::Checking);
    CHECK(gate::HoldsStart(V::Checking));
    CHECK(stranger.Step(true, -1.0, 15.9) == V::Checking);
    CHECK(stranger.Step(true, -1.0, 16.0) == V::Refused);
    CHECK(gate::HoldsStart(V::Refused));
    CHECK(stranger.Step(true, -1.0, 40.0) == V::Refused);  // stays refused while they stay
    // A Rogue guest: its hello a frame before RE5's lobby shows it, then every second.
    gate::Gate rogue;
    CHECK(rogue.Step(true, 19.8, 20.0) == V::Rogue);
    CHECK_FALSE(gate::HoldsStart(V::Rogue));
    CHECK(rogue.Step(true, 21.0, 21.0) == V::Rogue);
    // A slow link: the hello comes after the grace; the refusal lifts.
    gate::Gate slow;
    CHECK(slow.Step(true, -1.0, 30.0) == V::Checking);
    CHECK(slow.Step(true, -1.0, 37.0) == V::Refused);
    CHECK(slow.Step(true, 37.5, 37.5) == V::Rogue);
    // The Rogue partner leaves and a stranger takes the seat: the old partner's hellos do not count for them.
    CHECK(rogue.Step(false, 25.0, 26.0) == V::NoPartner);
    CHECK(rogue.Step(true, 25.0, 30.0) == V::Checking);
    CHECK(rogue.Step(true, 25.0, 36.0) == V::Refused);
}

TEST_CASE("Trial seats use the guest role and hold the host for every READY", "[online][online_lobby][trial]") {
    const auto phase = OnlineEntryPhase::WaitingForPartner;
    CHECK(HostCapacity(2, true, false, false, true) == 4);
    CHECK(HostCapacity(2, false, false, false, true) == 2);
    CHECK(HostCapacity(2, true, true, false, true) == 2);
    CHECK(HostCapacity(2, true, false, true, true) == 2);
    CHECK(HostCapacity(2, true, false, false, false) == 2);
    for (const int seat : {1, 2, 3}) {
        CHECK(Input({Screen::Lobby, 3, 0, 1, seat, 1}, phase) == Button::Confirm);
        CHECK(Input({Screen::Lobby, 30, 0, 1, seat, 2}, phase, false) == Button::Back);
        CHECK_FALSE(MatchesRole(0, seat));
    }
    CHECK_FALSE(MatchesRole(1, 4));
    CHECK_FALSE(MatchesRole(1, -1));
    for (int mask = 0; mask < 8; ++mask) {
        const auto party = PartyOf({1, 1 + (mask & 1), 1 + ((mask >> 1) & 1), 1 + ((mask >> 2) & 1)});
        CHECK(party.Players() == 4);
        const auto press = Input({Screen::Lobby, 3, 0, 0, 0, party.Partner(2)}, phase);
        CHECK((press == Button::Confirm) == (mask == 7));
    }
    CHECK(PartyOf({1, 2, 2, 0}).Partner(2) == 2);
    CHECK(PartyOf({1, 0, 2, 2}).Partner(2) != 2);
    CHECK(PartyOf({1, 2, 3, 5}).Players() == 2);
    CHECK(PartyOf({1, 2, 2, 2}).Partner(1) != 2);
}

TEST_CASE("Each active guest must answer with the current lobby version", "[online][online_lobby][trial]") {
    namespace gate = rmre5::online_lobby_gate;
    rmre5::online_roster::Group group;
    group.players = 4;
    group.localRunSeat = 0;
    group.members = {0, 6, 9, 2};
    struct Heard { std::uint32_t at = 0; std::string modVersion; };
    std::array<Heard, 16> heard{};
    for (const int m : {2, 6, 9}) {
        gate::Packet pkt{};
        gate::Hello hello;
        REQUIRE(gate::Encode({static_cast<std::uint8_t>(m), "0.4.0g"}, pkt));
        REQUIRE(gate::Decode(pkt.data(), pkt.size(), hello));
        CHECK_FALSE(gate::AllGuestsHeard(group, heard, 9000, "0.4.0g"));
        heard[hello.slot] = {9000, hello.modVersion};
    }
    CHECK(gate::AllGuestsHeard(group, heard, 9000, "0.4.0g"));
    heard[6].at = 4999;
    CHECK_FALSE(gate::AllGuestsHeard(group, heard, 9000, "0.4.0g"));
    heard[6] = {9000, "0.4.0f"};
    CHECK_FALSE(gate::AllGuestsHeard(group, heard, 9000, "0.4.0g"));
}

TEST_CASE("A group continuation takes exactly the saved player count", "[online][trial]") {
    for (int size : {3, 4}) {
        CHECK(HostCapacity(2, true, false, true, true, size) == size);
        CHECK_FALSE(SavedPartyReady(size, size - 1));
        CHECK(SavedPartyReady(size, size));
        CHECK_FALSE(SavedPartyReady(size, size + 1));
    }
    CHECK(HostCapacity(2, true, false, true, true, 5) == 2);
    CHECK(HostCapacity(2, true, false, true, true) == 2);
}

TEST_CASE("A guest sees the trial capacity before anyone else joins", "[online][trial][lobby-roster]") {
    using rmre5::online_sessions::lobby_roster::Capacity;
    CHECK(Capacity("4", "") == 4);   // original 0.4.0g trial
    CHECK(Capacity("", "3") == 3);   // a saved group's private rejoin
    CHECK(Capacity("", "4") == 4);
    CHECK(Capacity("4", "3") == 3);
    CHECK(Capacity("", "") == 2);
    CHECK(Capacity("1", "5") == 2);
    CHECK(Capacity("04", "03") == 2);
}

TEST_CASE("Lobby cards follow their claimed native seats despite gaps and reversed Steam order", "[online][trial][lobby-roster]") {
    using namespace rmre5::online_sessions;
    lobby_roster::Sample sample;
    // On P3, first see P4, then the host, with P2 absent.
    auto* guest = sample.Claim(3, false, 2, 4);
    REQUIRE(guest);
    guest->name = "Guest%204";
    guest->wear = "jill/bsaa";
    guest->ping = 42;
    guest->ready = lobby_roster::Ready("31", 3);
    auto* host = sample.Claim(0, true, 2, 4);
    REQUIRE(host);
    host->name = "Host";
    CHECK(sample.seats[0].name == "Host");
    CHECK_FALSE(sample.seats[1].present);
    CHECK_FALSE(sample.Claim(2, false, 2, 4));  // a claim cannot overwrite the local seat
    CHECK_FALSE(sample.Claim(0, false, 2, 4));  // only the owner can claim the host seat
    CHECK_FALSE(sample.Claim(1, true, 2, 4));
    CHECK(sample.seats[3].name == "Guest%204");
    CHECK(sample.seats[3].wear == "jill/bsaa");
    CHECK(sample.seats[3].ping == 42);
    CHECK(sample.seats[3].ready);
    CHECK_FALSE(lobby_roster::Ready("31", 1));  // a late update from the previous seat
    CHECK_FALSE(lobby_roster::Ready("30", 3));
    CHECK_FALSE(lobby_roster::Ready("", 3));
    CHECK_FALSE(lobby_roster::Ready("311", 3));

    // A second claimant hides both people until a fresh sample resolves it.
    CHECK_FALSE(sample.Claim(3, false, 2, 4));
    CHECK_FALSE(sample.seats[3].present);
    CHECK_FALSE(sample.seats[3].ready);
    CHECK(sample.seats[3].name.empty());
    CHECK(sample.seats[3].wear.empty());
    CHECK(sample.seats[3].ping == -1);
    sample = {};
    CHECK_FALSE(sample.Claim(3, false, 0, 3));
    CHECK_FALSE(sample.Claim(-1, false, 0, 4));
    CHECK_FALSE(sample.Claim(4, false, 0, 4));
    REQUIRE(sample.Claim(1, false, 0, 4));
    CHECK_FALSE(sample.seats[3].present);
    CHECK_FALSE(sample.seats[0].present);
}

TEST_CASE("group lobby file checks wait for the seat sample and report one mismatch at a time", "[online][online_lobby]") {
    namespace ls = rmre5::online_sessions;
    ls::lobby_roster::Sample sample;
    sample.Claim(3, false, 0, 4)->build = "other";
    sample.Claim(1, false, 0, 4)->build = "outdated";
    sample.Claim(2, false, 0, 4)->build = "";
    CHECK(ls::lobby_roster::Mismatch(sample.seats, "ours", 0xf) == 1);
    sample.seats[1].build = "ours";
    CHECK(ls::lobby_roster::Mismatch(sample.seats, "ours", 0xf) == 3);
    CHECK(ls::lobby_roster::Mismatch(sample.seats, "ours", 0x7) == -1);  // P4 left before the Steam update
    sample.seats[3] = {};
    CHECK(ls::lobby_roster::Mismatch(sample.seats, "ours", 0xf) == -1);
}

TEST_CASE("group leave text names present seats and a test start cannot advertise ranked play", "[online][coop]") {
    namespace roster = rmre5::online_sessions::lobby_roster;
    CHECK(roster::LeaveLine(0, 7).find("closes the lobby for everyone") != std::string::npos);
    CHECK(roster::LeaveLine(2, 7) == "P3 leaves. Still here - P1, P2. Press again to leave.");
    CHECK(roster::LeaveLine(3, 13) == "P4 leaves. Still here - P1, P3. Press again to leave.");
    CHECK(roster::RuleLine(8, false, false) == "TEST / A8 / NO POST");
    CHECK(roster::RuleLine(8, false, true) == "RESUME / A8 / RANKED");
    CHECK(roster::RuleLine(1, true, false) == "CO-OP TRIAL / A1 / NO POST");
}
