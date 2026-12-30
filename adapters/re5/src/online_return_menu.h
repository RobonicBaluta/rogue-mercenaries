#pragma once

#include "native_menu.h"
#include "online_lobby_input.h"

namespace rmre5::autopilot::entry {

// IsShowing sees only the top screen. The tester questionnaire or the public
// log-consent prompt can cover the co-op menu as soon as the match ends.
// A stopped map transfer uses EndOnlineRematch, bypassing BeginOnlineMatchReturn.
template<class Showing>
bool AtReturnMenu(OnlineEntryPhase phase, bool afterMatch, bool stoppedTrip, Showing&& showing) {
    using nativemenu::ScreenId;
    if (phase != OnlineEntryPhase::Returning) return false;
    if (showing(ScreenId::OnlineCoop)) return true;
    return (afterMatch || stoppedTrip) && (showing(ScreenId::OnlineRunAsk) || showing(ScreenId::OnlineLogsAsk));
}

}  // namespace rmre5::autopilot::entry
