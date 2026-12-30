#pragma once

// Drives the game's own Mercenaries setup screens after START RUN; see
// autopilot.cpp.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "online_lobby_input.h"

#include "online_lobby_browser.h"

namespace rmre5::autopilot {

struct Plan {
    int stage = 0;        // uIdStartUp21 row (0..stage_count-1)
    int costume = 0;      // uIdStartUp22 slot (the game's character/costume index)
    int stage_count = 8;  // rows to cycle through when the game refuses a locked stage
    // M10 local co-op: MODE SELECT's row (0 Solo, 2 Split screen) and player 2's costume slot (-1:
    // the game's default). With 2 the stage is answered as in Solo, both costumes are written, and
    // the two-player lobby is the game's (player 2 joins with START), unless skip_lobby: a later
    // arena of a co-op run, whose lobby fields (SetLobby) are written back and the lobby skipped.
    int mode = 0;
    int costume2 = -1;
    bool skip_lobby = false;
};
/// M10: the split-screen lobby's game work fields once both players are in (read at a co-op run's
/// first match), written back when a later arena's lobby is skipped. Empty: none known.
void SetLobby(const std::vector<std::pair<int, std::uint32_t>>& fields);
bool LobbyKnown();

// Queues the hooks; call before MH_ApplyQueued.
bool Install();
bool Available();
// Starts driving the next screens (uIdStartUp20 -> 21 -> 22) with this plan.
/// True when a match can be restarted on another stage without any screen: the flow
/// script hooks and the results screen hook are in place.
bool CanChangeStage();
void Arm(const Plan& plan);
/// Hide the game-over overlay while a co-op stage transition is pending.
void SetQueuedCoopStage(bool queued);
void Disarm(const char* reason);
bool Armed();
/// After a run's last match: its Mercenaries results screen is skipped like a stage change's
/// (no stats page, no record written to the game's save) and the Mercenaries menu script's
/// first step answers "back", so the game returns to its title Play menu. Cleared by Arm and
/// once the script has taken it. Needs CanChangeStage().
void ReturnToTitle(bool on);
bool ReturningToTitle();
/// A run's match is on (the mod sets it every tick): if it is quit (the pause menu, the game
/// over), the match's quit state finds the Mercenaries phase cleared and writes no save.
void SetRunMatch(bool on);
/// While on, the game's save file write finishes without writing (re5::addr::kFnSaveFileWrite):
/// the mod sets it while a run is on and for a while after its match, so no way of leaving a
/// run's match (the pause menu's quit among them) changes savedata.bin.
void SetSaveGuard(bool on);
// Game thread: times out an autopilot that could not finish.
void OnGameTick();

/// Developer mode (M10 F0): the next time the game's Mercenaries menu script asks Iniciar/Solo/Duo
/// while the autopilot is not armed, it is answered with Iniciar and this mode (game work +0x5CC: 0 Solo,
/// 1 Duo online, 2 Split screen) and the screens after it are the game's own. -1 clears it.
void SetDevMercenariesMode(int mode);
/// Enter online Duo and auto-select RE5's Host (0) or Join (1) route.
void SetOnlineMercenariesRole(int role);
/// Starting arena chosen on this host's Rogue menu, retained between lobbies.
void SetOnlineHostStage(int stage);
int OnlineHostStage();
/// The arena changed in the host's lobby (the Online view, 2026-12-24): allowed while no entry runs or the host's lobby waits
/// for READY (each PC's first setup loads it, host.cpp), never once RE5 starts the arena. False when refused.
bool SetLobbyHostStage(int stage);
/// Quick Join skips hosts above this Ascension level (the player's own highest; -1 none skipped).
void SetQuickJoinHighest(int highest);
void PreferFourthSeat(bool enabled);
// A replay stays within the current Duo session. Only the native ready lobby,
// map screen and match setup may consume this one-shot selection.
bool ArmOnlineRematch(bool host, int stage, std::uintptr_t session);
int OnlineRematchStage();
/// A map travel's replay is armed (its stage may read -1 while the session handle is checked): not a session's first match.
bool OnlineRematchArmed();
/// Ends the replay's arming. `toMenus`: a stop during the trip; while RE5's ready lobby can still be left (LobbyLeavableNow:
/// its error box or before the start) the entry goes back to ONLINE CO-OP, where a kept run's rejoin starts by itself;
/// else the entry ends as it is (a match the stop's own return leaves). True when the return to ONLINE CO-OP began.
bool EndOnlineRematch(bool toMenus = false);
/// RE5's ready lobby ran within the last half second at a state the return leaves by itself (entry::LobbyLeavable).
bool LobbyLeavableNow();
/// A trip's replay is armed and RE5's ready lobby for it ran within the last second (Steam's word is not held then).
bool ReplayLobbyUp();
bool BeginOnlineMatchReturn(bool host, bool afterDefeat = false);
bool ReturningFromOnlineMatch();
/// Seconds since the online entry's phase last changed.
double OnlineEntryPhaseSeconds();
bool ShowingNativeOnlineDefeat();
OnlineEntryPhase OnlineEntryStatus();
bool OnlineEntryIsHost();
int OnlineEntryRole();
void CancelOnlineEntry();
void FailOnlineEntry();
void FinishOnlineEntry();
bool OnlineFlowAvailable();
/// Arm either public Quick Join or a guest who will accept a private Steam invitation.
void SetOnlineGuestMode(bool quick, bool invited);
bool OnlineInviteFlowAvailable();
/// Use RE5's Steam Friends interface. A valid lobby opens its invite dialog, zero opens Friends.
bool OpenSteamPartyOverlay(std::uint64_t lobby);
void RequestPartyOverlay();
/// The Rogue lobby (2026-11-29): with both players in RE5's ready lobby (the first arena, not a replay), each chooses
/// character and perks and presses READY; RE5's ready (guest) and start (host) wait for it. `driver` runs once a frame
/// in the ready lobby's update with the lobby's menu object (game thread), while the Rogue lobby is up.
using LobbyDriver = void (*)(std::uintptr_t menu);
void SetLobbyDriver(LobbyDriver driver);
bool RogueLobbyActive();
bool RogueLobbyReady();
void SetRogueLobbyReady();
/// Unready (2026-11-30): READY taken back while the arena has not started; RE5's own ready (the guest's) or start prompt
/// (the host's) is then cancelled in the lobby's input (entry::Input). False once RE5 is starting the arena.
bool TakeBackRogueLobbyReady();
/// The host's start held while its lobby partner is not known to have Rogue Mercenaries (online_lobby_gate.h, 2026-12-10,
/// the 9 Dec tester logs), or while a seat does not hold the costume its player readied (online_costume_watch.h,
/// 2026-12-20): RE5's start is not pressed, and a start prompt already up goes back (entry::Input). `until`: what the log
/// says it waits for.
void HoldHostStart(bool hold, const char* until = "the partner's Rogue hello is heard");
/// The partner in the ready lobby: -1 nobody in the seat, 1 choosing, 2 ready (RE5's +0x670, whose 0 is an empty seat).
int RogueLobbyPartnerState();
entry::Party LobbyParty();
int LobbyPlayers();
int LobbyLocalSlot();
bool LobbyCanInvite();
bool LobbyGroup();
int LobbyCostumeFor(int seat);
/// The partner seat's costume slot in RE5's ready lobby (game work +0x600 + 4 * that seat; -1 none). It is the partner's
/// current pick once it reached this machine (each pick is worn as it is made, and sent again once both are here);
/// before that, the lobby's default.
int RogueLobbyPartnerCostume();
/// Inside the Rogue lobby's driver (game thread): this machine's seat wears costume slot `costume` the way RE5's lobby
/// changes it (game work +0x600 + 4 * seat and the lobby's copy, the partner sent the change). The seat, or -1 when it
/// could not. `quiet`: no log line (the sends every few seconds while both wait).
int WearLobbyCostume(int costume, bool quiet = false);
/// The costume slot this machine's seat last wore in this lobby (-1: none yet).
int WornLobbyCostume();
/// The costume slot RE5's lobby holds for this machine's own seat now (-1: not read).
int LobbySeatCostume();
/// The costume slot of the pick the partner published in the Steam lobby (-1: none known), for the host's start
/// (online_lobby_gate.inc) and the match's setup (host.cpp).
void SetPartnerPickCostume(int costume);
int PartnerPickCostume();
online_lobby::Browser GetOnlineBrowser();
void SubmitBrowserPointer(online_lobby::PointerRequest request);
void CompleteOnlineBrowser();
/// Browse Hosts' empty list (q-empty, 2026-12-10): HOST PUBLIC leaves the search; the menus then host a public lobby
/// (TakeHostPublicRequest, once).
/// Quick Join's settled search with nobody to join asks the same by itself (`fromQuickJoin`; F1 "post", the Online: The Next
/// Things workshop, 2026-12-19): the lobby then says so on its empty seat.
void RequestHostPublic(bool fromQuickJoin = false);
bool TakeHostPublicRequest(bool* fromQuickJoin = nullptr);
/// Why the last join failed, in the player's words (online_join_reason.h; once, empty when none): RE5's own error dialog
/// with Steam's answer to the entry, or the join's or the search's timeout. mod.cpp shows it.
std::string TakeJoinFailure();
/// Menu input bits added to the game's menu input query (kFnMenuInput) on this thread until
/// replaced. Returns the previous bits so a caller can restore them after one move().
unsigned InjectMenuBits(unsigned bits);
unsigned DecideBits();

}  // namespace rmre5::autopilot
