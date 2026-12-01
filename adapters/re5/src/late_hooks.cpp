#include "late_hooks.h"

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

#include "log.h"
#include "shared_hooks.h"

namespace rmre5::latehooks {
namespace {

struct Kept {
    std::uintptr_t target = 0;
    void* detour = nullptr;
    void** original = nullptr;
    std::string what;
};
std::vector<Kept> g_kept;  // the startup thread's only

HMODULE CheckingMod() { return GetModuleHandleW(sharedhooks::kPhotoModeModule); }

// The checking mod's log, as written this session (empty when it is older than this process or unreadable).
std::string LogThisSession(const std::filesystem::path& file) {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string text;
    FILETIME written{};
    if (GetFileTime(h, nullptr, nullptr, &written) && CompareFileTime(&written, &created) >= 0) {
        text.resize(256 * 1024);
        DWORD got = 0;
        if (ReadFile(h, text.data(), static_cast<DWORD>(text.size()), &got, nullptr)) text.resize(got);
        else text.clear();
    }
    CloseHandle(h);
    return text;
}

}  // namespace

bool Waiting() {
    static const bool waiting = CheckingMod() != nullptr;
    return waiting;
}

MH_STATUS Queue(std::uintptr_t target, void* detour, void** original, const char* what) {
    if (Waiting()) {
        g_kept.push_back({target, detour, original, what});
        RM_LOGI("compat: hook %s at 0x%08X waits for RE5 Photo Mode (it checks that function before it hooks)", what,
                static_cast<unsigned>(target));
        return MH_OK;
    }
    auto* fn = reinterpret_cast<void*>(target);
    MH_STATUS status = MH_CreateHook(fn, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(fn);
    return status;
}

void ApplyLate() {
    if (g_kept.empty()) return;
    std::filesystem::path log;
    if (HMODULE mod = CheckingMod()) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(mod, path, MAX_PATH);
        log = std::filesystem::path(path).parent_path() / sharedhooks::kPhotoModeLog;
    }
    const DWORD start = GetTickCount();
    bool checked = false;
    while (!log.empty() && GetTickCount() - start < sharedhooks::kLateHookWaitMs) {
        if (sharedhooks::PhotoModeChecked(LogThisSession(log))) {
            checked = true;
            break;
        }
        Sleep(250);
    }
    RM_LOGI("compat: RE5 Photo Mode %s after %lu ms; our %zu hooks it checks go on now, after its own", checked ? "has checked its hooks" : "said nothing",
            GetTickCount() - start, g_kept.size());
    int made = 0;
    for (const Kept& k : g_kept) {
        auto* fn = reinterpret_cast<void*>(k.target);
        MH_STATUS status = MH_CreateHook(fn, k.detour, k.original);
        if (status == MH_OK) status = MH_QueueEnableHook(fn);
        if (status == MH_OK) {
            ++made;
        } else {
            RM_LOGE("compat: hook %s at 0x%08X failed: %s", k.what.c_str(), static_cast<unsigned>(k.target), MH_StatusToString(status));
        }
    }
    const MH_STATUS applied = MH_ApplyQueued();
    if (applied != MH_OK) RM_LOGE("compat: the late hooks could not be enabled: %s", MH_StatusToString(applied));
    else RM_LOGI("compat: %d late hook(s) enabled", made);
    g_kept.clear();
}

}  // namespace rmre5::latehooks
