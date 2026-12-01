// Area cameras. See area_cameras.h.

#include "area_cameras.h"

#include <windows.h>

#include <intrin.h>

#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "engine.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "late_hooks.h"

namespace rmre5::areacams {
namespace {

// The zone check and the forced zone are thiscalls on the player camera (uCameraCtrl).
using CheckFn = int(__fastcall*)(std::uintptr_t ctrl);
using ForceFn = std::uint32_t(__fastcall*)(std::uintptr_t ctrl, void* edx, std::uint32_t index);
using SetFn = void(__fastcall*)(std::uintptr_t ctrl, void* edx, int index, int apply);

CheckFn g_origCheck = nullptr;
ForceFn g_origForce = nullptr;
std::atomic<bool> g_runWantsOff{false};
std::atomic<int> g_mode{static_cast<int>(Mode::Auto)};
std::atomic<int> g_logged{0};
std::atomic<bool> g_checkSeen{false};
std::atomic<std::uintptr_t> g_lastCamera{0};
std::atomic<bool> g_setFaulted{false};

constexpr int kLogCap = 300;

bool Log() { return g_logged.fetch_add(1) < kLogCap; }

// The game's "no zone" camera: what the check itself does when the player stands in none.
bool SetNoZoneCamera(std::uintptr_t ctrl) {
    __try {
        reinterpret_cast<SetFn>(re5::addr::kFnAreaCameraSet)(ctrl, nullptr, -1, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall CheckDetour(std::uintptr_t ctrl) {
    g_lastCamera.store(ctrl, std::memory_order_relaxed);
    if (!g_checkSeen.exchange(true)) RM_LOGI("area cameras: the player camera's zone check runs (camera %08X)", static_cast<unsigned>(ctrl));
    if (!Off() || g_setFaulted.load() || ReadOr<std::uintptr_t>(re5::addr::kAreaCameraResource, 0) == 0) {
        const int before = ReadOr<std::int32_t>(ctrl + re5::off::kCamCtrlZoneCamera, -1);
        const int result = g_origCheck(ctrl);
        const int after = ReadOr<std::int32_t>(ctrl + re5::off::kCamCtrlZoneCamera, -1);
        if (after != before && Log()) RM_LOGI("area cameras: the game's zone camera %d -> %d", before, after);
        return result;
    }
    // Off: no zone. A forced one (a script's, from before) ends too.
    const auto flags = ReadOr<std::uint32_t>(ctrl + re5::off::kCamCtrlAreaFlags, 0);
    if (flags & 1u) {
        SafeStore<std::uint32_t>(ctrl + re5::off::kCamCtrlAreaFlags, flags & ~1u);
        if (Log()) RM_LOGI("area cameras: a script's zone camera ended (off in runs)");
    }
    const int previous = ReadOr<std::int32_t>(ctrl + re5::off::kCamCtrlZoneCamera, -1);
    SafeStore<std::int32_t>(ctrl + re5::off::kCamCtrlPrevZoneCamera, previous);
    SafeStore<std::int32_t>(ctrl + re5::off::kCamCtrlZoneCamera, -1);
    if (previous != -1) {
        if (!SetNoZoneCamera(ctrl)) {
            g_setFaulted = true;  // the game's own from now on
            RM_LOGW("area cameras: the camera set faulted; the game's zone cameras stay on");
            SafeStore<std::int32_t>(ctrl + re5::off::kCamCtrlZoneCamera, previous);
            return g_origCheck(ctrl);
        }
        if (Log()) RM_LOGI("area cameras: zone camera %d off, the player camera back (off in runs)", previous);
    }
    SafeStore<std::uintptr_t>(ctrl + re5::off::kCamCtrlArea, 0);
    return 2;
}

std::uint32_t __fastcall ForceDetour(std::uintptr_t ctrl, void* edx, std::uint32_t index) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if (Off() && !g_setFaulted.load()) {
        if (Log()) RM_LOGI("area cameras: zone camera %u refused (asked from %08X; off in runs)", index, static_cast<unsigned>(caller));
        return 0;
    }
    if (Log()) RM_LOGI("area cameras: zone camera %u forced (asked from %08X)", index, static_cast<unsigned>(caller));
    return g_origForce(ctrl, edx, index);
}

// The scene camera (SetSceneCamera).
using ViewFn = void*(__fastcall*)(std::uintptr_t camera, void* edx, void* out);
ViewFn g_origView = nullptr;
std::mutex g_sceneMutex;
std::uintptr_t g_sceneCamera = 0;
float g_sceneEye[3] = {}, g_sceneTarget[3] = {};
std::atomic<int> g_sceneViews{0};

void* __fastcall ViewDetour(std::uintptr_t camera, void* edx, void* out) {
    {
        std::lock_guard lock(g_sceneMutex);
        if (g_sceneCamera != 0 && camera == g_sceneCamera) {
            SafeWrite(camera + 0x30, g_sceneEye, sizeof(g_sceneEye));
            SafeWrite(camera + 0x50, g_sceneTarget, sizeof(g_sceneTarget));
            g_sceneViews.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return g_origView(camera, edx, out);
}

bool Queue(std::uintptr_t address, void* detour, void** original, const char* what) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("area cameras: hook %s at 0x%08X failed: %s", what, static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    return true;
}

}  // namespace

bool Install() {
    if (!engine::Caps().areaCameras) {
        RM_LOGW("area cameras: signatures missing; the game's zone cameras stay on in runs");
        return false;
    }
    if (!Queue(re5::addr::kFnAreaCameraCheck, reinterpret_cast<void*>(&CheckDetour), reinterpret_cast<void**>(&g_origCheck),
               "zone check") ||
        !Queue(re5::addr::kFnAreaCameraForce, reinterpret_cast<void*>(&ForceDetour), reinterpret_cast<void**>(&g_origForce),
               "forced zone")) {
        return false;
    }
    RM_LOGI("area cameras: zone check and forced zone hooks queued");
    return true;
}

bool InstallSceneCamera() {
    if (!engine::Caps().sceneCamera) {
        RM_LOGW("scene camera: the camera's view function is not the one expected; no scene camera");
        return false;
    }
    // RE5 Photo Mode checks this function's first bytes before it hooks: with it loaded, the hook comes after (late_hooks.h).
    const MH_STATUS status = latehooks::Queue(re5::addr::kFnCameraView, reinterpret_cast<void*>(&ViewDetour),
                                              reinterpret_cast<void**>(&g_origView), "camera view");
    if (status != MH_OK) {
        RM_LOGE("area cameras: hook camera view at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnCameraView), MH_StatusToString(status));
        return false;
    }
    RM_LOGI("scene camera: the camera's view hook queued");
    return true;
}

void SetSceneCamera(std::uintptr_t camera, const float eye[3], const float target[3]) {
    std::lock_guard lock(g_sceneMutex);
    if (g_sceneCamera != camera) g_sceneViews = 0;
    g_sceneCamera = camera;
    for (int k = 0; k < 3; ++k) {
        g_sceneEye[k] = eye[k];
        g_sceneTarget[k] = target[k];
    }
}

void ClearSceneCamera() {
    std::lock_guard lock(g_sceneMutex);
    g_sceneCamera = 0;
}

int SceneCameraViews() { return g_sceneViews.load(std::memory_order_relaxed); }

void SetRunWantsOff(bool off) {
    if (g_runWantsOff.exchange(off) != off && GetMode() == Mode::Auto) {
        RM_LOGI("area cameras: %s", off ? "off (a run plays a campaign area)" : "the game's own");
    }
}

void SetMode(Mode mode) { g_mode = static_cast<int>(mode); }
std::uintptr_t LastCamera() { return g_lastCamera.load(std::memory_order_relaxed); }
Mode GetMode() { return static_cast<Mode>(g_mode.load()); }

bool Off() {
    switch (GetMode()) {
        case Mode::Game: return false;
        case Mode::Off: return true;
        case Mode::Auto: break;
    }
    return g_runWantsOff.load();
}

const char* ModeName(Mode mode) {
    switch (mode) {
        case Mode::Game: return "game";
        case Mode::Off: return "off";
        case Mode::Auto: break;
    }
    return "auto";
}

}  // namespace rmre5::areacams
