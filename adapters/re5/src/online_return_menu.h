#pragma once

#include "native_menu.h"
#include "online_lobby_input.h"

namespace rmre5::autopilot::entry {

// IsShowing sees only the top screen. The tester questionnaire or the public
// log-consent prompt can cover the co-op menu as soon as the match ends.
template<class Showing>
bool AtReturnMenu(OnlineEntryPhase phase, bool afterMatch, Showing&& showing) {
    using nativemenu::ScreenId;
    return phase == OnlineEntryPhase::Returning &&
           (showing(ScreenId::OnlineCoop) || (afterMatch && (showing(ScreenId::OnlineRunAsk) || showing(ScreenId::OnlineLogsAsk))));
}

}  // namespace rmre5::autopilot::entry
