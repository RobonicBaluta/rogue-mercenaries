// Area cameras. See area_cameras.h.

#include "area_cameras.h"
#include "hook_create.h"

#include <windows.h>

#include <intrin.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "engine.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "late_hooks.h"
#include "rm/screen_fx.h"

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
float g_sceneEye[3] = {}, g_sceneTarget[3] = {}, g_sceneUp[3] = {0.0f, 1.0f, 0.0f};
std::atomic<int> g_sceneViews{0};
float g_sceneGameRoll = 0.0f;  // the most the camera's own up would have turned the picture since it was set (the log's)
float g_sceneUpWritten[3] = {};  // the up the hook wrote last: still there, the controller has not written since
// The field of view the hook writes (SetSceneCameraTurned; 0: the game's own), the one it wrote last and the camera's own before
// it (given back after, GiveFovBackLocked).
float g_sceneFov = 0.0f;
float g_sceneFovWritten = 0.0f;
float g_sceneFovGame = 0.0f;
std::uintptr_t g_sceneFovCamera = 0;

// The camera's own field of view back, when the slot still holds the one this hook wrote (g_sceneMutex held).
void GiveFovBackLocked() {
    if (g_sceneFovCamera != 0 && g_sceneFovGame > 1.0f && g_sceneFovGame < 179.0f &&
        ReadOr<float>(g_sceneFovCamera + re5::off::kCameraFov, 0.0f) == g_sceneFovWritten) {
        SafeWrite(g_sceneFovCamera + re5::off::kCameraFov, &g_sceneFovGame, sizeof(g_sceneFovGame));
    }
    g_sceneFovCamera = 0;
    g_sceneFovWritten = g_sceneFovGame = 0.0f;
}

// The shake (Shake): its camera, strength and span on the performance counter's clock.
std::uintptr_t g_shakeCamera = 0;
float g_shakeStrength = 0.0f;
double g_shakeStart = 0.0, g_shakeUntil = 0.0;

double Seconds() {
    static const double frequency = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / frequency;
}

void* __fastcall ViewDetour(std::uintptr_t camera, void* edx, void* out) {
    float offset[3] = {};
    bool shaking = false;
    {
        std::lock_guard lock(g_sceneMutex);
        if (g_sceneCamera != 0 && camera == g_sceneCamera) {
            // The up too: the one the camera's controller kept (the player camera copies its own +0x650 there each frame,
            // 0x008428B1) is square to the game's own view, and with the scene's eye and target it turned the picture about
            // its middle, one way or the other as the two directions parted (the drone view, 2026-12-25, Discord "Spectator
            // Camera Has Withdrawals now"). How far it would have, for the log; not while the slot still holds the up this
            // hook wrote (for the scene's last direction: its own turn is no tilt of the game's).
            float gameUp[3];
            for (int k = 0; k < 3; ++k) gameUp[k] = ReadOr<float>(camera + re5::off::kCameraUp + static_cast<std::size_t>(k) * 4, 0.0f);
            if (std::memcmp(gameUp, g_sceneUpWritten, sizeof(gameUp)) != 0) {
                const float roll = std::fabs(rm::screenfx::RollDegrees(g_sceneEye, g_sceneTarget, gameUp));
                if (roll > g_sceneGameRoll) g_sceneGameRoll = roll;
            }
            SafeWrite(camera + 0x30, g_sceneEye, sizeof(g_sceneEye));
            SafeWrite(camera + re5::off::kCameraUp, g_sceneUp, sizeof(g_sceneUp));
            std::memcpy(g_sceneUpWritten, g_sceneUp, sizeof(g_sceneUp));
            SafeWrite(camera + 0x50, g_sceneTarget, sizeof(g_sceneTarget));
            if (g_sceneFov > 0.0f) {
                // The camera's own kept from before the first write (or a new one the game wrote since), given back after.
                const float own = ReadOr<float>(camera + re5::off::kCameraFov, 0.0f);
                if (g_sceneFovCamera != camera || own != g_sceneFovWritten) {
                    if (g_sceneFovCamera != camera) GiveFovBackLocked();
                    g_sceneFovCamera = camera;
                    g_sceneFovGame = own;
                }
                SafeWrite(camera + re5::off::kCameraFov, &g_sceneFov, sizeof(g_sceneFov));
                g_sceneFovWritten = g_sceneFov;
            }
            g_sceneViews.fetch_add(1, std::memory_order_relaxed);
        }
        if (g_shakeCamera != 0 && camera == g_shakeCamera) {
            const double now = Seconds();
            if (now < g_shakeUntil) {
                // Eye and target move together (the picture shakes, its aim does not drift), fading out as a square.
                const double t = now - g_shakeStart;
                const float fade = static_cast<float>(1.0 - std::clamp(t / std::max(0.01, g_shakeUntil - g_shakeStart), 0.0, 1.0));
                const float a = g_shakeStrength * fade * fade;
                constexpr double kTau = 6.283185307179586;
                offset[0] = a * static_cast<float>(std::sin(t * kTau * 23.0));
                offset[1] = a * 0.7f * static_cast<float>(std::sin(t * kTau * 29.0 + 1.3));
                offset[2] = a * static_cast<float>(std::sin(t * kTau * 19.0 + 2.1));
                shaking = true;
            } else {
                g_shakeCamera = 0;
            }
        }
    }
    if (!shaking) return g_origView(camera, edx, out);
    // The view built from the shaken eye and target, then theirs put back: the camera's controller reads them next frame.
    float eye[3], target[3];
    for (int k = 0; k < 3; ++k) {
        eye[k] = ReadOr<float>(camera + 0x30 + k * 4, 0.0f);
        target[k] = ReadOr<float>(camera + 0x50 + k * 4, 0.0f);
    }
    float shakenEye[3], shakenTarget[3];
    for (int k = 0; k < 3; ++k) {
        shakenEye[k] = eye[k] + offset[k];
        shakenTarget[k] = target[k] + offset[k];
    }
    SafeWrite(camera + 0x30, shakenEye, sizeof(shakenEye));
    SafeWrite(camera + 0x50, shakenTarget, sizeof(shakenTarget));
    void* result = g_origView(camera, edx, out);
    SafeWrite(camera + 0x30, eye, sizeof(eye));
    SafeWrite(camera + 0x50, target, sizeof(target));
    return result;
}

bool Queue(std::uintptr_t address, void* detour, void** original, const char* what) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, original);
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
    if (g_sceneCamera != camera) {
        g_sceneViews = 0;
        g_sceneGameRoll = 0.0f;
    }
    g_sceneCamera = camera;
    for (int k = 0; k < 3; ++k) {
        g_sceneEye[k] = eye[k];
        g_sceneTarget[k] = target[k];
    }
    rm::screenfx::LevelUp(g_sceneEye, g_sceneTarget, g_sceneUp);  // (0, 1, 0) straight up or down
    if (g_sceneFov > 0.0f) {
        g_sceneFov = 0.0f;
        GiveFovBackLocked();
    }
}

void SetSceneCameraTurned(std::uintptr_t camera, const float eye[3], const float target[3], const float up[3], float fov) {
    std::lock_guard lock(g_sceneMutex);
    if (g_sceneCamera != camera) {
        g_sceneViews = 0;
        g_sceneGameRoll = 0.0f;
    }
    g_sceneCamera = camera;
    for (int k = 0; k < 3; ++k) {
        g_sceneEye[k] = eye[k];
        g_sceneTarget[k] = target[k];
    }
    const float n = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (n > 1.0e-3f && std::isfinite(n)) {
        for (int k = 0; k < 3; ++k) g_sceneUp[k] = up[k] / n;
    } else {
        rm::screenfx::LevelUp(g_sceneEye, g_sceneTarget, g_sceneUp);
    }
    const bool wanted = fov > 1.0f && fov < 179.0f;
    if (!wanted && g_sceneFov > 0.0f) GiveFovBackLocked();
    g_sceneFov = wanted ? fov : 0.0f;
}

void ClearSceneCamera() {
    std::lock_guard lock(g_sceneMutex);
    g_sceneCamera = 0;
    g_sceneFov = 0.0f;
    GiveFovBackLocked();
}

bool Overrides(std::uintptr_t camera) {
    std::lock_guard lock(g_sceneMutex);
    return camera != 0 && g_sceneCamera == camera;
}

int SceneCameraViews() { return g_sceneViews.load(std::memory_order_relaxed); }

float SceneCameraGameRoll() {
    std::lock_guard lock(g_sceneMutex);
    return g_sceneGameRoll;
}

void Shake(std::uintptr_t camera, float strength, double seconds) {
    if (camera == 0 || !(strength > 0.0f) || !(seconds > 0.0)) return;
    std::lock_guard lock(g_sceneMutex);
    const double now = Seconds();
    // A shake still going keeps its strength left when it is the stronger.
    if (g_shakeCamera == camera && now < g_shakeUntil) {
        const double left = 1.0 - std::clamp((now - g_shakeStart) / std::max(0.01, g_shakeUntil - g_shakeStart), 0.0, 1.0);
        if (g_shakeStrength * left * left >= strength) return;
    }
    g_shakeCamera = camera;
    g_shakeStrength = std::min(strength, 60.0f);
    g_shakeStart = now;
    g_shakeUntil = now + std::min(seconds, 1.0);
}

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
