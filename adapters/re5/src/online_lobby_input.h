#pragma once

#include <array>

namespace rmre5::autopilot {

enum class OnlineEntryPhase { Idle, Connecting, ChoosingStage, WaitingForPartner, Starting, Failed, Returning };

namespace entry {

enum class Screen { Role, Stage, Create, SearchType, Lobby };
// A role is host or guest. A guest can occupy any of the three guest seats.
constexpr bool MatchesRole(int role, int seat) {
    return role == 0 ? seat == 0 : role == 1 && seat >= 1 && seat <= 3;
}

constexpr int HostCapacity(int native, bool tester, bool daily, bool resuming, bool supported, int savedPlayers = 2) {
    if (!tester || daily || !supported || native < 1 || native > 2) return native;
    if (resuming) return savedPlayers == 3 || savedPlayers == 4 ? savedPlayers : native;
    return 4;
}
constexpr bool SavedPartyReady(int required, int present) {
    return required <= 2 || (required <= 4 && required == present);
}

struct Party {
    unsigned present = 1; // bit per native seat
    unsigned ready = 0;
    int Players() const { return 1 + !!(present & 2) + !!(present & 4) + !!(present & 8); }
    bool Group() const { return (present & 12) != 0; }
    // RE5's Mercenaries prompt itself needs P2. Never substitute a later seat for a vacant P2.
    bool AllGuestsReady() const { return (present & 2) && (ready & present) == (present & ~1u); }
    int Partner(int mirror) const {
        if (!Group()) return mirror;
        return mirror == 2 && AllGuestsReady() ? 2 : 1;
    }
};
inline Party PartyOf(const std::array<int, 4>& states) {
    Party party;
    for (int i = 1; i < 4; ++i) {
        if (states[i] == 1 || states[i] == 2) party.present |= 1u << i;
        if (states[i] == 2) party.ready |= 1u << i;
    }
    return party;
}

enum class Button { None, Confirm, Back };

struct ScreenState {
    Screen screen;
    int state;
    int substate;
    int role;
    int localSeat = -1;
    int partnerState = -1;
    bool afterMatch = false;  // the return after an online match (not a LEAVE from the lobby)
    int lobbyWaitedMs = 0;    // how long this return has been in RE5's ready lobby
};

// After a match the guest leaves RE5's lobby only once the host has (its partner gone) or after this long: the host's
// way back runs through the same lobby and stalled when the guest left first (2026-11-29).
inline constexpr int kGuestReturnWaitMs = 12000;

inline bool ErrorPrompt(const ScreenState& s) {
    if (s.screen == Screen::Lobby) return s.state == 0x46 || (s.state == 12 && s.substate == 10);
    if (s.screen == Screen::Create && s.state == 10 && s.substate == 10) return true;
    return s.screen != Screen::Stage && s.state == 0x1E;
}

// RE5's ready lobby at a state the return to ONLINE CO-OP leaves by itself, one Input(Returning) presses at: its error
// boxes (0x46; 12 with substate 10, the countdown's) take OK, choosing (3), the start prompt (10) and the guest's ready wait
// (30) take Back. Not its other states (the start under way, 11..14 and 0x50..0x52, loads the match whatever is pressed;
// others wait for RE5 and nothing would be pressed). A trip between arenas that stops in the lobby goes back to ONLINE
// CO-OP from here (2026-12-23, lobby 109775244189015183: the guest's stop left RE5's error box to RE5, which went to the
// title screen, and its rejoin never started).
inline bool LobbyLeavable(int state, int substate) {
    return ErrorPrompt({Screen::Lobby, state, substate, 0}) || state == 3 || state == 10 || state == 30;
}

// The ready lobby reads its locally owned seat at +0x188. On the host only
// +0x670 == 2 enables Start. RE5 sends and acknowledges each ready message.
// `localReady` (the Rogue lobby, 2026-11-29): the guest's ready and the host's start wait until this player has chosen
// their character and perks and pressed READY; the guest's native ready is what the host sees as the partner's.
// `partnerChecked` (2026-12-10, the 9 Dec tester logs: the host's READY started a match with a player who had no Rogue
// Mercenaries): the host's start also waits until its partner's Rogue hello is heard (online_lobby_gate.h); a start prompt
// already up (10) goes back to choosing, as an unready's does.
inline Button Input(const ScreenState& s, OnlineEntryPhase phase, bool localReady = true, bool partnerChecked = true) {
    if (phase == OnlineEntryPhase::Idle || phase == OnlineEntryPhase::Failed) return Button::None;
    if (phase == OnlineEntryPhase::Returning) {
        if (ErrorPrompt(s)) return Button::Confirm;
        if (s.screen != Screen::Lobby) return s.state == 2 ? Button::Back : Button::None;
        if (s.state == 20) return Button::Confirm; // native Leave lobby confirmation
        if (s.role == 1 && s.afterMatch && s.partnerState >= 0 && s.lobbyWaitedMs < kGuestReturnWaitMs) return Button::None;
        return s.state == 3 || s.state == 10 || s.state == 30 ? Button::Back : Button::None;
    }
    if (s.screen != Screen::Lobby) return s.state == 2 ? Button::Confirm : Button::None;
    if (!MatchesRole(s.role, s.localSeat)) return Button::None;
    // Unready (2026-11-30, the user: "in online lobbies you cannot 'unready' yourself, that should be a feature"): READY
    // taken back takes back RE5's own with its cancel, as a player's B does: the guest's ready (30: its lobby sends seat
    // status 1 and goes back to choosing, 3, once the host has it) and the host's start prompt (10, back to 3). Only this
    // mod's Confirm reaches either state, so nothing else is undone; choosing (3) gets nothing (B there is RE5's leave).
    if (!localReady) return (s.role == 1 && s.state == 30) || (s.role == 0 && s.state == 10) ? Button::Back : Button::None;
    if (s.role == 0 && !partnerChecked) return s.state == 10 ? Button::Back : Button::None;
    if (s.role == 0 && s.partnerState == 2 && (s.state == 3 || s.state == 10)) return Button::Confirm;
    if (s.role == 1 && s.state == 3) return Button::Confirm;
    return Button::None;
}

} // namespace entry
} // namespace rmre5::autopilot
