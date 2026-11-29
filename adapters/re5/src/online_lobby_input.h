#pragma once

namespace rmre5::autopilot {

enum class OnlineEntryPhase { Idle, Connecting, ChoosingStage, WaitingForPartner, Starting, Failed, Returning };

namespace entry {

enum class Screen { Role, Stage, Create, SearchType, Lobby };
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

// The ready lobby reads its locally owned seat at +0x188. On the host only
// +0x670 == 2 enables Start. RE5 sends and acknowledges each ready message.
// `localReady` (the Rogue lobby, 2026-11-29): the guest's ready and the host's start wait until this player has chosen
// their character and perks and pressed READY; the guest's native ready is what the host sees as the partner's.
inline Button Input(const ScreenState& s, OnlineEntryPhase phase, bool localReady = true) {
    if (phase == OnlineEntryPhase::Idle || phase == OnlineEntryPhase::Failed) return Button::None;
    if (phase == OnlineEntryPhase::Returning) {
        if (ErrorPrompt(s)) return Button::Confirm;
        if (s.screen != Screen::Lobby) return s.state == 2 ? Button::Back : Button::None;
        if (s.state == 20) return Button::Confirm; // native Leave lobby confirmation
        if (s.role == 1 && s.afterMatch && s.partnerState >= 0 && s.lobbyWaitedMs < kGuestReturnWaitMs) return Button::None;
        return s.state == 3 || s.state == 10 || s.state == 30 ? Button::Back : Button::None;
    }
    if (s.screen != Screen::Lobby) return s.state == 2 ? Button::Confirm : Button::None;
    if (s.localSeat != s.role || (s.role != 0 && s.role != 1)) return Button::None;
    if (!localReady) return Button::None;
    if (s.role == 0 && s.partnerState == 2 && (s.state == 3 || s.state == 10)) return Button::Confirm;
    if (s.role == 1 && s.state == 3) return Button::Confirm;
    return Button::None;
}

} // namespace entry
} // namespace rmre5::autopilot
