// Developer option: mute this process' audio session so automated test
// launches stay silent on a machine someone else is using. Windows may keep
// an app's mute state across runs, so every mute leaves a marker file and the
// next launch (or a clean window close) unmutes again.

#include <windows.h>

#include <audiopolicy.h>
#include <mmdeviceapi.h>

#include <atomic>
#include <fstream>
#include <mutex>
#include <thread>

#include "dev_audio.h"
#include "log.h"

namespace rmre5 {
namespace {

std::filesystem::path g_marker;
std::filesystem::path g_transitionDir;
std::mutex g_transitionMutex;                 // one change of the session's mute at a time
std::atomic<bool> g_transitionMuted{false};   // muted by MuteForTransition, not yet undone
std::atomic<DWORD> g_transitionAt{0};
std::atomic<int> g_transitionGeneration{-1};  // the match when it was muted (-1: not seen yet)

// The session's mute: 1, 0, or -1 when it cannot be read.
int OwnAudioMuted() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int muted = -1;
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioSessionManager* manager = nullptr;
    ISimpleAudioVolume* volume = nullptr;
    BOOL value = FALSE;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&manager))) &&
        SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume)) && SUCCEEDED(volume->GetMute(&value))) {
        muted = value ? 1 : 0;
    }
    if (volume) volume->Release();
    if (manager) manager->Release();
    if (device) device->Release();
    if (enumerator) enumerator->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return muted;
}

}  // namespace

bool SetOwnAudioMute(bool mute) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool done = false;
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioSessionManager* manager = nullptr;
    ISimpleAudioVolume* volume = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(&manager))) &&
        SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume))) {
        done = SUCCEEDED(volume->SetMute(mute ? TRUE : FALSE, nullptr));
    }
    if (volume) volume->Release();
    if (manager) manager->Release();
    if (device) device->Release();
    if (enumerator) enumerator->Release();
    if (SUCCEEDED(init)) {
        CoUninitialize();
    }
    return done;
}

void ManageDevAudio(const std::filesystem::path& dataDir, bool mute) {
    g_marker = dataDir / L"dev_muted.flag";
    std::error_code ec;
    const bool markerPresent = std::filesystem::exists(g_marker, ec);
    if (!mute && !markerPresent) {
        return;
    }
    if (mute) {
        std::filesystem::create_directories(dataDir, ec);
        std::ofstream(g_marker) << "audio muted by developer option\n";
    }
    // The game's session appears some seconds after launch; keep applying.
    for (int attempt = 0; attempt < 30; ++attempt) {
        const bool ok = SetOwnAudioMute(mute);
        if (attempt == 0 || attempt == 29) {
            RM_LOGI("dev: set own audio mute=%d -> %s (attempt %d)", mute, ok ? "ok" : "failed", attempt);
        }
        Sleep(1000);
    }
    if (!mute) {
        std::filesystem::remove(g_marker, ec);
        RM_LOGI("dev: audio unmuted and marker removed");
    }
}

void ConfigureTransitionMute(const std::filesystem::path& dataDir) { g_transitionDir = dataDir; }

void MuteForTransition(const char* why) {
    if (g_transitionMuted.load() || g_transitionDir.empty()) return;
    const std::string reason = why ? why : "";
    // COM off the game thread.
    std::thread([reason] {
        std::lock_guard lock(g_transitionMutex);
        if (g_transitionMuted.load()) return;
        if (OwnAudioMuted() != 0) {
            RM_LOGI("audio: %s; the game's sound is muted already (or unreadable), left as it is", reason.c_str());
            return;
        }
        std::error_code ec;
        const auto marker = g_transitionDir / L"dev_muted.flag";
        std::ofstream(marker) << "audio muted for a co-op stage change\n";
        if (!SetOwnAudioMute(true)) {
            std::filesystem::remove(marker, ec);
            RM_LOGW("audio: %s; the mute failed", reason.c_str());
            return;
        }
        if (g_marker.empty()) g_marker = marker;
        g_transitionAt = GetTickCount();
        g_transitionGeneration = -1;
        g_transitionMuted = true;
        RM_LOGI("audio: %s; the game's sound is muted until the next arena runs", reason.c_str());
    }).detach();
}

void TickTransitionMute(int matchGeneration, bool arenaRunning) {
    if (!g_transitionMuted.load()) return;
    int seen = g_transitionGeneration.load();
    if (seen < 0) {
        g_transitionGeneration = seen = matchGeneration;
        return;
    }
    const bool timedOut = GetTickCount() - g_transitionAt.load() > 15000;
    if (!(arenaRunning && matchGeneration != seen) && !timedOut) return;
    g_transitionMuted = false;  // one undo
    std::thread([timedOut] {
        std::lock_guard lock(g_transitionMutex);
        std::error_code ec;
        const bool ok = SetOwnAudioMute(false);
        if (ok) std::filesystem::remove(g_transitionDir / L"dev_muted.flag", ec);
        RM_LOGI("audio: the game's sound is back (%s)%s", timedOut ? "after 15 s" : "the next arena runs", ok ? "" : ": the unmute FAILED");
    }).detach();
}

void RestoreDevAudioOnExit() {
    std::error_code ec;
    if (!g_marker.empty() && std::filesystem::exists(g_marker, ec) && SetOwnAudioMute(false)) {
        std::filesystem::remove(g_marker, ec);
        RM_LOGI("dev: audio unmuted on window close");
    }
}

}  // namespace rmre5
