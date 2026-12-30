// Arena host. See host.h.

#include "hook_create.h"
#include "host.h"

#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

#include "autopilot.h"
#include "director.h"
#include "engine.h"
#include "host_early_gate.h"
#include "log.h"
#include "memory.h"
#include "online_costume_watch.h"
#include "online_sessions.h"
#include "re5_layout.h"

namespace rmre5::host {
namespace {

using SetupFn = void(__cdecl*)();

SetupFn g_origSetup = nullptr;
std::atomic<bool> g_available{false};
std::atomic<int> g_override{-1};
std::atomic<int> g_setups{0};  // MatchSetups
std::mutex g_earlyMutex;
earlygate::State g_earlyGate;

std::uintptr_t SavedStageField() {
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    if (!save) return 0;
    const auto slot = ReadOr<std::int32_t>(save + re5::off::kSaveSlot, -1);
    if (slot < 0 || slot > 8) return 0;
    return save + static_cast<std::size_t>(slot) * re5::off::kSaveSlotStride + re5::off::kSaveStage;
}

// The online key a managed Duo setup loads (-1: none or unknown): the route vote's on a replay, else the first match's,
// the host's own HOST ARENA (or saved run's arena) and the guest's from its host's lobby.
int OnlineSetupStage(bool host) {
    if (autopilot::OnlineRematchArmed()) return autopilot::OnlineRematchStage();
    if (host) return autopilot::OnlineHostStage();
    return online_sessions::HostLobbyStage().value_or(-1);
}

void __cdecl SetupDetour() {
    g_setups.fetch_add(1);
    const int voted = autopilot::OnlineRematchStage();
    const auto before = autopilot::OnlineEntryRole() >= 0 ? engine::ReadGameWork() : std::nullopt;
    // Campaign areas online (2026-12-06): the campaign area this online setup loads in place of its carrier row, on both
    // machines (-1: a Duo stage, as RE5 negotiated it).
    int onlineCampaign = -1;
    // A fan map both PCs have (2026-12-28): its own Mercenaries row loads, its maker's file in the game's place (mod.cpp's file
    // redirects); the gate below is given its key.
    int onlineFan = -1;
    // Why an online setup loads no campaign area (2026-12-23, lobby 109775244189015183: the host's setup on the way to The
    // Gorge chose stage 400 and loaded it as it was, and nothing said why).
    std::string noCampaign;
    if (autopilot::OnlineEntryRole() < 0 && autopilot::OnlineRematchArmed()) {
        noCampaign = "the online entry is over (phase " + std::to_string(static_cast<int>(autopilot::OnlineEntryStatus())) +
                     ") while a trip is armed";
    } else if (autopilot::OnlineEntryRole() >= 0) {
        if (!before || !before->object) noCampaign = "no game work read";
        else if (before->mercMode != 1) noCampaign = "not a Duo setup (Mercenaries mode " + std::to_string(before->mercMode) + ")";
        else if (ReadOr<std::uint8_t>(before->object + 0x56C, 0) == 0) noCampaign = "RE5's online flag (game work +0x56C) is off";
    }
    if (before && before->object && before->mercMode == 1 && autopilot::OnlineEntryRole() >= 0 &&
        ReadOr<std::uint8_t>(before->object + 0x56C, 0) != 0) {
        // This PC's player slot and the host's (online_costume::SeatsAtSetup).
        const auto slot = [&](std::size_t offset) { return ReadOr<int>(before->object + offset, -1); };
        const auto localSeat = slot(re5::off::kGameOwnSlot);
        const auto hostSeat = slot(re5::off::kGameHostSlot);
        const bool host = autopilot::OnlineEntryRole() == 0;
        if (hostSeat >= 0 && hostSeat < 4 && localSeat >= 0 && localSeat < 4 && host == (hostSeat == localSeat)) {
            // Supply the voted Mercenaries row (a campaign area's carrier row) to the same native table lookup that
            // handles the ready lobby. Verify its actual scene result below.
            if (voted >= 0 && SafeStore<int>(before->object + re5::off::kGameWorkStage, online_maps::NativeRow(voted)) && host)
                ArmEarlyOnlineGate(voted);
            // The Online view (the user's pick "inlobby", 2026-12-24): the host may change the arena in its lobby after RE5 made
            // the session with another, so a run's first match loads the lobby's arena: its row on both PCs, as a map travel's
            // replay writes the voted one above (the host's own pick, the guest's from its host's lobby).
            if (voted < 0 && !autopilot::OnlineRematchArmed()) {
                const int lobbyStage = OnlineSetupStage(host);
                const int row = lobbyStage >= 0 ? online_maps::NativeRow(lobbyStage) : -1;
                const int held = ReadOr<int>(before->object + re5::off::kGameWorkStage, -1);
                if (row >= 0 && row != held) {
                    const bool ok = SafeStore<int>(before->object + re5::off::kGameWorkStage, row);
                    RM_LOGI("host: the first match loads the lobby's arena %s (row %d; the session was made with row %d)%s (%s)",
                            online_maps::Name(lobbyStage), row, held, ok ? "" : ": NOT WRITTEN", host ? "host" : "guest");
                } else if (row >= 0) {
                    RM_LOGI("host: the first match's arena %s is the session's own (row %d) (%s)", online_maps::Name(lobbyStage), row,
                            host ? "host" : "guest");
                } else {
                    RM_LOGW("host: the first match's arena is not known from the lobby (%d): the session's row %d loads (%s)", lobbyStage,
                            held, host ? "host" : "guest");
                }
            }
            if (const int stage = OnlineSetupStage(host); online_maps::IsCarried(stage)) onlineCampaign = stage;
            else if (online_maps::IsFan(stage)) onlineFan = stage, noCampaign = "its online key " + std::to_string(stage) + " is a fan map both PCs have (" +
                                                                    online_maps::Name(stage) + ", on its own row " + std::to_string(online_maps::NativeRow(stage)) + ")";
            else if (autopilot::OnlineRematchArmed() && stage < 0) noCampaign = "the trip's replay is armed on another Duo session than RE5's live one";
            else noCampaign = "its online key " + std::to_string(stage) + " is not a campaign area";
            // Both seats load the match in what their players readied in the lobby (online_costume_watch.h, 2026-12-20): RE5
            // had put the host's seat back to Chris after its READY as Jill. A map travel's seats are the running match's.
            if (voted < 0 && autopilot::LobbyGroup()) {
                // In a group the Steam partner card can be any guest. Restore by native slot.
                for (int seat = 0; seat < 4; ++seat) {
                    const int state = slot(re5::off::kGameWorkSeatState + seat * 4);
                    if (seat != localSeat && state != 1 && state != 2) continue;
                    const int wanted = seat == localSeat ? autopilot::WornLobbyCostume() :
                                       seat == hostSeat ? autopilot::PartnerPickCostume() : autopilot::LobbyCostumeFor(seat);
                    const auto off = re5::off::kGameWorkCharacter + seat * 4;
                    const int pick = online_costume::SetupCostume(wanted, slot(off));
                    if (pick >= 0) SafeStore<int>(before->object + off, pick);
                }
                RM_LOGI("online trial: match setup for %d players, local seat %d, host seat %d", autopilot::LobbyPlayers(), localSeat, hostSeat);
            } else if (const auto seats = online_costume::SeatsAtSetupIn(slot, host); voted < 0) {
                RM_LOGI("host: the match's setup: this PC's player slot %d, the host's %d (%s)", localSeat, hostSeat,
                        seats.ok ? (host ? "this PC hosts" : "this PC is the guest") : "not a two-player match: costumes as RE5 has them");
                for (const auto& [seat, wanted] : {std::pair<int, int>{seats.local, autopilot::WornLobbyCostume()},
                                                   std::pair<int, int>{seats.partner, autopilot::PartnerPickCostume()}}) {
                    if (!seats.ok) break;
                    const std::uintptr_t at = before->object + re5::off::kGameWorkCharacter + static_cast<std::size_t>(seat) * 4;
                    const int held = ReadOr<std::int32_t>(at, -1);
                    const int costume = online_costume::SetupCostume(wanted, held);
                    if (costume >= 0 && SafeStore<std::int32_t>(at, costume))
                        RM_LOGW("host: seat %d (the %s's) goes into the match in costume slot %d, as its player chose; RE5 had slot %d",
                                seat, seat == seats.local ? "player" : "partner", costume, held);
                }
            }
        } else {
            noCampaign = "the seats read wrong (this PC's " + std::to_string(localSeat) + ", the host's " + std::to_string(hostSeat) +
                         ", this PC " + (host ? "hosts" : "is the guest") + ")";
        }
    }
    g_origSetup();
    const int role = autopilot::OnlineEntryRole();
    // A solo campaign override can outlive its stage selection. A managed Steam session uses the stage negotiated by RE5,
    // or the online run's campaign area in place of its carrier row (both machines load the same one).
    const int key = role < 0 ? g_override.load() : onlineCampaign;
    const int stage = key >= 0 ? online_maps::LoadedStage(key) : -1;  // a yard's key loads its area's stage
    const std::uintptr_t field = SavedStageField();
    const int chosen = field ? ReadOr<std::int32_t>(field, -1) : -1;
    if (stage >= 0 && field && (role < 0 || chosen == online_maps::NativeStage(online_maps::kCampaignCarrierRow))) {
        SafeStore<std::int32_t>(field, stage);
        RM_LOGI("host: match setup chose stage %d; loading stage %d instead%s%s", chosen, stage,
                key != stage ? (" (map " + std::to_string(key) + ", a yard of it)").c_str() : "",
                role < 0 ? "" : role == 0 ? " (the online run's campaign area, as host)" : " (the online run's campaign area, as guest)");
    } else if (stage >= 0) {
        RM_LOGW("host: the online run's campaign area %d is not loaded: the setup chose stage %d, not the carrier's %d", stage,
                chosen, online_maps::NativeStage(online_maps::kCampaignCarrierRow));
    } else if (!noCampaign.empty()) {
        RM_LOGI("host: match setup chose stage %d; no campaign area in its place: %s (a trip armed: %s, its stage %d)", chosen,
                noCampaign.c_str(), autopilot::OnlineRematchArmed() ? "yes" : "no", voted);
    } else {
        RM_LOGI("host: match setup chose stage %d", chosen);
    }
    const int loaded = stage >= 0 && field ? ReadOr<std::int32_t>(field, -1) : chosen;
    const auto work = engine::ReadGameWork();
    const bool onlineHost = work && work->object && work->mercMode == 1 &&
                            ReadOr<std::uint8_t>(work->object + 0x56C, 0) != 0 &&
                            ReadOr<std::int32_t>(work->object + 0x574, -1) >= 0 &&
                            ReadOr<std::int32_t>(work->object + 0x574, -1) == ReadOr<std::int32_t>(work->object + 0x578, -2);
    bool acquired = false;
    {
        std::lock_guard lock(g_earlyMutex);
        acquired = g_earlyGate.Setup(GetTickCount(), loaded, role == 0 && director::Available() && onlineHost, role == 1,
                                     onlineCampaign >= 0 ? onlineCampaign : onlineFan);
    }
    if (acquired) {
        director::BlockNativeSpawns(true);
        RM_LOGI("host: early Rogue online spawn gate acquired for stage %d", loaded);
    } else if (role >= 0 && online_maps::FromNativeStage(loaded) >= 0) {
        RM_LOGD("host: early online gate not acquired (online host=%d merc_mode=%d session=%u host=%d local=%d)",
                onlineHost ? 1 : 0, work ? work->mercMode : -1,
                work && work->object ? static_cast<unsigned>(ReadOr<std::uint8_t>(work->object + 0x56C, 0)) : 0u,
                work && work->object ? ReadOr<std::int32_t>(work->object + 0x574, -1) : -1,
                work && work->object ? ReadOr<std::int32_t>(work->object + 0x578, -1) : -1);
    }
}

}  // namespace

bool Install() {
    if (!engine::Caps().matchSetup) {
        RM_LOGW("host: match setup signature missing; no stage override");
        return false;
    }
    auto* target = reinterpret_cast<void*>(re5::addr::kFnMercMatchSetup);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&SetupDetour), reinterpret_cast<void**>(&g_origSetup));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("host: hook on the match setup failed: %s", MH_StatusToString(status));
        return false;
    }
    g_available = true;
    RM_LOGI("host: hook on the Mercenaries match setup queued");
    return true;
}

bool Available() { return g_available.load(); }

void SetStageOverride(int stage) { g_override = stage; }
int StageOverride() { return g_override.load(); }

int SavedStage() {
    const std::uintptr_t field = SavedStageField();
    return field ? ReadOr<std::int32_t>(field, -1) : -1;
}

int MatchSetups() { return g_available.load() ? g_setups.load() : -1; }

int OnlineStageKey() {
    std::lock_guard lock(g_earlyMutex);
    return g_earlyGate.StageKey(SavedStage());
}

void ArmEarlyOnlineGate(int stageKey) {
    std::lock_guard lock(g_earlyMutex);
    g_earlyGate.Arm(GetTickCount(), stageKey);
}

bool EarlyOnlineGateActive() {
    std::lock_guard lock(g_earlyMutex);
    return g_earlyGate.Active(GetTickCount());
}

void CancelEarlyOnlineGate() {
    std::lock_guard lock(g_earlyMutex);
    g_earlyGate.Cancel();
}

bool RogueOnlineHostMatch() {
    std::lock_guard lock(g_earlyMutex);
    return g_earlyGate.MatchIntent();
}

void ResetRogueOnlineHostMatch() {
    std::lock_guard lock(g_earlyMutex);
    g_earlyGate.ResetMatch();
}

}  // namespace rmre5::host
