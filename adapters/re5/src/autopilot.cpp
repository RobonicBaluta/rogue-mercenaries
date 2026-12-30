// Drives the game's own Mercenaries setup screens after START RUN.
//
// The native menu's START RUN is the game's own "Los Mercenarios" decide, so
// the game opens uIdStartUp20 (Iniciar, then Solo/Duo), uIdStartUp21 (stage)
// and uIdStartUp22 (character/costume) as usual. While armed, this module
// writes each screen's cursor field before its move() and feeds the game's
// menu input query a "decide" press for that call only, so every transition
// (sounds, fades, game work writes, the loading screen) is the game's own.

#include "autopilot.h"
#include "hook_create.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>

#include "engine.h"
#include "host.h"
#include "net_probe.h"
#include "log.h"
#include "memory.h"
#include "native_menu.h"
#include "online_costume_watch.h"
#include "online_join_reason.h"
#include "online_maps.h"
#include "online_return_menu.h"
#include "online_sessions.h"
#include "online_try.h"
#include "re5_layout.h"

namespace rmre5::autopilot {
namespace {

using MoveFn = void(__thiscall*)(std::uintptr_t self);
using MenuInputFn = std::uint32_t(__stdcall*)(int pad, int mode);
using FadeFn = void(__thiscall*)(std::uintptr_t self, float alpha, int frames);
using FlowStepFn = int(__thiscall*)(std::uintptr_t ctx, int kind);
using FlowStep20Fn = int(__thiscall*)(std::uintptr_t ctx);

constexpr std::uint8_t kStateInput = 2;
constexpr std::uint8_t kStateModeInput = 10;  // uIdStartUp20's Solo/Duo page
constexpr std::uint8_t kStateLoading = 80;    // uIdStartUp22 after the character decide
constexpr int kItemStart = 0;                 // "Iniciar"
constexpr int kModeSolo = 0;
constexpr DWORD kTimeoutMs = 45000;  // a stage change passes the time-up and the results screen
// A decide the screen has not taken after this long means the row is locked
// in the game's own save (stages and costumes unlock with ranks).
constexpr DWORD kDenyMs = 1500;

MenuInputFn g_origMenuInput = nullptr;
FlowStepFn g_origFlowStep = nullptr;
FlowStep20Fn g_origFlowStep20 = nullptr;
std::atomic<bool> g_flowHooks{false};
MoveFn g_origMove20 = nullptr;
MoveFn g_origMove21 = nullptr;
MoveFn g_origMove22 = nullptr;
MoveFn g_origMove25 = nullptr;
MoveFn g_origMove26 = nullptr;
MoveFn g_origHostSlots = nullptr;
MoveFn g_origSearchType = nullptr;
MoveFn g_origReadyLobby = nullptr;
std::atomic<bool> g_enabled{false};
std::atomic<bool> g_armed{false};
std::atomic<int> g_stage{0};
std::atomic<int> g_costume{0};
std::atomic<int> g_screen{0};  // screen being driven, for the log
std::atomic<DWORD> g_armedAt{0};
std::atomic<int> g_stageCount{8};
std::atomic<int> g_stageTries{0};
std::atomic<bool> g_costumeFallback{false};
std::atomic<bool> g_faded{false};
std::atomic<DWORD> g_injectSince{0};  // first decide injected on the current screen
std::atomic<unsigned> g_lockedStages{0};  // bit per stage the game refused this session
// Set around one screen's move(): its own input query then reports decide.
thread_local std::uint32_t t_injectBits = 0;  // menu input bits added for this frame
std::atomic<bool> g_resultsHook{false};
std::atomic<bool> g_toTitle{false};  // a run is over: skip its results screen, then back to the title
std::atomic<int> g_devMercMode{-1};  // SetDevMercenariesMode
std::atomic<bool> g_onlineSetupHook{false};
std::atomic<int> g_entryRole{-1};
std::atomic<OnlineEntryPhase> g_entryPhase{OnlineEntryPhase::Idle};
std::atomic<DWORD> g_entryPhaseAt{0};
std::atomic<int> g_onlineHostStage{0};
std::atomic<std::uintptr_t> g_rematchSession{0};
std::atomic<int> g_rematchStage{-1};
enum class OnlineReturnScreen { Idle, NativeDefeat, Menus };
std::atomic<OnlineReturnScreen> g_onlineMatchReturn{OnlineReturnScreen::Idle};
void ReachedOnlineReturnMenu() {
    auto defeat = OnlineReturnScreen::NativeDefeat;
    g_onlineMatchReturn.compare_exchange_strong(defeat, OnlineReturnScreen::Menus);
}
std::atomic<bool> g_stageMaskVerified{false};
thread_local const entry::ScreenState* t_entryScreen = nullptr;
// The Rogue lobby (2026-11-29).
std::atomic<LobbyDriver> g_lobbyDriver{nullptr};
thread_local std::uintptr_t t_lobbyMenu = 0;  // the ready lobby's menu object while its driver runs
std::atomic<bool> g_rogueReady{false};
std::atomic<bool> g_hostStartHeld{false};  // the host's partner has not said its Rogue hello (online_lobby_gate.h)
std::atomic<int> g_lobbyPartner{-1};
std::atomic<entry::Party> g_lobbyParty{entry::Party{}};
std::atomic<int> g_lobbySlot{-1};
std::atomic<bool> g_lobbyGroup{false};
std::array<std::atomic<int>, 4> g_partyCostume{{-1, -1, -1, -1}};
std::atomic<DWORD> g_lobbyRanAt{0};  // RE5's ready lobby last ran in a managed Duo setup (GetTickCount; 0 never)
std::atomic<int> g_lobbyRanState{-1};  // ... and its state and substate after that frame's move
std::atomic<int> g_lobbyRanSubstate{-1};
std::atomic<DWORD> g_tripReturnAt{0};  // a stopped trip's way back to ONLINE CO-OP began (EndOnlineRematch; 0 none)
std::atomic<int> g_lobbyPartnerCostume{-1};  // the partner seat's costume slot in RE5's ready lobby (Lobby B)
std::atomic<int> g_wornCostume{-1};           // the costume slot this machine's READY wore (sent again when a partner comes)
// The seat-rank function's own start (kFnLobbySeatCostume), read before LobbySeatRankDetour covers it with its jump: the
// costume wear checks this, not the hooked bytes (2026-11-30: both machines' "costume change is not the known code" once
// the hook went in, so the lobby's character never went on; da68ea1).
std::atomic<bool> g_seatCostumeCode{false};
std::atomic<int> g_ownSeatCostume{-1};        // the costume slot RE5's lobby holds for this machine's own seat now
std::atomic<int> g_partnerPickCostume{-1};    // the costume slot of the pick the partner published (SetPartnerPickCostume)
// The ready lobby's own seat: when its costume goes out again and when it is put back (online_costume_watch.h). Shared, not per
// thread: RE5 runs the lobby's update on whichever worker thread (2026-11-30: five threads each sent their own four, `costume
// slot 17 sent again to the partner (1 of 4)` from t32600, t90472, t96396 and t78016 in one second).
std::mutex g_costumeWatchMutex;
online_costume::Watch g_costumeWatch;
std::atomic<DWORD> g_returnLobbyAt{0};        // when a return first found RE5's ready lobby (0: not yet)
std::atomic<bool> g_onlineBrowserWanted{false};
std::atomic<bool> g_onlineQuick{false};
std::atomic<bool> g_onlineInvite{false};
std::atomic<bool> g_partyOverlayRequested{false};
std::atomic<bool> g_waitingOnInvite{false};
std::atomic<bool> g_inviteJoinHook{false};
thread_local bool t_queueInviteJoin = false;
using RequestJoinFn = void(__thiscall*)(std::uintptr_t, int);
RequestJoinFn g_origRequestJoin = nullptr;
std::mutex g_browserMutex;
online_lobby::Browser g_browser;
online_lobby::PointerRequest g_browserPointer;
online_lobby::SearchRetry g_searchRetry; // protected by g_browserMutex
thread_local std::uint32_t t_blockBrowserButtons = 0;
std::uint64_t g_browserRevision = 0;
DWORD g_browserProgressAt = 0; // protected by g_browserMutex
// M11b C3: when the last search settled, and its lobbies' listings (online_lobby::Listing), read again each second while the
// list shows. Game menu thread only.
std::uint64_t g_listSettledAt = 0;
std::vector<online_lobby::Listing> g_listings;
std::uint64_t g_listingsAt = 0;
// The hosts count last logged (and noted for the online try's upload, online_try.h): set again by each settled search, so a
// second search with the same count still says it.
std::size_t g_loggedHosts = static_cast<std::size_t>(-1);
std::ptrdiff_t g_loggedGreyed = -1;
void LogHostsListed(const std::vector<online_lobby::Listing>& listings) {
    const auto greyed = std::count_if(listings.begin(), listings.end(),
                                      [](const online_lobby::Listing& x) { return x.fit != online_lobby::Fit::Joinable; });
    g_loggedHosts = listings.size();
    g_loggedGreyed = greyed;
    RM_LOGI("online lobby: %u host(s) listed, %d of another version or other files (greyed, CAN'T JOIN)",
            static_cast<unsigned>(g_loggedHosts), static_cast<int>(greyed));
    onlinetry::Note(std::to_string(g_loggedHosts) + (g_loggedHosts == 1 ? " host listed" : " hosts listed") +
                    (greyed > 0 ? " (" + std::to_string(greyed) + " of another version)" : std::string()));
}
// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10). Game menu thread only:
// - the player moved the cursor in this list (until then it stays on the best connection, B4);
bool g_browseMoved = false;
// - Quick Join's pick, shown kQuickShowMs before it joins (q-quick): its native row, its name and when it was picked;
int g_quickRow = -1;
// Quick Join by level (the Online view workshop's q-qjlevel, 2026-12-24): the joining player's own highest Ascension open; a host
// above it is skipped (-1: none skipped). Set as Quick Join starts.
std::atomic<int> g_quickHighest{-1};
std::atomic<bool> g_fourthSeat{false};
std::array<char, 32> g_quickName{};
std::uint64_t g_quickAt = 0;
// - the host being joined, its row as it was chosen (q-joining).
online_lobby::Row g_joiningRow;
// The empty list's A (q-empty: HOST PUBLIC): the entry is cancelled and the menus host a public lobby (TakeHostPublicRequest).
std::atomic<bool> g_hostPublicWanted{false};
std::atomic<bool> g_hostPublicFromQuick{false};  // that request came from Quick Join finding nobody (F1 "post")
// Why the last join failed, in the player's words (o-why; TakeJoinFailure, once).
std::mutex g_joinFailureMutex;
std::string g_joinFailure;
void SetJoinFailure(std::string why) {
    std::lock_guard lock(g_joinFailureMutex);
    g_joinFailure = std::move(why);
}
std::uint64_t g_shownInviteLobby = 0; // game menu thread only
// M10 local co-op (Plan::mode, costume2, skip_lobby; SetLobby).
std::atomic<int> g_mode{0};
std::atomic<int> g_costume2{-1};
std::atomic<bool> g_skipLobby{false};
std::atomic<bool> g_skipLobbyPending{false};
std::mutex g_lobbyMutex;
std::vector<std::pair<int, std::uint32_t>> g_lobby;
using SplitSetupFn = void(__fastcall*)(std::uintptr_t ctx, void*);
SplitSetupFn g_origSplitSetup = nullptr;
std::atomic<DWORD> g_toTitleAt{0};
constexpr DWORD kToTitleTimeoutMs = 180000;  // never left set into plain Mercenaries play
// A stopped trip's way back to ONLINE CO-OP: the lobby's error box to ONLINE CO-OP took under a second on 2026-12-21
// (14:10:14.6 to 14:10:15.4); a slow load (the Deck's SD card) is given a minute before the menus are left as RE5 has them.
constexpr DWORD kTripReturnMs = 60000;

std::uint32_t DecideMask() {
    const auto pad = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
    return pad ? ReadOr<std::uint32_t>(pad + re5::off::kPadDecideMask, 0) : 0;
}

void SetEntryPhase(OnlineEntryPhase phase) {
    const auto old = g_entryPhase.exchange(phase);
    if (old == phase) return;
    if (phase == OnlineEntryPhase::Idle || phase == OnlineEntryPhase::Failed || phase == OnlineEntryPhase::Returning ||
        old == OnlineEntryPhase::Idle) {
        g_rogueReady = false;  // each lobby chooses again
        g_lobbyPartner = -1;
        g_lobbyParty = entry::Party{};
        g_lobbyGroup = false;
        if (phase == OnlineEntryPhase::Connecting || phase == OnlineEntryPhase::Failed) {
            for (auto& pick : g_partyCostume) pick = -1;
            g_lobbySlot = -1;
        }
        g_lobbyPartnerCostume = -1;
        g_wornCostume = -1;
        g_ownSeatCostume = -1;
        g_partnerPickCostume = -1;
    }
    g_entryPhaseAt = GetTickCount();
    g_returnLobbyAt = 0;
    RM_LOGI("online entry: phase %d -> %d, role=%d", static_cast<int>(old), static_cast<int>(phase), g_entryRole.load());
}

void AdvanceEntry(OnlineEntryPhase phase) {
    auto current = g_entryPhase.load();
    if (current == phase || current == OnlineEntryPhase::Idle || current == OnlineEntryPhase::Failed ||
        current == OnlineEntryPhase::Returning) return;
    if (g_entryPhase.compare_exchange_strong(current, phase)) {
        g_entryPhaseAt = GetTickCount();
        RM_LOGI("online entry: phase %d -> %d, role=%d", static_cast<int>(current), static_cast<int>(phase), g_entryRole.load());
    }
}

// The game's own fade to black (what the character screen does after its
// decide), so the driven screens pass behind black.
void FadeToBlack(int frames) {
    if (!engine::Caps().fader) return;
    const auto fader = ReadOr<std::uintptr_t>(re5::addr::kFadeInstance, 0);
    const auto vtable = fader ? ReadOr<std::uintptr_t>(fader, 0) : 0;
    const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + re5::off::kFadeVtableOut, 0) : 0;
    if (!fn || fn < re5::kImageBase) return;
    reinterpret_cast<FadeFn>(fn)(fader, 1.0f, frames);
    RM_LOGI("autopilot: fade to black requested (%d frames)", frames);
}

std::uintptr_t GameWork() {
    return ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
}

// Title-flow script: the Iniciar/Solo screen. Answer "Iniciar, Solo" at once; after a run,
// answer "back" (the screen's cancel result): the script then requests the title scene and
// the game shows its Play menu again.
int __fastcall FlowStep20Detour(std::uintptr_t ctx, void*) {
    // The native parent returned to the mode menu without reaching the match.
    // Retain the failure in Rogue and let the user exit with its own Back.
    if (g_entryRole.load() >= 0 && g_devMercMode.load() < 0 && OnlineEntryStatus() != OnlineEntryPhase::Returning &&
        ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        FailOnlineEntry();
        const auto controller = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
        const auto back = controller ? ReadOr<std::uint32_t>(controller + re5::off::kPadCancelMask, 0) : 0;
        if ((g_origMenuInput(-1, -1) & (DecideMask() | back)) == 0) return 0;
        CancelOnlineEntry();
    }
    if (g_entryPhase.load() == OnlineEntryPhase::Returning &&
        ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        // Back from the Duo script returns here. Let its parent do the usual title cleanup.
        nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::OnlineCoop);
        return -1;
    }
    if (g_toTitle.load() && !g_armed.load() && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        g_toTitle = false;
        RM_LOGI("autopilot: flow Iniciar answered with back, to the title");
        return -1;
    }
    if (g_armed.load() && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        if (const auto gw = GameWork()) {
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercItem, 0);
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercMode, g_mode.load());
            SafeStore<std::uint8_t>(gw + re5::off::kGameWorkMercFlag, 0);
            RM_LOGI("autopilot: flow Iniciar/%s answered, screen skipped", g_mode.load() == 2 ? "Split screen" : "Solo");
            return 1;
        }
    }
    if (!g_armed.load() && g_devMercMode.load() >= 0 && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        if (const auto gw = GameWork()) {
            const int mode = g_devMercMode.exchange(-1);
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercItem, 0);
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercMode, mode);
            SafeStore<std::uint8_t>(gw + re5::off::kGameWorkMercFlag, 0);
            RM_LOGI("autopilot: accepted Mercenaries mode %d for %s", mode,
                    g_entryRole.load() >= 0 ? "Rogue online entry" : "the developer menu");
            return 1;
        }
    }
    return g_origFlowStep20(ctx);
}

// Title-flow script: stage (kind 0) and character (kind 1) screens. Write the
// choice and report "accepted" without creating the screen; the script then
// starts the match itself (its state 0x14).
int __fastcall FlowStepDetour(std::uintptr_t ctx, void*, int kind) {
    // After a run the script resumes at the stage screen; its "back" returns the script to the
    // Iniciar/Solo step, whose "back" (above) leads to the title.
    if (g_toTitle.load() && !g_armed.load() && kind == 0 && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        RM_LOGI("autopilot: flow stage screen answered with back");
        return -1;
    }
    // A run left by a quit is noticed once its match is gone, when the stage screen is up already
    // (the script waits on it, step state 1): the screen is told it was left with "back" (its
    // +0x3E, then done +0x3C), which the script's Step (0x00BF2CF0) reads as -1 and the same way
    // leads to the title (it stayed on the stage screen, 2026-11-07).
    if (g_toTitle.load() && !g_armed.load() && kind == 0 && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 0) == 1) {
        const auto screen = ReadOr<std::uintptr_t>(ctx + re5::off::kFlowScreen, 0);
        if (screen && ReadOr<std::uint8_t>(screen + re5::off::kScreenDone, 1) == 0 &&
            SafeStore<std::uint8_t>(screen + re5::off::kScreenBack, 1) && SafeStore<std::uint8_t>(screen + re5::off::kScreenDone, 1)) {
            RM_LOGI("autopilot: the stage screen was up; answered with back");
        }
    }
    if (g_armed.load() && (kind == 0 || kind == 1) && ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 1) == 0) {
        if (const auto gw = GameWork()) {
            if (kind == 0) {
                SafeStore<std::int32_t>(gw + re5::off::kGameWorkStage, g_stage.load());
                RM_LOGI("autopilot: flow stage %d written, stage screen skipped", g_stage.load());
                if (g_mode.load() == 2) {
                    // Split screen: no character screen; the lobby that follows shows these costumes.
                    SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter, g_costume.load());
                    if (g_costume2.load() >= 0) SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter + 4, g_costume2.load());
                    if (g_skipLobby.load()) {
                        std::lock_guard lock(g_lobbyMutex);
                        for (const auto& [off, value] : g_lobby) SafeStore<std::uint32_t>(gw + static_cast<std::size_t>(off), value);
                        g_skipLobbyPending = true;
                    }
                    RM_LOGI("autopilot: split screen, costumes %d and %d written; %s", g_costume.load(), g_costume2.load(),
                            g_skipLobby.load() ? "the lobby is skipped (its fields written back)" : "the lobby is the game's");
                    Disarm("split screen: stage and costumes written");
                }
            } else {
                SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter, g_costume.load());
                RM_LOGI("autopilot: flow costume slot %d written, character screen skipped", g_costume.load());
                Disarm("match requested by the flow script");
            }
            return 1;
        }
    }
    return g_origFlowStep(ctx, kind);
}

// The split-screen setup script. After a split-screen match the game comes back to its lobby (state
// 0xC) with both players still in, not to the stage screen (2026-11-17), so a later arena of a co-op
// run is answered there: the next stage, both costumes and the lobby's fields written, then the
// lobby skipped (before it is created: straight to the match start, 0x14) or accepted (it is up: its
// "done" with no back or cancel, which the script reads as +1 and then starts the match).
void __fastcall SplitSetupDetour(std::uintptr_t ctx, void* edx) {
    const auto state = ReadOr<std::uint8_t>(ctx + 0x24, 0);
    // A co-op run is over: its last match came back to the lobby too. "Back" there (its result -1)
    // returns the script to the Iniciar step, whose back (FlowStep20Detour) leads to the title.
    if (g_toTitle.load() && !g_armed.load() && state == 0x0C) {
        const auto step = ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 0);
        const auto screen = ReadOr<std::uintptr_t>(ctx + re5::off::kFlowScreen, 0);
        if (step == 0) {
            SafeStore<std::int32_t>(ctx + 0x28, -1);
            SafeStore<std::uint8_t>(ctx + re5::off::kFlowStepState, 2);
            RM_LOGI("autopilot: split screen lobby answered with back, to the title");
        } else if (step == 1 && screen && ReadOr<std::uint8_t>(screen + re5::off::kScreenDone, 1) == 0) {
            SafeStore<std::uint8_t>(screen + re5::off::kScreenBack, 1);
            SafeStore<std::uint8_t>(screen + re5::off::kScreenDone, 1);
            RM_LOGI("autopilot: split screen lobby was up; answered with back, to the title");
        }
    }
    const bool skip = g_skipLobbyPending.load() || (g_armed.load() && g_mode.load() == 2 && g_skipLobby.load());
    if (skip && state == 0x0C) {
        if (const auto gw = GameWork()) {
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkStage, g_stage.load());
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter, g_costume.load());
            if (g_costume2.load() >= 0) SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter + 4, g_costume2.load());
            {
                std::lock_guard lock(g_lobbyMutex);
                for (const auto& [off, value] : g_lobby) SafeStore<std::uint32_t>(gw + static_cast<std::size_t>(off), value);
            }
            const auto step = ReadOr<std::uint8_t>(ctx + re5::off::kFlowStepState, 0);
            const auto screen = ReadOr<std::uintptr_t>(ctx + re5::off::kFlowScreen, 0);
            if (step == 0) {
                SafeStore<std::uint8_t>(ctx + 0x24, 0x14);
                RM_LOGI("autopilot: split screen lobby skipped, stage %d (both players joined in the run's first match)", g_stage.load());
            } else if (step == 1 && screen) {
                SafeStore<std::uint8_t>(screen + re5::off::kScreenBack, 0);
                SafeStore<std::uint8_t>(screen + 0x3F, 0);  // cancel
                SafeStore<std::uint8_t>(screen + re5::off::kScreenDone, 1);
                RM_LOGI("autopilot: split screen lobby accepted, stage %d (both players joined in the run's first match)", g_stage.load());
            }
            g_skipLobbyPending = false;
            Disarm("split screen: the lobby answered");
        }
    }
    g_origSplitSetup(ctx, edx);
}

std::uint32_t __stdcall MenuInputDetour(int pad, int mode) {
    const std::uint32_t bits = g_origMenuInput(pad, mode);
    if (t_entryScreen) {
        const auto controller = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
        const auto back = controller ? ReadOr<std::uint32_t>(controller + re5::off::kPadCancelMask, 0) : 0;
        const auto confirm = DecideMask();
        auto phase = g_entryPhase.load();
        // The Rogue lobby reads the player's own presses (its Back goes back through its screens, its LEAVE leaves).
        const bool rogueLobby = t_entryScreen->screen == entry::Screen::Lobby && RogueLobbyActive();
        if (!rogueLobby && ((phase != OnlineEntryPhase::Starting && (bits & back)) ||
                            (phase == OnlineEntryPhase::Failed && (bits & confirm)))) {
            CancelOnlineEntry();
            phase = g_entryPhase.load();
        }
        if (phase == OnlineEntryPhase::WaitingForPartner && t_entryScreen->screen == entry::Screen::Lobby &&
            t_entryScreen->state == 3 && t_entryScreen->localSeat == 0 && t_entryScreen->role == 0 &&
            ((t_entryScreen->partnerState >= 0 && t_entryScreen->partnerState != 2) ||
             (LobbyCanInvite() && g_partyOverlayRequested.load()))) {
            // In the Rogue lobby a confirm press is its own row's; its INVITE row asks through RequestPartyOverlay.
            // Only a private (INVITE ONLY) lobby opens Steam's invite dialog by itself; a public or FRIENDS ONLY lobby
            // opens it on RB alone (the Online view, 2026-12-24: RB invites either way).
            if (const auto lobby = online_sessions::InviteLobbyId()) {
                const bool asked = g_partyOverlayRequested.exchange(false);
                const bool itself = online_sessions::RoguePrivateLobbyId() != 0 &&
                                    (lobby != g_shownInviteLobby || (!rogueLobby && (bits & confirm)));
                if (asked || itself) {
                    g_shownInviteLobby = lobby;
                    OpenSteamPartyOverlay(lobby);
                }
            }
        }
        if (g_onlineInvite.load() && t_entryScreen->screen == entry::Screen::SearchType &&
            t_entryScreen->state == 2 && phase == OnlineEntryPhase::Connecting) {
            using online_sessions::InviteStatus;
            const auto invite = online_sessions::PollInvite();
            if (invite == InviteStatus::Ready) return confirm; // continue to the native browser's join step
            if (invite == InviteStatus::Unavailable || invite == InviteStatus::Incompatible) FailOnlineEntry();
            // Better join: a kept invite's JOIN (the invite box, the RUN card, Steam's start) goes in as Steam's accept, and no
            // overlay opens for it.
            if (invite == InviteStatus::Waiting && online_sessions::InviteReplayQueued()) {
                g_partyOverlayRequested = false;
                if (!online_sessions::ReplayQueuedInvite()) FailOnlineEntry();
                return 0;
            }
            if (invite == InviteStatus::Waiting && (g_partyOverlayRequested.exchange(false) || (bits & confirm)))
                OpenSteamPartyOverlay(0);
            return 0;
        }
        const bool rogueLobbyUp = t_entryScreen->screen == entry::Screen::Lobby && RogueLobbyActive();
        const bool ready = !rogueLobbyUp || g_rogueReady.load();
        const bool partnerChecked = !rogueLobbyUp || !g_hostStartHeld.load();
        const auto press = entry::Input(*t_entryScreen, phase, ready, partnerChecked);
        return press == entry::Button::Confirm ? confirm : press == entry::Button::Back ? back : 0;
    }
    return (bits & ~t_blockBrowserButtons) | t_injectBits;
}

void Drive(std::uintptr_t self, MoveFn orig, int screen) {
    bool inject = false;
    if (g_enabled.load() && g_armed.load()) {
        const auto state = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
        switch (screen) {
            case 20:
                if (state == kStateInput) {
                    if (!g_faded.exchange(true)) FadeToBlack(4);
                    SafeStore<std::int32_t>(self + re5::off::kMenuCursor, kItemStart);
                    inject = true;
                } else if (state == kStateModeInput) {
                    SafeStore<std::int32_t>(self + re5::off::kMenuModeCursor, kModeSolo);
                    inject = true;
                }
                break;
            case 21:
                if (state == kStateInput) {
                    const DWORD now = GetTickCount();
                    if (g_screen.load() == 21 && now - g_injectSince.load() > kDenyMs) {
                        // Locked stage: remember it and try the next one; stage 0 is always available.
                        const int count = std::max(1, g_stageCount.load());
                        g_lockedStages |= 1u << (g_stage.load() & 31);
                        const int next = g_stageTries.fetch_add(1) + 1 >= count ? 0 : (g_stage.load() + 1) % count;
                        RM_LOGI("autopilot: stage %d is locked in the game, trying %d", g_stage.load(), next);
                        g_stage = next;
                        g_injectSince = now;
                    }
                    SafeStore<std::int32_t>(self + re5::off::kMenuCursor, g_stage.load());
                    inject = true;
                }
                break;
            case 22:
                if (state == kStateInput) {
                    const DWORD now = GetTickCount();
                    if (g_screen.load() == 22 && !g_costumeFallback.load() && now - g_injectSince.load() > kDenyMs) {
                        RM_LOGW("autopilot: costume slot %d is locked in the game, using slot 0", g_costume.load());
                        g_costumeFallback = true;
                        g_costume = 0;
                        g_injectSince = now;
                    }
                    SafeStore<std::int32_t>(self + re5::off::kMenuCharacterIndex, g_costume.load());
                    inject = true;
                } else if (state >= kStateLoading) {
                    Disarm("character chosen");
                }
                break;
            default: break;
        }
        if (inject && g_screen.exchange(screen) != screen) {
            g_injectSince = GetTickCount();
            RM_LOGI("autopilot: driving uIdStartUp%d (state %u)", screen, state);
        }
    }
    t_injectBits = inject ? DecideMask() : 0;
    orig(self);
    t_injectBits = 0;
}

// Mercenaries results screen (uIdMerceEd00) between the stages of one run: while the
// autopilot is armed the screen is accepted at once (a decide press is fed to its input
// query every frame) and kept behind the fader, so the game returns to its Mercenaries
// menu scene, where the title-flow script restarts the match on the armed stage. The same
// after a run's last match, on the way back to the title.
MoveFn g_origResultsMove = nullptr;
std::atomic<int> g_resultsState{-1};

bool SkipResults() { return g_enabled.load() && (g_armed.load() || g_toTitle.load()); }

void __fastcall ResultsMoveDetour(std::uintptr_t self, void*) {
    // Each showing of the screen has its own log lines (2026-12-21: the Deck's 40 for the whole game were used up by its fifth
    // travel, and on its sixth it stayed on this screen 95 s with nothing said, its host waiting in RE5's lobby): a showing
    // starts when the screen was not up for 3 s.
    static DWORD lastCall = 0, stateSince = 0, stuckToldAt = 0, armedToldAt = 0;
    static int screenLogs = 0, lastReturnState = -1;
    const DWORD tick = GetTickCount();
    if (tick - lastCall > 3000) {
        screenLogs = 0;
        lastReturnState = -1;
        stateSince = tick;
    }
    lastCall = tick;
    if (ReturningFromOnlineMatch() || OnlineRematchStage() >= 0) {
        // Let Duo exchange its native result and ready messages. Accept the
        // default replay choice only on the screen's input states.
        const auto state = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
        if (state != lastReturnState) {  // each of the results screen's steps on the way back (2026-11-29)
            if (screenLogs++ < 24) RM_LOGI("online return: results screen state %d -> %u", lastReturnState, static_cast<unsigned>(state));
            lastReturnState = state;
            stateSince = tick;
        } else if (state != 10 && tick - stateSince > 8000 && tick - stuckToldAt > 5000 && screenLogs++ < 24) {
            stuckToldAt = tick;
            const auto gw = GameWork();
            RM_LOGI("online return: results screen still at state %u after %.0f s (game work +0x18 = %d; returning %d, travel to %d)",
                    static_cast<unsigned>(state), (tick - stateSince) / 1000.0, gw ? ReadOr<std::int32_t>(gw + 0x18, -1) : -1,
                    ReturningFromOnlineMatch() ? 1 : 0, OnlineRematchStage());
        }
        const auto previous = t_injectBits;
        if (state == 0x1E || state == 10) {
            ReachedOnlineReturnMenu();
            t_injectBits |= DecideMask();
        }
        if (state == 10) {
            // Mercenaries' state 10 (0x00A1ED10, the Duo branch of 0x00A20890's case 10) leaves to 0x5A on the pad's
            // cancel mask (+0x5B8) or bit 8, never on decide: the decide alone kept both machines there until the arena's
            // 95 s ran out (2026-11-29; static, the results screen's own reading). Its 0x5A goes on to RE5's lobby while
            // game work +0x18 is not 3 or 5 (those leave the session).
            t_injectBits |= re5::off::kMenuInputCancelBit;
            static int lastLogged = -1;
            if (lastReturnState == 10 && lastLogged != static_cast<int>(GetTickCount() / 5000)) {
                lastLogged = static_cast<int>(GetTickCount() / 5000);
                const auto gw = GameWork();
                RM_LOGI("online return: results screen at 10, back pressed (game work +0x18 = %d)", gw ? ReadOr<std::int32_t>(gw + 0x18, -1) : -1);
            }
        }
        g_origResultsMove(self);
        t_injectBits = previous;
        return;
    }
    // A travel armed with the screen up but not on the way above: RE5's session reads otherwise than the travel's (0: not
    // readable), so nothing presses through the screen.
    if (g_rematchSession.load() && tick - armedToldAt > 5000 && screenLogs++ < 24) {
        armedToldAt = tick;
        RM_LOGW("online return: the results screen is up with a travel armed, but RE5's session reads %08X (the travel's %08X): "
                "its online presses are off (state %u)", static_cast<unsigned>(netprobe::LiveSessionHandle()),
                static_cast<unsigned>(g_rematchSession.load()), static_cast<unsigned>(ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0)));
    }
    std::uint32_t inject = 0;
    if (SkipResults()) {
        const auto state = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
        const bool optionsPhase = state == 10;
        const int last = g_resultsState.exchange(state);
        if (last != state) {
            if (last < 0) FadeToBlack(1);
            RM_LOGI("autopilot: results screen state %d -> %u%s", last, state, optionsPhase ? " (options)" : "");
        }
        // "Aceptar" reads the decide bits straight from the menu input query; the option
        // list that follows checks cancel before its fade gate, so cancel closes it even
        // behind the fader.
        if (state == 0x1E) inject = DecideMask();
        if (optionsPhase) inject = DecideMask() | re5::off::kMenuInputCancelBit;
    } else {
        g_resultsState = -1;
    }
    t_injectBits = inject;
    g_origResultsMove(self);
    t_injectBits = 0;
    if (SkipResults()) {
        // Once initialised (state 0 done), jump to the screen's own exit states (0x5A..0x5C:
        // flow request, wait, close) so the stats page and the record save never run.
        const auto after = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
        if (after >= 1 && after <= 0x1F) {
            SafeStore<std::uint8_t>(self + re5::off::kMenuState, re5::off::kResultsExitState);
            RM_LOGI("autopilot: results screen skipped (state %u -> 0x5A)", after);
        }
    }
}

// Mercenaries game-over screen (uIdGameover00): answer "No" after a run ends, or after a player
// falls while the next stage is queued. "Yes" would restart the stage as plain Mercenaries. Clearing
// the Mercenaries phase first makes the quit state skip its save screen; the title flow then either
// returns to the Play menu or starts the queued stage.
// The match's quit state, entered by the game over's "No" and by the pause menu's quit: its
// first step shows the save screen (and writes the game's save) while the Mercenaries phase is
// set. During a run's match the phase is cleared first, as the game over above does.
std::atomic<bool> g_runMatch{false};
MoveFn g_origQuitState = nullptr;
std::atomic<bool> g_quitHook{false};

void __fastcall QuitStateDetour(std::uintptr_t self, void*) {
    // Every quit's first step is logged: a run quit at 20:00:56 on 2026-11-04 wrote the save with no
    // line from here, so whether a pause menu quit comes this way is not known yet.
    if (ReadOr<std::uint8_t>(self + re5::off::kMatchQuitStep, 0xFF) == 0) {
        static std::uintptr_t logged = 0;
        static unsigned long long loggedAt = 0;
        const auto gw = GameWork();
        if (self != logged || GetTickCount64() - loggedAt > 2000) {
            logged = self;
            loggedAt = GetTickCount64();
            RM_LOGI("autopilot: the match's quit state begins (run match %d, to title %d, armed %d, mode %d, Mercenaries phase %d)",
                    g_runMatch.load() ? 1 : 0, g_toTitle.load() ? 1 : 0, g_armed.load() ? 1 : 0,
                    gw ? ReadOr<std::int32_t>(gw + 0x58, -1) : -1, gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkMercPhase, -1) : -1);
        }
    }
    if (g_enabled.load() && (g_runMatch.load() || g_toTitle.load() || g_armed.load()) &&
        ReadOr<std::uint8_t>(self + re5::off::kMatchQuitStep, 0xFF) == 0) {
        const auto gw = GameWork();
        const auto phase = gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkMercPhase, 0) : 0;
        if (phase != 0 && SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercPhase, 0)) {
            RM_LOGI("autopilot: a run's match quits; Mercenaries phase %d cleared (no save screen, no save)", phase);
        }
    }
    g_origQuitState(self);
}

// The game's save file write (re5::addr::kFnSaveFileWrite). While a run is on (and a little after
// its match), the write is finished the way one that went through is (the request's state 4) and
// the file is never opened: the game goes on as if it saved and savedata.bin stays as it was,
// whichever way the game came to save (a pause menu quit wrote it with no quit state on the way).
using SaveWriteFn = std::uint8_t(__fastcall*)(std::uintptr_t self, void*, std::uintptr_t request);
SaveWriteFn g_origSaveWrite = nullptr;
std::atomic<bool> g_saveGuard{false};

std::uint8_t __fastcall SaveWriteDetour(std::uintptr_t self, void* edx, std::uintptr_t request) {
    if (g_saveGuard.load() && request && ReadOr<std::uint8_t>(self + re5::off::kLoaderStep, 0xFF) == 0) {
        if (SafeStore<std::int32_t>(request + re5::off::kLoaderRequestState, re5::off::kLoaderRequestDone)) {
            RM_LOGW("save: the game's save write skipped (a run is on); savedata.bin stays as it was");
            return 1;
        }
    }
    return g_origSaveWrite(self, edx, request);
}

using GameoverDecideFn = void(__fastcall*)(std::uintptr_t self, void*);
MoveFn g_origGameoverMove = nullptr;
MoveFn g_origGameoverDraw = nullptr;
std::atomic<bool> g_gameoverHook{false};
std::atomic<bool> g_queuedCoopStage{false};

void __fastcall GameoverMoveDetour(std::uintptr_t self, void*) {
    const bool queuedStage = g_armed.load();
    const bool endingRun = g_toTitle.load() && !queuedStage;
    {
        // Each showing of the screen is said (a showing: the screen not up for 3 s before), with what the mod was doing: on an
        // online trip it is the wrong way (2026-12-25, Discord 1585811167731912746: with a player down it came up in place of
        // the results screen and RE5 left the Duo session).
        static DWORD lastCall = 0;
        static int showings = 0;
        const DWORD tick = GetTickCount();
        if (tick - lastCall > 3000 && showings++ < 12) {
            RM_LOGI("autopilot: the game over screen is up (state %u; queued stage %d, to title %d, online travel to %d, returning "
                    "from an online match %d)",
                    static_cast<unsigned>(ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0)), queuedStage ? 1 : 0,
                    g_toTitle.load() ? 1 : 0, OnlineRematchStage(), ReturningFromOnlineMatch() ? 1 : 0);
        }
        lastCall = tick;
    }
    if (g_enabled.load() && (queuedStage || endingRun) &&
        ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0) == re5::off::kGameoverInputState) {
        const auto gw = GameWork();
        const auto phase = gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkMercPhase, -1) : -1;
        if (gw) SafeStore<std::int32_t>(gw + re5::off::kGameWorkMercPhase, 0);
        SafeStore<std::int32_t>(self + re5::off::kGameoverCursor, 1);
        SafeStore<std::uint8_t>(self + re5::off::kGameoverDecided, 1);
        SafeStore<float>(self + re5::off::kGameoverDelay, ReadOr<float>(re5::addr::kGameoverDecideDelay, 30.0f));
        reinterpret_cast<GameoverDecideFn>(re5::addr::kFnGameoverDecide)(self, nullptr);
        SafeStore<std::uint8_t>(self + re5::off::kMenuState, re5::off::kGameoverDecidedState);
        RM_LOGI("autopilot: game over answered with no (Mercenaries phase %d cleared, %s)", phase,
                queuedStage ? "the queued stage continues" : "no save screen");
    }
    g_origGameoverMove(self);
}

void __fastcall GameoverDrawDetour(std::uintptr_t self, void*) {
    if (g_enabled.load() && g_armed.load() && g_mode.load() == 2 && g_queuedCoopStage.load()) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) RM_LOGI("autopilot: queued co-op stage hides the game-over overlay");
        return;
    }
    g_origGameoverDraw(self);
}

void __fastcall Move20Detour(std::uintptr_t self, void*) { Drive(self, g_origMove20, 20); }
void __fastcall Move22Detour(std::uintptr_t self, void*) { Drive(self, g_origMove22, 22); }

bool InManagedDuoSetup() {
    if (g_entryPhase.load() == OnlineEntryPhase::Idle) return false;
    const auto work = GameWork();
    return work && ReadOr<int>(work + re5::off::kGameWorkMercMode, -1) == 1;
}

void DriveEntry(std::uintptr_t self, MoveFn original, entry::Screen screen) {
    ReachedOnlineReturnMenu();
    if (g_rematchSession.load() && (OnlineRematchStage() < 0 ||
        (screen != entry::Screen::Lobby && screen != entry::Screen::Stage))) {
        FailOnlineEntry();
        original(self);
        return;
    }
    const int role = g_entryRole.load();
    entry::ScreenState current{
        screen, ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0xff),
        ReadOr<std::uint8_t>(self + re5::off::kMenuState + 1, 0xff), role,
        screen == entry::Screen::Lobby ? ReadOr<int>(self + 0x188, -1) : -1,
        screen == entry::Screen::Lobby ? ReadOr<int>(self + 0x670, -1) : -1};
    if (screen == entry::Screen::Lobby && role == 0 && LobbyGroup())
        current.partnerState = g_lobbyPartner.load();
    if (screen == entry::Screen::Lobby && g_entryPhase.load() == OnlineEntryPhase::Returning) {
        // The return's lobby: when it came, what it is, and who leaves first (the host; the guest waits for it).
        const DWORD now = GetTickCount();
        DWORD since = g_returnLobbyAt.load();
        if (!since) {
            g_returnLobbyAt = since = now;
            RM_LOGI("online return: RE5's lobby is up (state %d, seat %d, partner %d)%s", current.state, current.localSeat,
                    current.partnerState, !ReturningFromOnlineMatch() ? "" : role == 0 ? "; the host leaves it first" :
                    "; the guest waits for the host to leave (up to 12 s)");
        }
        current.afterMatch = ReturningFromOnlineMatch();
        current.lobbyWaitedMs = static_cast<int>(now - since);
    }
    g_waitingOnInvite = g_onlineInvite.load() && screen == entry::Screen::SearchType && current.state == 2;
    if (entry::ErrorPrompt(current)) {
        if (OnlineEntryRole() >= 0) {
            RM_LOGW("online entry: RE5 reported error on screen %d state=%d substate=%d", static_cast<int>(screen),
                    current.state, current.substate);
        }
        FailOnlineEntry();
    } else if (screen == entry::Screen::Stage) {
        AdvanceEntry(OnlineEntryPhase::ChoosingStage);
    } else if (screen == entry::Screen::Create || screen == entry::Screen::SearchType) {
        AdvanceEntry(OnlineEntryPhase::Connecting);
    } else if (screen == entry::Screen::Lobby) {
        if (current.state == 3 && !entry::MatchesRole(role, current.localSeat)) {
            FailOnlineEntry();
        } else if ((current.state >= 11 && current.state <= 14) ||
                   (current.state >= 0x50 && current.state <= 0x52)) {
            AdvanceEntry(OnlineEntryPhase::Starting);
        } else if (current.state <= 10 || current.state == 30 || current.state == 31) {
            AdvanceEntry(OnlineEntryPhase::WaitingForPartner);
        }
    }
    const auto phase = g_entryPhase.load();
    const int rematchStage = OnlineRematchStage();
    const int hostStage = rematchStage >= 0 ? rematchStage : g_onlineHostStage.load();
    // The row the stage screen commits: a Duo stage's own, a campaign area's carrier row (its setup loads the area, host.cpp).
    const int hostRow = online_maps::NativeRow(hostStage);
    constexpr std::uintptr_t stageMaskOffset = 0x194;
    std::uint32_t savedStageMask = 0;
    bool restoreStageMask = false;
    if (current.state == kStateInput && phase != OnlineEntryPhase::Returning && phase != OnlineEntryPhase::Failed) {
        if (screen == entry::Screen::Role) SafeStore<int>(self + re5::off::kMenuCursor, role + 2);
        if (screen == entry::Screen::SearchType) SafeStore<int>(self + re5::off::kMenuCursor, 0);
        if (screen == entry::Screen::Stage && role == 0) {
            // RE5 checks this screen-local mask before committing the cursor to
            // game work. A Rogue stage may be locked in the player's stock mode.
            if (!g_stageMaskVerified || !online_maps::Supported(hostStage) || hostRow < 0 || hostRow > 7 ||
                !SafeRead(self + stageMaskOffset, savedStageMask) ||
                !SafeStore<int>(self + re5::off::kMenuCursor, hostRow)) {
                FailOnlineEntry();
            } else {
                const auto enabled = savedStageMask | (1u << hostRow);
                if (savedStageMask != enabled) {
                    restoreStageMask = SafeStore(self + stageMaskOffset, enabled);
                    if (!restoreStageMask) FailOnlineEntry();
                }
            }
        }
    }
    const auto* previous = t_entryScreen;
    t_entryScreen = &current;
    original(self);
    t_entryScreen = previous;
    if (restoreStageMask && !SafeStore(self + stageMaskOffset, savedStageMask)) FailOnlineEntry();
    const int after = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0xff);
    if (screen == entry::Screen::Stage && role == 0 && current.state == kStateInput && after == 3 &&
        ReadOr<int>(GameWork() + re5::off::kGameWorkStage, -1) != hostRow) FailOnlineEntry();
    if (current.state != after) {
        RM_LOGI("online entry: screen=%d state=%d->%d seat=%d partner=%d", static_cast<int>(screen),
                current.state, after, current.localSeat, current.partnerState);
        if (screen == entry::Screen::Lobby && role == 0 && current.state == 10 && after == 11) {
            // A host may wait for friends longer than the original early spawn gate lifetime.
            // Refresh at genuine native start confirmation, before the match loader sees the arena.
            host::ArmEarlyOnlineGate(hostStage);
            AdvanceEntry(OnlineEntryPhase::Starting);
        }
    }
}

void __fastcall Move21Detour(std::uintptr_t self, void*) {
    if (InManagedDuoSetup()) DriveEntry(self, g_origMove21, entry::Screen::Stage);
    else Drive(self, g_origMove21, 21);
}

void __fastcall MoveHostSlotsDetour(std::uintptr_t self, void*) {
    if (InManagedDuoSetup()) DriveEntry(self, g_origHostSlots, entry::Screen::Create);
    else g_origHostSlots(self);
}

void __fastcall MoveSearchTypeDetour(std::uintptr_t self, void*) {
    if (InManagedDuoSetup()) DriveEntry(self, g_origSearchType, entry::Screen::SearchType);
    else g_origSearchType(self);
}

void __fastcall MoveReadyLobbyDetour(std::uintptr_t self, void*) {
    if (!InManagedDuoSetup() && g_entryPhase.load() == OnlineEntryPhase::Returning) {
        static DWORD logged = 0;
        if (GetTickCount() - logged > 5000) {
            logged = GetTickCount();
            const auto work = GameWork();
            RM_LOGW("online return: RE5's lobby runs outside the managed Duo setup (Mercenaries mode %d); not driven",
                    work ? ReadOr<int>(work + re5::off::kGameWorkMercMode, -1) : -1);
        }
    }
    if (InManagedDuoSetup()) {
        // The native prompt checks P2 only. Hold both its input and the visible countdown
        // until every present guest has sent READY, including a late join during STARTING IN.
        const auto work = GameWork();
        std::array<int, 4> states{};
        for (int i = 0; i < 4; ++i)
            states[i] = ReadOr<int>(work + re5::off::kGameWorkSeatState + i * 4, -1);
        const auto party = entry::PartyOf(states);
        const bool group = party.Group();
        if (group && !engine::PartyMode(true)) {
            RM_LOGW("online trial: four-seat rules unavailable, leaving lobby");
            FailOnlineEntry();
            g_origReadyLobby(self);
            return;
        }
        if (!group && g_lobbyGroup.load()) engine::EndPartyMode();
        if (party.Players() != g_lobbyParty.exchange(party).Players() && OnlineEntryIsHost() && OnlineRematchStage() < 0)
            g_hostStartHeld = true;
        g_lobbyGroup = group;
        const int mirror = online_costume::PartnerState(ReadOr<int>(self + 0x670, -1));
        g_lobbyPartner = OnlineEntryIsHost() ? party.Partner(mirror) : mirror;
        if (group) {
            for (int i = 0; i < 4; ++i) {
                const auto slot = static_cast<std::size_t>(i) * 4;
                if (i >= 2 && (party.present & (1u << i))) {
                    const auto kind = ReadOr<int>(work + re5::off::kGameWorkSeatKind + slot, 0);
                    const auto at = self + re5::off::kLobbySeatKind + slot;
                    if (!ReadOr<int>(at, 0)) SafeStore<int>(at, kind >= 1 && kind <= 3 ? kind : 1);
                }
                const int costume = ReadOr<int>(work + re5::off::kGameWorkCharacter + slot, -1);
                if (!(party.present & (1u << i))) g_partyCostume[i] = -1;
                else if (costume >= 0 && costume <= 31) g_partyCostume[i] = costume;
            }
        }
        {
            // The partner's seat is the other of the two; its costume is what the lobby's receiver last wrote for it.
            const int seat = ReadOr<std::int32_t>(self + re5::off::kLobbySeat, -1);
            g_lobbySlot = seat;
            const auto gw = seat >= 0 && seat < 4 ? work : 0;
            const auto costumeOf = [&](int of) {
                const int costume = gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkCharacter + static_cast<std::size_t>(of) * 4, -1) : -1;
                return costume >= 0 && costume <= 31 ? costume : -1;
            };
            g_lobbyPartnerCostume = costumeOf(seat == 0 ? 1 : 0);
            g_ownSeatCostume = costumeOf(seat);
        }
        DriveEntry(self, g_origReadyLobby, entry::Screen::Lobby);
        g_lobbyRanState = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0xff);
        g_lobbyRanSubstate = ReadOr<std::uint8_t>(self + re5::off::kMenuState + 1, 0xff);
        g_lobbyRanAt = std::max<DWORD>(GetTickCount(), 1);
        if (const auto driver = g_lobbyDriver.load(); driver && RogueLobbyActive()) {
            t_lobbyMenu = self;
            driver(self);
            t_lobbyMenu = 0;
        }
        // A pick worn before the partner came went to nobody (2026-11-29, the user: "when I press ready before the other player
        // joins he doesn't see my character": each machine sends only its own seat, and a joining seat starts at its
        // default), and RE5 puts a seat back to a costume of its own as the partner comes (2026-12-20, the daily loaded as
        // Chris): online_costume_watch.h says when this seat's costume goes out again or back on.
        const int worn = g_wornCostume.load();
        const int held = g_ownSeatCostume.load();
        if (RogueLobbyActive()) {
            online_costume::Send send;
            int sends, putBacks;
            {
                std::lock_guard lock(g_costumeWatchMutex);
                send = g_costumeWatch.Step(GetTickCount(), g_lobbyPartner.load() > 0, g_rogueReady.load(), worn, held);
                sends = g_costumeWatch.sends();
                putBacks = g_costumeWatch.putBacks();
            }
            if (send != online_costume::Send::No) {
                t_lobbyMenu = self;
                const int seat = WearLobbyCostume(worn, send == online_costume::Send::Repeat);
                t_lobbyMenu = 0;
                if (seat >= 0) g_ownSeatCostume = worn;
                const char* failed = seat >= 0 ? "" : ", NOT sent";
                if (send == online_costume::Send::Again)
                    RM_LOGI("online lobby: costume slot %d sent again to the partner (%d of %d%s)", worn, sends, online_costume::Watch::kSends, failed);
                else if (send == online_costume::Send::PutBack && putBacks <= 12)
                    RM_LOGW("online lobby: RE5 gave this seat costume slot %d; slot %d put back on it and sent (%d%s)", held, worn, putBacks, failed);
            }
        }
    } else {
        g_origReadyLobby(self);
    }
}

// Native role selection writes the local Host or Join route and sets up each seat's defaults.
void __fastcall Move25Detour(std::uintptr_t self, void*) {
    if (InManagedDuoSetup()) DriveEntry(self, g_origMove25, entry::Screen::Role);
    else g_origMove25(self);
}

void __fastcall RequestJoinDetour(std::uintptr_t manager, void*, int index) {
    if (!t_queueInviteJoin) {
        g_origRequestJoin(manager, index);
        return;
    }
    if (!online_sessions::QueueInviteJoin(manager)) {
        RM_LOGW("online invite: the native manager declined the invitation join");
        FailOnlineEntry();
    }
}

// uIdStartUp28 is the public list. The original signature key calls it 26.
// A38620 materializes the sorted native rows at +1A0 with a 0x30 stride.
// The UI reads the host name from the first 32 bytes, capacity at +23 and members at +24.
void __fastcall Move26Detour(std::uintptr_t self, void*) {
    if (!g_onlineBrowserWanted.load()) {
        g_origMove26(self);
        return;
    }
    ReachedOnlineReturnMenu();
    auto before = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
    const auto substate = ReadOr<std::uint8_t>(self + re5::off::kMenuState + 1, 0);
    const auto nativeCount = ReadOr<int>(self + 0x190, -1);
    const auto pad = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
    const auto cancel = pad ? ReadOr<unsigned>(pad + re5::off::kPadCancelMask, 0) : 0;
    const bool filtered = online_sessions::RogueSearchFiltered();
    const bool invited = g_onlineInvite.load();
    // Enter the browser's join coroutine with the verified Steam invite
    // record. Keep its normal Mercenaries seat request after Steam admits us.
    // The title invite's argument 1 checks the guest's other mode capabilities
    // on the host (0x0078F581), which can reject a valid Mercenaries guest.
    if (invited && before == 2 && substate == 0 && OnlineEntryStatus() == OnlineEntryPhase::Connecting) {
        if (online_sessions::PollInvite() == online_sessions::InviteStatus::Ready &&
            SafeStore<std::uint8_t>(self + re5::off::kMenuState, 10)) {
            before = 10;
        } else FailOnlineEntry();
    }
    const bool invalidResults = !invited && before == 3 && (!filtered || nativeCount < 0 || nativeCount > online_lobby::kMaxRows);
    if (online_lobby::ErrorDialog(before, substate) || invalidResults) FailOnlineEntry();
    const auto phase = OnlineEntryStatus();
    const auto buttons = g_origMenuInput(-1, -1);
    const auto confirm = DecideMask();
    constexpr unsigned refreshButton = 0x8000;
    const bool emptyList = !invited && filtered && before == 3 && nativeCount == 0;
    online_lobby::PointerRequest pointer;
    bool retrySearch;
    online_lobby::Browser shown;  // the list as the last frame read it (its rows' facts)
    {
        std::lock_guard lock(g_browserMutex);
        shown = g_browser;
        if (g_browserPointer.Matches(g_browser) && before == 3 && nativeCount == g_browser.count) {
            pointer = g_browserPointer;
            if (pointer.row >= 0 && pointer.row < nativeCount) {
                std::array<char, 32> name{};
                if (!SafeCopy(name.data(), self + 0x1A0 + 0x30 * pointer.row, name.size()) ||
                    name != g_browser.rows[pointer.row].name) pointer = {};
            }
        }
        g_browserPointer = {};
    }
    // Browse Hosts as the workshop drew it: the rows this machine can join (B5: another version's are greyed), the order shown.
    const bool quick = g_onlineQuick.load();
    const bool listKnown = !invited && filtered && before == 3 && shown.state == online_lobby::State::Browsing && shown.count == nativeCount;
    int joinable = 0;
    for (int i = 0; listKnown && i < nativeCount; ++i) {
        const auto& row = shown.rows[static_cast<std::size_t>(i)];
        joinable += row.Available() && !(quick && online_lobby::AboveLevel(row, g_quickHighest.load())) ? 1 : 0;
    }
    const auto rowJoinable = [&](int row) {
        return !listKnown || row < 0 || row >= nativeCount || shown.rows[static_cast<std::size_t>(row)].Available();
    };
    const auto order = listKnown ? online_lobby::DisplayOrder(shown.rows, nativeCount) : std::vector<int>{};
    // Nobody to join (q-empty): the empty list, or Quick Join's list of other versions only. Its A hosts a public lobby, Y (or
    // SEARCH NOW) searches again, and the search goes again by itself every 5 s.
    const bool fourth = quick && g_fourthSeat.load();
    if (fourth && listKnown && shown.offerWider && (buttons & confirm) && !(buttons & cancel)) {
        g_fourthSeat = false;
        RM_LOGI("online lobby: fourth-seat search widened by player");
    }
    const bool noneToJoin = !fourth && (emptyList || (quick && listKnown && joinable == 0));
    if (phase == OnlineEntryPhase::Connecting && noneToJoin && quick && !(buttons & cancel)) {
        // F1 "post" (the Online: The Next Things workshop, 2026-12-19: "Quick Join with nobody hosting opens your own public
        // lobby and waits, so the next player to press it finds you"): its first settled search with nobody to join hosts.
        onlinetry::Note("Quick Join found nobody to join: hosting");
        RequestHostPublic(true);
    } else if (phase == OnlineEntryPhase::Connecting && noneToJoin && (buttons & confirm) && !(buttons & cancel)) {
        nativemenu::Sound(nativemenu::SoundKind::Decide, self);
        RequestHostPublic();
    }
    {
        std::lock_guard lock(g_browserMutex);
        retrySearch = g_searchRetry.Due(phase == OnlineEntryPhase::Connecting && noneToJoin && !(buttons & cancel), true,
            (buttons & refreshButton) != 0,
            pointer.revision && pointer.action == online_lobby::PointerAction::Refresh, GetTickCount64());
    }
    if (pointer.revision && pointer.action == online_lobby::PointerAction::Back) CancelOnlineEntry();
    if (phase == OnlineEntryPhase::Connecting && (before == 2 || before == 3) && (buttons & cancel))
        CancelOnlineEntry();
    if (phase == OnlineEntryPhase::Failed && (buttons & (DecideMask() | cancel))) CancelOnlineEntry();
    if (invited && before == 2 && substate == 0 && OnlineEntryStatus() == OnlineEntryPhase::Failed) return;
    if (OnlineEntryStatus() == OnlineEntryPhase::Returning) {
        // The list's Back cleans up the native session. Error dialogs must
        // receive their own OK before this is possible.
        if (online_lobby::ErrorDialog(before, substate)) t_injectBits = DecideMask();
        else if (before == 3) t_injectBits = cancel;
        else if (before == 2) {
            // State 90 cancels the native request and releases its session
            // before returning from this screen, even with search in flight.
            SafeStore<std::uint8_t>(self + re5::off::kScreenBack, 1);
            SafeStore<std::uint8_t>(self + re5::off::kMenuState, 90);
        }
    } else if (invited && before == 3 && phase != OnlineEntryPhase::Failed) {
        if (g_partyOverlayRequested.exchange(false) || (buttons & DecideMask())) OpenSteamPartyOverlay(0);
    } else if (phase != OnlineEntryPhase::Failed && before == 3 && filtered) {
        const bool pointed = pointer.revision && online_lobby::CanSelect(before, filtered, nativeCount, pointer.row);
        if (pointed) {
            g_browseMoved = true;
            if (SafeStore<int>(self + re5::off::kMenuCursor, pointer.row) && pointer.action == online_lobby::PointerAction::Choose) {
                if (rowJoinable(pointer.row)) t_injectBits = DecideMask();
                else nativemenu::Sound(nativemenu::SoundKind::Deny, self);  // B5: another version's host
            }
        } else if (!quick && listKnown && !order.empty() && !g_browseMoved) {
            // B4: the cursor starts on the best connection, and stays there while the pings come in until the player moves it.
            SafeStore<int>(self + re5::off::kMenuCursor, order.front());
        }
        // A pressed on a greyed row: RE5's own decide is held back below; the menus' deny says why not.
        if (!quick && listKnown && (buttons & confirm) && !rowJoinable(ReadOr<int>(self + re5::off::kMenuCursor, -1)))
            nativemenu::Sound(nativemenu::SoundKind::Deny, self);
        if (pointed) {
            // the pointer's row, above
        } else if (quick && online_lobby::CanSelect(before, filtered, nativeCount, 0) && !(buttons & cancel)) {
            // M11b C3: the host with the lowest ping (Steam's estimate), waiting a few seconds while it is still measured.
            online_lobby::Browser rows;
            {
                std::lock_guard lock(g_browserMutex);
                rows = g_browser;
            }
            const bool measuring = online_sessions::PingStillMeasuring() && GetTickCount64() - g_listSettledAt < 6000;
            // (The list as the last frame read it: the frame after the search settles has it.)
            const int pick = rows.count == nativeCount ? online_lobby::QuickJoinRow(rows.rows, rows.count, measuring, g_quickHighest.load(), fourth) : -1;
            // q-quick: the pick shows kQuickShowMs (its card), then joins; another pick (the list changed) starts again.
            const auto nowMs = GetTickCount64();
            if (pick < 0) g_quickRow = -1;
            else if (pick != g_quickRow || rows.rows[static_cast<std::size_t>(pick)].name != g_quickName) {
                g_quickRow = pick;
                g_quickName = rows.rows[static_cast<std::size_t>(pick)].name;
                g_quickAt = nowMs;
            }
            if (pick >= 0 && SafeStore<int>(self + re5::off::kMenuCursor, pick) && nowMs - g_quickAt >= online_lobby::kQuickShowMs) {
                static std::uint64_t loggedAt = 0;
                if (GetTickCount64() - loggedAt > 3000) {
                    loggedAt = GetTickCount64();
                    const auto& row = rows.rows[static_cast<std::size_t>(pick)];
                    RM_LOGI("online lobby: Quick Join picks row %d \"%s\" of %d (%s)", pick + 1, row.Text().c_str(), nativeCount,
                            row.ping >= 0 ? (std::to_string(row.ping) + " ms, the lowest known").c_str() : "no ping known");
                }
                t_injectBits = DecideMask();
            }
        } else if (retrySearch) t_injectBits = refreshButton;
    }
    // Also block native mouse selection when compatible filtering failed.
    if ((invalidResults || (invited && before == 3)) && nativeCount != 0) SafeStore<int>(self + 0x190, 0);
    const bool previousInviteJoin = std::exchange(t_queueInviteJoin, invited && before == 10 && substate == 0);
    // RE5's own decide: never on an empty list, a greyed row (B5) or Quick Join's list (its pick joins after its card).
    const bool holdDecide = emptyList || invited || !filtered || phase != OnlineEntryPhase::Connecting || quick ||
                            !rowJoinable(ReadOr<int>(self + re5::off::kMenuCursor, -1));
    const auto previousBlocked = std::exchange(t_blockBrowserButtons, before == 3 ? refreshButton | (holdDecide ? confirm : 0u) : 0u);
    const int cursorBefore = ReadOr<int>(self + re5::off::kMenuCursor, -1);
    g_origMove26(self);
    t_blockBrowserButtons = previousBlocked;
    t_queueInviteJoin = previousInviteJoin;
    t_injectBits = 0;
    const auto state = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
    const auto nextSubstate = ReadOr<std::uint8_t>(self + re5::off::kMenuState + 1, 0);
    if (before == 10 && !online_lobby::ErrorDialog(before, substate) &&
        online_lobby::ErrorDialog(state, nextSubstate)) {
        RM_LOGW("online lobby: native %s join failed (dialog=%d, code=%08X, step=%u)",
                invited ? "invite" : "public", ReadOr<int>(self + 0x16C, -1),
                ReadOr<unsigned>(self + 0x180, 0), static_cast<unsigned>(substate));
        char code[16];
        std::snprintf(code, sizeof(code), "%08X", ReadOr<unsigned>(self + 0x180, 0));
        onlinetry::Note(std::string(invited ? "the invite's join failed (code " : "the join failed (code ") + code + ")");
        // o-why: RE5's own dialog says nothing of why; Steam's answer to the entry does when one came.
        const int response = online_sessions::LastEnterResponse();
        RM_LOGI("online lobby: Steam's answer to the lobby entry: %d", response);
        SetJoinFailure(joinreason::JoinFailed(response));
    }
    if (invited && before == 10 && state == 80)
        RM_LOGI("online invite: RE5 accepted the guest into the Mercenaries ready lobby");
    if (before == 2 && state == 3 && !invited) {
        RM_LOGI("online lobby: public search settled with %d selectable rows", ReadOr<int>(self + 0x190, -1));
        // M11b C3: RE5's rows hold no connection value for a Rogue search (the Deck's browse of 2026-12-06: "level 0 value
        // 0.000", 0 session records), so each row is matched to its Steam lobby by RE5's own "Name" there and shows what that
        // lobby's host published: its arena, its pick and Steam's ping estimate. Once a settled search, each lobby found.
        g_listSettledAt = GetTickCount64();
        g_listings = online_sessions::ListedHosts();
        g_listingsAt = g_listSettledAt;
        LogHostsListed(g_listings);  // each settled search says its count
        for (const auto& l : g_listings) {
            // A greyed host says why: its version, or its gameplay files' hash beside this machine's (two testers' 0.3.9j
            // installs saw each other greyed on 2026-12-20 and the log said neither).
            std::string why;
            if (l.fit == online_lobby::Fit::OtherVersion)
                why = ", CAN'T JOIN: version " + (l.version.empty() ? std::string("?") : l.version);
            else if (l.fit == online_lobby::Fit::OtherFiles)
                why = ", CAN'T JOIN: other files (theirs " + (l.files.empty() ? std::string("?") : l.files) + ", this PC's " +
                      online_lobby::TagFiles(online_sessions::DiscoveryBuild()) + ")";
            RM_LOGI("online lobby: listed \"%s\": arena %d, pick %s, ping %s%s", l.name.c_str(), l.stage, l.wear.empty() ? "-" : l.wear.c_str(),
                    l.ping >= 0 ? (std::to_string(l.ping) + " ms").c_str() : online_sessions::PingStillMeasuring() ? "still measured" : "unknown",
                    why.c_str());
        }
    }
    // B4: RE5's list steps through its own order; the cursor goes the same way through the order shown (best ping first).
    if (before == 3 && state == 3 && !quick && listKnown && !pointer.revision) {
        const int cursorAfter = ReadOr<int>(self + re5::off::kMenuCursor, -1);
        if (cursorAfter != cursorBefore && cursorBefore >= 0) {
            g_browseMoved = true;
            const int want = online_lobby::StepInOrder(order, cursorBefore, cursorAfter);
            if (want != cursorAfter) SafeStore<int>(self + re5::off::kMenuCursor, want);
        }
    }
    if (before == 3 && state == 4) {
        const int chosen = ReadOr<int>(self + re5::off::kMenuCursor, 0);
        if (chosen >= 0 && chosen < online_lobby::kMaxRows && listKnown) g_joiningRow = shown.rows[static_cast<std::size_t>(chosen)];
        RM_LOGI("online lobby: %s selected filtered row %d", g_onlineQuick.exchange(false) ? "Quick Join" : "Browse", chosen + 1);
        // Discord "Froze after rejoining in co-op" (2026-12-25): both joins that froze were to a host whose name is not plain
        // ASCII, the only such joins in every log. The row's name as RE5 holds it, by its shape (online_lobby::ShapeOf).
        if (chosen >= 0 && chosen < online_lobby::kMaxRows) {
            std::array<char, 32> raw{};
            const auto row = self + 0x1A0 + 0x30 * static_cast<std::uintptr_t>(chosen);
            if (SafeCopy(raw.data(), row, raw.size())) {
                const auto shape = online_lobby::ShapeOf(std::string(raw.begin(), std::find(raw.begin(), raw.end(), '\0')));
                RM_LOGI("online lobby: the chosen host's name in RE5's row: %d bytes, %d of them outside printable ASCII%s", shape.bytes,
                        shape.outside, shape.outside == 0 ? "" : shape.utf8 ? " (whole UTF-8 characters)" : " (not whole UTF-8: cut or another code)");
            }
        }
    }
    if (state <= 3 && before <= 3 && state != 3) {
        // A new search: the cursor goes to the best connection again, Quick Join picks again.
        g_browseMoved = false;
        g_quickRow = -1;
    }
    if (state >= 90 && ReadOr<unsigned char>(self + re5::off::kScreenBack, 0)) CancelOnlineEntry();
    if (state >= 90 && ReadOr<unsigned char>(self + 0x3F, 0)) FailOnlineEntry();
    online_lobby::Browser view;
    if (state <= 2) view.state = online_lobby::State::Searching;
    else if (state == 3 && (filtered || invited)) {
        view.state = online_lobby::State::Browsing;
        view.count = std::clamp(ReadOr<int>(self + 0x190, 0), 0, online_lobby::kMaxRows);
        view.cursor = std::clamp(ReadOr<int>(self + re5::off::kMenuCursor, 0), 0, std::max(0, view.count - 1));
        // The listings again each second while the list shows (a ping estimate can come once this machine is measured).
        if (!invited && GetTickCount64() - g_listingsAt >= 1000) {
            g_listings = online_sessions::ListedHosts();
            g_listingsAt = GetTickCount64();
            const auto greyed = std::count_if(g_listings.begin(), g_listings.end(),
                                              [](const online_lobby::Listing& x) { return x.fit != online_lobby::Fit::Joinable; });
            if (g_listings.size() != g_loggedHosts || greyed != g_loggedGreyed) LogHostsListed(g_listings);
        }
        for (int i = 0; i < view.count; ++i) {
            const auto address = self + 0x1A0 + 0x30 * i;
            auto& row = view.rows[i];
            SafeCopy(row.name.data(), address, row.name.size());
            row.capacity = ReadOr<std::uint8_t>(address + 0x23, 0);
            row.members = ReadOr<std::uint8_t>(address + 0x24, 0);
            if (const int l = invited ? -1 : online_lobby::ListingForRow(row.Text(), view.count, g_listings); l >= 0) {
                row.Take(g_listings[static_cast<std::size_t>(l)]);
            } else if (!invited && std::any_of(g_listings.begin(), g_listings.end(),
                                               [](const online_lobby::Listing& x) { return x.fit != online_lobby::Fit::Joinable; })) {
                // No listing answers for this row (two hosts of one name) while some host is of another version: not joined.
                row.fit = online_lobby::Fit::OtherFiles;
            }
        }
        view.fourthSeat = g_onlineQuick.load() && g_fourthSeat.load();
        view.offerWider = view.fourthSeat && GetTickCount64() - g_listSettledAt >= 5000 &&
                          online_lobby::QuickJoinRow(view.rows, view.count, false, g_quickHighest.load(), true) < 0;
        if (g_onlineQuick.load() && g_quickRow >= 0 && g_quickRow < view.count && view.rows[static_cast<std::size_t>(g_quickRow)].name == g_quickName) {
            view.quickRow = g_quickRow;
            const auto since = GetTickCount64() - g_quickAt;
            view.quickLeftMs = static_cast<int>(since >= online_lobby::kQuickShowMs ? 0 : online_lobby::kQuickShowMs - since);
        }
    } else if (state == 4 || state == 10 || (state >= 80 && state <= 82)) {
        view.state = online_lobby::State::Joining;
        if (!invited) view.joining = g_joiningRow;
    }
    view.nativeState = state;
    std::lock_guard lock(g_browserMutex);
    if (view.state == online_lobby::State::Browsing && g_searchRetry.automaticAt) {
        const auto nowMs = GetTickCount64();
        view.searchInMs = g_searchRetry.automaticAt > nowMs ? static_cast<int>(g_searchRetry.automaticAt - nowMs) : 0;
    }
    if (!g_browserRevision || view.state != g_browser.state || view.count != g_browser.count || view.rows != g_browser.rows)
        ++g_browserRevision;
    view.revision = g_browserRevision;
    view.timedOut = g_browser.timedOut;
    const DWORD now = GetTickCount();
    if (!g_browserProgressAt || view.state != g_browser.state) g_browserProgressAt = now;
    if (online_lobby::BrowserGivesUp(view.state, now - g_browserProgressAt)) {
        if (OnlineEntryStatus() == OnlineEntryPhase::Connecting)
            RM_LOGW("online lobby: native %s timed out, Back can cancel it",
                    view.state == online_lobby::State::Searching ? "search" : "join");
        if (OnlineEntryStatus() == OnlineEntryPhase::Connecting) {
            onlinetry::Note(view.state == online_lobby::State::Searching ? "the search timed out" : "the join timed out");
            SetJoinFailure(view.state == online_lobby::State::Searching ? joinreason::kSearchNoAnswer : joinreason::kNoAnswer);
        }
        if (view.state == online_lobby::State::Searching) view.timedOut = true;
        FailOnlineEntry();
    }
    g_browser = view;
}

// The ready lobby's seat rank (re5_layout.h kFnLobbySeatCostume): RE5's record lookup knows the Mercenaries characters
// only and the rank reads its answer unchecked, so a Reunion character's slot (10..17: Rebecca 17) crashed the lobby
// (re5dx9.exe+0x643403: the host on READY, three times, 2026-11-29), on either machine, whichever ranked that seat. Such a
// slot takes an empty record's rank, 6, and the record is not read; any other is the game's own.
using LobbySeatRankFn = int(__fastcall*)(std::uintptr_t lobby, void* edx, int seat);  // thiscall, ret 4
LobbySeatRankFn g_origLobbySeatRank = nullptr;
int __fastcall LobbySeatRankDetour(std::uintptr_t lobby, void* edx, int seat) {
    const auto gw = GameWork();
    if (lobby && gw && seat >= 0 && seat < 4) {
        const auto slot = static_cast<std::size_t>(seat) * 4;
        const auto costume = ReadOr<std::uint32_t>(gw + re5::off::kGameWorkCharacter + slot, 0);
        const auto row = ReadOr<std::uint32_t>(lobby + re5::off::kLobbyRecordRow, 0);
        const auto stage = ReadOr<std::uint32_t>(lobby + re5::off::kLobbyRecordStage, 0);
        const bool wide = ReadOr<std::int32_t>(gw + re5::off::kGameWorkRecordMode, 0) == 2;
        if (!online_lobby::SeatHasRecord(wide, row, stage, costume)) {
            SafeStore<std::int32_t>(gw + re5::off::kGameWorkSeatRank + slot, online_lobby::kNoRecordRank);
            static std::atomic<std::uint32_t> told{0};
            const std::uint32_t bit = 1u << (costume & 31);
            if (!(told.fetch_or(bit) & bit)) {
                RM_LOGI("online lobby: seat %d's costume slot %u has no Mercenaries record (row %u, stage %u%s): its rank %d, the record "
                        "not read", seat, costume, row, stage, wide ? ", mode 2" : "", online_lobby::kNoRecordRank);
            }
            return online_lobby::kNoRecordRank;
        }
    }
    return g_origLobbySeatRank(lobby, edx, seat);
}

bool QueueHook(std::uintptr_t address, void* detour, void** original) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("autopilot: hook at 0x%08X failed: %s", static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    return true;
}

}  // namespace

bool Install() {
    g_stageMaskVerified = BytesMatch(0x00A49EB2, "8B 4E 48 8B D3 D3 E2 85 96 94 01 00 00 75 19") &&
                         BytesMatch(0x00A49F01, "8B 56 48 89 91 D4 05 00 00");
    if (!engine::Caps().setupScreens) {
        RM_LOGW("autopilot: setup screen signatures missing; START RUN keeps the game's screens");
        return false;
    }
    if (!QueueHook(re5::addr::kFnMenuInput, reinterpret_cast<void*>(&MenuInputDetour),
                   reinterpret_cast<void**>(&g_origMenuInput)) ||
        !QueueHook(re5::addr::kFnStartUp20Move, reinterpret_cast<void*>(&Move20Detour),
                   reinterpret_cast<void**>(&g_origMove20)) ||
        !QueueHook(re5::addr::kFnStartUp21Move, reinterpret_cast<void*>(&Move21Detour),
                   reinterpret_cast<void**>(&g_origMove21)) ||
        !QueueHook(re5::addr::kFnStartUp22Move, reinterpret_cast<void*>(&Move22Detour),
                   reinterpret_cast<void**>(&g_origMove22))) {
        return false;
    }
    const bool onlinePickerHook = engine::Caps().onlineSetupScreen &&
        QueueHook(re5::addr::kFnStartUp25Move, reinterpret_cast<void*>(&Move25Detour),
                  reinterpret_cast<void**>(&g_origMove25)) &&
        QueueHook(re5::addr::kFnOnlineHostSlotsMove, reinterpret_cast<void*>(&MoveHostSlotsDetour),
                  reinterpret_cast<void**>(&g_origHostSlots)) &&
        QueueHook(re5::addr::kFnOnlineSearchTypeMove, reinterpret_cast<void*>(&MoveSearchTypeDetour),
                  reinterpret_cast<void**>(&g_origSearchType)) &&
        QueueHook(re5::addr::kFnOnlineReadyMove, reinterpret_cast<void*>(&MoveReadyLobbyDetour),
                  reinterpret_cast<void**>(&g_origReadyLobby));
    const bool onlineBrowserHook = engine::Caps().onlineBrowserScreen &&
        QueueHook(re5::addr::kFnStartUp26Move, reinterpret_cast<void*>(&Move26Detour),
                  reinterpret_cast<void**>(&g_origMove26));
    if (onlinePickerHook && onlineBrowserHook) {
        g_onlineSetupHook = true;
        RM_LOGI("autopilot: Rogue online role, arena, Steam setup, browser and ready lobby hooks queued");
    } else {
        RM_LOGW("autopilot: online picker or host-list hook unavailable; Rogue online entry is disabled");
    }
    // The ready lobby's seat rank, safe for every costume slot (LobbySeatRankDetour): its start, the record lookup's call and
    // null read (0x00A433FE), and the lookup's bounds (0x00CEF23B).
    g_seatCostumeCode = BytesMatch(re5::off::kFnLobbySeatCostume, "A1 40 9C 24 01 53 55 8B 6C 24 0C 56 8B F1 3B AE 88 01 00 00");
    if (g_onlineSetupHook.load() && g_seatCostumeCode.load() &&
        BytesMatch(0x00A433FE, "E8 2D BE 2A 00 80 38 00 74 27") &&
        BytesMatch(0x00CEF23B, "83 7A 58 02 56 75 2F 8B 44 24 08 83 F8 02 77 55 8B 74 24 0C 83 FE 07 77 4C 8B 54 24 10 83 FA 09 77 43") &&
        QueueHook(re5::off::kFnLobbySeatCostume, reinterpret_cast<void*>(&LobbySeatRankDetour),
                  reinterpret_cast<void**>(&g_origLobbySeatRank))) {
        RM_LOGI("autopilot: the ready lobby's seat rank hook queued (every character's costume slot, Reunion's too)");
    } else if (g_onlineSetupHook.load()) {
        RM_LOGW("autopilot: the ready lobby's seat rank is not the known code; a Reunion character's slot may crash RE5's lobby");
    }
    g_inviteJoinHook = g_onlineSetupHook.load() &&
        BytesMatch(0x00A491E8, "C6 46 15 00 E9 35 04 00 00 8B CE E8 C8 FA FC FF") &&
        BytesMatch(0x00A49553, "8B CE E8 66 0A FD FF 83 F8 FE") &&
        BytesMatch(0x00A1A03D, "8B 0D 1C 9C 24 01 8B 91 A4 09 00 00 52 E8 B1 D1 D7 FF") &&
        BytesMatch(0x00A1A10B, "53 8B CF E8 9D 55 D7 FF") &&
        QueueHook(re5::addr::kFnNetworkRequestJoin, reinterpret_cast<void*>(&RequestJoinDetour),
                  reinterpret_cast<void**>(&g_origRequestJoin));
    g_enabled = true;
    RM_LOGI("autopilot: hooks on the Mercenaries setup screens queued");
    if (engine::Caps().flowScript &&
        QueueHook(re5::addr::kFnFlowStep, reinterpret_cast<void*>(&FlowStepDetour),
                  reinterpret_cast<void**>(&g_origFlowStep)) &&
        QueueHook(re5::addr::kFnFlowStep20, reinterpret_cast<void*>(&FlowStep20Detour),
                  reinterpret_cast<void**>(&g_origFlowStep20))) {
        g_flowHooks = true;
        RM_LOGI("autopilot: title-flow script hooks queued (screens are skipped)");
        if (engine::Caps().splitScreen &&
            QueueHook(re5::addr::kFnFlowSplitSetup, reinterpret_cast<void*>(&SplitSetupDetour), reinterpret_cast<void**>(&g_origSplitSetup))) {
            RM_LOGI("autopilot: split-screen setup hook queued (a co-op run's later lobbies are skipped)");
        }
    }
    if (g_flowHooks.load() && engine::Caps().resultsScreen &&
        QueueHook(re5::addr::kFnMerceResultsMove, reinterpret_cast<void*>(&ResultsMoveDetour),
                  reinterpret_cast<void**>(&g_origResultsMove))) {
        g_resultsHook = true;
        RM_LOGI("autopilot: results screen hook queued (accepted while armed)");
    }
    if (g_resultsHook.load() && engine::Caps().gameoverScreen &&
        QueueHook(re5::addr::kFnGameoverMove, reinterpret_cast<void*>(&GameoverMoveDetour),
                  reinterpret_cast<void**>(&g_origGameoverMove))) {
        g_gameoverHook = true;
        RM_LOGI("autopilot: game over screen hook queued (a run's death leaves for the menu)");
    }
    if (g_gameoverHook.load() && engine::Caps().gameoverDraw &&
        QueueHook(re5::addr::kFnGameoverDraw, reinterpret_cast<void*>(&GameoverDrawDetour),
                  reinterpret_cast<void**>(&g_origGameoverDraw))) {
        RM_LOGI("autopilot: queued-stage game-over overlay hook queued");
    }
    if (engine::Caps().matchQuit &&
        QueueHook(re5::addr::kFnMatchQuitState, reinterpret_cast<void*>(&QuitStateDetour),
                  reinterpret_cast<void**>(&g_origQuitState))) {
        g_quitHook = true;
        RM_LOGI("autopilot: match quit hook queued (a run's quit writes no save)");
    }
    if (engine::Caps().saveGuard &&
        QueueHook(re5::addr::kFnSaveFileWrite, reinterpret_cast<void*>(&SaveWriteDetour), reinterpret_cast<void**>(&g_origSaveWrite))) {
        RM_LOGI("autopilot: save file write hook queued (no save while a run is on)");
    }
    return true;
}

bool CanChangeStage() { return g_enabled.load() && g_flowHooks.load() && g_resultsHook.load(); }

bool Available() { return g_enabled.load(); }

void SetRunMatch(bool on) { g_runMatch = on; }

void SetSaveGuard(bool on) {
    if (g_saveGuard.exchange(on) != on) RM_LOGI("save: the game's save file write %s", on ? "held while a run is on" : "allowed again");
}

void Arm(const Plan& plan) {
    // Skip stages the game refused earlier this session.
    int stage = plan.stage;
    const int count = std::max(1, plan.stage_count);
    for (int i = 0; i < count && (g_lockedStages.load() & (1u << (stage & 31))); ++i) stage = (stage + 1) % count;
    g_stage = stage;
    g_costume = plan.costume;
    g_stageCount = plan.stage_count;
    g_stageTries = 0;
    g_costumeFallback = false;
    g_faded = false;
    g_screen = 0;
    g_armedAt = GetTickCount();
    g_toTitle = false;
    g_queuedCoopStage = false;
    g_mode = plan.mode;
    g_costume2 = plan.costume2;
    g_skipLobby = plan.mode == 2 && plan.skip_lobby && LobbyKnown();
    g_skipLobbyPending = false;
    g_armed = true;
    RM_LOGI("autopilot: armed (stage %d, costume slot %d, mode %d, player 2 costume %d%s)", plan.stage, plan.costume, plan.mode,
            plan.costume2, g_skipLobby.load() ? ", lobby skipped" : "");
    // With the flow hooks no screen ever takes input; black out from here (not before a split-screen
    // lobby the players must see).
    const bool lobbyShown = plan.mode == 2 && !g_skipLobby.load();
    if (g_flowHooks.load() && !lobbyShown && !g_faded.exchange(true)) FadeToBlack(4);
}

void SetQueuedCoopStage(bool queued) { g_queuedCoopStage = queued; }

void SetLobby(const std::vector<std::pair<int, std::uint32_t>>& fields) {
    std::lock_guard lock(g_lobbyMutex);
    g_lobby = fields;
    std::string line;
    for (const auto& [off, value] : fields) {
        char part[32];
        std::snprintf(part, sizeof(part), " +%03X=%X", static_cast<unsigned>(off), value);
        line += part;
    }
    RM_LOGI("autopilot: split-screen lobby fields kept:%s", line.c_str());
}

bool LobbyKnown() {
    std::lock_guard lock(g_lobbyMutex);
    return !g_lobby.empty();
}

void SetDevMercenariesMode(int mode) {
    FinishOnlineEntry();
    g_devMercMode = mode;
    RM_LOGW("autopilot: dev: the next Mercenaries menu answers mode %d", mode);
}

void SetOnlineMercenariesRole(int role) {
    if (role < 0 || role > 1) return;
    engine::EndPartyMode();
    g_entryRole = role;
    SetEntryPhase(OnlineEntryPhase::Connecting);
    g_devMercMode = 1;  // Duo online; the native flow owns the session and lobby.
    CompleteOnlineBrowser();
    g_onlineBrowserWanted = role == 1;
    if (role == 0) RM_LOGI("online entry: hosting %s from Rogue", online_maps::Name(OnlineHostStage()));
    else RM_LOGI("online entry: joining the host's arena from Rogue");
}

// A fan map is never a lobby's arena (2026-12-28): its key is this PC's own and the lobby publishes it as a number; the routes
// take the shared ones once the run is under way (online_maps.h).
void SetOnlineHostStage(int stage) {
    if (online_maps::Supported(stage) && !online_maps::IsFan(stage) && OnlineEntryStatus() == OnlineEntryPhase::Idle) g_onlineHostStage = stage;
}

int OnlineHostStage() { return g_onlineHostStage.load(); }

// The Online view workshop (2026-12-24, "inlobby": the arena chosen in the lobby): RE5 made the session with the arena of
// then, and each PC's first match setup loads the lobby's (host.cpp SetupDetour writes its row on both, as a map travel's
// replay does), so the host may change it while the lobby waits for READY; not once RE5 starts the arena.
bool SetLobbyHostStage(int stage) {
    const auto phase = OnlineEntryStatus();
    if (!online_maps::Supported(stage) || online_maps::IsFan(stage) || (phase != OnlineEntryPhase::Idle && phase != OnlineEntryPhase::WaitingForPartner) ||
        (phase == OnlineEntryPhase::WaitingForPartner && (g_entryRole.load() != 0 || OnlineRematchStage() >= 0)))
        return false;
    g_onlineHostStage = stage;
    return true;
}

void PreferFourthSeat(bool enabled) { g_fourthSeat = enabled; }
void SetQuickJoinHighest(int highest) { g_quickHighest = highest; }

bool ArmOnlineRematch(bool host, int stage, std::uintptr_t session) {
    if (!session || session != netprobe::LiveSessionHandle() || !online_maps::Supported(stage) ||
        !OnlineFlowAvailable() || !CanChangeStage() || g_rematchSession.load()) return false;
    g_rematchStage = stage;
    g_entryRole = host ? 0 : 1;
    g_rematchSession = session;
    SetEntryPhase(OnlineEntryPhase::WaitingForPartner);
    return true;
}

int OnlineRematchStage() {
    const auto session = g_rematchSession.load();
    return session && session == netprobe::LiveSessionHandle() ? g_rematchStage.load() : -1;
}

bool OnlineRematchArmed() { return g_rematchSession.load() != 0; }

bool LobbyLeavableNow() {
    const DWORD at = g_lobbyRanAt.load();
    return at && GetTickCount() - at <= 500 && entry::LobbyLeavable(g_lobbyRanState.load(), g_lobbyRanSubstate.load());
}

bool ReplayLobbyUp() {
    const DWORD at = g_lobbyRanAt.load();
    return g_rematchSession.load() && at && GetTickCount() - at <= 1000;
}

bool EndOnlineRematch(bool toMenus) {
    if (!g_rematchSession.exchange(0)) return false;
    g_rematchStage = -1;
    const auto phase = OnlineEntryStatus();
    if (toMenus && phase == OnlineEntryPhase::Returning) {
        // The player's own press on RE5's error box began it already (MenuInputDetour): it goes on.
        RM_LOGI("online entry: the trip stopped in RE5's lobby on its way back to ONLINE CO-OP already (state %d)", g_lobbyRanState.load());
        g_tripReturnAt = std::max<DWORD>(GetTickCount(), 1);
        return true;
    }
    if (toMenus && phase != OnlineEntryPhase::Idle && LobbyLeavableNow()) {
        RM_LOGI("online entry: the trip stopped in RE5's lobby (state %d/%d, phase %d): back to ONLINE CO-OP", g_lobbyRanState.load(),
                g_lobbyRanSubstate.load(), static_cast<int>(phase));
        CancelOnlineEntry();
        g_tripReturnAt = std::max<DWORD>(GetTickCount(), 1);
        return true;
    }
    FinishOnlineEntry();
    return false;
}

bool BeginOnlineMatchReturn(bool hostRole, bool afterDefeat) {
    if (!OnlineFlowAvailable() || !g_resultsHook.load() || g_rematchSession.load()) return false;
    g_entryRole = hostRole ? 0 : 1;
    g_onlineMatchReturn = afterDefeat ? OnlineReturnScreen::NativeDefeat : OnlineReturnScreen::Menus;
    g_onlineBrowserWanted = !hostRole;
    SetEntryPhase(OnlineEntryPhase::Returning);
    host::CancelEarlyOnlineGate();
    online_sessions::ClearPrivateHostIntent();
    nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::OnlineCoop);
    return true;
}

bool ReturningFromOnlineMatch() { return g_onlineMatchReturn.load() != OnlineReturnScreen::Idle; }
double OnlineEntryPhaseSeconds() { return static_cast<double>(GetTickCount() - g_entryPhaseAt.load()) / 1000.0; }
bool ShowingNativeOnlineDefeat() { return g_onlineMatchReturn.load() == OnlineReturnScreen::NativeDefeat; }

OnlineEntryPhase OnlineEntryStatus() { return g_entryPhase.load(); }
bool OnlineEntryIsHost() { return g_entryRole.load() == 0; }
int OnlineEntryRole() {
    const auto phase = OnlineEntryStatus();
    if (phase == OnlineEntryPhase::Idle || phase == OnlineEntryPhase::Returning || phase == OnlineEntryPhase::Failed)
        return -1;
    return g_entryRole.load();
}

void CancelOnlineEntry() {
    if (OnlineEntryStatus() == OnlineEntryPhase::Idle || OnlineEntryStatus() == OnlineEntryPhase::Returning) return;
    SetEntryPhase(OnlineEntryPhase::Returning);
    host::CancelEarlyOnlineGate();
    online_sessions::ClearPrivateHostIntent();
    nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::OnlineCoop);
}

void SetLobbyDriver(LobbyDriver driver) { g_lobbyDriver = driver; }
// Up while both are in the first lobby of an online entry (a replay between arenas keeps its run's characters).
bool RogueLobbyActive() {
    return g_lobbyDriver.load() != nullptr && g_entryPhase.load() == OnlineEntryPhase::WaitingForPartner &&
           OnlineRematchStage() < 0 && !g_rematchSession.load();
}
bool RogueLobbyReady() { return g_rogueReady.load(); }
void SetRogueLobbyReady() {
    if (!g_rogueReady.exchange(true)) RM_LOGI("online lobby: this player is READY (partner state %d)", g_lobbyPartner.load());
}
bool TakeBackRogueLobbyReady() {
    if (!RogueLobbyActive()) return false;  // RE5 is starting the arena (or the lobby is gone): too late
    if (g_rogueReady.exchange(false))
        RM_LOGI("online lobby: this player took back READY (partner state %d); RE5's own ready or start prompt is cancelled",
                g_lobbyPartner.load());
    return true;
}
int RogueLobbyPartnerState() { return g_lobbyPartner.load(); }
entry::Party LobbyParty() { return g_lobbyParty.load(); }
int LobbyPlayers() { return LobbyParty().Players(); }
int LobbyLocalSlot() { return g_lobbySlot.load(); }
bool LobbyGroup() { return g_lobbyGroup.load(); }
bool LobbyCanInvite() {
    if (!online_sessions::TrialHost()) return RogueLobbyPartnerState() < 0;
    return !online_sessions::TrialClosed() && LobbyPlayers() < online_sessions::LobbyCapacity();
}
int LobbyCostumeFor(int seat) { return seat >= 0 && seat < 4 ? g_partyCostume[seat].load() : -1; }
void HoldHostStart(bool hold, const char* until) {
    if (g_hostStartHeld.exchange(hold) != hold)
        RM_LOGI("online lobby: the host's start %s%s", hold ? "held until " : "no longer held", hold ? until : "");
}
int RogueLobbyPartnerCostume() { return g_lobbyPartnerCostume.load(); }
int WornLobbyCostume() { return g_wornCostume.load(); }
int LobbySeatCostume() { return g_ownSeatCostume.load(); }
void SetPartnerPickCostume(int costume) { g_partnerPickCostume = costume; }
int PartnerPickCostume() { return g_partnerPickCostume.load(); }

int WearLobbyCostume(int costume, bool quiet) {
    const std::uintptr_t lobby = t_lobbyMenu;
    if (!lobby || costume < 0 || costume > 31) return -1;
    // RE5's own change (0x00A43C30): the two writes, the seat's +0x610, then the message to the partner.
    // kFnLobbySeatCostume's start is the hook's jump by now: its own bytes were checked before the hook (g_seatCostumeCode).
    static const bool verified =
        BytesMatch(0x00A43D2E, "89 84 BE 2C 06 00 00 8B 0D A4 40 23 01 8B 91 2C 04 01 00 57 8B CE 89 84 BA 00 06 00 00 E8 10 F6 FF FF "
                               "8B 0D 1C 9C 24 01 57 E8 D4 BD D4 FF") &&
        g_seatCostumeCode.load() &&
        BytesMatch(re5::off::kFnSendSeatCostume, "83 EC 0C 8B 44 24 10 56 8B F1 8B 0D A4 40 23 01 C6 44 24 08 01") &&
        BytesMatch(0x0078F905, "0F B6 46 06 0F B6 56 05 89 84 91 00 06 00 00");
    if (!verified) {
        static bool warned = false;
        if (!std::exchange(warned, true)) RM_LOGW("online lobby: RE5's costume change is not the known code; characters stay the lobby's");
        return -1;
    }
    const int seat = ReadOr<std::int32_t>(lobby + re5::off::kLobbySeat, -1);
    const auto gw = GameWork();
    if (!entry::MatchesRole(g_entryRole.load(), seat) || !gw) return -1;
    const auto slot = static_cast<std::size_t>(seat) * 4;
    if (!SafeStore<std::int32_t>(gw + re5::off::kGameWorkCharacter + slot, costume) ||
        !SafeStore<std::int32_t>(lobby + re5::off::kLobbyCostume + slot, costume)) return -1;
    using SeatFn = int(__fastcall*)(std::uintptr_t self, void*, int seat);  // thiscall, ret 4
    reinterpret_cast<SeatFn>(re5::off::kFnLobbySeatCostume)(lobby, nullptr, seat);
    const auto network = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    if (network) reinterpret_cast<SeatFn>(re5::off::kFnSendSeatCostume)(network, nullptr, seat);
    if (!quiet) RM_LOGI("online lobby: seat %d wears costume slot %d (%s)", seat, costume, network ? "sent to the partner" : "no network to send it");
    if (network) g_wornCostume = costume;
    return network ? seat : -1;
}

void FailOnlineEntry() {
    const auto phase = OnlineEntryStatus();
    if (phase == OnlineEntryPhase::Returning || phase == OnlineEntryPhase::Idle || phase == OnlineEntryPhase::Failed) return;
    SetEntryPhase(OnlineEntryPhase::Failed);
    host::CancelEarlyOnlineGate();
}

void FinishOnlineEntry() {
    g_tripReturnAt = 0;
    g_onlineMatchReturn = OnlineReturnScreen::Idle;
    g_partyOverlayRequested = false;
    SetEntryPhase(OnlineEntryPhase::Idle);
    g_entryRole = -1;
    g_devMercMode = -1;
    CompleteOnlineBrowser();
}

bool OnlineFlowAvailable() { return g_onlineSetupHook.load() && g_flowHooks.load() && g_stageMaskVerified; }
bool OnlineInviteFlowAvailable() { return OnlineFlowAvailable() && g_inviteJoinHook.load() && online_sessions::RogueInvitesAvailable(); }

void RequestPartyOverlay() { g_partyOverlayRequested = true; }

bool OpenSteamPartyOverlay(std::uint64_t lobby) {
    // RE5 invokes SteamFriends()->ActivateGameOverlayInviteDialog(lobby) in
    // its invite coroutine. Resolve the general Friends overlay by export name
    // from the game's loaded Steam bridge, which can differ under Proton.
    if (!BytesMatch(0x00410D3A, "FF 15 40 A4 F4 00 8B 96 EC 31 01 00 8B 8E E8 31 01 00") ||
        !BytesMatch(0x00410D4C, "8B 38 52 51 8B C8 8B 47 6C FF D0")) return false;
    using GetFriends = std::uintptr_t(__cdecl*)();
    const auto get = ReadOr<GetFriends>(0x00F4A440, nullptr);
    const auto friends = get ? get() : 0;
    if (!friends) return false;
    if (lobby) {
        using Invite = void(__thiscall*)(std::uintptr_t, std::uint64_t);
        const auto invite = ReadOr<Invite>(ReadOr<std::uintptr_t>(friends, 0) + 0x6C, nullptr);
        if (!invite) return false;
        invite(friends, lobby);
    } else {
        // This title uses the legacy SteamFriends interface. The neighboring
        // ActivateGameOverlayToUser call identifies the vtable used by RE5.
        if (!BytesMatch(0x007952DA, "FF 15 40 A4 F4 00 8B 4C 24 04 8B 10 8B 52 5C")) return false;
        using Overlay = void(__thiscall*)(std::uintptr_t, const char*);
        const auto open = ReadOr<Overlay>(ReadOr<std::uintptr_t>(friends, 0) + 0x58, nullptr);
        if (!open) return false;
        open(friends, "friends");
    }
    RM_LOGI("online lobby: requested Steam %s overlay", lobby ? "invite" : "Friends");
    return true;
}

void SetOnlineGuestMode(bool quick, bool invited) {
    g_onlineQuick = quick;
    g_onlineInvite = invited;
    online_sessions::WaitForInvite(invited);
    if (invited) RequestPartyOverlay();
}
online_lobby::Browser GetOnlineBrowser() {
    std::lock_guard lock(g_browserMutex);
    return g_browser;
}
void SubmitBrowserPointer(online_lobby::PointerRequest request) {
    std::lock_guard lock(g_browserMutex);
    if (request.Matches(g_browser) &&
        (!g_browserPointer.Matches(g_browser) || g_browserPointer.action == online_lobby::PointerAction::Focus))
        g_browserPointer = request;
}
void RequestHostPublic(bool fromQuickJoin) {
    g_hostPublicFromQuick = fromQuickJoin;
    g_hostPublicWanted = true;
    RM_LOGI("online lobby: HOST PUBLIC from the empty host list%s", fromQuickJoin ? " (Quick Join found nobody to join)" : "");
    CancelOnlineEntry();
}
std::string TakeJoinFailure() {
    std::lock_guard lock(g_joinFailureMutex);
    return std::exchange(g_joinFailure, std::string());
}

bool TakeHostPublicRequest(bool* fromQuickJoin) {
    const bool wanted = g_hostPublicWanted.exchange(false);
    const bool quick = g_hostPublicFromQuick.exchange(false);
    if (fromQuickJoin) *fromQuickJoin = wanted && quick;
    return wanted;
}
void CompleteOnlineBrowser() {
    g_onlineBrowserWanted = false;
    g_onlineQuick = false;
    g_onlineInvite = false;
    g_waitingOnInvite = false;
    online_sessions::WaitForInvite(false);
    std::lock_guard lock(g_browserMutex);
    g_browser = {};
    g_browserPointer = {};
    g_searchRetry = {};
    ++g_browserRevision;
    g_browserProgressAt = 0;
}

unsigned InjectMenuBits(unsigned bits) { return std::exchange(t_injectBits, bits); }

unsigned DecideBits() { return DecideMask(); }

void Disarm(const char* reason) {
    if (!g_armed.exchange(false)) return;
    g_queuedCoopStage = false;
    const auto gameWork = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    RM_LOGI("autopilot: %s (game work stage %d, costume slot %d)", reason,
            gameWork ? ReadOr<std::int32_t>(gameWork + re5::off::kGameWorkStage, -1) : -1,
            gameWork ? ReadOr<std::int32_t>(gameWork + re5::off::kGameWorkCharacter, -1) : -1);
}

bool Armed() { return g_armed.load(); }

void ReturnToTitle(bool on) {
    if (on && !CanChangeStage()) return;
    g_toTitleAt = GetTickCount();
    if (g_toTitle.exchange(on) != on) RM_LOGI("autopilot: back to the title after this match %s", on ? "on" : "off");
}

bool ReturningToTitle() { return g_toTitle.load(); }

void OnGameTick() {
    if (g_armed.load() && GetTickCount() - g_armedAt.load() > kTimeoutMs) Disarm("timed out");
    const auto phase = OnlineEntryStatus();
    const DWORD trip = g_tripReturnAt.load();
    if (entry::AtReturnMenu(phase, ReturningFromOnlineMatch(), trip != 0, nativemenu::IsShowing)) {
        FinishOnlineEntry();
    } else if (phase == OnlineEntryPhase::Returning && trip && GetTickCount() - trip > kTripReturnMs) {
        // A stopped trip's way back (EndOnlineRematch) that never reached ONLINE CO-OP: the menus as RE5 has them.
        RM_LOGW("online entry: the stopped trip's way back did not reach ONLINE CO-OP in %u s (RE5's lobby last at state %d/%d); the "
                "menus are RE5's", kTripReturnMs / 1000, g_lobbyRanState.load(), g_lobbyRanSubstate.load());
        nativemenu::CancelOpenOnPlayMenu();
        FinishOnlineEntry();
    } else if (ReturningFromOnlineMatch() && GetTickCount() - g_entryPhaseAt.load() > kToTitleTimeoutMs) {
        RM_LOGW("online return: native Duo did not reach the Rogue menu before timeout");
        nativemenu::CancelOpenOnPlayMenu();
        FinishOnlineEntry();
    } else if (GetTickCount() - g_entryPhaseAt.load() > 120000 &&
               (phase == OnlineEntryPhase::ChoosingStage || phase == OnlineEntryPhase::Starting ||
                (phase == OnlineEntryPhase::Connecting && !g_waitingOnInvite.load() &&
                 GetOnlineBrowser().state == online_lobby::State::Hidden))) {
        FailOnlineEntry();
    }
    if (g_toTitle.load() && GetTickCount() - g_toTitleAt.load() > kToTitleTimeoutMs && g_toTitle.exchange(false)) {
        RM_LOGW("autopilot: back to the title timed out (the game never reached its Mercenaries menu)");
    }
}

}  // namespace rmre5::autopilot
