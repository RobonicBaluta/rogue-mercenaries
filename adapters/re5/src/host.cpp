// Arena host. See host.h.

#include "host.h"

#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "autopilot.h"
#include "director.h"
#include "engine.h"
#include "host_early_gate.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"

namespace rmre5::host {
namespace {

using SetupFn = void(__cdecl*)();

SetupFn g_origSetup = nullptr;
std::atomic<bool> g_available{false};
std::atomic<int> g_override{-1};
std::mutex g_earlyMutex;
earlygate::State g_earlyGate;

std::uintptr_t SavedStageField() {
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    if (!save) return 0;
    const auto slot = ReadOr<std::int32_t>(save + re5::off::kSaveSlot, -1);
    if (slot < 0 || slot > 8) return 0;
    return save + static_cast<std::size_t>(slot) * re5::off::kSaveSlotStride + re5::off::kSaveStage;
}

void __cdecl SetupDetour() {
    const int voted = autopilot::OnlineRematchStage();
    const auto before = voted >= 0 ? engine::ReadGameWork() : std::nullopt;
    if (before && before->object && before->mercMode == 1 && autopilot::OnlineEntryRole() >= 0 &&
        ReadOr<std::uint8_t>(before->object + 0x56C, 0) != 0) {
        // Supply the voted Mercenaries row to the same native table lookup
        // that handles the ready lobby. Verify its actual scene result below.
        const auto hostSeat = ReadOr<int>(before->object + 0x574, -1);
        const auto localSeat = ReadOr<int>(before->object + 0x578, -1);
        const bool host = autopilot::OnlineEntryRole() == 0;
        if (hostSeat >= 0 && hostSeat < 4 && localSeat >= 0 && localSeat < 4 && host == (hostSeat == localSeat)) {
            if (SafeStore<int>(before->object + re5::off::kGameWorkStage, voted) && host) ArmEarlyOnlineGate(voted);
        }
    }
    g_origSetup();
    const int role = autopilot::OnlineEntryRole();
    // A solo campaign override can outlive its stage selection. A managed
    // Steam session always uses the stage negotiated by RE5.
    const int stage = role < 0 ? g_override.load() : -1;
    const std::uintptr_t field = SavedStageField();
    const int chosen = field ? ReadOr<std::int32_t>(field, -1) : -1;
    if (stage >= 0 && field) {
        SafeStore<std::int32_t>(field, stage);
        RM_LOGI("host: match setup chose stage %d; loading stage %d instead", chosen, stage);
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
        acquired = g_earlyGate.Setup(GetTickCount(), loaded, role == 0 && director::Available() && onlineHost, role == 1);
    }
    if (acquired) {
        director::BlockNativeSpawns(true);
        RM_LOGI("host: early Rogue online spawn gate acquired for stage %d", loaded);
    } else if (online_maps::FromNativeStage(loaded) >= 0) {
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
    MH_STATUS status = MH_CreateHook(target, reinterpret_cast<void*>(&SetupDetour), reinterpret_cast<void**>(&g_origSetup));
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
